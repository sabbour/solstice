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
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    for (const auto event : messages)
    {
        auto message = event.getMessage();
        // MidiBuffer sample positions replace the original timestamp on read.
        if (message.getTimeStamp() <= 0.0)
            message.setTimeStamp (now);
        collector.addMessageToQueue (message);
    }
}

class HostMidiRouter::Impl
{
public:
    struct ExternalExpression
    {
        std::array<char, hostMidiSourceIdCapacity> sourceId {};
        int channel = 0;
        int pressure = 0;
        int pitchBend = 8192;
        int slide = 64;
    };

    std::mutex lock;
    std::array<std::uint64_t, 17> localVoices {};
    std::array<int, 17> localNotes {};
    std::array<HostMidiFeedbackNote, hostMidiFeedbackCapacity> notes {};
    std::size_t noteCount = 0;
    std::array<ExternalExpression, hostMidiFeedbackCapacity> externalExpressions {};
    std::size_t externalExpressionCount = 0;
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
        const int channel,
        const int note = -1)
    {
        for (std::size_t index = 0; index < noteCount; ++index)
            if (! notes[index].local
                && notes[index].channel == channel
                && (note < 0 || notes[index].note == note)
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

    ExternalExpression* findExternalExpression (
        const std::string_view sourceId,
        const int channel)
    {
        for (std::size_t index = 0;
             index < externalExpressionCount;
             ++index)
            if (externalExpressions[index].channel == channel
                && sourceMatches (
                    externalExpressions[index].sourceId, sourceId))
                return externalExpressions.data() + index;
        return externalExpressions.data() + externalExpressionCount;
    }

    ExternalExpression* getExternalExpression (
        const std::string_view sourceId,
        const int channel)
    {
        auto* expression = findExternalExpression (sourceId, channel);
        if (expression
                != externalExpressions.data() + externalExpressionCount
            )
            return expression;
        if (externalExpressionCount >= externalExpressions.size())
            return nullptr;
        expression = externalExpressions.data() + externalExpressionCount++;
        setSourceId (expression->sourceId, sourceId);
        expression->channel = channel;
        return expression;
    }

    void removeExternalExpressions (const std::string_view sourceId)
    {
        const auto first = std::remove_if (
            externalExpressions.begin(),
            externalExpressions.begin() + externalExpressionCount,
            [sourceId] (const ExternalExpression& expression)
            {
                return sourceMatches (expression.sourceId, sourceId);
            });
        externalExpressionCount =
            static_cast<std::size_t> (first - externalExpressions.begin());
    }

    void clearExternalState (
        const std::string_view sourceId, const int channel = 0)
    {
        auto notesEnd = std::remove_if (
            notes.begin(), notes.begin() + noteCount,
            [sourceId, channel] (const HostMidiFeedbackNote& note)
            {
                return ! note.local
                    && (channel == 0 || note.channel == channel)
                    && sourceMatches (note.sourceId, sourceId);
            });
        noteCount = static_cast<std::size_t> (notesEnd - notes.begin());
        auto expressionsEnd = std::remove_if (
            externalExpressions.begin(),
            externalExpressions.begin() + externalExpressionCount,
            [sourceId, channel] (const ExternalExpression& expression)
            {
                return (channel == 0 || expression.channel == channel)
                    && sourceMatches (expression.sourceId, sourceId);
            });
        externalExpressionCount = static_cast<std::size_t> (
            expressionsEnd - externalExpressions.begin());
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
            || command.value == 0
            || ! validMidi7Bit (command.startPressure)
            || ! validMidi7Bit (command.startSlide)
            || command.startPitchBend < 0
            || command.startPitchBend > 16383)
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
        feedback.pressure = command.startPressure;
        feedback.pitchBend = command.startPitchBend;
        feedback.slide = command.startSlide;
        feedback.active = true;
        feedback.local = true;
        feedback.quarterTone = command.quarterTone;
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
               juce::MidiMessage::pitchWheel (channel, command.startPitchBend));
        stamp (result.messages,
               juce::MidiMessage::channelPressureChange (channel, command.startPressure));
        stamp (result.messages,
               juce::MidiMessage::controllerEvent (channel, 74, command.startSlide));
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
    if (message.getRawDataSize() == 1
        && message.getRawData()[0] == 0xFFU)
    {
        impl->clearExternalState (sourceId);
        return;
    }
    if (message.isControllerOfType (120)
        || message.isControllerOfType (123))
    {
        impl->clearExternalState (sourceId, channel);
        return;
    }
    const auto masterChannel =
        impl->layout.upperZone ? mpeLastMemberChannel
                               : mpeMasterChannel;
    if (channel < 1 || channel > 16
        || (impl->layout.enabled
            && (channel < impl->layout.firstChannel()
                || channel > impl->layout.lastChannel())
            && channel != masterChannel))
        return;

    auto* note = message.isNoteOn() || message.isNoteOff()
        ? impl->findExternal (
            sourceId, channel, message.getNoteNumber())
        : nullptr;

    if (message.isNoteOn())
    {
        auto* expression =
            impl->findExternalExpression (sourceId, channel);
        HostMidiFeedbackNote feedback;
        setSourceId (feedback.sourceId, sourceId);
        feedback.channel = channel;
        feedback.note = message.getNoteNumber();
        feedback.strikeVelocity = static_cast<int> (
            std::round (message.getFloatVelocity() * 127.0F));
        feedback.active = true;
        if (expression
            != impl->externalExpressions.data()
                   + impl->externalExpressionCount)
        {
            feedback.pressure = expression->pressure;
            feedback.pitchBend = expression->pitchBend;
            feedback.slide = expression->slide;
        }
        if (note != nullptr
            && note != impl->notes.data() + impl->noteCount)
            *note = feedback;
        else if (impl->noteCount < impl->notes.size())
            impl->notes[impl->noteCount++] = feedback;
        return;
    }

    if (message.isNoteOff())
    {
        if (note != nullptr
            && note != impl->notes.data() + impl->noteCount)
        {
            note->active = false;
            note->liftVelocity = static_cast<int> (
                std::round (message.getFloatVelocity() * 127.0F));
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

    const auto isPressure = message.isChannelPressure();
    const auto isPitch = message.isPitchWheel();
    const auto isSlide = message.isControllerOfType (74);
    if (! isPressure && ! isPitch && ! isSlide)
        return;
    auto* expression = impl->getExternalExpression (sourceId, channel);
    if (expression == nullptr)
        return;
    if (isPressure)
        expression->pressure = message.getChannelPressureValue();
    else if (isPitch)
        expression->pitchBend = message.getPitchWheelValue();
    else
        expression->slide = message.getControllerValue();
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

HostMidiFeedbackSnapshot HostMidiRouter::feedbackSnapshot() const
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    HostMidiFeedbackSnapshot snapshot;
    snapshot.noteCount = impl->noteCount;
    std::copy_n (impl->notes.begin(),
                 impl->noteCount,
                 snapshot.notes.begin());
    return snapshot;
}

bool HostMidiRouter::isLocalQuarterTone (const int channel) const
{
    if (channel < 1 || channel > 16)
        return false;
    const std::lock_guard<std::mutex> guard (impl->lock);
    const auto voice = impl->localVoices[static_cast<std::size_t> (channel)];
    if (voice == 0)
        return false;
    for (std::size_t index = 0; index < impl->noteCount; ++index)
    {
        const auto& note = impl->notes[index];
        if (note.local && note.active && note.voiceId == voice)
            return note.quarterTone;
    }
    return false;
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

juce::MidiBuffer HostMidiRouter::resumeActiveNotes(
    const bool moveLocalVoices)
{
    juce::MidiBuffer messages;
    const std::lock_guard<std::mutex> guard (impl->lock);
    if (moveLocalVoices)
    {
        std::array<bool, 17> externalBusy {};
        for (std::size_t index = 0; index < impl->noteCount; ++index)
        {
            const auto& note = impl->notes[index];
            if (! note.local && note.active)
                externalBusy[static_cast<std::size_t>(note.channel)] = true;
        }
        impl->localVoices.fill (0);
        impl->localNotes.fill (0);
        for (std::size_t index = 0; index < impl->noteCount; ++index)
        {
            auto& note = impl->notes[index];
            if (! note.local || ! note.active)
                continue;
            const auto first = impl->layout.firstChannel();
            const auto last = impl->layout.lastChannel();
            const int start = note.channel;
            int selected = 0;
            for (int step = 1; step <= last - first + 1; ++step)
            {
                const int offset = start - first + step;
                const int candidate =
                    first + offset % (last - first + 1);
                const auto position = static_cast<std::size_t>(candidate);
                if (! externalBusy[position]
                    && impl->localVoices[position] == 0)
                {
                    selected = candidate;
                    break;
                }
            }
            if (selected == 0)
                selected = note.channel;
            const auto position = static_cast<std::size_t>(selected);
            impl->localVoices[position] = note.voiceId;
            impl->localNotes[position] = note.note;
            note.channel = selected;
        }
    }
    for (std::size_t index = 0; index < impl->noteCount; ++index)
    {
        const auto& note = impl->notes[index];
        if (! note.active)
            continue;
        stamp (
            messages,
            juce::MidiMessage::pitchWheel (note.channel, note.pitchBend));
        stamp (
            messages,
            juce::MidiMessage::channelPressureChange (
                note.channel, note.pressure));
        stamp (
            messages,
            juce::MidiMessage::controllerEvent (
                note.channel, 74, note.slide));
        stamp (
            messages,
            juce::MidiMessage::noteOn (
                note.channel,
                note.note,
                static_cast<juce::uint8> (note.strikeVelocity)));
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
    impl->removeExternalExpressions (sourceId);
    return messages;
}

void HostMidiRouter::clear()
{
    const std::lock_guard<std::mutex> guard (impl->lock);
    impl->localVoices.fill (0);
    impl->localNotes.fill (0);
    impl->noteCount = 0;
    impl->externalExpressionCount = 0;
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
