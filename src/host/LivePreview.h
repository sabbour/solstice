#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace solstice::host
{
/**
 * One prepared stereo clip for the live output. left and right have frames
 * samples each at sampleRate. A value type. Any thread can make it. The
 * player takes ownership and never changes it.
 */
struct LivePreviewClip
{
    double sampleRate = 0.0;
    std::vector<float> left;
    std::vector<float> right;

    /** Any thread. Returns true when both channels have the same nonzero length and the rate is positive. */
    [[nodiscard]] bool valid() const noexcept
    {
        return sampleRate > 0.0 && ! left.empty() && left.size() == right.size();
    }
};

/** The state of the preview player. frame is the next frame that the audio callback plays. */
struct LivePreviewStatus
{
    bool playing = false;
    std::size_t frame = 0;
};

/**
 * Any thread. Returns the linear output gain of one normalized master level,
 * 2 * mixerGain (level). The native engine applies this gain to its output,
 * and nativeUnityMaster gives 1. Zero and invalid values give 0. It cannot fail.
 */
[[nodiscard]] float liveMasterGain (float level) noexcept;

/**
 * Plays one clip in place of the live output, without allocation on the audio
 * thread. The live engine keeps processing each block, so it keeps its held
 * notes. The preview only replaces what the device receives. A clip plays
 * once and then stops, or it repeats from its first frame until stop when the
 * play command asks for a loop. A clip stops at once when the device rate is
 * not the clip rate.
 *
 * The control thread calls play, stop, status, and clear. The audio callback
 * calls render. The player owns each clip and frees it on the control thread
 * after the audio callback stops using it. It keeps at most three clips. If
 * the audio callback has not seen two earlier commands, play returns an error.
 */
class LivePreviewPlayer
{
public:
    LivePreviewPlayer() = default;
    LivePreviewPlayer (const LivePreviewPlayer&) = delete;
    LivePreviewPlayer& operator= (const LivePreviewPlayer&) = delete;

    /**
     * Control thread. Plays clip from startFrame at the next audio block and
     * replaces the clip that plays. With loop, the clip repeats from its first
     * frame after its end until stop. An invalid clip, a start at or after the
     * end, or a full player returns an error and changes nothing.
     */
    [[nodiscard]] std::string play (std::unique_ptr<const LivePreviewClip> clip, std::size_t startFrame, bool loop = false);

    /** Control thread. Stops the clip at the next audio block. It cannot fail. */
    void stop() noexcept;

    /**
     * Control thread. Moves the clip that plays to frame at the next audio
     * block. A frame at or after the end goes to the last frame. Without a
     * clip it does nothing. It cannot fail.
     */
    void seek (std::size_t frame) noexcept;

    /**
     * Control thread. With paused, the next audio blocks keep the clip and its
     * frame and let the live output through. status stays playing. A false
     * value continues the clip. The next play clears the pause. It cannot fail.
     */
    void pause (bool paused) noexcept;

    /**
     * Control thread. Returns the current state. playing stays true from play
     * until the audio callback reaches the end, the rate check fails, or stop.
     * A loop never reaches the end, and its frame goes back to 0 after the end.
     */
    [[nodiscard]] LivePreviewStatus status() noexcept;

    /** Control thread. Stops and frees every clip after the audio callbacks stop. It keeps the gain. */
    void clear() noexcept;

    /**
     * Any thread. Sets the linear gain that the next audio block applies to
     * the clip. A value that is not finite or is below zero gives silence. It
     * does not change the live output. It cannot fail.
     */
    void setGain (float gain) noexcept;

    /**
     * Audio thread. Writes the clip over the output while a clip plays and
     * returns true. Channels after the second get silence. Without a clip it
     * leaves the output unchanged and returns false. It never allocates.
     */
    bool render (float* const* output, int channels, int frames, double deviceRate) noexcept;

private:
    static constexpr std::uint64_t noSlot = 3;
    void collect() noexcept;

    std::array<std::unique_ptr<const LivePreviewClip>, 3> owners_;
    std::array<const LivePreviewClip*, 3> clips_ {};
    std::array<std::size_t, 3> starts_ {};
    std::array<bool, 3> loops_ {};
    std::uint64_t nextCommand_ = 0;
    // Each command is (id << 2) | slot. Slot 3 means stop.
    std::atomic<std::uint64_t> request_ {noSlot};
    std::atomic<std::uint64_t> seen_ {noSlot};
    std::atomic<std::uint64_t> ended_ {noSlot};
    std::atomic<std::size_t> frame_ {0};
    std::atomic<float> gain_ {1.0F};
    std::atomic<bool> paused_ {false};
    // Each seek adds one to seek_. seekFor_ is the command that the seek moves, and seekFrame_ is its frame.
    std::atomic<std::uint64_t> seek_ {0};
    std::atomic<std::uint64_t> seekFor_ {noSlot};
    std::atomic<std::size_t> seekFrame_ {0};
    std::atomic<std::uint64_t> seekSeen_ {0};
    // Audio thread only.
    std::uint64_t current_ = noSlot;
    const LivePreviewClip* playing_ = nullptr;
    bool loop_ = false;
    std::size_t position_ = 0;
};
} // namespace solstice::host
