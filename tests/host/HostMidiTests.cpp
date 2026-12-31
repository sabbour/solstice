#include <doctest/doctest.h>

#include "HostMidi.h"
#include "LiveAudio.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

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
        snapshot.notes.begin() + snapshot.noteCount,
        [voiceId] (const auto& value)
        {
            return value.local && value.voiceId == voiceId;
        });
    REQUIRE(note != snapshot.notes.begin() + snapshot.noteCount);
    return note->channel;
}

HostMidiFeedbackNote feedback (
    const HostMidiFeedbackSnapshot& snapshot,
    const std::uint64_t voiceId)
{
    const auto note = std::find_if (
        snapshot.notes.begin(),
        snapshot.notes.begin() + snapshot.noteCount,
        [voiceId] (const auto& value)
        {
            return value.local && value.voiceId == voiceId;
        });
    REQUIRE(note != snapshot.notes.begin() + snapshot.noteCount);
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

TEST_CASE("a local note start sends its Press, Glide, and Slide with the note-on at one sample")
{
    HostMidiRouter router;
    HostMidiCommand low {HostMidiCommand::Kind::NoteStart, 1, 60, 100};
    low.startPressure = 20;
    low.startPitchBend = 9000;
    low.startSlide = 32;
    HostMidiCommand high {HostMidiCommand::Kind::NoteStart, 2, 60, 100};
    high.startSlide = 96;
    const auto first = router.send (low);
    const auto second = router.send (high);
    REQUIRE(first.accepted);
    REQUIRE(second.accepted);

    // The synth reads the first CC 74 as the Slide origin, so it must precede the note-on.
    std::vector<juce::MidiMessage> messages;
    std::vector<int> positions;
    for (const auto event : first.messages)
    {
        messages.push_back (event.getMessage());
        positions.push_back (event.samplePosition);
    }
    REQUIRE(messages.size() == 4);
    CHECK(std::all_of (positions.begin(), positions.end(), [&positions] (int value) { return value == positions.front(); }));
    CHECK(messages[0].getPitchWheelValue() == 9000);
    CHECK(messages[1].getChannelPressureValue() == 20);
    CHECK(messages[2].getControllerNumber() == 74);
    CHECK(messages[2].getControllerValue() == 32);
    CHECK(messages[3].isNoteOn());

    // Two fingers on one pitch keep separate channels and Slide origins.
    const auto snapshot = router.feedback();
    CHECK(channel (snapshot, 1) != channel (snapshot, 2));
    CHECK(feedback (snapshot, 1).slide == 32);
    CHECK(feedback (snapshot, 2).slide == 96);
    CHECK(feedback (snapshot, 1).pressure == 20);
}

TEST_CASE("a local note start with a start value outside MIDI is refused")
{
    HostMidiRouter router;
    HostMidiCommand command {HostMidiCommand::Kind::NoteStart, 1, 60, 100};
    command.startSlide = 128;
    CHECK_FALSE(router.send (command).accepted);
    command.startSlide = 64;
    command.startPitchBend = 16384;
    CHECK_FALSE(router.send (command).accepted);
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
              restarted.notes.begin() + restarted.noteCount,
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

    const auto snapshot = liveAudio.feedback();
    const auto* notes = snapshot.notes.data();
    REQUIRE(snapshot.noteCount == 1);
    CHECK(std::string_view (notes[0].sourceId.data()) == "seaboard");
    CHECK(notes[0].channel == 2);
    CHECK(notes[0].note == 65);
    CHECK(notes[0].strikeVelocity == 91);
    CHECK(notes[0].pressure == 52);
    CHECK(notes[0].pitchBend == 11000);
    CHECK(notes[0].slide == 33);
}

TEST_CASE("suspended MIDI accepts no new physical input")
{
    solstice::host::LiveAudio liveAudio;
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 65, static_cast<juce::uint8> (91)));
    REQUIRE(liveAudio.feedback().noteCount == 1);

    liveAudio.suspendMidi();
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::noteOn (
            3, 67, static_cast<juce::uint8> (92)));
    CHECK(liveAudio.feedback().noteCount == 0);

    liveAudio.resumeMidi();
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::noteOn (
            4, 69, static_cast<juce::uint8> (93)));
    CHECK(liveAudio.feedback().noteCount == 1);
}

TEST_CASE("external channel one stays eligible for held-note replay")
{
    HostMidiRouter router;
    router.receiveExternal (
        "keyboard",
        juce::MidiMessage::noteOn (
            1, 60, static_cast<juce::uint8> (100)));
    const auto snapshot = router.feedback();
    REQUIRE(snapshot.noteCount == 1);
    CHECK(snapshot.notes[0].channel == 1);
    CHECK(messageCount (router.resumeActiveNotes()) == 4);
}

TEST_CASE("local MIDI timestamps reach the next collector block")
{
    HostMidiRouter router;
    const auto result = router.send (
        {HostMidiCommand::Kind::NoteStart, 1, 60, 100});
    REQUIRE(result.accepted);

    juce::MidiMessageCollector collector;
    collector.reset (48000.0);
    solstice::host::queueMidiMessages (result.messages, collector);
    std::this_thread::sleep_for (std::chrono::milliseconds (2));

    juce::MidiBuffer block;
    collector.removeNextBlockOfMessages (block, 512);
    REQUIRE(messageCount (block) == 4);
    std::vector<int> positions;
    for (const auto event : block)
        positions.push_back (event.samplePosition);
    CHECK(std::all_of (
        positions.begin(),
        positions.end(),
        [] (const int position)
        {
            return position >= 0 && position < 512;
        }));
    const auto iterator = block.cbegin();
    CHECK((*std::next (iterator, 0)).getMessage().isPitchWheel());
    CHECK((*std::next (iterator, 1)).getMessage().isChannelPressure());
    CHECK((*std::next (iterator, 2)).getMessage().isControllerOfType (74));
    CHECK((*std::next (iterator, 3)).getMessage().isNoteOn());
}

TEST_CASE("local release messages are queued in the next MIDI block")
{
    HostMidiRouter router;
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteStart, 1, 60, 100})
                .accepted);
    const auto releases = router.releaseLocalNotes();

    juce::MidiMessageCollector collector;
    collector.reset (48000.0);
    solstice::host::queueMidiMessages (releases, collector);
    std::this_thread::sleep_for (
        std::chrono::milliseconds (2));

    juce::MidiBuffer block;
    collector.removeNextBlockOfMessages (block, 512);
    REQUIRE(messageCount (block) == 1);
    const auto iterator = block.cbegin();
    CHECK((*iterator).getMessage().isNoteOff());
    CHECK((*iterator).getMessage().getNoteNumber() == 60);
}

TEST_CASE("active MIDI notes resume with their current MPE values")
{
    HostMidiRouter router;
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteStart, 1, 60, 100})
                .accepted);
    REQUIRE(router.send (
                {HostMidiCommand::Kind::Pressure, 1, 60, 73})
                .accepted);
    REQUIRE(router.send (
                {HostMidiCommand::Kind::PitchBend, 1, 60, 12000})
                .accepted);
    REQUIRE(router.send (
                {HostMidiCommand::Kind::Slide, 1, 60, 33})
                .accepted);

    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::pitchWheel (3, 11000));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            3, 64, static_cast<juce::uint8> (91)));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::channelPressureChange (3, 52));
    const auto resume = router.resumeActiveNotes();
    REQUIRE(messageCount (resume) == 8);
    CHECK(channel (router.feedback(), 1) == 2);

    std::vector<juce::MidiMessage> messages;
    for (const auto event : resume)
        messages.push_back(event.getMessage());
    CHECK(std::find_if (
              messages.begin(),
              messages.end(),
              [] (const auto& message)
              {
                  return message.isNoteOn()
                      && message.getNoteNumber() == 60
                      && message.getVelocity() == 100
                      && message.getChannel() == 2;
              })
          != messages.end());
    CHECK(std::find_if (
              messages.begin(),
              messages.end(),
              [] (const auto& message)
              {
                  return message.isPitchWheel()
                      && message.getPitchWheelValue() == 12000
                      && message.getChannel() == 2;
              })
          != messages.end());
    CHECK(std::find_if (
              messages.begin(),
              messages.end(),
              [] (const auto& message)
              {
                  return message.isControllerOfType (74)
                      && message.getControllerValue() == 33
                      && message.getChannel() == 2;
              })
          != messages.end());
    CHECK(std::find_if (
              messages.begin(),
              messages.end(),
              [] (const auto& message)
              {
                  return message.isPitchWheel()
                      && message.getPitchWheelValue() == 11000
                      && message.getChannel() == 3;
              })
          != messages.end());
}

TEST_CASE("refreshed local MIDI uses a new member channel")
{
    HostMidiRouter router;
    REQUIRE(router.send (
                {HostMidiCommand::Kind::NoteStart, 1, 60, 100})
                .accepted);
    const auto before = router.feedback();
    REQUIRE(before.noteCount == 1);
    const auto oldChannel = before.notes[0].channel;

    const auto resumed = router.resumeActiveNotes(true);
    REQUIRE(messageCount (resumed) == 4);

    const auto after = router.feedback();
    REQUIRE(after.noteCount == 1);
    CHECK(after.notes[0].voiceId == 1);
    CHECK(after.notes[0].channel != oldChannel);
}

TEST_CASE("a local +50 cent note keeps its own channel and its flag through a resume")
{
    HostMidiRouter router;
    HostMidiCommand raised {HostMidiCommand::Kind::NoteStart, 1, 69, 100};
    raised.quarterTone = true;
    const auto raisedStart = router.send (raised);
    REQUIRE(raisedStart.accepted);
    const auto ordinary = router.send ({HostMidiCommand::Kind::NoteStart, 2, 69, 100});
    REQUIRE(ordinary.accepted);
    // The typed flag goes to the engine with the note-on. The router sends no CC 119.
    for (const auto event : raisedStart.messages)
        CHECK_FALSE(event.getMessage().isControllerOfType (119));

    auto snapshot = router.feedback();
    const auto raisedChannel = channel (snapshot, 1);
    const auto ordinaryChannel = channel (snapshot, 2);
    CHECK(raisedChannel != ordinaryChannel);
    CHECK(feedback (snapshot, 1).quarterTone);
    CHECK_FALSE(feedback (snapshot, 2).quarterTone);
    CHECK(router.isLocalQuarterTone (raisedChannel));
    CHECK_FALSE(router.isLocalQuarterTone (ordinaryChannel));

    // A replay moves the voices, and the flag stays with the raised voice.
    (void) router.resumeActiveNotes (true);
    snapshot = router.feedback();
    CHECK(router.isLocalQuarterTone (channel (snapshot, 1)));
    CHECK_FALSE(router.isLocalQuarterTone (channel (snapshot, 2)));

    const auto moved = channel (snapshot, 1);
    REQUIRE(router.send ({HostMidiCommand::Kind::NoteEnd, 1, 69, 64}).accepted);
    CHECK_FALSE(router.isLocalQuarterTone (moved));
    snapshot = router.feedback();
    CHECK(feedback (snapshot, 2).note == 69);
}

TEST_CASE("MIDI reset clears external notes and their resume values")
{
    solstice::host::LiveAudio liveAudio;
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::pitchWheel (2, 11000));
    liveAudio.receiveExternalMidi (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 64, static_cast<juce::uint8> (91)));
    REQUIRE(liveAudio.feedback().noteCount == 1);

    liveAudio.resetMidi();

    CHECK(liveAudio.feedback().noteCount == 0);
}

TEST_CASE("external reset messages clear notes and expression")
{
    HostMidiRouter router;
    router.receiveExternal (
        "seaboard", juce::MidiMessage::pitchWheel (2, 11000));
    router.receiveExternal (
        "seaboard", juce::MidiMessage::channelPressureChange (2, 91));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 64, static_cast<juce::uint8> (90)));
    router.receiveExternal (
        "keyboard",
        juce::MidiMessage::noteOn (
            3, 67, static_cast<juce::uint8> (80)));

    router.receiveExternal (
        "seaboard", juce::MidiMessage::allNotesOff (2));
    auto feedback = router.feedback();
    REQUIRE(feedback.noteCount == 1);
    CHECK(std::string (feedback.notes[0].sourceId.data()) == "keyboard");

    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 65, static_cast<juce::uint8> (70)));
    feedback = router.feedback();
    const auto restored = std::find_if (
        feedback.notes.begin(),
        feedback.notes.begin() + feedback.noteCount,
        [] (const auto& note)
        {
            return note.note == 65;
        });
    REQUIRE(restored != feedback.notes.begin() + feedback.noteCount);
    CHECK(restored->pressure == 0);
    CHECK(restored->pitchBend == 8192);

    router.receiveExternal (
        "seaboard", juce::MidiMessage::allSoundOff (2));
    feedback = router.feedback();
    CHECK(std::none_of (
        feedback.notes.begin(),
        feedback.notes.begin() + feedback.noteCount,
        [] (const auto& note)
        {
            return std::string_view (note.sourceId.data()) == "seaboard";
        }));

    router.receiveExternal (
        "keyboard", juce::MidiMessage (0xFF));
    CHECK(router.feedback().noteCount == 0);
}

TEST_CASE("a disabled MIDI input releases only its own sounding notes")
{
    HostMidiRouter router;
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (2, 60, static_cast<juce::uint8> (80)));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (3, 67, static_cast<juce::uint8> (80)));
    router.receiveExternal (
        "seaboard", juce::MidiMessage::noteOff (3, 67));
    router.receiveExternal (
        "keyboard",
        juce::MidiMessage::noteOn (4, 72, static_cast<juce::uint8> (80)));
    REQUIRE(router.send ({HostMidiCommand::Kind::NoteStart, 1, 48, 100})
                .accepted);

    const auto releases = router.releaseExternalNotes ("seaboard");
    REQUIRE(messageCount (releases) == 1);
    const auto message = (*releases.cbegin()).getMessage();
    CHECK(message.isNoteOff());
    CHECK(message.getChannel() == 2);
    CHECK(message.getNoteNumber() == 60);
    CHECK(messageCount (router.releaseExternalNotes ("seaboard")) == 0);

    static_cast<void> (router.feedback());
    const auto snapshot = router.feedback();
    REQUIRE(snapshot.noteCount == 2);
    for (std::size_t index = 0; index < snapshot.noteCount; ++index)
        CHECK(std::string (snapshot.notes[index].sourceId.data()) != "seaboard");
}

TEST_CASE("external MIDI feedback keeps each active note on one channel")
{
    HostMidiRouter router;
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 60, static_cast<juce::uint8> (80)));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 64, static_cast<juce::uint8> (90)));

    auto snapshot = router.feedback();
    REQUIRE(snapshot.noteCount == 2);
    CHECK(snapshot.notes[0].note == 60);
    CHECK(snapshot.notes[1].note == 64);

    router.receiveExternal (
        "seaboard", juce::MidiMessage::noteOff (2, 64));
    CHECK(router.feedback().noteCount == 2);
    CHECK(router.feedback().noteCount == 1);
}

TEST_CASE("external MIDI feedback keeps normalized velocities")
{
    HostMidiRouter router;
    router.receiveExternal (
        "seaboard", juce::MidiMessage::noteOn (2, 60, 0.25F));
    auto feedback = router.feedback();
    REQUIRE(feedback.noteCount == 1);
    CHECK(feedback.notes[0].strikeVelocity == 32);

    router.receiveExternal (
        "seaboard", juce::MidiMessage::noteOff (2, 60, 0.5F));
    feedback = router.feedback();
    REQUIRE(feedback.noteCount == 1);
    CHECK(feedback.notes[0].liftVelocity == 64);
}

TEST_CASE("engine replay snapshots do not consume Lift feedback")
{
    HostMidiRouter router;
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOn (
            2, 60, static_cast<juce::uint8> (100)));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::channelPressureChange (2, 90));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::pitchWheel (2, 12288));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::controllerEvent (2, 74, 110));
    router.receiveExternal (
        "seaboard",
        juce::MidiMessage::noteOff (
            2, 60, static_cast<juce::uint8> (55)));

    const auto replay = router.feedbackSnapshot();
    REQUIRE(replay.noteCount == 1);
    CHECK_FALSE(replay.notes[0].active);
    CHECK(replay.notes[0].strikeVelocity == 100);
    CHECK(replay.notes[0].pressure == 90);
    CHECK(replay.notes[0].pitchBend == 12288);
    CHECK(replay.notes[0].slide == 110);
    CHECK(replay.notes[0].liftVelocity == 55);

    const auto piano = router.feedback();
    REQUIRE(piano.noteCount == 1);
    CHECK_FALSE(piano.notes[0].active);
    CHECK(piano.notes[0].liftVelocity == 55);
    CHECK(router.feedback().noteCount == 0);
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
    juce::MidiMessageCollector collector;
    collector.reset (48000.0);
    for (const auto event : configuration)
    {
        auto message = event.getMessage();
        message.setTimeStamp (
            juce::Time::getMillisecondCounterHiRes() * 0.001);
        collector.addMessageToQueue (message);
    }
    juce::MidiBuffer block;
    collector.removeNextBlockOfMessages (block, 512);
    CHECK(messageCount (block) == messageCount (configuration));
    CHECK(router.pitchBendRange() == 48);
}

TEST_CASE("one MPE layout sets the piano channels and the configuration message")
{
    using solstice::host::MpeLayout;
    const auto start = [] (HostMidiRouter& router, std::uint64_t voice)
    {
        return router.send ({ HostMidiCommand::Kind::NoteStart, voice, 60, 100 });
    };
    const auto rpnChannels = [] (const juce::MidiBuffer& messages)
    {
        std::vector<int> channels;
        for (const auto event : messages)
            channels.push_back (event.getMessage().getChannel());
        return channels;
    };

    SUBCASE("the default is the lower zone with 15 member channels")
    {
        const MpeLayout layout;
        CHECK(layout.firstChannel() == 2);
        CHECK(layout.lastChannel() == 16);
        HostMidiRouter router;
        // The MPE Configuration Message comes first, on the master channel.
        const auto channels = rpnChannels (router.configurationMessages());
        REQUIRE_FALSE(channels.empty());
        CHECK(channels.front() == 1);
    }

    SUBCASE("a lower zone with four members plays four notes on channels 2 to 5")
    {
        HostMidiRouter router;
        router.setLayout ({ true, false, 4 });
        for (std::uint64_t voice = 1; voice <= 4; ++voice)
        {
            REQUIRE(start (router, voice).accepted);
            CHECK(channel (router.feedback(), voice) == static_cast<int> (voice) + 1);
        }
        CHECK_FALSE(start (router, 5).accepted);
    }

    SUBCASE("an upper zone uses master channel 16 and the member channels under it")
    {
        HostMidiRouter router;
        router.setLayout ({ true, true, 3 });
        const auto channels = rpnChannels (router.configurationMessages());
        REQUIRE_FALSE(channels.empty());
        CHECK(channels.front() == 16);
        for (std::uint64_t voice = 1; voice <= 3; ++voice)
        {
            REQUIRE(start (router, voice).accepted);
            CHECK(channel (router.feedback(), voice) == 12 + static_cast<int> (voice));
        }
        CHECK_FALSE(start (router, 4).accepted);

        // Outside the member range, only channels 1 and 16 play.
        router.receiveExternal ("keys", juce::MidiMessage::noteOn (2, 64, static_cast<juce::uint8> (90)));
        CHECK(router.feedback().noteCount == 3);
        router.receiveExternal ("keys", juce::MidiMessage::noteOn (1, 64, static_cast<juce::uint8> (90)));
        router.receiveExternal ("keys", juce::MidiMessage::noteOn (16, 67, static_cast<juce::uint8> (90)));
        CHECK(router.feedback().noteCount == 5);
    }

    SUBCASE("with MPE off, each channel from 1 to 16 plays")
    {
        HostMidiRouter router;
        router.setLayout ({ false, false, 15 });
        CHECK(router.configurationMessages().getNumEvents() > 0);
        REQUIRE(start (router, 1).accepted);
        CHECK(channel (router.feedback(), 1) == 1);
        router.receiveExternal ("keys", juce::MidiMessage::noteOn (1, 64, static_cast<juce::uint8> (90)));
        CHECK(router.feedback().noteCount == 2);
    }
}
