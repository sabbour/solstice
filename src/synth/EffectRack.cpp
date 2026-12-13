#include "EffectRack.h"
#include "Biquad.h"
#include "Modulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>

namespace solstice::synth
{
namespace
{
constexpr double butterworth = 0.70710678118654752;

double finiteValue (double value) noexcept
{
    return std::isfinite (value) ? value : 0.0;
}

float finiteSample (double value) noexcept
{
    const double limit = static_cast<double> (std::numeric_limits<float>::max());
    return static_cast<float> (std::clamp (finiteValue (value), -limit, limit));
}

float finiteAdd (float left, float right) noexcept
{
    return finiteSample (static_cast<double> (left) + right);
}

double unit (double value, double fallback) noexcept
{
    return std::isfinite (value) ? std::clamp (value, 0.0, 1.0) : fallback;
}

double frequency (double normalized) noexcept
{
    return 20.0 * std::pow (750.0, normalized);
}

double sampleRateOrDefault (double sampleRate) noexcept
{
    return std::isfinite (sampleRate) && sampleRate >= 1.0 && sampleRate <= 384000.0
        ? sampleRate : 48000.0;
}

double fold (double input) noexcept
{
    const double phase = std::fmod (input + 1.0, 4.0);
    return 1.0 - std::abs ((phase < 0.0 ? phase + 4.0 : phase) - 2.0);
}

struct BitcrusherState
{
    explicit BitcrusherState (const BitcrusherConfig& config, double sampleRate)
        : drive (unit (config.drive, 0.0)),
          crush (unit (config.crush, 0.0)),
          dryWet (unit (config.dryWet, 1.0)),
          level (mixerGain (static_cast<float> (unit (config.level, 1.0)))),
          toneEnabled (unit (config.tone, 1.0) < 1.0),
          stride (1 + static_cast<std::size_t> (std::round (
              63.0 * std::pow (unit (config.reduce, 0.0), 2.0)))),
          tone (detail::BiquadResponse::Lowpass,
              detail::frequencyAngle (frequency (unit (config.tone, 1.0)), sampleRate),
              butterworth)
    {
        const double bits = 32.0 - 31.0 * crush;
        quantize = std::exp2 (std::floor (bits) - 1.0);
    }

    float process (float input, std::size_t channel) noexcept
    {
        const double dry = finiteValue (input);
        if (counter == 0)
        {
            const double driveGain = 1.0 + 8.0 * drive;
            const double saturated = drive == 0.0 ? dry
                : (1.0 - drive) * dry + drive * std::tanh (driveGain * dry);
            held[channel] = std::round (saturated * quantize) / quantize;
        }
        double wet = held[channel];
        if (toneEnabled)
            wet = tone.process (wet, toneHistory[channel]);
        wet *= level;
        return finiteSample ((1.0 - dryWet) * dry + dryWet * wet);
    }

    void advance() noexcept
    {
        if (++counter >= stride)
            counter = 0;
    }

    void reset() noexcept
    {
        held = {};
        toneHistory = {};
        counter = 0;
    }

    double drive, crush, dryWet, level;
    bool toneEnabled;
    std::size_t stride;
    double quantize = 1.0;
    std::size_t counter = 0;
    std::array<double, 2> held {};
    detail::Biquad tone;
    std::array<detail::Biquad::History, 2> toneHistory {};
};

struct SimpleDistortionState
{
    SimpleDistortionState (const SimpleDistortionConfig& config, double sampleRate)
        : drive (1.0 + 12.0 * unit (config.drive, 0.2)),
          fuzz (unit (config.fuzz, 0.75)),
          dryWet (unit (config.dryWet, 1.0)),
          level (mixerGain (static_cast<float> (unit (config.level, 0.4)))),
          bass (detail::BiquadResponse::LowShelf,
              detail::frequencyAngle (120.0, sampleRate), butterworth,
              24.0 * (unit (config.bass, 0.5) - 0.5)),
          bite (detail::BiquadResponse::HighShelf,
              detail::frequencyAngle (2500.0, sampleRate), butterworth,
              24.0 * (unit (config.bite, 0.2) - 0.2)),
          tone (detail::BiquadResponse::Lowpass,
              detail::frequencyAngle (frequency (unit (config.tone, 1.0)), sampleRate),
              butterworth),
          toneEnabled (unit (config.tone, 1.0) < 1.0)
    {
    }

    float process (float input, std::size_t channel) noexcept
    {
        const double dry = finiteValue (input);
        auto& history = histories[channel];
        double shaped = bass.process (dry, history.bass);
        shaped = bite.process (shaped, history.bite);
        shaped *= drive;
        shaped = (1.0 - fuzz) * std::tanh (shaped) + fuzz * fold (shaped);
        if (toneEnabled)
            shaped = tone.process (shaped, history.tone);
        return finiteSample (level * ((1.0 - dryWet) * dry + dryWet * shaped));
    }

    void reset() noexcept { histories = {}; }

    double drive, fuzz, dryWet, level;
    detail::Biquad bass, bite, tone;
    bool toneEnabled;
    struct History
    {
        detail::Biquad::History bass, bite, tone;
    };
    std::array<History, 2> histories {};
};

struct EqualizerState
{
    EqualizerState (const EqualizerConfig& config, double sampleRate)
    {
        for (std::size_t band = 0; band < bands.size(); ++band)
        {
            const auto& source = config.bands[band];
            const auto response = source.type == EqualizerBandType::LowShelf
                ? detail::BiquadResponse::LowShelf
                : source.type == EqualizerBandType::HighShelf
                    ? detail::BiquadResponse::HighShelf
                    : detail::BiquadResponse::Peaking;
            const double q = 0.1 + 9.9 * unit (source.q, 0.2);
            const double gainDb = 24.0 * std::clamp (
                static_cast<double> (source.gain), -1.0, 1.0);
            bands[band] = detail::Biquad (
                response,
                detail::frequencyAngle (
                    frequency (unit (source.frequency, (band + 1.0) / 6.0)), sampleRate),
                q, gainDb);
        }
    }

    float process (float input, std::size_t channel) noexcept
    {
        double output = finiteValue (input);
        for (std::size_t band = 0; band < bands.size(); ++band)
            output = bands[band].process (output, histories[channel][band]);
        return finiteSample (output);
    }

    void reset() noexcept { histories = {}; }

    std::array<detail::Biquad, 5> bands {};
    std::array<std::array<detail::Biquad::History, 5>, 2> histories {};
};

struct SlotState
{
    EffectType type = EffectType::Empty;
    bool enabled = false;
    float utilityGain = 1.0F;
    std::array<std::array<float, 2>, 2> utilityStereo {};
    double dryWet = 1.0;
    std::unique_ptr<BitcrusherState> bitcrusher;
    std::unique_ptr<SimpleDistortionState> simpleDistortion;
    std::unique_ptr<EqualizerState> equalizer;
    std::unique_ptr<FilterProcessor> filter;

    void configure (const EffectSlotConfig& config, double sampleRate)
    {
        type = config.type;
        enabled = config.enabled;
        if (! enabled || type == EffectType::Empty)
            return;
        switch (type)
        {
            case EffectType::Bitcrusher:
                bitcrusher = std::make_unique<BitcrusherState> (config.bitcrusher, sampleRate);
                break;
            case EffectType::SimpleDistortion:
                simpleDistortion = std::make_unique<SimpleDistortionState> (
                    config.simpleDistortion, sampleRate);
                break;
            case EffectType::Equalizer:
                equalizer = std::make_unique<EqualizerState> (config.equalizer, sampleRate);
                break;
            case EffectType::Filter:
            {
                auto filterConfig = config.filter.filter;
                filterConfig.enabled = true;
                filter = std::make_unique<FilterProcessor> (filterConfig, sampleRate);
                dryWet = unit (config.filter.dryWet, 1.0);
                break;
            }
            case EffectType::UtilityGain:
                utilityGain = std::max (0.0F, config.utilityGain);
                utilityStereo = config.utilityStereo;
                break;
            default:
                break;
        }
    }

    void processBlock (float* left, float* right, std::size_t frames) noexcept
    {
        if (! enabled)
            return;
        switch (type)
        {
            case EffectType::Bitcrusher:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    left[frame] = bitcrusher->process (left[frame], 0);
                    right[frame] = bitcrusher->process (right[frame], 1);
                    bitcrusher->advance();
                }
                break;
            case EffectType::SimpleDistortion:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    left[frame] = simpleDistortion->process (left[frame], 0);
                    right[frame] = simpleDistortion->process (right[frame], 1);
                }
                break;
            case EffectType::Equalizer:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    left[frame] = equalizer->process (left[frame], 0);
                    right[frame] = equalizer->process (right[frame], 1);
                }
                break;
            case EffectType::Filter:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    const auto dryLeft = left[frame];
                    const auto dryRight = right[frame];
                    filter->processBlock (left + frame, right + frame, 1);
                    left[frame] = finiteSample (
                        (1.0 - dryWet) * dryLeft + dryWet * left[frame]);
                    right[frame] = finiteSample (
                        (1.0 - dryWet) * dryRight + dryWet * right[frame]);
                }
                break;
            case EffectType::UtilityGain:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    const double l = left[frame], r = right[frame];
                    left[frame] = finiteSample (utilityGain * (utilityStereo[0][0] * l + utilityStereo[0][1] * r));
                    right[frame] = finiteSample (utilityGain * (utilityStereo[1][0] * l + utilityStereo[1][1] * r));
                }
                break;
            default:
                break;
        }
    }

    void reset() noexcept
    {
        if (bitcrusher)
            bitcrusher->reset();
        if (simpleDistortion)
            simpleDistortion->reset();
        if (equalizer)
            equalizer->reset();
        if (filter)
            filter->reset();
    }
};
} // namespace

struct EffectRack::State
{
    State (const EffectRackConfig& config, double sampleRate)
        : bypass (config.bypass), routing (config.routing)
    {
        const auto rate = sampleRateOrDefault (sampleRate);
        for (std::size_t slot = 0; slot < slots.size(); ++slot)
            slots[slot].configure (config.slots[slot], rate);
    }

    std::array<SlotState, 12> slots;
    bool bypass = false;
    EffectRouting routing = EffectRouting::Mixed;
};

EffectRack::EffectRack (const EffectRackConfig& config, double sampleRate)
    : state (std::make_unique<State> (config, sampleRate))
{
}

EffectRack::~EffectRack() = default;

void EffectRack::reset() noexcept
{
    for (auto& slot : state->slots)
        slot.reset();
}

void EffectRack::processBlock (float* fx1Left, float* fx1Right, float* fx2Left, float* fx2Right,
                               std::size_t frames) noexcept
{
    if (state->bypass)
        return;
    for (std::size_t slot = 0; slot < 6; ++slot)
        state->slots[slot].processBlock (fx1Left, fx1Right, frames);
    if (state->routing == EffectRouting::Mixed)
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            fx2Left[frame] = finiteAdd (fx2Left[frame], fx1Left[frame]);
            fx2Right[frame] = finiteAdd (fx2Right[frame], fx1Right[frame]);
            fx1Left[frame] = 0.0F;
            fx1Right[frame] = 0.0F;
        }
    for (std::size_t slot = 6; slot < 12; ++slot)
        state->slots[slot].processBlock (fx2Left, fx2Right, frames);
}
} // namespace solstice::synth
