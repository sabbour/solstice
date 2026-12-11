#include "SolsticeAudioProcessor.h"

#include "LocalAssetResolver.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "RuntimePreset.h"

#include <algorithm>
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
#include <thread>
#include <utility>

namespace solstice::plugin
{
namespace
{
constexpr double initialSampleRate = 48000.0;
constexpr double conservativeTailSeconds = 60.0;

std::string compileError (const synth::RuntimePresetResult& result)
{
    if (result.diagnostics.empty())
        return "The Solstice preset cannot compile.";
    const auto& first = result.diagnostics.front();
    std::string message = "The Solstice preset cannot compile";
    if (first.source != 0)
        message += " for source " + std::to_string (first.source);
    else if (first.effectSlot != 0)
        message += " for effect " + std::to_string (first.effectSlot);
    else if (first.route != 0)
        message += " for route " + std::to_string (first.route);
    message += ".";
    if (first.error == synth::RuntimePresetError::MissingAsset)
        message += " The asset " + first.assetId + " is unavailable.";
    return message;
}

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
    set ("Output to FX 1 Mixer Gain", "0");
    set ("Output to FX 2 Mixer Gain", "0");
    set ("Output to Dry Mixer Gain", "1");
    set ("Amp Envelope Release", "0.2");
    auto bytes = preset::emitCanonical (
        source, "00000000000000000000000000000042");
    const auto start = bytes.find ("<MODMATRIX>");
    const auto end = bytes.find ("</MODMATRIX>", start);
    if (start == std::string::npos || end == std::string::npos)
        throw std::runtime_error (
            "The Solstice baseline modulation matrix is missing.");
    bytes.replace (
        start + std::string_view {"<MODMATRIX>"}.size(),
        end - start - std::string_view {"<MODMATRIX>"}.size(),
        "\r\n");
    return bytes;
}

std::string presetUuid (const std::string& bytes)
{
    const auto parsed = preset::parse (bytes);
    if (! parsed.valid())
        return {};
    return parsed.document->uuid().value;
}

std::array<float, 5> presetMacroValues (const std::string& bytes)
{
    std::array<float, 5> values {};
    const auto parsed = preset::parse (bytes);
    if (! parsed.valid())
        return values;
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        const auto id = "Macro " + std::to_string (index + 1);
        const auto found = std::find_if (
            parsed.document->parameters().begin(),
            parsed.document->parameters().end(),
            [&] (const preset::ParameterRecord& parameter)
            { return parameter.id == id; });
        if (found == parsed.document->parameters().end())
            continue;
        const auto& token = found->value.value;
        float value = 0.0F;
        const auto converted = std::from_chars (
            token.data(), token.data() + token.size(), value);
        if (converted.ec == std::errc {}
            && converted.ptr == token.data() + token.size()
            && std::isfinite (value))
            values[index] = std::clamp (value, 0.0F, 1.0F);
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
        adapter.reset();
        processor.reset();
        processor = std::make_unique<synth::PresetProcessor> (
            runtime, sampleRate);
        adapter = std::make_unique<synth::PresetProcessorAdapter> (
            *processor);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi,
        const synth::PerformanceSnapshot& performance,
        const synth::MidiChannelLayout& layout) noexcept
    {
        adapter->processBlock (buffer, midi, performance, layout);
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
        if (! parsed.valid())
        {
            error = "The Solstice preset is not valid.";
            return nullptr;
        }
        auto resolver = std::make_unique<synth::LocalAssetResolver>(
            std::vector<std::filesystem::path>{},
            std::vector<std::filesystem::path>{});
        auto compiled = synth::compileRuntimePreset (
            *parsed.document, *resolver);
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
                *parsed.document, *resolver);
        }
        if (! compiled.preset)
        {
            error = compileError (compiled);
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
        updateMpeLayout (state.mpe);
        std::string compileMessage;
        active = compilePreset (
            state.acceptedPreset, sampleRate, false, compileMessage);
        if (active == nullptr)
            throw std::runtime_error (compileMessage);
        activePointer.store (active.get(), std::memory_order_release);
        worker_ = std::thread (&Impl::workerLoop, this);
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
        worker_.join();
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

    bool adoptPendingNow()
    {
        if (auto* adopted =
                adoptedPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
        {
            std::unique_ptr<ReadyCandidate> envelope (adopted);
            auto retired = std::move (active);
            active = std::move (envelope->candidate);
            active->prepare (sampleRate);
            activePointer.store (active.get(), std::memory_order_release);
            state.acceptedPreset = active->bytes;
            return true;
        }
        if (auto* ready =
                readyPointer_.exchange (
                    nullptr, std::memory_order_acq_rel))
        {
            std::unique_ptr<ReadyCandidate> envelope (ready);
            auto retired = std::move (active);
            active = std::move (envelope->candidate);
            active->prepare (sampleRate);
            activePointer.store (active.get(), std::memory_order_release);
            state.acceptedPreset = active->bytes;
            return true;
        }
        return false;
    }

    std::uint64_t requestCompile (
        std::string requested,
        std::string fallback = {})
    {
        retireAdopted();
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
                completedRevision_.store (
                    request.revision, std::memory_order_release);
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
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        opaqueState.clear();
        state.requestedPreset = bytes;
        const auto values = presetMacroValues (state.requestedPreset);
        for (std::size_t index = 0; index < values.size(); ++index)
            parameters[index]->setValueNotifyingHost (values[index]);
        requestCompile (std::move (bytes));
        return true;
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
        const std::array<juce::AudioParameterFloat*, 6>& parameters) noexcept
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
        const synth::PerformanceSnapshot performance {
            parameters[0]->get(),
            parameters[1]->get(),
            parameters[2]->get(),
            parameters[3]->get(),
            parameters[4]->get(),
            parameters[5]->get()};
        if (auto* engine =
                activePointer.load (std::memory_order_acquire))
        {
            const auto resetRevision =
                resetRevision_.load (std::memory_order_acquire);
            if (resetRevision != appliedResetRevision_)
            {
                static_cast<PreparedPreset*> (engine)->reset();
                appliedResetRevision_ = resetRevision;
            }
            static_cast<PreparedPreset*> (engine)->processBlock (
                buffer,
                midi,
                performance,
                {
                    static_cast<synth::MidiChannelMode> (
                        mpeMode.load (std::memory_order_acquire)),
                    mpeMembers.load (std::memory_order_acquire)
                });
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

    void syncPerformance (
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        for (std::size_t index = 0; index < parameters.size(); ++index)
            state.performance[index] = parameters[index]->get();
    }

    void restoreParameters (
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        for (std::size_t index = 0; index < parameters.size(); ++index)
            parameters[index]->setValueNotifyingHost (
                state.performance[index]);
    }

    void cancelPending (std::string message)
    {
        {
            std::lock_guard<std::mutex> lock (workerMutex_);
            ++requestedRevisionValue_;
            requestedRevision_.store (
                requestedRevisionValue_, std::memory_order_release);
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

    void makeInitialStateSilent()
    {
        if (prepared.load (std::memory_order_acquire))
            return;
        activePointer.store (nullptr, std::memory_order_release);
        active.reset();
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
            opaqueState = decoded.opaque;
            makeInitialStateSilent();
            return;
        }
        if (! decoded.valid())
        {
            opaqueState.clear();
            cancelPending (decoded.error);
            makeInitialStateSilent();
            return;
        }

        const auto restored = decoded.state;
        retireAdopted();
        state.requestedPreset = restored.requestedPreset;
        state.acceptedPreset =
            prepared.load (std::memory_order_acquire)
                ? active != nullptr
                    ? active->bytes
                    : std::string {}
                : restored.acceptedPreset;
        state.performance = restored.performance;
        state.mpe = restored.mpe;
        updateMpeLayout (state.mpe);
        restoreParameters (parameters);
        opaqueState.clear();
        const auto revision = requestCompile (
            restored.requestedPreset, restored.acceptedPreset);
        if (! prepared.load (std::memory_order_acquire))
        {
            waitForRevision (revision);
            if (! adoptPendingNow())
                makeInitialStateSilent();
        }
    }

    std::vector<std::uint8_t> getState (
        const std::array<juce::AudioParameterFloat*, 6>& parameters)
    {
        retireAdopted();
        if (! opaqueState.empty())
            return opaqueState;
        syncPerformance (parameters);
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
        return {
            presetUuid (state.requestedPreset),
            active != nullptr ? active->uuid : std::string {},
            std::move (editorError),
            state.mpe,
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
        mpeMode.store (static_cast<int> (mode), std::memory_order_release);
        mpeMembers.store (
            std::clamp (layout.memberChannels, 1, 15),
            std::memory_order_release);
    }

    void setCompilePublishHookForTesting (
        std::function<void (std::uint64_t)> hook)
    {
        std::lock_guard<std::mutex> lock (workerMutex_);
        beforePublishForTesting_ = std::move (hook);
    }

    bool candidateReadyForTesting() const noexcept
    {
        return readyPointer_.load (std::memory_order_acquire) != nullptr;
    }

    PluginState state;
    std::vector<std::uint8_t> opaqueState;
    std::string error;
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
    std::atomic<int> mpeMode {
        static_cast<int> (synth::MidiChannelMode::Lower)};
    std::atomic<int> mpeMembers {15};
    double sampleRate = initialSampleRate;
    std::mutex workerMutex_;
    std::condition_variable workerWake_;
    std::condition_variable workerDone_;
    std::optional<CompileRequest> queued_;
    bool workerStopping_ = false;
    std::uint64_t requestedRevisionValue_ = 0;
    std::function<void (std::uint64_t)> beforePublishForTesting_;
    std::thread worker_;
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

bool SolsticeAudioProcessor::loadPresetBytes (std::string bytes)
{
    std::array<juce::AudioParameterFloat*, 6> parameters {};
    for (std::size_t index = 0; index < parameters.size(); ++index)
        parameters[index] = static_cast<juce::AudioParameterFloat*> (
            getParameters()[static_cast<int> (index)]);
    return impl_->loadPreset (std::move (bytes), parameters);
}

bool SolsticeAudioProcessor::retryPreset()
{
    const auto bytes = impl_->state.requestedPreset;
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
    impl_->state.mpe = copy;
    impl_->updateMpeLayout (copy);
}

void SolsticeAudioProcessor::setCompilePublishHookForTesting (
    std::function<void (std::uint64_t)> hook)
{
    impl_->setCompilePublishHookForTesting (std::move (hook));
}

bool SolsticeAudioProcessor::candidateReadyForTesting() const noexcept
{
    return impl_->candidateReadyForTesting();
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
    impl_->processBlock (buffer, midi, parameters);
}

bool SolsticeAudioProcessor::hasEditor() const
{
    return false;
}

juce::AudioProcessorEditor* SolsticeAudioProcessor::createEditor()
{
    return nullptr;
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
