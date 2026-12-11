#include <doctest/doctest.h>

#include "LiveOutputView.h"

#include <algorithm>
#include <cmath>

namespace
{
using solstice::app::analyzeOutput;
using solstice::app::LiveOutputMapper;
using solstice::host::LiveOutputSnapshot;

constexpr double pi = 3.14159265358979323846;
constexpr auto capacity = LiveOutputSnapshot::capacity;

LiveOutputSnapshot sine(double hertz, float amplitude, std::uint64_t sequence, double phase = 0.0)
{
    LiveOutputSnapshot snapshot;
    snapshot.sequence = sequence;
    snapshot.sampleRate = 48000.0;
    for (std::size_t index = 0; index < snapshot.samples.size(); ++index)
        snapshot.samples[index] = amplitude * static_cast<float>(std::sin(
            phase + 2.0 * pi * hertz * static_cast<double>(index) / snapshot.sampleRate));
    snapshot.peak = amplitude;
    return snapshot;
}

double hertzAt(double x)
{
    return 20.0 * std::pow(1000.0, x);
}
} // namespace

TEST_CASE("Live output analysis finds the tone in the spectrum")
{
    const auto traces = analyzeOutput(sine(1000.0, 0.5F, 1));
    REQUIRE_FALSE(traces.spectrum.empty());
    const auto loudest = std::max_element(traces.spectrum.begin(), traces.spectrum.end(),
                                          [](const auto& a, const auto& b) { return a.y < b.y; });
    CHECK(hertzAt(loudest->x) == doctest::Approx(1000.0).epsilon(0.08));
    // A sine at half scale is -6 dB on the -72 dB to 0 dB axis.
    CHECK(loudest->y == doctest::Approx(66.0 / 72.0).epsilon(0.02));
    CHECK(traces.spectrum.front().x == doctest::Approx(0.0));
    CHECK(traces.spectrum.back().x == doctest::Approx(1.0));
    for (const auto& point : traces.spectrum)
        CHECK((point.y >= 0.0 && point.y <= 1.0));
}

TEST_CASE("Live output analysis starts the waveform at a rising zero crossing")
{
    const auto first = analyzeOutput(sine(440.0, 0.25F, 1));
    const auto later = analyzeOutput(sine(440.0, 0.25F, 2, 1.3));
    REQUIRE(first.waveform.size() == later.waveform.size());
    REQUIRE_FALSE(first.waveform.empty());
    CHECK(first.waveform.front().x == doctest::Approx(0.0));
    CHECK(first.waveform.back().x == doctest::Approx(1.0));
    CHECK(first.waveform.front().y == doctest::Approx(0.5).epsilon(0.05));
    CHECK(first.waveform[1].y > first.waveform.front().y);
    // The height scales to the peak, so a quiet tone fills the graph.
    const auto top = std::max_element(first.waveform.begin(), first.waveform.end(),
                                      [](const auto& a, const auto& b) { return a.y < b.y; });
    CHECK(top->y == doctest::Approx(0.92).epsilon(0.01));
    // A steady tone with a different phase draws the same trace.
    for (std::size_t index = 0; index < first.waveform.size(); ++index)
        CHECK(later.waveform[index].y == doctest::Approx(first.waveform[index].y).epsilon(0.05));
}

TEST_CASE("Live output waveform buckets keep both narrow minimum and maximum samples")
{
    LiveOutputSnapshot snapshot;
    snapshot.sequence = 1;
    snapshot.samples[capacity - 1024 + 400] = -1.0F;
    snapshot.samples[capacity - 1024 + 401] = 1.0F;
    snapshot.peak = 1.0F;

    const auto traces = analyzeOutput(snapshot);
    REQUIRE_FALSE(traces.waveform.empty());
    const auto [low, high] = std::minmax_element(
        traces.waveform.begin(), traces.waveform.end(),
        [](const auto& a, const auto& b) { return a.y < b.y; });
    CHECK(low->y == doctest::Approx(0.08));
    CHECK(high->y == doctest::Approx(0.92));
}

TEST_CASE("Live output spectrum scales the Nyquist bin as a one-sided endpoint")
{
    LiveOutputSnapshot snapshot;
    snapshot.sequence = 1;
    snapshot.sampleRate = 32768.0;
    snapshot.peak = 0.5F;
    for (std::size_t index = 0; index < snapshot.samples.size(); ++index)
        snapshot.samples[index] = index % 2 == 0 ? 0.5F : -0.5F;

    const auto traces = analyzeOutput(snapshot);
    REQUIRE_FALSE(traces.spectrum.empty());
    CHECK(traces.spectrum.back().x == doctest::Approx(1.0));
    CHECK(traces.spectrum.back().y == doctest::Approx(66.0 / 72.0).epsilon(0.02));
}

TEST_CASE("Live output analysis gives no traces for silence")
{
    CHECK(analyzeOutput(sine(440.0, 1.0e-5F, 1)).waveform.empty());
    CHECK(analyzeOutput(LiveOutputSnapshot {}).spectrum.empty());
}

TEST_CASE("Live output mapper stops the traces when the output stops")
{
    LiveOutputMapper mapper;
    CHECK(mapper.map(std::nullopt).waveform.empty());

    const auto playing = sine(440.0, 0.5F, 4);
    const auto traces = mapper.map(playing);
    REQUIRE_FALSE(traces.waveform.empty());

    // The same snapshot keeps the traces until it is stale.
    for (auto tick = 1; tick < LiveOutputMapper::staleTicks; ++tick)
        CHECK(mapper.map(playing).waveform == traces.waveform);
    CHECK(mapper.map(playing).waveform.empty());

    CHECK_FALSE(mapper.map(sine(440.0, 0.5F, 5)).waveform.empty());
    CHECK(mapper.map(sine(440.0, 0.0F, 6)).waveform.empty());
    CHECK_FALSE(mapper.map(sine(440.0, 0.5F, 7)).waveform.empty());
    CHECK(mapper.map(std::nullopt).spectrum.empty());
}
