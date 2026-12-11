#pragma once

#include "RuntimePreset.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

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

    [[nodiscard]] int members() const noexcept;
    [[nodiscard]] int masterChannel() const noexcept;
    [[nodiscard]] int firstMemberChannel() const noexcept;
    [[nodiscard]] int lastMemberChannel() const noexcept;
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
        const MidiChannelLayout& layout = {}) noexcept;

    // Control thread. The shared processor clears all voice and effect state.
    void reset() noexcept;

private:
    static constexpr std::size_t maximumMidiEvents = 1024;

    PresetProcessor& processor_;
    StereoBlock block_ {};
    std::array<MidiEvent, maximumMidiEvents> events_ {};
    std::array<MidiEvent, maximumMidiEvents> chunkEvents_ {};
};
} // namespace solstice::synth
