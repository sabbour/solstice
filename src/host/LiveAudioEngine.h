#pragma once

#include "../synth/PerformanceConfig.h"
#include "../synth/PresetProcessorAdapter.h"
#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::host
{
class HostSession;

/** Normalized native master position where 2 * mixerGain (position) is 1. */
inline constexpr float nativeUnityMaster = 0.66048354F;

/**
 * One prepared live audio engine. The owner calls prepare, release, and reset
 * on the control thread. The audio callback calls processBlock only. The
 * owner destroys the engine after callbacks stop using it. Engine calls
 * propagate preparation and release failures through exceptions.
 */
class LiveAudioEngine
{
public:
    virtual ~LiveAudioEngine() = default;

    /**
     * Control thread. Prepares all audio state. The native engine disables delay
     * slots that exceed its budget at the new rate and reports the first slot below.
     */
    virtual void prepare (double sampleRate, int maximumBlockSize) = 0;

    /** Control thread. Returns the first disabled delay slot, or zero. Slots 13 to 16 name performance pads. */
    [[nodiscard]] virtual std::size_t delayStorageLimitedSlot() const noexcept { return 0; }

    /** Audio thread. Produces one output block without allocation. */
    virtual void processBlock (
        juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept = 0;

    /** Control thread. Clears voices and effect state. */
    virtual void reset() noexcept = 0;

    /**
     * Control thread. Stores live normalized controls for the next block.
     * A foreign engine can ignore this call. It cannot throw.
     */
    virtual void setPerformance (
        const std::array<float, 5>& macros, float master) noexcept;

    /** Control thread. Stores native note and pad settings. A foreign engine ignores them. */
    virtual void setPerformanceConfig (const synth::PerformanceConfig& config) noexcept;

    /** Control thread. Stores standalone native BPM. The foreign engine ignores it. Invalid values are ignored. */
    virtual void setStandaloneTempo(double value) noexcept;

    /** Control thread. Stores the native MIDI layout. Foreign engines ignore it. */
    virtual void setMidiLayout (const synth::MidiChannelLayout& layout) noexcept;
    /**
     * Control thread. Stores one coherent resolved pitch table for the next block.
     * A foreign engine ignores it. Invalid values return false.
     */
    virtual bool setTuning (const synth::TuningSettings& settings) noexcept;
    /**
     * Control thread, one writer. Stores the Quarter tones switch and its change revision for
     * the next block. The native engine applies it to new strikes, and held
     * notes keep their offsets. A new revision clears the CC 119 selections.
     * A foreign engine ignores it. It cannot fail or allocate.
     */
    virtual void setQuarterTones (bool enabled, std::uint64_t modeRevision) noexcept;
    /** Audio thread, after a block. Copies what the native note tools play. A foreign engine reports nothing. */
    virtual void performanceActivity (synth::PerformanceActivity& out) const noexcept { out = {}; }
    /**
     * Audio thread, after a block. Copies the live destination value of the
     * last rendered chunk. A foreign engine reports no value.
     */
    virtual void liveDestination (synth::LiveDestinationValue& out) const noexcept { out = {}; }
    /**
     * Audio thread, after a block. Copies the source traces into out and
     * returns true when enough new frames rendered. A foreign engine returns
     * false and leaves out unchanged.
     */
    virtual bool liveSources (synth::LiveSourceSnapshot&) noexcept { return false; }
    /** Any thread. Returns true when the engine owns local MIDI separately. */
    virtual bool nativeMidi() const noexcept { return false; }
    /**
     * Audio thread. A native engine consumes local MIDI at offset zero. The default
     * processes only the host buffer, because foreign engines use the MIDI collector.
     * blockTuning is a complete setting for this call. The caller keeps it alive through the call.
     */
    virtual void processBlockWithLocal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
        const synth::AdditionalMidiEvent* local, std::size_t count,
        const synth::TuningSettings* blockTuning = nullptr) noexcept;

    /**
     * Control thread. Releases prepared audio resources after callbacks stop. A VST3 engine then
     * prepares the plugin again at the fixed offline session format.
     */
    virtual void release() = 0;

    /**
     * Audio thread, once, when this engine replaces previous before its first
     * block. A compatible engine takes the held notes and audio state of
     * previous, so a settings change keeps sounding notes. Previous does not
     * process again. The default takes nothing. It cannot fail or allocate.
     */
    virtual void inheritFrom (LiveAudioEngine& previous) noexcept;
};

/**
 * One worker-thread compile result. A success owns the resolver, assets, and
 * processor in one engine. A failure owns no engine and returns one message.
 */
struct LiveAudioEngineResult
{
    std::unique_ptr<LiveAudioEngine> engine;
    std::string error;

    /** Any thread. Returns true when one engine is ready. */
    [[nodiscard]] bool ok() const noexcept
    {
        return engine != nullptr && error.empty();
    }
};

/**
 * Owns the bounded active and candidate engine pair. The control thread calls
 * publish, accept, and clear. The audio callback calls blockEntry. The old
 * engine is destroyed on the control thread after the candidate is observed.
 * Calls allocate only when the control thread owns a new candidate.
 */
class LiveAudioEngineHandoff
{
public:
    LiveAudioEngineHandoff() = default;
    ~LiveAudioEngineHandoff();

    LiveAudioEngineHandoff(const LiveAudioEngineHandoff&) = delete;
    LiveAudioEngineHandoff& operator=(
        const LiveAudioEngineHandoff&) = delete;

    /** Control thread. Installs the first engine at generation. */
    void start(std::unique_ptr<LiveAudioEngine> engine,
               std::uint64_t generation);
    /**
     * Control thread. Returns an error for a missing, stale, or second
     * candidate. One candidate can wait at a time.
     */
    [[nodiscard]] std::string publish(
        std::unique_ptr<LiveAudioEngine> engine,
        std::uint64_t generation);
    /**
     * Audio thread. Adopts the candidate before the block and returns the
     * active pointer. The candidate inherits from the engine it replaces.
     * It never allocates.
     */
    [[nodiscard]] LiveAudioEngine* blockEntry() noexcept;
    /**
     * Control thread. Returns true after blockEntry adopted generation and
     * retires the old engine. It does not allocate.
     */
    [[nodiscard]] bool accept(std::uint64_t generation) noexcept;
    /**
     * Control thread. Releases generation while it is still waiting to swap.
     * It returns false after the callback adopts it.
     */
    [[nodiscard]] bool reject(std::uint64_t generation) noexcept;
    /** Any thread. Returns the active callback generation. */
    [[nodiscard]] std::uint64_t generation() const noexcept;
    /** Audio thread. Records a current reset generation and ignores stale ones. */
    [[nodiscard]] bool recordReset(std::uint64_t generation) noexcept;
    /** Any thread. Returns the current active engine pointer. */
    [[nodiscard]] LiveAudioEngine* active() const noexcept;
    /** Control thread. Returns the waiting candidate, or null after it is adopted or rejected. */
    [[nodiscard]] LiveAudioEngine* pending() const noexcept;
    /** Control thread. Destroys owners after callbacks stop. */
    void clear() noexcept;

private:
    std::unique_ptr<LiveAudioEngine> activeOwner_;
    std::unique_ptr<LiveAudioEngine> candidateOwner_;
    std::atomic<LiveAudioEngine*> active_ {nullptr};
    std::atomic<LiveAudioEngine*> candidate_ {nullptr};
    std::atomic<std::uint64_t> generation_ {0};
    std::atomic<std::uint64_t> candidateGeneration_ {0};
};

/**
 * Adapts one prepared ROLI session without owning it. The session must outlive
 * the adapter and all audio callbacks. The control thread creates the adapter.
 * ROLI processing runs on the audio thread.
 */
[[nodiscard]] std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    HostSession& session);

/**
 * Adapts one prepared ROLI session and shares its ownership. The engine and
 * the service keep the session alive through the callback generation.
 * The control thread creates the adapter. ROLI processing runs on the audio thread.
 */
[[nodiscard]] std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    std::shared_ptr<HostSession> session);

/**
 * Compiles one native engine and resolves local assets on a worker thread.
 * The engine shares one process-wide catalog, so only the first compile scans
 * the local catalogs. A missing asset scans the catalogs again for this
 * attempt, so a later explicit retry sees installed assets. The result owns its
 * resolver and compiled preset for the processor lifetime. prepare can change
 * the sample rate without another compile. A missing asset or unsupported rule
 * returns an error. Allocation and resolver exceptions become the same error
 * result. Calls from two threads are safe.
 */
[[nodiscard]] LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document, double sampleRate);

/**
 * Worker thread. Compiles as above and XORs the seed into native Noise source salts.
 * Zero keeps the normal stream. The caller owns the result and its assets.
 */
[[nodiscard]] LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document, double sampleRate, std::uint32_t seed);

/**
 * Compiles one native engine with explicit catalog roots. Tests call this
 * function on a worker thread. It follows the same failure contract as
 * compilePresetEngine.
 */
[[nodiscard]] LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    double sampleRate,
    std::vector<std::filesystem::path> wavetableRoots,
    std::vector<std::filesystem::path> instrumentRoots);
} // namespace solstice::host
