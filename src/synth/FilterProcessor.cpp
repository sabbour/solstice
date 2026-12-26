#include "FilterProcessor.h"
#include "Biquad.h"
#include "Modulation.h"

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
// Below this offset, the cutoff changes by less than 0.33 percent.
constexpr double controlEpsilon = 1.0 / 2048.0;

using detail::Biquad;
using Response = detail::BiquadResponse;

double bounded (double value, double low, double high, double fallback) noexcept
{
    return detail::isFinite (value) ? std::clamp (value, low, high) : fallback;
}

double clean (double value) noexcept
{
    return detail::cleanSample (value);
}

double angle (double cutoffHz, double rate) noexcept
{
    return detail::frequencyAngle (cutoffHz, rate);
}

struct Ladder
{
    using History = std::array<double, 4>;

    void tune (double w) noexcept
    {
        const double g = std::tan (0.5 * w);
        pole = g / (1.0 + g);
        const double square = pole * pole;
        scale = 1.0 / (1.0 + feedback * square * square);
        // Equator2 passes HP12 and HP24 at 1.1 far above a low cutoff, for any Resonance.
        // The pass band falls as the cutoff rises. These fits of Equator2 sweeps from 10 Hz to
        // 10.4 kHz stay within 0.3 dB for HP12 and 0.5 dB for HP24.
        highGain12 = 1.1 / (1.0 + 1.308 * g);
        highGain24 = 1.1 * std::pow (1.0 + 0.668 * g, -3.73);
    }

    double process (FilterType type, double input, History& history) const noexcept
    {
        // All four poles feed back, even when the output uses only two poles.
        const double tail = history[3] + pole * (history[2] + pole * (history[1] + pole * history[0]));
        const double drive = (input - feedback * (1.0 - pole) * tail) * scale;
        const auto stage = [this] (double value, double& state)
        {
            const double delta = pole * (value - state);
            const double low = state + delta;
            state = clean (low + delta);
            return low;
        };
        const double first = stage (drive, history[0]);
        const double second = stage (first, history[1]);
        const double third = stage (second, history[2]);
        const double fourth = stage (third, history[3]);
        // Each high-pass pole is 1 minus its low-pass response.
        if (type == FilterType::HP12)
            return highGain12 * (drive - 2.0 * first + second);
        if (type == FilterType::HP24)
            return highGain24 * (drive - 4.0 * (first + third) + 6.0 * second + fourth);
        return type == FilterType::LP12 ? second : fourth;
    }

    double pole = 0.0, feedback = 0.0, scale = 1.0, highGain12 = 1.1, highGain24 = 1.1;
};

struct StateVariable
{
    struct History { double band = 0.0, low = 0.0; };

    StateVariable() = default;
    StateVariable (double w, double q, bool cascade) noexcept
    {
        const double g = std::tan (0.5 * w);
        midpoint = cascade;
        feedthrough = cascade ? 0.0 : g * g / (1.0 + g * g);
        damping = 1.0 / q;
        // The Equator2 single-stage high-pass output rises with the cutoff and the damping.
        highGain = cascade ? 1.0 : 1.0 + g * damping;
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
        const double high = input - damping * band - low;
        // A single stage reads the band integrator at the end of the sample.
        // Cascaded stages use the midpoint and have no high-frequency feedthrough.
        if (response == Response::Lowpass)
            return low - feedthrough * high;
        if (response == Response::Bandpass)
            return damping * (midpoint ? band : history.band);
        return highGain * high;
    }

    double damping = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
    double feedthrough = 0.0, highGain = 1.0;
    bool midpoint = false;
};

double fold (double input) noexcept
{
    const double phase = std::fmod (input + 1.0, 4.0);
    return 1.0 - std::abs ((phase < 0.0 ? phase + 4.0 : phase) - 2.0);
}

double ladderDrive (double drive) noexcept
{
    // Small-signal gain of the LP12, LP24, HP12 and HP24 Drive stage. Equator2 uses one
    // stage for all four types. The points from 0.5 come from sine sweeps through LP24.
    constexpr std::array positions {0.0, 0.1, 0.2, 0.3, 0.5, 0.75, 0.9, 1.0};
    constexpr std::array gains {1.0, 0.995, 1.15, 1.47, 2.75, 6.23, 9.94, 13.28};
    for (std::size_t i = 1; i < positions.size(); ++i)
        if (drive <= positions[i])
        {
            const auto fraction = (drive - positions[i - 1]) / (positions[i] - positions[i - 1]);
            return gains[i - 1] + fraction * (gains[i] - gains[i - 1]);
        }
    return gains.back();
}

// The Drive stage is a cubic soft clip. Its output stops at 2/3 of driveClip.
double ladderClip (double input) noexcept
{
    constexpr double driveClip = 0.659;
    const double z = std::clamp (input / driveClip, -1.0, 1.0);
    return driveClip * (z - z * z * z / 3.0);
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
            additiveComb = config.additiveComb;
            const double seconds = additiveComb
                ? bounded (config.combDelaySeconds, 0.0002, 0.02, 0.0101)
                : bounded (config.combDelaySeconds, 0.0005, 0.05, 0.005);
            delay.resize (static_cast<std::size_t> (std::ceil (rate * (additiveComb ? 0.02 : 0.05))) + 2);
            baseCombDelay = additiveComb ? (seconds - 0.0002) / 0.0198
                                         : std::log (seconds / 0.0005) / std::log (100.0);
            setCombDelay (seconds);
            baseCombMix = bounded (config.combMix, -1.0, 1.0, 0.0);
            combMix = baseCombMix;
            baseCombFeedback = bounded (
                config.combFeedback, -0.99, 0.99, 0.0);
            feedback = baseCombFeedback;
        }
        else if (type == FilterType::Saturation || type == FilterType::Wavefolder)
        {
            baseWaveBias = bounded (
                config.waveshaperBias, 0.0, 1.0, 0.0);
            baseWaveLevel = bounded (
                config.waveshaperLevel, 0.0, 1.0, 1.0);
            normalizedWaveLevel = config.normalizedWaveshaperLevel;
            bias = 0.75 * baseWaveBias;
            level = baseWaveLevel;
            if (type == FilterType::Saturation)
                level *= 1.40;
            biasOutput = shape (bias);
            shaperHighpass = Biquad (Response::Highpass, angle (25.0, rate), butterworth);
            shaperLowpass = Biquad (Response::Lowpass, angle (0.22 * rate, rate), butterworth);
        }
        else
        {
            switch (type)
            {
                case FilterType::SvHP12: case FilterType::SvHP24: response = Response::Highpass; break;
                case FilterType::BP:
                case FilterType::SvBP12: case FilterType::SvBP24: response = Response::Bandpass; break;
                case FilterType::Notch: response = Response::Notch; break;
                default: break;
            }
            cascade = type >= FilterType::SvLP24 && type <= FilterType::SvHP24;
            stateVariable = type >= FilterType::SvLP12 && type <= FilterType::SvHP24;
            baseResonance = bounded (config.resonance, 0.0, 1.0, 0.1);
            updateResonance (baseResonance);
            cutoff = bounded (config.cutoffHz, 20.0, 15000.0, 1000.0);
            keytracking = bounded (config.keytracking, -1.0, 1.0, 0.0);
            keytrackingShift = std::clamp (config.keytrackingShift, -47, 47);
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
            tunedResonanceOffset = 0.0;
            if (tunedResonance)
                updateResonance (baseResonance);
            tune (note);
        }
    }

    void moveNote (int note) noexcept
    {
        if (cutoff != 0.0 && keytracking != 0.0 && note != tunedNote)
            tune (note);
    }

    void modulateCutoff (float offset) noexcept
    {
        if (cutoff == 0.0 || offset == cutoffOffset)
            return;
        cutoffOffset = bounded (offset, -1.0, 1.0, 0.0);
        if (std::abs (cutoffOffset - tunedCutoffOffset) >= controlEpsilon
            || cutoffOffset == 0.0)
            tune (tunedNote);
    }

    std::optional<float> cutoffPosition() const noexcept
    {
        if (cutoff == 0.0)
            return std::nullopt;
        const auto base = std::log (cutoff / 20.0) / std::log (750.0);
        return static_cast<float> (std::clamp (base + tunedCutoffOffset, 0.0, 1.0));
    }

    void modulateResonance (float offset) noexcept
    {
        if (cutoff == 0.0 || offset == resonanceOffset)
            return;
        resonanceOffset = bounded (offset, -1.0, 1.0, 0.0);
        if (std::abs (resonanceOffset - tunedResonanceOffset) < controlEpsilon
            && resonanceOffset != 0.0)
            return;
        tunedResonanceOffset = resonanceOffset;
        updateResonance (std::clamp (
            baseResonance + resonanceOffset, 0.0, 1.0));
        tune (tunedNote);
    }

    std::optional<float> resonancePosition() const noexcept
    {
        if (cutoff == 0.0)
            return std::nullopt;
        return static_cast<float> (appliedResonance);
    }

    void modulateDrive (float offset) noexcept
    {
        if (offset == driveOffset)
            return;
        driveOffset = bounded (offset, -1.0, 1.0, 0.0);
        updateDrive (std::clamp (
            baseDrive + driveOffset, 0.0, 1.0));
    }

    std::optional<float> drivePosition() const noexcept
    {
        if (type == FilterType::Comb)
            return std::nullopt;
        return static_cast<float> (appliedDrive);
    }

    void modulateToneHighpass (float offset) noexcept
    {
        if (! toneEnabled || offset == toneHighpassOffset)
            return;
        toneHighpassOffset = bounded (offset, -1.0, 1.0, 0.0);
        if (std::abs (toneHighpassOffset - tunedToneHighpassOffset) < controlEpsilon
            && toneHighpassOffset != 0.0)
            return;
        tunedToneHighpassOffset = toneHighpassOffset;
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
        if (std::abs (toneLowpassOffset - tunedToneLowpassOffset) < controlEpsilon
            && toneLowpassOffset != 0.0)
            return;
        tunedToneLowpassOffset = toneLowpassOffset;
        toneLowpass = Biquad (
            Response::Lowpass,
            angle (toneFrequency (std::clamp (
                baseToneLowpass + toneLowpassOffset, 0.0, 1.0)),
                sampleRate),
            butterworth);
    }

    void setCombDelay (double seconds) noexcept
    {
        const double samples = additiveComb ? 1.0 + sampleRate * seconds
                                            : std::max (1.0, sampleRate * seconds);
        delayFrames = static_cast<std::size_t> (samples);
        delayFraction = samples - static_cast<double> (delayFrames);
        if (additiveComb)
            combAllpass = (1.0 - delayFraction) / (1.0 + delayFraction);
    }

    void modulateCombDelay (float offset) noexcept
    {
        if (type != FilterType::Comb || offset == combDelayOffset)
            return;
        combDelayOffset = bounded (offset, -1.0, 1.0, 0.0);
        const auto value = std::clamp (baseCombDelay + combDelayOffset, 0.0, 1.0);
        setCombDelay (additiveComb ? 0.0002 + 0.0198 * value : 0.0005 * std::pow (100.0, value));
        if (! additiveComb)
            validFrames = std::min (validFrames, delayFrames);
    }

    void modulateCombMix (float offset) noexcept
    {
        if (type != FilterType::Comb || offset == combMixOffset)
            return;
        combMixOffset = bounded (offset, -1.0, 1.0, 0.0);
        combMix = std::clamp (baseCombMix + combMixOffset, -1.0, 1.0);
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
        const auto adjusted = std::clamp (
            (normalizedWaveLevel ? *normalizedWaveLevel : baseWaveLevel) + waveLevelOffset, 0.0, 1.0);
        level = (normalizedWaveLevel ? mixerGain (static_cast<float> (adjusted)) : adjusted)
            * (type == FilterType::Saturation ? 1.40 : 1.0);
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
            const double past = validFrames >= delayFrames ? delay[tap][index] : 0.0;
            if (additiveComb)
            {
                double delayed = past;
                if (delayFraction == 0.0)
                    channel.combPrevious = 0.0; // A unity allpass would alternate the old state forever.
                else
                {
                    delayed = combAllpass * past + channel.combPrevious;
                    channel.combPrevious = past - combAllpass * delayed;
                }
                delay[write][index] = clean (value + feedback * delayed);
                value += combMix * delayed;
            }
            else
            {
                const auto older = tap == 0 ? delay.size() - 1 : tap - 1;
                const double earlier = validFrames > delayFrames ? delay[older][index] : 0.0;
                const double delayed = past + delayFraction * (earlier - past);
                delay[write][index] = clean (value + feedback * delayed);
                const double combWet = 0.5 + 0.5 * combMix;
                value = combOutputGain * ((1.0 - combWet) * value + combWet * delayed);
            }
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
                value = ladderClip (driveGain * value);
            if (ladder.feedback != 0.0)
                value = ladder.process (type, value, channel.ladder);
            else if (stateVariable)
            {
                value = sv.process (response, value, channel.sv[0]);
                if (cascade)
                    value = sv.process (response, value, channel.sv[1]);
            }
            else
                value = biquad.process (value, channel.biquad);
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
        if (additiveComb ? validFrames < delay.size() : validFrames <= delayFrames)
            ++validFrames;
        if (++write == delay.size())
            write = 0;
    }

private:
    struct Channel
    {
        Biquad::History biquad;
        std::array<StateVariable::History, 2> sv;
        Ladder::History ladder {};
        double combPrevious = 0.0;
        Biquad::History toneHighpass, toneLowpass, shaperHighpass, shaperLowpass;
    };

    void tune (int note) noexcept
    {
        tunedNote = note;
        tunedCutoffOffset = cutoffOffset;
        auto frequency = cutoff;
        if (cutoffOffset != 0.0)
            frequency = std::clamp (cutoff * std::pow (750.0, cutoffOffset), 20.0, 15000.0);
        const double w = angle (frequency
            * std::exp2 (keytracking * (note + keytrackingShift - 60) / 12.0), sampleRate);
        if (ladder.feedback != 0.0)
            ladder.tune (w);
        else if (stateVariable)
            sv = StateVariable (w, q, cascade);
        else
            biquad = Biquad (response, w, q);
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
        appliedResonance = resonance;
        responseGain = 1.0;
        ladder.feedback = 0.0;
        if (type == FilterType::Notch)
            q = 0.28 * (butterworth + resonance * (4.0 - butterworth))
                / (butterworth + 0.1 * (4.0 - butterworth));
        else if (stateVariable && ! cascade)
        {
            // Equator2 sweeps of SV LP12, BP12 and HP12 give one damping 1/Q that falls
            // linearly with Resonance, from Q 0.49 at 0 to Q 10.3 at 1.
            q = 1.0 / (2.034 - 1.937 * std::clamp (resonance, 0.0, 1.0));
            if (response == Response::Bandpass)
                responseGain = 2.049 * q;
        }
        else if (stateVariable || type == FilterType::BP)
        {
            // The band output grows with resonance. A unity-peak bandpass loses this gain.
            const double scale = std::exp2 ((cascade ? 0.9 : 2.125) * (resonance - 0.1));
            const double nominalQ = cascade ? 0.726 : type == FilterType::BP ? 0.53
                : type == FilterType::SvHP12 ? 0.524 : type == FilterType::SvBP12 ? 0.515 : 0.5;
            q = nominalQ * scale;
            if (response == Response::Bandpass)
                responseGain = cascade ? 0.759 * scale * scale : 1.055 * scale;
            else if (type == FilterType::SvHP12)
                responseGain = 1.0 + 0.2 * (resonance - 0.1);
        }
        else
        {
            // The feedback stays below the four-pole oscillation threshold of 4.
            const auto amount = 0.1 + 0.9 * resonance;
            ladder.feedback = 3.96 * amount;
            responseGain = type == FilterType::HP12 || type == FilterType::HP24 ? 1.0
                : 1.1 * (1.0 + 2.0 * amount);
        }
    }

    void updateDrive (double drive) noexcept
    {
        appliedDrive = drive;
        if (type == FilterType::Saturation)
            driveGain = 1.0 + 15.0 * drive;
        else if (type == FilterType::Wavefolder)
            driveGain = std::pow (10.0, 2.0 * drive);
        else if (type == FilterType::HP24 || type == FilterType::LP24
                 || type == FilterType::LP12 || type == FilterType::HP12)
            driveGain = ladderDrive (drive);
        else
            // Equator2 Drive has no effect on band-pass, notch, comb or state-variable filters.
            driveGain = 1.0;
    }

    FilterType type;
    bool toneEnabled, tonePost;
    double sampleRate, cutoff = 0.0, q = butterworth, keytracking = 0.0;
    int keytrackingShift = 0;
    double baseResonance = 0.1, resonanceOffset = 0.0;
    double baseDrive = 0.0, driveOffset = 0.0;
    double appliedResonance = 0.1, appliedDrive = 0.0;
    double baseToneHighpass = 0.0, baseToneLowpass = 1.0;
    double toneHighpassOffset = 0.0, toneLowpassOffset = 0.0;
    double baseCombDelay = 0.5, combDelayOffset = 0.0;
    double baseCombMix = 0.0, combMixOffset = 0.0;
    double baseCombFeedback = 0.0, combFeedbackOffset = 0.0;
    double baseWaveBias = 0.0, waveBiasOffset = 0.0;
    double baseWaveLevel = 1.0, waveLevelOffset = 0.0;
    std::optional<double> normalizedWaveLevel;
    double cutoffOffset = 0.0;
    double tunedCutoffOffset = 0.0, tunedResonanceOffset = 0.0;
    double tunedToneHighpassOffset = 0.0, tunedToneLowpassOffset = 0.0;
    double responseGain = 1.0;
    int tunedNote = 60;
    Response response = Response::Lowpass;
    bool stateVariable = false, cascade = false;
    double driveGain = 1.0, bias = 0.0, biasOutput = 0.0, level = 1.0;
    bool additiveComb = false;
    double delayFraction = 0.0, combAllpass = 0.0, combMix = 0.0, feedback = 0.0;
    std::size_t delayFrames = 0, write = 0, validFrames = 0;
    std::size_t startupFrames = 0;
    std::vector<std::array<double, 2>> delay;
    std::array<Channel, 2> channels {};
    Biquad biquad;
    StateVariable sv;
    Ladder ladder;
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

std::optional<float> FilterProcessor::cutoffPosition() const noexcept
{
    return state ? state->cutoffPosition() : std::nullopt;
}

void FilterProcessor::modulateResonance (float offset) noexcept
{
    if (state)
        state->modulateResonance (offset);
}

std::optional<float> FilterProcessor::resonancePosition() const noexcept
{
    return state ? state->resonancePosition() : std::nullopt;
}

void FilterProcessor::modulateDrive (float offset) noexcept
{
    if (state)
        state->modulateDrive (offset);
}

std::optional<float> FilterProcessor::drivePosition() const noexcept
{
    return state ? state->drivePosition() : std::nullopt;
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

void FilterProcessor::moveNote (int note) noexcept
{
    if (state)
        state->moveNote (std::clamp (note, 0, 127));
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
