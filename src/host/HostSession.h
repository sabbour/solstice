#pragma once

#include "PresetStateAdapter.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

namespace juce
{
class AudioProcessor;
}

namespace solstice::host
{
class LiveAudio;
struct PerformanceParameter;

/**
 * Returns an unsupported-plugin error for another plugin name.
 * The caller owns the returned string. Any thread can call this pure function.
 * The function returns an empty string for the supported name.
 * Allocation exceptions propagate.
 */
[[nodiscard]] std::string pluginIdentityError (std::string_view name);

struct HostResult
{
    // Host operations report errors here. They do not throw.
    std::string error;

    // Any thread. If error is not empty, this function returns false.
    [[nodiscard]] bool ok() const { return error.empty(); }
};

/**
 * One copied parameter value. The result owns the name. Any thread can copy it.
 * It holds no process resource and cannot report an independent failure.
 */
struct ParameterInfo
{
    std::size_t index = 0;
    std::int64_t id = 0;
    std::string name;
    float value = 0.0F;
};

/**
 * Parameter data returned by HostSession. The result owns the vector.
 * The message thread receives it. HostResult reports collection failure.
 */
struct ParameterResult : HostResult
{
    std::vector<ParameterInfo> parameters;
};

/**
 * One normalized host parameter read. The result owns its value.
 * The message thread receives it. Invalid indexes return an error.
 */
struct ParameterValueResult : HostResult
{
    float value = 0.0F;
};

/**
 * The text that the plugin gives for one normalized parameter value, with
 * its unit label, for example "-6.0 dB". The result owns the text. The
 * message thread receives it. Invalid indexes return an error.
 */
struct ParameterTextResult : HostResult
{
    std::string text;
};

/**
 * One timed MIDI render event. The event owns its MIDI bytes.
 * The caller uses it on the render thread. Invalid offsets return an error.
 */
struct MidiRenderEvent
{
    std::size_t sampleOffset = 0;
    juce::MidiMessage message;

    // Render thread. Copies this event into the caller's buffer if it falls in this block.
    // The caller supplies a valid render range. Events outside the block leave the buffer unchanged.
    void addToBlock (juce::MidiBuffer& midi, std::size_t start, std::size_t frames) const
    {
        if (sampleOffset >= start && sampleOffset - start < frames)
            midi.addEvent (message, static_cast<int> (sampleOffset - start));
    }
};

// Owned offline render values. An empty tempo clears the tempo flag, not the play head.
struct TransportStep
{
    std::size_t sampleOffset;
    bool playing;
    std::optional<double> bpm;
};

/**
 * Offline render data. The result owns the interleaved samples and returned MIDI events.
 * `midiEvents` holds copied plugin output with absolute sample offsets in render time.
 * A dedicated render thread receives the result. HostResult reports an unloaded host or render failure.
 */
struct RenderResult : HostResult
{
    std::uint32_t sampleRate = 0;
    std::size_t channels = 0;
    std::size_t frames = 0;
    std::vector<float> interleavedSamples;
    // The render owns these copies. The caller can read them after the render returns.
    std::vector<MidiRenderEvent> midiEvents;
};

// Owns one prepared plugin instance.
// A session does not support concurrent access.
// State calls and destruction must run on the message thread.
class HostSession
{
public:
    static constexpr double sampleRate = 48000.0;
    static constexpr int blockSize = 512;

    struct LoadResult
    {
        // The result owns the loaded plugin session.
        std::unique_ptr<HostSession> session;
        std::string error;

        // Any thread. If session exists and error is empty, this function returns true.
        [[nodiscard]] bool ok() const { return session != nullptr && error.empty(); }
    };

    // Message thread. Moves ownership. The source session no longer owns the plugin.
    HostSession (HostSession&&) noexcept;
    HostSession& operator= (HostSession&&) noexcept;
    ~HostSession();

    HostSession (const HostSession&) = delete;
    HostSession& operator= (const HostSession&) = delete;

    // Message thread. Returns a prepared session or a null session with an error.
    // Offline probes can select 128, 256 or 512 frames. Other sizes return a load error.
    [[nodiscard]] static LoadResult load (const std::filesystem::path& pluginPath,
                                          int offlineFrames = blockSize);

    // Message thread. Opens Equator2 for offline comparison.
    // The result owns the prepared session or contains a load error.
    [[nodiscard]] static LoadResult loadEquator2Reference (
        const std::filesystem::path& pluginPath);

    // Message thread. Returns parameter data or an error with no data.
    [[nodiscard]] ParameterResult listParameters() const;

    // Message thread. Sets one discovered parameter to a normalized value.
    // The function returns an error for an invalid index or value.
    [[nodiscard]] HostResult setParameterValue (
        const PerformanceParameter& parameter, float value);

    // Message thread. Returns one current normalized parameter value.
    // The function returns an error for an invalid index.
    [[nodiscard]] ParameterValueResult readParameterValue (
        const PerformanceParameter& parameter) const;

    // Message thread. Returns the plugin text of one parameter at a normalized value.
    // The function returns an error for an invalid index or value.
    [[nodiscard]] ParameterTextResult parameterText (
        const PerformanceParameter& parameter, float value) const;

    // Message thread. Returns owned state bytes or an error with no bytes.
    [[nodiscard]] PluginStateBlob getState() const;

    // Message thread. The caller keeps the state. If loading fails, this function returns an error.
    [[nodiscard]] HostResult setState (const PluginStateBlob& state);

    // Call on a dedicated offline thread. This function returns owned interleaved audio or an error with no audio.
    [[nodiscard]] RenderResult renderFixedMidi();

    // Dedicated offline thread. Renders timed MIDI for the requested frame count.
    // A live or unloaded session and invalid event offsets return an error.
    // A finite positive tempo supplies the offline clock. Zero leaves the clock unset.
    [[nodiscard]] RenderResult renderMidi (
        const std::vector<MidiRenderEvent>& events,
        std::size_t frames = 48000U * 2U, double tempoBpm = 0.0);

    // Dedicated offline thread. Renders timed MIDI from timeline frame 0 with a
    // stopped-transport play head at the given tempo and 4/4 time. It does not add
    // a silent block, so the caller owns pre-roll. A live or unloaded session and
    // invalid event offsets return an error. With realTime set, the render waits so
    // that it does not go faster than the audio plays. A plugin that streams
    // samples from disk can then read them in time.
    [[nodiscard]] RenderResult renderTimeline (
        const std::vector<MidiRenderEvent>& events,
        std::size_t frames,
        double beatsPerMinute = 120.0,
        bool realTime = false);

    // Dedicated offline thread. Borrows both lists for one continuous render without pre-roll.
    // Steps must start at zero and increase on block boundaries. Invalid steps, tempos,
    // MIDI offsets and live or unloaded sessions return an error without audio.
    [[nodiscard]] RenderResult renderTransport (
        const std::vector<MidiRenderEvent>& events,
        std::size_t frames,
        const std::vector<TransportStep>& steps);

    // Any thread when no render runs. Returns the plugin-reported latency in
    // frames, or 0 for an unloaded session.
    [[nodiscard]] int latencyFrames() const noexcept;

    // Any thread. This function returns true while LiveAudio owns live processing.
    // It does not report an independent failure.
    [[nodiscard]] bool isLive() const noexcept;

private:
    friend class LiveAudio;
    friend class HostSessionEngine;

    class Impl;
    HostSession (std::unique_ptr<Impl>, int offlineFrames);
    static LoadResult loadInstrument (const std::filesystem::path&,
                                      std::string_view expectedName, int offlineFrames);
    RenderResult renderBlocks (const std::vector<MidiRenderEvent>& events,
                               std::size_t frames, bool silentFirstBlock,
                               juce::AudioPlayHead* playHead, bool realTime = false);
    juce::AudioProcessor* audioProcessor() const noexcept;
    void setLive (bool live) noexcept;
    std::unique_ptr<Impl> impl;
    int offlineBlockSize;
};
} // namespace solstice::host
