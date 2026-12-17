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
    constexpr std::array<double, 13> nominalQ {
        0.88, 0.595, 0.53, 0.28, 0.585, 0.68, 1.0,
        0.50, 0.505, 0.524, 0.68, 0.68, 0.68
    };
    const auto nominal = nominalQ[static_cast<std::size_t> (type)];
    return nominal * (butterworth + resonance * (4.0 - butterworth))
        / (butterworth + 0.1 * (4.0 - butterworth));
}

struct LowpassLadder
{
    using History = std::array<double, 4>;

    void tune (double w) noexcept
    {
        const double g = std::tan (0.5 * w);
        pole = g / (1.0 + g);
        const double square = pole * pole;
        scale = 1.0 / (1.0 + feedback * square * square);
    }

    double process (double input, History& history) const noexcept
    {
        // Solve feedback from all four poles before updating them. LP12 takes the second output.
        const double tail = history[3] + pole * (history[2] + pole * (history[1] + pole * history[0]));
        double value = (input - feedback * (1.0 - pole) * tail) * scale;
        double output = 0.0;
        for (std::size_t i = 0; i < history.size(); ++i)
        {
            const double delta = pole * (value - history[i]);
            value = history[i] + delta;
            history[i] = clean (value + delta);
            if (i == 1)
                output = value;
        }
        return output;
    }

    double pole = 0.0, feedback = 0.0, scale = 1.0;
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
        : type (config.type), toneEnabled (config.toneEnabled), tonePost (config.tonePost),
          sampleRate (rate)
    {
        baseDrive = bounded (config.drive, 0.0, 1.0, 0.0);
        updateDrive (baseDrive);
        if (type == FilterType::Comb)
        {
            const double samples = std::max (1.0, rate * bounded (config.combDelaySeconds, 0.0005, 0.05, 0.005));
            delayFrames = static_cast<std::size_t> (samples);
            delayFraction = samples - static_cast<double> (delayFrames);
            delay.resize (static_cast<std::size_t> (std::ceil (rate * 0.05)) + 2);
            baseCombDelay = std::clamp (
                std::log (bounded (
                    config.combDelaySeconds, 0.0005, 0.05, 0.005) / 0.0005)
                    / std::log (100.0),
                0.0, 1.0);
            baseCombMix = bounded (config.combMix, -1.0, 1.0, 0.0);
            combWet = 0.5 + 0.5 * baseCombMix;
            baseCombFeedback = bounded (
                config.combFeedback, -0.99, 0.99, 0.0);
            feedback = baseCombFeedback;
        }
        else if (type == FilterType::Saturation || type == FilterType::Wavefolder)
        {
            driveGain = 1.0 + 15.0 * baseDrive;
            baseWaveBias = bounded (
                config.waveshaperBias, 0.0, 1.0, 0.0);
            baseWaveLevel = bounded (
                config.waveshaperLevel, 0.0, 1.0, 1.0);
            bias = 0.75 * baseWaveBias;
            level = baseWaveLevel
                * (type == FilterType::Saturation ? 1.40 : 1.29);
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
            baseResonance = bounded (config.resonance, 0.0, 1.0, 0.1);
            secondQ = stateVariable ? 0.775 : type == FilterType::HP24 ? 0.42 : 0.782;
            updateResonance (baseResonance);
            cutoff = bounded (config.cutoffHz, 20.0, 15000.0, 1000.0);
            keytracking = bounded (config.keytracking, -1.0, 1.0, 0.0);
            tune (60);
        }
        if (toneEnabled)
        {
            baseToneHighpass = std::clamp (
                std::log (bounded (
                    config.toneHighpassHz, 10.0, 15000.0, 10.0) / 10.0)
                    / std::log (1500.0),
                0.0, 1.0);
            baseToneLowpass = std::clamp (
                std::log (bounded (
                    config.toneLowpassHz, 10.0, 15000.0, 15000.0) / 10.0)
                    / std::log (1500.0),
                0.0, 1.0);
            toneHighpass = Biquad (Response::Highpass,
                angle (toneFrequency (baseToneHighpass), rate), butterworth);
            toneLowpass = Biquad (Response::Lowpass,
                angle (toneFrequency (baseToneLowpass), rate), butterworth);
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
        const bool tunedResonance = resonanceOffset != 0.0;
        if (cutoffOffset != 0.0 || tunedResonance
            || (keytracking != 0.0 && note != tunedNote))
        {
            cutoffOffset = 0.0;
            resonanceOffset = 0.0;
            if (tunedResonance)
                updateResonance (baseResonance);
            tune (note);
        }
    }

    void modulateCutoff (float offset) noexcept
    {
        if (cutoff == 0.0 || offset == cutoffOffset)
            return;
        cutoffOffset = bounded (offset, -1.0, 1.0, 0.0);
        tune (tunedNote);
    }

    void modulateResonance (float offset) noexcept
    {
        if (cutoff == 0.0 || offset == resonanceOffset)
            return;
        resonanceOffset = bounded (offset, -1.0, 1.0, 0.0);
        updateResonance (std::clamp (
            baseResonance + resonanceOffset, 0.0, 1.0));
        tune (tunedNote);
    }

    void modulateDrive (float offset) noexcept
    {
        if (offset == driveOffset)
            return;
        driveOffset = bounded (offset, -1.0, 1.0, 0.0);
        updateDrive (std::clamp (
            baseDrive + driveOffset, 0.0, 1.0));
    }

    void modulateToneHighpass (float offset) noexcept
    {
        if (! toneEnabled || offset == toneHighpassOffset)
            return;
        toneHighpassOffset = bounded (offset, -1.0, 1.0, 0.0);
        toneHighpass = Biquad (
            Response::Highpass,
            angle (toneFrequency (std::clamp (
                baseToneHighpass + toneHighpassOffset, 0.0, 1.0)),
                sampleRate),
            butterworth);
    }

    void modulateToneLowpass (float offset) noexcept
    {
        if (! toneEnabled || offset == toneLowpassOffset)
            return;
        toneLowpassOffset = bounded (offset, -1.0, 1.0, 0.0);
        toneLowpass = Biquad (
            Response::Lowpass,
            angle (toneFrequency (std::clamp (
                baseToneLowpass + toneLowpassOffset, 0.0, 1.0)),
                sampleRate),
            butterworth);
    }

    void modulateCombDelay (float offset) noexcept
    {
        if (type != FilterType::Comb || offset == combDelayOffset)
            return;
        combDelayOffset = bounded (offset, -1.0, 1.0, 0.0);
        const auto seconds = 0.0005 * std::pow (
            100.0, std::clamp (
                baseCombDelay + combDelayOffset, 0.0, 1.0));
        const auto samples = std::max (1.0, sampleRate * seconds);
        delayFrames = static_cast<std::size_t> (samples);
        delayFraction = samples - static_cast<double> (delayFrames);
        validFrames = std::min (validFrames, delayFrames);
    }

    void modulateCombMix (float offset) noexcept
    {
        if (type != FilterType::Comb || offset == combMixOffset)
            return;
        combMixOffset = bounded (offset, -1.0, 1.0, 0.0);
        combWet = 0.5 + 0.5 * std::clamp (
            baseCombMix + combMixOffset, -1.0, 1.0);
    }

    void modulateCombFeedback (float offset) noexcept
    {
        if (type != FilterType::Comb || offset == combFeedbackOffset)
            return;
        combFeedbackOffset = bounded (offset, -1.0, 1.0, 0.0);
        feedback = std::clamp (
            baseCombFeedback + combFeedbackOffset, -0.99, 0.99);
    }

    void modulateWaveshaperBias (float offset) noexcept
    {
        if (offset == waveBiasOffset)
            return;
        waveBiasOffset = bounded (offset, -1.0, 1.0, 0.0);
        bias = 0.75 * std::clamp (
            baseWaveBias + waveBiasOffset, 0.0, 1.0);
        biasOutput = shape (bias);
    }

    void modulateWaveshaperLevel (float offset) noexcept
    {
        if (offset == waveLevelOffset)
            return;
        waveLevelOffset = bounded (offset, -1.0, 1.0, 0.0);
        level = std::clamp (
            baseWaveLevel + waveLevelOffset, 0.0, 1.0)
            * (type == FilterType::Saturation ? 1.40 : 1.29);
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
            if (type == FilterType::LP12)
                value = ladder.process (value, channel.ladder);
            else if (stateVariable)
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

private:
    struct Channel
    {
        std::array<Biquad::History, 2> biquad;
        std::array<StateVariable::History, 2> sv;
        LowpassLadder::History ladder {};
        Biquad::History toneHighpass, toneLowpass, shaperHighpass, shaperLowpass;
    };

    void tune (int note) noexcept
    {
        tunedNote = note;
        auto frequency = cutoff;
        if (cutoffOffset != 0.0)
            frequency = std::clamp (cutoff * std::pow (750.0, cutoffOffset), 20.0, 15000.0);
        const double w = angle (frequency * std::exp2 (keytracking * (note - 60) / 12.0), sampleRate);
        if (type == FilterType::LP12)
            ladder.tune (w);
        else if (stateVariable)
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

    static double toneFrequency (double value) noexcept
    {
        return 10.0 * std::pow (1500.0, std::clamp (value, 0.0, 1.0));
    }

    void updateResonance (double resonance) noexcept
    {
        q = resonanceQ (type, resonance);
        responseGain = 1.0;
        if (type == FilterType::LP12)
        {
            const auto amount = 0.1 + 0.9 * resonance;
            ladder.feedback = 3.96 * amount;
            responseGain = 1.1 * (1.0 + 2.0 * amount);
        }
        else if (type == FilterType::SvBP24)
            responseGain = 0.759;
        else if (type == FilterType::HP24)
            responseGain = 1.02;
        else if (response == Response::Bandpass || type == FilterType::HP12)
            responseGain = 1.055;
    }

    void updateDrive (double drive) noexcept
    {
        if (type == FilterType::Saturation || type == FilterType::Wavefolder)
            driveGain = 1.0 + 15.0 * drive;
        else
            driveGain = std::exp2 (4.0 * drive);
    }

    FilterType type;
    bool toneEnabled, tonePost;
    double sampleRate, cutoff = 0.0, q = butterworth, secondQ = butterworth, keytracking = 0.0;
    double baseResonance = 0.1, resonanceOffset = 0.0;
    double baseDrive = 0.0, driveOffset = 0.0;
    double baseToneHighpass = 0.0, baseToneLowpass = 1.0;
    double toneHighpassOffset = 0.0, toneLowpassOffset = 0.0;
    double baseCombDelay = 0.5, combDelayOffset = 0.0;
    double baseCombMix = 0.0, combMixOffset = 0.0;
    double baseCombFeedback = 0.0, combFeedbackOffset = 0.0;
    double baseWaveBias = 0.0, waveBiasOffset = 0.0;
    double baseWaveLevel = 1.0, waveLevelOffset = 0.0;
    double cutoffOffset = 0.0;
    double responseGain = 1.0;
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
    LowpassLadder ladder;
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

void FilterProcessor::modulateResonance (float offset) noexcept
{
    if (state)
        state->modulateResonance (offset);
}

void FilterProcessor::modulateDrive (float offset) noexcept
{
    if (state)
        state->modulateDrive (offset);
}

void FilterProcessor::modulateToneHighpass (float offset) noexcept
{
    if (state)
        state->modulateToneHighpass (offset);
}

void FilterProcessor::modulateToneLowpass (float offset) noexcept
{
    if (state)
        state->modulateToneLowpass (offset);
}

void FilterProcessor::modulateCombDelay (float offset) noexcept
{
    if (state)
        state->modulateCombDelay (offset);
}

void FilterProcessor::modulateCombMix (float offset) noexcept
{
    if (state)
        state->modulateCombMix (offset);
}

void FilterProcessor::modulateCombFeedback (float offset) noexcept
{
    if (state)
        state->modulateCombFeedback (offset);
}

void FilterProcessor::modulateWaveshaperBias (float offset) noexcept
{
    if (state)
        state->modulateWaveshaperBias (offset);
}

void FilterProcessor::modulateWaveshaperLevel (float offset) noexcept
{
    if (state)
        state->modulateWaveshaperLevel (offset);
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
        state->advance();
    }
}
} // namespace solstice::synth
