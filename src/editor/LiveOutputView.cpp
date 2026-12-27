#include "LiveOutputView.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace solstice::editor
{
namespace
{
constexpr auto capacity = synth::LiveOutputSnapshot::capacity;
constexpr double pi = 3.14159265358979323846;
// -72 dB: the floor of the spectrum axis. A quieter snapshot is silence.
constexpr double floorDecibels = -72.0;
constexpr float silencePeak = 2.5e-4F;
constexpr std::size_t waveformWindow = capacity / 2;
constexpr int waveformPoints = 256;
constexpr int spectrumPoints = 96;
constexpr double lowHertz = 20.0;
constexpr double highHertz = 20000.0;
constexpr double fallbackSampleRate = 48000.0;

std::vector<ui::GraphPoint> waveform(const std::array<float, capacity>& samples)
{
    // The latest rising zero crossing that leaves a full window after it.
    auto start = capacity - waveformWindow;
    for (auto index = start; index > 0; --index)
    {
        if (samples[index - 1] < 0.0F && samples[index] >= 0.0F)
        {
            start = index;
            break;
        }
    }

    auto peak = 0.0F;
    for (auto index = start; index < start + waveformWindow; ++index)
        peak = std::max(peak, std::abs(samples[index]));
    const auto scale = 1.0 / std::max(static_cast<double>(peak), static_cast<double>(silencePeak));

    std::vector<ui::GraphPoint> points;
    points.reserve(waveformPoints * 2);
    for (auto bucket = 0; bucket < waveformPoints; ++bucket)
    {
        const auto first = start + waveformWindow * static_cast<std::size_t>(bucket) / waveformPoints;
        const auto after = start + waveformWindow * static_cast<std::size_t>(bucket + 1) / waveformPoints;
        auto low = samples[first];
        auto high = samples[first];
        for (auto index = first + 1; index < after; ++index)
        {
            low = std::min(low, samples[index]);
            high = std::max(high, samples[index]);
        }
        const auto x = static_cast<double>(bucket) / (waveformPoints - 1);
        points.push_back({ x, 0.5 + 0.42 * std::clamp(static_cast<double>(low) * scale, -1.0, 1.0) });
        points.push_back({ x, 0.5 + 0.42 * std::clamp(static_cast<double>(high) * scale, -1.0, 1.0) });
    }
    return points;
}

void transform(std::vector<std::complex<double>>& data)
{
    const auto size = data.size();
    for (std::size_t index = 1, reversed = 0; index < size; ++index)
    {
        auto bit = size >> 1U;
        for (; (reversed & bit) != 0; bit >>= 1U)
            reversed ^= bit;
        reversed ^= bit;
        if (index < reversed)
            std::swap(data[index], data[reversed]);
    }
    for (std::size_t length = 2; length <= size; length <<= 1U)
    {
        const auto angle = -2.0 * pi / static_cast<double>(length);
        const std::complex<double> step { std::cos(angle), std::sin(angle) };
        for (std::size_t first = 0; first < size; first += length)
        {
            std::complex<double> turn { 1.0, 0.0 };
            for (std::size_t offset = 0; offset < length / 2; ++offset)
            {
                const auto even = data[first + offset];
                const auto odd = data[first + offset + length / 2] * turn;
                data[first + offset] = even + odd;
                data[first + offset + length / 2] = even - odd;
                turn *= step;
            }
        }
    }
}

std::vector<ui::GraphPoint> spectrum(const synth::LiveOutputSnapshot& snapshot)
{
    std::vector<std::complex<double>> data(capacity);
    auto windowSum = 0.0;
    for (std::size_t index = 0; index < capacity; ++index)
    {
        const auto window = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(index) / (capacity - 1));
        windowSum += window;
        data[index] = static_cast<double>(snapshot.samples[index]) * window;
    }
    transform(data);

    // A full-scale sine gives an amplitude of 1 at its bin.
    const auto bins = capacity / 2 + 1;
    std::vector<double> amplitude(bins);
    for (std::size_t bin = 0; bin < bins; ++bin)
    {
        const auto oneSided = bin == 0 || bin == bins - 1 ? 1.0 : 2.0;
        amplitude[bin] = std::abs(data[bin]) * oneSided / windowSum;
    }

    const auto sampleRate = snapshot.sampleRate > 0.0 ? snapshot.sampleRate : fallbackSampleRate;
    const auto binHertz = sampleRate / static_cast<double>(capacity);
    const auto top = std::min(highHertz, sampleRate / 2.0);
    const auto span = std::log10(top / lowHertz);
    const auto ratio = std::pow(top / lowHertz, 1.0 / (spectrumPoints - 1));
    const auto edge = std::sqrt(ratio);

    std::vector<ui::GraphPoint> points;
    points.reserve(spectrumPoints);
    for (auto point = 0; point < spectrumPoints; ++point)
    {
        const auto hertz = lowHertz * std::pow(ratio, point);
        // The loudest bin in the band of the point. A band with no bin reads between its two closest bins.
        const auto first = static_cast<std::size_t>(std::ceil(hertz / edge / binHertz));
        const auto last = std::min(static_cast<std::size_t>(std::floor(hertz * edge / binHertz)), bins - 1);
        auto level = 0.0;
        if (first <= last)
        {
            for (auto bin = first; bin <= last; ++bin)
                level = std::max(level, amplitude[bin]);
        }
        else
        {
            const auto position = std::min(hertz / binHertz, static_cast<double>(bins - 1));
            const auto below = static_cast<std::size_t>(position);
            const auto above = std::min(below + 1, bins - 1);
            const auto fraction = position - static_cast<double>(below);
            level = amplitude[below] + (amplitude[above] - amplitude[below]) * fraction;
        }
        const auto decibels = 20.0 * std::log10(std::max(level, 1.0e-9));
        points.push_back({ std::log10(hertz / lowHertz) / span,
                           std::clamp((decibels - floorDecibels) / -floorDecibels, 0.0, 1.0) });
    }
    return points;
}
} // namespace

ui::AnalyzerSnapshot analyzeOutput(const synth::LiveOutputSnapshot& snapshot)
{
    if (snapshot.sequence == 0 || ! (snapshot.peak >= silencePeak))
        return {};
    return { waveform(snapshot.samples), spectrum(snapshot) };
}

SourceTraces sourceTraces(const synth::LiveSourceSnapshot& snapshot)
{
    static_assert(synth::LiveSourceSnapshot::capacity == capacity);
    SourceTraces traces;
    if (snapshot.sequence == 0)
        return traces;
    for (std::size_t source = 0; source < traces.size(); ++source)
        if (snapshot.peaks[source] >= silencePeak)
            traces[source] = waveform(snapshot.samples[source]);
    return traces;
}

const SourceTraces& LiveSourceMapper::map(const synth::LiveSourceSnapshot& snapshot)
{
    if (snapshot.sequence == 0)
    {
        current_ = {};
        sequence_ = 0;
        unchanged_ = 0;
        return current_;
    }
    if (snapshot.sequence == sequence_)
    {
        if (++unchanged_ >= LiveOutputMapper::staleTicks)
            current_ = {};
        return current_;
    }
    sequence_ = snapshot.sequence;
    unchanged_ = 0;
    current_ = sourceTraces(snapshot);
    return current_;
}

const ui::AnalyzerSnapshot& LiveOutputMapper::map(const std::optional<synth::LiveOutputSnapshot>& snapshot)
{
    if (! snapshot.has_value() || snapshot->sequence == 0)
    {
        current_ = {};
        sequence_ = 0;
        unchanged_ = 0;
        return current_;
    }
    if (snapshot->sequence == sequence_)
    {
        if (++unchanged_ >= staleTicks)
            current_ = {};
        return current_;
    }
    sequence_ = snapshot->sequence;
    unchanged_ = 0;
    current_ = analyzeOutput(*snapshot);
    return current_;
}
} // namespace solstice::editor
