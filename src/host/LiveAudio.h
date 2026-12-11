#pragma once

#include "HostSession.h"
#include "HostMidi.h"
#include "LiveOutput.h"

#include <cstdint>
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
 * MPE layout applies to all inputs and the piano strip. A
 * value type. Any thread can make and copy it. Copy can throw an allocation
 * exception.
 */
struct LiveAudioSettings
{
    juce::String deviceState;
    std::vector<juce::String> disabledMidiInputs;
    MpeLayout mpe;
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

    // Message thread. Re-prepares the current processor after a full-state update.
    // It keeps the audio device, MIDI inputs, and active note records open.
    // Processor exceptions return an error. The caller can close the connection.
    [[nodiscard]] HostResult refresh();

    // Message thread. Returns the device manager. The instance owns it for its whole life.
    // It has no open device before open or after close.
    [[nodiscard]] juce::AudioDeviceManager& devices() noexcept;

    // Message thread. Turns one MIDI input on or off while live audio is open.
    // A closed connection or an unknown device performs no work and reports no error.
    void setMidiInputEnabled (const juce::String& identifier, bool enabled);

    // Message thread. Releases each local note, uses the layout for the next notes, and sends
    // its MPE Configuration Message. A closed connection only stores the layout.
    void setMpeLayout (const MpeLayout& layout);

    // Message thread. Releases each local note, then sends All Notes Off and All Sound Off
    // on all 16 channels. A closed connection only clears the local notes.
    void resetMidi();

    // The JUCE message thread calls this function. It closes all live callbacks.
    // It leaves the borrowed session prepared for fixed offline rendering.
    // It does not return an error.
    void close();

    // Message thread. Sends one local command to the live MIDI collector.
    // A closed session and busy channel return accepted false.
    [[nodiscard]] HostMidiCommandResult sendLocalMidi (
        const HostMidiCommand& command);

    // MIDI callback thread. Records synthetic physical input at any time.
    // It forwards input only while live audio is open. It does not reject messages.
    void receiveExternalMidi (std::string_view sourceId,
                              const juce::MidiMessage& message);

    // Message thread. Returns one independent feedback copy.
    [[nodiscard]] HostMidiFeedbackSnapshot feedback() const;

    // Any thread. Returns the peak of the latest live output block.
    // The audio callback writes the value without allocation.
    [[nodiscard]] float lastOutputPeak() const noexcept;

    // Message thread. Returns a copy of the latest output snapshot, or no value before the first
    // published block. The audio callback captures the output without allocation or a lock.
    // A closed connection keeps its last snapshot. It cannot fail.
    [[nodiscard]] std::optional<LiveOutputSnapshot> outputSnapshot();

    // Any thread. Returns the number of completed held-note replay batches.
    [[nodiscard]] std::uint64_t midiReplayCount() const noexcept;

    // Message thread. Sends note-off for every local note and releases each voice.
    // A closed connection performs no work. Delivery errors are not reported.
    void releaseLocalNotes();

    // Any thread. Returns the configured per-note bend range.
    [[nodiscard]] int pitchBendRange() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace solstice::host
