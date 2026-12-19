#pragma once

#include <array>
#include <cstddef>

namespace solstice::synth
{
/** Stable scale and chord choices. Any thread can copy these values without failure. */
enum class PerformanceScale { Major, Minor };
enum class ChordShape { Off, Fifth, Triad };
enum class ArpFeel { Straight, Dotted, Triplet };
enum class ArpOrder { AsPlayed, Up, Down, UpDown, DownUp, UpUpDown, DownDownUp, Random };

/** One reduced beat division. The caller owns this value. Any thread can read it without failure. */
struct BeatDivision
{
    int numerator = 1;
    int denominator = 2;
};

/** The 17 stable fine divisions, in modulation-grid order. Any thread can read it without failure. */
inline constexpr std::array<BeatDivision, 17> performanceDivisions {{
    {1, 128}, {1, 96}, {1, 64}, {1, 48}, {1, 32}, {1, 24}, {1, 16}, {1, 12}, {1, 8},
    {1, 6}, {1, 4}, {1, 3}, {1, 2}, {2, 3}, {1, 1}, {3, 2}, {2, 1}
}};

/** Fixed Smart Chord values. The caller owns them. Any thread can copy them without failure. */
struct SmartChordConfig
{
    bool enabled = false;
    int root = 9;
    PerformanceScale scale = PerformanceScale::Minor;
    std::array<ChordShape, 12> shapes {{ChordShape::Fifth, ChordShape::Fifth, ChordShape::Fifth,
        ChordShape::Fifth, ChordShape::Fifth, ChordShape::Fifth, ChordShape::Fifth}};
    bool bass = true;
    bool invert = false;
    int strum = 0;
    int subdivision = 12;
};

/** One pattern layer. The caller owns it. Any thread can copy it without failure. */
struct ArpLayer
{
    int hits = 0;
    int offset = 0;
    int rate = 16;
    ArpFeel feel = ArpFeel::Straight;
    int fineSubdivision = -1;
    int octaves = 1;
    ArpOrder order = ArpOrder::Up;
    int gate = 50;
};

/** One complete instrument setting. The caller owns it. Any thread can copy it without failure. */
struct PerformanceConfig
{
    SmartChordConfig chords;
    bool arpeggiator = false;
    int patternId = 0;
    std::array<ArpLayer, 3> layers {{ {24, 0, 8, ArpFeel::Triplet, -1, 1, ArpOrder::AsPlayed, 50},
        {}, {} }};
    int swing = 0;
    bool hold = false;
    bool sync = true;
    int freeBeatMs = 500;
};

/** Audio thread. Invalid settings return false. The value is not changed. */
[[nodiscard]] bool validPerformanceConfig (const PerformanceConfig& config) noexcept;
/** Audio thread. Invalid timing uses the default half beat. The result owns no state. */
[[nodiscard]] BeatDivision performanceDivision (const ArpLayer& layer) noexcept;
/** Any thread. Returns true when the copied setting is identical. */
[[nodiscard]] bool samePerformanceConfig (const PerformanceConfig& a, const PerformanceConfig& b) noexcept;
} // namespace solstice::synth
