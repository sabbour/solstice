#include "LiveAudioEngine.h"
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

TEST_CASE("A looped live preview repeats from its first frame until stop")
{
    host::LivePreviewPlayer player;
    REQUIRE(player.play(ramp(3), 1, true).empty());

    // One block longer than the clip wraps more than once.
    Block wrap(8);
    CHECK(player.render(wrap.pointers.data(), 3, 8, 48000.0));
    CHECK(wrap.channels[0] == std::vector<float> { 2.0F, 3.0F, 1.0F, 2.0F, 3.0F, 1.0F, 2.0F, 3.0F });
    CHECK(wrap.channels[1][2] == -1.0F);
    CHECK(player.status().playing);
    CHECK(player.status().frame == 0);

    // A play without loop from the current frame plays once to the end.
    REQUIRE(player.play(ramp(3), player.status().frame).empty());
    Block once(4);
    CHECK(player.render(once.pointers.data(), 3, 4, 48000.0));
    CHECK(once.channels[0] == std::vector<float> { 1.0F, 2.0F, 3.0F, 0.0F });
    CHECK_FALSE(player.status().playing);

    REQUIRE(player.play(ramp(3), 0, true).empty());
    player.stop();
    Block stopped(2);
    CHECK_FALSE(player.render(stopped.pointers.data(), 3, 2, 48000.0));
    CHECK_FALSE(player.status().playing);
}

TEST_CASE("A one-shot clip replaces a looped clip from its start, and live sound comes back after it")
{
    host::LivePreviewPlayer player;
    REQUIRE(player.play(ramp(3), 2, true).empty());
    Block loop(4);
    CHECK(player.render(loop.pointers.data(), 3, 4, 48000.0));

    // A PRISM note plays once from frame 0 in place of the looped A/B audio.
    REQUIRE(player.play(ramp(2), 0).empty());
    Block note(4);
    CHECK(player.render(note.pointers.data(), 3, 4, 48000.0));
    CHECK(note.channels[0] == std::vector<float> { 1.0F, 2.0F, 0.0F, 0.0F });
    CHECK_FALSE(player.status().playing);
    Block live(4);
    CHECK_FALSE(player.render(live.pointers.data(), 3, 4, 48000.0));
    CHECK(live.channels[0] == std::vector<float>(4, 0.5F));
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

TEST_CASE("The live preview follows the master level, and zero master is silent")
{
    CHECK(host::liveMasterGain(0.0F) == 0.0F);
    CHECK(host::liveMasterGain(host::nativeUnityMaster) == doctest::Approx(1.0F).epsilon(0.001));
    CHECK(host::liveMasterGain(1.0F) > 1.0F);

    host::LivePreviewPlayer player;
    player.setGain(host::liveMasterGain(0.0F));
    REQUIRE(player.play(ramp(12), 0).empty());
    Block muted(4);
    CHECK(player.render(muted.pointers.data(), 2, 4, 48000.0));
    CHECK(muted.channels[0] == std::vector<float>(4, 0.0F));
    CHECK(muted.channels[1] == std::vector<float>(4, 0.0F));

    // A level change while the clip plays applies at the next block.
    player.setGain(host::liveMasterGain(host::nativeUnityMaster));
    Block unity(4);
    CHECK(player.render(unity.pointers.data(), 2, 4, 48000.0));
    CHECK(unity.channels[0][0] == doctest::Approx(5.0F).epsilon(0.001));
    player.setGain(0.5F);
    Block half(4);
    CHECK(player.render(half.pointers.data(), 2, 4, 48000.0));
    CHECK(half.channels[0] == std::vector<float> { 4.5F, 5.0F, 5.5F, 6.0F });
    CHECK(half.channels[1] == std::vector<float> { -4.5F, -5.0F, -5.5F, -6.0F });
    player.setGain(-1.0F);
    REQUIRE(player.play(ramp(4), 0).empty());
    Block negative(2);
    CHECK(player.render(negative.pointers.data(), 2, 2, 48000.0));
    CHECK(negative.channels[0] == std::vector<float>(2, 0.0F));
}

TEST_CASE("The live preview reports the start frame of a new clip as soon as the callback takes it")
{
    host::LivePreviewPlayer player;
    REQUIRE(player.play(ramp(16), 0).empty());
    Block first(8);
    CHECK(player.render(first.pointers.data(), 2, 8, 48000.0));
    CHECK(player.status().frame == 8);

    // The callback takes the switch in a block with no frames. The status gives the new start, not frame 8.
    REQUIRE(player.play(ramp(16), 3).empty());
    Block empty(1);
    CHECK_FALSE(player.render(empty.pointers.data(), 2, 0, 48000.0));
    CHECK(player.status().playing);
    CHECK(player.status().frame == 3);
}
TEST_CASE("A paused live preview keeps its frame, lets the live output through, and seeks without a new clip")
{
    host::LivePreviewPlayer player;
    // Without a clip, seek and pause change nothing.
    player.seek(3);
    player.pause(true);
    player.pause(false);
    CHECK_FALSE(player.status().playing);

    REQUIRE(player.play(ramp(10), 0).empty());
    Block first(2);
    CHECK(player.render(first.pointers.data(), 3, 2, 48000.0));
    CHECK(first.channels[0] == std::vector<float> { 1.0F, 2.0F });

    player.pause(true);
    Block paused(2);
    CHECK_FALSE(player.render(paused.pointers.data(), 3, 2, 48000.0));
    CHECK(paused.channels[0] == std::vector<float>(2, 0.5F));
    CHECK(player.status().playing);
    CHECK(player.status().frame == 2);

    // The status shows a seek at once. The next block takes it, also while paused.
    player.seek(6);
    CHECK(player.status().frame == 6);
    Block still(2);
    CHECK_FALSE(player.render(still.pointers.data(), 3, 2, 48000.0));
    CHECK(player.status().frame == 6);

    player.pause(false);
    Block resumed(2);
    CHECK(player.render(resumed.pointers.data(), 3, 2, 48000.0));
    CHECK(resumed.channels[0] == std::vector<float> { 7.0F, 8.0F });

    // A seek past the end goes to the last frame. A seek back from there plays again.
    player.seek(99);
    CHECK(player.status().frame == 9);
    player.seek(1);
    Block back(2);
    CHECK(player.render(back.pointers.data(), 3, 2, 48000.0));
    CHECK(back.channels[0] == std::vector<float> { 2.0F, 3.0F });

    // A new play clears the pause and ignores a seek of the earlier clip.
    player.pause(true);
    player.seek(5);
    REQUIRE(player.play(ramp(4), 1).empty());
    Block next(2);
    CHECK(player.render(next.pointers.data(), 3, 2, 48000.0));
    CHECK(next.channels[0] == std::vector<float> { 2.0F, 3.0F });
}
