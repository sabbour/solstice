#include "PresetProcessorAdapter.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace solstice::synth
{
std::uint32_t MidiChannelLayout::pack() const noexcept
{
    const auto settings = notes.valid() ? notes : midi::NoteSettings {};
    return static_cast<std::uint32_t> (mode)
        | (static_cast<std::uint32_t> (members()) << 2)
        | (static_cast<std::uint32_t> (settings.standardChannel) << 6)
        | (static_cast<std::uint32_t> (settings.standardBend) << 11)
        | (static_cast<std::uint32_t> (settings.memberBend) << 18)
        | (static_cast<std::uint32_t> (settings.globalBend) << 25);
}

MidiChannelLayout MidiChannelLayout::unpack (const std::uint32_t value) noexcept
{
    return {static_cast<MidiChannelMode> (value & 3), static_cast<int> ((value >> 2) & 15),
        {static_cast<int> ((value >> 6) & 31), static_cast<int> ((value >> 11) & 127),
         static_cast<int> ((value >> 18) & 127), static_cast<int> (value >> 25)}};
}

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
    const MidiChannelLayout& layout,
    const AdditionalMidiEvent* additional,
    const std::size_t additionalCount) noexcept
{
    const auto frameCount = static_cast<std::size_t> (
        std::max (0, buffer.getNumSamples()));
    const auto channels = std::max (
        0, std::min (buffer.getNumChannels(), 2));
    for (int channel = 0; channel < channels; ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    std::size_t dawEventCount = 0;
    // A new channel filter could otherwise discard a held note's release.
    const bool resetLayout = hasLayout_ && (previousLayout_.mode != layout.mode
        || previousLayout_.memberChannels != layout.memberChannels
        || previousLayout_.notes.standardChannel != layout.notes.standardChannel);
    std::size_t localEventCount = 0;
    std::size_t rawDawEventCount = 0;
    std::size_t rawLocalEventCount = 0;
    bool dawBeforeLocalAtEqualOffset = false;
    const auto appendBytes = [&] (
        const std::uint8_t* bytes,
        const int size,
        const std::size_t offset,
        const bool local,
        MidiEvent* destination,
        std::size_t& count)
    {
        if (bytes == nullptr || size <= 0 || size > 3
            || count >= maximumExpandedMidiEvents)
            return;
        const auto status = bytes[0];
        const auto kind = status & 0xF0;
        if (status == 0xFF)
        {
            if (size != 1)
                return;
            MidiEvent mapped;
            mapped.type = MidiEvent::Type::Reset;
            mapped.sampleOffset = offset;
            mapped.local = local;
            mapped.channel = 0;
            destination[count++] = mapped;
            return;
        }
        if (status >= 0xF0
            || (kind != 0x80 && kind != 0x90
                && kind != 0xB0 && kind != 0xD0
                && kind != 0xE0))
            return;
        auto mapped = MidiEvent {};
        mapped.sampleOffset = offset;
        mapped.channel = static_cast<int> (status & 0x0F) + 1;
        mapped.local = local;
        mapped.stream = static_cast<std::uint8_t> (
            (local ? 16 : 0)
            + (layout.mode == MidiChannelMode::Standard
                ? static_cast<int> (status & 0x0F) : 0));
        if (kind == 0x80 || kind == 0x90)
        {
            if (size != 3)
                return;
            mapped.type = kind == 0x90
                ? MidiEvent::Type::NoteOn
                : MidiEvent::Type::NoteOff;
            mapped.note = bytes[1] & 0x7F;
            mapped.velocity = bytes[2] & 0x7F;
        }
        else if (kind == 0xE0)
        {
            if (size != 3)
                return;
            mapped.type = MidiEvent::Type::PitchBend;
            mapped.value =
                (bytes[1] & 0x7F) | ((bytes[2] & 0x7F) << 7);
        }
        else if (kind == 0xB0)
        {
            if (size != 3)
                return;
            if ((bytes[1] & 0x7F) == 74
                || (bytes[1] & 0x7F) == 119)
            {
                mapped.type = MidiEvent::Type::ControlChange;
                mapped.controller = bytes[1] & 0x7F;
                mapped.value = bytes[2] & 0x7F;
            }
            else if ((bytes[1] & 0x7F) == 123)
            {
                mapped.type = MidiEvent::Type::AllNotesOff;
                mapped.velocity = 64;
            }
            else if ((bytes[1] & 0x7F) == 120)
            {
                mapped.type = MidiEvent::Type::AllSoundOff;
            }
            else
                return;
        }
        else if (kind == 0xD0)
        {
            if (size != 2)
                return;
            mapped.type = MidiEvent::Type::ChannelPressure;
            mapped.value = bytes[1] & 0x7F;
        }
        else
            return;
        const auto append = [&] (const MidiEvent& item)
        {
            if (count < maximumExpandedMidiEvents)
                destination[count++] = item;
        };
        if (layout.mode == MidiChannelMode::Standard
            || mapped.type == MidiEvent::Type::Reset)
        {
            if (local || layout.notes.standardChannel == 0 || mapped.channel == layout.notes.standardChannel)
                append (mapped);
            return;
        }
        const auto master = layout.masterChannel();
        if (mapped.channel == master
            && (mapped.type == MidiEvent::Type::PitchBend
                || mapped.type == MidiEvent::Type::AllNotesOff
                || mapped.type == MidiEvent::Type::AllSoundOff))
        {
            mapped.globalBend = mapped.type == MidiEvent::Type::PitchBend;
            append (mapped);
            for (int channel = layout.firstMemberChannel();
                 channel <= layout.lastMemberChannel(); ++channel)
            {
                auto member = mapped;
                member.channel = channel;
                append (member);
            }
            return;
        }
        // Both endpoints play notes even when the other endpoint is outside the zone.
        if (mapped.channel == 1 || mapped.channel == 16
            || (mapped.channel >= layout.firstMemberChannel()
                && mapped.channel <= layout.lastMemberChannel()))
            append (mapped);
    };
    for (const auto event : midi)
    {
        ++rawDawEventCount;
        if (rawDawEventCount > maximumRawMidiEvents)
            break;
        if (event.numBytes <= 0 || event.numBytes > 3)
            continue;
        appendBytes (
            event.data, event.numBytes,
            static_cast<std::size_t> (
                std::clamp (
                    event.samplePosition,
                    0, std::numeric_limits<int>::max())),
            false,
            dawEvents_.data(), dawEventCount);
    }
    if (additional != nullptr)
    {
        const auto count = std::min (
            additionalCount, maximumRawMidiEvents);
        for (std::size_t index = 0;
             index < count;
             ++index)
        {
            const auto& event = additional[index];
            ++rawLocalEventCount;
            if (event.size == 0 || event.size > event.bytes.size())
                continue;
            const auto before = localEventCount;
            appendBytes (
                event.bytes.data(), event.size,
                0, true, localEvents_.data(), localEventCount);
            if (event.quarterToneOffset && localEventCount == before + 1
                && localEvents_[before].type == MidiEvent::Type::NoteOn)
                localEvents_[before].localQuarterToneRequest = true;
        }
    }
    const bool dawOverflow = rawDawEventCount > maximumRawMidiEvents;
    const bool localOverflow = additional != nullptr && additionalCount > maximumRawMidiEvents;
    if (dawOverflow)
        dawEventCount = 0;
    if (localOverflow)
        localEventCount = 0;

    chunkPerformance_ = performance;
    chunkPerformance_.bendRange = layout.mode == MidiChannelMode::Standard
        ? layout.notes.standardBend : layout.notes.memberBend;
    chunkPerformance_.globalBendRange = layout.notes.globalBend;
    std::size_t position = 0;
    while (position < frameCount)
    {
        const auto frames = std::min (
            StereoBlock::frames, frameCount - position);
        const auto chunkEnd = position + frames;
        auto dawStart = std::size_t {0};
        while (dawStart < dawEventCount
               && dawEvents_[dawStart].sampleOffset < position)
            ++dawStart;
        auto dawEnd = dawStart;
        while (dawEnd < dawEventCount
               && dawEvents_[dawEnd].sampleOffset < chunkEnd)
            ++dawEnd;
        auto localStart = std::size_t {0};
        while (localStart < localEventCount
               && localEvents_[localStart].sampleOffset < position)
            ++localStart;
        auto localEnd = localStart;
        while (localEnd < localEventCount
               && localEvents_[localEnd].sampleOffset < chunkEnd)
            ++localEnd;
        std::size_t count = 0;
        if (position == 0)
        {
            if (resetLayout)
                chunkEvents_[count++] = {MidiEvent::Type::Reset};
            previousLayout_ = layout;
            hasLayout_ = true;
            if (dawOverflow)
            {
                MidiEvent overflow;
                overflow.type = MidiEvent::Type::MidiOverflow;
                chunkEvents_[count++] = overflow;
            }
            if (localOverflow)
            {
                MidiEvent overflow;
                overflow.type = MidiEvent::Type::MidiOverflow;
                overflow.local = true;
                chunkEvents_[count++] = overflow;
            }
        }
        std::size_t dawIndex = dawStart;
        std::size_t localIndex = localStart;
        while (dawIndex < dawEnd || localIndex < localEnd)
        {
            const auto takeDaw = dawIndex < dawEnd
                && (localIndex >= localEnd
                    || dawEvents_[dawIndex].sampleOffset
                        <= localEvents_[localIndex].sampleOffset);
            if (takeDaw)
            {
                if (localIndex < localEnd
                    && dawEvents_[dawIndex].sampleOffset
                        == localEvents_[localIndex].sampleOffset)
                    dawBeforeLocalAtEqualOffset = true;
                chunkEvents_[count++] = dawEvents_[dawIndex];
                ++dawIndex;
            }
            else
            {
                chunkEvents_[count++] = localEvents_[localIndex];
                ++localIndex;
            }
            chunkEvents_[count - 1].sampleOffset -= position;
        }
        if (position > 0 && performance.transport.playing)
        {
            // Each chunk reports the DAW beat of its own first frame.
            chunkPerformance_.transport.ppq = performance.transport.ppq + static_cast<double> (position)
                * performance.transport.gridBpm (performance.tempoBpm)
                / (60.0 * processor_.sampleRate());
        }
        processor_.processBlock (
            block_, chunkEvents_.data(), count, frames, chunkPerformance_);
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
    eventCounts_ = {
        dawEventCount,
        localEventCount,
        dawBeforeLocalAtEqualOffset};
    midi.clear();
}

ProcessedMidiEventCounts
PresetProcessorAdapter::eventCountsForTesting() const noexcept
{
    return eventCounts_;
}

void PresetProcessorAdapter::reset() noexcept
{
    processor_.reset();
}

LiveDestinationValue PresetProcessorAdapter::liveDestination() const noexcept
{
    return processor_.liveDestination();
}
} // namespace solstice::synth
