#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cmath>

namespace solstice::synth
{
/** Stable scale and chord choices. Any thread can copy these values without failure. */
enum class PerformanceScale { Major, Minor };
enum class ChordShape { Off, Fifth, Triad };
enum class ArpFeel { Straight, Dotted, Triplet };
enum class ArpOrder { AsPlayed, Up, Down, UpDown, DownUp, UpUpDown, DownDownUp, Random };

/** Stable native pad assignments in row order. Any thread can copy them without failure. */
enum class PerformanceEffect { None, LowPass, Variverb, Fragments, Emulsion };

/** One pad. The caller owns it. Any thread can copy it without failure. */
struct PerformancePad
{
    PerformanceEffect effect = PerformanceEffect::None;
    float x = 0.0F, y = 0.0F;
    bool hold = false, contact = false;
};

/** The supported reference assignments, in row order. Any thread can read them without failure. */
inline constexpr std::array<PerformanceEffect, 4> performancePadEffects {{
    PerformanceEffect::LowPass, PerformanceEffect::Variverb,
    PerformanceEffect::Fragments, PerformanceEffect::Emulsion}};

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
    bool audioEffects = false;
    std::array<PerformancePad, 4> pads {{
        {PerformanceEffect::LowPass}, {PerformanceEffect::Variverb},
        {PerformanceEffect::Fragments}, {PerformanceEffect::Emulsion}}};
};

/** Audio thread. Invalid settings return false. The value is not changed. */
[[nodiscard]] bool validPerformanceConfig (const PerformanceConfig& config) noexcept;
/** Audio thread. Checks the finite coordinates and fixed family of one row without allocation. */
[[nodiscard]] inline bool validPerformancePad (const PerformancePad& pad, std::size_t row) noexcept
{
    return row < performancePadEffects.size()
        && (pad.effect == PerformanceEffect::None || pad.effect == performancePadEffects[row])
        && std::isfinite (pad.x) && pad.x >= 0.0F && pad.x <= 1.0F
        && std::isfinite (pad.y) && pad.y >= 0.0F && pad.y <= 1.0F;
}
/** Audio thread. Invalid timing uses the default half beat. The result owns no state. */
[[nodiscard]] BeatDivision performanceDivision (const ArpLayer& layer) noexcept;
/** Any thread. Returns true when the copied setting is identical. */
[[nodiscard]] bool samePerformanceConfig (const PerformanceConfig& a, const PerformanceConfig& b) noexcept;

/**
 * Fixed snapshots for one control writer and one audio reader. The owner keeps it alive through callbacks.
 * Both calls copy without allocation or locks. Invalid writes leave the accepted value unchanged.
 */
class PerformanceConfigBuffer
{
public:
    /** Control thread. Returns false for invalid settings and keeps the last value. */
    [[nodiscard]] bool publish (const PerformanceConfig& config) noexcept
    {
        if (! validPerformanceConfig (config))
            return false;
        values_[write_] = config;
        const auto index = middle_.exchange (write_ | freshBit, std::memory_order_acq_rel);
        write_ = index & indexMask;
        return true;
    }

    /** Audio thread. Copies the latest value, or returns false before the first publish. */
    [[nodiscard]] bool read (PerformanceConfig& out) noexcept
    {
        const auto current = middle_.load (std::memory_order_acquire);
        if ((current & freshBit) != 0)
        {
            const auto index = middle_.exchange (read_, std::memory_order_acq_rel);
            read_ = index & indexMask;
            have_ = true;
        }
        if (! have_)
            return false;
        out = values_[read_];
        return true;
    }

private:
    static constexpr unsigned freshBit = 4, indexMask = 3;
    std::array<PerformanceConfig, 3> values_ {};
    unsigned write_ = 0, read_ = 2;
    std::atomic<unsigned> middle_ {1};
    bool have_ = false;
};
} // namespace solstice::synth
