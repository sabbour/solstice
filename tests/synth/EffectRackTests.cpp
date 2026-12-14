#include <doctest/doctest.h>

#include "EffectRack.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
using solstice::synth::EffectRack;
using solstice::synth::EffectRackConfig;
using solstice::synth::EffectRouting;
using solstice::synth::EffectType;
using solstice::synth::FilterType;

template<std::size_t Frames = 8>
struct LaneBuffer
{
    std::array<float, Frames> fx1Left {}, fx1Right {}, fx2Left {}, fx2Right {};
};

using Lanes = LaneBuffer<>;

template<std::size_t Frames>
void process (const EffectRackConfig& config, LaneBuffer<Frames>& lanes)
{
    EffectRack rack (config);
    rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                       lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
}

template<std::size_t Frames>
double rms (const std::array<float, Frames>& samples, std::size_t start = 0)
{
    double sum = 0.0;
    for (std::size_t i = start; i < samples.size(); ++i)
        sum += static_cast<double> (samples[i]) * samples[i];
    return std::sqrt (sum / static_cast<double> (samples.size() - start));
}

template<std::size_t Frames>
bool hasAudio (const std::array<float, Frames>& samples)
{
    return std::any_of (
        samples.begin(), samples.end(), [] (float sample) { return sample != 0.0F; });
}

constexpr double pi = 3.14159265358979323846;

template<std::size_t Frames>
void sine (std::array<float, Frames>& samples, double frequency, double sampleRate)
{
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float> (0.25 * std::sin (
            2.0 * pi * frequency * static_cast<double> (i) / sampleRate));
}
} // namespace

TEST_CASE("empty and powered-off effect slots pass both lanes unchanged")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].enabled = true;
    for (std::size_t slot = 1; slot < config.slots.size(); ++slot)
    {
        config.slots[slot].type = EffectType::UtilityGain;
        config.slots[slot].enabled = false;
        config.slots[slot].utilityGain = 0.0F;
    }
    Lanes lanes;
    lanes.fx1Left.fill (0.25F);
    lanes.fx1Right.fill (-0.5F);
    lanes.fx2Left.fill (0.75F);
    lanes.fx2Right.fill (-1.0F);
    const auto expected = lanes;
    process (config, lanes);
    CHECK(lanes.fx1Left == expected.fx1Left);
    CHECK(lanes.fx1Right == expected.fx1Right);
    CHECK(lanes.fx2Left == expected.fx2Left);
    CHECK(lanes.fx2Right == expected.fx2Right);
}

TEST_CASE("all 12 Utility Gain slots change the correct lane")
{
    for (std::size_t active = 0; active < 12; ++active)
    {
        CAPTURE(active);
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        config.slots[active] = {EffectType::UtilityGain, true, 0.5F};
        Lanes lanes;
        lanes.fx1Left.fill (0.5F);
        lanes.fx1Right.fill (-0.5F);
        lanes.fx2Left.fill (0.25F);
        lanes.fx2Right.fill (-0.25F);
        process (config, lanes);
        if (active < 6)
        {
            CHECK(lanes.fx1Left.front() == 0.25F);
            CHECK(lanes.fx1Right.front() == -0.25F);
            CHECK(lanes.fx2Left.front() == 0.25F);
            CHECK(lanes.fx2Right.front() == -0.25F);
        }
        else
        {
            CHECK(lanes.fx1Left.front() == 0.5F);
            CHECK(lanes.fx1Right.front() == -0.5F);
            CHECK(lanes.fx2Left.front() == 0.125F);
            CHECK(lanes.fx2Right.front() == -0.125F);
        }
    }
}

TEST_CASE("effect slots run in stored order inside each lane")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0] = {EffectType::UtilityGain, true, 0.5F};
    config.slots[5] = {EffectType::UtilityGain, true, 0.25F};
    config.slots[6] = {EffectType::UtilityGain, true, 2.0F};
    config.slots[11] = {EffectType::UtilityGain, true, 0.5F};
    Lanes lanes;
    lanes.fx1Left.fill (1.0F);
    lanes.fx2Left.fill (1.0F);
    process (config, lanes);
    CHECK(lanes.fx1Left.front() == 0.125F);
    CHECK(lanes.fx2Left.front() == 1.0F);
}

TEST_CASE("Mixed sends the processed FX 1 signal to FX 2 without a direct copy")
{
    for (const auto routing : {EffectRouting::Mixed, EffectRouting::Parallel})
    {
        CAPTURE(static_cast<int> (routing));
        EffectRackConfig config;
        config.routing = routing;
        config.slots[0] = {EffectType::UtilityGain, true, 0.5F};
        config.slots[6] = {EffectType::UtilityGain, true, 0.5F};
        Lanes lanes;
        lanes.fx1Left.fill (0.5F);
        lanes.fx2Left.fill (0.25F);
        process (config, lanes);
        CHECK(lanes.fx1Left.front() == (routing == EffectRouting::Mixed ? 0.0F : 0.25F));
        CHECK(lanes.fx2Left.front() == (routing == EffectRouting::Mixed ? 0.25F : 0.125F));
    }
}

TEST_CASE("effects bypass leaves both lane buffers unchanged")
{
    EffectRackConfig config;
    config.bypass = true;
    config.slots[0] = {EffectType::UtilityGain, true, 0.0F};
    Lanes lanes;
    lanes.fx1Left.fill (0.5F);
    lanes.fx2Left.fill (0.25F);
    const auto expected = lanes;
    process (config, lanes);
    CHECK(lanes.fx1Left == expected.fx1Left);
    CHECK(lanes.fx2Left == expected.fx2Left);
}

TEST_CASE("Bitcrusher reduces sample rate and amplitude resolution")
{
    EffectRackConfig neutral;
    neutral.routing = EffectRouting::Parallel;
    neutral.slots[0].type = EffectType::Bitcrusher;
    neutral.slots[0].enabled = true;
    Lanes identity;
    identity.fx1Left[0] = 0.12345678F;
    process (neutral, identity);
    CHECK(identity.fx1Left[0] == 0.12345678F);

    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::Bitcrusher;
    config.slots[0].enabled = true;
    config.slots[0].bitcrusher.crush = 1.0F;
    config.slots[0].bitcrusher.reduce = 1.0F;
    config.slots[0].bitcrusher.level = 0.5F;
    LaneBuffer<128> lanes;
    for (std::size_t frame = 0; frame < lanes.fx1Left.size(); ++frame)
    {
        lanes.fx1Left[frame] = frame < 64 ? 0.75F : 0.25F;
        lanes.fx1Right[frame] = frame < 64 ? -0.75F : -0.25F;
    }
    process (config, lanes);
    for (std::size_t frame = 0; frame < 64; ++frame)
    {
        CHECK(lanes.fx1Left[frame] == doctest::Approx (0.33387048));
        CHECK(lanes.fx1Right[frame] == doctest::Approx (-0.33387048));
    }
    for (std::size_t frame = 64; frame < lanes.fx1Left.size(); ++frame)
    {
        CHECK(lanes.fx1Left[frame] == 0.0F);
        CHECK(lanes.fx1Right[frame] == 0.0F);
    }
}

TEST_CASE("Simple Distortion creates a nonlinear output and supports a dry mix")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::SimpleDistortion;
    config.slots[0].enabled = true;
    config.slots[0].simpleDistortion.drive = 1.0F;
    config.slots[0].simpleDistortion.fuzz = 0.0F;
    config.slots[0].simpleDistortion.level = 1.0F;
    LaneBuffer<1024> lanes;
    sine (lanes.fx1Left, 440.0, 48000.0);
    const auto input = lanes.fx1Left;
    process (config, lanes);
    REQUIRE(hasAudio (lanes.fx1Left));
    CHECK(lanes.fx1Left != input);

    config.slots[0].simpleDistortion.dryWet = 0.0F;
    LaneBuffer<1024> dry;
    dry.fx1Left = input;
    process (config, dry);
    CHECK(dry.fx1Left == input);

    config.slots[0].simpleDistortion.level = 0.4F;
    dry.fx1Left = input;
    process (config, dry);
    CHECK(rms (dry.fx1Left) / rms (input) == doctest::Approx (0.24750067));
}

TEST_CASE("five-band EQ applies the stored peaking response")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::Equalizer;
    config.slots[0].enabled = true;
    constexpr std::size_t target = 2;
    config.slots[0].equalizer.bands[target].frequency = static_cast<float> (
        std::log (1000.0 / 20.0) / std::log (750.0));
    config.slots[0].equalizer.bands[target].gain = 0.25F;
    config.slots[0].equalizer.bands[target].q = 0.2F;
    LaneBuffer<8192> lanes;
    sine (lanes.fx1Left, 1000.0, 48000.0);
    const auto input = rms (lanes.fx1Left, 512);
    process (config, lanes);
    const auto output = rms (lanes.fx1Left, 512);
    CHECK(output / input == doctest::Approx (2.0).epsilon (0.02));
}

TEST_CASE("Effect Filter attenuates high frequencies and supports Dry / Wet")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::Filter;
    config.slots[0].enabled = true;
    config.slots[0].filter.filter.type = FilterType::LP12;
    config.slots[0].filter.filter.cutoffHz = 1000.0;
    LaneBuffer<4096> low, high, dry;
    sine (low.fx1Left, 1000.0, 48000.0);
    sine (high.fx1Left, 8000.0, 48000.0);
    process (config, low);
    process (config, high);
    CHECK(rms (high.fx1Left, 512) < 0.1 * rms (low.fx1Left, 512));

    config.slots[0].filter.dryWet = 0.0F;
    sine (dry.fx1Left, 8000.0, 48000.0);
    const auto input = dry.fx1Left;
    process (config, dry);
    CHECK(dry.fx1Left == input);
}

TEST_CASE("implemented effects accept a deterministic musical note and release tail")
{
    for (const auto type : {EffectType::Bitcrusher, EffectType::SimpleDistortion,
                            EffectType::Equalizer, EffectType::Filter,
                            EffectType::UtilityGain})
    {
        CAPTURE(static_cast<int> (type));
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        config.slots[0].type = type;
        config.slots[0].enabled = true;
        LaneBuffer<4096> lanes;
        for (std::size_t frame = 0; frame < 1024; ++frame)
        {
            const auto envelope = 1.0 - static_cast<double> (frame) / 1024.0;
            lanes.fx1Left[frame] = static_cast<float> (
                0.25 * envelope
                * std::sin (2.0 * pi * 293.6648 * static_cast<double> (frame) / 48000.0));
            lanes.fx1Right[frame] = -0.5F * lanes.fx1Left[frame];
        }
        process (config, lanes);
        CHECK(hasAudio (lanes.fx1Left));
        CHECK(std::all_of (lanes.fx1Left.begin(), lanes.fx1Left.end(),
            [] (const float value) { return std::isfinite (value); }));
        CHECK(std::all_of (lanes.fx1Right.begin(), lanes.fx1Right.end(),
            [] (const float value) { return std::isfinite (value); }));
    }
}
