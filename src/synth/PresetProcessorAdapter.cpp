#include "PresetProcessorAdapter.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace solstice::synth
{
int MidiChannelLayout::members() const noexcept
{
    return std::clamp (memberChannels, 1, 15);
}

int MidiChannelLayout::masterChannel() const noexcept
{
    return mode == MidiChannelMode::Upper ? 16 : 1;
}

int MidiChannelLayout::firstMemberChannel() const noexcept
{
    return mode == MidiChannelMode::Upper
        ? 16 - members()
        : 2;
}

int MidiChannelLayout::lastMemberChannel() const noexcept
{
    return mode == MidiChannelMode::Upper
        ? 15
        : 1 + members();
}

PresetProcessorAdapter::PresetProcessorAdapter (
    PresetProcessor& processor) noexcept
    : processor_ (processor)
{
}

void PresetProcessorAdapter::processBlock (
    juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer& midi,
    const PerformanceSnapshot& performance,
    const MidiChannelLayout& layout) noexcept
{
    const auto frameCount = static_cast<std::size_t> (
        std::max (0, buffer.getNumSamples()));
    const auto channels = std::max (
        0, std::min (buffer.getNumChannels(), 2));
    for (int channel = 0; channel < channels; ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    std::size_t eventCount = 0;
    for (const auto event : midi)
    {
        if (eventCount == events_.size())
            break;
        const auto message = event.getMessage();
        const auto offset = static_cast<std::size_t> (
            std::clamp (
                event.samplePosition, 0, std::numeric_limits<int>::max()));
        auto mapped = MidiEvent {};
        mapped.sampleOffset = offset;
        mapped.channel = message.getChannel();
        if (message.isNoteOnOrOff())
        {
            mapped.type = message.isNoteOn()
                ? MidiEvent::Type::NoteOn
                : MidiEvent::Type::NoteOff;
            mapped.note = message.getNoteNumber();
            mapped.velocity = static_cast<int> (
                std::round (message.getFloatVelocity() * 127.0F));
        }
        else if (message.isPitchWheel())
        {
            mapped.type = MidiEvent::Type::PitchBend;
            mapped.value = message.getPitchWheelValue();
        }
        else if (message.isControllerOfType (74))
        {
            mapped.type = MidiEvent::Type::ControlChange;
            mapped.controller = 74;
            mapped.value = message.getControllerValue();
        }
        else if (message.isChannelPressure())
        {
            mapped.type = MidiEvent::Type::ChannelPressure;
            mapped.value = message.getChannelPressureValue();
        }
        else if (message.isControllerOfType (123))
        {
            mapped.type = MidiEvent::Type::AllNotesOff;
            mapped.velocity = 64;
        }
        else if (message.isControllerOfType (120))
        {
            mapped.type = MidiEvent::Type::AllSoundOff;
        }
        else if (message.getRawDataSize() == 1
                 && message.getRawData()[0] == 0xFFU)
        {
            mapped.type = MidiEvent::Type::Reset;
            mapped.channel = 0;
        }
        else
            continue;
        const auto append = [&] (const MidiEvent& item)
        {
            if (eventCount < events_.size())
                events_[eventCount++] = item;
        };
        if (layout.mode == MidiChannelMode::Standard
            || mapped.type == MidiEvent::Type::Reset)
        {
            append (mapped);
            continue;
        }
        const auto master = layout.masterChannel();
        if (mapped.channel == master
            && (mapped.type == MidiEvent::Type::PitchBend
                || mapped.type == MidiEvent::Type::AllNotesOff
                || mapped.type == MidiEvent::Type::AllSoundOff))
        {
            for (int channel = layout.firstMemberChannel();
                 channel <= layout.lastMemberChannel(); ++channel)
            {
                auto member = mapped;
                member.channel = channel;
                append (member);
            }
            continue;
        }
        if (mapped.channel >= layout.firstMemberChannel()
            && mapped.channel <= layout.lastMemberChannel())
            append (mapped);
    }
    for (std::size_t index = 1; index < eventCount; ++index)
    {
        for (std::size_t next = index; next > 0
             && events_[next].sampleOffset < events_[next - 1].sampleOffset;
             --next)
            std::swap (events_[next], events_[next - 1]);
    }

    std::size_t position = 0;
    while (position < frameCount)
    {
        const auto frames = std::min (
            StereoBlock::frames, frameCount - position);
        std::size_t count = 0;
        for (std::size_t index = 0; index < eventCount; ++index)
        {
            const auto& event = events_[index];
            if (event.sampleOffset < position
                || event.sampleOffset >= position + frames)
                continue;
            chunkEvents_[count++] = event;
            chunkEvents_[count - 1].sampleOffset -= position;
        }
        processor_.processBlock (
            block_, chunkEvents_.data(), count, frames, performance);
        const auto copied = static_cast<int> (frames);
        if (channels > 0)
            buffer.copyFrom (
                0, static_cast<int> (position),
                block_.left.data(), copied);
        if (channels > 1)
            buffer.copyFrom (
                1, static_cast<int> (position),
                block_.right.data(), copied);
        position += frames;
    }
    midi.clear();
}

void PresetProcessorAdapter::reset() noexcept
{
    processor_.reset();
}
} // namespace solstice::synth
