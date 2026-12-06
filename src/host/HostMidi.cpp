#include "HostMidi.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <mutex>
#include <utility>

namespace solstice::host
{
namespace
{
constexpr std::string_view localSource = "local";

void stamp (juce::MidiBuffer& messages,
            const juce::MidiMessage& message)
{
    auto stamped = message;
    stamped.setTimeStamp (juce::Time::getMillisecondCounterHiRes());
    messages.addEvent (stamped, 0);
}

bool validMidi7Bit (const int value)
{
    return value >= 0 && value <= 127;
}
} // namespace

class HostMidiRouter::Impl
{
public:
    std::mutex lock;
    std::array<std::uint64_t, 17> localVoices {};
    std::array<int, 17> localNotes {};
    std::vector<HostMidiFeedbackNote> notes;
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
            impl->localVoices.begin() + mpeFirstMemberChannel,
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
        for (int candidate = mpeFirstMemberChannel;
             candidate <= mpeLastMemberChannel;
             ++candidate)
        {
            const bool externalBusy = std::any_of (
                impl->notes.begin(),
                impl->notes.end(),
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
        const HostMidiFeedbackNote feedback {
            std::string (localSource),
            command.voiceId,
            channel,
            command.note,
            command.value,
            0,
            8192,
            64,
            0,
            true,
            true};
        const auto existing = std::find_if (
            impl->notes.begin(),
            impl->notes.end(),
            [&] (const HostMidiFeedbackNote& note)
            {
                return note.local && note.voiceId == command.voiceId;
            });
        if (existing == impl->notes.end())
            impl->notes.push_back (feedback);
        else
            *existing = feedback;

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
    const auto feedback = std::find_if (
        impl->notes.begin(),
        impl->notes.end(),
        [&] (const HostMidiFeedbackNote& note)
        {
            return note.local && note.active
                && note.voiceId == command.voiceId;
        });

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
    if (channel < mpeFirstMemberChannel
        || channel > mpeLastMemberChannel)
        return;

    const std::lock_guard<std::mutex> guard (impl->lock);
    auto findNote = [&]
    {
        return std::find_if (
            impl->notes.begin(),
            impl->notes.end(),
            [&] (const HostMidiFeedbackNote& note)
            {
                return ! note.local && note.active
                    && note.channel == channel
                    && note.sourceId == sourceId
                    && note.note == message.getNoteNumber();
            });
    };

    if (message.isNoteOn())
    {
        const auto existing = std::find_if (
            impl->notes.begin(),
            impl->notes.end(),
            [&] (const HostMidiFeedbackNote& note)
            {
                return ! note.local
                    && note.channel == channel
                    && note.sourceId == sourceId
                    && note.note == message.getNoteNumber();
            });
        HostMidiFeedbackNote feedback {
            std::string (sourceId),
            0,
            channel,
            message.getNoteNumber(),
            static_cast<int> (message.getVelocity()),
            0,
            8192,
            64,
            0,
            true,
            false};
        if (existing == impl->notes.end())
            impl->notes.push_back (std::move (feedback));
        else
            *existing = std::move (feedback);
        return;
    }

    auto note = findNote();
    if (message.isNoteOff())
    {
        if (note != impl->notes.end())
        {
            note->active = false;
            note->liftVelocity =
                static_cast<int> (message.getVelocity());
        }
        return;
    }

    for (auto& feedback : impl->notes)
    {
        if (feedback.local || ! feedback.active
            || feedback.channel != channel
            || feedback.sourceId != sourceId)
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
    return {impl->notes};
}

juce::MidiBuffer HostMidiRouter::releaseLocalNotes()
{
    juce::MidiBuffer messages;
    const std::lock_guard<std::mutex> guard (impl->lock);
    for (int channel = mpeFirstMemberChannel;
         channel <= mpeLastMemberChannel;
         ++channel)
    {
        if (impl->localVoices[channel] == 0)
            continue;
        stamp (
            messages,
            juce::MidiMessage::noteOff (
                channel, impl->localNotes[channel], 64.0F));
        for (auto& note : impl->notes)
            if (note.local && note.active
                && note.voiceId == impl->localVoices[channel])
            {
                note.active = false;
                note.liftVelocity = 64;
            }
        impl->localVoices[channel] = 0;
        impl->localNotes[channel] = 0;
    }
    return messages;
}

void HostMidiRouter::clear()
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    impl->localVoices.fill (0);
    impl->localNotes.fill (0);
    impl->notes.clear();
}

juce::MidiBuffer HostMidiRouter::configurationMessages() const
{
    return juce::MPEMessages::setLowerZone (
        mpeLastMemberChannel - mpeMasterChannel,
        mpeMemberPitchBendRange,
        2);
}

int HostMidiRouter::pitchBendRange() noexcept
{
    return mpeMemberPitchBendRange;
}
} // namespace solstice::host
