#pragma once

#include "HostSession.h"
#include "HostMidi.h"
#include "LiveOutput.h"
#include "LiveAudioEngine.h"
#include "LivePreview.h"

#include <cstdint>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace juce
{
class AudioDeviceManager;
}

namespace solstice::host
{
/**
 * Stored device choices for one live audio open. The device state is the XML
 * text of juce::AudioDeviceManager::createStateXml, or empty for the default
 * devices. The disabled inputs are MIDI device identifiers that stay off. The
 * MPE layout applies to all inputs and the piano strip. Quarter tones
 * applies only to the native engine. A
 * value type. Any thread can make and copy it. Copy can throw an allocation
 * exception.
 */
struct LiveAudioSettings
{
    juce::String deviceState;
    std::vector<juce::String> disabledMidiInputs;
    MpeLayout mpe;
    bool quarterTones = false;
    synth::TuningSettings tuning;
};
/**
 * One live audio and MIDI connection. The instance owns its devices and player.
 * It borrows one HostSession.
 *
 * The owner must call close before it destroys or replaces the session.
 */
class LiveAudio
{
public:
    // The JUCE message thread creates an idle LiveAudio instance.
    // Construction does not open a device or report a failure.
    LiveAudio();

    // The JUCE message thread destroys the instance after close finishes.
    // Destruction closes live devices and cannot report a failure.
    ~LiveAudio();

    LiveAudio (const LiveAudio&) = delete;
    LiveAudio& operator= (const LiveAudio&) = delete;

    // The JUCE message thread calls this function.
    // It returns an error if the session is unloaded or the output device cannot open.
    // Stored device state that does not open falls back to the default devices.
    [[nodiscard]] HostResult open (HostSession& session, const LiveAudioSettings& settings = {});

    /**
     * Message thread. Opens live audio with one prepared engine owner. The
     * instance keeps the engine until close. Device errors return a result and
     * discard the engine.
     */
    [[nodiscard]] HostResult open (
        std::unique_ptr<LiveAudioEngine> engine,
        const LiveAudioSettings& settings = {});

    /**
     * Message thread. Publishes one prepared candidate for the next audio
     * block. At most one candidate can wait. A duplicate generation or a
     * pending candidate returns an error and retains the active engine.
     * By default the candidate gets the held notes again after the swap.
     * With keepNotes, the candidate inherits the sounding notes of the active
     * engine and no note starts again. Use it for a settings change.
     */
    [[nodiscard]] HostResult publish (
        std::unique_ptr<LiveAudioEngine> engine,
        std::uint64_t stateGeneration,
        bool keepNotes = false);

    /**
     * Message thread. Replays the active held-note state after an in-place
     * state load. New production loads publish a candidate instead.
     */
    [[nodiscard]] HostResult refresh();

    /**
     * Message thread. Stores five live native macros and the master value.
     * The values apply to the active and next native engine. Invalid values clamp.
     */
    void setPerformance (
        const std::array<float, 5>& macros, float master) noexcept;

    /**
     * Message thread. Stores native note and pad settings for the active and next engine.
     * Invalid values return false and leave the accepted settings intact.
     */
    [[nodiscard]] bool setPerformanceConfig (const synth::PerformanceConfig& config) noexcept;

    /**
     * Message thread. Stores finite standalone BPM for the active and future native engine, including before open.
     * Values clamp to 30–240. Invalid values return false and leave the stored tempo unchanged.
     */
    [[nodiscard]] bool setStandaloneTempo(double value) noexcept;
    /** Any thread. Returns the stored standalone BPM, also before audio opens. It cannot fail. */
    [[nodiscard]] double standaloneTempo() const noexcept;

    /**
     * Message thread. Completes ownership retirement after the audio callback
     * adopts stateGeneration. The function returns false while the swap waits.
     * It never allocates and it does not process audio.
     */
    [[nodiscard]] bool acceptPublishedState (
        std::uint64_t stateGeneration);

    /**
     * Message thread. Releases one candidate that the callback did not adopt.
     * It returns false after adoption or for another generation.
     */
    [[nodiscard]] bool rejectPublishedState (
        std::uint64_t stateGeneration);

    /** Any thread. Returns the generation used by the active audio callback. */
    [[nodiscard]] std::uint64_t stateGeneration() const noexcept;

    /** Any thread. Returns the current device sample rate, or 48 kHz while closed. */
    [[nodiscard]] double sampleRate() const noexcept;

    /**
     * Message thread. Installs the delay-storage status callback. It receives the
     * first disabled slot or zero when all slots return. The caller keeps borrowed
     * captures alive. The message thread receives changes after preparation or adoption.
     */
    void setDelayStorageCallback(std::function<void(std::size_t)> callback);

    /** Message thread. Resets the active engine at the next live callback. */
    [[nodiscard]] HostResult reset (std::uint64_t stateGeneration);

    // Message thread. Returns the device manager. The instance owns it for its whole life.
    // It has no open device before open or after close.
    [[nodiscard]] juce::AudioDeviceManager& devices() noexcept;

    // Message thread. Turns one MIDI input on or off while live audio is open.
    // A closed connection or an unknown device performs no work and reports no error.
    void setMidiInputEnabled (const juce::String& identifier, bool enabled);

    // Message thread. Releases each local note, uses the layout for the next notes, and sends
    // its MPE Configuration Message. A closed connection only stores the layout.
    void setMpeLayout (const MpeLayout& layout);

    // Message thread. Stores the Quarter tones switch. Each audio block gives the latest value to the
    // active engine, so a later engine uses it too. The hosted engine ignores it. It cannot fail.
    void setQuarterTones (bool enabled) noexcept;
    /**
     * Message thread, one writer. Stores one coherent resolved pitch setting
     * for the next native audio block. Invalid values leave the setting intact.
     */
    [[nodiscard]] bool setTuning (const synth::TuningSettings& settings) noexcept;

    // Message thread. Releases each local note, then sends All Notes Off and All Sound Off
    // on all 16 channels. A closed connection only clears the local notes.
    void resetMidi();

    // The JUCE message thread calls this function. It closes all live callbacks.
    // It leaves the borrowed session prepared for fixed offline rendering.
    // It does not return an error.
    void close();

    // Message thread. Sends one local command to the native queue or the host MIDI collector.
    // A closed session, suspended input, and busy channel return accepted false.
    [[nodiscard]] HostMidiCommandResult sendLocalMidi (
        const HostMidiCommand& command);

    // MIDI callback thread. Records synthetic physical input at any time.
    // It forwards input only while live audio is open and rejects input while
    // the engine is suspended. It does not report an error.
    void receiveExternalMidi (std::string_view sourceId,
                              const juce::MidiMessage& message);

    /**
     * Suspends local and external MIDI on the message thread.
     *
     * It releases every current note to the active engine and clears held-note
     * state. New MIDI events perform no work until resumeMidi. It cannot fail.
     */
    void suspendMidi();

    /**
     * Resumes local and external MIDI on the message thread.
     *
     * It performs no replay. The active engine receives only later events.
     * It cannot fail.
     */
    void resumeMidi();

    // Message thread. Returns one independent feedback copy.
    [[nodiscard]] HostMidiFeedbackSnapshot feedback() const;

    // Any thread. Returns the peak of the latest live output block.
    // The audio callback writes the value without allocation.
    [[nodiscard]] float lastOutputPeak() const noexcept;

    // Message thread. Returns a copy of the latest output snapshot, or no value before the first
    // published block. The audio callback captures the output without allocation or a lock.
    // A closed connection keeps its last snapshot. It cannot fail.
    [[nodiscard]] std::optional<LiveOutputSnapshot> outputSnapshot();
    // Message thread. Returns the latest live destination snapshot, or no value before the first
    // block with an engine. Each nonempty callback publishes one snapshot with the active state
    // generation as its candidate. A hosted engine publishes snapshots without a value. It cannot fail.
    [[nodiscard]] std::optional<synth::LiveDestinationSnapshot> destinationSnapshot();
    // Message thread. Copies the latest source traces into out. Returns false and leaves out
    // unchanged before the first publish. Only a native engine publishes them. It cannot fail.
    bool readSources(synth::LiveSourceSnapshot& out);
    // Any thread. Returns what the native note tools played in the latest block. It cannot fail.
    [[nodiscard]] synth::PerformanceActivity performanceActivity() const;

    // Any thread. Returns the number of completed held-note replay batches.
    [[nodiscard]] std::uint64_t midiReplayCount() const noexcept;

    // Message thread. Sends note-off for every local note and releases each voice.
    // A closed connection performs no work. Delivery errors are not reported.
    void releaseLocalNotes();

    // Any thread. Returns the configured per-note bend range.
    [[nodiscard]] int pitchBendRange() const noexcept;

    /**
     * Message thread. Plays one prepared clip in place of the live output
     * from startFrame. The live engine keeps processing, so held notes and
     * MIDI stay with it, and the live sound comes back when the clip stops.
     * Closed live audio, a clip rate that is not the device rate, an invalid
     * clip, or a busy player returns an error and changes nothing. With loop,
     * the clip repeats until stop.
     */
    [[nodiscard]] HostResult playPreview (
        std::unique_ptr<const LivePreviewClip> clip, std::size_t startFrame = 0, bool loop = false);

    /** Message thread. Stops the preview clip at the next audio block. It cannot fail. */
    void stopPreview() noexcept;

    /** Message thread. Moves the preview clip to a device frame at the next audio block. It cannot fail. */
    void seekPreview (std::size_t frame) noexcept;

    /** Message thread. Pauses or continues the preview clip. A paused clip lets the live sound through. It cannot fail. */
    void pausePreview (bool paused) noexcept;

    /** Message thread. Returns whether a preview clip plays and its next frame. */
    [[nodiscard]] LivePreviewStatus previewStatus() noexcept;

    /**
     * Message thread. Sets the normalized master level that preview clips
     * use, so a clip follows the user output level as live sound does. A
     * playing clip uses the new level at the next block. The live output does
     * not get this gain again. The level stays across close and open. It
     * cannot fail.
     */
    void setPreviewLevel (float level) noexcept;

private:
    class Impl;
    [[nodiscard]] HostResult openEngine (
        std::unique_ptr<LiveAudioEngine> engine,
        HostSession* session,
        const LiveAudioSettings& settings);
    std::unique_ptr<Impl> impl;
};
} // namespace solstice::host
