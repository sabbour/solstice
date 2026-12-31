#include <doctest/doctest.h>

#include "EffectRack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
using solstice::synth::EffectRack;
using solstice::synth::EffectRackConfig;
using solstice::synth::EffectRouting;
using solstice::synth::EffectType;
using solstice::synth::EqualizerBandType;
using solstice::synth::FilterType;

template<std::size_t Frames = 8>
struct LaneBuffer
{
    std::array<float, Frames> fx1Left {}, fx1Right {}, fx2Left {}, fx2Right {};
};

using Lanes = LaneBuffer<>;

template<std::size_t Frames>
void process (const EffectRackConfig& config, LaneBuffer<Frames>& lanes, double rate = 48000.0,
              double bpm = 120.0)
{
    EffectRack rack (config, rate);
    rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                       lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size(), bpm);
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
constexpr std::size_t effectBlockFrames = 512;
static_assert (! noexcept (EffectRack (std::declval<const EffectRackConfig&>())));
static_assert (noexcept (std::declval<EffectRack&>().reset()));
static_assert (noexcept (std::declval<EffectRack&>().adoptUtilityStateFrom (
    std::declval<EffectRack&>())));
static_assert (noexcept (std::declval<EffectRack&>().setChorus (0, 0.0F, 0.0F, 0.0F, 0.0F)));
static_assert (noexcept (std::declval<EffectRack&>().setRoutingFeedback (0.0F)));
static_assert (noexcept (std::declval<EffectRack&>().setSlotControl (0, 75, 0.0F)));
static_assert (noexcept (solstice::synth::limitDelayStorage (
    std::declval<EffectRackConfig&>(), 48000.0)));
static_assert (noexcept (std::declval<EffectRack&>().processBlock (
    static_cast<float*> (nullptr), static_cast<float*> (nullptr),
    static_cast<float*> (nullptr), static_cast<float*> (nullptr), 0)));

template<std::size_t Frames>
void sine (std::array<float, Frames>& samples, double frequency, double sampleRate)
{
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float> (0.25 * std::sin (
            2.0 * pi * frequency * static_cast<double> (i) / sampleRate));
}

float utilityPanAngle (float pan)
{
    return 0.5F * (pan + 1.0F) * 1.5707963267948966F;
}

float utilityPanGain (float angle)
{
    const float squared = angle * angle;
    return 1.0F - squared * (0.510187924F - 0.0425156616F * squared);
}

EffectRackConfig utilityConfig (std::size_t slot = 0)
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[slot].type = EffectType::UtilityGain;
    config.slots[slot].enabled = true;
    return config;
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
            CHECK(lanes.fx1Left.front()
                  == doctest::Approx (0.25F * 0.99202526F).epsilon (1e-6));
            CHECK(lanes.fx1Right.front()
                  == doctest::Approx (-0.25F * 0.99202526F).epsilon (1e-6));
            CHECK(lanes.fx2Left.front() == 0.25F);
            CHECK(lanes.fx2Right.front() == -0.25F);
        }
        else
        {
            CHECK(lanes.fx1Left.front() == 0.5F);
            CHECK(lanes.fx1Right.front() == -0.5F);
            CHECK(lanes.fx2Left.front()
                  == doctest::Approx (0.125F * 0.99202526F).epsilon (1e-6));
            CHECK(lanes.fx2Right.front()
                  == doctest::Approx (-0.125F * 0.99202526F).epsilon (1e-6));
        }
    }
}

TEST_CASE("Utility Pan uses the quartic law in both directions")
{
    constexpr std::array<float, 5> positive {0.0F, 0.25F, 0.5F, 0.75F, 1.0F};
    constexpr std::array<float, 5> leftGains {
        0.99202526F, 0.77465224F, 0.5286352F, 0.26577044F, -0.00000016858739F};
    constexpr std::array<float, 5> rightGains {
        0.99202526F, 1.1711024F, 1.3043768F, 1.3864862F, 1.4142135F};
    for (std::size_t lane = 0; lane < 2; ++lane)
    {
        CAPTURE(lane);
        for (std::size_t index = 0; index < positive.size(); ++index)
        {
            CAPTURE(positive[index]);
            auto check = [&] (const float pan, const float expectedLeft, const float expectedRight)
            {
                auto config = utilityConfig (lane == 0 ? 0 : 6);
                auto& utility = config.slots[lane == 0 ? 0 : 6];
                utility.utilityGain = 1.0F;
                utility.utilityPanAngle = utilityPanAngle (pan);
                LaneBuffer<1> leftImpulse;
                if (lane == 0)
                    leftImpulse.fx1Left[0] = 1.0F;
                else
                    leftImpulse.fx2Left[0] = 1.0F;
                process (config, leftImpulse);
                const float actualLeft = lane == 0
                    ? leftImpulse.fx1Left[0] : leftImpulse.fx2Left[0];
                CHECK(actualLeft == doctest::Approx (expectedLeft).epsilon (1e-6));

                LaneBuffer<1> rightImpulse;
                if (lane == 0)
                    rightImpulse.fx1Right[0] = 1.0F;
                else
                    rightImpulse.fx2Right[0] = 1.0F;
                process (config, rightImpulse);
                const float actualRight = lane == 0
                    ? rightImpulse.fx1Right[0] : rightImpulse.fx2Right[0];
                CHECK(actualRight == doctest::Approx (expectedRight).epsilon (1e-6));
            };
            check (positive[index], leftGains[index], rightGains[index]);
            check (-positive[index], rightGains[index], leftGains[index]);
        }
    }
}

TEST_CASE("Utility applies Pan before every output selection and polarity")
{
    using Matrix = std::array<std::array<float, 2>, 2>;
    constexpr std::array<Matrix, 4> selections {{
        Matrix {{{1.0F, 0.0F}, {0.0F, 1.0F}}},
        Matrix {{{1.0F, 0.0F}, {1.0F, 0.0F}}},
        Matrix {{{0.0F, 1.0F}, {0.0F, 1.0F}}},
        Matrix {{{0.0F, 1.0F}, {1.0F, 0.0F}}}
    }};
    for (std::size_t output = 0; output < selections.size(); ++output)
        for (int phases = 0; phases < 4; ++phases)
        {
            CAPTURE(output);
            CAPTURE(phases);
            auto config = utilityConfig();
            auto& utility = config.slots[0];
            utility.utilityGain = 1.0F;
            utility.utilitySide = 2.0F;
            utility.utilityPanAngle = utilityPanAngle (0.5F);
            utility.utilityOutput = selections[output];
            utility.utilityPhaseLeft = (phases & 1) != 0;
            utility.utilityPhaseRight = (phases & 2) != 0;
            LaneBuffer<1> lanes;
            lanes.fx1Left[0] = 1.0F;
            lanes.fx1Right[0] = 0.0F;
            process (config, lanes);
            const float panLeft = 1.5F * utilityPanGain (utility.utilityPanAngle);
            const float panRight = -0.5F * utilityPanGain (
                1.5707963267948966F - utility.utilityPanAngle);
            const auto selectedLeft =
                utility.utilityOutput[0][0] * panLeft
                + utility.utilityOutput[0][1] * panRight;
            const auto selectedRight =
                utility.utilityOutput[1][0] * panLeft
                + utility.utilityOutput[1][1] * panRight;
            const float expectedLeft =
                (utility.utilityPhaseLeft ? -1.0F : 1.0F)
                * selectedLeft * 1.4142135623730951F;
            const float expectedRight =
                (utility.utilityPhaseRight ? -1.0F : 1.0F)
                * selectedRight * 1.4142135623730951F;
            CHECK(lanes.fx1Left[0] == doctest::Approx (expectedLeft).epsilon (1e-6));
            CHECK(lanes.fx1Right[0] == doctest::Approx (expectedRight).epsilon (1e-6));
        }
}

TEST_CASE("Utility live changes ramp, split identically, and reset to the target")
{
    for (const double rate : {44100.0, 48000.0, 96000.0})
    {
        CAPTURE(rate);
        auto before = utilityConfig();
        before.slots[0].utilityGain = 0.0F;
        auto after = before;
        after.slots[0].utilityGain = 1.0F;
        EffectRack previous (before, rate);
        EffectRack whole (after, rate);
        whole.adoptUtilityStateFrom (previous);
        EffectRack reset (after, rate);
        EffectRack resetPrevious (before, rate);
        reset.adoptUtilityStateFrom (resetPrevious);

        LaneBuffer<1000> lanes;
        lanes.fx1Left.fill (1.0F);
        lanes.fx1Right.fill (1.0F);
        whole.processBlock (
            lanes.fx1Left.data(), lanes.fx1Right.data(),
            lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
        const auto frames = static_cast<std::size_t> (
            std::floor (static_cast<double> (static_cast<float> (0.01))
                        * static_cast<double> (static_cast<float> (rate))));
        const float center = 0.99202526F;
        CHECK(lanes.fx1Left[0]
              == doctest::Approx (center / static_cast<float> (frames)).epsilon (1e-6));
        CHECK(lanes.fx1Left[frames - 1]
              == doctest::Approx (center).epsilon (1e-6));

        reset.processBlock (
            lanes.fx1Left.data(), lanes.fx1Right.data(),
            lanes.fx2Left.data(), lanes.fx2Right.data(), 13);
        reset.reset();
        lanes.fx1Left[0] = lanes.fx1Right[0] = 1.0F;
        reset.processBlock (
            lanes.fx1Left.data(), lanes.fx1Right.data(),
            lanes.fx2Left.data(), lanes.fx2Right.data(), 1);
        CHECK(lanes.fx1Left[0] == doctest::Approx (center).epsilon (1e-6));

        auto split = utilityConfig();
        split.slots[0].utilityGain = 0.0F;
        EffectRack splitPrevious (split, rate);
        split.slots[0].utilityGain = 1.0F;
        EffectRack irregular (split, rate);
        irregular.adoptUtilityStateFrom (splitPrevious);
        LaneBuffer<1000> regularLanes, irregularLanes;
        regularLanes.fx1Left.fill (1.0F);
        regularLanes.fx1Right.fill (1.0F);
        irregularLanes = regularLanes;
        EffectRack regularPrevious (before, rate);
        EffectRack regular (after, rate);
        regular.adoptUtilityStateFrom (regularPrevious);
        regular.processBlock (
            regularLanes.fx1Left.data(), regularLanes.fx1Right.data(),
            regularLanes.fx2Left.data(), regularLanes.fx2Right.data(), 613);
        std::size_t start = 0;
        for (const auto count : {17U, 1U, 209U, 386U})
        {
            irregular.processBlock (
                irregularLanes.fx1Left.data() + start,
                irregularLanes.fx1Right.data() + start,
                irregularLanes.fx2Left.data() + start,
                irregularLanes.fx2Right.data() + start, count);
            start += count;
        }
        CHECK(irregularLanes.fx1Left == regularLanes.fx1Left);
        CHECK(irregularLanes.fx1Right == regularLanes.fx1Right);
    }
}

TEST_CASE("Utility live ramps are independent in both lanes")
{
    auto before = utilityConfig();
    auto& first = before.slots[0];
    auto& second = before.slots[6];
    first.utilityGain = second.utilityGain = 0.0F;
    second.type = EffectType::UtilityGain;
    second.enabled = true;
    auto after = before;
    after.slots[0].utilityGain = 1.0F;
    after.slots[6].utilityGain = 0.5F;
    EffectRack previous (before);
    EffectRack next (after);
    next.adoptUtilityStateFrom (previous);
    LaneBuffer<1> lanes;
    lanes.fx1Left[0] = lanes.fx1Right[0] = 1.0F;
    lanes.fx2Left[0] = lanes.fx2Right[0] = 1.0F;
    next.processBlock (
        lanes.fx1Left.data(), lanes.fx1Right.data(),
        lanes.fx2Left.data(), lanes.fx2Right.data(), 1);
    CHECK(lanes.fx1Left[0] > lanes.fx2Left[0]);
    CHECK(lanes.fx1Left[0] == doctest::Approx (0.99202526F / 479.0F).epsilon (1e-6));
    CHECK(lanes.fx2Left[0] == doctest::Approx (0.5F * lanes.fx1Left[0]).epsilon (1e-6));
}

TEST_CASE("Utility structural changes start at the target")
{
    auto before = utilityConfig();
    before.slots[0].utilityGain = 0.0F;
    auto moved = utilityConfig();
    moved.slots[0].utilityGain = 1.0F;
    moved.slots[1].type = EffectType::UtilityGain;
    moved.slots[1].enabled = true;
    EffectRack previous (before);
    EffectRack next (moved);
    next.adoptUtilityStateFrom (previous);
    LaneBuffer<1> lanes;
    lanes.fx1Left[0] = lanes.fx1Right[0] = 1.0F;
    next.processBlock (
        lanes.fx1Left.data(), lanes.fx1Right.data(),
        lanes.fx2Left.data(), lanes.fx2Right.data(), 1);
    CHECK(lanes.fx1Left[0] > 0.9F);
}

TEST_CASE("delay storage preflight counts every delay type")
{
    using solstice::synth::maximumSimpleDelayRackFrames;
    using solstice::synth::maximumSimpleDelayRingFrames;
    using solstice::synth::planSimpleDelayStorage;

    for (const auto type :
         {EffectType::ModelDelay, EffectType::GrainDelay})
    {
        CAPTURE(static_cast<int> (type));
        EffectRackConfig config;
        auto& full = config.slots[0];
        full.type = EffectType::SimpleDelay;
        full.enabled = true;
        full.delay.length = {1.0, 1.0};
        full.delay.sync = true;
        full.delay.link = true;
        auto& second = config.slots[1];
        second.type = type;
        second.enabled = true;
        second.delay.length = {0.0, 0.0};
        second.grainDelay.time = 0.0;

        const auto one = planSimpleDelayStorage (config, 384000.0);
        CHECK_FALSE(one.valid);
        CHECK(one.exceededSlot == 2);
        CHECK(one.totalFrames == maximumSimpleDelayRingFrames);
        CHECK(one.totalFrames == maximumSimpleDelayRackFrames);
        CHECK_THROWS_AS (EffectRack (config, 384000.0),
                         solstice::synth::EffectRackStorageError);
    }
}

TEST_CASE("delay storage fallback disables only slots that exceed the budget")
{
    using solstice::synth::limitDelayStorage;
    using solstice::synth::planSimpleDelayStorage;
    EffectRackConfig config;
    config.slots[0].type = EffectType::SimpleDelay;
    config.slots[0].enabled = true;
    config.slots[0].delay = {{1.0, 1.0}, true, true};
    config.slots[8].type = EffectType::GrainDelay;
    config.slots[8].enabled = true;
    config.slots[8].delay.sync = true;
    config.slots[8].grainDelay.time = 1.0;
    config.slots[9].type = EffectType::UtilityGain;
    config.slots[9].enabled = true;
    CHECK(limitDelayStorage (config, 48000.0) == 0);
    CHECK(config.slots[8].enabled);
    CHECK(limitDelayStorage (config, 384000.0) == 9);
    CHECK(config.slots[0].enabled);
    CHECK_FALSE(config.slots[8].enabled);
    CHECK(config.slots[9].enabled);
    CHECK(planSimpleDelayStorage (config, 384000.0).valid);
    CHECK(limitDelayStorage (config, 384000.0) == 0);
}

TEST_CASE("Flanger storage preflight bounds twelve maximum-rate stereo rings")
{
    using solstice::synth::planSimpleDelayStorage;
    EffectRackConfig config;
    for (auto& slot : config.slots)
    {
        slot.type = EffectType::Flanger;
        slot.enabled = true;
    }
    const auto plan = planSimpleDelayStorage (config, 384000.0);
    REQUIRE(plan.valid);
    CHECK(plan.totalFrames == 12 * 8192);
    EffectRack rack (config, 384000.0);
    rack.reset();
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
    CHECK(lanes.fx1Left.front()
          == doctest::Approx (0.125F * 0.99202526F * 0.99202526F).epsilon (1e-6));
    CHECK(lanes.fx2Left.front()
          == doctest::Approx (0.99202526F * 0.99202526F).epsilon (1e-6));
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
        if (routing == EffectRouting::Mixed)
            CHECK(lanes.fx1Left.front() == 0.0F);
        else
            CHECK(lanes.fx1Left.front()
                  == doctest::Approx (0.25F * 0.99202526F).epsilon (1e-6));
        CHECK(lanes.fx2Left.front() == doctest::Approx (
            routing == EffectRouting::Mixed
                ? (0.25F + 0.25F * 0.99202526F) * 0.5F * 0.99202526F
                : 0.125F * 0.99202526F).epsilon (1e-6));
    }
}

TEST_CASE("feedback routing conditions stereo lanes and returns after 140 samples")
{
    EffectRackConfig config;
    config.routing = EffectRouting::ParallelFeedback;
    config.feedback = 0.5F;
    LaneBuffer<384> lanes;
    lanes.fx1Left[0] = 0.25F;
    lanes.fx1Right[0] = -0.125F;
    const auto expectedLeftInput = lanes.fx1Left;
    const auto expectedRightInput = lanes.fx1Right;
    EffectRack rack (config, 48000.0);
    rack.processBlock (
        lanes.fx1Left.data(), lanes.fx1Right.data(),
        lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());

    constexpr std::size_t delayFrames = 140;
    constexpr double rate = 48000.0;
    const double envelopeCoefficient =
        -std::expm1 (-1.0 / (0.010 * rate));
    std::array<std::array<float, delayFrames>, 2> delay {};
    std::array<double, 2> envelopes {};
    std::size_t write = 0;
    for (std::size_t frame = 0; frame < lanes.fx1Left.size(); ++frame)
    {
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto input = channel == 0
                ? static_cast<double> (expectedLeftInput[frame])
                : static_cast<double> (expectedRightInput[frame]);
            const double sample = input + 0.5 * delay[channel][write];
            auto& envelope = envelopes[channel];
            envelope += envelopeCoefficient * (std::abs (sample) - envelope);
            const auto expected = static_cast<float> (
                sample / std::sqrt (
                    1.0 + 0.3 * sample * sample + 3.0 * envelope * envelope));
            delay[channel][write] = expected;
            const auto actual = channel == 0
                ? lanes.fx1Left[frame] : lanes.fx1Right[frame];
            CHECK(actual == doctest::Approx (expected).epsilon (1e-6));
        }
        if (++write == delayFrames)
            write = 0;
    }
    CHECK(lanes.fx1Left[139] == 0.0F);
    CHECK(lanes.fx1Left[140] > 0.0F);
    CHECK(lanes.fx1Right[140] < 0.0F);
}

TEST_CASE("feedback Mixed routes FX 1 after feedback and Parallel keeps its return")
{
    for (const auto routing : {
             EffectRouting::MixedFeedback, EffectRouting::ParallelFeedback})
    {
        CAPTURE(static_cast<int> (routing));
        EffectRackConfig config;
        config.routing = routing;
        config.feedback = 0.5F;
        LaneBuffer<160> lanes;
        lanes.fx1Left[0] = 0.25F;
        lanes.fx1Right[0] = -0.125F;
        lanes.fx2Left.fill (0.1F);
        lanes.fx2Right.fill (-0.05F);
        EffectRack rack (config, 48000.0);
        rack.processBlock (
            lanes.fx1Left.data(), lanes.fx1Right.data(),
            lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
        const auto conditioned = static_cast<float> (
            0.25 / std::sqrt (
                1.0 + 0.3 * 0.25 * 0.25
                + 3.0 * std::pow (
                    -std::expm1 (-1.0 / (0.010 * 48000.0)) * 0.25, 2.0)));
        if (routing == EffectRouting::MixedFeedback)
        {
            CHECK(lanes.fx1Left.front() == 0.0F);
            CHECK(lanes.fx1Right.front() == 0.0F);
            CHECK(lanes.fx2Left.front()
                  == doctest::Approx (0.1F + conditioned).epsilon (1e-6));
            CHECK(lanes.fx2Left[140] != 0.1F);
        }
        else
        {
            CHECK(lanes.fx1Left.front()
                  == doctest::Approx (conditioned).epsilon (1e-6));
            CHECK(lanes.fx2Left.front() == 0.1F);
            CHECK(lanes.fx2Left[140] == 0.1F);
            CHECK(lanes.fx1Left[140] != 0.0F);
        }
    }
}

TEST_CASE("feedback delay is reset and independent of block splits")
{
    EffectRackConfig config;
    config.routing = EffectRouting::ParallelFeedback;
    config.feedback = 0.75F;
    std::array<float, 640> inputLeft {}, inputRight {}, continuousLeft, continuousRight;
    std::array<float, 640> splitLeft {}, splitRight {};
    std::array<float, 640> resetLeft, resetRight;
    inputLeft[0] = 0.25F;
    inputRight[0] = -0.1F;
    inputLeft[311] = -0.2F;
    inputRight[411] = 0.15F;
    continuousLeft = inputLeft;
    continuousRight = inputRight;
    EffectRack continuous (config, 48000.0);
    std::array<float, 640> continuousOtherLeft {}, continuousOtherRight {};
    continuous.processBlock (
        continuousLeft.data(), continuousRight.data(),
        continuousOtherLeft.data(), continuousOtherRight.data(),
        continuousLeft.size());
    EffectRack split (config, 48000.0);
    splitLeft = inputLeft;
    splitRight = inputRight;
    std::array<float, 640> splitOtherLeft {}, splitOtherRight {};
    for (const auto start : {0, 97, 233, 511})
    {
        const auto end = start == 0 ? 97 : start == 97 ? 233
            : start == 233 ? 511 : static_cast<int> (splitLeft.size());
        split.processBlock (
            splitLeft.data() + start, splitRight.data() + start,
            splitOtherLeft.data() + start, splitOtherRight.data() + start,
            static_cast<std::size_t> (end - start));
    }
    CHECK(splitLeft == continuousLeft);
    CHECK(splitRight == continuousRight);

    split.reset();
    resetLeft = inputLeft;
    resetRight = inputRight;
    std::fill (splitOtherLeft.begin(), splitOtherLeft.end(), 0.0F);
    std::fill (splitOtherRight.begin(), splitOtherRight.end(), 0.0F);
    split.processBlock (
        resetLeft.data(), resetRight.data(),
        splitOtherLeft.data(), splitOtherRight.data(), resetLeft.size());
    CHECK(resetLeft == continuousLeft);
    CHECK(resetRight == continuousRight);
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

TEST_CASE("Compressor tracks the stereo average across blocks and resets its detector")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Compressor;
    slot.enabled = true;
    slot.compressor.threshold = 2.0F / 3.0F;
    slot.compressor.ratio = 0.0F;
    slot.compressor.attack = 0.0F;
    slot.compressor.release = 0.0F;
    EffectRack rack (config, 10000.0);
    const auto block = [&] (float left, float right)
    {
        LaneBuffer<100> lanes;
        lanes.fx1Left.fill (left);
        lanes.fx1Right.fill (right);
        rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                           lanes.fx2Left.data(), lanes.fx2Right.data(), 100);
        return lanes;
    };

    // At 10 kHz, one sample halves the attack error. A full block halves the release error.
    const auto loud = block (0.75F, 0.25F);
    CHECK(loud.fx1Left.front() == doctest::Approx (0.3741805));
    CHECK(loud.fx1Right.front() == doctest::Approx (0.1285789));
    CHECK(loud.fx1Left.back() == doctest::Approx (0.3267675));
    const auto side = block (0.125F, -0.125F);
    CHECK(side.fx1Left.back() == doctest::Approx (0.0720765));
    CHECK(side.fx1Right.back() == -side.fx1Left.back());
    rack.reset();
    CHECK(block (0.75F, 0.25F).fx1Left == loud.fx1Left);
}

TEST_CASE("Compressor applies both gains and soft clipping before the dry mix")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[11];
    slot.type = EffectType::Compressor;
    slot.enabled = true;
    slot.compressor.inGain = 0.5F;
    slot.compressor.outGain = 0.5F;
    for (const auto mix : {0.0F, 0.5F, 1.0F})
    {
        slot.compressor.dryWet = mix;
        Lanes lanes;
        lanes.fx2Left.fill (0.125F);
        lanes.fx2Right.fill (-0.01F);
        process (config, lanes);
        CHECK(lanes.fx2Left.front() == doctest::Approx (0.125 + mix * (0.9999843 - 0.125)));
        CHECK(lanes.fx2Right.front() == doctest::Approx (-0.01 - mix * 0.298947));
    }
}

TEST_CASE("Model Distortion maps all 25 kinds and keeps zero mix exact")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::ModelDistortion;
    slot.enabled = true;
    slot.modelDistortion.drive = 0.75F;
    slot.modelDistortion.inputGain = 0.8F;
    slot.modelDistortion.outputGain = 0.7F;
    std::array<std::array<float, 512>, 25> outputs {};
    for (int kind = 0; kind < 25; ++kind)
    {
        CAPTURE(kind);
        slot.modelDistortion.kind = kind;
        LaneBuffer<512> input;
        sine (input.fx1Left, 311.0, 48000.0);
        sine (input.fx1Right, 997.0, 48000.0);
        process (config, input);
        outputs[static_cast<std::size_t> (kind)] = input.fx1Left;
        CHECK(hasAudio (input.fx1Left));
        CHECK(std::all_of (
            input.fx1Left.begin(), input.fx1Left.end(),
            [] (float value) { return std::isfinite (value); }));
        CHECK(std::all_of (
            input.fx1Right.begin(), input.fx1Right.end(),
            [] (float value) { return std::isfinite (value); }));
    }
    std::set<std::size_t> fingerprints;
    for (const auto& output : outputs)
        fingerprints.insert (std::hash<std::string_view> {} (
            std::string_view (reinterpret_cast<const char*> (output.data()),
                              output.size() * sizeof (float))));
    CHECK(fingerprints.size() >= 20);

    slot.modelDistortion.kind = 24;
    slot.modelDistortion.dryWet = 0.0F;
    LaneBuffer<512> dry;
    sine (dry.fx1Left, 433.0, 48000.0);
    sine (dry.fx1Right, 733.0, 48000.0);
    const auto expected = dry;
    process (config, dry);
    CHECK(dry.fx1Left == expected.fx1Left);
    CHECK(dry.fx1Right == expected.fx1Right);
}

TEST_CASE("Model Distortion controls are audible and reset preserves the warm state")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::ModelDistortion;
    slot.enabled = true;
    slot.modelDistortion.kind = 2;
    slot.modelDistortion.drive = 0.8F;
    slot.modelDistortion.inputGain = 0.6F;
    slot.modelDistortion.outputGain = 0.8F;
    LaneBuffer<1024> source;
    sine (source.fx1Left, 220.0, 48000.0);
    sine (source.fx1Right, 661.0, 48000.0);

    const auto render = [&] (const EffectRackConfig& selected)
    {
        auto lanes = source;
        process (selected, lanes);
        return lanes;
    };
    const auto baseline = render (config);
    for (const auto control : {0, 1, 2, 3, 4, 5})
    {
        auto changed = config;
        auto& model = changed.slots[0].modelDistortion;
        if (control == 0) model.drive = 0.1F;
        if (control == 1) model.lowCut = 0.45F;
        if (control == 2) model.highCut = 0.55F;
        if (control == 3) model.inputGain = 0.4F;
        if (control == 4) model.outputGain = 0.45F;
        if (control == 5) model.dryWet = 0.25F;
        const auto output = render (changed);
        CHECK(output.fx1Left != baseline.fx1Left);
        CHECK(output.fx1Right != baseline.fx1Right);
    }
    for (const auto mix : {0.5F, 1.0F})
    {
        auto lowGain = config;
        auto& low = lowGain.slots[0].modelDistortion;
        low.dryWet = mix;
        low.outputGain = 0.45F;
        auto highGain = lowGain;
        highGain.slots[0].modelDistortion.outputGain = 0.8F;
        CHECK(render (lowGain).fx1Left != render (highGain).fx1Left);
    }

    slot.modelDistortion.kind = 6;
    auto whole = source, split = source;
    EffectRack wholeRack (config), splitRack (config);
    wholeRack.processBlock (
        whole.fx1Left.data(), whole.fx1Right.data(),
        whole.fx2Left.data(), whole.fx2Right.data(), whole.fx1Left.size());
    splitRack.processBlock (
        split.fx1Left.data(), split.fx1Right.data(),
        split.fx2Left.data(), split.fx2Right.data(), 113);
    splitRack.processBlock (
        split.fx1Left.data() + 113, split.fx1Right.data() + 113,
        split.fx2Left.data() + 113, split.fx2Right.data() + 113, 911);
    CHECK(split.fx1Left == whole.fx1Left);
    CHECK(split.fx1Right == whole.fx1Right);

    EffectRack fresh (config), reset (config);
    reset.processBlock (
        split.fx1Left.data(), split.fx1Right.data(),
        split.fx2Left.data(), split.fx2Right.data(), 1024);
    reset.reset();
    auto resetOutput = source;
    auto freshOutput = source;
    reset.processBlock (
        resetOutput.fx1Left.data(), resetOutput.fx1Right.data(),
        resetOutput.fx2Left.data(), resetOutput.fx2Right.data(), 1024);
    fresh.processBlock (
        freshOutput.fx1Left.data(), freshOutput.fx1Right.data(),
        freshOutput.fx2Left.data(), freshOutput.fx2Right.data(), 1024);
    CHECK(resetOutput.fx1Left == freshOutput.fx1Left);
    CHECK(resetOutput.fx1Right == freshOutput.fx1Right);
}

TEST_CASE("Noise Gate opens one stereo gain from either channel and honors dry mix")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::NoiseGate;
    slot.enabled = true;
    slot.noiseGate.threshold = 0.5F;
    slot.noiseGate.attack = 0.0F;
    slot.noiseGate.dryWet = 1.0F;

    LaneBuffer<256> gated;
    gated.fx1Left.fill (0.1F);
    gated.fx1Right.fill (-0.1F);
    process (config, gated);
    CHECK(gated.fx1Left.back() > 0.09F);
    CHECK(gated.fx1Right.back() < -0.09F);

    slot.noiseGate.dryWet = 0.0F;
    LaneBuffer<256> dry;
    dry.fx1Left.fill (0.1F);
    dry.fx1Right.fill (-0.1F);
    const auto expected = dry;
    process (config, dry);
    CHECK(dry.fx1Left == expected.fx1Left);
    CHECK(dry.fx1Right == expected.fx1Right);
}

TEST_CASE("Noise Gate filters only the detector input")
{
    for (const auto filter : {"low", "high"})
    {
        CAPTURE(filter);
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::NoiseGate;
        slot.enabled = true;
        slot.noiseGate.threshold = 0.55F;
        slot.noiseGate.attack = 0.0F;
        slot.noiseGate.dryWet = 1.0F;
        if (filter == std::string_view {"low"})
            slot.noiseGate.lowPass = 0.0F;
        else
            slot.noiseGate.highPass = 1.0F;
        LaneBuffer<2048> blocked;
        sine (blocked.fx1Left, 1000.0, 48000.0);
        blocked.fx1Right = blocked.fx1Left;
        process (config, blocked);
        CHECK(rms (blocked.fx1Left, 1024) < 0.001);

        if (filter == std::string_view {"low"})
            slot.noiseGate.lowPass = 1.0F;
        else
            slot.noiseGate.highPass = 0.0F;
        LaneBuffer<2048> passed;
        sine (passed.fx1Left, 1000.0, 48000.0);
        passed.fx1Right = passed.fx1Left;
        process (config, passed);
        CHECK(rms (passed.fx1Left, 1024) > 0.1);
    }
}

TEST_CASE("Noise Gate hold, release, retrigger, and reset keep one timeline")
{
    const auto make = [] (float hold, float release)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::NoiseGate;
        slot.enabled = true;
        slot.noiseGate.attack = 0.0F;
        slot.noiseGate.hold = hold;
        slot.noiseGate.release = release;
        slot.noiseGate.threshold = 0.5F;
        slot.noiseGate.hysteresis = 1.0F;
        slot.noiseGate.dryWet = 1.0F;
        return config;
    };
    const auto render = [] (const EffectRackConfig& config)
    {
        LaneBuffer<2048> lanes;
        std::fill_n (lanes.fx1Left.begin(), 128, 0.2F);
        std::fill_n (lanes.fx1Right.begin(), 128, 0.2F);
        std::fill (lanes.fx1Left.begin() + 128, lanes.fx1Left.end(), 0.01F);
        std::fill (lanes.fx1Right.begin() + 128, lanes.fx1Right.end(), 0.01F);
        process (config, lanes);
        return lanes.fx1Left;
    };
    const auto shortHold = render (make (0.0F, 0.0F));
    const auto longHold = render (make (1.0F, 0.0F));
    const auto slowRelease = render (make (0.0F, 1.0F));
    CHECK(rms (longHold, 192) > 4.0 * rms (shortHold, 192));
    CHECK(rms (slowRelease, 192) > 4.0 * rms (shortHold, 192));

    EffectRackConfig config = make (1.0F, 0.0F);
    EffectRack rack (config);
    LaneBuffer<512> first, second;
    first.fx1Left.fill (0.2F);
    first.fx1Right.fill (0.2F);
    rack.processBlock (first.fx1Left.data(), first.fx1Right.data(),
                       first.fx2Left.data(), first.fx2Right.data(), 512);
    second.fx1Left.fill (0.01F);
    second.fx1Right.fill (0.01F);
    rack.processBlock (second.fx1Left.data(), second.fx1Right.data(),
                       second.fx2Left.data(), second.fx2Right.data(), 512);
    CHECK(second.fx1Left.back() > 0.009F);
    rack.reset();
    std::fill (second.fx1Left.begin(), second.fx1Left.end(), 0.01F);
    std::fill (second.fx1Right.begin(), second.fx1Right.end(), 0.01F);
    rack.processBlock (second.fx1Left.data(), second.fx1Right.data(),
                       second.fx2Left.data(), second.fx2Right.data(), 512);
    CHECK(second.fx1Left.back() == 0.0F);

    const auto checkReset = [] (const EffectRackConfig& config,
                                std::size_t loudFrames, std::size_t quietFrames)
    {
        LaneBuffer<256> previous;
        previous.fx1Left.fill (0.2F);
        previous.fx1Right.fill (0.2F);
        EffectRack used (config);
        used.processBlock (previous.fx1Left.data(), previous.fx1Right.data(),
                           previous.fx2Left.data(), previous.fx2Right.data(), loudFrames);
        previous.fx1Left.fill (0.01F);
        previous.fx1Right.fill (0.01F);
        used.processBlock (previous.fx1Left.data(), previous.fx1Right.data(),
                           previous.fx2Left.data(), previous.fx2Right.data(), quietFrames);
        used.reset();
        LaneBuffer<256> reset, fresh;
        reset.fx1Left.fill (0.01F);
        reset.fx1Right.fill (0.01F);
        fresh = reset;
        used.processBlock (reset.fx1Left.data(), reset.fx1Right.data(),
                           reset.fx2Left.data(), reset.fx2Right.data(), 256);
        EffectRack rack (config);
        rack.processBlock (fresh.fx1Left.data(), fresh.fx1Right.data(),
                           fresh.fx2Left.data(), fresh.fx2Right.data(), 256);
        CHECK(reset.fx1Left == fresh.fx1Left);
        CHECK(reset.fx1Right == fresh.fx1Right);
    };
    auto attackConfig = make (1.0F, 0.0F);
    attackConfig.slots[0].noiseGate.attack = 1.0F;
    checkReset (attackConfig, 1, 0);
    checkReset (make (1.0F, 0.0F), 128, 0);
    checkReset (make (0.0F, 0.0F), 128, 128);
}

TEST_CASE("Noise Gate matches continuous blocks and stays in all 12 slots")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    for (std::size_t active = 0; active < config.slots.size(); ++active)
    {
        CAPTURE(active);
        EffectRackConfig slotConfig;
        slotConfig.routing = EffectRouting::Parallel;
        auto& slot = slotConfig.slots[active];
        slot.type = EffectType::NoiseGate;
        slot.enabled = true;
        slot.noiseGate.threshold = 1.0F;
        slot.noiseGate.dryWet = 1.0F;
        LaneBuffer<16> lanes;
        lanes.fx1Left.fill (0.2F);
        lanes.fx1Right.fill (-0.2F);
        lanes.fx2Left.fill (0.2F);
        lanes.fx2Right.fill (-0.2F);
        process (slotConfig, lanes);
        CHECK(lanes.fx1Left.front() == (active < 6 ? 0.0F : 0.2F));
        CHECK(lanes.fx2Left.front() == (active < 6 ? 0.2F : 0.0F));
    }

    auto& slot = config.slots[0];
    slot.type = EffectType::NoiseGate;
    slot.enabled = true;
    slot.noiseGate.attack = 0.2F;
    slot.noiseGate.hold = 0.2F;
    slot.noiseGate.release = 0.4F;
    slot.noiseGate.threshold = 0.4F;
    slot.noiseGate.dryWet = 1.0F;
    for (const auto sampleRate : {44100.0, 48000.0, 96000.0})
    {
        CAPTURE(sampleRate);
        LaneBuffer<1024> source, continuous = {};
        sine (source.fx1Left, 440.0, sampleRate);
        source.fx1Right = source.fx1Left;
        continuous.fx1Left = source.fx1Left;
        continuous.fx1Right = source.fx1Right;
        EffectRack one (config, sampleRate);
        one.processBlock (continuous.fx1Left.data(), continuous.fx1Right.data(),
                          continuous.fx2Left.data(), continuous.fx2Right.data(), 1024);
        auto split = source;
        EffectRack two (config, sampleRate);
        for (std::size_t start = 0; start < 1024; start += 173)
        {
            const auto count = std::min<std::size_t> (173, 1024 - start);
            two.processBlock (
                split.fx1Left.data() + start, split.fx1Right.data() + start,
                split.fx2Left.data() + start, split.fx2Right.data() + start, count);
        }
        CHECK(split.fx1Left == continuous.fx1Left);
        CHECK(split.fx1Right == continuous.fx1Right);
    }
}

TEST_CASE("Bitcrusher reduces sample rate and amplitude resolution")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::Bitcrusher;
    config.slots[0].enabled = true;
    config.slots[0].bitcrusher.crush = 1.0F;
    config.slots[0].bitcrusher.reduce = 0.5F;
    LaneBuffer<64> lanes;
    lanes.fx1Left[14] = 0.75F;
    lanes.fx1Right[14] = -0.25F;
    const auto input = lanes;
    process (config, lanes);
    for (std::size_t frame = 0; frame < 29; ++frame)
        CHECK(lanes.fx1Left[frame] == 0.0F);
    for (std::size_t frame = 29; frame < 44; ++frame)
    {
        CHECK(lanes.fx1Left[frame] == doctest::Approx (1.4845).epsilon (0.001));
        CHECK(lanes.fx1Right[frame] == -lanes.fx1Left[frame]);
    }
    CHECK(lanes.fx1Left[44] != lanes.fx1Left[43]);

    config.slots[0].bitcrusher.level = 0.0F;
    auto silent = input;
    process (config, silent);
    CHECK_FALSE(hasAudio (silent.fx1Left));
    CHECK_FALSE(hasAudio (silent.fx1Right));

    config.slots[0].bitcrusher.dryWet = 0.0F;
    auto dry = input;
    process (config, dry);
    CHECK(dry.fx1Left == input.fx1Left);
    CHECK(dry.fx1Right == input.fx1Right);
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
    CHECK_FALSE(hasAudio (lanes.fx1Right));
    CHECK(lanes.fx1Left[10] == doctest::Approx (0.72245).epsilon (0.001));

    config.slots[0].simpleDistortion.dryWet = 0.5F;
    LaneBuffer<1024> mixed;
    mixed.fx1Left = input;
    process (config, mixed);
    for (std::size_t i = 0; i < input.size(); ++i)
        REQUIRE(mixed.fx1Left[i] == doctest::Approx (
            0.70146783 * (input[i] + lanes.fx1Left[i])).epsilon (0.000001));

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

TEST_CASE("Simple Distortion Fuzz biases both polarities before clipping")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::SimpleDistortion;
    slot.enabled = true;
    slot.simpleDistortion.level = 1.0F;
    LaneBuffer<4096> signal;
    sine (signal.fx1Left, 440.0, 48000.0);
    for (std::size_t i = 0; i < signal.fx1Left.size(); ++i)
        signal.fx1Right[i] = -signal.fx1Left[i];
    auto biased = signal;
    process (config, biased);
    CHECK(rms (biased.fx1Left) == doctest::Approx (0.8304).epsilon (0.001));
    double mean = 0.0;
    for (std::size_t i = 0; i < biased.fx1Left.size(); ++i)
        mean += 0.5 * (biased.fx1Left[i] + biased.fx1Right[i]);
    CHECK(mean / biased.fx1Left.size() == doctest::Approx (0.42).epsilon (0.02));

    slot.simpleDistortion.fuzz = 0.0F;
    process (config, signal);
    for (std::size_t i = 0; i < signal.fx1Left.size(); ++i)
        REQUIRE(signal.fx1Left[i] == -signal.fx1Right[i]);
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

    for (const auto type : {EqualizerBandType::LowShelf, EqualizerBandType::HighShelf})
    {
        config.slots[0].equalizer.bands[target].type = type;
        LaneBuffer<8192> other;
        sine (other.fx1Left, 1000.0, 48000.0);
        process (config, other);
        CHECK(other.fx1Left == lanes.fx1Left);
    }
}

TEST_CASE("Chorus blends the direct and delayed paths in the selected lane")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[7];
    slot.type = EffectType::Chorus;
    slot.enabled = true;
    slot.chorus = {0.0F, 0.0F, 0.5F, 1.0F};

    constexpr std::size_t impulse = 4096;
    LaneBuffer<8192> lanes;
    lanes.fx1Right[0] = 0.75F;
    lanes.fx2Left[impulse] = 1.0F;
    lanes.fx2Right[impulse] = -0.5F;
    const auto input = lanes;
    constexpr double fullWetGain = 1.0;
    process (config, lanes);
    CHECK(lanes.fx1Right == input.fx1Right);
    CHECK(lanes.fx2Left[impulse] == doctest::Approx (fullWetGain * 0.300365 * 0.975));
    CHECK(lanes.fx2Right[impulse] == doctest::Approx (-fullWetGain * 0.1501825 * 0.975));
    const auto echo = std::find_if (lanes.fx2Left.begin() + impulse + 1, lanes.fx2Left.end(),
                                    [] (float value) { return value > 0.01F; });
    REQUIRE(echo != lanes.fx2Left.end());
    CHECK(echo - lanes.fx2Left.begin() - impulse == 404);

    for (const auto mix : {0.0F, 0.25F, 0.5F, 1.0F})
    {
        slot.chorus.dryWet = mix;
        auto blended = input;
        process (config, blended);
        CHECK(blended.fx1Right == input.fx1Right);
        for (std::size_t frame = 0; frame < lanes.fx2Left.size(); ++frame)
        {
            const auto dryGain = mix == 0.0F ? 1.0
                : mix == 0.25F ? 0.855100
                : mix == 0.5F ? 0.621729
                : 0.0;
            const auto wetGain = mix == 0.0F ? 0.0
                : mix == 0.25F ? 0.316152
                : mix == 0.5F ? 0.610870
                : fullWetGain;
            CHECK(blended.fx2Left[frame] == doctest::Approx (
                dryGain * input.fx2Left[frame] + wetGain / fullWetGain * lanes.fx2Left[frame]));
            CHECK(blended.fx2Right[frame] == doctest::Approx (
                dryGain * input.fx2Right[frame] + wetGain / fullWetGain * lanes.fx2Right[frame]));
        }
    }
}

TEST_CASE("Chorus applies paired mix transfer to the same native input")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Chorus;
    slot.enabled = true;
    slot.chorus = {0.3F, 0.3F, 0.5F, 0.0F};

    LaneBuffer<4096> input;
    sine (input.fx1Left, 440.0, 48000.0);
    sine (input.fx1Right, 660.0, 48000.0);
    auto dry = input;
    process (config, dry);
    CHECK(dry.fx1Left == input.fx1Left);
    CHECK(dry.fx1Right == input.fx1Right);

    slot.chorus.dryWet = 0.25F;
    auto quarter = input;
    process (config, quarter);
    slot.chorus.dryWet = 1.0F;
    auto wet = input;
    process (config, wet);

    CHECK(quarter.fx1Left != dry.fx1Left);
    CHECK(wet.fx1Left != quarter.fx1Left);
    CHECK(std::isfinite (rms (quarter.fx1Left)));
    CHECK(std::isfinite (rms (wet.fx1Left)));
}

TEST_CASE("Chorus retains its delay and modulation across blocks and clears both on reset")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    config.slots[0].type = EffectType::Chorus;
    config.slots[0].enabled = true;
    config.slots[0].chorus = {1.0F, 1.0F, 1.0F, 1.0F};
    LaneBuffer<2048> input;
    sine (input.fx1Left, 628.0, 48000.0);
    input.fx1Right = input.fx1Left;
    auto whole = input;
    process (config, whole);
    CHECK(whole.fx1Left != input.fx1Left);
    CHECK(whole.fx1Right != whole.fx1Left);

    auto oneChannel = input;
    oneChannel.fx1Right.fill (0.0F);
    process (config, oneChannel);
    CHECK(oneChannel.fx1Left == whole.fx1Left);
    CHECK_FALSE(hasAudio (oneChannel.fx1Right));

    auto noWidth = input;
    auto centeredConfig = config;
    centeredConfig.slots[0].chorus.stereoWidth = 0.0F;
    process (centeredConfig, noWidth);
    CHECK(noWidth.fx1Left == whole.fx1Left);
    CHECK(noWidth.fx1Left == noWidth.fx1Right);

    auto split = input;
    EffectRack rack (config);
    const auto run = [&] (std::size_t start, std::size_t frames)
    {
        rack.processBlock (split.fx1Left.data() + start, split.fx1Right.data() + start,
                           split.fx2Left.data() + start, split.fx2Right.data() + start, frames);
    };
    run (0, 631);
    run (631, 1417);
    CHECK(split.fx1Left == whole.fx1Left);
    CHECK(split.fx1Right == whole.fx1Right);

    rack.reset();
    split = {};
    run (0, split.fx1Left.size());
    CHECK_FALSE(hasAudio (split.fx1Left));
    CHECK_FALSE(hasAudio (split.fx1Right));

    rack.reset();
    split = input;
    run (0, split.fx1Left.size());
    CHECK(split.fx1Left == whole.fx1Left);
    CHECK(split.fx1Right == whole.fx1Right);
}

TEST_CASE("Chorus pulse transfer follows delay depth and stereo modulation phase")
{
    const auto pulse = [] (const EffectRackConfig& config)
    {
        constexpr std::size_t primeFrames = 6000, responseFrames = 4096;
        EffectRack rack (config, 48000.0);
        LaneBuffer<512> block;
        for (std::size_t start = 0; start < primeFrames; start += block.fx1Left.size())
        {
            const auto frames = std::min (block.fx1Left.size(), primeFrames - start);
            block = {};
            rack.processBlock (
                block.fx1Left.data(), block.fx1Right.data(),
                block.fx2Left.data(), block.fx2Right.data(), frames);
        }
        LaneBuffer<responseFrames> response;
        response.fx1Left[0] = 1.0F;
        response.fx1Right[0] = 1.0F;
        rack.processBlock (
            response.fx1Left.data(), response.fx1Right.data(),
            response.fx2Left.data(), response.fx2Right.data(), responseFrames);
        return response;
    };

    const auto checkTaps = [] (const auto& samples, std::array<int, 3> arrivals)
    {
        for (const int frame : arrivals)
        {
            CAPTURE(frame);
            const auto start = samples.begin() + frame;
            CHECK(*std::max_element (start, start + 10) > 0.1F);
        }
    };

    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Chorus;
    slot.enabled = true;
    slot.chorus = {0.0F, 0.0F, 0.0F, 1.0F};
    const auto shallow = pulse (config);
    config.slots[0].chorus.depth = 1.0F;
    const auto deep = pulse (config);
    checkTaps (shallow.fx1Left, {492, 527, 555});
    checkTaps (deep.fx1Left, {365, 534, 678});
    CHECK(deep.fx1Left == deep.fx1Right);
    const auto deepRepeat = pulse (config);
    CHECK(deepRepeat.fx1Left == deep.fx1Left);
    CHECK(deepRepeat.fx1Right == deep.fx1Right);

    config.slots[0].chorus.stereoWidth = 1.0F;
    const auto phased = pulse (config);
    CHECK(phased.fx1Left == deep.fx1Left);
    checkTaps (phased.fx1Right, {374, 515, 688});
    CHECK(phased.fx1Left != phased.fx1Right);
    const auto phasedRepeat = pulse (config);
    CHECK(phasedRepeat.fx1Left == phased.fx1Left);
    CHECK(phasedRepeat.fx1Right == phased.fx1Right);
}

TEST_CASE("Chorus live Depth and Stereo Width preserve state and the maximum delay")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Chorus;
    slot.enabled = true;
    slot.chorus = {0.0F, 0.3F, 0.0F, 1.0F};
    EffectRack live (config);
    auto fixed = config;
    fixed.slots[0].chorus.depth = 1.0F;
    fixed.slots[0].chorus.stereoWidth = 1.0F;
    EffectRack stored (fixed);
    LaneBuffer<512> silence, liveOutput, storedOutput;
    for (int block = 0; block < 12; ++block)
    {
        silence = {};
        live.processBlock (silence.fx1Left.data(), silence.fx1Right.data(),
                           silence.fx2Left.data(), silence.fx2Right.data(), silence.fx1Left.size());
        silence = {};
        stored.processBlock (silence.fx1Left.data(), silence.fx1Right.data(),
                             silence.fx2Left.data(), silence.fx2Right.data(), silence.fx1Left.size());
    }
    live.setChorus (0, 0.3F, 1.0F, 1.0F, 1.0F);
    live.setChorus (12, 1.0F, 1.0F, 1.0F, 1.0F);
    live.setChorus (1, 1.0F, 1.0F, 1.0F, 1.0F);
    liveOutput.fx1Left[0] = liveOutput.fx1Right[0] = 1.0F;
    storedOutput = liveOutput;
    live.processBlock (liveOutput.fx1Left.data(), liveOutput.fx1Right.data(),
                       liveOutput.fx2Left.data(), liveOutput.fx2Right.data(), liveOutput.fx1Left.size());
    stored.processBlock (storedOutput.fx1Left.data(), storedOutput.fx1Right.data(),
                         storedOutput.fx2Left.data(), storedOutput.fx2Right.data(), storedOutput.fx1Left.size());
    CHECK(liveOutput.fx1Left == storedOutput.fx1Left);
    CHECK(liveOutput.fx1Right == storedOutput.fx1Right);
    CHECK(liveOutput.fx1Right != liveOutput.fx1Left);
}

TEST_CASE("live routing feedback changes only feedback modes")
{
    for (const auto routing : {EffectRouting::Mixed, EffectRouting::Parallel,
                               EffectRouting::MixedFeedback, EffectRouting::ParallelFeedback})
        for (const bool bypass : {false, true})
        {
            CAPTURE(static_cast<int> (routing));
            CAPTURE(bypass);
            EffectRackConfig config;
            config.routing = routing;
            config.bypass = bypass;
            config.feedback = 0.0F;
            EffectRack live (config), fixed (config);
            config.feedback = 1.0F;
            EffectRack stored (config);
            live.setRoutingFeedback (1.0F);
            fixed.setRoutingFeedback (0.0F);
            LaneBuffer<512> liveOutput, fixedOutput, storedOutput;
            liveOutput.fx1Left[0] = liveOutput.fx1Right[0] = 0.5F;
            fixedOutput = liveOutput;
            storedOutput = liveOutput;
            const auto process = [] (EffectRack& rack, LaneBuffer<512>& lanes)
            {
                rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                                   lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
            };
            process (live, liveOutput);
            process (fixed, fixedOutput);
            process (stored, storedOutput);
            CHECK(liveOutput.fx1Left == storedOutput.fx1Left);
            CHECK(liveOutput.fx2Left == storedOutput.fx2Left);
            if (bypass || routing == EffectRouting::Mixed || routing == EffectRouting::Parallel)
                CHECK(liveOutput.fx1Left == fixedOutput.fx1Left);
            else if (routing == EffectRouting::MixedFeedback)
                CHECK(liveOutput.fx2Left[140] != fixedOutput.fx2Left[140]);
            else
                CHECK(liveOutput.fx1Left[140] != fixedOutput.fx1Left[140]);
        }
}

TEST_CASE("Phaser keeps sample state across blocks and restores it on reset")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Phaser;
    slot.enabled = true;
    slot.phaser = {0.6F, 0.6F, 0.8F, 0.36F, 0.35F, 1.0F, true, true, 2};
    LaneBuffer<4096> input, whole, split;
    sine (input.fx1Left, 293.6648, 48000.0);
    input.fx1Right = input.fx1Left;
    whole = input;
    split = input;
    process (config, whole, 48000.0, 120.0);

    EffectRack rack (config, 48000.0);
    const auto run = [&] (LaneBuffer<4096>& lanes, std::size_t start, std::size_t frames)
    {
        rack.processBlock (
            lanes.fx1Left.data() + start, lanes.fx1Right.data() + start,
            lanes.fx2Left.data() + start, lanes.fx2Right.data() + start,
            frames, 120.0);
    };
    run (split, 0, 511);
    run (split, 511, 64);
    run (split, 575, split.fx1Left.size() - 575);
    CHECK(split.fx1Left == whole.fx1Left);
    CHECK(split.fx1Right == whole.fx1Right);

    rack.reset();
    split = input;
    run (split, 0, split.fx1Left.size());
    CHECK(split.fx1Left == whole.fx1Left);
    CHECK(split.fx1Right == whole.fx1Right);

    auto steady = input;
    auto tempo = input;
    EffectRack steadyRack (config, 48000.0), tempoRack (config, 48000.0);
    const auto processRange = [] (EffectRack& selected, LaneBuffer<4096>& lanes,
                                  std::size_t start, std::size_t frames, double bpm)
    {
        selected.processBlock (
            lanes.fx1Left.data() + start, lanes.fx1Right.data() + start,
            lanes.fx2Left.data() + start, lanes.fx2Right.data() + start,
            frames, bpm);
    };
    processRange (steadyRack, steady, 0, steady.fx1Left.size(), 120.0);
    processRange (tempoRack, tempo, 0, 513, 120.0);
    processRange (tempoRack, tempo, 513, tempo.fx1Left.size() - 513, 180.0);
    CHECK(tempo.fx1Left != steady.fx1Left);
}

TEST_CASE("Phaser tempo keeps free rates fixed and preserves a split tempo change")
{
    LaneBuffer<2048> input;
    sine (input.fx1Left, 293.6648, 48000.0);
    input.fx1Right = input.fx1Left;
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Phaser;
    slot.enabled = true;
    slot.phaser = {0.6F, 0.3F, 0.8F, 0.36F, 0.25F, 1.0F, false, false, 2};

    auto render = [&] (bool sync, double firstTempo, double secondTempo,
                       const std::array<std::size_t, 3>& splits)
    {
        slot.phaser.sync = sync;
        EffectRack rack (config, 48000.0);
        LaneBuffer<2048> output = input;
        std::size_t start = 0;
        const std::array tempos {firstTempo, secondTempo, secondTempo};
        for (std::size_t index = 0; index < splits.size(); ++index)
        {
            rack.processBlock (
                output.fx1Left.data() + start, output.fx1Right.data() + start,
                output.fx2Left.data() + start, output.fx2Right.data() + start,
                splits[index], tempos[index]);
            start += splits[index];
        }
        return output;
    };
    const auto freeSlow = render (false, 60.0, 120.0, {513, 511, 1024});
    const auto freeFast = render (false, 180.0, 240.0, {513, 511, 1024});
    CHECK(freeSlow.fx1Left == freeFast.fx1Left);
    CHECK(freeSlow.fx1Right == freeFast.fx1Right);

    const std::array<std::size_t, 3> splits {513, 575, 960};
    const auto syncedWhole = render (true, 120.0, 180.0, {513, 1535, 0});
    const auto syncedSplit = render (true, 120.0, 180.0, splits);
    CHECK(syncedWhole.fx1Left == syncedSplit.fx1Left);
    CHECK(syncedWhole.fx1Right == syncedSplit.fx1Right);
    const auto invalid = render (
        true, std::numeric_limits<double>::quiet_NaN(), 120.0,
        {513, 511, 1024});
    const auto fallback = render (true, 120.0, 120.0, {513, 511, 1024});
    CHECK(invalid.fx1Left == fallback.fx1Left);
    CHECK(invalid.fx1Right == fallback.fx1Right);
}

TEST_CASE("Phaser maps four stage counts and keeps Dry Wet zero exact")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Phaser;
    slot.enabled = true;
    slot.phaser = {0.6F, 0.3F, 0.8F, 0.36F, 0.0F, 1.0F, false, false, 0};
    LaneBuffer<1024> input;
    sine (input.fx1Left, 180.0, 48000.0);
    sine (input.fx1Right, 311.0, 48000.0);

    slot.phaser.dryWet = 0.0F;
    auto dry = input;
    process (config, dry);
    CHECK(dry.fx1Left == input.fx1Left);
    CHECK(dry.fx1Right == input.fx1Right);

    slot.phaser.dryWet = 1.0F;
    std::array<std::array<float, 1024>, 4> stages {};
    for (int index = 0; index < 4; ++index)
    {
        slot.phaser.stages = index;
        auto output = input;
        process (config, output);
        stages[static_cast<std::size_t> (index)] = output.fx1Left;
        CHECK(std::all_of (
            output.fx1Left.begin(), output.fx1Left.end(),
            [] (const float value) { return std::isfinite (value); }));
    }
    CHECK(stages[0] != stages[1]);
    CHECK(stages[1] != stages[2]);
    CHECK(stages[2] != stages[3]);
}

TEST_CASE("Phaser uses left wet input and retains each dry channel")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Phaser;
    slot.enabled = true;
    slot.phaser = {0.6F, 0.3F, 0.8F, 0.36F, 0.0F, 1.0F, false, false, 2};
    LaneBuffer<2048> leftOnly;
    sine (leftOnly.fx1Left, 293.6648, 48000.0);
    LaneBuffer<2048> rightOnly;
    rightOnly.fx1Right = leftOnly.fx1Left;
    process (config, leftOnly);
    process (config, rightOnly);
    CHECK(hasAudio (leftOnly.fx1Left));
    CHECK(hasAudio (leftOnly.fx1Right));
    CHECK(rms (rightOnly.fx1Left) < 1.0e-8);
    CHECK(rms (rightOnly.fx1Right) < 1.0e-8);

    LaneBuffer<2048> halfDry;
    sine (halfDry.fx1Left, 293.6648, 48000.0);
    halfDry.fx1Right.fill (0.25F);
    const auto input = halfDry;
    slot.phaser.dryWet = 1.0F;
    auto wetOnly = input;
    process (config, wetOnly);
    slot.phaser.dryWet = 0.5F;
    process (config, halfDry);
    for (std::size_t index = 0; index < halfDry.fx1Right.size(); ++index)
        CHECK(halfDry.fx1Right[index]
              == doctest::Approx (0.5F * (input.fx1Right[index] + wetOnly.fx1Right[index])));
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

TEST_CASE("Effect Filter comb adds a signed echo and clears feedback on reset")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Filter;
    slot.enabled = true;
    auto& filter = slot.filter.filter;
    filter.type = FilterType::Comb;
    filter.combDelaySeconds = 0.001;
    filter.combMix = -0.5;
    filter.combFeedback = 1.0;
    EffectRack rack (config, 48000.0);
    LaneBuffer<128> lanes;
    lanes.fx1Left[0] = 1.0F;
    const auto render = [&]
    {
        rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                           lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
    };
    render();
    CHECK(lanes.fx1Left[0] == 1.0F);
    CHECK(lanes.fx1Left[49] == -0.5F);
    CHECK(lanes.fx1Left[98] == doctest::Approx (-0.495));
    CHECK_FALSE(hasAudio (lanes.fx1Right));
    rack.reset();
    lanes = {};
    render();
    CHECK_FALSE(hasAudio (lanes.fx1Left));
}

TEST_CASE("The effect state variable lowpass responds one sample after its input")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Filter;
    slot.enabled = true;
    slot.filter.filter.type = FilterType::SvLP12;
    slot.filter.filter.cutoffHz = 15000.0;
    Lanes lanes;
    lanes.fx1Left[0] = 0.5F;
    process (config, lanes);
    CHECK(lanes.fx1Left[0] == 0.0F);
    CHECK(lanes.fx1Left[1] == doctest::Approx (0.79552).epsilon (0.0001));
    CHECK_FALSE(hasAudio (lanes.fx1Right));
}

TEST_CASE("implemented effects accept a deterministic musical note and release tail")
{
    for (const auto type : {EffectType::Bitcrusher, EffectType::SimpleDistortion,
                            EffectType::Equalizer, EffectType::Chorus,
                            EffectType::RoomReverb, EffectType::Filter,
                            EffectType::SimpleDelay, EffectType::ModelDelay,
                            EffectType::GrainDelay, EffectType::Phaser, EffectType::Flanger,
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

TEST_CASE("Flanger reads after writes and cancels both taps in Mode 1 at zero delay")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Flanger;
    slot.enabled = true;
    slot.flanger = {0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, false, 1.0F};
    LaneBuffer<8> normal;
    normal.fx1Left[0] = 1.0F;
    process (config, normal, 1000.0);
    CHECK(normal.fx1Left[0] == 0.0F);
    CHECK(normal.fx1Left[1] == 0.0F);
    CHECK(normal.fx1Left[2] == doctest::Approx (0.8125F));

    slot.flanger.mode = true;
    LaneBuffer<8> inverted;
    inverted.fx1Left[0] = inverted.fx1Right[0] = 1.0F;
    process (config, inverted, 1000.0);
    CHECK(std::all_of (
        inverted.fx1Left.begin(), inverted.fx1Left.end(),
        [] (float sample) { return sample == 0.0F; }));
    CHECK(std::all_of (
        inverted.fx1Right.begin(), inverted.fx1Right.end(),
        [] (float sample) { return sample == 0.0F; }));

    slot.flanger.mode = false;
    slot.flanger.dryWet = 0.0F;
    LaneBuffer<8> input, dry;
    input.fx1Left[0] = 0.25F;
    input.fx1Right[0] = -0.5F;
    dry = input;
    process (config, dry, 1000.0);
    CHECK(dry.fx1Left == input.fx1Left);
    CHECK(dry.fx1Right == input.fx1Right);
}

TEST_CASE("Flanger keeps fractional stereo taps across wrap, reset, and irregular blocks")
{
    const auto render = [] (double rate, std::size_t firstBlock)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::Flanger;
        slot.enabled = true;
        slot.flanger = {0.5F, 0.7F, 0.155F, 0.75F,
                        0.35F, 0.5F, false, 1.0F};
        std::vector<float> left (2048), right (2048);
        left[37] = 1.0F;
        right[41] = -0.5F;
        EffectRack rack (config, rate);
        std::array<float, effectBlockFrames> unusedLeft {}, unusedRight {};
        std::size_t offset = 0;
        while (offset < left.size())
        {
            const auto count = std::min (
                offset == 0 ? firstBlock : std::size_t {113},
                left.size() - offset);
            rack.processBlock (
                left.data() + offset, right.data() + offset,
                unusedLeft.data(), unusedRight.data(), count, 90.0);
            offset += count;
        }
        return std::pair {std::move (left), std::move (right)};
    };
    const auto whole = render (1000.0, 512);
    const auto split = render (1000.0, 257);
    CHECK(split == whole);
    REQUIRE(std::all_of (
        whole.first.begin(), whole.first.end(),
        [] (float sample) { return std::isfinite (sample); }));
    REQUIRE(std::all_of (
        whole.second.begin(), whole.second.end(),
        [] (float sample) { return std::isfinite (sample); }));
    CHECK(std::any_of (
        whole.first.begin() + 64, whole.first.end(),
        [] (float sample) { return sample != 0.0F; }));

    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::Flanger;
    slot.enabled = true;
    slot.flanger = {0.5F, 0.7F, 0.155F, 0.75F,
                    0.35F, 0.5F, false, 1.0F};
    LaneBuffer<2048> input, fresh, reset;
    input.fx1Left[37] = 1.0F;
    input.fx1Right[41] = -0.5F;
    fresh = input;
    reset = input;
    EffectRack rack (config, 1000.0);
    rack.processBlock (
        fresh.fx1Left.data(), fresh.fx1Right.data(),
        fresh.fx2Left.data(), fresh.fx2Right.data(), fresh.fx1Left.size());
    rack.reset();
    rack.processBlock (
        reset.fx1Left.data(), reset.fx1Right.data(),
        reset.fx2Left.data(), reset.fx2Right.data(), reset.fx1Left.size());
    CHECK(fresh.fx1Left == reset.fx1Left);
    CHECK(fresh.fx1Right == reset.fx1Right);
}

TEST_CASE("two Flangers keep independent clocks, settings, lanes, and tails")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    for (const auto slot : {0U, 6U})
    {
        config.slots[slot].type = EffectType::Flanger;
        config.slots[slot].enabled = true;
        config.slots[slot].flanger.dryWet = 1.0F;
        config.slots[slot].flanger.feedback = 0.6F;
    }
    config.slots[0].flanger.rate = 0.0F;
    config.slots[0].flanger.position = 0.0F;
    config.slots[6].flanger.rate = 1.0F;
    config.slots[6].flanger.position = 1.0F;
    LaneBuffer<4096> lanes;
    lanes.fx1Left[0] = 0.5F;
    lanes.fx2Right[0] = -0.5F;
    process (config, lanes);
    CHECK(hasAudio (lanes.fx1Left));
    CHECK(hasAudio (lanes.fx2Right));
    CHECK(lanes.fx1Left != lanes.fx2Right);

    config.slots[6].enabled = false;
    LaneBuffer<4096> muted;
    muted.fx1Left[0] = 0.5F;
    muted.fx2Right[0] = -0.5F;
    process (config, muted);
    CHECK(muted.fx2Right[0] == -0.5F);
    CHECK(std::all_of (
        muted.fx2Right.begin() + 1, muted.fx2Right.end(),
        [] (float sample) { return sample == 0.0F; }));
}

TEST_CASE("Flanger Rate zero advances for twelve seconds without host tempo")
{
    constexpr std::size_t frames = 12 * 48000;
    std::vector<float> left (frames), right (frames);
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        left[frame] = static_cast<float> (
            0.25 * std::sin (2.0 * pi * 311.0 * static_cast<double> (frame) / 48000.0));
        right[frame] = -left[frame];
    }
    const auto render = [&] (double bpm)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::Flanger;
        slot.enabled = true;
        slot.flanger = {0.0F, 1.0F, 0.5F, 0.6F,
                        0.25F, 0.5F, false, 1.0F};
        auto outputLeft = left, outputRight = right;
        EffectRack rack (config);
        std::array<float, effectBlockFrames> unusedLeft {}, unusedRight {};
        for (std::size_t start = 0; start < frames; start += effectBlockFrames)
        {
            const auto count = std::min (effectBlockFrames, frames - start);
            rack.processBlock (
                outputLeft.data() + start, outputRight.data() + start,
                unusedLeft.data(), unusedRight.data(), count, bpm);
        }
        return std::pair {std::move (outputLeft), std::move (outputRight)};
    };
    const auto slow = render (90.0);
    const auto fast = render (150.0);
    CHECK(slow == fast);
    CHECK(slow.first != left);
    CHECK(std::all_of (
        slow.first.begin(), slow.first.end(),
        [] (float sample) { return std::isfinite (sample); }));
    CHECK(std::all_of (
        slow.second.begin(), slow.second.end(),
        [] (float sample) { return std::isfinite (sample); }));
}

TEST_CASE("Flanger feedback stays finite at the extreme delay targets")
{
    for (const auto rate : {44100.0, 48000.0, 96000.0})
        for (const auto position : {0.0F, 1.0F})
            for (const auto mode : {false, true})
            {
                CAPTURE(rate);
                CAPTURE(position);
                CAPTURE(mode);
                EffectRackConfig config;
                config.routing = EffectRouting::Parallel;
                auto& slot = config.slots[0];
                slot.type = EffectType::Flanger;
                slot.enabled = true;
                slot.flanger = {1.0F, 1.0F, position, 1.0F,
                                0.0F, 0.25F, mode, 1.0F};
                LaneBuffer<4096> lanes;
                lanes.fx1Left[0] = 1.0F;
                lanes.fx1Right[0] = -0.5F;
                process (config, lanes, rate);
                CHECK(std::all_of (
                    lanes.fx1Left.begin(), lanes.fx1Left.end(),
                    [] (float sample) { return std::isfinite (sample); }));
                CHECK(std::all_of (
                    lanes.fx1Right.begin(), lanes.fx1Right.end(),
                    [] (float sample) { return std::isfinite (sample); }));
            }
}

TEST_CASE("Simple Delay uses the measured right settings when Link is off in either lane")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    for (const auto slot : {0U, 11U})
    {
        auto& effect = config.slots[slot];
        effect.type = EffectType::SimpleDelay;
        effect.enabled = true;
        effect.delay.length = {0.0, 0.125};
        effect.delay.link = false;
        effect.simpleDelay.feedback = {0.0, 0.5};
        effect.simpleDelay.wet = {0.0, 1.0};
    }
    LaneBuffer<1024> first, second;
    first.fx1Left[900] = first.fx2Left[900] = 1.0F;
    first.fx1Right[900] = first.fx2Right[900] = -1.0F;
    EffectRack rack (config, 1000.0);
    const auto render = [&] (auto& lanes)
    {
        rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(), lanes.fx2Left.data(),
                           lanes.fx2Right.data(), lanes.fx1Left.size());
    };
    render (first);
    render (second);
    CHECK(first.fx1Left[900] == 1.0F);
    CHECK(first.fx1Right[900] == -1.0F);
    CHECK(second.fx1Left[1151 - 1024] == 1.0F);
    CHECK(second.fx1Right[1151 - 1024] == -1.0F);
    CHECK(second.fx1Left[1402 - 1024] == 0.5F);
    CHECK(second.fx1Right[1402 - 1024] == -0.5F);
    CHECK(second.fx1Left == second.fx2Left);
    CHECK(second.fx1Right == second.fx2Right);
}

TEST_CASE("Simple Delay follows tempo with linked left and right taps")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::SimpleDelay;
    effect.enabled = true;
    effect.delay.length = {0.0, 0.375};
    effect.delay.sync = true;
    effect.simpleDelay.wet = {1.0, 1.0};
    effect.simpleDelay.feedback = {0.0, 0.0};
    for (const auto [bpm, delay] : {std::pair {60.0, 251U}, {120.0, 126U}})
    {
        LaneBuffer<1024> audio;
        audio.fx1Left[0] = 1.0F;
        audio.fx1Right[0] = -0.5F;
        process (config, audio, 1000.0, bpm);
        CHECK_FALSE(std::any_of (audio.fx1Left.begin() + 1, audio.fx1Left.begin() + delay,
                                 [] (float value) { return value != 0.0F; }));
        CHECK(audio.fx1Left[delay] == 1.0F);
        CHECK(audio.fx1Right[delay] == -0.5F);
    }
}

TEST_CASE("Delay rack prepares all twelve rings at the active sample rate")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    for (auto& slot : config.slots)
    {
        slot.type = EffectType::SimpleDelay;
        slot.enabled = true;
        slot.delay.length = {0.25, 0.25};
        slot.simpleDelay.feedback = {0.0, 0.0};
        slot.simpleDelay.wet = {1.0, 1.0};
    }
    for (const double rate : {44100.0, 48000.0, 96000.0})
    {
        LaneBuffer<4096> audio;
        audio.fx1Left[0] = 1.0F;
        EffectRack rack (config, rate);
        rack.processBlock (audio.fx1Left.data(), audio.fx1Right.data(),
                          audio.fx2Left.data(), audio.fx2Right.data(), audio.fx1Left.size(), 120.0);
        CHECK(audio.fx1Left[0] == 1.0F);
    }
}

TEST_CASE("Room Reverb supports dry output, a tail, lanes, and reset")
{
    EffectRackConfig dryConfig;
    dryConfig.routing = EffectRouting::Parallel;
    auto& drySlot = dryConfig.slots[0];
    drySlot.type = EffectType::RoomReverb;
    drySlot.enabled = true;
    drySlot.roomReverb.dryWet = 0.0F;
    LaneBuffer<256> dry;
    sine (dry.fx1Left, 1000.0, 48000.0);
    dry.fx1Right = dry.fx1Left;
    const auto input = dry;
    process (dryConfig, dry);
    CHECK(dry.fx1Left == input.fx1Left);
    CHECK(dry.fx1Right == input.fx1Right);

    EffectRackConfig wetConfig;
    wetConfig.routing = EffectRouting::Parallel;
    auto& wetSlot = wetConfig.slots[0];
    wetSlot.type = EffectType::RoomReverb;
    wetSlot.enabled = true;
    wetSlot.roomReverb.delay = 0.0F;
    wetSlot.roomReverb.dryWet = 1.0F;
    LaneBuffer<16384> first;
    first.fx1Left[0] = 1.0F;
    EffectRack rack (wetConfig);
    rack.processBlock (first.fx1Left.data(), first.fx1Right.data(),
                       first.fx2Left.data(), first.fx2Right.data(),
                       first.fx1Left.size());
    REQUIRE(hasAudio (first.fx1Left));
    CHECK(std::any_of (
        first.fx1Left.begin() + 1, first.fx1Left.end(),
        [] (float sample) { return sample != 0.0F; }));

    rack.reset();
    LaneBuffer<16384> afterReset;
    rack.processBlock (afterReset.fx1Left.data(), afterReset.fx1Right.data(),
                       afterReset.fx2Left.data(), afterReset.fx2Right.data(),
                       afterReset.fx1Left.size());
    CHECK_FALSE(hasAudio (afterReset.fx1Left));
    CHECK_FALSE(hasAudio (afterReset.fx1Right));

    EffectRackConfig secondLane;
    secondLane.routing = EffectRouting::Parallel;
    secondLane.slots[6].type = EffectType::RoomReverb;
    secondLane.slots[6].enabled = true;
    LaneBuffer<16384> lanes;
    lanes.fx2Left[0] = 1.0F;
    process (secondLane, lanes);
    CHECK_FALSE(hasAudio (lanes.fx1Left));
    CHECK(hasAudio (lanes.fx2Left));
}

TEST_CASE("Room Reverb uses unity feedforward through its allpass chain")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::RoomReverb;
    slot.enabled = true;
    slot.roomReverb.delay = 0.0F;
    slot.roomReverb.dryWet = 1.0F;
    LaneBuffer<2048> lanes;
    lanes.fx1Left[0] = 1.0F;
    process (config, lanes);
    constexpr std::size_t firstReflection = 1215;
    CHECK(lanes.fx1Left[firstReflection] == doctest::Approx (0.045).epsilon (1.0e-4));
    CHECK(lanes.fx1Right[firstReflection] == 0.0F);
}

TEST_CASE("Room Reverb Dry Wet follows the sample mix law")
{
    const auto render = [] (float dryWet)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::RoomReverb;
        slot.enabled = true;
        slot.roomReverb.dryWet = dryWet;
        auto lanes = std::make_unique<LaneBuffer<16384>>();
        sine (lanes->fx1Left, 440.0, 48000.0);
        lanes->fx1Right = lanes->fx1Left;
        process (config, *lanes);
        return lanes;
    };
    const auto dry = render (0.0F);
    const auto half = render (0.5F);
    const auto wet = render (1.0F);
    for (std::size_t frame = 0; frame < dry->fx1Left.size(); ++frame)
    {
        CHECK(half->fx1Left[frame] == doctest::Approx (
            0.5F * (dry->fx1Left[frame] + wet->fx1Left[frame])).epsilon (1.0e-5));
        CHECK(half->fx1Right[frame] == doctest::Approx (
            0.5F * (dry->fx1Right[frame] + wet->fx1Right[frame])).epsilon (1.0e-5));
    }
    for (const auto type : {EffectType::RoomReverb, EffectType::BigReverb})
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        config.slots[6].type = type;
        config.slots[6].enabled = true;
        LaneBuffer<16384> lanes;
        lanes.fx2Left[0] = 1.0F;
        process (config, lanes);
        CHECK_FALSE(hasAudio (lanes.fx1Left));
        CHECK(hasAudio (lanes.fx2Left));
    }
}

namespace
{
template<std::size_t Frames>
void settledModelDelay (const EffectRackConfig& config, LaneBuffer<Frames>& lanes, double rate = 48000.0,
                        const std::array<float, 10>* controlUpdate = nullptr)
{
    EffectRack rack (config, rate);
    if (controlUpdate != nullptr)
        rack.setModelDelay (0, *controlUpdate);
    LaneBuffer<64> silence;
    for (int block = 0; block < 512; ++block)
        rack.processBlock (silence.fx1Left.data(), silence.fx1Right.data(),
                           silence.fx2Left.data(), silence.fx2Right.data(), 64);
    for (std::size_t start = 0; start < Frames; start += 64)
        rack.processBlock (lanes.fx1Left.data() + start, lanes.fx1Right.data() + start,
                           lanes.fx2Left.data() + start, lanes.fx2Right.data() + start,
                           std::min<std::size_t> (64, Frames - start));
}
}

TEST_CASE("Model Delay filters wet audio and can send feedback to the other channel")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.0, 0.0};
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.5;
    effect.modelDelay.pingPong = true;
    effect.modelDelay.lowPass = 1.0;
    LaneBuffer<1024> echoes;
    echoes.fx1Left[0] = 1.0F;
    settledModelDelay (config, echoes);
    CHECK(echoes.fx1Left[0] == 0.0F);
    CHECK(echoes.fx1Left[240] > 0.1F);
    CHECK(echoes.fx1Right[480] > 0.01F);
    CHECK(echoes.fx1Left[723] > 0.05F);

    effect.modelDelay.drive = 1.0;
    LaneBuffer<512> driven;
    driven.fx1Left[0] = 0.01F;
    settledModelDelay (config, driven);
    CHECK(driven.fx1Left[240] > 0.01F);
    CHECK(driven.fx1Right[480] > 0.01F);

    effect.modelDelay.drive = 0.0;
    effect.modelDelay.lowPass = 0.2;
    effect.modelDelay.feedback = 0.0;
    LaneBuffer<4096> low, high;
    sine (low.fx1Left, 40.0, 48000.0);
    sine (high.fx1Left, 8000.0, 48000.0);
    settledModelDelay (config, low);
    settledModelDelay (config, high);
    CHECK(rms (high.fx1Left, 512) < 0.1 * rms (low.fx1Left, 512));
}

TEST_CASE("Model Delay uses the measured full-range transfer at 48 kHz")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.02, 0.02};
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.0;
    LaneBuffer<2048> lanes;
    lanes.fx1Left[0] = 0.1F;
    settledModelDelay (config, lanes);
    CHECK(lanes.fx1Left[1919] == 0.0F);
    CHECK(lanes.fx1Left[1920] == doctest::Approx (0.0318756).epsilon (1.0e-5));
    CHECK(lanes.fx1Left[1921] == doctest::Approx (0.0732050).epsilon (1.0e-5));
    CHECK(lanes.fx1Right[1921] == doctest::Approx (-0.000275188).epsilon (1.0e-5));
}

TEST_CASE("Model Delay preserves its first echo when live controls keep their values")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.0, 0.0};
    auto& delay = effect.modelDelay;
    delay.lowPass = 1.0;
    delay.highPass = delay.inputGain = delay.slew = delay.feedback = delay.crossover = delay.drive = 0.0;
    delay.tone = 0.125;
    delay.width = delay.wet = 1.0;
    const std::array<float, 10> controls {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.125F, 1.0F, 1.0F, 0.0F};

    for (const auto model : {0, 1})
    {
        CAPTURE(model);
        delay.model = model;
        LaneBuffer<384> baseline, updated;
        std::fill_n (baseline.fx1Left.begin(), 16, 0.25F);
        updated = baseline;
        settledModelDelay (config, baseline);
        settledModelDelay (config, updated, 48000.0, &controls);
        REQUIRE(hasAudio (baseline.fx1Left));
        CHECK(updated.fx1Left == baseline.fx1Left);
    }
}

TEST_CASE("Model Delay Ping Pong returns the right channel after DC removal")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.02, 0.02};
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.pingPong = true;
    LaneBuffer<4096> direct, feedback;
    direct.fx1Left[0] = feedback.fx1Left[0] = 0.1F;
    effect.modelDelay.feedback = 0.0;
    settledModelDelay (config, direct);
    effect.modelDelay.feedback = 0.5;
    settledModelDelay (config, feedback);

    constexpr std::size_t echo = 1920;
    CHECK(feedback.fx1Left[echo + 1] == direct.fx1Left[echo + 1]);
    // The shared DC state sends a small right signal back before the third echo.
    CHECK(feedback.fx1Left[2 * echo + 3] - direct.fx1Left[2 * echo + 3]
          == doctest::Approx (-0.0000326765).epsilon (1.0e-4));
}

TEST_CASE("Model Delay keeps a five millisecond minimum tap at every mix")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.0, 0.0};
    effect.modelDelay.wet = 0.5;
    effect.modelDelay.feedback = 0.0;
    LaneBuffer<512> lanes;
    lanes.fx1Left[0] = 1.0F;
    settledModelDelay (config, lanes);
    CHECK(lanes.fx1Left[0] == 0.5F);
    CHECK(lanes.fx1Left[239] == 0.0F);
    CHECK(lanes.fx1Left[240] == doctest::Approx (0.5 * 0.262424).epsilon (1.0e-5));
    effect.modelDelay.wet = 1.0;
    LaneBuffer<512> twice;
    twice.fx1Left[0] = 1.0F;
    settledModelDelay (config, twice, 96000.0);
    CHECK(twice.fx1Left[479] == 0.0F);
    CHECK(twice.fx1Left[480] > 0.0F);
}

TEST_CASE("Model Delay reads the previous block before it filters the short return")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length.fill (0.001);
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.0;
    EffectRack rack (config);
    LaneBuffer<512> lanes;
    const auto block = [&]
    {
        rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                           lanes.fx2Left.data(), lanes.fx2Right.data(), 512);
    };
    for (int i = 0; i < 16; ++i)
        block();
    lanes.fx1Left[511] = 0.1F;
    block();
    CHECK_FALSE(hasAudio (lanes.fx1Left));
    block();
    CHECK(lanes.fx1Left[239] == doctest::Approx (0.0318756).epsilon (1.0e-5));
    CHECK(lanes.fx1Left[240] > 0.07F);
    LaneBuffer<1024> combined;
    combined.fx1Left[511] = 0.1F;
    rack.reset();
    lanes = {};
    for (int i = 0; i < 16; ++i)
        block();
    rack.processBlock (combined.fx1Left.data(), combined.fx1Right.data(),
                       combined.fx2Left.data(), combined.fx2Right.data(), 1024);
    CHECK(combined.fx1Left[512 + 239] == doctest::Approx (0.0318756).epsilon (1.0e-5));
}

TEST_CASE("Model Delay clocks Model 1 input and moves the first echo in Models 1 and 2")
{
    const auto firstEcho = [] (double tone, double slew, std::size_t impulse, int model = 1)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::ModelDelay;
        effect.enabled = true;
        effect.modelDelay.model = model;
        effect.modelDelay.tone = tone;
        effect.modelDelay.slew = slew;
        effect.modelDelay.wet = 1.0;
        effect.modelDelay.feedback = 0.0;
        EffectRack rack (config);
        const auto run = [&]
        {
            std::size_t echo = 0;
            for (std::size_t start = 0; start < 31000; start += 511)
            {
                LaneBuffer<511> lanes;
                if (impulse >= start && impulse < start + 511)
                    lanes.fx1Left[impulse - start] = 0.1F;
                rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                                   lanes.fx2Left.data(), lanes.fx2Right.data(), 511);
                for (std::size_t i = 0; i < 511 && echo == 0; ++i)
                    if (std::abs (lanes.fx1Left[i]) > 1.0e-6F)
                        echo = start + i;
            }
            return echo;
        };
        const auto first = run();
        rack.reset();
        CHECK(run() == first);
        return first;
    };
    CHECK(firstEcho (1.0, 0.0, 5121) == 29121);
    CHECK(firstEcho (0.5, 0.0, 5121) == 0);
    CHECK(firstEcho (0.5, 0.0, 5120) == 29120);
    CHECK(firstEcho (0.0, 0.0, 5151) == 29151);
    const auto medium = firstEcho (1.0, 0.5, 5121);
    const auto slow = firstEcho (1.0, 1.0, 5121);
    CHECK(medium > 29030);
    CHECK(medium < 29060);
    CHECK(slow > 27500);
    CHECK(slow < 27650);

    // The tape head still moves when the first note arrives after the pre-roll.
    const auto tape = firstEcho (1.0, 0.5, 5120, 2);
    CHECK(tape > 17600);
    CHECK(tape < 17700);
    const auto settled = firstEcho (1.0, 0.0, 5120, 2);
    CHECK(settled >= 29120);
    CHECK(settled < 29220);
}

TEST_CASE("Model Delay tape removes shared DC from the stereo return")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length.fill (0.01);
    effect.modelDelay.model = 2;
    effect.modelDelay.slew = 0.0;
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.0;
    LaneBuffer<1100> lanes;
    lanes.fx1Left[0] = 0.1F;
    settledModelDelay (config, lanes);
    CHECK(std::abs (lanes.fx1Left[1019]) < 1.0e-8F);
    CHECK(lanes.fx1Left[1020] > 0.0F);
    CHECK(lanes.fx1Right[1020] < 0.0F);

    // At a half-frame offset the cubic read has a small negative leading lobe.
    effect.delay.length.fill (0.01 + 0.5 / 96000.0);
    lanes = {};
    lanes.fx1Left[0] = 0.1F;
    settledModelDelay (config, lanes);
    CHECK(lanes.fx1Left[1019] < -1.0e-5F);
    CHECK(lanes.fx1Left[1021] > 0.0F);
}

TEST_CASE("Model Delay applies measured Input Gain softening")
{
    const auto render = [] (double inputGain)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::ModelDelay;
        effect.enabled = true;
        effect.delay.length = {0.0, 0.0};
        effect.modelDelay.inputGain = inputGain;
        effect.modelDelay.wet = 1.0;
        effect.modelDelay.feedback = 0.0;
        LaneBuffer<256> lanes;
        lanes.fx1Left[0] = 1.0F;
        settledModelDelay (config, lanes);
        return std::array<float, 2> {lanes.fx1Left[240], lanes.fx1Left[241]};
    };
    CHECK(render (0.5)[0] == doctest::Approx (0.385371).epsilon (1.0e-5));
    CHECK(render (0.5)[1] == doctest::Approx (0.808205).epsilon (1.0e-5));
    CHECK(render (1.0)[0] == doctest::Approx (0.390068).epsilon (1.0e-5));
    CHECK(render (1.0)[1] == doctest::Approx (0.814348).epsilon (1.0e-5));
}

TEST_CASE("Model Delay keeps its transfer continuous across rates and near defaults")
{
    const auto render = [] (double rate, double lowPass, double highPass, double slew)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::ModelDelay;
        effect.enabled = true;
        effect.delay.length = {0.0, 0.0};
        effect.modelDelay.wet = 1.0;
        effect.modelDelay.feedback = 0.0;
        effect.modelDelay.lowPass = lowPass;
        effect.modelDelay.highPass = highPass;
        effect.modelDelay.slew = slew;
        LaneBuffer<512> lanes;
        lanes.fx1Left[0] = 1.0F;
        settledModelDelay (config, lanes, rate);
        return lanes.fx1Left[static_cast<std::size_t> (0.005 * rate)];
    };
    const auto defaultValue = render (48000.0, 1.0, 0.0, 0.5);
    CHECK(defaultValue == doctest::Approx (0.262424).epsilon (1.0e-5));
    CHECK(std::isfinite (render (44100.0, 1.0, 0.0, 0.5)));
    CHECK(std::isfinite (render (96000.0, 1.0, 0.0, 0.5)));
    CHECK(render (48000.0, 1.0 - 1.0e-9, 0.0, 0.5)
          == doctest::Approx (defaultValue).epsilon (1.0e-7));
    CHECK(render (48000.0, 1.0, 1.0e-9, 0.5)
          == doctest::Approx (defaultValue).epsilon (1.0e-7));
    CHECK(render (48000.0, 1.0, 0.0, 0.5 - 1.0e-9)
          == doctest::Approx (defaultValue).epsilon (1.0e-7));
}

TEST_CASE("Model Delay applies Drive after the measured transfer")
{
    const auto driveRender = [] (double drive)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::ModelDelay;
        effect.enabled = true;
        effect.delay.length = {0.0, 0.0};
        effect.modelDelay.drive = drive;
        effect.modelDelay.wet = 1.0;
        effect.modelDelay.feedback = 0.0;
        LaneBuffer<256> lanes;
        lanes.fx1Left[0] = 1.0F;
        settledModelDelay (config, lanes);
        return lanes.fx1Left[240];
    };
    CHECK(driveRender (0.0) == doctest::Approx (0.262424).epsilon (1.0e-5));
    CHECK(driveRender (0.5)
        == doctest::Approx (0.772871).epsilon (1.0e-5));
    CHECK(driveRender (1.0)
        == doctest::Approx (1.53246).epsilon (1.0e-5));
    CHECK(driveRender (1.0e-9)
        == doctest::Approx (driveRender (0.0)).epsilon (1.0e-8));
}

TEST_CASE("Model Delay ping pong injects mono audio left and alternates feedback")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.0, 0.0};
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.5;
    effect.modelDelay.pingPong = true;
    effect.modelDelay.lowPass = 1.0;
    LaneBuffer<512> lanes;
    lanes.fx1Left[0] = 1.0F;
    settledModelDelay (config, lanes);
    CHECK(lanes.fx1Left[240] > 0.1F);
    CHECK(std::abs (lanes.fx1Right[240]) < 1.0e-3F);
    CHECK(lanes.fx1Left[241] > 0.0F);
    CHECK(lanes.fx1Right[480] > 0.01F);
}

TEST_CASE("Model Delay ping pong right line repeats the left output without feedback")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::ModelDelay;
    effect.enabled = true;
    effect.delay.length = {0.02, 0.02};
    effect.modelDelay.wet = 1.0;
    effect.modelDelay.feedback = 0.0;
    effect.modelDelay.pingPong = true;
    LaneBuffer<8192> lanes;
    lanes.fx1Left[0] = 1.0F;
    settledModelDelay (config, lanes);
    constexpr std::size_t length = 1920;
    const auto energy = [] (const std::array<float, 8192>& samples, std::size_t pass)
    {
        double sum = 0.0;
        for (std::size_t i = pass * length; i < (pass + 1) * length; ++i)
            sum += double (samples[i]) * samples[i];
        return sum;
    };
    const auto firstLeft = energy (lanes.fx1Left, 1);
    CHECK(firstLeft > 0.01);
    CHECK(energy (lanes.fx1Right, 1) < 1.0e-3 * firstLeft);
    CHECK(energy (lanes.fx1Right, 2) > 0.1 * firstLeft);
    CHECK(energy (lanes.fx1Left, 3) < 0.05 * firstLeft);
}

TEST_CASE("Model Delay ping pong separates mono injection from crossfeed")
{
    constexpr std::size_t length = 1920;
    const auto render = [] (bool rightInput, double feedback)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::ModelDelay;
        effect.enabled = true;
        effect.delay.length = {0.02, 0.02};
        effect.modelDelay.wet = 1.0;
        effect.modelDelay.feedback = feedback;
        effect.modelDelay.pingPong = true;
        LaneBuffer<8192> lanes;
        lanes.fx1Left[0] = rightInput ? 0.0F : 1.0F;
        lanes.fx1Right[0] = rightInput ? 1.0F : 0.0F;
        settledModelDelay (config, lanes);
        return lanes;
    };
    const auto energy = [] (const std::array<float, 8192>& samples, std::size_t pass)
    {
        double sum = 0.0;
        for (std::size_t i = pass * length; i < (pass + 1) * length; ++i)
            sum += double (samples[i]) * samples[i];
        return sum;
    };
    const auto leftInput = render (false, 0.0);
    const auto rightInput = render (true, 0.0);
    const auto firstLeft = energy (leftInput.fx1Left, 1);
    CHECK(firstLeft > 0.01);
    CHECK(energy (rightInput.fx1Left, 1) > 0.01);
    CHECK(energy (leftInput.fx1Right, 1) < 1.0e-3 * firstLeft);
    CHECK(energy (leftInput.fx1Right, 2) > 0.1 * firstLeft);
    CHECK(energy (rightInput.fx1Right, 1) < 1.0e-3 * firstLeft);
    CHECK(energy (rightInput.fx1Right, 2) > 0.1 * firstLeft);
    CHECK(energy (leftInput.fx1Left, 3) < 1.0e-3 * firstLeft);

    const auto feedback = render (false, 0.5);
    CHECK(energy (feedback.fx1Left, 3) > 0.01 * firstLeft);
}

TEST_CASE("Grain Delay keeps independent dry and wet paths and resets its grains and history")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::GrainDelay;
    effect.enabled = true;
    effect.grainDelay.time = 0.02;
    effect.grainDelay.dry = 0.0;
    effect.grainDelay.wet = 1.0;
    effect.grainDelay.detune = 0.5;
    effect.grainDelay.pitch = 0.75;
    LaneBuffer<4096> input;
    sine (input.fx1Left, 440.0, 8000.0);
    const auto render = [&] (EffectRack& rack, auto audio)
    {
        constexpr std::size_t split = 319;
        for (const auto [start, count] :
             {std::pair {std::size_t (0), split}, {split, 4096 - split}})
            rack.processBlock (audio.fx1Left.data() + start, audio.fx1Right.data() + start,
                               audio.fx2Left.data() + start, audio.fx2Right.data() + start,
                               count);
        return audio;
    };
    EffectRack rack (config, 8000.0);
    const auto wet = render (rack, input);
    CHECK(wet.fx1Left[10] == 0.0F);
    CHECK(rms (wet.fx1Left, 1024) > 0.01);
    CHECK(wet.fx1Left != input.fx1Left);
    rack.reset();
    CHECK_FALSE(hasAudio (render (rack, LaneBuffer<4096> {}).fx1Left));
    rack.reset();
    CHECK(render (rack, input).fx1Left == wet.fx1Left);
    effect.grainDelay.dry = 0.5;
    effect.grainDelay.wet = 0.0;
    process (config, input, 8000.0);
    CHECK(input.fx1Left[10] == doctest::Approx (0.333870451 * 0.25
        * std::sin (2.0 * pi * 440.0 * 10.0 / 8000.0)));
}

TEST_CASE("Grain Delay Pitch maps the stored maximum to one octave up")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::GrainDelay;
    effect.enabled = true;
    effect.grainDelay.time = 0.02;
    effect.grainDelay.rate = 0.2;
    effect.grainDelay.dry = 0.0;
    effect.grainDelay.wet = 1.0;
    effect.grainDelay.pitch = 1.0;
    LaneBuffer<8192> lanes;
    sine (lanes.fx1Left, 440.0, 8000.0);
    process (config, lanes, 8000.0);
    const auto energy = [&] (double frequency)
    {
        double sineSum = 0.0, cosineSum = 0.0;
        for (std::size_t frame = 0; frame < lanes.fx1Left.size(); ++frame)
        {
            const auto angle = 2.0 * pi * frequency * static_cast<double> (frame) / 8000.0;
            sineSum += lanes.fx1Left[frame] * std::sin (angle);
            cosineSum += lanes.fx1Left[frame] * std::cos (angle);
        }
        return std::sqrt (sineSum * sineSum + cosineSum * cosineSum);
    };
    CHECK(energy (880.0) > 2.0 * energy (440.0));
}

TEST_CASE("Grain Delay Rate zero creates no wet grains")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::GrainDelay;
    effect.enabled = true;
    effect.grainDelay.rate = 0.0;
    effect.grainDelay.dry = 0.0;
    effect.grainDelay.wet = 1.0;
    LaneBuffer<4096> lanes;
    sine (lanes.fx1Left, 440.0, 48000.0);
    process (config, lanes);
    CHECK_FALSE(hasAudio (lanes.fx1Left));
    CHECK_FALSE(hasAudio (lanes.fx1Right));
}

TEST_CASE("Grain Delay schedules stereo pairs across block boundaries and keeps grains at minimum Density")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::GrainDelay;
    effect.enabled = true;
    effect.grainDelay.dry = 0.0;
    effect.grainDelay.wet = 1.0;
    const auto render = [&] (std::size_t block)
    {
        auto lanes = std::make_unique<LaneBuffer<24000>>();
        sine (lanes->fx1Left, 387.0, 48000.0);
        std::fill_n (lanes->fx1Left.begin(), 5120, 0.0F);
        lanes->fx1Right = lanes->fx1Left;
        EffectRack rack (config);
        for (std::size_t i = 0; i < lanes->fx1Left.size(); i += block)
            rack.processBlock (lanes->fx1Left.data() + i, lanes->fx1Right.data() + i,
                               lanes->fx2Left.data() + i, lanes->fx2Right.data() + i,
                               std::min (block, lanes->fx1Left.size() - i));
        return lanes;
    };
    const auto onset = [] (const auto& samples)
    {
        return std::find_if (samples.begin(), samples.end(),
            [] (float value) { return value != 0.0F; }) - samples.begin();
    };
    const auto normal = render (512);
    // The first two pairs read silence. The third starts at frame 9598 with zero gain.
    CHECK(onset (normal->fx1Left) == 9599);
    CHECK(onset (normal->fx1Right) == 9599);
    CHECK(normal->fx1Left != normal->fx1Right);
    const auto split = render (319);
    CHECK(normal->fx1Left == split->fx1Left);
    CHECK(normal->fx1Right == split->fx1Right);

    effect.grainDelay.tilt = 0.0;
    const auto early = render (512);
    CHECK(std::abs (early->fx1Left[9600]) > 50.0F * std::abs (normal->fx1Left[9600]));
    effect.grainDelay.density = 0.0;
    const auto sparse = render (512);
    CHECK(onset (sparse->fx1Left) == 19197);
    CHECK(rms (sparse->fx1Left) < rms (normal->fx1Left));
}

TEST_CASE("Grain Delay Time moves the read position away from the newest samples")
{
    const auto render = [] (double time)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::GrainDelay;
        effect.enabled = true;
        effect.grainDelay.time = time;
        effect.grainDelay.rate = 0.2;
        effect.grainDelay.density = 1.0;
        effect.grainDelay.dry = 0.0;
        effect.grainDelay.wet = 1.0;
        effect.grainDelay.pitch = 1.0;
        LaneBuffer<16384> lanes;
        lanes.fx1Left[0] = 1.0F;
        process (config, lanes);
        return rms (lanes.fx1Left);
    };
    CHECK(render (0.0) > 0.0);
    CHECK(render (1.0) == 0.0);
}

TEST_CASE("Grain Delay tempo sync keeps the reference silent in the proof window")
{
    const auto firstEcho = [] (double bpm)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& effect = config.slots[0];
        effect.type = EffectType::GrainDelay;
        effect.enabled = true;
        effect.delay.sync = true;
        effect.grainDelay.time = 0.375;
        effect.grainDelay.rate = 0.05;
        effect.grainDelay.density = 1.0;
        effect.grainDelay.dry = 0.0;
        effect.grainDelay.wet = 1.0;
        effect.grainDelay.pitch = 0.5;
        effect.grainDelay.spread = 0.0;
        effect.grainDelay.detune = 0.0;
        LaneBuffer<20000> lanes;
        lanes.fx1Left[0] = 1.0F;
        process (config, lanes, 48000.0, bpm);
        return hasAudio (lanes.fx1Left);
    };
    CHECK_FALSE(firstEcho (120.0));
    CHECK_FALSE(firstEcho (60.0));
}

TEST_CASE("Grain Delay plays synchronized grains at the selected beat interval")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& effect = config.slots[0];
    effect.type = EffectType::GrainDelay;
    effect.enabled = true;
    effect.delay.sync = true;
    effect.grainDelay.rate = 0.65;
    effect.grainDelay.dry = 0.0;
    effect.grainDelay.wet = 1.0;
    const auto onset = [&] (double bpm)
    {
        LaneBuffer<20000> lanes;
        sine (lanes.fx1Left, 440.0, 48000.0);
        process (config, lanes, 48000.0, bpm);
        return std::find_if (lanes.fx1Left.begin(), lanes.fx1Left.end(),
            [] (float value) { return value != 0.0F; }) - lanes.fx1Left.begin();
    };
    CHECK(onset (120.0) == 8000);
    CHECK(onset (60.0) == 16000);
}

TEST_CASE("Big Reverb Density sets the first two fractional returns relative to the direct signal")
{
    const auto returns = [] (float density)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::BigReverb;
        slot.enabled = true;
        slot.bigReverb.density = density;
        slot.bigReverb.earlyGain = 0.0F;
        slot.bigReverb.dryWet = 1.0F;
        // Start after the pre-roll and first MIDI offset of the frozen render.
        constexpr std::size_t onset = 5120;
        LaneBuffer<onset + 2048> lanes;
        lanes.fx1Left[onset] = lanes.fx1Right[onset] = 1.0F;
        process (config, lanes);
        CHECK(lanes.fx1Left == lanes.fx1Right);
        const auto* x = lanes.fx1Left.data() + onset;
        REQUIRE(x[0] > 0.0F);
        return std::array<float, 4> {
            x[1580] / x[0], x[1581] / x[0], x[1724] / x[0], x[1725] / x[0]};
    };
    const auto low = returns (0.0F);
    const auto high = returns (1.0F);
    CHECK(low[0] == doctest::Approx (0.05326172));
    CHECK(low[1] == doctest::Approx (0.03673828));
    CHECK(low[2] == doctest::Approx (0.08266119));
    CHECK(low[3] == doctest::Approx (0.00733884));
    CHECK(high[0] + high[1] == doctest::Approx (0.49));
    CHECK(high[2] + high[3] == doctest::Approx (0.49));
}

TEST_CASE("Big Reverb sends the stereo average into the late feedback loop")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::BigReverb;
    slot.enabled = true;
    slot.bigReverb.earlyGain = 0.0F;
    slot.bigReverb.dryWet = 1.0F;
    LaneBuffer<8192> lanes;
    lanes.fx1Left[0] = 1.0F;
    lanes.fx1Right[0] = -1.0F;
    process (config, lanes);
    CHECK(lanes.fx1Left[0] > 0.0F);
    CHECK(lanes.fx1Right[0] == -lanes.fx1Left[0]);
    CHECK(rms (lanes.fx1Left, 1) == 0.0);
    CHECK(rms (lanes.fx1Right, 1) == 0.0);
}

TEST_CASE("Big Reverb preserves its measured direct transfer gain")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::BigReverb;
    slot.enabled = true;
    slot.bigReverb.dryWet = 1.0F;
    LaneBuffer<256> lanes;
    lanes.fx1Left[0] = 1.0F;
    process (config, lanes);
    CHECK(lanes.fx1Left[0] == doctest::Approx (0.26184147).epsilon (1.0e-5));
    CHECK(lanes.fx1Right[0] == doctest::Approx (-0.023803763).epsilon (1.0e-5));
}

TEST_CASE("Big Reverb pre-delays the early path separately from the late path")
{
    const auto firstReflection = [] (bool early, float preDelay, double rate)
    {
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = EffectType::BigReverb;
        slot.enabled = true;
        slot.bigReverb.earlyGain = early ? 1.0F : 0.0F;
        slot.bigReverb.lateGain = early ? 0.0F : 1.0F;
        slot.bigReverb.preDelay = preDelay;
        slot.bigReverb.dryWet = 1.0F;
        LaneBuffer<16384> lanes;
        lanes.fx1Left[0] = 1.0F;
        process (config, lanes, rate);
        const auto found = std::find_if (
            lanes.fx1Left.begin() + 1, lanes.fx1Left.end(),
            [] (float sample) { return sample != 0.0F; });
        return static_cast<std::size_t> (found - lanes.fx1Left.begin());
    };
    CHECK(firstReflection (true, 0.33F, 44100.0) == 5830);
    CHECK(firstReflection (true, 0.33F, 48000.0) == 6345);
    CHECK(firstReflection (true, 1.0F, 48000.0) == 11474);
    CHECK(firstReflection (false, 0.33F, 48000.0) == 1580);
    CHECK(firstReflection (false, 1.0F, 48000.0) == 1580);
}

TEST_CASE("Big Reverb separates the first stereo reflection pair before the early return")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::BigReverb;
    slot.enabled = true;
    slot.bigReverb.lateGain = 0.0F;
    slot.bigReverb.dryWet = 1.0F;
    LaneBuffer<16384> lanes;
    lanes.fx1Left[0] = lanes.fx1Right[0] = 1.0F;
    process (config, lanes);
    CHECK(lanes.fx1Left[6345] == doctest::Approx (0.03160108));
    CHECK(lanes.fx1Right[6345] == doctest::Approx (0.00514439));
    CHECK(lanes.fx1Left[6802] == lanes.fx1Right[6345]);
    CHECK(lanes.fx1Right[6802] == lanes.fx1Left[6345]);
    CHECK(lanes.fx1Left[12691] > 0.0F);
}

TEST_CASE("Big Reverb keeps the modulation clock across blocks and restarts it on reset")
{
    EffectRackConfig config;
    config.routing = EffectRouting::Parallel;
    auto& slot = config.slots[0];
    slot.type = EffectType::BigReverb;
    slot.enabled = true;
    slot.bigReverb.dryWet = 1.0F;
    EffectRack rack (config);
    const auto render = [&] (std::size_t block)
    {
        auto lanes = std::make_unique<LaneBuffer<70000>>();
        sine (lanes->fx1Left, 440.0, 48000.0);
        const auto frames = lanes->fx1Left.size();
        for (std::size_t i = 0; i < frames; i += block)
            rack.processBlock (lanes->fx1Left.data() + i, lanes->fx1Right.data() + i,
                               lanes->fx2Left.data() + i, lanes->fx2Right.data() + i,
                               std::min (block, frames - i));
        return lanes;
    };
    const auto original = render (512);
    rack.reset();
    const auto split = render (137);
    CHECK(original->fx1Left == split->fx1Left);
    CHECK(original->fx1Right == split->fx1Right);
}

TEST_CASE("live effect-slot controls change each remaining effect family without resetting history")
{
    const std::array<std::pair<EffectType, std::size_t>, 10> cases {{
        {EffectType::RoomReverb, 44}, {EffectType::BigReverb, 53},
        {EffectType::ModelDistortion, 75}, {EffectType::Equalizer, 81},
        {EffectType::Filter, 58}, {EffectType::Flanger, 96},
        {EffectType::Phaser, 104}, {EffectType::NoiseGate, 115},
        {EffectType::UtilityGain, 119}, {EffectType::UtilityGain, 120}}};
    for (const auto& [type, index] : cases)
    {
        CAPTURE(index);
        EffectRackConfig config;
        config.routing = EffectRouting::Parallel;
        auto& slot = config.slots[0];
        slot.type = type;
        slot.enabled = true;
        slot.roomReverb.dryWet = slot.bigReverb.dryWet = 1.0F;
        slot.roomReverb.delay = slot.bigReverb.preDelay = 0.0F;
        slot.modelDistortion.drive = 0.0F;
        slot.equalizer.bands[0].gain = 0.7F;
        slot.filter.filter.type = FilterType::LP12;
        slot.filter.filter.cutoffHz = 1000.0;
        slot.flanger.rate = slot.phaser.rate = 0.0F;
        slot.flanger.dryWet = slot.phaser.dryWet = 1.0F;
        slot.noiseGate.dryWet = 0.0F;
        auto baseline = std::make_unique<LaneBuffer<12000>>();
        auto changed = std::make_unique<LaneBuffer<12000>>();
        sine (baseline->fx1Left, 440.0, 48000.0);
        sine (baseline->fx1Right, 660.0, 48000.0);
        *changed = *baseline;
        EffectRack original (config), live (config);
        original.processBlock (baseline->fx1Left.data(), baseline->fx1Right.data(),
            baseline->fx2Left.data(), baseline->fx2Right.data(), 512);
        live.processBlock (changed->fx1Left.data(), changed->fx1Right.data(),
            changed->fx2Left.data(), changed->fx2Right.data(), 512);
        live.setSlotControl (12, index, 1.0F);
        live.setSlotControl (1, index, 1.0F);
        live.setSlotControl (0, 102, 1.0F);
        live.setSlotControl (0, index, std::numeric_limits<float>::quiet_NaN());
        live.setSlotControl (0, index, index == 120 ? 0.0F : 1.0F);
        original.processBlock (baseline->fx1Left.data() + 512, baseline->fx1Right.data() + 512,
            baseline->fx2Left.data() + 512, baseline->fx2Right.data() + 512, 12000 - 512);
        live.processBlock (changed->fx1Left.data() + 512, changed->fx1Right.data() + 512,
            changed->fx2Left.data() + 512, changed->fx2Right.data() + 512, 12000 - 512);
        CHECK(std::equal (baseline->fx1Left.begin(), baseline->fx1Left.begin() + 512, changed->fx1Left.begin()));
        CHECK(! std::equal (baseline->fx1Left.begin() + 512, baseline->fx1Left.end(), changed->fx1Left.begin() + 512));
    }
}

TEST_CASE("Room and Big Reverb Dry Wet follows the sample mix law")
{
    for (const auto type : {EffectType::RoomReverb, EffectType::BigReverb})
    {
        CAPTURE(static_cast<int> (type));
        const auto render = [type] (float dryWet)
        {
            EffectRackConfig config;
            config.routing = EffectRouting::Parallel;
            auto& slot = config.slots[0];
            slot.type = type;
            slot.enabled = true;
            slot.roomReverb.dryWet = dryWet;
            slot.bigReverb.dryWet = dryWet;
            auto lanes = std::make_unique<LaneBuffer<16384>>();
            sine (lanes->fx1Left, 440.0, 48000.0);
            lanes->fx1Right = lanes->fx1Left;
            process (config, *lanes);
            return lanes;
        };
        const auto dry = render (0.0F);
        const auto half = render (0.5F);
        const auto wet = render (1.0F);
        for (std::size_t frame = 0; frame < dry->fx1Left.size(); ++frame)
        {
            CHECK(half->fx1Left[frame] == doctest::Approx (
                0.5F * (dry->fx1Left[frame] + wet->fx1Left[frame])).epsilon (1.0e-5));
            CHECK(half->fx1Right[frame] == doctest::Approx (
                0.5F * (dry->fx1Right[frame] + wet->fx1Right[frame])).epsilon (1.0e-5));
        }
    }
}
