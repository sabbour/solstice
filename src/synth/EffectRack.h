#pragma once

#include <array>
#include <cstddef>

namespace solstice::synth
{
/** Effect type indexes from preset format 2.0.11. Any thread can copy them without failure. */
enum class EffectType
{
    Empty = 0,
    Bitcrusher = 1,
    SimpleDistortion = 2,
    Equalizer = 3,
    Chorus = 4,
    SimpleDelay = 5,
    ModelDelay = 6,
    GrainDelay = 7,
    RoomReverb = 8,
    BigReverb = 9,
    Filter = 10,
    Compressor = 11,
    ModelDistortion = 12,
    Flanger = 13,
    Phaser = 14,
    NoiseGate = 15,
    UtilityGain = 16,
    Unknown = 17
};

/** Effect lane configuration indexes. The two non-feedback modes use the documented lane order. */
enum class EffectRouting
{
    Mixed,
    Parallel
};

/**
 * One compiled effect slot. The slot owns no resources and has no state.
 * Any thread can copy it without failure.
 */
struct EffectSlotConfig
{
    EffectType type = EffectType::Empty;
    bool enabled = false;
    float utilityGain = 1.0F;
};

/**
 * One 12-slot effect rack. The compiler owns and validates these copied values.
 * Any thread can copy the configuration without failure.
 */
struct EffectRackConfig
{
    bool bypass = false;
    EffectRouting routing = EffectRouting::Mixed;
    std::array<EffectSlotConfig, 12> slots {};
};

/**
 * Processes the two fixed six-slot effect lanes.
 * The caller owns the buffers and keeps the rack through each audio callback.
 * The audio thread can process blocks without failure or allocation.
 */
class EffectRack
{
public:
    // Control thread. Copies the settings and does not retain external data.
    explicit EffectRack (const EffectRackConfig& config) noexcept;

    // Audio thread. Overwrites four distinct buffers of at least frames samples.
    // Empty, disabled, and bypassed effects leave the input samples unchanged.
    void processBlock (float* fx1Left, float* fx1Right, float* fx2Left, float* fx2Right,
                       std::size_t frames) noexcept;

private:
    std::array<float, 12> utilityGains {};
    bool bypass = false;
    EffectRouting routing = EffectRouting::Mixed;
};
} // namespace solstice::synth
