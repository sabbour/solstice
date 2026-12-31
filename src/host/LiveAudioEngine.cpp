#include "LiveAudioEngine.h"

#include "HostSession.h"
#include "LocalAssetResolver.h"
#include "PresetProcessorAdapter.h"
#include "RuntimePreset.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace solstice::host
{
void LiveAudioEngine::setPerformance (
    const std::array<float, 5>&, const float) noexcept
{
}

void LiveAudioEngine::setPerformanceConfig (const synth::PerformanceConfig&) noexcept
{
}

void LiveAudioEngine::setStandaloneTempo(double) noexcept
{
}

void LiveAudioEngine::setMidiLayout (const synth::MidiChannelLayout&) noexcept
{
}

bool LiveAudioEngine::setTuning (const synth::TuningSettings&) noexcept
{
    return false;
}

void LiveAudioEngine::setQuarterTones (
    const bool enabled, const std::uint64_t modeRevision) noexcept
{
    (void) setTuning (synth::makeTuningSettings (
        enabled ? synth::TuningMode::QuarterToneKeys : synth::TuningMode::Standard,
        0, modeRevision));
}

void LiveAudioEngine::processBlockWithLocal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
    const synth::AdditionalMidiEvent*, std::size_t, const synth::TuningSettings*) noexcept
{
    processBlock (buffer, midi);
}

void LiveAudioEngine::inheritFrom (LiveAudioEngine&) noexcept
{
}

namespace
{
void releaseEngine (
    std::unique_ptr<LiveAudioEngine>& engine) noexcept
{
    if (engine == nullptr)
        return;
    try
    {
        engine->release();
    }
    catch (...)
    {
    }
    engine.reset();
}
}

LiveAudioEngineHandoff::~LiveAudioEngineHandoff()
{
    clear();
}

void LiveAudioEngineHandoff::start(
    std::unique_ptr<LiveAudioEngine> engine,
    const std::uint64_t generation)
{
    clear();
    activeOwner_ = std::move(engine);
    active_.store(activeOwner_.get(), std::memory_order_release);
    generation_.store(generation, std::memory_order_release);
}

std::string LiveAudioEngineHandoff::publish(
    std::unique_ptr<LiveAudioEngine> engine,
    const std::uint64_t generation)
{
    if (engine == nullptr || generation == 0)
        return "The live audio candidate is invalid.";
    if (activeOwner_ == nullptr)
    {
        releaseEngine (engine);
        return "Live audio is not open.";
    }
    if (candidateOwner_ != nullptr)
    {
        releaseEngine (engine);
        return "A live audio candidate is already waiting.";
    }
    if (generation <= generation_.load(std::memory_order_acquire))
    {
        releaseEngine (engine);
        return "The live audio state generation is stale.";
    }
    candidateOwner_ = std::move(engine);
    candidateGeneration_.store(generation, std::memory_order_release);
    candidate_.store(candidateOwner_.get(), std::memory_order_release);
    return {};
}

LiveAudioEngine* LiveAudioEngineHandoff::blockEntry() noexcept
{
    if (auto* next =
            candidate_.exchange(nullptr, std::memory_order_acq_rel))
    {
        const auto generation =
            candidateGeneration_.load(std::memory_order_acquire);
        if (auto* previous = active_.load(std::memory_order_acquire))
            next->inheritFrom(*previous);
        active_.store(next, std::memory_order_release);
        generation_.store(generation, std::memory_order_release);
    }
    return active_.load(std::memory_order_acquire);
}

bool LiveAudioEngineHandoff::accept(
    const std::uint64_t generation) noexcept
{
    if (candidateOwner_ == nullptr
        || candidateGeneration_.load(std::memory_order_acquire) != generation
        || candidate_.load(std::memory_order_acquire) != nullptr
        || active_.load(std::memory_order_acquire) != candidateOwner_.get())
        return false;
    auto retired = std::move (activeOwner_);
    activeOwner_ = std::move(candidateOwner_);
    releaseEngine (retired);
    candidateGeneration_.store(0, std::memory_order_release);
    return true;
}

bool LiveAudioEngineHandoff::reject(
    const std::uint64_t generation) noexcept
{
    if (candidateOwner_ == nullptr
        || candidateGeneration_.load(std::memory_order_acquire)
               != generation
        || candidate_.exchange (nullptr, std::memory_order_acq_rel)
               != candidateOwner_.get())
        return false;
    auto rejected = std::move (candidateOwner_);
    releaseEngine (rejected);
    candidateGeneration_.store (0, std::memory_order_release);
    return true;
}

std::uint64_t LiveAudioEngineHandoff::generation() const noexcept
{
    return generation_.load(std::memory_order_acquire);
}

bool LiveAudioEngineHandoff::recordReset(
    const std::uint64_t generation) noexcept
{
    auto current = generation_.load (std::memory_order_acquire);
    while (generation >= current)
    {
        if (generation_.compare_exchange_weak (
                current, generation,
                std::memory_order_acq_rel,
                std::memory_order_acquire))
            return true;
    }
    return false;
}

LiveAudioEngine* LiveAudioEngineHandoff::active() const noexcept
{
    return active_.load(std::memory_order_acquire);
}

LiveAudioEngine* LiveAudioEngineHandoff::pending() const noexcept
{
    return candidate_.load(std::memory_order_acquire);
}

void LiveAudioEngineHandoff::clear() noexcept
{
    candidate_.store(nullptr, std::memory_order_release);
    active_.store(nullptr, std::memory_order_release);
    releaseEngine (candidateOwner_);
    releaseEngine (activeOwner_);
    generation_.store(0, std::memory_order_release);
    candidateGeneration_.store(0, std::memory_order_release);
}

class HostSessionEngine final : public LiveAudioEngine
{
public:
    explicit HostSessionEngine (HostSession& sessionIn)
        : session (std::shared_ptr<HostSession>(
              &sessionIn, [](HostSession*) {}))
    {
    }

    explicit HostSessionEngine (
        std::shared_ptr<HostSession> sessionIn)
        : session (std::move (sessionIn))
    {
    }

    ~HostSessionEngine() override
    {
        try
        {
            release();
        }
        catch (...)
        {
        }
    }

    void prepare (const double sampleRate, const int maximumBlockSize) override
    {
        auto* processor = session != nullptr
            ? session->audioProcessor() : nullptr;
        if (processor == nullptr)
            throw std::runtime_error ("Host session is not loaded.");
        session->setLive (true);
        prepared = true;
        processor->prepareToPlay (sampleRate, maximumBlockSize);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi) noexcept override
    {
        if (session == nullptr)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        auto* processor = session->audioProcessor();
        if (processor == nullptr)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        try
        {
            processor->processBlock (buffer, midi);
        }
        catch (...)
        {
            buffer.clear();
            midi.clear();
        }
    }

    void reset() noexcept override
    {
        if (session == nullptr)
            return;
        if (auto* processor = session->audioProcessor())
        {
            try
            {
                processor->reset();
            }
            catch (...)
            {
            }
        }
    }

    void release() override
    {
        if (session == nullptr)
            return;
        if (prepared)
        {
            auto* processor = session->audioProcessor();
            if (processor != nullptr)
            {
                processor->releaseResources();
                // Offline renders use the fixed session format. Without this, Equator2 renders silence.
                processor->prepareToPlay (HostSession::sampleRate, session->offlineBlockSize);
            }
        }
        prepared = false;
        session->setLive (false);
    }

private:
    std::shared_ptr<HostSession> session;
    bool prepared = false;
};

namespace
{
double nativeSampleRate (const double sampleRate) noexcept
{
    return std::isfinite (sampleRate) && sampleRate >= 1.0 && sampleRate <= 384000.0
        ? sampleRate : 48000.0;
}

class PresetProcessorEngine final : public LiveAudioEngine
{
public:
    PresetProcessorEngine (
        std::unique_ptr<synth::LocalAssetResolver> resolverIn,
        synth::RuntimePreset presetIn,
        const double sampleRateIn)
        : resolver (std::move (resolverIn)),
          preset (std::move (presetIn)),
          sampleRate (nativeSampleRate (sampleRateIn)),
          processor (std::make_unique<synth::PresetProcessor> (preset, sampleRate)),
          adapter (std::make_unique<synth::PresetProcessorAdapter> (*processor))
    {
        for (std::size_t index = 0; index < macros.size(); ++index)
            macros[index].store (
                preset.macroDefaults[index], std::memory_order_release);
    }

    void prepare (const double requestedRate, const int) override
    {
        const auto nextRate = nativeSampleRate (requestedRate);
        if (nextRate == sampleRate)
            return;
        std::optional<synth::RuntimePreset> safe;
        std::size_t limited = 0;
        if (! synth::planSimpleDelayStorage (preset.effects, nextRate).valid)
        {
            safe = preset;
            limited = synth::limitDelayStorage (safe->effects, nextRate);
        }
        auto next = std::make_unique<synth::PresetProcessor> (safe ? *safe : preset, nextRate);
        auto nextAdapter = std::make_unique<synth::PresetProcessorAdapter> (*next);
        adapter = std::move (nextAdapter);
        processor = std::move (next);
        sampleRate = nextRate;
        limitedSlot.store(limited, std::memory_order_release);
    }

    std::size_t delayStorageLimitedSlot() const noexcept override
    {
        return limitedSlot.load(std::memory_order_acquire);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi) noexcept override
    {
        processBlockWithLocal (buffer, midi, nullptr, 0, nullptr);
    }

    bool nativeMidi() const noexcept override { return true; }

    void performanceActivity (synth::PerformanceActivity& out) const noexcept override
    {
        processor->performanceActivity (out);
    }

    void liveDestination (synth::LiveDestinationValue& out) const noexcept override
    {
        out = adapter->liveDestination();
    }

    bool liveSources (synth::LiveSourceSnapshot& out) noexcept override
    {
        return adapter->liveSources (out);
    }

    void processBlockWithLocal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
        const synth::AdditionalMidiEvent* local, const std::size_t count,
        const synth::TuningSettings* blockTuning) noexcept override
    {
        synth::PerformanceSnapshot performance {
            macros[0].load (std::memory_order_acquire),
            macros[1].load (std::memory_order_acquire),
            macros[2].load (std::memory_order_acquire),
            macros[3].load (std::memory_order_acquire),
            macros[4].load (std::memory_order_acquire),
            master.load (std::memory_order_acquire), true};
        (void) performanceConfig.read (performance.config);
        performance.tempoBpm = tempo.load (std::memory_order_acquire);
        performance.hasTuning = tuning.read (performance.tuning);
        if (blockTuning != nullptr)
        {
            performance.tuning = *blockTuning;
            performance.hasTuning = true;
        }
        const auto packed = layout.load (std::memory_order_acquire);
        adapter->processBlock (buffer, midi, performance,
            {static_cast<synth::MidiChannelMode> (packed / 16), packed % 16}, local, count);
    }

    void setMidiLayout (const synth::MidiChannelLayout& value) noexcept override
    {
        layout.store (static_cast<int> (value.mode) * 16 + value.members(), std::memory_order_release);
    }

    bool setTuning (const synth::TuningSettings& settings) noexcept override
    {
        return tuning.publish (settings);
    }

    void reset() noexcept override
    {
        adapter->reset();
    }

    void release() override
    {
    }

    void inheritFrom (LiveAudioEngine& previous) noexcept override
    {
        if (auto* native = dynamic_cast<PresetProcessorEngine*> (&previous))
        {
            synth::PerformanceConfig config;
            if (native->performanceConfig.read (config))
                (void) performanceConfig.publish (config);
            if (!tempoSet.load(std::memory_order_acquire))
                tempo.store (native->tempo.load (std::memory_order_acquire), std::memory_order_release);
            processor->adoptVoicesFrom (*native->processor);
        }
    }

    void setPerformance (
        const std::array<float, 5>& values, const float level) noexcept override
    {
        for (std::size_t index = 0; index < macros.size(); ++index)
            macros[index].store (
                std::isfinite (values[index])
                    ? std::clamp (values[index], 0.0F, 1.0F)
                    : 0.0F,
                std::memory_order_release);
        master.store (
            std::isfinite (level)
                ? std::clamp (level, 0.0F, 1.0F)
                : nativeUnityMaster,
            std::memory_order_release);
    }

    void setPerformanceConfig (const synth::PerformanceConfig& config) noexcept override
    {
        (void) performanceConfig.publish (config);
    }

    void setStandaloneTempo(const double value) noexcept override
    {
        if (std::isfinite(value))
        {
            tempo.store(std::clamp(value, 30.0, 240.0), std::memory_order_release);
            tempoSet.store(true, std::memory_order_release);
        }
    }

private:
    std::unique_ptr<synth::LocalAssetResolver> resolver;
    synth::RuntimePreset preset;
    double sampleRate;
    std::atomic<std::size_t> limitedSlot {0};
    std::unique_ptr<synth::PresetProcessor> processor;
    std::unique_ptr<synth::PresetProcessorAdapter> adapter;
    std::array<std::atomic<float>, 5> macros {
        0.0F, 0.0F, 0.0F, 0.0F, 0.0F};
    std::atomic<float> master {nativeUnityMaster};
    synth::PerformanceConfigBuffer performanceConfig;
    std::atomic<double> tempo { 120.0 };
    std::atomic<bool> tempoSet { false };
    synth::TuningSettingsBuffer tuning;
    std::atomic<int> layout {static_cast<int> (synth::MidiChannelMode::Standard) * 16 + 15};
};

LiveAudioEngineResult compileWithResolver (
    const preset::PresetDocument& document,
    const double sampleRate,
    std::unique_ptr<synth::LocalAssetResolver> resolver,
    std::vector<std::string>* missingAssets = nullptr,
    std::uint32_t seed = 0)
{
    try
    {
        auto compiled = synth::compileRuntimePreset (document, *resolver, nativeSampleRate (sampleRate));
        if (! compiled.preset)
        {
            if (missingAssets != nullptr)
                for (const auto& diagnostic : compiled.diagnostics)
                    if (diagnostic.error == synth::RuntimePresetError::MissingAsset
                        && ! diagnostic.assetId.empty())
                        missingAssets->push_back (diagnostic.assetId);
            return {nullptr, compiled.errorMessage (document)};
        }
        if (seed != 0)
            for (auto& source : compiled.preset->sources)
                source.config.noiseSeedSalt ^= seed;
        return {
            std::make_unique<PresetProcessorEngine> (
                std::move (resolver), std::move (*compiled.preset), sampleRate),
            {}};
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The Solstice preset cannot compile: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The Solstice preset cannot compile."};
    }
}

// The standard catalog scan takes seconds, so all native compiles share one scan.
struct SharedCatalog
{
    std::mutex mutex;
    std::shared_ptr<synth::LocalAssetCatalog> catalog;
};

SharedCatalog& sharedCatalog()
{
    static SharedCatalog shared;
    return shared;
}
} // namespace

std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    HostSession& session)
{
    return std::make_unique<HostSessionEngine> (session);
}

std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    std::shared_ptr<HostSession> session)
{
    return std::make_unique<HostSessionEngine> (std::move (session));
}

LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    const double sampleRate)
{
    return compilePresetEngine (document, sampleRate, 0);
}

LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    const double sampleRate,
    const std::uint32_t seed)
{
    try
    {
        auto& shared = sharedCatalog();
        std::shared_ptr<synth::LocalAssetCatalog> catalog;
        {
            const std::lock_guard lock {shared.mutex};
            if (shared.catalog == nullptr)
                shared.catalog = std::make_shared<synth::LocalAssetCatalog>();
            catalog = shared.catalog;
        }
        std::vector<std::string> missing;
        auto result = compileWithResolver (
            document, sampleRate,
            std::make_unique<synth::LocalAssetResolver> (catalog), &missing, seed);
        if (result.ok() || missing.empty())
            return result;

        // A later install can make the same preset valid on an explicit retry.
        {
            const std::lock_guard lock {shared.mutex};
            if (shared.catalog == catalog)
                shared.catalog = std::make_shared<synth::LocalAssetCatalog>();
            catalog = shared.catalog;
        }
        return compileWithResolver (
            document, sampleRate,
            std::make_unique<synth::LocalAssetResolver> (std::move (catalog)), nullptr, seed);
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The local asset catalog cannot open: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The local asset catalog cannot open."};
    }
}

LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    const double sampleRate,
    std::vector<std::filesystem::path> wavetableRoots,
    std::vector<std::filesystem::path> instrumentRoots)
{
    try
    {
        return compileWithResolver (
            document, sampleRate,
            std::make_unique<synth::LocalAssetResolver> (
                std::move (wavetableRoots), std::move (instrumentRoots)));
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The local asset catalog cannot open: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The local asset catalog cannot open."};
    }
}
} // namespace solstice::host
