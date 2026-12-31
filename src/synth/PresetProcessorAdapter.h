#pragma once

#include "RuntimePreset.h"
#include "../midi/NoteConfiguration.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>

namespace solstice::synth
{
/** Selects the host MIDI channel layout for one process call. */
enum class MidiChannelMode
{
    Standard,
    Lower,
    Upper
};

/**
 * One MPE channel layout. The member range stays between 1 and 15.
 * The audio thread copies it without allocation. It owns no host state.
 */
struct MidiChannelLayout
{
    MidiChannelMode mode = MidiChannelMode::Standard;
    int memberChannels = 15;
    midi::NoteSettings notes;

    // Any thread. Publish one coherent audio snapshot. Invalid note settings use defaults.
    [[nodiscard]] std::uint32_t pack() const noexcept;
    // Any thread. Decodes a snapshot returned by pack without failure.
    [[nodiscard]] static MidiChannelLayout unpack (std::uint32_t value) noexcept;

    [[nodiscard]] int members() const noexcept;
    [[nodiscard]] int masterChannel() const noexcept;
    [[nodiscard]] int firstMemberChannel() const noexcept;
    [[nodiscard]] int lastMemberChannel() const noexcept;
};

/**
 * One short MIDI event from the editor. The audio thread owns it for one call.
 * quarterToneOffset asks for +50 cents on a note-on with a positive velocity.
 * The engine applies it only while Quarter tones is on. Other events ignore it,
 * and it does not change the CC 119 selection of the channel.
 */
struct AdditionalMidiEvent
{
    std::array<std::uint8_t, 3> bytes {};
    std::uint8_t size = 0;
    bool quarterToneOffset = false;
};

struct ProcessedMidiEventCounts
{
    std::size_t daw = 0;
    std::size_t local = 0;
    bool dawBeforeLocalAtEqualOffset = false;
};

/**
 * Translates one JUCE MIDI block into bounded native processor blocks.
 * The adapter borrows the processor. The caller stops audio before it destroys
 * the processor or adapter. Audio calls never allocate or parse preset text.
 */
class PresetProcessorAdapter
{
public:
    // Control thread. The adapter retains processor for its lifetime.
    explicit PresetProcessorAdapter (PresetProcessor& processor) noexcept;

    // Audio thread. The adapter rebases MIDI offsets into 512-frame chunks.
    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi,
        const PerformanceSnapshot& performance = {},
        const MidiChannelLayout& layout = {},
        const AdditionalMidiEvent* additional = nullptr,
        std::size_t additionalCount = 0) noexcept;

    // Control thread. The shared processor clears all voice and effect state.
    void reset() noexcept;
    // Audio thread, after processBlock. Returns the destination value of the last chunk.
    // It cannot fail or allocate.
    [[nodiscard]] LiveDestinationValue liveDestination() const noexcept;
    // Audio thread, after processBlock. Copies the source traces when enough new
    // frames rendered, as PresetProcessor::liveSources does. It cannot fail or allocate.
    bool liveSources (LiveSourceSnapshot& out) noexcept { return processor_.liveSources (out); }
    // Test control. Returns counts from the latest audio call. The test must
    // read this after that call.
    [[nodiscard]] ProcessedMidiEventCounts
    eventCountsForTesting() const noexcept;

private:
    static constexpr std::size_t maximumRawMidiEvents = 1024;
    static constexpr std::size_t maximumMpeExpansion = 16; // Master and up to 15 members.
    static constexpr std::size_t maximumExpandedMidiEvents =
        maximumRawMidiEvents * maximumMpeExpansion;
    static constexpr std::size_t maximumChunkMidiEvents =
        maximumExpandedMidiEvents * 2 + 1; // Reserve one channel-layout reset.

    PresetProcessor& processor_;
    StereoBlock block_ {};
    std::array<MidiEvent, maximumExpandedMidiEvents> dawEvents_ {};
    std::array<MidiEvent, maximumExpandedMidiEvents> localEvents_ {};
    std::array<MidiEvent, maximumChunkMidiEvents> chunkEvents_ {};
    // A copy for chunks after the first, with the transport moved to the chunk start.
    PerformanceSnapshot chunkPerformance_ {};
    ProcessedMidiEventCounts eventCounts_ {};
    MidiChannelLayout previousLayout_ {};
    bool hasLayout_ = false;
};
} // namespace solstice::synth
