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
        if (! effect.enabled || effect.type != EffectType::SimpleDelay)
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

struct ModelTransfer
{
    void prepare (double sampleRate, bool pingPong = false) noexcept
    {
        constexpr double referenceRate = 48000.0;
        static constexpr std::array<std::array<double, 6>, 9> referenceSections {{
            {{0.315754227, 0.610074711720856, 0.3057081324231068, 1.0, 0.0, 0.0}},
            {{1.0, 1.4594711015202584, 0.5962377802719777, 1.0, 0.0, 0.0}},
            {{1.0, -0.9962062986410487, 0.4429082373926974, 1.0, 0.0, 0.0}},
            {{1.0, -1.2950599704621226, 0.43338162035464545, 1.0, 0.0, 0.0}},
            {{1.0, -0.46528538999705515, 0.42973660730430896, 1.0, 0.0, 0.0}},
            {{1.0, 0.139839019933592, 0.42797676679259444, 1.0, 0.0, 0.0}},
            {{1.0, 1.3801046136811534, 0.0, 1.0, 0.0, 0.0}},
            {{1.0, 0.7008633785702023, 0.4308340342422752,
              1.0, 0.5389047540424129, 0.4473231665618754}},
            {{1.0, -1.9216716815452242, 0.921513387363145,
              1.0, -1.9283496670424127, 0.9288399954633846}}
        }};
        const double scale = sampleRate / referenceRate;
        for (std::size_t index = 0; index < sections.size(); ++index)
            sections[index] = remap (pingPong ? removeLowShelf (referenceSections[index])
                                              : referenceSections[index], scale);
    }

    double process (double input) noexcept
    {
        double output = input;
        for (std::size_t index = 0; index < sections.size(); ++index)
            output = sections[index].process (output, history[index]);
        return finiteSample (output);
    }

    void reset() noexcept { history = {}; }

private:
    // Returns the real roots of a0 + a1 z^-1 + a2 z^-2, larger root first.
    static bool realRoots (double a0, double a1, double a2, double& high, double& low) noexcept
    {
        const auto discriminant = a1 * a1 - 4.0 * a0 * a2;
        if (a0 == 0.0 || discriminant < 0.0)
            return false;
        high = (-a1 + std::sqrt (discriminant)) / (2.0 * a0);
        low = (-a1 - std::sqrt (discriminant)) / (2.0 * a0);
        return true;
    }

    // The measured fit puts the input and output DC blockers into one low shelf with a zero
    // outside the unit circle. Ping Pong models those blockers and the per-pass high pass
    // directly, so it removes that shelf, keeps its gain at Nyquist, and keeps the other
    // root pair of the section.
    static std::array<double, 6> removeLowShelf (std::array<double, 6> reference) noexcept
    {
        double zero = 0.0, otherZero = 0.0, pole = 0.0, otherPole = 0.0;
        if (! realRoots (reference[0], reference[1], reference[2], zero, otherZero) || zero <= 1.0
            || ! realRoots (reference[3], reference[4], reference[5], pole, otherPole))
            return reference;
        const auto gain = reference[0] * (1.0 + zero) / (1.0 + pole);
        return {{gain, -gain * otherZero, 0.0,
                 reference[3], -reference[3] * otherPole, 0.0}};
    }

    static detail::Biquad remap (
        const std::array<double, 6>& reference, double scale) noexcept
    {
        detail::Biquad result;
        const auto convert = [scale] (const std::array<double, 3>& digital)
        {
            const double constant = digital[0] + digital[1] + digital[2];
            const double linear = 2.0 * (digital[0] - digital[2]);
            const double quadratic = digital[0] - digital[1] + digital[2];
            return std::array<double, 3> {{
                constant + linear * scale + quadratic * scale * scale,
                2.0 * constant - 2.0 * quadratic * scale * scale,
                constant - linear * scale + quadratic * scale * scale
            }};
        };
        const auto numerator = convert ({reference[0], reference[1], reference[2]});
        const auto denominator = convert ({reference[3], reference[4], reference[5]});
        const double normalization = denominator[0];
        result.b0 = numerator[0] / normalization;
        result.b1 = numerator[1] / normalization;
        result.b2 = numerator[2] / normalization;
        result.a1 = denominator[1] / normalization;
        result.a2 = denominator[2] / normalization;
        return result;
    }

    std::array<detail::Biquad, 9> sections {};
    std::array<detail::Biquad::History, 9> history {};
};

constexpr std::size_t modelLongTransferTaps = 320;
constexpr std::array<float, modelLongTransferTaps * 4> modelLongTransfer {{
#include "ModelDelayLongTransfer.inc"
}};
constexpr std::array<double, 16> modelMidOutputCorrection {{
    1.01241411, -0.03254616, 0.03707429, -0.01502783,
    0.03484131, -0.03548613, 0.05235472, -0.05897633,
    0.06656473, -0.07183322, 0.06660961, -0.06684993,
    0.04807140, -0.04588374, 0.01964734, -0.01744593}};
constexpr double modelZeroLengthMidGain = 0.3370586373;
constexpr double modelZeroLengthSideGain = 0.2911189822;
constexpr double modelPingPongFeedbackGain = 0.8;
// Equator2 runs one RBJ high pass per delay pass. Its lowest cutoff is 20 Hz and its
// fixed resonance of 0.5 gives 1 / (2 Q) = 0.11786893 + 0.589344649 * 0.5.
constexpr double modelPassHighPassHz = 20.0;
constexpr double modelPassHighPassQ = 0.5 / (0.11786893 + 0.589344649 * 0.5);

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
            cross = pingPong ? 1.0 : unit (model.crossover, 0.0);
            width = unit (model.width, 1.0);
            const auto drive = unit (model.drive, 0.0);
            driveAmount = drive;
            driveGain = std::pow (10.0, drive);
            inputGainAmount = unit (model.inputGain, 0.0);
            inputGain = std::pow (10.3, inputGainAmount);
            modelType = std::clamp (model.model, 0, 2);
            longTransferEnabled = modelType == 0
                && timing.length[0] >= 0.9 && timing.length[1] >= 0.9
                && ! model.pingPong && inputGainAmount == 0.0 && drive == 0.0
                && unit (model.crossover, 0.0) == 0.0
                && unit (model.width, 1.0) == 1.0
                && unit (model.lowPass, 1.0) == 1.0
                && unit (model.highPass, 0.0) == 0.0;
            const auto slew = unit (model.slew, 0.5);
            slewAmount = slew;
            tapSpeed = 1.0 / (1.0 + rate * 0.1 * slew);
            const auto filterFrequency = [] (double raw) { return 20.0 * std::pow (1037.5, raw); };
            highPassAmount = unit (model.highPass, 0.0);
            highPass = detail::Biquad (detail::BiquadResponse::Highpass,
                detail::frequencyAngle (filterFrequency (highPassAmount), rate), butterworth);
            const auto lowPassValue = unit (model.lowPass, 1.0);
            lowPassAmount = 1.0 - std::pow (lowPassValue, 8.0);
            lowPass = detail::Biquad (detail::BiquadResponse::Lowpass,
                detail::frequencyAngle (
                    filterFrequency (lowPassValue), rate),
                butterworth);
            measuredTransfer = modelType == 0;
            if (measuredTransfer)
            {
                modelSideDecay = std::exp (-1.0 / rate);
                modelDcCoefficient = 1.0 - std::exp (-2.0 * detail::pi * 10.0 / rate);
                modelOutputCorrection = std::abs (rate - 48000.0) < 0.5;
                transfer[0].prepare (rate, pingPong);
                transfer[1].prepare (rate, pingPong);
                // Correct the measured model 0 response without changing the delay timing.
                modelCorrection[0] = detail::Biquad (
                    detail::BiquadResponse::Highpass,
                    detail::frequencyAngle (2.65, rate), 0.1);
                modelCorrection[1] = detail::Biquad (
                    detail::BiquadResponse::Peaking,
                    detail::frequencyAngle (24.270633312, rate), 0.667496342, 8.378862565);
                modelCorrection[2] = detail::Biquad (
                    detail::BiquadResponse::Peaking,
                    detail::frequencyAngle (4238.302065, rate), 0.1, 1.13404);
                modelCorrectionGain = std::pow (10.0, -0.988445501 / 20.0);
                if (pingPong)
                {
                    // Ping Pong replaces the fitted low end with the Equator2 pass filter.
                    modelCorrection[0] = detail::Biquad (detail::BiquadResponse::Highpass,
                        detail::frequencyAngle (modelPassHighPassHz, rate), modelPassHighPassQ);
                    modelCorrection[1] = {};
                }
            }
            if (modelType != 0)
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
                const auto offset = kind == EffectType::ModelDelay && measuredTransfer ? 0.0 : 1.0;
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

    static double correctModelMid (double value, std::array<double, 15>& history) noexcept
    {
        auto corrected = modelMidOutputCorrection[0] * value;
        for (std::size_t index = 1; index < modelMidOutputCorrection.size(); ++index)
            corrected += modelMidOutputCorrection[index] * history[index - 1];
        for (std::size_t index = history.size(); index > 1; --index)
            history[index - 1] = history[index - 2];
        history[0] = value;
        return corrected;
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
            // Ping Pong writes the right line from the left output at unity gain.
            auto mono = 0.5 * (input[0] + input[1]);
            if (pingPong && measuredTransfer)
            {
                auto blocked = input;
                blockSharedDc (blocked, modelInputDcState);
                mono = 0.5 * (blocked[0] + blocked[1]);
            }
            if (longTransferEnabled)
            {
                for (std::size_t output = 0; output < 2; ++output)
                {
                    const auto* taps = modelLongTransfer.data()
                        + output * modelLongTransferTaps * 2;
                    next[output] = 0.0;
                    for (std::size_t channel = 0; channel < 2; ++channel)
                    {
                        for (std::size_t index = 0; index < modelLongTransferTaps; ++index)
                            next[output] += taps[channel * modelLongTransferTaps + index]
                                * (index == 0 ? input[channel] : longInput[index - 1][channel]);
                    }
                    next[output] += feedback[output] * delayed[output];
                }
                for (std::size_t index = modelLongTransferTaps - 2; index > 0; --index)
                    longInput[index] = longInput[index - 1];
                longInput[0] = input;
            }
            else
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                double signal = pingPong
                    ? (ch == 0 ? inputGain * mono
                                     + modelPingPongFeedbackGain * feedback[0] * delayed[1]
                               : delayed[0])
                    : inputGain * input[ch] + feedback[ch]
                        * ((1.0 - cross) * delayed[ch] + cross * delayed[1 - ch]);
                const auto saturationAmount = 1.0 + 0.5 * modelType;
                if (! measuredTransfer)
                {
                    signal = std::tanh (signal * driveGain * saturationAmount) / saturationAmount;
                    signal = highPass.process (signal, highHistory[ch]);
                    next[ch] = tone.process (
                        lowPass.process (signal, lowHistory[ch]), toneHistory[ch]);
                }
                else
                {
                    const auto high = highPass.process (signal, highHistory[ch]);
                    signal += highPassAmount * (high - signal);
                    next[ch] = transfer[ch].process (signal);
                    for (std::size_t band = 0; band < modelCorrection.size(); ++band)
                        next[ch] = modelCorrection[band].process (
                            next[ch], modelCorrectionHistory[ch][band]);
                    next[ch] *= modelCorrectionGain;
                    if (pingPong && modelOutputCorrection)
                        next[ch] = correctModelMid (next[ch], modelPingPongHistory[ch]);
                    const auto low = lowPass.process (next[ch], lowHistory[ch]);
                    next[ch] += lowPassAmount * (low - next[ch]);
                    const auto headroom = 1.0 + 0.6
                        * std::max (0.0, std::abs (next[ch]) - 0.1);
                    const auto driven = next[ch] / headroom;
                    const auto softening = 0.12 + 0.55 * inputGainAmount;
                    const auto softened = driven / (1.0 + softening * driven * driven)
                        * headroom;
                    next[ch] += inputGainAmount * (softened - next[ch]);
                    const auto slope = driveAmount <= 0.5
                        ? 1.0 + (3.8 - 1.0) * (2.0 * driveAmount)
                        : 3.8 + (4.8 - 3.8) * (2.0 * driveAmount - 1.0);
                    const auto driveBlend = std::min (1.0, 2.0 * driveAmount);
                    const auto shaped = (driveGain / slope) * std::tanh (slope * next[ch]);
                    next[ch] += driveBlend * (shaped - next[ch]);
                    next[ch] *= 1.0 - 0.0405 * inputGainAmount
                        + 0.0276 * inputGainAmount * inputGainAmount;
                }
            }
        }
        else
            for (std::size_t ch = 0; ch < 2; ++ch)
                next[ch] += feedback[ch] * delayed[ch];
        line.write (next[0], next[1]);
        if (kind == EffectType::ModelDelay && ! pingPong)
        {
            const auto mid = 0.5 * (delayed[0] + delayed[1]);
            const auto side = 0.5 * width * (delayed[0] - delayed[1]);
            auto correctedMid = mid;
            auto correctedSide = side;
            if (modelOutputCorrection && ! longTransferEnabled
                && cross == 0.0
                && lowPassAmount <= 1.0e-8 && highPassAmount <= 1.0e-8)
                correctedMid = correctModelMid (mid, modelMidHistory);
            if (modelOutputCorrection && ! longTransferEnabled && cross == 0.0
                && lowPassAmount <= 1.0e-8 && highPassAmount <= 1.0e-8)
            {
                modelSideState = modelSideDecay * modelSideState + side;
                correctedSide += 0.004937 * modelSideState;
            }
            if (modelOutputCorrection && target[0] == 0.0 && target[1] == 0.0
                && dry[0] == 0.5 && wet[0] == 0.5)
            {
                correctedMid *= modelZeroLengthMidGain;
                correctedSide *= modelZeroLengthSideGain;
            }
            delayed = {correctedMid + correctedSide, correctedMid - correctedSide};
        }
        else if (kind == EffectType::ModelDelay && measuredTransfer)
            blockSharedDc (delayed, modelOutputDcState);
        left = finiteSample (dry[0] * input[0] + wet[0] * delayed[0]);
        right = finiteSample (dry[1] * input[1] + wet[1] * delayed[1]);
    }

    void reset() noexcept
    {
        line.reset();
        tap = target;
        lowHistory = highHistory = toneHistory = {};
        for (auto& history : modelCorrectionHistory)
            history = {};
        transfer[0].reset();
        transfer[1].reset();
        longInput = {};
        modelMidHistory = {};
        modelSideState = 0.0;
        modelInputDcState = modelOutputDcState = 0.0;
        modelPingPongHistory = {};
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
    double cross = 0.0, width = 1.0, driveAmount = 0.0, driveGain = 1.0, slewAmount = 0.5;
    double inputGain = 1.0, inputGainAmount = 0.0, highPassAmount = 0.0, lowPassAmount = 0.0;
    bool pingPong = false;
    bool longTransferEnabled = false;
    bool measuredTransfer = false;
    bool modelOutputCorrection = false;
    int modelType = 0;
    detail::Biquad lowPass, highPass, tone;
    std::array<detail::Biquad::History, 2> lowHistory {}, highHistory {}, toneHistory {};
    std::array<detail::Biquad, 3> modelCorrection {};
    std::array<std::array<detail::Biquad::History, 3>, 2> modelCorrectionHistory {};
    double modelCorrectionGain = 1.0;
    double modelSideState = 0.0;
    double modelSideDecay = 0.0;
    double modelDcCoefficient = 0.0, modelInputDcState = 0.0, modelOutputDcState = 0.0;
    std::array<double, 15> modelMidHistory {};
    std::array<std::array<double, 15>, 2> modelPingPongHistory {};
    std::array<ModelTransfer, 2> transfer;
    std::array<std::array<double, 2>, modelLongTransferTaps - 1> longInput {};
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

struct SchroederReverbState
{
    SchroederReverbState (double sampleRate, double roomSize, double damping,
                          double dryWet, double delaySeconds, bool big,
                          double decay = 0.0, double density = 0.0,
                          double earlyGain = 0.0, double lateGain = 0.0,
                          double width = 1.0, double dampingFrequencyHz = 15000.0)
        : dryWet (unit (dryWet, big ? 0.4 : 0.25)),
          width (std::clamp (width, 0.0, 1.0)),
          early (std::clamp (earlyGain, 0.0, 1.0)),
          late (std::clamp (lateGain, 0.0, 1.0)),
          normalizedRoomSize (unit (roomSize, big ? 0.5 : 0.1)),
          zeroDecay (unit (decay, 0.7) == 0.0),
          maximumDecay (unit (decay, 0.7) == 1.0),
          longPreDelay (delaySeconds >= 0.49),
          // These measured settings need lighter early reflections.
          reducedEarlyTapGain (
              unit (density, 0.14) == 0.0
              || delaySeconds == 0.25
              || unit (lateGain, 0.75) == 1.0),
          big (big),
          directLowCutEnabled (big
              && unit (roomSize, 0.5) > 0.0 && unit (roomSize, 0.5) < 1.0
              && unit (density, 0.14) < 0.99
              && delaySeconds < 0.49
              && unit (earlyGain, 0.75) > 0.01
              && unit (lateGain, 0.75) > 0.0),
          preDelayLeft (delaySize (delaySeconds, sampleRate) + (big ? 0 : 1)),
          preDelayRight (delaySize (delaySeconds, sampleRate) + (big ? 0 : 1)),
          earlyPreDelayLeft (delaySize (big ? 0.2 * delaySeconds : 0.0, sampleRate)),
          earlyPreDelayRight (delaySize (big ? 0.2 * delaySeconds : 0.0, sampleRate)),
          earlyLeft (delaySize (0.1, sampleRate)),
          earlyRight (delaySize (0.1, sampleRate)),
          lateTapLeft (delaySize (big ? 0.2 : 0.0, sampleRate)),
          lateTapRight (delaySize (big ? 0.2 : 0.0, sampleRate)),
          sampleRate (sampleRate),
          lowCut (detail::BiquadResponse::Highpass,
                  detail::frequencyAngle (18.0, sampleRate), butterworth),
          directLowCut (detail::BiquadResponse::Highpass,
                        detail::frequencyAngle (
                            unit (decay, 0.7) == 0.0
                                || unit (density, 0.14) == 0.0 ? 4.0 : 3.0,
                            sampleRate),
                        butterworth),
          dampingFilter (detail::BiquadResponse::Lowpass,
                         detail::frequencyAngle (dampingFrequencyHz, sampleRate),
                         butterworth),
          tone (detail::BiquadResponse::Peaking,
                detail::frequencyAngle (650.0, sampleRate), 1.5,
                3.5 - 20.0 * (unit (density, 0.14) - 0.14))
    {
        constexpr std::array<double, 8> combBases {
            1116.0, 1188.0, 1277.0, 1356.0, 1422.0, 1491.0, 1557.0, 1617.0
        };
        constexpr std::array<double, 4> allpassBases {556.0, 441.0, 341.0, 225.0};
        const auto feedback = big
            ? 0.45 + 0.545 * unit (decay, 0.7) * (0.9 + 0.1 * normalizedRoomSize)
            : 0.7 + 0.28 * normalizedRoomSize;
        const auto damp = big ? std::clamp (damping, 0.0, 1.0)
                              : 0.4 * std::clamp (damping, 0.0, 1.0);
        const auto stereoSpread = big ? 37.0 : 23.0;
        const auto allpassGain = big ? 0.2 + 0.3 * unit (density, 0.14) : 0.5;
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto spread = channel == 0 ? 0.0 : stereoSpread;
            for (std::size_t comb = 0; comb < combs[channel].size(); ++comb)
                combs[channel][comb] = std::make_unique<DampedComb> (
                    static_cast<std::size_t> (
                        sampleRate * (combBases[comb] + spread) / 44100.0),
                    feedback, damp);
            for (std::size_t allpass = 0; allpass < allpasses[channel].size(); ++allpass)
                allpasses[channel][allpass] = std::make_unique<Allpass> (
                    static_cast<std::size_t> (
                        sampleRate * (allpassBases[allpass] + spread) / 44100.0),
                    allpassGain, allpassGain);
        }
        wetScale = big ? 0.012 : 0.015;
        densityScale = 1.25 + 2.2 * (unit (density, 0.14) - 0.14);
        tailWidthScale = 0.35
            + 0.8 * std::max (0.0, unit (density, 0.14) - 0.5);
    }

    void process (float* left, float* right, std::size_t frames) noexcept
    {
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            const auto dryLeft = left[frame], dryRight = right[frame];
            const auto delayedLeft = preDelayLeft.process (dryLeft);
            const auto delayedRight = preDelayRight.process (dryRight);
            const auto monoInput = static_cast<float> (
                (static_cast<double> (delayedLeft) + delayedRight) * wetScale);
            const auto leftInput = big
                ? static_cast<float> (delayedLeft * wetScale) : monoInput;
            const auto rightInput = big
                ? static_cast<float> (delayedRight * wetScale) : monoInput;
            double wetLeft = 0.0, wetRight = 0.0;
            for (std::size_t comb = 0; comb < combs[0].size(); ++comb)
            {
                wetLeft += combs[0][comb]->process (leftInput);
                wetRight += combs[1][comb]->process (rightInput);
            }
            if (! big)
                for (std::size_t allpass = 0; allpass < allpasses[0].size(); ++allpass)
                {
                    wetLeft = allpasses[0][allpass]->process (static_cast<float> (wetLeft));
                    wetRight = allpasses[1][allpass]->process (static_cast<float> (wetRight));
                }
            if (big)
            {
                constexpr std::array<double, 4> tapSeconds {
                    0.017, 0.031, 0.053, 0.079
                };
                earlyLeft.process (earlyPreDelayLeft.process (dryLeft));
                earlyRight.process (earlyPreDelayRight.process (dryRight));
                double earlyLeftValue = 0.0, earlyRightValue = 0.0;
                for (std::size_t tapIndex = 0; tapIndex < tapSeconds.size(); ++tapIndex)
                {
                    auto delay = static_cast<std::size_t> (
                        sampleRate * tapSeconds[tapIndex]);
                    if (late == 0.0 && tapIndex == 0)
                        delay = static_cast<std::size_t> (
                            sampleRate * 2200.0 / 48000.0);
                    else if (late == 0.0 && tapIndex == 2)
                        delay = static_cast<std::size_t> (
                            sampleRate * 3600.0 / 48000.0);
                    const auto leftTap = this->earlyLeft.tap (delay);
                    const auto rightTap = this->earlyRight.tap (
                        delay + static_cast<std::size_t> (0.001 * sampleRate));
                    const auto sign = tapIndex % 2 == 0 ? 1.0 : -1.0;
                    const auto tapGain = reducedEarlyTapGain ? 0.025 : 0.03;
                    earlyLeftValue += tapGain * (leftTap + sign * rightTap);
                    earlyRightValue += tapGain * (rightTap + sign * leftTap);
                }
                wetLeft = densityScale * late * wetLeft + early * earlyLeftValue;
                wetRight = densityScale * late * wetRight + early * earlyRightValue;
                wetLeft = lowCut.process (wetLeft, lowCutHistory[0]);
                wetRight = lowCut.process (wetRight, lowCutHistory[1]);
                wetLeft = dampingFilter.process (wetLeft, dampingHistory[0]);
                wetRight = dampingFilter.process (wetRight, dampingHistory[1]);
                wetLeft = tone.process (wetLeft, toneHistory[0]);
                wetRight = tone.process (wetRight, toneHistory[1]);
            }
            const auto mid = 0.5 * (wetLeft + wetRight);
            const auto tailWidth = big ? tailWidthScale * width : width;
            const auto side = 0.5 * (wetLeft - wetRight) * tailWidth;
            wetLeft = mid + side;
            wetRight = mid - side;
            if (big)
            {
                constexpr auto directTransferScale = 1.4258019;
                const auto directMid = directTransferScale * late * 0.0742 * (
                    static_cast<double> (dryLeft) + dryRight);
                const auto directSide = directTransferScale * late * 0.1484 * width * (
                    static_cast<double> (dryLeft) - dryRight);
                const auto directLeft = directMid + directSide;
                const auto directRight = directMid - directSide;
                // The measured endpoint settings keep their direct path unfiltered.
                if (directLowCutEnabled)
                {
                    wetLeft += directLowCut.process (
                        directLeft, directLowCutHistory[0]);
                    wetRight += directLowCut.process (
                        directRight, directLowCutHistory[1]);
                }
                else
                {
                    wetLeft += directLeft;
                    wetRight += directRight;
                }
                lateTapLeft.process (dryLeft);
                lateTapRight.process (dryRight);
                constexpr std::array<std::size_t, 4> tapFrames {
                    2800, 3840, 4200, 6320
                };
                // The endpoint tables keep the late tail aligned at the measured room limits.
                constexpr std::array<std::size_t, 4> minimumRoomTapFrames {
                    7656, 1904, 832, 6320
                };
                constexpr std::array<std::size_t, 4> maximumRoomTapFrames {
                    4656, 6989, 6, 7630
                };
                // Long pre-delay and zero decay need a later fourth tap to preserve their tail shape.
                constexpr std::array<std::size_t, 4> zeroDecayTapFrames {
                    2800, 3840, 4200, 9456
                };
                // The maximum decay endpoint uses a slightly earlier late response.
                constexpr std::array<std::size_t, 4> maximumDecayTapFrames {
                    2800, 3840, 4200, 6312
                };
                constexpr std::array<std::size_t, 4> longPreDelayTapFrames {
                    2800, 3840, 4200, 9408
                };
                const auto* selectedTapFrames = normalizedRoomSize == 0.0
                    ? &minimumRoomTapFrames
                    : normalizedRoomSize == 1.0 ? &maximumRoomTapFrames
                    : zeroDecay ? &zeroDecayTapFrames
                    : maximumDecay ? &maximumDecayTapFrames
                    : longPreDelay ? &longPreDelayTapFrames : &tapFrames;
                constexpr std::array<std::array<double, 4>, 4> tapMatrix {{
                    {{-0.023704, -0.049043, -0.029870, -0.043538}},
                    {{ 0.044005,  0.043568,  0.046473,  0.049932}},
                    {{ 0.019445,  0.063179,  0.034026,  0.067515}},
                    {{ 0.020861,  0.021501,  0.036915,  0.025166}}
                }};
                for (std::size_t tap = 0; tap < tapFrames.size(); ++tap)
                {
                    const auto delay = static_cast<std::size_t> (
                        sampleRate * static_cast<double> ((*selectedTapFrames)[tap]) / 48000.0);
                    const auto delayedLeftTap = lateTapLeft.tap (delay);
                    const auto delayedRightTap = lateTapRight.tap (delay);
                    wetLeft += late * (
                        tapMatrix[tap][0] * delayedLeftTap
                        + tapMatrix[tap][1] * delayedRightTap);
                    wetRight += late * (
                        tapMatrix[tap][2] * delayedLeftTap
                        + tapMatrix[tap][3] * delayedRightTap);
                }
            }
            if (big)
            {
                left[frame] = finiteSample (
                    (1.0 - dryWet) * dryLeft + 1.5 * dryWet * wetLeft);
                right[frame] = finiteSample (
                    (1.0 - dryWet) * dryRight + 1.5 * dryWet * wetRight);
            }
            else
            {
                left[frame] = finiteSample (
                    dryLeft + 3.0 * dryWet * wetLeft);
                right[frame] = finiteSample (
                    dryRight + 3.0 * dryWet * wetRight);
            }
        }
    }

    void reset() noexcept
    {
        preDelayLeft.reset();
        preDelayRight.reset();
        earlyPreDelayLeft.reset();
        earlyPreDelayRight.reset();
        earlyLeft.reset();
        earlyRight.reset();
        lateTapLeft.reset();
        lateTapRight.reset();
        lowCutHistory = {};
        directLowCutHistory = {};
        dampingHistory = {};
        toneHistory = {};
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

    double dryWet, width, early, late, normalizedRoomSize,
           wetScale = 0.0, densityScale = 1.0,
           tailWidthScale = 1.0;
    bool zeroDecay, maximumDecay, longPreDelay, reducedEarlyTapGain,
         big, directLowCutEnabled;
    ReverbDelayLine preDelayLeft, preDelayRight, earlyPreDelayLeft, earlyPreDelayRight;
    ReverbDelayLine earlyLeft, earlyRight, lateTapLeft, lateTapRight;
    double sampleRate;
    detail::Biquad lowCut, directLowCut, dampingFilter, tone;
    std::array<detail::Biquad::History, 2> lowCutHistory {};
    std::array<detail::Biquad::History, 2> directLowCutHistory {};
    std::array<detail::Biquad::History, 2> dampingHistory {};
    std::array<detail::Biquad::History, 2> toneHistory {};
    std::array<std::array<std::unique_ptr<DampedComb>, 8>, 2> combs {};
    std::array<std::array<std::unique_ptr<Allpass>, 4>, 2> allpasses {};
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
    std::unique_ptr<ChorusState> chorus;
    std::unique_ptr<RoomReverbState> roomReverb;
    std::unique_ptr<SchroederReverbState> bigReverb;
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
            case EffectType::Chorus:
                chorus = std::make_unique<ChorusState> (config.chorus, sampleRate);
                break;
            case EffectType::RoomReverb:
                roomReverb = std::make_unique<RoomReverbState> (
                    sampleRate, config.roomReverb.size, config.roomReverb.damping,
                    config.roomReverb.dryWet, 0.1 * config.roomReverb.delay);
                break;
            case EffectType::BigReverb:
            {
                const auto dampingFrequency = 20.0 * std::pow (
                    750.0, config.bigReverb.dampingFrequency);
                const auto damping = config.bigReverb.dampingGain
                    * std::exp (-2.0 * detail::pi * dampingFrequency / sampleRate);
                bigReverb = std::make_unique<SchroederReverbState> (
                    sampleRate, config.bigReverb.roomSize, damping,
                    config.bigReverb.dryWet, 0.5 * config.bigReverb.preDelay, true,
                    config.bigReverb.decay, config.bigReverb.density,
                    config.bigReverb.earlyGain, config.bigReverb.lateGain,
                    config.bigReverb.stereoWidth, static_cast<double> (dampingFrequency));
                break;
            }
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
