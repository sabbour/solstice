#pragma once

#include "HostSession.h"
#include "HostMidi.h"

#include <memory>

namespace solstice::host
{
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
    [[nodiscard]] HostResult open (HostSession& session);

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
