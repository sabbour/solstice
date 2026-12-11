#include <doctest/doctest.h>

#include "EffectRack.h"

#include <array>

namespace
{
using solstice::synth::EffectRack;
using solstice::synth::EffectRackConfig;
using solstice::synth::EffectRouting;
using solstice::synth::EffectType;

struct Lanes
{
    std::array<float, 8> fx1Left {}, fx1Right {}, fx2Left {}, fx2Right {};
};

void process (const EffectRackConfig& config, Lanes& lanes)
{
    EffectRack rack (config);
    rack.processBlock (lanes.fx1Left.data(), lanes.fx1Right.data(),
                       lanes.fx2Left.data(), lanes.fx2Right.data(), lanes.fx1Left.size());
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

TEST_CASE("Mixed feeds the processed FX 1 signal into FX 2 and Parallel keeps the lanes separate")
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
        CHECK(lanes.fx1Left.front() == 0.25F);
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
