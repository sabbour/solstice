#include "FilterProcessor.h"
#include "Biquad.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace solstice::synth
{
namespace
{
constexpr double butterworth = 0.70710678118654752;
constexpr double combOutputGain = 1.41421356237309505;
// Some filter types are silent at the start of each note, as Equator2 is.
// The output then fades in over startupFadeFrames.
constexpr std::size_t startupSilenceFrames = 128;
constexpr std::size_t startupFadeFrames = 128;

using detail::Biquad;
using Response = detail::BiquadResponse;

double bounded (double value, double low, double high, double fallback) noexcept
{
    return std::isfinite (value) ? std::clamp (value, low, high) : fallback;
}

double clean (double value) noexcept
{
    return detail::cleanSample (value);
}

double angle (double cutoffHz, double rate) noexcept
{
    return detail::frequencyAngle (cutoffHz, rate);
}

double resonanceQ (FilterType type, double resonance) noexcept
{
    if (type == FilterType::LP12)
    {
        const double squared = resonance * resonance;
        const double fourth = squared * squared;
        return 0.7 * std::pow (10.0, resonance) / std::max (0.16, 1.0 - fourth);
    }
    constexpr std::array<double, 13> nominalQ {
        0.88, 0.595, 0.53, 0.28, 0.585, 0.68, 1.0,
        0.50, 0.505, 0.524, 0.68, 0.68, 0.68
    };
    const auto nominal = nominalQ[static_cast<std::size_t> (type)];
    return nominal * (butterworth + resonance * (4.0 - butterworth))
        / (butterworth + 0.1 * (4.0 - butterworth));
}

struct StateVariable
{
    struct History { double band = 0.0, low = 0.0; };

    StateVariable() = default;
    StateVariable (double w, double q) noexcept
    {
        const double g = std::tan (0.5 * w);
        damping = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + damping));
        a2 = g * a1;
        a3 = g * a2;
    }

    double process (Response response, double input, History& history) const noexcept
    {
        // The trapezoidal integrators keep the feedback loop stable near Nyquist.
        const double delta = input - history.low;
        const double band = a1 * history.band + a2 * delta;
        const double low = history.low + a2 * history.band + a3 * delta;
        history.band = clean (2.0 * band - history.band);
        history.low = clean (2.0 * low - history.low);
        if (response == Response::Lowpass)
            return low;
        if (response == Response::Bandpass)
            return damping * band;
        return input - damping * band - low;
    }

    double damping = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
};

double fold (double input) noexcept
{
    const double phase = std::fmod (input + 1.0, 4.0);
    return 1.0 - std::abs ((phase < 0.0 ? phase + 4.0 : phase) - 2.0);
}

using Correction = std::array<double, 11>;

// Corrects the measured octave response after the shared filter stage.
const Correction* octaveCorrection (FilterType type) noexcept
{
    switch (type)
    {
        case FilterType::LP12:
        {
            static constexpr Correction value {-1.774, -5.768, 3.699, 2.836, -3.148, 9.421,
                -5.077, 5.168, 9.176, 7.197, 16.1};
            return &value;
        }
        case FilterType::LP24:
        {
            static constexpr Correction value {-2.438, -5.823, 3.676, 2.859, -3.692, 5.112,
                -3.819, -2.369, 5.525, -0.845, 0.503};
            return &value;
        }
        case FilterType::BP:
        {
            static constexpr Correction value {-4.287, -10.757, 3.327, -1.756, -2.888, 1.457,
                -0.970, -1.340, -1.420, -2.761, -4.2};
            return &value;
        }
        case FilterType::HP12:
        {
            static constexpr Correction value {-0.346, -15.895, 2.485, -6.688, -6.123, 9.133,
                -2.120, -1.319, 0.423, -0.905, -1.144};
            return &value;
        }
        case FilterType::HP24:
        {
            static constexpr Correction value {-0.616, -0.548, 0.359, -5.606, -3.358, 11.014,
                -1.740, -0.791, 0.120, -1.266, -1.834};
            return &value;
        }
        case FilterType::SvLP12:
        {
            static constexpr Correction value {-0.263, -5.100, 4.196, 3.800, -1.084, 5.581,
                1.410, -1.537, -2.153, -4.393, 8.945};
            return &value;
        }
        case FilterType::SvBP12:
        {
            static constexpr Correction value {-4.895, -11.167, 2.968, -2.086, -3.218, 1.044,
                -1.677, -1.964, -1.977, -3.199, 5.5};
            return &value;
        }
        case FilterType::SvHP12:
        {
            static constexpr Correction value {-1.633, -11.124, 5.613, -3.284, -1.799, 2.194,
                -1.172, -1.664, -1.110, -2.556, -6.132};
            return &value;
        }
        case FilterType::SvBP24:
        {
            static constexpr Correction value {-3.244, -13.649, 3.905, -5.165, -3.547, -0.352,
                -1.528, -1.724, -1.713, -3.058, -4.8};
            return &value;
        }
        case FilterType::SvHP24:
        {
            static constexpr Correction value {-1.740, -0.911, -3.425, -2.646, -1.938, 2.587,
                -1.733, -1.684, -0.824, -2.261, -5.093};
            return &value;
        }
        default:
            return nullptr;
    }
}
} // namespace

struct FilterProcessor::State
{
    State (const FilterConfig& config, double rate)
        : type (config.type), toneEnabled (config.toneEnabled), tonePost (config.tonePost),
          sampleRate (rate)
    {
        const double drive = bounded (config.drive, 0.0, 1.0, 0.0);
        driveGain = std::exp2 (4.0 * drive);
        if (type == FilterType::Comb)
        {
            const double samples = std::max (1.0, rate * bounded (config.combDelaySeconds, 0.0005, 0.05, 0.005));
            delayFrames = static_cast<std::size_t> (samples);
            delayFraction = samples - static_cast<double> (delayFrames);
            delay.resize (delayFrames + 2);
            combWet = 0.5 + 0.5 * bounded (config.combMix, -1.0, 1.0, 0.0);
            feedback = bounded (config.combFeedback, -0.99, 0.99, 0.0);
        }
        else if (type == FilterType::Saturation || type == FilterType::Wavefolder)
        {
            driveGain = 1.0 + 15.0 * drive;
            bias = 0.75 * bounded (config.waveshaperBias, 0.0, 1.0, 0.0);
            level = bounded (config.waveshaperLevel, 0.0, 1.0, 1.0);
            level *= type == FilterType::Saturation ? 1.40 : 1.29;
            biasOutput = shape (bias);
            shaperHighpass = Biquad (Response::Highpass, angle (25.0, rate), butterworth);
            shaperLowpass = Biquad (Response::Lowpass, angle (0.22 * rate, rate), butterworth);
        }
        else
        {
            switch (type)
            {
                case FilterType::HP12: case FilterType::HP24:
                case FilterType::SvHP12: case FilterType::SvHP24: response = Response::Highpass; break;
                case FilterType::BP:
                case FilterType::SvBP12: case FilterType::SvBP24: response = Response::Bandpass; break;
                case FilterType::Notch: response = Response::Notch; break;
                default: break;
            }
            cascade = type == FilterType::LP24 || type == FilterType::HP24
                || (type >= FilterType::SvLP24 && type <= FilterType::SvHP24);
            stateVariable = type >= FilterType::SvLP12 && type <= FilterType::SvHP24;
            q = resonanceQ (type, bounded (config.resonance, 0.0, 1.0, 0.1));
            if (type == FilterType::Notch)
                q *= 0.75;
            else if (type == FilterType::LP12)
                q *= 1.0;
            else if (type == FilterType::LP24 || type == FilterType::HP12
                     || type == FilterType::HP24 || type == FilterType::SvLP12
                     || type == FilterType::SvLP24 || type == FilterType::SvHP12
                     || type == FilterType::SvHP24)
                q *= type == FilterType::SvLP12 ? 0.40
                    : type == FilterType::LP24 ? 1.0
                    : type == FilterType::SvLP24 ? 0.70
                    : 0.55;
            else if (response == Response::Bandpass)
                q *= 0.55;
            secondQ = stateVariable ? 0.775 : type == FilterType::HP24 ? 0.42 : 0.782;
            if (response == Response::Bandpass)
                midGain = 0.98, sideGain = 1.20;
            else if (response == Response::Highpass)
                midGain = 0.97, sideGain = 1.24;
            if (type == FilterType::SvBP24)
                responseGain = 1.224;
            else if (type == FilterType::BP)
                responseGain = 1.50;
            else if (type == FilterType::SvBP12)
                responseGain = 1.59;
            else if (type == FilterType::HP24)
                responseGain = 1.05;
            else if (type == FilterType::HP12)
                responseGain = 1.10;
            else if (type == FilterType::SvHP12)
                responseGain = 1.41;
            else if (type == FilterType::SvHP24)
                responseGain = 1.28;
            else if (type == FilterType::LP12)
                responseGain = 0.785;
            else if (type == FilterType::LP24)
                responseGain = 0.89;
            else if (response == Response::Bandpass)
                responseGain = 1.055;
            cutoff = bounded (config.cutoffHz, 20.0, 15000.0, 1000.0);
            baseCutoff = cutoff;
            if (type == FilterType::LP12)
                cutoff *= 1.0;
            else if (type == FilterType::SvLP12)
                cutoff *= 1.35;
            else if (type == FilterType::LP24)
                cutoff *= 1.10;
            else if (type == FilterType::BP || type == FilterType::SvBP12
                     || type == FilterType::SvBP24)
                cutoff *= 0.95;
            else if (response == Response::Highpass)
                cutoff *= type >= FilterType::SvHP12 ? 1.0 : 1.15;
            keytracking = bounded (config.keytracking, -1.0, 1.0, 0.0);
            tune (60);
        }
        if (const auto* gains = octaveCorrection (type))
        {
            correctionCount = gains->size();
            for (std::size_t band = 0; band < correctionCount; ++band)
            {
                const double lower = sampleRate / 4096.0 * std::exp2 (band);
                const double upper = std::min (2.0 * lower, 0.45 * sampleRate);
                corrections[band] = Biquad (
                    Response::Peaking, angle (std::sqrt (lower * upper), sampleRate),
                    1.4142135623730951, (*gains)[band]);
            }
        }
        if (toneEnabled)
        {
            toneHighpass = Biquad (Response::Highpass,
                angle (bounded (config.toneHighpassHz, 10.0, 15000.0, 10.0), rate), butterworth);
            toneLowpass = Biquad (Response::Lowpass,
                angle (bounded (config.toneLowpassHz, 10.0, 15000.0, 15000.0), rate), butterworth);
        }
    }

    void reset (int note, bool noteStart) noexcept
    {
        channels = {};
        write = 0;
        validFrames = 0;
        startupFrames = noteStart && (type == FilterType::LP12 || type == FilterType::LP24
            || type == FilterType::Notch || type == FilterType::SvLP12
            || type == FilterType::SvLP24) ? startupSilenceFrames + startupFadeFrames : 0;
        if (cutoffOffset != 0.0 || (keytracking != 0.0 && note != tunedNote))
        {
            cutoffOffset = 0.0;
            tune (note);
        }
    }

    void modulateCutoff (float offset) noexcept
    {
        if (baseCutoff == 0.0 || offset == cutoffOffset)
            return;
        cutoffOffset = bounded (offset, -1.0, 1.0, 0.0);
        tune (tunedNote);
    }

    void continueFrom (const State& previous, int note) noexcept
    {
        reset (note, true);
        if (previous.type != type)
            return;
        channels = previous.channels;
        startupFrames = previous.startupFrames;
        if (delay.size() == previous.delay.size())
        {
            std::copy (previous.delay.begin(), previous.delay.end(), delay.begin());
            write = previous.write;
            validFrames = previous.validFrames;
        }
    }

    float process (float input, std::size_t index) noexcept
    {
        auto& channel = channels[index];
        double value = clean (input);
        if (toneEnabled && ! tonePost)
            value = tone (value, channel);
        if (type == FilterType::Comb)
        {
            const auto tap = write >= delayFrames ? write - delayFrames : write + delay.size() - delayFrames;
            const auto older = tap == 0 ? delay.size() - 1 : tap - 1;
            const double past = validFrames >= delayFrames ? delay[tap][index] : 0.0;
            const double earlier = validFrames > delayFrames ? delay[older][index] : 0.0;
            const double delayed = past + delayFraction * (earlier - past);
            delay[write][index] = clean (value + feedback * delayed);
            value = combOutputGain * ((1.0 - combWet) * value + combWet * delayed);
        }
        else if (type == FilterType::Saturation || type == FilterType::Wavefolder)
        {
            value = shaperHighpass.process (
                level * (shape (driveGain * value + bias) - biasOutput),
                channel.shaperHighpass);
            value = shaperLowpass.process (value, channel.shaperLowpass);
        }
        else
        {
            if (driveGain != 1.0)
                value = std::tanh (driveGain * value);
            if (stateVariable)
            {
                value = sv[0].process (response, value, channel.sv[0]);
                if (cascade)
                    value = sv[1].process (response, value, channel.sv[1]);
            }
            else
            {
                value = biquad[0].process (value, channel.biquad[0]);
                if (cascade)
                    value = biquad[1].process (value, channel.biquad[1]);
            }
            value *= responseGain;
        }
        if (toneEnabled && tonePost)
            value = tone (value, channel);
        for (std::size_t correction = 0; correction < correctionCount; ++correction)
            value = corrections[correction].process (
                value, channel.correction[correction]);
        constexpr double limit = 4.0;
        if (startupFrames > startupFadeFrames)
            return 0.0F;
        const double cleaned = std::clamp (clean (value), -limit, limit);
        if (startupFrames == 0)
            return static_cast<float> (cleaned);
        // The filter history runs during the silence. Fade in the output so the
        // first sound after the silence does not start with a step.
        const auto faded = static_cast<double> (startupFadeFrames + 1 - startupFrames);
        return static_cast<float> (cleaned * faded / static_cast<double> (startupFadeFrames));
    }

    void advance() noexcept
    {
        if (startupFrames != 0)
            --startupFrames;
        if (delay.empty())
            return;
        if (validFrames <= delayFrames)
            ++validFrames;
        if (++write == delay.size())
            write = 0;
    }

    void applyStereo (float& left, float& right) const noexcept
    {
        const double mid = 0.5 * (static_cast<double> (left) + right);
        const double side = 0.5 * (static_cast<double> (left) - right);
        left = static_cast<float> (mid * midGain + side * sideGain);
        right = static_cast<float> (mid * midGain - side * sideGain);
    }

private:
    struct Channel
    {
        std::array<Biquad::History, 2> biquad;
        std::array<StateVariable::History, 2> sv;
        Biquad::History toneHighpass, toneLowpass, shaperHighpass, shaperLowpass;
        std::array<Biquad::History, 11> correction {};
    };

    void tune (int note) noexcept
    {
        tunedNote = note;
        auto frequency = cutoff;
        if (cutoffOffset != 0.0)
            frequency *= std::clamp (baseCutoff * std::pow (750.0, cutoffOffset), 20.0, 15000.0) / baseCutoff;
        const double w = angle (frequency * std::exp2 (keytracking * (note - 60) / 12.0), sampleRate);
        if (stateVariable)
            sv = {StateVariable (w, q), StateVariable (w, secondQ)};
        else
            biquad = {Biquad (response, w, q), Biquad (response, w, secondQ)};
    }

    double shape (double input) const noexcept
    {
        return type == FilterType::Saturation ? std::tanh (input) : fold (input);
    }

    double tone (double input, Channel& channel) const noexcept
    {
        return toneLowpass.process (toneHighpass.process (input, channel.toneHighpass), channel.toneLowpass);
    }

    FilterType type;
    bool toneEnabled, tonePost;
    double sampleRate, cutoff = 0.0, q = butterworth, secondQ = butterworth, keytracking = 0.0;
    double baseCutoff = 0.0, cutoffOffset = 0.0;
    double responseGain = 1.0;
    double midGain = 1.0, sideGain = 1.0;
    int tunedNote = 60;
    Response response = Response::Lowpass;
    bool stateVariable = false, cascade = false;
    double driveGain = 1.0, bias = 0.0, biasOutput = 0.0, level = 1.0;
    double delayFraction = 0.0, combWet = 0.0, feedback = 0.0;
    std::size_t delayFrames = 0, write = 0, validFrames = 0;
    std::size_t startupFrames = 0;
    std::vector<std::array<double, 2>> delay;
    std::array<Channel, 2> channels {};
    std::array<Biquad, 2> biquad;
    std::array<StateVariable, 2> sv;
    std::array<Biquad, 11> corrections;
    std::size_t correctionCount = 0;
    Biquad toneHighpass, toneLowpass, shaperHighpass, shaperLowpass;
};

FilterProcessor::FilterProcessor (const FilterConfig& config, double sampleRate)
{
    if (! std::isfinite (sampleRate) || sampleRate < 1.0 || sampleRate > 384000.0)
        sampleRate = 48000.0;
    if (config.enabled && config.type >= FilterType::LP12 && config.type <= FilterType::Wavefolder)
        state = std::make_unique<State> (config, sampleRate);
}

FilterProcessor::~FilterProcessor() = default;

void FilterProcessor::reset() noexcept
{
    if (state)
        state->reset (60, false);
}

void FilterProcessor::startNote (int note) noexcept
{
    if (state)
        state->reset (std::clamp (note, 0, 127), true);
}

void FilterProcessor::modulateCutoff (float offset) noexcept
{
    if (state)
        state->modulateCutoff (offset);
}

void FilterProcessor::continueFrom (const FilterProcessor& previous, int note) noexcept
{
    if (! state)
        return;
    if (previous.state)
        state->continueFrom (*previous.state, std::clamp (note, 0, 127));
    else
        state->reset (std::clamp (note, 0, 127), true);
}

void FilterProcessor::processBlock (float* left, float* right, std::size_t frames) noexcept
{
    if (! state)
        return;
    for (std::size_t i = 0; i < frames; ++i)
    {
        left[i] = state->process (left[i], 0);
        right[i] = state->process (right[i], 1);
        state->applyStereo (left[i], right[i]);
        state->advance();
    }
}
} // namespace solstice::synth
