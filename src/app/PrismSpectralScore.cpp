#include "PrismMatch.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace solstice::app {
namespace {

constexpr double kSampleRate = 48000.0;
constexpr std::array<int, 3> kOrders {9, 10, 11};
constexpr std::size_t kEnvelopeFrames = 512;
constexpr int kMelWindow = 2048;
constexpr std::size_t kMelFrames = 200;
constexpr std::size_t kMelHop = 960;
constexpr std::size_t kMelSubHop = 480;
constexpr std::size_t kMelBands = 128;
constexpr double kSpectralEpsilon = 1.0e-8;
constexpr double kMelEpsilon = 1.0e-5;
constexpr double kLogScale = 10.0;
constexpr double kSpectralWeight = 0.5;
constexpr double kMelWeight = 0.25;
constexpr double kEnvelopeWeight = 0.25;

struct Magnitudes {
    explicit Magnitudes(const int size)
        : size(size),
          fft(static_cast<int>(std::log2(size))),
          buffer(static_cast<std::size_t>(size * 2)),
          window(static_cast<std::size_t>(size))
    {
        for (int index = 0; index < size; ++index) {
            window[static_cast<std::size_t>(index)] = 0.5 - 0.5
                * std::cos(juce::MathConstants<double>::twoPi * index
                           / static_cast<double>(size - 1));
        }
    }

    void read(const PrismRenderAudio& audio, const std::int64_t start,
              const std::size_t channel, const bool midSide = false)
    {
        std::fill(buffer.begin(), buffer.end(), 0.0F);
        for (int index = 0; index < size; ++index) {
            const auto frame = start + index;
            if (frame < 0 || frame >= static_cast<std::int64_t>(audio.frames))
                continue;
            const auto offset = static_cast<std::size_t>(frame) * 2;
            const auto left = static_cast<double>(audio.samples[offset]);
            const auto right = static_cast<double>(audio.samples[offset + 1]);
            const auto value = ! midSide ? (channel == 0 ? left : right)
                : channel == 0 ? 0.5 * (left + right) : 0.5 * (left - right);
            buffer[static_cast<std::size_t>(index)] =
                static_cast<float>(value * window[static_cast<std::size_t>(index)]);
        }
        fft.performFrequencyOnlyForwardTransform(buffer.data(), true);
    }

    int size;
    juce::dsp::FFT fft;
    std::vector<float> buffer;
    std::vector<double> window;
};

struct SpectralLoss {
    double convergence = 0.0;
    double logMagnitude = 0.0;
    double powerDifference = 0.0;
    double missingPitch = 0.0;
};

double missingPitchPower(const Magnitudes& expected, const Magnitudes& actual,
                         double referencePower, double candidatePower)
{
    const auto first = expected.buffer.begin();
    const auto peak = std::max_element(first, first + expected.size / 2 + 1);
    const auto bin = static_cast<std::size_t>(peak - first);
    // Ignore diffuse frames, DC and sub-bass. One adjacent bin allows for detuning.
    if (bin < 4 || bin >= static_cast<std::size_t>(expected.size / 2)
        || static_cast<double>(*peak) * *peak < 0.05 * referencePower)
        return 0.0;
    double target = 0.0, rendered = 0.0;
    for (auto i = bin - 1; i <= bin + 1; ++i) {
        target += static_cast<double>(expected.buffer[i]) * expected.buffer[i];
        rendered += static_cast<double>(actual.buffer[i]) * actual.buffer[i];
    }
    // Compare the share of frame energy, not the level of the two renders.
    const auto share = candidatePower > 0.0 ? rendered / candidatePower : 0.0;
    return referencePower * std::max(0.0, 1.0 - share / (target / referencePower));
}

SpectralLoss spectralLoss(const PrismRenderAudio& reference,
                          const PrismRenderAudio& candidate)
{
    SpectralLoss total;
    for (const auto order : kOrders) {
        const int size = 1 << order;
        const int hop = size / 4;
        Magnitudes expected(size), actual(size);
        double convergence = 0.0, logDifference = 0.0, weight = 0.0;
        double powerDifference = 0.0, power = 0.0;
        double missing = 0.0, referenceTotal = 0.0, candidateTotal = 0.0;
        std::size_t frames = 0;
        // Center the first frame on sample zero and keep the last real frame.
        for (std::int64_t start = -size / 2;
             start < static_cast<std::int64_t>(reference.frames);
             start += hop) {
            for (std::size_t channel = 0; channel < 2; ++channel) {
                expected.read(reference, start, channel);
                actual.read(candidate, start, channel);
                double difference = 0.0, referencePower = 0.0;
                double candidatePower = 0.0;
                for (int bin = 0; bin <= size / 2; ++bin) {
                    const auto index = static_cast<std::size_t>(bin);
                    const auto a = static_cast<double>(expected.buffer[index]);
                    const auto b = static_cast<double>(actual.buffer[index]);
                    const auto delta = a - b;
                    difference += delta * delta;
                    referencePower += a * a;
                    candidatePower += b * b;
                    powerDifference += std::abs(a * a - b * b);
                    const auto magnitude = std::max(a, b);
                    weight += magnitude;
                    logDifference += magnitude * std::abs(std::log(a + kSpectralEpsilon)
                                                          - std::log(b + kSpectralEpsilon));
                }
                power += referencePower + candidatePower;
                if (order == kOrders.back()) {
                    missing += missingPitchPower(expected, actual, referencePower, candidatePower);
                    referenceTotal += referencePower;
                    candidateTotal += candidatePower;
                }
                convergence += std::sqrt(difference)
                    / std::max({std::sqrt(referencePower),
                                std::sqrt(candidatePower), kSpectralEpsilon});
            }
            ++frames;
        }
        total.convergence += convergence / static_cast<double>(frames * 2);
        total.logMagnitude += logDifference / std::max(weight, kSpectralEpsilon);
        // Keep the power of each attack relative to the whole clip, not just its frame.
        total.powerDifference += powerDifference / std::max(power, kSpectralEpsilon * kSpectralEpsilon);
        if (referenceTotal > kSpectralEpsilon && candidateTotal > kSpectralEpsilon)
            total.missingPitch = missing / referenceTotal;
    }
    return {total.convergence / kOrders.size(),
            total.logMagnitude / kOrders.size(),
            total.powerDifference / kOrders.size(), total.missingPitch};
}

std::vector<std::vector<std::pair<std::size_t, double>>> melBank()
{
    const auto hzToMel = [](const double hz) {
        return 2595.0 * std::log10(1.0 + hz / 700.0);
    };
    const auto melToHz = [](const double mel) {
        return 700.0 * (std::pow(10.0, mel / 2595.0) - 1.0);
    };
    const auto low = hzToMel(30.0), high = hzToMel(16000.0);
    std::array<double, kMelBands + 2> edges {};
    for (std::size_t index = 0; index < edges.size(); ++index)
        edges[index] = melToHz(low + (high - low)
                               * static_cast<double>(index) / (kMelBands + 1));
    std::vector<std::vector<std::pair<std::size_t, double>>> bank(kMelBands);
    for (std::size_t band = 0; band < kMelBands; ++band) {
        std::size_t nearest = 0;
        double nearestDistance = std::numeric_limits<double>::max();
        for (std::size_t bin = 0; bin <= kMelWindow / 2; ++bin) {
            const auto frequency = static_cast<double>(bin) * kSampleRate / kMelWindow;
            const auto distance = std::abs(frequency - edges[band + 1]);
            if (distance < nearestDistance) {
                nearest = bin;
                nearestDistance = distance;
            }
            const auto weight = std::max(0.0, std::min(
                (frequency - edges[band]) / (edges[band + 1] - edges[band]),
                (edges[band + 2] - frequency) / (edges[band + 2] - edges[band + 1])));
            if (weight > 0.0)
                bank[band].emplace_back(bin, weight);
        }
        // The fixed Python feature contract assigns empty low bands their nearest bin.
        if (bank[band].empty())
            bank[band].emplace_back(nearest, 1.0);
    }
    return bank;
}

double melLoss(const PrismRenderAudio& reference, const PrismRenderAudio& candidate)
{
    static const auto bank = melBank();
    Magnitudes expected(kMelWindow), actual(kMelWindow);
    double difference = 0.0, totalWeight = 0.0;
    for (std::size_t frame = 0;
         frame < reference.frames && frame / kMelHop < kMelFrames;
         frame += kMelHop) {
        for (std::size_t channel = 0; channel < 2; ++channel) {
            std::array<double, kMelBands> referenceLogs {}, candidateLogs {}, weights {};
            for (std::size_t step = 0; step < kMelHop / kMelSubHop; ++step) {
                const auto start = static_cast<std::int64_t>(frame + step * kMelSubHop);
                expected.read(reference, start, channel, true);
                actual.read(candidate, start, channel, true);
                for (std::size_t index = 0; index < bank.size(); ++index) {
                    double a = 0.0, b = 0.0;
                    for (const auto& [bin, weight] : bank[index]) {
                        a += expected.buffer[bin] * weight;
                        b += actual.buffer[bin] * weight;
                    }
                    referenceLogs[index] += std::log(a + kMelEpsilon);
                    candidateLogs[index] += std::log(b + kMelEpsilon);
                    weights[index] += std::max(a, b);
                }
            }
            for (std::size_t band = 0; band < kMelBands; ++band) {
                totalWeight += weights[band];
                difference += weights[band] * std::abs(referenceLogs[band] - candidateLogs[band])
                    / static_cast<double>(kMelHop / kMelSubHop);
            }
        }
    }
    return difference / std::max(totalWeight, kMelEpsilon);
}

double envelopeLoss(const PrismRenderAudio& reference, const PrismRenderAudio& candidate)
{
    double difference = 0.0;
    std::size_t frames = 0;
    for (std::size_t start = 0; start < reference.frames; start += kEnvelopeFrames) {
        const auto count = std::min(kEnvelopeFrames, reference.frames - start);
        for (std::size_t channel = 0; channel < 2; ++channel) {
            double a = 0.0, b = 0.0;
            for (std::size_t frame = 0; frame < count; ++frame) {
                const auto index = (start + frame) * 2 + channel;
                const auto x = static_cast<double>(reference.samples[index]);
                const auto y = static_cast<double>(candidate.samples[index]);
                a += x * x;
                b += y * y;
            }
            a = std::sqrt(a / static_cast<double>(count));
            b = std::sqrt(b / static_cast<double>(count));
            difference += std::abs(a - b) / std::max({a, b, kSpectralEpsilon});
        }
        ++frames;
    }
    return difference / static_cast<double>(frames * 2);
}

PrismAudioScore mapped(const double loss)
{
    if (! std::isfinite(loss) || loss < 0.0)
        return {};
    return {true, loss, std::floor(100.0 / (1.0 + loss))};
}

} // namespace

PrismAudioScore scorePrismFullClip(const PrismRenderAudio& reference,
                                   const PrismRenderAudio& candidate)
{
    if (! reference.ok() || ! candidate.ok()
        || reference.sampleRate != static_cast<std::uint32_t>(kSampleRate)
        || candidate.sampleRate != reference.sampleRate
        || reference.channels != 2 || candidate.channels != 2
        || reference.frames != candidate.frames
        || reference.frames > prismMaximumMatchFrames)
        return {};
    if (! std::all_of(reference.samples.begin(), reference.samples.end(),
                      [](const float value) { return std::isfinite(value); })
        || ! std::all_of(candidate.samples.begin(), candidate.samples.end(),
                         [](const float value) { return std::isfinite(value); }))
        return {};
    const auto spectral = spectralLoss(reference, candidate);
    const auto loss = kSpectralWeight
            * (spectral.powerDifference
               + (spectral.convergence + spectral.logMagnitude / kLogScale) / 2.0)
        + kMelWeight * melLoss(reference, candidate) / kLogScale
        + kEnvelopeWeight * envelopeLoss(reference, candidate)
        + spectral.missingPitch;
    return mapped(loss);
}

PrismFullClipPairScore scorePrismFullClipPair(
    const PrismRenderAudio& firstReference,
    const PrismRenderAudio& firstCandidate,
    const PrismRenderAudio& secondReference,
    const PrismRenderAudio& secondCandidate)
{
    PrismFullClipPairScore result;
    result.clips = {scorePrismFullClip(firstReference, firstCandidate),
                    scorePrismFullClip(secondReference, secondCandidate)};
    if (result.clips[0].valid && result.clips[1].valid)
        result.combined = mapped((result.clips[0].loss + result.clips[1].loss) / 2.0);
    return result;
}

} // namespace solstice::app
