#include "EffectRack.h"
#include "Biquad.h"
#include "Modulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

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
    return std::isfinite (sampleRate) && sampleRate >= 1.0 && sampleRate <= maximumEffectSampleRate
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
          boost (1.0 + 4.77 * drive),
          balanceScale (std::pow (10.0, -6.0 * drive / 40.0)),
          tone (detail::BiquadResponse::Lowpass,
              detail::frequencyAngle (frequency (unit (config.tone, 1.0)), sampleRate),
              butterworth),
          balance (detail::BiquadResponse::HighShelf,
              detail::frequencyAngle (1000.0, sampleRate), butterworth,
              6.0 * drive / 0.35),
          color (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (7000.0, sampleRate), 4.0,
              -18.0 * drive / 0.35),
          treble (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (12000.0, sampleRate), 4.0,
              6.7 * drive / 0.35),
          high (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (17000.0, sampleRate), 4.0,
              -10.5 * drive / 0.35)
    {
        const double bits = 32.0 - 31.0 * crush;
        quantize = std::exp2 (std::floor (bits) - 1.0);
    }

    float process (float input, std::size_t channel) noexcept
    {
        const double dry = finiteValue (input);
        if (counter == 0)
        {
            const double driveGain = 1.0 + 24.0 * drive;
            const double saturated = drive == 0.0 ? dry
                : (1.0 - drive) * dry + drive * std::tanh (driveGain * dry);
            held[channel] = std::round (saturated * quantize) / quantize;
        }
        double wet = held[channel];
        if (toneEnabled)
            wet = tone.process (wet, toneHistory[channel]);
        wet = balanceScale * balance.process (wet, balanceHistory[channel]);
        wet = color.process (wet, colorHistory[channel]);
        wet = treble.process (wet, trebleHistory[channel]);
        wet = high.process (wet, highHistory[channel]);
        wet *= boost * level;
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
        balanceHistory = {};
        colorHistory = {};
        trebleHistory = {};
        highHistory = {};
        counter = 0;
    }

    double drive, crush, dryWet, level;
    bool toneEnabled;
    std::size_t stride;
    double boost, balanceScale;
    double quantize = 1.0;
    std::size_t counter = 0;
    std::array<double, 2> held {};
    detail::Biquad tone, balance, color, treble, high;
    std::array<detail::Biquad::History, 2> toneHistory {};
    std::array<detail::Biquad::History, 2> balanceHistory {};
    std::array<detail::Biquad::History, 2> colorHistory {};
    std::array<detail::Biquad::History, 2> trebleHistory {};
    std::array<detail::Biquad::History, 2> highHistory {};
};

struct SimpleDistortionState
{
    SimpleDistortionState (const SimpleDistortionConfig& config, double sampleRate)
        : drive (1.0 + 400.0 * std::pow (unit (config.drive, 0.2), 2.0)),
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
          air (detail::BiquadResponse::HighShelf,
              detail::frequencyAngle (6000.0, sampleRate), butterworth, 39.0),
          upper (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (8500.0, sampleRate), 3.0, -9.86),
          edge (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (7000.0, sampleRate), 4.0, 7.5),
          ceiling (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (14000.0, sampleRate), 1.0, -4.0),
          presence (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (2500.0, sampleRate), 3.0, -2.1),
          middle (detail::BiquadResponse::Peaking,
              detail::frequencyAngle (4000.0, sampleRate), 2.0, 1.4),
          toneEnabled (unit (config.tone, 1.0) < 1.0)
    {
        for (auto& filter : antiAlias)
            filter = detail::Biquad (
                detail::BiquadResponse::Lowpass,
                detail::frequencyAngle (1800.0, sampleRate), butterworth);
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
        for (std::size_t stage = 0; stage < antiAlias.size(); ++stage)
            shaped = antiAlias[stage].process (shaped, history.antiAlias[stage]);
        shaped = air.process (shaped, history.air);
        shaped = upper.process (shaped, history.upper);
        shaped = edge.process (shaped, history.edge);
        shaped = ceiling.process (shaped, history.ceiling);
        shaped = presence.process (shaped, history.presence);
        shaped = middle.process (shaped, history.middle);
        const auto wet = delay[channel][delayWrite];
        delay[channel][delayWrite] = static_cast<float> (shaped);
        return finiteSample (level * ((1.0 - dryWet) * dry + dryWet * 1.99 * wet));
    }

    void advance() noexcept
    {
        if (++delayWrite == delay[0].size())
            delayWrite = 0;
    }

    [[nodiscard]] bool stereoEnabled() const noexcept { return dryWet > 0.0; }

    void reset() noexcept { histories = {}; delay = {}; delayWrite = 0; }

    double drive, fuzz, dryWet, level;
    detail::Biquad bass, bite, tone, air, upper, edge, ceiling, presence, middle;
    std::array<detail::Biquad, 3> antiAlias;
    bool toneEnabled;
    struct History
    {
        detail::Biquad::History bass, bite, tone;
        std::array<detail::Biquad::History, 3> antiAlias;
        detail::Biquad::History air;
        detail::Biquad::History upper;
        detail::Biquad::History edge;
        detail::Biquad::History ceiling;
        detail::Biquad::History presence;
        detail::Biquad::History middle;
    };
    std::array<History, 2> histories {};
    std::array<std::array<float, 128>, 2> delay {};
    std::size_t delayWrite = 0;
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

struct CompressorState
{
    CompressorState (const CompressorConfig& config, double sampleRate)
    {
        const CompressorConfig defaults;
        const auto pole = [sampleRate] (double value, double low, double high)
        {
            const auto seconds = low + (high - low) * value * value * value;
            return static_cast<float> (std::exp2 (-1.0 / (sampleRate * seconds)));
        };
        attack = pole (unit (config.attack, defaults.attack), 0.0001, 0.1);
        release = pole (unit (config.release, defaults.release), 0.01, 2.0);
        threshold = std::pow (10.0, 3.0 * (unit (config.threshold, defaults.threshold) - 1.0));
        const auto ratio = 1.0 + std::pow (50.0, unit (config.ratio, defaults.ratio));
        exponent = 1.0 - 1.0 / ratio;
        // The detector reads the original stereo average, so both gains act on the wet signal.
        const auto gains = unit (config.inGain, defaults.inGain) + unit (config.outGain, defaults.outGain);
        gain = std::pow (10.0, (70.0 * gains - 40.0) / 20.0);
        mix = unit (config.dryWet, defaults.dryWet);
        reset();
    }

    void reset() noexcept { envelope = std::max (0.25, threshold); }

    void process (float& left, float& right) noexcept
    {
        const double l = finiteValue (left), r = finiteValue (right);
        const auto level = std::max (threshold, std::abs (0.5 * (l + r)));
        envelope += (level - envelope) * (1.0 - (level > envelope ? attack : release));
        const auto scale = gain * std::pow (threshold / envelope, exponent);
        const auto blend = [this, scale] (double dry)
        {
            // The measured soft clip reaches a flat peak at twice its output ceiling.
            constexpr double ceiling = 0.9999843;
            const auto x = std::clamp (dry * scale / (2.0 * ceiling), -1.0, 1.0);
            const auto wet = 2.0 * ceiling * x * (1.0 - x * x * (1.0 - 0.5 * std::abs (x)));
            return finiteSample (dry + mix * (wet - dry));
        };
        left = blend (l);
        right = blend (r);
    }

    double attack, release, threshold, exponent, gain, mix, envelope;
};

struct ChorusState
{
    ChorusState (const ChorusConfig& config, double sampleRate)
        : centerFrames (0.015 * sampleRate),
          excursion (sampleRate * (0.001 + 0.004 * unit (config.depth, 0.3))),
          advance (std::fmod (
              twoPi * (0.1 + 9.9 * std::pow (unit (config.speed, 0.3), 2)) / sampleRate, twoPi)),
          phaseOffset (0.25 * twoPi * unit (config.stereoWidth, 0.5)),
          delaySmoothing (-std::expm1 (-1.0 / (0.09 * sampleRate))),
          gains (mixGains (unit (config.dryWet, 0.25))),
          highPass (detail::BiquadResponse::Highpass, detail::frequencyAngle (42.0, sampleRate), butterworth),
          lowPass1 (detail::BiquadResponse::Lowpass, detail::frequencyAngle (3000.0, sampleRate), 0.5411961),
          lowPass2 (detail::BiquadResponse::Lowpass, detail::frequencyAngle (3000.0, sampleRate), 1.306563),
          midBand (detail::BiquadResponse::Peaking, detail::frequencyAngle (2250.0, sampleRate), 2.0, 0.32),
          delay (static_cast<std::size_t> (std::ceil (centerFrames + excursion)) + 2)
    {
    }

    void processBlock (float* left, float* right, std::size_t frames) noexcept
    {
        if (gains[1] == 0.0)
            return;
        for (std::size_t i = 0; i < frames; ++i)
        {
            delayScale += delaySmoothing * (1.0 - delayScale);
            left[i] = process (left[i], 0, phase);
            right[i] = process (right[i], 1, phase - phaseOffset);
            if (++write == delay.size())
                write = 0;
            phase += advance;
            if (phase >= twoPi)
                phase -= twoPi;
        }
    }

    void reset() noexcept
    {
        std::fill (delay.begin(), delay.end(), std::array<float, 2> {});
        write = 0;
        phase = 0.0;
        delayScale = 0.0;
        previousInput = {};
        histories = {};
    }

    float process (float input, std::size_t channel, double angle) noexcept
    {
        constexpr double direct = 0.300365;
        constexpr double directHighShelf = 0.025;
        constexpr double feedback = 0.2;
        constexpr double delayed = 1.55;
        const double dry = finiteValue (input);
        const double directInput =
            dry - directHighShelf * (dry - previousInput[channel]);
        previousInput[channel] = dry;
        auto& history = histories[channel];
        const double filtered = midBand.process (lowPass2.process (
            lowPass1.process (highPass.process (dry, history[0]), history[1]), history[2]), history[3]);
        delay[write][channel] = finiteSample (filtered);
        const double frames = delayScale * (centerFrames + excursion * std::sin (angle));
        const auto offset = static_cast<std::size_t> (frames);
        const auto a = write >= offset ? write - offset : write + delay.size() - offset;
        const auto b = a == 0 ? delay.size() - 1 : a - 1;
        const double fraction = frames - static_cast<double> (offset);
        const double tap = (1.0 - fraction) * delay[a][channel] + fraction * delay[b][channel];
        delay[write][channel] = finiteSample (filtered + feedback * tap);
        return finiteSample (
            gains[0] * dry + gains[1] * (direct * directInput + delayed * tap));
    }

    static std::array<double, 2> mixGains (double mix) noexcept
    {
        // A fully wet reference still has a direct path. These gains blend the two measured endpoints.
        constexpr std::array stops {0.0, 0.125, 0.25, 0.5, 0.75, 0.875, 1.0};
        constexpr std::array dry {1.0, 0.939963, 0.855100, 0.621729, 0.325794, 0.164320, 0.0};
        constexpr std::array wet {0.0, 0.158058, 0.316152, 0.610870, 0.847538, 0.935520, 1.035};
        const auto high = static_cast<std::size_t> (std::lower_bound (
            stops.begin() + 1, stops.end(), mix) - stops.begin());
        const auto low = high - 1;
        const double t = (mix - stops[low]) / (stops[high] - stops[low]);
        const double integratedGain = 1.07 + 0.05 * mix;
        return {
            integratedGain * (dry[low] + t * (dry[high] - dry[low])),
            integratedGain * (wet[low] + t * (wet[high] - wet[low]))
        };
    }

    static constexpr double twoPi = 6.28318530717958647692;
    double centerFrames, excursion, advance, phaseOffset, delaySmoothing;
    std::array<double, 2> gains;
    detail::Biquad highPass, lowPass1, lowPass2, midBand;
    std::array<std::array<detail::Biquad::History, 4>, 2> histories {};
    std::vector<std::array<float, 2>> delay;
    std::size_t write = 0;
    double phase = 0.0, delayScale = 0.0;
    std::array<double, 2> previousInput {};
};

constexpr double minimumTempo = 30.0;
constexpr std::array<double, 17> delayBeats {
    0.0, 1.0 / 24.0, 1.0 / 16.0, 1.0 / 12.0, 1.0 / 8.0, 3.0 / 16.0, 1.0 / 4.0,
    3.0 / 8.0, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0, 16.0 / 3.0, 8.0, 12.0, 16.0};
std::size_t delayStorageFrames (const EffectSlotConfig& config, double rate) noexcept
{
    auto frames = 1.0;
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        const auto raw = unit (
            config.type == EffectType::GrainDelay
                ? config.grainDelay.time
                : config.delay.length[
                    config.type == EffectType::SimpleDelay || config.delay.link ? 1 : channel],
            config.type == EffectType::GrainDelay ? 0.1157894730567932 : 0.25);
        const auto beats = delayBeats[static_cast<std::size_t> (
            std::round (raw * static_cast<double> (delayBeats.size() - 1)))];
        auto seconds = config.type == EffectType::GrainDelay
            ? 1.0 / 15.0 + 2.0 * raw
            : 2.0 * raw;
        if (config.delay.sync)
            seconds = beats * 60.0 / minimumTempo;
        auto candidate = rate * seconds;
        if (config.type == EffectType::GrainDelay)
        {
            const auto grainRate = 35.0 * unit (config.grainDelay.rate, 0.2);
            const auto period = grainRate > 0.0 ? rate / grainRate : 0.0;
            candidate = 1.5 * candidate + 1000.0
                + 1.25 * period * unit (config.grainDelay.density, 0.6);
        }
        frames = std::max (frames, candidate);
    }
    return static_cast<std::size_t> (std::ceil (frames)) + 3;
}
} // namespace

SimpleDelayStoragePlan planSimpleDelayStorage (
    const EffectRackConfig& config, double sampleRate) noexcept
{
    const auto rate = sampleRateOrDefault (sampleRate);
    SimpleDelayStoragePlan plan;
    for (std::size_t slot = 0; slot < config.slots.size(); ++slot)
    {
        const auto& effect = config.slots[slot];
        if (! effect.enabled
            || (effect.type != EffectType::SimpleDelay
                && effect.type != EffectType::ModelDelay
                && effect.type != EffectType::GrainDelay))
            continue;
        const auto frames = delayStorageFrames (effect, rate);
        if (frames > maximumSimpleDelayRingFrames
            || frames > maximumSimpleDelayRackFrames - plan.totalFrames)
        {
            plan.exceededSlot = slot + 1;
            return plan;
        }
        plan.totalFrames += frames;
    }
    plan.valid = true;
    return plan;
}

namespace
{

struct DelayLine
{
    explicit DelayLine (std::size_t frames)
        : history (std::max<std::size_t> (frames, 3))
    {
    }

    double read (std::size_t channel, double frames) const noexcept
    {
        const auto size = history.size();
        frames = std::clamp (frames, 1.0, static_cast<double> (size - 2));
        const auto offset = static_cast<std::size_t> (frames);
        const auto fraction = frames - static_cast<double> (offset);
        const auto index = head >= offset ? head - offset : head + size - offset;
        const auto next = (index == 0 ? size : index) - 1;
        // Unwritten samples read as silence, including after a reset or at a longer tap.
        const double a = offset <= valid ? history[index][channel] : 0.0;
        const double b = offset < valid ? history[next][channel] : 0.0;
        return a + fraction * (b - a);
    }

    void write (double left, double right) noexcept
    {
        history[head] = {finiteSample (left), finiteSample (right)};
        const auto size = history.size();
        if (++head == size)
            head = 0;
        if (valid < size)
            ++valid;
    }

    void reset() noexcept { head = valid = 0; }

    std::vector<std::array<float, 2>> history;
    std::size_t head = 0, valid = 0;
};

double loopGain (double raw, double fallback) noexcept
{
    return std::min (0.999, unit (raw, fallback));
}

constexpr double modelZeroLengthMidGain = 0.324;
constexpr double modelZeroLengthSideGain = 0.285;
constexpr double modelPingPongFeedbackGain = 0.8;
constexpr double modelPassQ = 1.212;

struct DelayState
{
    DelayState (const EffectSlotConfig& config, double sampleRate)
        : line (delayStorageFrames (config, sampleRate)),
          kind (config.type), timing (config.delay), rate (sampleRate)
    {
        if (kind == EffectType::SimpleDelay)
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                dry[ch] = 1.0;
                wet[ch] = unit (config.simpleDelay.wet[1], 0.6);
                feedback[ch] = unit (config.simpleDelay.feedback[1], 0.1);
            }
        else if (kind == EffectType::ModelDelay)
        {
            const auto& model = config.modelDelay;
            wet.fill (unit (model.wet, 0.5));
            dry.fill (1.0 - wet[0]);
            feedback.fill (loopGain (model.feedback, 0.1));
            pingPong = model.pingPong;
            modelType = std::clamp (model.model, 0, 2);
            // Full Crossover sends the channel average back to both lines in Model 0.
            cross = unit (model.crossover, 0.0) * (modelType == 0 ? 0.5 : 1.0);
            width = unit (model.width, 1.0);
            driveGain = std::pow (10.0, unit (model.drive, 0.0));
            inputGain = std::pow (modelType == 0 ? 10.0 : 10.3, unit (model.inputGain, 0.0));
            const auto slew = unit (model.slew, 0.5);
            slewAmount = slew;
            tapSpeed = 1.0 / (1.0 + rate * 0.1 * slew);
            const auto filterAngle = [this] (double raw)
            {
                const auto frequency = 20.0 * std::pow (modelType == 0 ? 750.0 : 1037.5, raw);
                return detail::frequencyAngle (frequency, rate);
            };
            const auto q = modelType == 0 ? modelPassQ : butterworth;
            highPass = detail::Biquad (detail::BiquadResponse::Highpass,
                filterAngle (unit (model.highPass, 0.0)), q);
            lowPass = detail::Biquad (detail::BiquadResponse::Lowpass,
                filterAngle (unit (model.lowPass, 1.0)), q);
            if (modelType == 0)
            {
                modelDcCoefficient = 1.0 - std::exp (-2.0 * detail::pi * 10.0 / rate);
                // The first echo and the repeat both contain a second low pass at 19.2 kHz at 48 kHz.
                tone = detail::Biquad (detail::BiquadResponse::Lowpass, 0.8 * detail::pi, butterworth);
                driveSlope = std::hypot (0.3, 0.6 * driveGain);
            }
            else
            {
                const auto cutoff = (modelType == 1 ? 12000.0 : 6000.0)
                    * std::pow (0.05, 1.0 - unit (model.tone, 1.0));
                tone = detail::Biquad (detail::BiquadResponse::Lowpass,
                    detail::frequencyAngle (cutoff, rate), butterworth);
            }
        }
        else
        {
            const auto& grain = config.grainDelay;
            timing.length.fill (unit (grain.time, 0.1157894730567932));
            timing.link = true;
            dry.fill (mixerGain (static_cast<float> (unit (grain.dry, 1.0))));
            wet.fill (mixerGain (static_cast<float> (unit (grain.wet, 0.4))));
            feedback.fill (loopGain (grain.feedback, 0.15));
            width = unit (grain.width, 0.4);
            const auto grainRate = 35.0 * unit (grain.rate, 0.2);
            grainPeriod = grainRate > 0.0 ? rate / grainRate
                                           : std::numeric_limits<double>::infinity();
            grainDensity = unit (grain.density, 0.6);
            grainTilt = unit (grain.tilt, 0.5);
            grainSpread = unit (grain.spread, 0.5);
            grainDetune = unit (grain.detune, 0.0);
            grainPitch = 2.0 * (unit (grain.pitch, 1.0) - 0.5);
        }
        prepareTempo (120.0);
    }

    void prepareTempo (double bpm) noexcept
    {
        bpm = std::isfinite (bpm) && bpm > 0.0 ? std::max (minimumTempo, bpm) : 120.0;
        if (tempo == bpm || (tempo != 0.0 && ! timing.sync))
            return;
        tempo = bpm;
        for (std::size_t ch = 0; ch < 2; ++ch)
        {
            const auto raw = unit (
                timing.length[kind == EffectType::SimpleDelay || timing.link ? 1 : ch], 0.25);
            const auto beats = delayBeats[static_cast<std::size_t> (
                std::round (raw * static_cast<double> (delayBeats.size() - 1)))];
            const auto delay = rate * (timing.sync ? beats * 60.0 / bpm : 2.0 * raw);
            if (kind == EffectType::GrainDelay)
            {
                constexpr double defaultGrainTime = 0.1157894730567932;
                const auto position = timing.sync ? delay
                    : rate * (1.0 / 15.0
                              + 1.8 * std::max (0.0, raw - defaultGrainTime));
                target[ch] = std::floor (position + 1000.0);
            }
            else if (kind == EffectType::ModelDelay && modelType == 2)
                target[ch] = delay / detail::pi;
            else
            {
                const auto offset = kind == EffectType::ModelDelay && modelType == 0 ? 0.0 : 1.0;
                target[ch] = offset + delay;
            }
        }
        if (line.valid == 0)
        {
            tap = target;
            if (kind == EffectType::ModelDelay && modelType == 1)
                for (auto& value : tap)
                    value *= 1.0 - 0.1 * std::pow (slewAmount, 4.0);
        }
    }

    std::array<double, 2> grainOutput() noexcept
    {
        if (timing.sync)
            return {};
        if (grainClock <= 0.0 && grainDensity > 0.0 && std::isfinite (grainPeriod))
        {
            auto& grain = grains[nextGrain];
            nextGrain = (nextGrain + 1) % grains.size();
            const auto random = [&]
            {
                seed = 1664525U * seed + 1013904223U;
                return static_cast<double> (seed >> 8) / 8388608.0 - 1.0;
            };
            grain = {0.0, std::max (2.0, grainPeriod * grainDensity),
                     std::exp2 (grainPitch + grainDetune * random() / 6.0),
                     random() * grainSpread, random() * width};
            grainClock += grainPeriod;
        }
        grainClock -= 1.0;
        std::array<double, 2> output {};
        double windowSum = 0.0;
        for (auto& grain : grains)
        {
            if (grain.age >= grain.duration)
                continue;
            const auto phase = grain.age / grain.duration;
            const auto peak = 0.1 + 0.8 * grainTilt;
            const auto shape = phase < peak ? phase / peak : (1.0 - phase) / (1.0 - peak);
            const auto window = shape * shape * (3.0 - 2.0 * shape);
            const auto frames = target[0] * (1.0 + 0.5 * grain.offset)
                + std::max (0.0, grain.step - 1.0) * grain.duration
                + (1.0 - grain.step) * grain.age++;
            output[0] += (1.0 - std::max (0.0, grain.pan)) * window * line.read (0, frames);
            output[1] += (1.0 + std::min (0.0, grain.pan)) * window * line.read (1, frames);
            windowSum += window;
        }
        const auto gain = grainDensity / std::max (1.0, windowSum);
        return {gain * output[0], gain * output[1]};
    }

    // Equator2 model 0 shares one DC state between its left and right samples.
    // This removes only mid-channel DC and leaks low frequencies to the other side.
    void blockSharedDc (std::array<double, 2>& value, double& state) const noexcept
    {
        for (auto& sample : value)
        {
            sample -= state;
            state += modelDcCoefficient * sample;
        }
    }

    void process (float& left, float& right) noexcept
    {
        if (kind == EffectType::SimpleDelay)
        {
            const std::array<double, 2> input {finiteValue (left), finiteValue (right)};
            std::array<double, 2> delayed {};
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                tap[ch] = target[ch];
                delayed[ch] = line.read (ch, tap[ch]);
            }
            line.write (
                input[0] + feedback[0] * delayed[0],
                input[1] + feedback[1] * delayed[1]);
            left = finiteSample (input[0] + wet[0] * delayed[0]);
            right = finiteSample (input[1] + wet[1] * delayed[1]);
            return;
        }

        const std::array<double, 2> input {finiteValue (left), finiteValue (right)};
        std::array<double, 2> delayed {};
        if (kind == EffectType::GrainDelay)
            delayed = grainOutput();
        else
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                tap[ch] += (target[ch] - tap[ch]) * tapSpeed;
                delayed[ch] = line.read (ch, tap[ch]);
            }

        std::array<double, 2> next = input;
        if (kind == EffectType::ModelDelay)
        {
            // Ping Pong copies the raw left tap to the right line. Feedback uses the DC-blocked return.
            const auto leftTap = delayed[0];
            if (modelType == 0)
            {
                blockSharedDc (next, modelInputDcState);
                blockSharedDc (delayed, modelOutputDcState);
            }
            const auto mono = 0.5 * (next[0] + next[1]);
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                double signal = pingPong
                    ? (ch == 0 ? inputGain * mono
                                     + modelPingPongFeedbackGain * feedback[0] * delayed[1]
                               : leftTap)
                    : inputGain * next[ch] + feedback[ch]
                        * ((1.0 - cross) * delayed[ch] + cross * delayed[1 - ch]);
                if (modelType == 0)
                    signal = std::tanh (0.8 * signal) / 0.8;
                else
                {
                    const auto saturationAmount = 1.0 + 0.5 * modelType;
                    signal = std::tanh (signal * driveGain * saturationAmount) / saturationAmount;
                }
                signal = highPass.process (signal, highHistory[ch]);
                signal = lowPass.process (signal, lowHistory[ch]);
                next[ch] = tone.process (signal, toneHistory[ch]);
                if (modelType == 0)
                    next[ch] = (driveGain / driveSlope) * std::tanh (driveSlope * next[ch]);
            }
        }
        else
            for (std::size_t ch = 0; ch < 2; ++ch)
                next[ch] += feedback[ch] * delayed[ch];
        line.write (next[0], next[1]);
        if (kind == EffectType::ModelDelay && ! pingPong)
        {
            auto mid = 0.5 * (delayed[0] + delayed[1]);
            auto side = 0.5 * width * (delayed[0] - delayed[1]);
            if (modelType == 0 && target[0] == 0.0 && target[1] == 0.0 && wet[0] == 0.5)
            {
                mid *= modelZeroLengthMidGain;
                side *= modelZeroLengthSideGain;
            }
            delayed = {mid + side, mid - side};
        }
        left = finiteSample (dry[0] * input[0] + wet[0] * delayed[0]);
        right = finiteSample (dry[1] * input[1] + wet[1] * delayed[1]);
    }

    void reset() noexcept
    {
        line.reset();
        tap = target;
        lowHistory = highHistory = toneHistory = {};
        modelInputDcState = modelOutputDcState = 0.0;
        grains = {};
        seed = 1;
        grainClock = 0.0;
        nextGrain = 0;
    }

    DelayLine line;
    EffectType kind;
    DelayTimingConfig timing;
    double rate, tempo = 0.0, tapSpeed = 1.0;
    std::array<double, 2> dry {}, wet {}, feedback {}, target {}, tap {};
    double cross = 0.0, width = 1.0, driveGain = 1.0, slewAmount = 0.5;
    double inputGain = 1.0, driveSlope = 1.0;
    bool pingPong = false;
    int modelType = 0;
    detail::Biquad lowPass, highPass, tone;
    std::array<detail::Biquad::History, 2> lowHistory {}, highHistory {}, toneHistory {};
    double modelDcCoefficient = 0.0, modelInputDcState = 0.0, modelOutputDcState = 0.0;
    struct Grain
    {
        double age, duration, step, offset, pan;
    };
    std::array<Grain, 4> grains {};
    double grainPeriod = 1.0, grainClock = 0.0;
    double grainDensity = 0.0, grainTilt = 0.5, grainSpread = 0.5, grainDetune = 0.0;
    double grainPitch = 0.0;
    std::size_t nextGrain = 0;
    std::uint32_t seed = 1;
};

struct ReverbDelayLine
{
    explicit ReverbDelayLine (std::size_t delayFrames)
        : data (std::max<std::size_t> (1, delayFrames)), delay (delayFrames)
    {
    }

    float process (float input) noexcept
    {
        if (delay == 0)
            return input;
        const auto output = data[index];
        data[index] = input;
        if (++index >= data.size())
            index = 0;
        return output;
    }

    float tap (std::size_t offset) const noexcept
    {
        if (delay == 0)
            return 0.0F;
        const auto distance = std::min (offset, delay - 1);
        const auto read = index + data.size() - distance - 1;
        return data[read % data.size()];
    }

    void reset() noexcept
    {
        std::fill (data.begin(), data.end(), 0.0F);
        index = 0;
    }

    std::vector<float> data;
    std::size_t delay, index = 0;
};

struct DampedComb
{
    DampedComb (std::size_t size, double feedback, double damping)
        : delay (size), feedbackGain (feedback), dampingGain (damping)
    {
    }

    float process (float input) noexcept
    {
        const auto output = delay.data[delay.index];
        last = dampingGain * last + (1.0 - dampingGain) * output;
        delay.data[delay.index] = finiteSample (
            static_cast<double> (input) + feedbackGain * last);
        if (++delay.index >= delay.data.size())
            delay.index = 0;
        return output;
    }

    void reset() noexcept
    {
        delay.reset();
        last = 0.0;
    }

    ReverbDelayLine delay;
    double feedbackGain, dampingGain, last = 0.0;
};

struct Allpass
{
    Allpass (std::size_t size, double gain, double feedforwardGain = 1.0)
        : delay (size), gain (gain), feedforwardGain (feedforwardGain)
    {
    }

    float process (float input) noexcept
    {
        const auto output = delay.data[delay.index];
        delay.data[delay.index] = input + static_cast<float> (gain) * output;
        if (++delay.index >= delay.data.size())
            delay.index = 0;
        return finiteSample (output - feedforwardGain * static_cast<double> (input));
    }

    void reset() noexcept { delay.reset(); }

    ReverbDelayLine delay;
    double gain, feedforwardGain;
};

struct RoomReverbState
{
    RoomReverbState (double sampleRate, double roomSize, double damping,
                     double dryWet, double delaySeconds)
        : dryWet (unit (dryWet, 0.25)),
          preDelayLeft (delaySize (delaySeconds, sampleRate) + 1),
          preDelayRight (delaySize (delaySeconds, sampleRate) + 1)
    {
        constexpr std::array<double, 8> combBases {
            1116.0, 1188.0, 1277.0, 1356.0,
            1422.0, 1491.0, 1557.0, 1617.0
        };
        constexpr std::array<double, 4> allpassBases {
            556.0, 441.0, 341.0, 225.0
        };
        const auto size = unit (roomSize, 0.1);
        const auto feedback = 0.7 + 0.28 * size;
        const auto damp = 0.4 * std::clamp (damping, 0.0, 1.0);
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto spread = channel == 0 ? 0.0 : 23.0;
            for (std::size_t comb = 0; comb < combs[channel].size(); ++comb)
                combs[channel][comb] = std::make_unique<DampedComb> (
                    static_cast<std::size_t> (
                        sampleRate * (combBases[comb] + spread) / 44100.0),
                    feedback, damp);
            for (std::size_t allpass = 0; allpass < allpasses[channel].size(); ++allpass)
                allpasses[channel][allpass] = std::make_unique<Allpass> (
                    static_cast<std::size_t> (
                        sampleRate * (allpassBases[allpass] + spread) / 44100.0),
                    0.5);
        }
    }

    void process (float* left, float* right, std::size_t frames) noexcept
    {
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            const auto dryLeft = left[frame], dryRight = right[frame];
            const auto delayedLeft = preDelayLeft.process (dryLeft);
            const auto delayedRight = preDelayRight.process (dryRight);
            const auto input = static_cast<float> (
                (static_cast<double> (delayedLeft) + delayedRight) * 0.015);
            double wetLeft = 0.0, wetRight = 0.0;
            for (std::size_t comb = 0; comb < combs[0].size(); ++comb)
            {
                wetLeft += combs[0][comb]->process (input);
                wetRight += combs[1][comb]->process (input);
            }
            for (std::size_t allpass = 0; allpass < allpasses[0].size(); ++allpass)
            {
                wetLeft = allpasses[0][allpass]->process (static_cast<float> (wetLeft));
                wetRight = allpasses[1][allpass]->process (static_cast<float> (wetRight));
            }
            const auto mid = 0.5 * (wetLeft + wetRight);
            const auto side = 0.5 * (wetLeft - wetRight);
            wetLeft = mid + side;
            wetRight = mid - side;
            left[frame] = finiteSample (dryLeft + 3.0 * dryWet * wetLeft);
            right[frame] = finiteSample (dryRight + 3.0 * dryWet * wetRight);
        }
    }

    void reset() noexcept
    {
        preDelayLeft.reset();
        preDelayRight.reset();
        for (auto& channel : combs)
            for (auto& comb : channel)
                comb->reset();
        for (auto& channel : allpasses)
            for (auto& allpass : channel)
                allpass->reset();
    }

    static std::size_t delaySize (double seconds, double sampleRate) noexcept
    {
        return static_cast<std::size_t> (std::max (
            0.0, std::clamp (seconds, 0.0, 1.0) * sampleRate));
    }

    double dryWet;
    ReverbDelayLine preDelayLeft, preDelayRight;
    std::array<std::array<std::unique_ptr<DampedComb>, 8>, 2> combs {};
    std::array<std::array<std::unique_ptr<Allpass>, 4>, 2> allpasses {};
};

struct ReverbDiffuser
{
    static constexpr int interval = 512;

    void prepare (float frames, float phaseStep)
    {
        length = std::max (2.0F, frames);
        step = phaseStep;
        std::size_t capacity = 4;
        while (capacity < static_cast<std::size_t> (1.6F * length) + 2)
            capacity *= 2;
        history.resize (capacity);
        for (int i = 0; i < interval; ++i)
            advance();
        initialPhase = phase;
        updateTargets();
        delays = targets;
    }

    void advance() noexcept
    {
        phase += step;
        if (phase >= 1.0F)
            phase -= 1.0F;
    }

    void updateTargets() noexcept
    {
        const auto angle = phase * static_cast<float> (2.0 * detail::pi);
        targets[0] = length * (1.0F + 0.01F * std::sin (angle));
        targets[1] = length * 1.3F * (1.0F + 0.01F * std::cos (angle));
    }

    float process (float input, float gain, std::uint16_t head) noexcept
    {
        const auto mask = history.size() - 1;
        const auto read = [&] (std::size_t line, float delay)
        {
            // The 16-bit clock sets the fractional tap precision before the ring wraps.
            auto position = static_cast<float> (head) - delay;
            if (position < 0.0F)
                position += 65536.0F;
            const auto index = static_cast<std::size_t> (position);
            const auto fraction = position - static_cast<float> (index);
            const auto first = history[index & mask][line];
            return first + fraction * (history[(index + 1) & mask][line] - first);
        };
        auto& write = history[head & mask];
        for (std::size_t i = 0; i < delays.size(); ++i)
        {
            delays[i] += (targets[i] - delays[i]) / 64.0F;
            const auto output = read (i, delays[i]) - gain * input;
            write[i] = input + gain * output;
            input = output;
        }
        write[2] = input;
        // Each interval uses its end phase. Host block boundaries do not restart the clock.
        advance();
        if (head % interval == interval - 1)
            updateTargets();
        return read (2, length * 1.6F);
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), std::array<float, 3> {});
        phase = initialPhase;
        updateTargets();
        delays = targets;
    }

    std::vector<std::array<float, 3>> history;
    std::array<float, 2> targets {}, delays {};
    float phase = 0.0F, initialPhase = 0.0F, step = 0.0F, length = 0.0F;
};

struct BigReverbState
{
    struct Reflection
    {
        std::size_t left, right;
        double gain;
    };

    BigReverbState (double rate, const BigReverbConfig& config)
        : dryWet (unit (config.dryWet, 0.4)),
          width (unit (config.stereoWidth, 0.6)),
          earlyGain (1.5 * unit (config.earlyGain, 0.75)),
          decay (unit (config.decay, 0.7)),
          diffusion (static_cast<float> (0.3 + 0.4 * unit (config.density, 0.14))),
          earlyLeft (static_cast<std::size_t> ((0.12 + 486.4 / 882.0) * rate) + 1),
          earlyRight (earlyLeft.delay),
          lowShelf (detail::BiquadResponse::LowShelf,
                    detail::frequencyAngle (30.0, rate), butterworth, -2.0)
    {
        // The two taps in each pair share a gain based on the left travel time.
        constexpr std::array<double, 16> distances {
            200, 316, 350, 386, 400, 430, 436, 448, 455, 456, 464, 468, 469, 476, 483, 486.4
        };
        constexpr std::array<int, 16> offsets {
            16, -16, 16, -16, 16, 16, -16, 16, 16, -16, 16, -16, 16, -16, -16, -16
        };
        const auto room = unit (config.roomSize, 0.5);
        const auto preDelay = unit (config.preDelay, 0.33);
        const auto start = 0.0001 + 0.1199 * preDelay * preDelay;
        const auto travel = (0.05 + 0.95 * room) / 882.0;
        for (std::size_t i = 0; i < reflections.size(); ++i)
        {
            const auto time = start + distances[i] * travel;
            reflections[i] = {static_cast<std::size_t> (time * rate),
                              static_cast<std::size_t> ((time + offsets[i] * travel) * rate),
                              (1.0 + decay - time) / 48.0};
        }

        const auto damping = unit (config.dampingFrequency, 0.78);
        highShelf = detail::Biquad (
            detail::BiquadResponse::HighShelf,
            detail::frequencyAngle (500.0 + 19500.0 * damping * damping, rate),
            butterworth, -24.0 + 22.0 * unit (config.dampingGain, 0.8));
        const auto scale = 0.5 * (1.0 + diffusion * diffusion);
        lateGain = unit (config.lateGain, 0.75) * scale * scale;
        constexpr std::array<float, 4> lengths {5.5F, 8.0F, 6.0F, 7.5F};
        constexpr std::array<float, 4> ratesHz {0.9F, 0.90059114F, 0.92497855F, 1.00598563F};
        const auto size = static_cast<float> (30.0 + 270.0 * room);
        for (std::size_t i = 0; i < stages.size(); ++i)
            stages[i].prepare (size * lengths[i] * static_cast<float> (rate / 44100.0),
                               ratesHz[i] * static_cast<float> (1.0 / rate));
    }

    float feedback (float input, std::size_t path) noexcept
    {
        const auto low = lowShelf.process (input, lowHistory[path]);
        return finiteSample (decay * decay * highShelf.process (low, highHistory[path]));
    }

    void process (float* left, float* right, std::size_t frames) noexcept
    {
        for (std::size_t i = 0; i < frames; ++i)
        {
            const auto dryLeft = left[i], dryRight = right[i];
            earlyLeft.process (finiteAdd (dryLeft, returnLeft));
            earlyRight.process (finiteAdd (dryRight, returnRight));
            double reflectedLeft = 0.0, reflectedRight = 0.0;
            for (const auto& reflection : reflections)
            {
                reflectedLeft += reflection.gain * earlyLeft.tap (reflection.left);
                reflectedRight += reflection.gain * earlyRight.tap (reflection.right);
            }
            returnLeft = finiteSample (decay * (0.6 * reflectedLeft + 0.15 * reflectedRight));
            returnRight = finiteSample (decay * (0.6 * reflectedRight + 0.15 * reflectedLeft));

            // The first pair feeds the second in this frame. The loop closes one frame later.
            const auto mid = 0.5F * (dryLeft + dryRight);
            const auto a = stages[0].process (mid + lateReturn, diffusion, head);
            const auto b = stages[1].process (a, diffusion, head);
            const auto c = stages[2].process (mid + feedback (b, 0), diffusion, head);
            const auto d = stages[3].process (c, diffusion, head);
            lateReturn = feedback (d, 1);
            ++head;

            const auto center = 0.5 * earlyGain * (reflectedLeft + reflectedRight)
                + lateGain * (mid + a + c + 0.5 * (b + d));
            const auto side = width * (0.6 * earlyGain * (reflectedLeft - reflectedRight)
                + lateGain * (dryLeft - dryRight + b - d));
            left[i] = finiteSample ((1.0 - dryWet) * dryLeft + dryWet * (center + side));
            right[i] = finiteSample ((1.0 - dryWet) * dryRight + dryWet * (center - side));
        }
    }

    void reset() noexcept
    {
        earlyLeft.reset();
        earlyRight.reset();
        returnLeft = returnRight = lateReturn = 0.0F;
        head = 0;
        lowHistory = {};
        highHistory = {};
        for (auto& stage : stages)
            stage.reset();
    }

    double dryWet, width, earlyGain, decay, lateGain;
    float diffusion, returnLeft = 0.0F, returnRight = 0.0F, lateReturn = 0.0F;
    ReverbDelayLine earlyLeft, earlyRight;
    std::array<Reflection, 16> reflections {};
    std::array<ReverbDiffuser, 4> stages;
    std::uint16_t head = 0;
    detail::Biquad lowShelf, highShelf;
    std::array<detail::Biquad::History, 2> lowHistory {}, highHistory {};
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
    std::unique_ptr<CompressorState> compressor;
    std::unique_ptr<ChorusState> chorus;
    std::unique_ptr<RoomReverbState> roomReverb;
    std::unique_ptr<BigReverbState> bigReverb;
    std::unique_ptr<FilterProcessor> filter;
    bool combFilter = false;
    std::array<detail::Biquad, 2> combTone;
    std::array<detail::Biquad::History, 4> combToneHistory {};
    std::unique_ptr<DelayState> delay;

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
            case EffectType::Compressor:
                compressor = std::make_unique<CompressorState> (config.compressor, sampleRate);
                break;
            case EffectType::Chorus:
                chorus = std::make_unique<ChorusState> (config.chorus, sampleRate);
                break;
            case EffectType::RoomReverb:
                roomReverb = std::make_unique<RoomReverbState> (
                    sampleRate, config.roomReverb.size, config.roomReverb.damping,
                    config.roomReverb.dryWet, 0.1 * config.roomReverb.delay);
                break;
            case EffectType::BigReverb:
                bigReverb = std::make_unique<BigReverbState> (sampleRate, config.bigReverb);
                break;
            case EffectType::Filter:
            {
                auto filterConfig = config.filter.filter;
                filterConfig.enabled = true;
                filter = std::make_unique<FilterProcessor> (filterConfig, sampleRate);
                combFilter = filterConfig.type == FilterType::Comb;
                if (combFilter)
                {
                    combTone[0] = detail::Biquad (
                        detail::BiquadResponse::Peaking,
                        detail::frequencyAngle (70.0, sampleRate), 1.414, -2.0);
                    combTone[1] = detail::Biquad (
                        detail::BiquadResponse::Peaking,
                        detail::frequencyAngle (17000.0, sampleRate), 1.414, 8.0);
                }
                dryWet = unit (config.filter.dryWet, 1.0);
                break;
            }
            case EffectType::SimpleDelay:
            case EffectType::ModelDelay:
            case EffectType::GrainDelay:
                delay = std::make_unique<DelayState> (config, sampleRate);
                break;
            case EffectType::UtilityGain:
                utilityGain = std::max (0.0F, config.utilityGain);
                utilityStereo = config.utilityStereo;
                break;
            default:
                break;
        }
    }

    void processBlock (float* left, float* right, std::size_t frames, double bpm) noexcept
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
            case EffectType::Compressor:
                for (std::size_t frame = 0; frame < frames; ++frame)
                    compressor->process (left[frame], right[frame]);
                break;
            case EffectType::SimpleDistortion:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    left[frame] = simpleDistortion->process (left[frame], 0);
                    right[frame] = simpleDistortion->process (right[frame], 1);
                    if (simpleDistortion->stereoEnabled())
                    {
                        const double mid = 0.5 * (static_cast<double> (left[frame]) + right[frame]);
                        const double side = 0.34 * (static_cast<double> (left[frame]) - right[frame]);
                        left[frame] = finiteSample (mid + side);
                        right[frame] = finiteSample (mid - side);
                    }
                    simpleDistortion->advance();
                }
                break;
            case EffectType::Equalizer:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    left[frame] = equalizer->process (left[frame], 0);
                    right[frame] = equalizer->process (right[frame], 1);
                }
                break;
            case EffectType::Chorus:
                chorus->processBlock (left, right, frames);
                break;
            case EffectType::RoomReverb:
                roomReverb->process (left, right, frames);
                break;
            case EffectType::BigReverb:
                bigReverb->process (left, right, frames);
                break;
            case EffectType::Filter:
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    const auto dryLeft = left[frame];
                    const auto dryRight = right[frame];
                    filter->processBlock (left + frame, right + frame, 1);
                    if (combFilter)
                    {
                        for (std::size_t tone = 0; tone < combTone.size(); ++tone)
                        {
                            left[frame] = static_cast<float> (combTone[tone].process (
                                left[frame], combToneHistory[tone * 2]));
                            right[frame] = static_cast<float> (combTone[tone].process (
                                right[frame], combToneHistory[tone * 2 + 1]));
                        }
                    }
                    left[frame] = finiteSample (
                        (1.0 - dryWet) * dryLeft + dryWet * left[frame]);
                    right[frame] = finiteSample (
                        (1.0 - dryWet) * dryRight + dryWet * right[frame]);
                }
                break;
            case EffectType::SimpleDelay:
            case EffectType::ModelDelay:
            case EffectType::GrainDelay:
                delay->prepareTempo (bpm);
                for (std::size_t frame = 0; frame < frames; ++frame)
                    delay->process (left[frame], right[frame]);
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
        if (compressor)
            compressor->reset();
        if (chorus)
            chorus->reset();
        if (roomReverb)
            roomReverb->reset();
        if (bigReverb)
            bigReverb->reset();
        if (filter)
            filter->reset();
        combToneHistory = {};
        if (delay)
            delay->reset();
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
    : state (nullptr)
{
    if (! planSimpleDelayStorage (config, sampleRate).valid)
        throw EffectRackStorageError {};
    state = std::make_unique<State> (config, sampleRate);
}

EffectRack::~EffectRack() = default;

void EffectRack::reset() noexcept
{
    for (auto& slot : state->slots)
        slot.reset();
}

void EffectRack::processBlock (float* fx1Left, float* fx1Right, float* fx2Left, float* fx2Right,
                               std::size_t frames, double tempoBpm) noexcept
{
    if (state->bypass)
        return;
    for (std::size_t slot = 0; slot < 6; ++slot)
        state->slots[slot].processBlock (fx1Left, fx1Right, frames, tempoBpm);
    if (state->routing == EffectRouting::Mixed)
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            fx2Left[frame] = finiteAdd (fx2Left[frame], fx1Left[frame]);
            fx2Right[frame] = finiteAdd (fx2Right[frame], fx1Right[frame]);
            fx1Left[frame] = 0.0F;
            fx1Right[frame] = 0.0F;
        }
    for (std::size_t slot = 6; slot < 12; ++slot)
        state->slots[slot].processBlock (fx2Left, fx2Right, frames, tempoBpm);
}
} // namespace solstice::synth
