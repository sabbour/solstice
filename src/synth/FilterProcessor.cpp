#include "FilterProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace solstice::synth
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double butterworth = 0.70710678118654752;

enum class Response { Lowpass, Bandpass, Highpass, Notch };

double bounded (double value, double low, double high, double fallback) noexcept
{
    return std::isfinite (value) ? std::clamp (value, low, high) : fallback;
}

double clean (double value) noexcept
{
    return std::abs (value) >= 1.0e-30 && std::isfinite (value) ? value : 0.0;
}

double angle (double cutoffHz, double rate) noexcept
{
    return 2.0 * pi * std::min (cutoffHz / rate, 0.45);
}

struct Biquad
{
    struct History { double z1 = 0.0, z2 = 0.0; };

    Biquad() = default;
    Biquad (Response response, double w, double q) noexcept
    {
        const double c = std::cos (w);
        const double alpha = std::sin (w) / (2.0 * q);
        const double scale = 1.0 / (1.0 + alpha);
        a1 = -2.0 * c * scale;
        a2 = (1.0 - alpha) * scale;
        switch (response)
        {
            case Response::Lowpass:  b0 = (1.0 - c) * 0.5 * scale; b1 = 2.0 * b0; b2 = b0; break;
            case Response::Bandpass: b0 = alpha * scale; b1 = 0.0; b2 = -b0; break;
            case Response::Highpass: b0 = (1.0 + c) * 0.5 * scale; b1 = -2.0 * b0; b2 = b0; break;
            case Response::Notch:    b0 = scale; b1 = a1; b2 = b0; break;
        }
    }

    double process (double input, History& history) const noexcept
    {
        const double output = b0 * input + history.z1;
        history.z1 = clean (b1 * input - a1 * output + history.z2);
        history.z2 = clean (b2 * input - a2 * output);
        return output;
    }

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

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
} // namespace

struct FilterProcessor::State
{
    State (const FilterConfig& config, double rate)
        : type (config.type), toneEnabled (config.toneEnabled), tonePost (config.tonePost)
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
            bias = 0.75 * bounded (config.waveshaperBias, 0.0, 1.0, 0.0);
            level = bounded (config.waveshaperLevel, 0.0, 1.0, 1.0);
            biasOutput = shape (bias);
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
            const double q = butterworth + bounded (config.resonance, 0.0, 1.0, 0.1) * (4.0 - butterworth);
            const double w = angle (bounded (config.cutoffHz, 20.0, 15000.0, 1000.0), rate);
            if (stateVariable)
                sv = {StateVariable (w, q), StateVariable (w, butterworth)};
            else
                biquad = {Biquad (response, w, q), Biquad (response, w, butterworth)};
        }
        if (toneEnabled)
        {
            toneHighpass = Biquad (Response::Highpass,
                angle (bounded (config.toneHighpassHz, 10.0, 15000.0, 10.0), rate), butterworth);
            toneLowpass = Biquad (Response::Lowpass,
                angle (bounded (config.toneLowpassHz, 10.0, 15000.0, 15000.0), rate), butterworth);
        }
    }

    void reset() noexcept
    {
        channels = {};
        std::fill (delay.begin(), delay.end(), std::array<double, 2> {});
        write = 0;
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
            const double past = delay[tap][index];
            const double delayed = past + delayFraction * (delay[older][index] - past);
            delay[write][index] = clean (value + feedback * delayed);
            value = (1.0 - combWet) * value + combWet * delayed;
        }
        else if (type == FilterType::Saturation || type == FilterType::Wavefolder)
            value = level * (shape (driveGain * value + bias) - biasOutput);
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
        }
        if (toneEnabled && tonePost)
            value = tone (value, channel);
        constexpr double limit = std::numeric_limits<float>::max();
        return static_cast<float> (std::clamp (clean (value), -limit, limit));
    }

    void advance() noexcept
    {
        if (! delay.empty() && ++write == delay.size())
            write = 0;
    }

private:
    struct Channel
    {
        std::array<Biquad::History, 2> biquad;
        std::array<StateVariable::History, 2> sv;
        Biquad::History toneHighpass, toneLowpass;
    };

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
    Response response = Response::Lowpass;
    bool stateVariable = false, cascade = false;
    double driveGain = 1.0, bias = 0.0, biasOutput = 0.0, level = 1.0;
    double delayFraction = 0.0, combWet = 0.0, feedback = 0.0;
    std::size_t delayFrames = 0, write = 0;
    std::vector<std::array<double, 2>> delay;
    std::array<Channel, 2> channels {};
    std::array<Biquad, 2> biquad;
    std::array<StateVariable, 2> sv;
    Biquad toneHighpass, toneLowpass;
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
        state->reset();
}

void FilterProcessor::processBlock (float* left, float* right, std::size_t frames) noexcept
{
    if (! state)
        return;
    for (std::size_t i = 0; i < frames; ++i)
    {
        left[i] = state->process (left[i], 0);
        right[i] = state->process (right[i], 1);
        state->advance();
    }
}
} // namespace solstice::synth
