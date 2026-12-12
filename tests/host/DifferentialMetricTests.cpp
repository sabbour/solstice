#include "DifferentialMetrics.h"

#include <doctest/doctest.h>

TEST_CASE("differential metrics measure stereo level, timing, and modulation")
{
    using namespace differential;
    constexpr auto w = windowFrames;
    solstice::host::RenderResult render {{}, 48000, 2, 4 * w, std::vector<float> (8 * w)};
    for (std::size_t i = 0; i < w; ++i)
    {
        render.interleavedSamples[2 * (w + i)] = 0.5F;
        render.interleavedSamples[2 * (w + i) + 1] = -0.5F;
        render.interleavedSamples[2 * (3 * w + i)] = 1.0F;
        render.interleavedSamples[2 * (3 * w + i) + 1] = -1.0F;
    }
    const auto features = measure (render, {w, 2 * w}, {3 * w, 4 * w});
    REQUIRE(features.has_value());
    CHECK(features->rms == doctest::Approx (std::sqrt (5.0) / 4.0));
    CHECK(features->peak == 1.0);
    CHECK(features->mid == 0.0);
    CHECK(features->side == doctest::Approx (features->rms));
    CHECK(features->onset == w);
    CHECK(features->envelope == std::vector<double> {0.0, 0.5, 0.0, 1.0});
    CHECK(features->modulation == 0.5);
    CHECK(repeatRms (render, render) == 0.0);
    auto silence = render;
    std::fill (silence.interleavedSamples.begin(), silence.interleavedSamples.end(), 0.0F);
    CHECK(repeatRms (render, silence) == doctest::Approx (features->rms));
    CHECK_FALSE(measure (silence, {w, 2 * w}, {3 * w, 4 * w}).has_value());
}

TEST_CASE("differential spectrum compares band energy without phase")
{
    using namespace differential;
    const auto tone = [] (int bin, double phase)
    {
        solstice::host::RenderResult render {{}, 48000, 2, windowFrames,
                                            std::vector<float> (2 * windowFrames)};
        for (std::size_t i = 0; i < windowFrames; ++i)
        {
            const auto x = std::sin (juce::MathConstants<double>::twoPi * bin * i / windowFrames + phase);
            render.interleavedSamples[2 * i] = render.interleavedSamples[2 * i + 1] = static_cast<float> (x);
        }
        return measure (render, {0, windowFrames / 2}, {windowFrames / 2, windowFrames});
    };
    const auto first = tone (24, 0.0), shifted = tone (24, 1.0), higher = tone (48, 0.0);
    REQUIRE(first.has_value());
    REQUIRE(shifted.has_value());
    REQUIRE(higher.has_value());
    CHECK(first->spectrum[4] == doctest::Approx (1.0));
    CHECK(compareShape (first->spectrum, first->spectrum, shifted->spectrum, shifted->spectrum).matches());
    CHECK_FALSE(compareShape (first->spectrum, first->spectrum, higher->spectrum, higher->spectrum).matches());
}

TEST_CASE("differential evidence gives each component its own measured tolerance")
{
    using namespace differential;
    const auto metric = compare (0.25, 0.375, 0.75, 0.5, 0.0625);
    CHECK(metric.difference == 0.3125);
    CHECK(metric.referenceRepeat == 0.125);
    CHECK(metric.nativeRepeat == 0.25);
    CHECK(metric.tolerance() == 0.4375);
    CHECK(metric.matches());
    CHECK(compare (0, 0, unitFloor, unitFloor).matches());
    const auto shape = compareShape (std::array {0.0, 0.0}, std::array {1.0, 0.0},
                                    std::array {1.0, 0.001}, std::array {1.0, 0.001});
    CHECK(shape.index == 1);
    CHECK_FALSE(shape.matches());
    const auto json = juce::JSON::parse (juce::JSON::toString (scalarEvidence (shape)));
    REQUIRE(json.getDynamicObject() != nullptr);
    CHECK(static_cast<int> (json["index"]) == 1);
    CHECK(static_cast<double> (json["difference"]) == doctest::Approx (0.001));
    CHECK(static_cast<double> (json["tolerance"]) == unitFloor);
    CHECK_FALSE(static_cast<bool> (json["matches"]));
}
