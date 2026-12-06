#include <doctest/doctest.h>

#include "HostMidi.h"
#include "LiveAudio.h"

#include <algorithm>
#include <string>

namespace
{
using solstice::host::HostMidiCommand;
using solstice::host::HostMidiFeedbackNote;
using solstice::host::HostMidiFeedbackSnapshot;
using solstice::host::HostMidiRouter;

int channel (const HostMidiFeedbackSnapshot& snapshot,
             const std::uint64_t voiceId)
{
    const auto note = std::find_if (
        snapshot.notes.begin(),
        snapshot.notes.end(),
        [voiceId] (const auto& value)
        {
            return value.local && value.voiceId == voiceId;
        });
    REQUIRE(note != snapshot.notes.end());
    return note->channel;
}

HostMidiFeedbackNote feedback (
    const HostMidiFeedbackSnapshot& snapshot,
    const std::uint64_t voiceId)
{
    const auto note = std::find_if (
        snapshot.notes.begin(),
        snapshot.notes.end(),
        [voiceId] (const auto& value)
        {
            return value.local && value.voiceId == voiceId;
        });
    REQUIRE(note != snapshot.notes.end());
    return *note;
}

std::size_t messageCount (const juce::MidiBuffer& messages)
{
    std::size_t count = 0;
    for (const auto event : messages)
    {
        (void) event;
        ++count;
    }
    return count;
}
} // namespace

TEST_CASE("local MIDI voices use isolated member channels")
{
    HostMidiRouter router;
    const auto first = router.send (
        {HostMidiCommand::Kind::NoteStart, 1, 60, 100});
    const auto second = router.send (
        {HostMidiCommand::Kind::NoteStart, 2, 64, 90});
    REQUIRE(first.accepted);
    REQUIRE(second.accepted);
    CHECK(messageCount (first.messages) == 4);
    CHECK(channel (router.feedback(), 1) == 2);
    CHECK(channel (router.feedback(), 2) == 3);

    CHECK(router.send (
              {HostMidiCommand::Kind::Pressure, 1, 60, 73})
              .accepted);
    CHECK(router.send (
              {HostMidiCommand::Kind::PitchBend, 1, 60, 12000})
              .accepted);
    const auto snapshot = router.feedback();
    CHECK(feedback (snapshot, 1).pressure == 73);
    CHECK(feedback (snapshot, 1).pitchBend == 12000);
    CHECK(feedback (snapshot, 2).pressure == 0);
    CHECK(feedback (snapshot, 2).pitchBend == 8192);
}

TEST_CASE("local MIDI release reuses a member channel")
{
    HostMidiRouter router;
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteStart, 1, 60, 100})
                .accepted);
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteEnd, 1, 60, 55})
                .accepted);
    CHECK_FALSE(feedback (router.feedback(), 1).active);
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteStart, 1, 67, 80})
                .accepted);
    const auto restarted = router.feedback();
    CHECK(channel (restarted, 1) == 2);
    CHECK(feedback (restarted, 1).note == 67);
    CHECK(std::count_if (
              restarted.notes.begin(),
              restarted.notes.end(),
              [] (const auto& note)
              {
                  return note.local && note.voiceId == 1;
              })
          == 1);
}

TEST_CASE("local MIDI skips a member channel with an external note")
{
    HostMidiRouter router;
    router.receiveExternal (
        "keyboard",
        juce::MidiMessage::noteOn (
            2, 59, static_cast<juce::uint8> (77)));
    const auto result = router.send (
        {HostMidiCommand::Kind::NoteStart, 1, 60, 100});
    REQUIRE(result.accepted);
    CHECK(channel (router.feedback(), 1) == 3);
}

TEST_CASE("external MIDI input records feedback and preserves values")
{
    solstice::host::LiveAudio liveAudio;
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 65, static_cast<juce::uint8> (91)));
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::channelPressureChange (2, 52));
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::pitchWheel (2, 11000));
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::controllerEvent (2, 74, 33));

    const auto notes = liveAudio.feedback().notes;
    REQUIRE(notes.size() == 1);
    CHECK(notes[0].sourceId == "seaboard");
    CHECK(notes[0].channel == 2);
    CHECK(notes[0].note == 65);
    CHECK(notes[0].strikeVelocity == 91);
    CHECK(notes[0].pressure == 52);
    CHECK(notes[0].pitchBend == 11000);
    CHECK(notes[0].slide == 33);
}

TEST_CASE("local MIDI plays nothing when all member channels are busy")
{
    HostMidiRouter router;
    for (int channelNumber = 2; channelNumber <= 16; ++channelNumber)
        router.receiveExternal (
            "keyboard-" + std::to_string (channelNumber),
            juce::MidiMessage::noteOn (
                channelNumber,
                60 + channelNumber,
                static_cast<juce::uint8> (100)));

    const auto result = router.send (
        {HostMidiCommand::Kind::NoteStart, 1, 60, 100});
    CHECK_FALSE(result.accepted);
    CHECK(messageCount (result.messages) == 0);
}

TEST_CASE("local MIDI configures the lower MPE zone")
{
    HostMidiRouter router;
    const auto configuration = router.configurationMessages();
    CHECK(messageCount (configuration) > 0);
    CHECK(router.pitchBendRange() == 48);
}
