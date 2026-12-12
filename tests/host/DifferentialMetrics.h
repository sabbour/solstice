#pragma once

#include "HostSession.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace differential
{
inline constexpr std::size_t windowFrames = 256;
inline constexpr double unitFloor = 1.0 / 32768.0;

struct FrameRange
{
    std::size_t begin, end;
};

struct Features
{
    double rms, peak, mid, side, onset, modulation;
    std::array<double, 7> spectrum;
    std::vector<double> envelope;
};

// Offline only. The result owns the features. Invalid stereo audio, silence, or
// invalid measurement ranges return no result. Allocation errors propagate.
inline std::optional<Features> measure (const solstice::host::RenderResult& render,
                                        FrameRange soft, FrameRange loud)
{
    const auto& audio = render.interleavedSamples;
    if (! render.ok() || render.channels != 2
        || render.frames == 0 || render.frames % windowFrames != 0
        || audio.size() / 2 != render.frames || audio.size() % 2 != 0
        || soft.begin >= soft.end || soft.end > render.frames
        || loud.begin >= loud.end || loud.end > render.frames
        || std::any_of (audio.begin(), audio.end(), [] (float v) { return ! std::isfinite (v); }))
        return std::nullopt;

    // One real DFT per channel and window. The case needs seven broad bands.
    static const auto basis = []
    {
        std::array<std::array<std::pair<double, double>, windowFrames>, windowFrames / 2 + 1> result {};
        for (std::size_t k = 0; k < result.size(); ++k)
            for (std::size_t n = 0; n < windowFrames; ++n)
            {
                const auto phase = juce::MathConstants<double>::twoPi * n / windowFrames;
                const auto hann = 0.5 * (1.0 - std::cos (phase));
                result[k][n] = {hann * std::cos (k * phase), hann * std::sin (k * phase)};
            }
        return result;
    }();
    constexpr std::array<std::size_t, 8> edges {0, 2, 4, 8, 16, 32, 64, 129};
    Features features {};
    double midEnergy = 0.0, sideEnergy = 0.0;
    double softEnergy = 0.0, loudEnergy = 0.0;
    for (std::size_t start = 0; start < render.frames; start += windowFrames)
    {
        double windowEnergy = 0.0;
        for (std::size_t n = 0; n < windowFrames; ++n)
        {
            const auto frame = start + n;
            const double left = audio[2 * frame], right = audio[2 * frame + 1];
            const auto mid = (left + right) / 2.0, side = (left - right) / 2.0;
            const auto energy = mid * mid + side * side;
            midEnergy += mid * mid;
            sideEnergy += side * side;
            windowEnergy += energy;
            features.peak = std::max ({features.peak, std::abs (left), std::abs (right)});
            if (frame >= soft.begin && frame < soft.end)
                softEnergy += energy;
            if (frame >= loud.begin && frame < loud.end)
                loudEnergy += energy;
        }
        features.envelope.push_back (std::sqrt (windowEnergy / windowFrames));
        if (windowEnergy == 0.0)
            continue;
        for (std::size_t band = 0; band < features.spectrum.size(); ++band)
            for (auto k = edges[band]; k < edges[band + 1]; ++k)
            {
                double lr = 0.0, li = 0.0, rr = 0.0, ri = 0.0;
                for (std::size_t n = 0; n < windowFrames; ++n)
                {
                    const auto [cosine, sine] = basis[k][n];
                    const auto l = audio[2 * (start + n)], r = audio[2 * (start + n) + 1];
                    lr += cosine * l;
                    li += sine * l;
                    rr += cosine * r;
                    ri += sine * r;
                }
                const auto weight = (k == 0 || k == windowFrames / 2) ? 1.0 : 2.0;
                features.spectrum[band] += weight * (lr * lr + li * li + rr * rr + ri * ri);
            }
    }
    const auto maxEnvelope = *std::max_element (features.envelope.begin(), features.envelope.end());
    const auto spectralEnergy = std::accumulate (features.spectrum.begin(), features.spectrum.end(), 0.0);
    const auto softRms = std::sqrt (softEnergy / (soft.end - soft.begin));
    const auto loudRms = std::sqrt (loudEnergy / (loud.end - loud.begin));
    if (spectralEnergy == 0.0 || std::max (softRms, loudRms) == 0.0)
        return std::nullopt;
    features.rms = std::sqrt ((midEnergy + sideEnergy) / render.frames);
    features.mid = std::sqrt (midEnergy / render.frames);
    features.side = std::sqrt (sideEnergy / render.frames);
    features.modulation = (loudRms - softRms) / std::max (loudRms, softRms);
    for (auto& band : features.spectrum)
        band /= spectralEnergy;
    for (auto& window : features.envelope)
        window /= maxEnvelope;
    const auto onset = std::find_if (features.envelope.begin(), features.envelope.end(),
                                     [] (double v) { return v >= 0.01; });
    features.onset = static_cast<double> ((onset - features.envelope.begin()) * windowFrames);
    return features;
}

struct Metric
{
    double referenceRepeat, nativeRepeat, floor, difference, reference, native;
    std::optional<std::size_t> index;

    [[nodiscard]] double tolerance() const { return referenceRepeat + nativeRepeat + floor; }
    [[nodiscard]] bool matches() const { return difference <= tolerance(); }
};

inline Metric compare (double r1, double r2, double n1, double n2, double floor = unitFloor)
{
    const auto reference = (r1 + r2) / 2.0, native = (n1 + n2) / 2.0;
    return {std::abs (r1 - r2), std::abs (n1 - n2), floor,
            std::abs (reference - native), reference, native, {}};
}

// Select the component with the largest error relative to its own tolerance.
// All four sequences have the same nonzero size.
template <typename Shape>
Metric compareShape (const Shape& r1, const Shape& r2, const Shape& n1, const Shape& n2)
{
    Metric worst = compare (r1[0], r2[0], n1[0], n2[0]);
    worst.index = 0;
    for (std::size_t i = 1; i < r1.size(); ++i)
    {
        auto metric = compare (r1[i], r2[i], n1[i], n2[i]);
        if (metric.difference / metric.tolerance() > worst.difference / worst.tolerance())
        {
            metric.index = i;
            worst = metric;
        }
    }
    return worst;
}

// The input renders have identical, nonzero sample counts.
inline double repeatRms (const solstice::host::RenderResult& first,
                         const solstice::host::RenderResult& second)
{
    double energy = 0.0;
    for (std::size_t i = 0; i < first.interleavedSamples.size(); ++i)
    {
        const double delta = static_cast<double> (first.interleavedSamples[i]) - second.interleavedSamples[i];
        energy += delta * delta;
    }
    return std::sqrt (energy / first.interleavedSamples.size());
}

inline juce::var scalarEvidence (const Metric& metric)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("equator2", metric.reference);
    object->setProperty ("solstice", metric.native);
    object->setProperty ("equator2RepeatNoise", metric.referenceRepeat);
    object->setProperty ("solsticeRepeatNoise", metric.nativeRepeat);
    object->setProperty ("quantizationFloor", metric.floor);
    object->setProperty ("difference", metric.difference);
    object->setProperty ("tolerance", metric.tolerance());
    object->setProperty ("matches", metric.matches());
    if (metric.index)
        object->setProperty ("index", static_cast<int> (*metric.index));
    return juce::var (object.release());
}
} // namespace differential
