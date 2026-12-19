#pragma once

#include "HostSession.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace differential
{
// Analysis windows are 4096 frames: 85 ms at 48 kHz and 11.7 Hz per FFT bin.
inline constexpr std::size_t analysisFrames = 4096;
inline constexpr std::size_t bandCount = 11;
inline constexpr std::size_t onsetHop = 64;
inline constexpr double silenceFloor = 1.0 / 32768.0;
inline constexpr double levelToleranceDb = 0.05;
inline constexpr double shapeToleranceDb = 0.25;
inline constexpr double shapeFloorRatio = 1.0 / 1024.0; // About -60 dB relative to the feature reference.
inline constexpr double statisticSigmas = 3.0;

struct FrameRange
{
    std::size_t begin, end;
};

// One measured value and its minimum tolerance, in the same unit.
struct Value
{
    double value = 0.0;
    double minimumTolerance = 0.0;
};

// Scalar features of one render. The object owns all values.
struct Features
{
    bool silent = true;
    std::uint64_t fingerprint = 0;
    std::map<std::string, Value> paired;
    std::map<std::string, std::vector<Value>> windows;
    double peak = 0.0;
};

using History = std::map<std::string, double>;

struct MetricResult
{
    std::string name;
    bool statistic = false;
    double equator2 = 0.0, solstice = 0.0;
    double equator2Noise = 0.0, solsticeNoise = 0.0;
    double equator2History = 0.0, solsticeHistory = 0.0;
    double minimumTolerance = 0.0;
    std::size_t equator2Samples = 0, solsticeSamples = 0;

    [[nodiscard]] double difference() const { return std::abs (equator2 - solstice); }
    [[nodiscard]] double tolerance() const
    {
        const auto noise = statistic
            ? statisticSigmas * std::sqrt (equator2Noise * equator2Noise + solsticeNoise * solsticeNoise)
            : equator2Noise + solsticeNoise;
        return noise + equator2History + solsticeHistory + minimumTolerance;
    }
    [[nodiscard]] bool matches() const { return difference() <= tolerance(); }
};

inline double levelDb (double amplitude)
{
    return 20.0 * std::log10 (amplitude);
}

inline Value level (double amplitude, double peak)
{
    return {levelDb (std::max (amplitude, peak * shapeFloorRatio)), levelToleranceDb};
}

inline Value relativeLevel (double amplitude, double reference)
{
    const auto maximum = std::max (amplitude, reference);
    return {maximum == 0.0 ? 0.0
                          : levelDb (std::max (amplitude, maximum * shapeFloorRatio))
                            - levelDb (std::max (reference, maximum * shapeFloorRatio)),
            shapeToleranceDb};
}

inline std::string indexedName (const char* prefix, std::size_t index, const char* suffix)
{
    return prefix + std::string (index < 10 ? "0" : "") + std::to_string (index) + suffix;
}

namespace detail
{
inline void fft (std::vector<std::complex<double>>& data)
{
    const auto size = data.size();
    for (std::size_t i = 1, j = 0; i < size; ++i)
    {
        auto bit = size >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (data[i], data[j]);
    }
    for (std::size_t length = 2; length <= size; length <<= 1)
    {
        const auto angle = -juce::MathConstants<double>::twoPi / static_cast<double> (length);
        const std::complex<double> step (std::cos (angle), std::sin (angle));
        for (std::size_t start = 0; start < size; start += length)
        {
            std::complex<double> twiddle (1.0, 0.0);
            for (std::size_t k = 0; k < length / 2; ++k)
            {
                const auto even = data[start + k];
                const auto odd = data[start + k + length / 2] * twiddle;
                data[start + k] = even + odd;
                data[start + k + length / 2] = even - odd;
                twiddle *= step;
            }
        }
    }
}

// Octave bands over bins [1,2), [2,4), ..., [1024,2049). DC is excluded.
inline std::size_t bandOf (std::size_t bin)
{
    std::size_t band = 0;
    while (band + 1 < bandCount && bin >= (std::size_t {2} << band))
        ++band;
    return band;
}

struct Window
{
    double meanSquare = 0.0, midSquare = 0.0, sideSquare = 0.0;
    std::array<double, bandCount> bands {};
};

// Mean-square power per band, averaged over both channels. A periodic Hann window
// with Parseval scaling makes the band sum equal the window mean square.
template <typename Sample>
Window window (Sample sample, std::size_t start)
{
    static const auto hann = []
    {
        std::array<double, analysisFrames> result {};
        for (std::size_t n = 0; n < analysisFrames; ++n)
            result[n] = 0.5 * (1.0 - std::cos (juce::MathConstants<double>::twoPi
                                               * static_cast<double> (n) / analysisFrames));
        return result;
    }();
    Window result;
    std::vector<std::complex<double>> left (analysisFrames), right (analysisFrames);
    for (std::size_t n = 0; n < analysisFrames; ++n)
    {
        const auto l = sample (start + n, 0), r = sample (start + n, 1);
        result.meanSquare += (l * l + r * r) / 2.0;
        result.midSquare += (l + r) * (l + r) / 4.0;
        result.sideSquare += (l - r) * (l - r) / 4.0;
        left[n] = hann[n] * l;
        right[n] = hann[n] * r;
    }
    result.meanSquare /= analysisFrames;
    result.midSquare /= analysisFrames;
    result.sideSquare /= analysisFrames;
    fft (left);
    fft (right);
    const auto scale = 1.0 / (static_cast<double> (analysisFrames) * analysisFrames * 0.375);
    for (std::size_t bin = 1; bin <= analysisFrames / 2; ++bin)
    {
        const auto weight = bin == analysisFrames / 2 ? 1.0 : 2.0;
        result.bands[bandOf (bin)] += weight * scale
            * (std::norm (left[bin]) + std::norm (right[bin])) / 2.0;
    }
    return result;
}

inline double total (const std::array<double, bandCount>& bands)
{
    double sum = 0.0;
    for (const auto band : bands)
        sum += band;
    return sum;
}
} // namespace detail

// Offline only. Timeline frame 0 is render frame startFrame, which is pre-roll
// plus reported latency. Both engines use the same number of analysis frames. Invalid
// stereo audio or ranges return no result. Allocation errors propagate.
inline std::optional<Features> measure (const solstice::host::RenderResult& render,
                                        std::size_t startFrame, std::size_t frames,
                                        FrameRange soft, FrameRange loud)
{
    const auto& audio = render.interleavedSamples;
    if (! render.ok() || render.channels != 2 || audio.size() % 2 != 0
        || audio.size() / 2 != render.frames || startFrame > render.frames
        || frames == 0 || frames % analysisFrames != 0 || frames > render.frames - startFrame
        || std::any_of (audio.begin(), audio.end(), [] (float v) { return ! std::isfinite (v); }))
        return std::nullopt;
    for (const auto range : {soft, loud})
        if (range.end > frames || range.end <= range.begin
            || range.begin % analysisFrames != 0 || range.end % analysisFrames != 0)
            return std::nullopt;

    const auto sample = [&] (std::size_t frame, int channel)
    {
        return static_cast<double> (audio[2 * (startFrame + frame) + static_cast<std::size_t> (channel)]);
    };
    Features features;
    double peak = 0.0;
    std::uint64_t hash = 1469598103934665603ULL;
    for (auto i = 2 * startFrame; i < 2 * (startFrame + frames); ++i)
    {
        const auto value = audio[i];
        peak = std::max (peak, std::abs (static_cast<double> (value)));
        std::uint32_t bits = 0;
        std::memcpy (&bits, &value, sizeof bits);
        hash = (hash ^ bits) * 1099511628211ULL;
    }
    features.fingerprint = hash;
    features.silent = peak <= silenceFloor;
    features.peak = peak;
    if (features.silent)
        return features;

    std::vector<detail::Window> windows;
    for (std::size_t start = 0; start < frames; start += analysisFrames)
        windows.push_back (detail::window (sample, start));

    const auto rangeAmplitude = [&] (FrameRange range)
    {
        double sum = 0.0;
        for (auto w = range.begin / analysisFrames; w < range.end / analysisFrames; ++w)
            sum += windows[w].meanSquare;
        return std::sqrt (sum / static_cast<double> ((range.end - range.begin) / analysisFrames));
    };
    double meanSquare = 0.0, midSquare = 0.0, sideSquare = 0.0, envelopeMax = 0.0;
    std::array<double, bandCount> bands {};
    for (const auto& window : windows)
    {
        meanSquare += window.meanSquare;
        midSquare += window.midSquare;
        sideSquare += window.sideSquare;
        envelopeMax = std::max (envelopeMax, std::sqrt (window.meanSquare));
        for (std::size_t band = 0; band < bandCount; ++band)
            bands[band] += window.bands[band];
    }
    const auto count = static_cast<double> (windows.size());
    features.paired["outputRmsDb"] = level (std::sqrt (meanSquare / count), peak);
    features.paired["peakDb"] = level (peak, peak);
    features.paired["midRmsDb"] = level (std::sqrt (midSquare / count), peak);
    features.paired["sideRmsDb"] = level (std::sqrt (sideSquare / count), peak);
    auto gesture = relativeLevel (rangeAmplitude (loud), rangeAmplitude (soft));
    gesture.minimumTolerance = levelToleranceDb;
    features.paired["gestureDb"] = gesture;
    const auto bandTotal = std::sqrt (detail::total (bands) / count);
    for (std::size_t band = 0; band < bandCount; ++band)
        features.paired[indexedName ("band", band, "Db")]
            = relativeLevel (std::sqrt (bands[band] / count), bandTotal);
    for (std::size_t w = 0; w < windows.size(); ++w)
        features.paired[indexedName ("envelope", w, "Db")]
            = relativeLevel (std::sqrt (windows[w].meanSquare), envelopeMax);

    std::vector<double> hops;
    for (std::size_t start = 0; start + onsetHop <= frames; start += onsetHop)
    {
        double sum = 0.0;
        for (std::size_t n = start; n < start + onsetHop; ++n)
            sum += (sample (n, 0) * sample (n, 0) + sample (n, 1) * sample (n, 1)) / 2.0;
        hops.push_back (std::sqrt (sum / onsetHop));
    }
    const auto threshold = 0.1 * *std::max_element (hops.begin(), hops.end());
    const auto onset = std::find_if (hops.begin(), hops.end(), [threshold] (double v) { return v >= threshold; });
    features.paired["onsetFrame"] = {static_cast<double> ((onset - hops.begin()) * onsetHop),
                                     static_cast<double> (onsetHop)};

    const auto addWindows = [&] (FrameRange range, const char* levelName)
    {
        for (auto w = range.begin / analysisFrames; w < range.end / analysisFrames; ++w)
        {
            const auto& window = windows[w];
            features.windows[levelName].push_back (level (std::sqrt (window.meanSquare), peak));
            features.windows["sideToMidDb"].push_back (
                relativeLevel (std::sqrt (window.sideSquare), std::sqrt (window.midSquare)));
            const auto total = std::sqrt (detail::total (window.bands));
            for (std::size_t band = 0; band < bandCount; ++band)
                features.windows[indexedName ("windowBand", band, "Db")].push_back (
                    relativeLevel (std::sqrt (window.bands[band]), total));
        }
    };
    addWindows (soft, "softLevelDb");
    addWindows (loud, "loudLevelDb");
    return features;
}

namespace detail
{
inline double mean (const std::vector<double>& values)
{
    double sum = 0.0;
    for (const auto value : values)
        sum += value;
    return values.empty() ? 0.0 : sum / static_cast<double> (values.size());
}

inline double spread (const std::vector<double>& values)
{
    if (values.empty())
        return 0.0;
    const auto [low, high] = std::minmax_element (values.begin(), values.end());
    return *high - *low;
}

// Standard error of the mean with the sample variance.
inline double standardError (const std::vector<double>& values)
{
    if (values.size() < 2)
        return 0.0;
    const auto average = mean (values);
    double sum = 0.0;
    for (const auto value : values)
        sum += (value - average) * (value - average);
    return std::sqrt (sum / static_cast<double> (values.size() - 1) / static_cast<double> (values.size()));
}

// One value per render for paired metrics, or the render window mean for statistics.
inline std::optional<double> renderValue (const Features& features, const std::string& name)
{
    if (const auto found = features.paired.find (name); found != features.paired.end())
        return found->second.value;
    if (const auto found = features.windows.find (name); found != features.windows.end())
    {
        std::vector<double> values;
        for (const auto& value : found->second)
            values.push_back (value.value);
        return mean (values);
    }
    return std::nullopt;
}
} // namespace detail

// Load history of one engine: the spread of every metric over all anchor renders.
inline History loadHistory (const std::vector<Features>& anchorRenders)
{
    History history;
    if (anchorRenders.empty())
        return history;
    std::set<std::string> names;
    for (const auto& [name, value] : anchorRenders.front().paired)
        names.insert (name);
    for (const auto& [name, values] : anchorRenders.front().windows)
        names.insert (name);
    for (const auto& name : names)
    {
        std::vector<double> values;
        for (const auto& render : anchorRenders)
            if (const auto value = detail::renderValue (render, name))
                values.push_back (*value);
        history[name] = detail::spread (values);
    }
    return history;
}

// Compare two render sets. Paired metrics use the repeat spread of each set.
// Statistics use one mean per independent render and a 3-sigma standard error.
// Deterministic repeats use their window range without a statistical claim.
// Noise sets compare window metrics and onset because each sequence changes peak,
// envelope, and whole-render spectrum detail.
inline std::vector<MetricResult> compareRenders (const std::vector<Features>& equator2,
                                                 const std::vector<Features>& solstice,
                                                 const History& equator2History,
                                                 const History& solsticeHistory,
                                                 bool stochastic,
                                                 bool independentStochasticRepeats = false)
{
    std::vector<MetricResult> results;
    if (equator2.empty() || solstice.empty())
        return results;
    const auto history = [] (const History& source, const std::string& name)
    {
        const auto found = source.find (name);
        return found == source.end() ? 0.0 : found->second;
    };
    for (const auto& [name, unused] : equator2.front().paired)
    {
        if (stochastic && name != "onsetFrame")
            continue;
        MetricResult metric;
        metric.name = name;
        std::vector<double> a, b;
        for (const auto& render : equator2)
        {
            const auto& value = render.paired.at (name);
            a.push_back (value.value);
            metric.minimumTolerance = std::max (metric.minimumTolerance, value.minimumTolerance);
        }
        for (const auto& render : solstice)
        {
            const auto found = render.paired.find (name);
            if (found == render.paired.end())
                continue;
            b.push_back (found->second.value);
            metric.minimumTolerance = std::max (metric.minimumTolerance, found->second.minimumTolerance);
        }
        if (b.empty())
            continue;
        metric.equator2 = detail::mean (a);
        metric.solstice = detail::mean (b);
        metric.equator2Noise = detail::spread (a);
        metric.solsticeNoise = detail::spread (b);
        metric.equator2History = history (equator2History, name);
        metric.solsticeHistory = history (solsticeHistory, name);
        metric.equator2Samples = a.size();
        metric.solsticeSamples = b.size();
        results.push_back (metric);
    }
    if (! stochastic)
        return results;
    for (const auto& [name, unused] : equator2.front().windows)
    {
        MetricResult metric;
        metric.name = name;
        metric.statistic = independentStochasticRepeats;
        const auto pool = [&] (const std::vector<Features>& renders, std::vector<double>& values)
        {
            std::set<std::uint64_t> seen;
            for (const auto& render : renders)
            {
                const auto found = render.windows.find (name);
                if (found == render.windows.end() || ! seen.insert (render.fingerprint).second)
                    continue;
                const auto count = static_cast<double> (found->second.size());
                double sum = 0.0;
                for (const auto& value : found->second)
                {
                    sum += value.value;
                    metric.minimumTolerance = std::max (metric.minimumTolerance, value.minimumTolerance);
                }
                if (independentStochasticRepeats)
                    values.push_back (sum / count);
                else
                    for (const auto& value : found->second)
                        values.push_back (value.value);
            }
        };
        std::vector<double> a, b;
        pool (equator2, a);
        pool (solstice, b);
        if (b.empty())
            continue;
        metric.equator2 = detail::mean (a);
        metric.solstice = detail::mean (b);
        metric.equator2Noise = independentStochasticRepeats
            ? detail::standardError (a) : detail::spread (a);
        metric.solsticeNoise = independentStochasticRepeats
            ? detail::standardError (b) : detail::spread (b);
        metric.equator2History = history (equator2History, name);
        metric.solsticeHistory = history (solsticeHistory, name);
        metric.equator2Samples = a.size();
        metric.solsticeSamples = b.size();
        results.push_back (metric);
    }
    return results;
}

inline juce::var scalarEvidence (const MetricResult& metric)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("kind", metric.statistic ? "statistic" : "paired");
    object->setProperty ("equator2", metric.equator2);
    object->setProperty ("solstice", metric.solstice);
    object->setProperty (metric.statistic ? "equator2StandardError" : "equator2RepeatNoise",
                         metric.equator2Noise);
    object->setProperty (metric.statistic ? "solsticeStandardError" : "solsticeRepeatNoise",
                         metric.solsticeNoise);
    object->setProperty ("equator2LoadHistory", metric.equator2History);
    object->setProperty ("solsticeLoadHistory", metric.solsticeHistory);
    object->setProperty ("minimumTolerance", metric.minimumTolerance);
    object->setProperty ("equator2Samples", static_cast<int> (metric.equator2Samples));
    object->setProperty ("solsticeSamples", static_cast<int> (metric.solsticeSamples));
    object->setProperty ("difference", metric.difference());
    object->setProperty ("tolerance", metric.tolerance());
    object->setProperty ("matches", metric.matches());
    return juce::var (object.release());
}
} // namespace differential
