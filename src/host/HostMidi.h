#pragma once

#include "../midi/NoteConfiguration.h"

#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <string_view>

#include <juce_audio_basics/juce_audio_basics.h>

namespace juce
{
class MidiMessageCollector;
}

namespace solstice::host
{
inline constexpr int mpeMasterChannel = 1;
inline constexpr int mpeFirstMemberChannel = 2;
inline constexpr int mpeLastMemberChannel = 16;
inline constexpr int mpeMemberPitchBendRange = 48;
inline constexpr std::size_t hostMidiSourceIdCapacity = 64;
inline constexpr std::size_t hostMidiFeedbackCapacity = 80;

/**
 * The one MPE layout for all MIDI inputs and the piano strip. ROLI Studio
 * Player keeps the same settings in its state: MPE on, the lower zone, and
 * 15 member channels by default. A lower zone has master channel 1 and
 * member channels 2 to 1 + memberChannels. An upper zone has master channel
 * 16 and member channels 16 - memberChannels to 15. With MPE off, each
 * channel from 1 to 16 plays one note at a time. A value type. Any thread can
 * copy it. It cannot fail.
 */
struct MpeLayout
{
    bool enabled = true;
    bool upperZone = false;
    int memberChannels = 15;
    midi::NoteSettings notes;

    // Any thread. Returns the first channel that the piano strip uses.
    [[nodiscard]] int firstChannel() const noexcept;
    // Any thread. Returns the last channel that the piano strip uses.
    [[nodiscard]] int lastChannel() const noexcept;
    // Any thread. Returns memberChannels held between 1 and 15.
    [[nodiscard]] int members() const noexcept;
};

/**
 * One local MPE command. The value owns no host resource.
 * The message thread creates each command. Invalid fields return an error.
 */
struct HostMidiCommand
{
    enum class Kind
    {
        NoteStart,
        Pressure,
        PitchBend,
        Slide,
        NoteEnd
    };

    Kind kind = Kind::NoteStart;
    std::uint64_t voiceId = 0;
    int note = 60;
    int value = 0;
    // NoteStart sends these values in one group before the note-on, so the synth reads the first Slide as the origin.
    int startPressure = 0;      // 0 to 127
    int startPitchBend = 8192;  // 0 to 16383
    int startSlide = 64;        // 0 to 127
    // NoteStart only. The note starts 50 cents higher while the native engine has Quarter tones on. It sends no CC 119.
    bool quarterTone = false;
};

/**
 * One sounding or released note in the feedback snapshot.
 * The copy owns a fixed source ID. Any thread can copy it.
 */
struct HostMidiFeedbackNote
{
    std::array<char, hostMidiSourceIdCapacity> sourceId {};
    std::uint64_t voiceId = 0;
    int channel = 0;
    int note = 0;
    int strikeVelocity = 0;
    int pressure = 0;
    int pitchBend = 8192;
    int slide = 64;
    int liftVelocity = 0;
    bool active = false;
    bool local = false;
    bool quarterTone = false; // a local note that started on the +50 cent row
};

/**
 * One fixed-size copy of current MPE feedback.
 * Any thread copies noteCount entries from the router. It cannot fail.
 */
struct HostMidiFeedbackSnapshot
{
    std::array<HostMidiFeedbackNote, hostMidiFeedbackCapacity> notes {};
    std::size_t noteCount = 0;
};

/**
 * One router result. The result owns all generated messages.
 * Local command calls occur on the message thread. Rejections return accepted false.
 */
struct HostMidiCommandResult
{
    juce::MidiBuffer messages;
    bool accepted = false;
    std::string error;
};

/**
 * Queues one owned MIDI buffer in the player collector. The caller keeps both
 * objects alive for the call. A MIDI input or message thread can call it.
 * Allocation in the collector can throw an exception.
 */
void queueMidiMessages(
    const juce::MidiBuffer& messages,
    juce::MidiMessageCollector& collector);

/**
 * Routes local and physical MIDI and stores copyable MPE feedback.
 * The owner destroys the router after live callbacks stop.
 * Local calls use the message thread. External calls use the MIDI input thread.
 * Invalid local commands report an error. Allocation exceptions propagate.
 */
class HostMidiRouter
{
public:
    HostMidiRouter();
    ~HostMidiRouter();

    HostMidiRouter (const HostMidiRouter&) = delete;
    HostMidiRouter& operator= (const HostMidiRouter&) = delete;

    // Message thread. Returns MIDI messages for one local command.
    // Invalid or duplicate voice IDs and full channels return accepted false.
    [[nodiscard]] HostMidiCommandResult send (
        const HostMidiCommand& command);

    // MIDI input thread. Records one external message and returns no status.
    void receiveExternal (std::string_view sourceId,
                          const juce::MidiMessage& message);

    /**
     * Any thread. Returns an independent copy. Each released note leaves
     * after this call, so the feedback reader owns its display lifetime. It
     * cannot fail.
     */
    [[nodiscard]] HostMidiFeedbackSnapshot feedback() const;

    /**
     * Any thread. Returns an independent copy and keeps released notes.
     * Engine replay calls it so the piano feedback reader still gets Lift. It
     * cannot fail.
     */
    [[nodiscard]] HostMidiFeedbackSnapshot feedbackSnapshot() const;

    // Any thread. Returns true when the local note that sounds on the channel started on the +50 cent row.
    [[nodiscard]] bool isLocalQuarterTone (int channel) const;

    // Message thread. Returns and releases every local note before close.
    [[nodiscard]] juce::MidiBuffer releaseLocalNotes();

    // Message thread. Returns the current state of each active note.
    // It does not change channel ownership or feedback. Allocation exceptions propagate.
    [[nodiscard]] juce::MidiBuffer resumeActiveNotes(
        bool moveLocalVoices = false);

    // Message thread. Returns a note-off for each sounding note of one
    // external source and marks those notes released. Call it after the
    // source callback stops.
    [[nodiscard]] juce::MidiBuffer releaseExternalNotes (
        std::string_view sourceId);

    // Message thread. Clears all feedback and channel ownership.
    void clear();

    // Message thread. Sets the layout for the next notes. Call releaseLocalNotes first.
    void setLayout (const MpeLayout& layout);

    // Any thread. Returns the current layout.
    [[nodiscard]] MpeLayout layout() const;

    // Message thread. Returns the MPE Configuration Message of the layout. With MPE off,
    // it returns the messages that clear both zones.
    [[nodiscard]] juce::MidiBuffer configurationMessages() const;

    // Any thread. Returns the per-note pitch bend range in semitones.
    [[nodiscard]] static int pitchBendRange() noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace solstice::host
