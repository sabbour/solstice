#include "SolsticeAudioProcessor.h"

#include "EditorController.h"
#include "LiveOutput.h"
#include "LocalAssetResolver.h"
#include "PluginEditorEngine.h"
#include "PluginPaths.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "RuntimePreset.h"
#include "SolsticeAudioProcessorEditor.h"
#include "Win.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#ifdef __APPLE__
#include <pthread.h>
#else
#include <thread>
#endif
#include <utility>

namespace solstice::plugin
{
namespace
{
constexpr double initialSampleRate = 48000.0;
constexpr double conservativeTailSeconds = 60.0;

// The Equator2 init values with one Noise source to Dry. The init modulation matrix stays:
// its Amp Envelope output routes release each note, and Strike sets the Amp Envelope Level.
std::string baselineNoisePreset()
{
    auto source = preset::baseline();
    const auto set = [&] (const std::string& id, const std::string& value)
    {
        const auto entry = std::find_if (
            source.parameters.begin(), source.parameters.end(),
            [&] (const preset::BaselineParameter& parameter)
            { return parameter.id == id; });
        if (entry == source.parameters.end())
            throw std::runtime_error (
                "The Solstice baseline parameter is missing.");
        entry->defaultToken = value;
    };
    for (std::size_t slot = 1; slot <= 6; ++slot)
    {
        const auto prefix = "Source " + std::to_string (slot) + " ";
        set (prefix + "Enabled", slot == 1 ? "1" : "0");
        set (prefix + "Type", "2");
        set (prefix + "Level", "1");
        for (const auto* bus : {
                 "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
            set (
                prefix + "to " + std::string (bus) + " Mixer Gain",
                slot == 1 && std::string_view (bus) == "Dry"
                    ? "1" : "0");
    }
    set ("Filter Routing Type", "1");
    set ("Amp Envelope Release", "0.2");
    return preset::emitCanonical (
        source, "00000000000000000000000000000042");
}

std::string presetUuid (const std::string& bytes)
{
    const auto parsed = preset::parse (bytes);
    if (parsed.document == nullptr)
        return {};
    return parsed.document->uuid().value;
}

std::array<float, 5> presetMacroValues (const std::string& bytes)
{
    std::array<float, 5> values {};
    const auto parsed = preset::parse (bytes);
    auto document = parsed.document;
    if (document == nullptr)
        return values;
    if (preset::isEquator1Version (document->version().value))
    {
        for (const auto& macro : document->legacyMacroValues())
        {
            if (macro.index >= values.size())
                continue;
            const auto parsedValue =
                preset::parseStoredNumber (macro.value.value);
            if (parsedValue)
                values[macro.index] = std::clamp (
                    static_cast<float> (*parsedValue), 0.0F, 1.0F);
        }
        return values;
    }
    if (! parsed.valid())
    {
        if (! preset::playable (*document))
            return values;
        const auto upgraded = preset::upgradeTo2011 (*document);
        if (! upgraded.valid())
            return values;
        document = upgraded.document;
    }
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        const auto id = "Macro " + std::to_string (index + 1);
        const auto found = std::find_if (
            document->parameters().begin(),
            document->parameters().end(),
            [&] (const preset::ParameterRecord& parameter)
            { return parameter.id == id; });
        if (found == document->parameters().end())
            continue;
        const auto& token = found->value.value;
        const auto value = preset::parseStoredNumber (token);
        if (value)
            values[index] = std::clamp (
                static_cast<float> (*value), 0.0F, 1.0F);
    }
    return values;
}

class PreparedPreset
{
public:
    PreparedPreset (
        std::unique_ptr<synth::LocalAssetResolver> resolverIn,
        synth::RuntimePreset runtimeIn,
        std::string bytesIn,
        std::string uuidIn,
        const double sampleRate)
        : resolver (std::move (resolverIn)),
          runtime (std::move (runtimeIn)),
          bytes (std::move (bytesIn)),
          uuid (std::move (uuidIn))
    {
        prepare (sampleRate);
    }

    void prepare (const double sampleRate)
    {
        std::optional<synth::RuntimePreset> safe;
        std::size_t limited = 0;
        if (! synth::planSimpleDelayStorage (runtime.effects, sampleRate).valid)
        {
            safe = runtime;
            limited = synth::limitDelayStorage (safe->effects, sampleRate);
        }
        auto next = std::make_unique<synth::PresetProcessor> (safe ? *safe : runtime, sampleRate);
        auto nextAdapter = std::make_unique<synth::PresetProcessorAdapter> (*next);
        adapter = std::move (nextAdapter);
        processor = std::move (next);
        limitedSlot.store(limited, std::memory_order_release);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi,
        const synth::PerformanceSnapshot& performance,
        const synth::MidiChannelLayout& layout,
        const synth::AdditionalMidiEvent* additional,
        const std::size_t additionalCount) noexcept
    {
        adapter->processBlock (
            buffer, midi, performance, layout, additional, additionalCount);
    }

    void reset() noexcept
    {
        if (adapter != nullptr)
            adapter->reset();
    }

    std::unique_ptr<synth::LocalAssetResolver> resolver;
    synth::RuntimePreset runtime;
    std::unique_ptr<synth::PresetProcessor> processor;
    std::unique_ptr<synth::PresetProcessorAdapter> adapter;
    std::string bytes;
    std::string uuid;
    std::atomic<std::size_t> limitedSlot {0};
    // The compile request of these bytes, or 0 for the first preset and for fallback bytes.
    std::uint64_t compileRevision = 0;
};

std::unique_ptr<PreparedPreset> compilePreset (
    std::string bytes,
    const double sampleRate,
    const bool defaultCatalog,
    std::string& error)
{
    try
    {
        const auto parsed = preset::parse (std::move (bytes));
        if (! parsed.valid() && ! preset::playable (*parsed.document))
        {
            error = "The Solstice preset is not valid.";
            return nullptr;
        }
        auto resolver = std::make_unique<synth::LocalAssetResolver>(
            std::vector<std::filesystem::path>{},
            std::vector<std::filesystem::path>{});
        auto compiled = synth::compileRuntimePreset (
            *parsed.document, *resolver, sampleRate);
        const auto needsCatalog = ! compiled.preset
            && std::any_of (
                compiled.diagnostics.begin(),
                compiled.diagnostics.end(),
                [] (const synth::RuntimePresetResult::Diagnostic& item)
                {
                    return item.error
                        == synth::RuntimePresetError::MissingAsset;
                });
        if (defaultCatalog && needsCatalog)
        {
            resolver = std::make_unique<synth::LocalAssetResolver>();
            compiled = synth::compileRuntimePreset (
                *parsed.document, *resolver, sampleRate);
        }
        if (! compiled.preset)
        {
            error = compiled.errorMessage (*parsed.document);
            return nullptr;
        }
        const auto uuid = parsed.document->uuid().value;
        const auto exactBytes = *parsed.document->bytes();
        return std::make_unique<PreparedPreset> (
            std::move (resolver),
            *compiled.preset,
            std::string (exactBytes),
            uuid,
            sampleRate);
    }
    catch (const std::exception& exception)
    {
        error = std::string ("The Solstice preset cannot compile: ")
            + exception.what();
    }
    catch (...)
    {
        error = "The Solstice preset cannot compile.";
    }
    return nullptr;
}
} // namespace

class SolsticeAudioProcessor::Impl
{
public:
    struct CompileRequest
    {
        std::uint64_t revision = 0;
        double sampleRate = initialSampleRate;
        std::string requested;
        std::string fallback;
    };

    struct ReadyCandidate
    {
        ReadyCandidate (
            const std::uint64_t revisionIn,
            std::unique_ptr<PreparedPreset> candidateIn)
            : revision (revisionIn),
              candidate (std::move (candidateIn))
        {
        }

        std::uint64_t revision;
        std::unique_ptr<PreparedPreset> candidate;
        std::atomic<ReadyCandidate*> rejectedNext {nullptr};
    };

    Impl()
    {
        state.requestedPreset = baselineNoisePreset();
        state.acceptedPreset = state.requestedPreset;
        // The first preset counts as saved, so a new instance shows no unsaved marker.
        state.document.savedDigest =
            win::sha256Bytes (state.requestedPreset).sha256;
        updateMpeLayout (state.mpe);
        std::string compileMessage;
        active = compilePreset (
            state.acceptedPreset, sampleRate, false, compileMessage);
        if (active == nullptr)
            throw std::runtime_error (compileMessage);
        activePointer.store (active.get(), std::memory_order_release);
#ifdef __APPLE__
        // macOS defaults std::thread to a 512 KB stack; PresetProcessor compilation needs Linux-sized headroom.
        pthread_attr_t attr;
        pthread_attr_init (&attr);
        pthread_attr_setstacksize (&attr, 8U * 1024U * 1024U);
        const int rc = pthread_create (
            &worker_, &attr,
            [] (void* self) -> void* {
                static_cast<Impl*> (self)->workerLoop();
                return nullptr;
            },
            this);
        pthread_attr_destroy (&attr);
        if (rc != 0)
            throw std::runtime_error ("Cannot start preset compiler thread.");
        workerStarted_ = true;
#else
        worker_ = std::thread (&Impl::workerLoop, this);
#endif
    }

    ~Impl()
    {
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            workerStopping_ = true;
            queued_.reset();
            ++requestedRevisionValue_;
            requestedRevision_.store (
                requestedRevisionValue_, std::memory_order_release);
        }
        workerWake_.notify_all();
#ifdef __APPLE__
        if (workerStarted_)
            pthread_join (worker_, nullptr);
#else
        worker_.join();
#endif
        reclaimCandidate (
            readyPointer_.exchange (
                nullptr, std::memory_order_acq_rel));
        reclaimCandidate (
            adoptedPointer_.exchange (
                nullptr, std::memory_order_acq_rel));
        reclaimRejected();
        activePointer.store (nullptr, std::memory_order_release);
    }

    static void reclaimCandidate (ReadyCandidate* candidate) noexcept
    {
        delete candidate;
    }

    void reclaimRejected() noexcept
    {
        auto* candidate =
            rejectedPointer_.exchange (
                nullptr, std::memory_order_acq_rel);
        while (candidate != nullptr)
        {
            auto* const next =
                candidate->rejectedNext.load (
                    std::memory_order_acquire);
            delete candidate;
            candidate = next;
        }
    }

    void retireAdopted()
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        retireAdoptedLocked();
    }

    void retireAdoptedLocked()
    {
        auto* const adopted =
            adoptedPointer_.exchange (
                nullptr, std::memory_order_acq_rel);
        if (adopted == nullptr)
            return;
        std::unique_ptr<ReadyCandidate> envelope (adopted);
        auto retired = std::move (active);
        active = std::move (envelope->candidate);
        activePointer.store (active.get(), std::memory_order_release);
        state.acceptedPreset = active->bytes;
    }

    void setAccepted (const std::string& bytes)
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        state.acceptedPreset = bytes;
    }

    bool adoptPendingNow()
    {
        if (auto* adopted =
                adoptedPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
        {
            std::unique_ptr<ReadyCandidate> envelope (adopted);
            envelope->candidate->prepare (sampleRate);
            auto retired = std::move (active);
            active = std::move (envelope->candidate);
            activePointer.store (active.get(), std::memory_order_release);
            setAccepted (active->bytes);
            return true;
        }
        if (auto* ready =
                readyPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
        {
            std::unique_ptr<ReadyCandidate> envelope (ready);
            envelope->candidate->prepare (sampleRate);
            auto retired = std::move (active);
            active = std::move (envelope->candidate);
            activePointer.store (active.get(), std::memory_order_release);
            setAccepted (active->bytes);
            return true;
        }
        return false;
    }

    std::uint64_t requestCompile (
        std::string requested,
        std::string fallback = {},
        const std::optional<std::uint64_t> expectedDocumentRevision = {})
    {
        if (expectedDocumentRevision)
        {
            std::lock_guard<std::mutex> stateLock (stateMutex_);
            if (documentRevision_ != *expectedDocumentRevision)
                return 0;
            retireAdoptedLocked();
            return queueCompile (
                std::move (requested), std::move (fallback));
        }
        retireAdopted();
        return queueCompile (
            std::move (requested), std::move (fallback));
    }

    std::uint64_t queueCompile (
        std::string requested, std::string fallback)
    {
        reclaimRejected();
        std::uint64_t revision = 0;
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            revision = ++requestedRevisionValue_;
            requestedRevision_.store (
                revision, std::memory_order_release);
            if (auto* ready =
                    readyPointer_.exchange (
                        nullptr, std::memory_order_acq_rel))
                delete ready;
            queued_ = CompileRequest {
                revision,
                sampleRate,
                std::move (requested),
                std::move (fallback)};
            error.clear();
        }
        workerWake_.notify_one();
        return revision;
    }

    void markCompletedRevision (const std::uint64_t revision) noexcept
    {
        auto completed =
            completedRevision_.load (std::memory_order_acquire);
        while (completed < revision
               && ! completedRevision_.compare_exchange_weak (
                   completed, revision,
                   std::memory_order_release,
                   std::memory_order_acquire));
    }

    void workerLoop()
    {
        for (;;)
        {
            CompileRequest request;
            {
                std::unique_lock<std::mutex> lock (workerMutex_);
                workerWake_.wait (lock, [&]
                {
                    return workerStopping_ || queued_.has_value();
                });
                if (workerStopping_)
                    return;
                request = std::move (*queued_);
                queued_.reset();
            }

            std::string compileMessage;
            auto candidate = compilePreset (
                request.requested,
                request.sampleRate,
                true,
                compileMessage);
            if (candidate != nullptr)
                candidate->compileRevision = request.revision;
            const auto requestedError = compileMessage;
            if (candidate == nullptr && ! request.fallback.empty())
            {
                compileMessage.clear();
                candidate = compilePreset (
                    request.fallback,
                    request.sampleRate,
                    true,
                    compileMessage);
            }

            std::function<void (std::uint64_t)> beforePublish;
            {
                std::lock_guard<std::mutex> lock (workerMutex_);
                beforePublish = beforePublishForTesting_;
            }
            if (beforePublish != nullptr && candidate != nullptr)
                beforePublish (request.revision);

            std::unique_ptr<ReadyCandidate> ready;
            if (candidate != nullptr)
                ready = std::make_unique<ReadyCandidate> (
                    request.revision, std::move (candidate));
            {
                std::lock_guard<std::mutex> lock (workerMutex_);
                if (ready != nullptr
                    && ! workerStopping_
                    && request.revision == requestedRevisionValue_)
                {
                    ReadyCandidate* expected = nullptr;
                    if (! readyPointer_.compare_exchange_strong (
                            expected,
                            ready.get(),
                            std::memory_order_acq_rel,
                            std::memory_order_acquire))
                        ready.reset();
                    else
                        static_cast<void> (ready.release());
                }
                if (request.revision == requestedRevisionValue_)
                    error = requestedError;
                markCompletedRevision (request.revision);
            }
            workerDone_.notify_all();
        }
    }

    bool waitForRevision (const std::uint64_t revision)
    {
        std::unique_lock<std::mutex> lock (workerMutex_);
        workerDone_.wait (lock, [&]
        {
            return completedRevision_.load (std::memory_order_acquire)
                >= revision
                || workerStopping_;
        });
        return ! workerStopping_
            && requestedRevision_.load (std::memory_order_acquire)
                   == revision;
    }

    bool loadPreset (
        std::string bytes,
        const std::array<juce::AudioParameterFloat*, 6>& parameters,
        const bool keepPerformance = false)
    {
        {
            std::lock_guard<std::mutex> lock (stateMutex_);
            opaqueState.clear();
            state.requestedPreset = bytes;
        }
        if (! keepPerformance)
        {
            const auto values = presetMacroValues (bytes);
            for (std::size_t index = 0; index < values.size(); ++index)
                parameters[index]->setValueNotifyingHost (values[index]);
        }
        requestCompile (std::move (bytes));
        return true;
    }

    std::optional<std::uint64_t> setDocument (
        std::string bytes,
        PluginDocument document,
        const std::array<juce::AudioParameterFloat*, 6>& parameters,
        const bool keepPerformance,
        const std::uint64_t baseRevision)
    {
        std::uint64_t revision = 0;
        bool changedBytes = false;
        {
            std::lock_guard<std::mutex> lock (stateMutex_);
            if (baseRevision != documentRevision_)
                return std::nullopt;
            document.editorScale = state.document.editorScale;
            changedBytes = bytes != state.requestedPreset;
            const auto& current = state.document;
            if (! changedBytes && document.path == current.path
                && document.source == current.source
                && document.savedDigest == current.savedDigest)
                return documentRevision_;
            opaqueState.clear();
            state.document = std::move (document);
            if (changedBytes)
                state.requestedPreset = bytes;
            revision = ++documentRevision_;
        }
        if (! changedBytes)
            return revision;
        std::function<void (std::uint64_t)> afterCommit;
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            afterCommit = afterDocumentCommitForTesting_;
        }
        if (afterCommit)
            afterCommit (revision);
        if (! keepPerformance)
        {
            const auto values = presetMacroValues (bytes);
            for (std::size_t index = 0; index < values.size(); ++index)
                parameters[index]->setValueNotifyingHost (values[index]);
        }
        requestCompile (std::move (bytes), {}, revision);
        return revision;
    }

    PluginDocumentSnapshot documentSnapshot() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return {state.requestedPreset, state.document, documentRevision_};
    }

    std::uint64_t documentRevision() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return documentRevision_;
    }

    std::string requestedPreset() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return state.requestedPreset;
    }

    float editorScale() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return state.document.editorScale;
    }

    void setEditorScale (const float scale)
    {
        if (! std::isfinite (scale))
            return;
        std::lock_guard<std::mutex> lock (stateMutex_);
        state.document.editorScale =
            std::clamp (scale, minimumEditorScale, maximumEditorScale);
    }

    void prepare (const double requestedRate)
    {
        sampleRate = requestedRate;
        const auto revision =
            requestedRevision_.load (std::memory_order_acquire);
        if (revision > completedRevision_.load (std::memory_order_acquire))
            waitForRevision (revision);
        adoptPendingNow();
        if (active != nullptr)
            active->prepare (sampleRate);
        prepared.store (true, std::memory_order_release);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi,
        const std::array<juce::AudioParameterFloat*, 6>& parameters,
        const double hostRate, const double tempoBpm,
        const synth::PerformanceTransport& transport = {}) noexcept
    {
        constexpr std::size_t maximumLocalEvents = 64;
        std::array<synth::AdditionalMidiEvent, maximumLocalEvents> local;
        std::array<std::uint64_t, maximumLocalEvents> localEpochs {};
        const auto localCount = collectLocalMidi (
            midi, local.data(), localEpochs.data(), local.size());
        if (afterLocalCollectionHookForTesting_)
        {
            auto hook = std::move (afterLocalCollectionHookForTesting_);
            hook();
        }
        renderBlock (
            buffer, midi, parameters, local.data(), localEpochs.data(),
            localCount, tempoBpm, transport);
        synth::PerformanceActivity played;
        synth::LiveDestinationValue destination;
        synth::LiveDestinationStamp stamp;
        bool sourcesReady = false;
        // The audio thread reads the engine through the same atomic pointer as renderBlock. The message thread owns
        // and frees the unique_ptr.
        if (auto* engine = activePointer.load (std::memory_order_acquire);
            engine != nullptr && engine->processor != nullptr)
        {
            engine->processor->performanceActivity (played);
            destination = engine->adapter->liveDestination();
            stamp = {engine->compileRevision, appliedResetRevision_};
            sourcesReady = engine->adapter->liveSources (sources.writeSlot());
        }
        activity.publish (played);
        if (sourcesReady)
            sources.commit();
        if (buffer.getNumSamples() > 0)
            destinations.publish (destination, stamp);
        if (hostRate != captureRate_)
        {
            captureRate_ = hostRate;
            capture.setSampleRate (hostRate);
        }
        capture.push (
            buffer.getArrayOfReadPointers(),
            buffer.getNumChannels(),
            buffer.getNumSamples());
    }

    void pushPlayed (
        const std::uint8_t* data, const int size, const bool local,
        const bool quarterToneOffset = false) noexcept
    {
        if (size <= 0 || size > 3)
            return;
        const auto scope = playedFifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
        {
            playedOverflow.store (true, std::memory_order_release);
            return;
        }
        auto& event = playedEvents[static_cast<std::size_t> (
            scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        event.bytes = {};
        std::copy (data, data + size, event.bytes.begin());
        event.size = static_cast<std::uint8_t> (size);
        event.local = local;
        event.quarterToneOffset = quarterToneOffset;
    }

    std::size_t collectLocalMidi (
        juce::MidiBuffer& midi,
        synth::AdditionalMidiEvent* output,
        std::uint64_t* outputEpochs,
        const std::size_t capacity) noexcept
    {
        for (const auto metadata : midi)
            pushPlayed (metadata.data, metadata.numBytes, false);

        std::size_t count = 0;
        auto readLocal = [&] (const std::size_t limit)
        {
            const auto ready = std::min (
                limit,
                static_cast<std::size_t> (localFifo.getNumReady()));
            const auto scope = localFifo.read (static_cast<int> (ready));
            const auto copy = [&] (const int start, const int size)
            {
                for (int index = start; index < start + size; ++index)
                {
                    const auto slot = static_cast<std::size_t> (index);
                    const auto& event =
                        localEvents[slot];
                    output[count] = {event.bytes, event.size, event.quarterToneOffset};
                    outputEpochs[count++] = localEpochs[slot];
                }
            };
            copy (scope.startIndex1, scope.blockSize1);
            copy (scope.startIndex2, scope.blockSize2);
            localRead_ += ready;
            return ready;
        };
        const auto loadRelease = [&]
        {
            if (pendingLocalRelease_
                && pendingLocalReleaseEvent_.epoch
                    != resetRevision_.load (std::memory_order_acquire))
                pendingLocalRelease_ = false;
            while (! pendingLocalRelease_
                   && localReleaseFifo.getNumReady() != 0)
            {
                const auto scope = localReleaseFifo.read (1);
                if (scope.blockSize1 > 0)
                    pendingLocalReleaseEvent_ =
                        localReleases[static_cast<std::size_t> (
                            scope.startIndex1)];
                else
                    pendingLocalReleaseEvent_ =
                        localReleases[static_cast<std::size_t> (
                            scope.startIndex2)];
                pendingLocalRelease_ =
                    pendingLocalReleaseEvent_.epoch
                        == resetRevision_.load (std::memory_order_acquire);
            }
            if (! pendingLocalRelease_)
                return;
        };
        const auto emitRelease = [&]
        {
            const auto& event = pendingLocalReleaseEvent_.event;
            output[count] = {event.bytes, event.size};
            outputEpochs[count++] = pendingLocalReleaseEvent_.epoch;
            pendingLocalRelease_ = false;
        };

        while (count < capacity)
        {
            loadRelease();
            if (pendingLocalRelease_)
            {
                const auto needed = pendingLocalReleaseEvent_.after
                    > localRead_
                    ? pendingLocalReleaseEvent_.after - localRead_
                    : 0;
                if (needed != 0)
                {
                    const auto read = readLocal (std::min (
                        static_cast<std::size_t> (needed),
                        capacity - count));
                    if (read == 0 || count == capacity
                        || localRead_ < pendingLocalReleaseEvent_.after)
                        break;
                }
                emitRelease();
                continue;
            }
            if (readLocal (capacity - count) == 0)
                break;
        }
        return count;
    }

    void renderBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi,
        const std::array<juce::AudioParameterFloat*, 6>& parameters,
        const synth::AdditionalMidiEvent* additional,
        const std::uint64_t* additionalEpochs,
        const std::size_t additionalCount, const double tempoBpm,
        const synth::PerformanceTransport& transport) noexcept
    {
        if (auto* ready =
                readyPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
        {
            if (ready->revision
                == requestedRevision_.load (std::memory_order_acquire))
            {
                ReadyCandidate* expected = nullptr;
                if (! adoptedPointer_.compare_exchange_strong (
                        expected, ready,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire))
                {
                    rejectCandidate (ready);
                }
                else if (ready->revision
                         == requestedRevision_.load (
                             std::memory_order_acquire))
                {
                    activePointer.store (
                        ready->candidate.get(),
                        std::memory_order_release);
                }
                else
                {
                    ReadyCandidate* expectedReady = ready;
                    if (adoptedPointer_.compare_exchange_strong (
                            expectedReady, nullptr,
                            std::memory_order_acq_rel,
                            std::memory_order_acquire))
                        rejectCandidate (ready);
                }
            }
            else
                rejectCandidate (ready);
        }
        synth::PerformanceSnapshot performance {
            parameters[0]->get(),
            parameters[1]->get(),
            parameters[2]->get(),
            parameters[3]->get(),
            parameters[4]->get(),
            parameters[5]->get(),
            true,
            tempoBpm};
        performance.transport = transport;
        (void) performanceConfig.read (performance.config);
        performance.hasTuning = tuning.read (performance.tuning);
        if (auto* engine =
                activePointer.load (std::memory_order_acquire))
        {
            const auto resetRevision =
                resetRevision_.load (std::memory_order_acquire);
            std::array<synth::AdditionalMidiEvent, 64> current {};
            std::size_t currentCount = 0;
            for (std::size_t index = 0; index < additionalCount; ++index)
                if (additionalEpochs[index] == resetRevision)
                {
                    current[currentCount++] = additional[index];
                    pushPlayed (
                        additional[index].bytes.data(),
                        additional[index].size, true,
                        additional[index].quarterToneOffset);
                }
            if (resetRevision != appliedResetRevision_)
            {
                static_cast<PreparedPreset*> (engine)->reset();
                appliedResetRevision_ = resetRevision;
            }
            static_cast<PreparedPreset*> (engine)->processBlock (
                buffer,
                midi,
                performance,
                synth::MidiChannelLayout::unpack (midiLayout.load (std::memory_order_acquire)),
                current.data(),
                currentCount);
            const auto counts =
                static_cast<PreparedPreset*> (engine)
                    ->adapter->eventCountsForTesting();
            processedDawMidiEventCount_.store (
                counts.daw, std::memory_order_relaxed);
            processedLocalMidiEventCount_.store (
                counts.local, std::memory_order_relaxed);
            mergedDawBeforeLocalAtEqualOffset_.store (
                counts.dawBeforeLocalAtEqualOffset,
                std::memory_order_relaxed);
            return;
        }
        buffer.clear();
        midi.clear();
    }

    void rejectCandidate (ReadyCandidate* candidate) noexcept
    {
        auto* head = rejectedPointer_.load (
            std::memory_order_acquire);
        do
            candidate->rejectedNext.store (
                head, std::memory_order_relaxed);
        while (! rejectedPointer_.compare_exchange_weak (
            head,
            candidate,
            std::memory_order_release,
            std::memory_order_acquire));
    }

    void resetCurrent() noexcept
    {
        resetRevision_.fetch_add (
            1, std::memory_order_acq_rel);
        if (auto* current =
                activePointer.load (std::memory_order_acquire))
            static_cast<PreparedPreset*> (current)->reset();
    }

    static void restoreParameters (
        const std::array<float, 6>& values,
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        for (std::size_t index = 0; index < parameters.size(); ++index)
            parameters[index]->setValueNotifyingHost (values[index]);
    }

    void cancelPending (std::string message)
    {
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            ++requestedRevisionValue_;
            requestedRevision_.store (
                requestedRevisionValue_, std::memory_order_release);
            markCompletedRevision (requestedRevisionValue_);
            queued_.reset();
            error = std::move (message);
        }
        workerWake_.notify_all();
        if (auto* ready =
                readyPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
            delete ready;
        reclaimRejected();
    }

    void setState (
        const void* data,
        const std::size_t size,
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        const auto decoded = decodePluginState (data, size);
        if (decoded.status
            == PluginStateDecode::Status::UnsupportedVersion)
        {
            cancelPending (decoded.error);
            {
                std::lock_guard<std::mutex> lock (stateMutex_);
                opaqueState = decoded.opaque;
            }
            return;
        }
        if (! decoded.valid())
        {
            {
                std::lock_guard<std::mutex> lock (stateMutex_);
                opaqueState.clear();
            }
            cancelPending (decoded.error);
            return;
        }

        auto restored = decoded.state;
        // A version 1 state has no saved digest. Its bytes open as saved, so no unsaved marker shows.
        if (decoded.version == 1)
            restored.document.savedDigest =
                win::sha256Bytes (restored.requestedPreset).sha256;
        retireAdopted();
        {
            std::lock_guard<std::mutex> lock (stateMutex_);
            state.requestedPreset = restored.requestedPreset;
            state.performance = restored.performance;
            state.mpe = restored.mpe;
            state.document = restored.document;
            state.performanceConfig = restored.performanceConfig;
            setClockLocked (restored.clock);
            state.tuningMode = restored.tuningMode;
            state.maqamProfile = restored.maqamProfile;
            state.maqamTonic = restored.maqamTonic;
            state.quarterTones = restored.quarterTones;
            ++tuningModeRevision_;
            publishTuningLocked();
            opaqueState.clear();
            ++documentRevision_;
        }
        resetRevision_.fetch_add (1, std::memory_order_acq_rel);
        (void) performanceConfig.publish (restored.performanceConfig);
        updateMpeLayout (restored.mpe);
        restoreParameters (restored.performance, parameters);
        restoreCount.fetch_add (1, std::memory_order_acq_rel);
        const auto revision = requestCompile (
            restored.requestedPreset, restored.acceptedPreset);
        if (! prepared.load (std::memory_order_acquire))
        {
            waitForRevision (revision);
            static_cast<void> (adoptPendingNow());
        }
    }

    std::vector<std::uint8_t> getState (
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        retireAdopted();
        std::array<float, 6> performance {};
        for (std::size_t index = 0; index < parameters.size(); ++index)
            performance[index] = parameters[index]->get();
        std::lock_guard<std::mutex> lock (stateMutex_);
        if (! opaqueState.empty())
            return opaqueState;
        state.performance = performance;
        return encodePluginState (state);
    }

    PluginEditorState editorSnapshot()
    {
        retireAdopted();
        std::string editorError;
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            editorError = error;
        }
        const auto limited = active != nullptr ? active->limitedSlot.load(std::memory_order_acquire) : 0;
        if (editorError.empty() && limited != 0)
            editorError = limited <= 12
                ? "The delay storage limit disables Effect "
                    + std::to_string (limited) + " at this sample rate."
                : "The delay storage limit disables a performance delay at this sample rate.";
        return {
            presetUuid (requestedPreset()),
            active != nullptr ? active->uuid : std::string {},
            std::move (editorError),
            mpeLayout(),
            completedRevision_.load (std::memory_order_acquire)
                < requestedRevision_.load (std::memory_order_acquire)
            || readyPointer_.load (std::memory_order_acquire) != nullptr};
    }

    void updateMpeLayout (const PluginMpeLayout& layout) noexcept
    {
        const auto mode = [&]
        {
            switch (layout.mode)
            {
            case PluginMpeMode::Lower:
                return synth::MidiChannelMode::Lower;
            case PluginMpeMode::Upper:
                return synth::MidiChannelMode::Upper;
            case PluginMpeMode::Standard:
                return synth::MidiChannelMode::Standard;
            }
            return synth::MidiChannelMode::Lower;
        }();
        const synth::MidiChannelLayout snapshot {mode, layout.memberChannels, layout.notes};
        midiLayout.store (snapshot.pack(), std::memory_order_release);
    }

    void setCompilePublishHookForTesting (
        std::function<void (std::uint64_t)> hook)
    {
        std::lock_guard<std::mutex> lock (workerMutex_);
        beforePublishForTesting_ = std::move (hook);
    }

    void setDocumentCommitHookForTesting (
        std::function<void (std::uint64_t)> hook)
    {
        std::lock_guard<std::mutex> lock (workerMutex_);
        afterDocumentCommitForTesting_ = std::move (hook);
    }

    bool candidateReadyForTesting() const noexcept
    {
        return readyPointer_.load (std::memory_order_acquire) != nullptr;
    }

    PluginMpeLayout mpeLayout() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return state.mpe;
    }

    bool setPerformance (const synth::PerformanceConfig& config) noexcept
    {
        if (! performanceConfig.publish (config))
            return false;
        std::lock_guard<std::mutex> lock (stateMutex_);
        state.performanceConfig = config;
        return true;
    }

    synth::PerformanceConfig getPerformance() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return state.performanceConfig;
    }

    void setClockLocked (const synth::ClockSettings settings)
    {
        state.clock = settings;
        internalBpm.store (settings.external ? 0.0F : settings.userBpm, std::memory_order_relaxed);
    }

    bool getQuarterTones() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return state.tuningMode == synth::TuningMode::QuarterToneKeys;
    }

    void setQuarterTones (const bool enabled)
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        setStoredTuningLocked (synth::makeTuningSettings (
            enabled ? synth::TuningMode::QuarterToneKeys
                    : synth::TuningMode::Standard,
            state.maqamProfile, state.maqamTonic));
    }

    bool setTuning (const synth::TuningSettings& settings) noexcept
    {
        if (! synth::validTuningSettings (settings))
            return false;
        std::lock_guard<std::mutex> lock (stateMutex_);
        return tuning.publish (settings);
    }

    bool setStoredTuning (const synth::TuningSettings& settings) noexcept
    {
        if (! synth::validTuningSettings (settings))
            return false;
        std::lock_guard<std::mutex> lock (stateMutex_);
        setStoredTuningLocked (settings);
        return true;
    }

    void setStoredTuningLocked (const synth::TuningSettings& settings) noexcept
    {
        if (state.tuningMode != settings.mode)
            ++tuningModeRevision_;
        state.tuningMode = settings.mode;
        state.maqamProfile = settings.profile;
        state.maqamTonic = settings.tonic;
        state.quarterTones =
            settings.mode == synth::TuningMode::QuarterToneKeys;
        publishTuningLocked();
    }

    synth::TuningSettings getTuning() const
    {
        std::lock_guard<std::mutex> lock (stateMutex_);
        return storedTuningLocked();
    }

    synth::TuningSettings storedTuningLocked() const noexcept
    {
        return synth::makeTuningSettings (
            state.tuningMode, state.maqamProfile, state.maqamTonic,
            tuningModeRevision_);
    }

    void publishTuningLocked() noexcept
    {
        (void) tuning.publish (storedTuningLocked());
    }

    void setMpe (const PluginMpeLayout& layout)
    {
        {
            std::lock_guard<std::mutex> lock (stateMutex_);
            state.mpe = layout;
        }
        updateMpeLayout (layout);
    }

    // The state lock keeps the bytes, the document facts, and the revision of one commit together.
    mutable std::mutex stateMutex_;
    PluginState state;
    std::uint64_t tuningModeRevision_ = 0;
    std::vector<std::uint8_t> opaqueState;
    std::uint64_t documentRevision_ = 1;
    std::string error;
    static constexpr int localCapacity = 512;
    static constexpr int localReleaseCapacity = 2048;
    static constexpr int playedCapacity = 2048;
    struct LocalRelease
    {
        PluginMidiEvent event;
        std::uint64_t after = 0;
        std::uint64_t epoch = 0;
    };
    // The message thread writes local MIDI and the audio thread reads it.
    juce::AbstractFifo localFifo {localCapacity};
    std::array<PluginMidiEvent, localCapacity> localEvents {};
    std::atomic<std::uint64_t> localWritten_ {0};
    std::uint64_t localRead_ = 0;
    std::array<std::uint64_t, localCapacity> localEpochs {};
    // A release records the local write sequence of its queued note-on.
    juce::AbstractFifo localReleaseFifo {localReleaseCapacity};
    std::array<LocalRelease, localReleaseCapacity> localReleases {};
    bool pendingLocalRelease_ = false;
    LocalRelease pendingLocalReleaseEvent_;
    // The audio thread writes played MIDI and the message thread reads it.
    juce::AbstractFifo playedFifo {playedCapacity};
    std::array<PluginMidiEvent, playedCapacity> playedEvents {};
    std::atomic<bool> playedOverflow {false};
    std::atomic<std::size_t> processedDawMidiEventCount_ {0};
    std::atomic<std::size_t> processedLocalMidiEventCount_ {0};
    std::atomic<bool> mergedDawBeforeLocalAtEqualOffset_ {false};
    synth::LiveOutputCapture capture;
    synth::PerformanceConfigBuffer performanceConfig;
    synth::TuningSettingsBuffer tuning;
    synth::PerformanceActivityBuffer activity;
    synth::LiveDestinationExchange destinations;
    synth::LiveSourceExchange sources;
    double captureRate_ = 0.0;
    std::atomic<std::uint64_t> restoreCount {0};
    std::unique_ptr<PreparedPreset> active;
    std::atomic<PreparedPreset*> activePointer {nullptr};
    std::atomic<ReadyCandidate*> readyPointer_ {nullptr};
    std::atomic<ReadyCandidate*> adoptedPointer_ {nullptr};
    std::atomic<ReadyCandidate*> rejectedPointer_ {nullptr};
    std::atomic<bool> prepared {false};
    std::atomic<std::uint64_t> requestedRevision_ {0};
    std::atomic<std::uint64_t> completedRevision_ {0};
    std::atomic<std::uint64_t> resetRevision_ {0};
    std::uint64_t appliedResetRevision_ = 0;
    // Zero selects the DAW. A single load gives the audio thread both the source and the rate.
    std::atomic<float> internalBpm {0.0F};
    // Audio thread only. A fresh instance starts without the previous project's host tempo.
    double lastHostTempoBpm = 120.0;
    std::atomic<std::uint32_t> midiLayout {0};
    double sampleRate = initialSampleRate;
    std::mutex workerMutex_;
    std::condition_variable workerWake_;
    std::condition_variable workerDone_;
    std::optional<CompileRequest> queued_;
    bool workerStopping_ = false;
    std::uint64_t requestedRevisionValue_ = 0;
    std::function<void (std::uint64_t)> beforePublishForTesting_;
    std::function<void (std::uint64_t)> afterDocumentCommitForTesting_;
    std::function<void()> afterLocalCollectionHookForTesting_;
#ifdef __APPLE__
    pthread_t worker_ {};
    bool workerStarted_ = false;
#else
    std::thread worker_;
#endif
};

SolsticeAudioProcessor::SolsticeAudioProcessor()
    : AudioProcessor (
          BusesProperties().withOutput (
              "Output", juce::AudioChannelSet::stereo(), true)),
      impl_ (std::make_unique<Impl>())
{
    const std::array<float, 6> defaults {
        0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};
    for (std::size_t index = 0;
         index < performanceParameterIds.size();
         ++index)
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (
                performanceParameterIds[index],
                static_cast<int> (index + 1)),
            performanceParameterNames[index],
            juce::NormalisableRange<float> (
                0.0F, 1.0F, 0.0F, 1.0F),
            defaults[index]);
        addParameter (parameter.release());
    }
}

SolsticeAudioProcessor::~SolsticeAudioProcessor()
{
}

namespace
{
std::array<juce::AudioParameterFloat*, 6> performanceParameters (
    juce::AudioProcessor& processor)
{
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            processor.getParameters()[static_cast<int> (index)]);
    return parameters;
}
} // namespace

bool SolsticeAudioProcessor::loadPresetBytes (
    std::string bytes, const bool keepPerformance)
{
    return impl_->loadPreset (
        std::move (bytes), performanceParameters (*this), keepPerformance);
}

std::string SolsticeAudioProcessor::requestedPresetBytes() const
{
    return impl_->requestedPreset();
}

std::optional<std::uint64_t> SolsticeAudioProcessor::setDocument (
    std::string bytes,
    PluginDocument document,
    const bool keepPerformance,
    const std::uint64_t baseRevision)
{
    return impl_->setDocument (
        std::move (bytes), std::move (document),
        performanceParameters (*this), keepPerformance, baseRevision);
}

PluginDocumentSnapshot SolsticeAudioProcessor::documentSnapshot() const
{
    return impl_->documentSnapshot();
}

std::uint64_t SolsticeAudioProcessor::documentRevision() const
{
    return impl_->documentRevision();
}

float SolsticeAudioProcessor::editorScale() const
{
    return impl_->editorScale();
}

void SolsticeAudioProcessor::setEditorScale (const float scale)
{
    impl_->setEditorScale (scale);
}

PluginMpeLayout SolsticeAudioProcessor::mpeLayout() const noexcept
{
    return impl_->mpeLayout();
}

bool SolsticeAudioProcessor::setPerformanceConfig (const synth::PerformanceConfig& config) noexcept
{
    return impl_->setPerformance (config);
}

synth::PerformanceConfig SolsticeAudioProcessor::performanceConfig() const
{
    return impl_->getPerformance();
}

bool SolsticeAudioProcessor::setClockSettings (const synth::ClockSettings settings)
{
    if (! settings.valid())
        return false;
    {
        std::lock_guard<std::mutex> lock (impl_->stateMutex_);
        impl_->setClockLocked (settings);
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    return true;
}

synth::ClockSettings SolsticeAudioProcessor::clockSettings() const
{
    std::lock_guard<std::mutex> lock (impl_->stateMutex_);
    return impl_->state.clock;
}

std::uint64_t SolsticeAudioProcessor::stateRestoreCount() const noexcept
{
    return impl_->restoreCount.load (std::memory_order_acquire);
}

bool SolsticeAudioProcessor::isPrepared() const noexcept
{
    return impl_->prepared.load (std::memory_order_acquire);
}

juce::AudioParameterFloat& SolsticeAudioProcessor::performanceParameter (
    const std::size_t index)
{
    return *performanceParameters (*this).at (index);
}

bool SolsticeAudioProcessor::queueLocalMidi (
    const PluginMidiEvent& event) noexcept
{
    if (event.size == 0 || event.size > 3)
        return false;
    const auto epoch =
        impl_->resetRevision_.load (std::memory_order_acquire);
    const auto scope = impl_->localFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0)
        return false;
    const auto slot = static_cast<std::size_t> (
        scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2);
    impl_->localEvents[slot] = event;
    impl_->localEpochs[slot] = epoch;
    impl_->localWritten_.fetch_add (1, std::memory_order_release);
    return true;
}

void SolsticeAudioProcessor::stopLocalNote (
    const int channel,
    const int note,
    const int velocity) noexcept
{
    if (channel < 1 || channel > 16 || note < 0 || note > 127
        || velocity < 0 || velocity > 127)
        return;
    const auto epoch =
        impl_->resetRevision_.load (std::memory_order_acquire);
    const auto scope = impl_->localReleaseFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0)
        return;
    auto& release =
        impl_->localReleases[static_cast<std::size_t> (
            scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
    release.event.bytes = {
        static_cast<std::uint8_t> (0x80 | (channel - 1)),
        static_cast<std::uint8_t> (note),
        static_cast<std::uint8_t> (velocity)};
    release.event.size = 3;
    release.event.local = true;
    release.after =
        impl_->localWritten_.load (std::memory_order_acquire);
    release.epoch = epoch;
}

std::size_t SolsticeAudioProcessor::readPlayedMidi (
    PluginMidiEvent* const out,
    const std::size_t capacity,
    bool& overflow) noexcept
{
    overflow = impl_->playedOverflow.exchange (
        false, std::memory_order_acq_rel);
    const auto scope = impl_->playedFifo.read (static_cast<int> (std::min (
        capacity,
        static_cast<std::size_t> (impl_->playedFifo.getNumReady()))));
    std::size_t count = 0;
    const auto copy = [&] (const int start, const int size)
    {
        for (int index = start; index < start + size; ++index)
            out[count++] = impl_->playedEvents[static_cast<std::size_t> (index)];
    };
    copy (scope.startIndex1, scope.blockSize1);
    copy (scope.startIndex2, scope.blockSize2);
    return count;
}

synth::PerformanceActivity SolsticeAudioProcessor::performanceActivity() const noexcept
{
    return impl_->activity.read();
}

bool SolsticeAudioProcessor::readOutput (
    synth::LiveOutputSnapshot& out) noexcept
{
    return impl_->capture.read (out);
}

bool SolsticeAudioProcessor::readLiveDestination (
    synth::LiveDestinationSnapshot& out) noexcept
{
    return impl_->destinations.read (out);
}

bool SolsticeAudioProcessor::readSources (synth::LiveSourceSnapshot& out) noexcept
{
    return impl_->sources.read (out);
}

synth::LiveDestinationStamp SolsticeAudioProcessor::liveDestinationStamp() const noexcept
{
    return {impl_->requestedRevision_.load (std::memory_order_acquire),
            impl_->resetRevision_.load (std::memory_order_acquire)};
}

void SolsticeAudioProcessor::stopNotes() noexcept
{
    impl_->resetRevision_.fetch_add (1, std::memory_order_acq_rel);
}

editor::EditorController& SolsticeAudioProcessor::editorController()
{
    if (editorController_ != nullptr)
        return *editorController_;

    editorEngine_ = std::make_unique<PluginEditorEngine> (*this);
    editor::EditorPlatform platform;
    platform.profile = editor::ShellProfile::Plugin;
    platform.content = editor::standardContentRoots();
    const auto documents = win::knownFolder (win::KnownFolder::Documents);
    platform.paths = editor::standardEditorPaths (pluginUserPresets (
        solsticeSettingsFile(),
        documents.status.ok
            ? documents.path
            : std::filesystem::path (
                  juce::File::getSpecialLocation (
                      juce::File::userDocumentsDirectory)
                      .getFullPathName()
                      .toWideCharPointer())));
    platform.reveal = [] (const std::filesystem::path& path)
    {
        juce::File (juce::String (path.wstring().c_str())).revealToUser();
    };
    platform.openUrl = [] (const std::string& url)
    {
        juce::URL (juce::String::fromUTF8 (url.c_str()))
            .launchInDefaultBrowser();
    };
    editorController_ = std::make_unique<editor::EditorController> (
        *editorEngine_, std::move (platform));
    editorEngine_->setRestoreCallback ([this]
    {
        editorEngine_->showProcessorPreset (*editorController_);
    });
    editorEngine_->showProcessorPreset (*editorController_);
    return *editorController_;
}

bool SolsticeAudioProcessor::retryPreset()
{
    const auto bytes = impl_->requestedPreset();
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            getParameters()[static_cast<int> (index)]);
    return impl_->loadPreset (bytes, parameters);
}

void SolsticeAudioProcessor::setMpeLayout (const PluginMpeLayout& layout)
{
    PluginMpeLayout copy = layout;
    if (copy.mode < PluginMpeMode::Standard
        || copy.mode > PluginMpeMode::Upper)
        copy.mode = PluginMpeMode::Lower;
    copy.memberChannels = std::clamp (
        copy.memberChannels, 1, 15);
    if (copy.notes.valid())
        impl_->setMpe (copy);
}

void SolsticeAudioProcessor::setQuarterTones (const bool enabled)
{
    impl_->setQuarterTones (enabled);
}

bool SolsticeAudioProcessor::quarterTones() const
{
    return impl_->getQuarterTones();
}

bool SolsticeAudioProcessor::setTuning (
    const synth::TuningSettings& settings) noexcept
{
    return impl_->setTuning (settings);
}

bool SolsticeAudioProcessor::setStoredTuning (
    const synth::TuningSettings& settings) noexcept
{
    return impl_->setStoredTuning (settings);
}

synth::TuningSettings SolsticeAudioProcessor::tuning() const
{
    return impl_->getTuning();
}

void SolsticeAudioProcessor::setCompilePublishHookForTesting (
    std::function<void (std::uint64_t)> hook)
{
    impl_->setCompilePublishHookForTesting (std::move (hook));
}

void SolsticeAudioProcessor::setDocumentCommitHookForTesting (
    std::function<void (std::uint64_t)> hook)
{
    impl_->setDocumentCommitHookForTesting (std::move (hook));
}

void SolsticeAudioProcessor::setAfterLocalCollectionHookForTesting (
    std::function<void()> hook)
{
    impl_->afterLocalCollectionHookForTesting_ = std::move (hook);
}

bool SolsticeAudioProcessor::candidateReadyForTesting() const noexcept
{
    return impl_->candidateReadyForTesting();
}

std::size_t
SolsticeAudioProcessor::processedDawMidiEventCountForTesting()
    const noexcept
{
    return impl_->processedDawMidiEventCount_.load (
        std::memory_order_relaxed);
}

std::size_t
SolsticeAudioProcessor::processedLocalMidiEventCountForTesting()
    const noexcept
{
    return impl_->processedLocalMidiEventCount_.load (
        std::memory_order_relaxed);
}

bool SolsticeAudioProcessor::
    mergedDawBeforeLocalAtEqualOffsetForTesting() const noexcept
{
    return impl_->mergedDawBeforeLocalAtEqualOffset_.load (
        std::memory_order_relaxed);
}

PluginEditorState SolsticeAudioProcessor::editorState()
{
    return impl_->editorSnapshot();
}

const juce::String SolsticeAudioProcessor::getName() const
{
    return "Solstice";
}

void SolsticeAudioProcessor::prepareToPlay (
    const double sampleRate, const int)
{
    impl_->prepare (sampleRate);
}

void SolsticeAudioProcessor::releaseResources()
{
    impl_->prepared.store (false, std::memory_order_release);
    reset();
}

void SolsticeAudioProcessor::reset()
{
    impl_->resetCurrent();
}

bool SolsticeAudioProcessor::isBusesLayoutSupported (
    const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet().isDisabled()
        && layouts.getMainOutputChannelSet()
               == juce::AudioChannelSet::stereo();
}

void SolsticeAudioProcessor::processBlock (
    juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            getParameters()[static_cast<int> (index)]);
    synth::PerformanceTransport transport;
    if (const auto* clock = getPlayHead())
        if (const auto position = clock->getPosition())
        {
            const auto bpm = position->getBpm();
            const bool validTempo = bpm && std::isfinite (*bpm) && *bpm > 0.0;
            if (validTempo)
                impl_->lastHostTempoBpm = *bpm;
            // A DAW grid start needs a running transport, its beat position and a valid tempo.
            if (const auto ppq = position->getPpqPosition())
                transport = {position->getIsPlaying() && validTempo && std::isfinite (*ppq),
                             *ppq, validTempo ? *bpm : 0.0};
        }
    const auto internal = impl_->internalBpm.load (std::memory_order_relaxed);
    const auto tempo = internal > 0.0F ? internal : impl_->lastHostTempoBpm;
    impl_->processBlock (buffer, midi, parameters, getSampleRate(), tempo, transport);
}

bool SolsticeAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* SolsticeAudioProcessor::createEditor()
{
    return new SolsticeAudioProcessorEditor (*this, editorController());
}

bool SolsticeAudioProcessor::acceptsMidi() const
{
    return true;
}

bool SolsticeAudioProcessor::producesMidi() const
{
    return false;
}

bool SolsticeAudioProcessor::isMidiEffect() const
{
    return false;
}

double SolsticeAudioProcessor::getTailLengthSeconds() const
{
    return conservativeTailSeconds;
}

int SolsticeAudioProcessor::getNumPrograms()
{
    return 1;
}

int SolsticeAudioProcessor::getCurrentProgram()
{
    return 0;
}

void SolsticeAudioProcessor::setCurrentProgram (int)
{
}

const juce::String SolsticeAudioProcessor::getProgramName (int)
{
    return "Solstice";
}

void SolsticeAudioProcessor::changeProgramName (
    int, const juce::String&)
{
}

void SolsticeAudioProcessor::getStateInformation (
    juce::MemoryBlock& destination)
{
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            getParameters()[static_cast<int> (index)]);
    const auto bytes = impl_->getState (parameters);
    destination.replaceAll (bytes.data(), bytes.size());
}

void SolsticeAudioProcessor::setStateInformation (
    const void* data, const int sizeInBytes)
{
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            getParameters()[static_cast<int> (index)]);
    impl_->setState (
        data, static_cast<std::size_t> (std::max (0, sizeInBytes)),
        parameters);
}

} // namespace solstice::plugin
