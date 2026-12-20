#include "LivePreview.h"

#include <doctest/doctest.h>

#include <array>
#include <memory>
#include <vector>

namespace
{
namespace host = solstice::host;

std::unique_ptr<const host::LivePreviewClip> ramp(std::size_t frames, double rate = 48000.0)
{
    auto clip = std::make_unique<host::LivePreviewClip>();
    clip->sampleRate = rate;
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        clip->left.push_back(static_cast<float>(frame + 1));
        clip->right.push_back(-static_cast<float>(frame + 1));
    }
    return clip;
}

struct Block
{
    std::array<std::vector<float>, 3> channels;
    std::array<float*, 3> pointers {};

    explicit Block(int frames, float live = 0.5F)
    {
        for (std::size_t channel = 0; channel < channels.size(); ++channel)
        {
            channels[channel].assign(static_cast<std::size_t>(frames), live);
            pointers[channel] = channels[channel].data();
        }
    }
};
} // namespace

TEST_CASE("The live preview replaces the output from its start frame and stops at its end")
{
    host::LivePreviewPlayer player;
    Block idle(4);
    CHECK_FALSE(player.render(idle.pointers.data(), 3, 4, 48000.0));
    CHECK(idle.channels[0] == std::vector<float>(4, 0.5F));

    REQUIRE(player.play(ramp(6), 1).empty());
    CHECK(player.status().playing);
    CHECK(player.status().frame == 1);

    Block first(4);
    CHECK(player.render(first.pointers.data(), 3, 4, 48000.0));
    CHECK(first.channels[0] == std::vector<float> { 2.0F, 3.0F, 4.0F, 5.0F });
    CHECK(first.channels[1] == std::vector<float> { -2.0F, -3.0F, -4.0F, -5.0F });
    CHECK(first.channels[2] == std::vector<float>(4, 0.0F));
    CHECK(player.status().frame == 5);

    // The last block plays the remaining frame and silence, then the live output comes back.
    Block last(4);
    CHECK(player.render(last.pointers.data(), 3, 4, 48000.0));
    CHECK(last.channels[0] == std::vector<float> { 6.0F, 0.0F, 0.0F, 0.0F });
    CHECK_FALSE(player.status().playing);
    Block after(4);
    CHECK_FALSE(player.render(after.pointers.data(), 3, 4, 48000.0));
    CHECK(after.channels[0] == std::vector<float>(4, 0.5F));
}

TEST_CASE("The live preview stops, refuses bad clips and other rates, and limits waiting clips")
{
    host::LivePreviewPlayer player;
    CHECK_FALSE(player.play(nullptr, 0).empty());
    CHECK_FALSE(player.play(ramp(4), 4).empty());
    CHECK_FALSE(player.status().playing);

    REQUIRE(player.play(ramp(8), 0).empty());
    player.stop();
    CHECK_FALSE(player.status().playing);
    Block stopped(2);
    CHECK_FALSE(player.render(stopped.pointers.data(), 2, 2, 48000.0));

    // A device rate that is not the clip rate plays nothing and ends the clip.
    REQUIRE(player.play(ramp(8, 44100.0), 0).empty());
    Block other(2);
    CHECK_FALSE(player.render(other.pointers.data(), 2, 2, 48000.0));
    CHECK(other.channels[0] == std::vector<float>(2, 0.5F));
    CHECK_FALSE(player.status().playing);

    // Without audio callbacks, only three clips can wait. One block frees the old ones.
    REQUIRE(player.play(ramp(8), 0).empty());
    REQUIRE(player.play(ramp(8), 0).empty());
    CHECK_FALSE(player.play(ramp(8), 0).empty());
    Block block(2);
    CHECK(player.render(block.pointers.data(), 2, 2, 48000.0));
    CHECK(player.play(ramp(8), 2).empty());
    Block next(2);
    CHECK(player.render(next.pointers.data(), 2, 2, 48000.0));
    CHECK(next.channels[0] == std::vector<float> { 3.0F, 4.0F });

    player.clear();
    CHECK_FALSE(player.status().playing);
    Block cleared(2);
    CHECK_FALSE(player.render(cleared.pointers.data(), 2, 2, 48000.0));
}
