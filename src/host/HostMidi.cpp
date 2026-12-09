#include "HostMidi.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>
#include <utility>

namespace solstice::host
{
namespace
{
void stamp (juce::MidiBuffer& messages,
            const juce::MidiMessage& message)
{
    auto stamped = message;
    stamped.setTimeStamp (
        juce::Time::getMillisecondCounterHiRes() * 0.001);
    messages.addEvent (stamped, 0);
}

void setSourceId (std::array<char, hostMidiSourceIdCapacity>& target,
                  const std::string_view sourceId)
{
    target.fill (0);
    const auto count = std::min (sourceId.size(), target.size() - 1);
    std::memcpy (target.data(), sourceId.data(), count);
}

bool sourceMatches (
    const std::array<char, hostMidiSourceIdCapacity>& source,
    const std::string_view sourceId)
{
    return std::string_view (source.data())
        == sourceId.substr (0, hostMidiSourceIdCapacity - 1);
}

bool validMidi7Bit (const int value)
{
    return value >= 0 && value <= 127;
}
} // namespace

int MpeLayout::members() const noexcept
{
    return std::clamp (memberChannels, 1, 15);
}

int MpeLayout::firstChannel() const noexcept
{
    if (! enabled)
        return 1;
    return upperZone ? 16 - members() : mpeFirstMemberChannel;
}

int MpeLayout::lastChannel() const noexcept
{
    if (! enabled)
        return 16;
    return upperZone ? 15 : mpeMasterChannel + members();
}

void queueMidiMessages(
    const juce::MidiBuffer& messages,
    juce::MidiMessageCollector& collector)
{
    for (const auto event : messages)
        collector.addMessageToQueue(event.getMessage());
}

class HostMidiRouter::Impl
{
public:
    std::mutex lock;
    std::array<std::uint64_t, 17> localVoices {};
    std::array<int, 17> localNotes {};
    std::array<HostMidiFeedbackNote, hostMidiFeedbackCapacity> notes {};
    std::size_t noteCount = 0;
    MpeLayout layout;

    HostMidiFeedbackNote* findLocal (const std::uint64_t voiceId)
    {
        for (std::size_t index = 0; index < noteCount; ++index)
            if (notes[index].local && notes[index].voiceId == voiceId)
                return notes.data() + index;
        return notes.data() + noteCount;
    }

    HostMidiFeedbackNote* findExternal (
        const std::string_view sourceId,
        const int channel)
    {
        for (std::size_t index = 0; index < noteCount; ++index)
            if (! notes[index].local
                && notes[index].channel == channel
                && sourceMatches (notes[index].sourceId, sourceId))
                return notes.data() + index;
        return notes.data() + noteCount;
    }

    void removeReleased()
    {
        const auto first = std::remove_if (
            notes.begin(),
            notes.begin() + noteCount,
            [] (const HostMidiFeedbackNote& note)
            {
                return ! note.active;
            });
        noteCount =
            static_cast<std::size_t> (first - notes.begin());
    }
};

HostMidiRouter::HostMidiRouter()
    : impl (std::make_unique<Impl>())
{
}

HostMidiRouter::~HostMidiRouter() = default;

HostMidiCommandResult HostMidiRouter::send (
    const HostMidiCommand& command)
{
    HostMidiCommandResult result;
    const std::lock_guard<std::mutex> guard (impl->lock);

    auto findLocal = [&]
    {
        return std::find (
            impl->localVoices.begin() + 1,
            impl->localVoices.end(),
            command.voiceId);
    };

    if (command.voiceId == 0)
    {
        result.error = "Local MIDI voice ID must not be zero.";
        return result;
    }

    auto voice = findLocal();
    if (command.kind == HostMidiCommand::Kind::NoteStart)
    {
        if (! validMidi7Bit (command.note)
            || ! validMidi7Bit (command.value)
            || command.value == 0)
        {
            result.error = "Local MIDI note or strike velocity is invalid.";
            return result;
        }
        if (voice != impl->localVoices.end())
        {
            result.error = "Local MIDI voice is active.";
            return result;
        }

        int channel = 0;
        for (int candidate = impl->layout.firstChannel();
             candidate <= impl->layout.lastChannel();
             ++candidate)
        {
            const bool externalBusy = std::any_of (
                impl->notes.begin(),
                impl->notes.begin() + impl->noteCount,
                [candidate] (const HostMidiFeedbackNote& note)
                {
                    return note.active && ! note.local
                        && note.channel == candidate;
                });
            if (impl->localVoices[candidate] == 0 && ! externalBusy)
            {
                channel = candidate;
                break;
            }
        }
        if (channel == 0)
            return result;

        impl->localVoices[channel] = command.voiceId;
        impl->localNotes[channel] = command.note;
        HostMidiFeedbackNote feedback;
        setSourceId (feedback.sourceId, "local");
        feedback.voiceId = command.voiceId;
        feedback.channel = channel;
        feedback.note = command.note;
        feedback.strikeVelocity = command.value;
        feedback.active = true;
        feedback.local = true;
        impl->removeReleased();
        const auto existing = impl->findLocal (command.voiceId);
        if (existing != impl->notes.data() + impl->noteCount)
            *existing = feedback;
        else if (impl->noteCount < impl->notes.size())
            impl->notes[impl->noteCount++] = feedback;
        else
        {
            impl->localVoices[channel] = 0;
            impl->localNotes[channel] = 0;
            return result;
        }

        stamp (result.messages,
               juce::MidiMessage::pitchWheel (channel, 8192));
        stamp (result.messages,
               juce::MidiMessage::channelPressureChange (channel, 0));
        stamp (result.messages,
               juce::MidiMessage::controllerEvent (channel, 74, 64));
        stamp (result.messages,
               juce::MidiMessage::noteOn (channel, command.note,
                                         static_cast<juce::uint8> (
                                             command.value)));
        result.accepted = true;
        return result;
    }

    if (voice == impl->localVoices.end())
    {
        result.error = "Local MIDI voice is not active.";
        return result;
    }
    const auto channel =
        static_cast<int> (std::distance (impl->localVoices.begin(), voice));
    const auto feedback = impl->findLocal (command.voiceId);
    if (feedback == impl->notes.data() + impl->noteCount
        || ! feedback->active)
    {
        result.error = "Local MIDI feedback slot is unavailable.";
        return result;
    }

    switch (command.kind)
    {
    case HostMidiCommand::Kind::Pressure:
        if (! validMidi7Bit (command.value))
            break;
        feedback->pressure = command.value;
        stamp (
            result.messages,
            juce::MidiMessage::channelPressureChange (
                channel, command.value));
        result.accepted = true;
        return result;
    case HostMidiCommand::Kind::PitchBend:
        if (command.value < 0 || command.value > 16383)
            break;
        feedback->pitchBend = command.value;
        stamp (result.messages,
               juce::MidiMessage::pitchWheel (channel, command.value));
        result.accepted = true;
        return result;
    case HostMidiCommand::Kind::Slide:
        if (! validMidi7Bit (command.value))
            break;
        feedback->slide = command.value;
        stamp (
            result.messages,
            juce::MidiMessage::controllerEvent (
                channel, 74, command.value));
        result.accepted = true;
        return result;
    case HostMidiCommand::Kind::NoteEnd:
        if (! validMidi7Bit (command.value))
            break;
        feedback->active = false;
        feedback->liftVelocity = command.value;
        stamp (
            result.messages,
            juce::MidiMessage::noteOff (
                channel,
                impl->localNotes[channel],
                static_cast<juce::uint8> (command.value)));
        impl->localVoices[channel] = 0;
        impl->localNotes[channel] = 0;
        result.accepted = true;
        return result;
    case HostMidiCommand::Kind::NoteStart:
        break;
    }

    result.error = "Local MIDI command value is invalid.";
    return result;
}

void HostMidiRouter::receiveExternal (
    const std::string_view sourceId,
    const juce::MidiMessage& message)
{
    const auto channel = message.getChannel();
    const std::lock_guard<std::mutex> guard (impl->lock);
    if (channel < impl->layout.firstChannel()
        || channel > impl->layout.lastChannel())
        return;

    auto* note = impl->findExternal (sourceId, channel);

    if (message.isNoteOn())
    {
        HostMidiFeedbackNote feedback;
        setSourceId (feedback.sourceId, sourceId);
        feedback.channel = channel;
        feedback.note = message.getNoteNumber();
        feedback.strikeVelocity =
            static_cast<int> (message.getVelocity());
        feedback.active = true;
        if (note != impl->notes.data() + impl->noteCount)
            *note = feedback;
        else if (impl->noteCount < impl->notes.size())
            impl->notes[impl->noteCount++] = feedback;
        return;
    }

    if (message.isNoteOff())
    {
        if (note != impl->notes.data() + impl->noteCount)
        {
            note->active = false;
            note->liftVelocity =
                static_cast<int> (message.getVelocity());
        }
        return;
    }

    for (std::size_t index = 0; index < impl->noteCount; ++index)
    {
        auto& feedback = impl->notes[index];
        if (feedback.local || ! feedback.active
            || feedback.channel != channel
            || ! sourceMatches (feedback.sourceId, sourceId))
            continue;
        if (message.isChannelPressure())
            feedback.pressure = message.getChannelPressureValue();
        else if (message.isPitchWheel())
            feedback.pitchBend = message.getPitchWheelValue();
        else if (message.isControllerOfType (74))
            feedback.slide = message.getControllerValue();
    }
}

HostMidiFeedbackSnapshot HostMidiRouter::feedback() const
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    HostMidiFeedbackSnapshot snapshot;
    snapshot.noteCount = impl->noteCount;
    std::copy_n (impl->notes.begin(),
                 impl->noteCount,
                 snapshot.notes.begin());
    impl->removeReleased();
    return snapshot;
}

juce::MidiBuffer HostMidiRouter::releaseLocalNotes()
{
    juce::MidiBuffer messages;
    const std::lock_guard<std::mutex> guard (impl->lock);
    // A layout change can leave a local voice outside the new range, so the release reads every channel.
    for (int channel = 1; channel <= 16; ++channel)
    {
        if (impl->localVoices[channel] == 0)
            continue;
        stamp (
            messages,
            juce::MidiMessage::noteOff (
                channel, impl->localNotes[channel], 64.0F));
        for (std::size_t index = 0; index < impl->noteCount; ++index)
        {
            auto& note = impl->notes[index];
            if (note.local && note.active
                && note.voiceId == impl->localVoices[channel])
            {
                note.active = false;
                note.liftVelocity = 64;
            }
        }
        impl->localVoices[channel] = 0;
        impl->localNotes[channel] = 0;
    }
    return messages;
}

juce::MidiBuffer HostMidiRouter::releaseExternalNotes (
    const std::string_view sourceId)
{
    juce::MidiBuffer messages;
    const std::lock_guard<std::mutex> guard (impl->lock);
    for (std::size_t index = 0; index < impl->noteCount; ++index)
    {
        auto& note = impl->notes[index];
        if (note.local || ! note.active
            || ! sourceMatches (note.sourceId, sourceId))
            continue;
        stamp (messages,
               juce::MidiMessage::noteOff (note.channel, note.note, 64.0F));
        note.active = false;
        note.liftVelocity = 64;
    }
    return messages;
}

void HostMidiRouter::clear()
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    impl->localVoices.fill (0);
    impl->localNotes.fill (0);
    impl->noteCount = 0;
}

void HostMidiRouter::setLayout (const MpeLayout& layout)
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    impl->layout = layout;
}

MpeLayout HostMidiRouter::layout() const
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    return impl->layout;
}

juce::MidiBuffer HostMidiRouter::configurationMessages() const
{
    const auto current = layout();
    if (! current.enabled)
        return juce::MPEMessages::clearAllZones();
    return current.upperZone
        ? juce::MPEMessages::setUpperZone (current.members(), mpeMemberPitchBendRange, 2)
        : juce::MPEMessages::setLowerZone (current.members(), mpeMemberPitchBendRange, 2);
}

int HostMidiRouter::pitchBendRange() noexcept
{
    return mpeMemberPitchBendRange;
}
} // namespace solstice::host
