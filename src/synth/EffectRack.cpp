#include "EffectRack.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace solstice::synth
{
namespace
{
float finiteGain (float input, float gain) noexcept
{
    const auto output = static_cast<double> (input) * gain;
    const auto limit = static_cast<double> (std::numeric_limits<float>::max());
    if (! std::isfinite (output))
        return std::signbit (input) == std::signbit (gain) ? std::numeric_limits<float>::max()
                                                           : -std::numeric_limits<float>::max();
    return static_cast<float> (std::clamp (output, -limit, limit));
}

float finiteAdd (float left, float right) noexcept
{
    const auto sum = static_cast<double> (left) + right;
    const auto limit = static_cast<double> (std::numeric_limits<float>::max());
    return static_cast<float> (std::clamp (sum, -limit, limit));
}
} // namespace

EffectRack::EffectRack (const EffectRackConfig& config) noexcept
    : bypass (config.bypass), routing (config.routing)
{
    for (std::size_t slot = 0; slot < config.slots.size(); ++slot)
    {
        const auto& item = config.slots[slot];
        utilityGains[slot] = item.type == EffectType::UtilityGain && item.enabled
            ? std::max (0.0F, item.utilityGain)
            : 1.0F;
    }
}

void EffectRack::processBlock (float* fx1Left, float* fx1Right, float* fx2Left, float* fx2Right,
                               std::size_t frames) noexcept
{
    if (bypass)
        return;
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        for (std::size_t slot = 0; slot < 6; ++slot)
        {
            fx1Left[frame] = finiteGain (fx1Left[frame], utilityGains[slot]);
            fx1Right[frame] = finiteGain (fx1Right[frame], utilityGains[slot]);
        }
        if (routing == EffectRouting::Mixed)
        {
            fx2Left[frame] = finiteAdd (fx2Left[frame], fx1Left[frame]);
            fx2Right[frame] = finiteAdd (fx2Right[frame], fx1Right[frame]);
        }
        for (std::size_t slot = 6; slot < 12; ++slot)
        {
            fx2Left[frame] = finiteGain (fx2Left[frame], utilityGains[slot]);
            fx2Right[frame] = finiteGain (fx2Right[frame], utilityGains[slot]);
        }
    }
}
} // namespace solstice::synth
