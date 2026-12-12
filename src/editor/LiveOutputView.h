#pragma once

#include "LiveOutput.h"
#include "panels/SynthPage.h"

#include <cstdint>
#include <optional>

namespace solstice::editor
{
/**
 * Returns the analyzer traces of one live output snapshot. The waveform starts
 * at a rising zero crossing so that a steady tone stays still, and its height
 * scales to the snapshot peak. The spectrum has log frequency from 20 Hz to
 * 20 kHz, or to the Nyquist frequency when it is lower, and -72 dB to 0 dB.
 * Both traces use 0 to 1 on each axis. A snapshot under the silence floor
 * gives an empty snapshot. Pure function. Any thread except the audio thread
 * can call it. Allocation can throw an exception.
 */
ui::AnalyzerSnapshot analyzeOutput(const synth::LiveOutputSnapshot& snapshot);

/**
 * Turns the live output snapshots of the editor timer into analyzer traces.
 * An empty result means that no audio plays, so the SYNTH page shows the
 * static source shapes. No snapshot, silence, or a snapshot that does not
 * change for staleTicks calls gives an empty result. The same snapshot again
 * gives the last result without a new analysis. The editor owns one mapper.
 * Only the message thread uses it. Allocation can throw an exception.
 */
class LiveOutputMapper
{
public:
    /** The number of calls with an unchanged snapshot before the traces stop. */
    static constexpr int staleTicks = 3;

    /** Returns the traces for the latest snapshot. The reference is valid until the next call. */
    const ui::AnalyzerSnapshot& map(const std::optional<synth::LiveOutputSnapshot>& snapshot);

private:
    ui::AnalyzerSnapshot current_;
    std::uint64_t sequence_ = 0;
    int unchanged_ = 0;
};
} // namespace solstice::editor
