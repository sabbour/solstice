#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace solstice::synth
{
/**
 * The latest output of the live audio callback, for the analyzer and the
 * source waveform. samples holds the mono mix of the output channels, oldest
 * sample first. sequence is 0 until the first publish and then grows with
 * each publish. peak is the largest absolute sample in samples. sampleRate is
 * the device rate, or 0 when it is not known. A fixed-size value type. Any
 * thread can make and copy it. It cannot fail.
 */
struct LiveOutputSnapshot
{
    static constexpr std::size_t capacity { 2048 };

    std::array<float, capacity> samples {};
    std::uint64_t sequence { 0 };
    double sampleRate { 0.0 };
    float peak { 0.0F };
};

/**
 * Captures the live output for the message thread without a lock or an
 * allocation. The audio thread is the one writer: it calls push for each
 * block. The message thread is the one reader: it calls read. Each publish
 * copies the last capacity samples into a free buffer of a triple buffer, so
 * a read never sees a partly written snapshot. A publish occurs after each
 * publishInterval new samples.
 *
 * The owner keeps the capture alive while the audio callback runs. The
 * capture owns no thread and no device. Its functions cannot fail.
 */
class LiveOutputCapture
{
public:
    /** Number of new samples between two publishes. */
    static constexpr std::size_t publishInterval { LiveOutputSnapshot::capacity / 4 };

    /**
     * Audio thread. Starts a fresh device capture and records the rate on the
     * next publish. Published sequences continue from the previous capture.
     */
    void setSampleRate(double sampleRate) noexcept;

    /**
     * Audio thread. Adds one block. It mixes the channels to mono and skips
     * a null channel. It does not allocate, lock, or parse.
     */
    void push(const float* const* channels, int channelCount, int sampleCount) noexcept;

    /**
     * Message thread. Copies the latest published snapshot into out. Returns
     * false and leaves out unchanged when no publish occurred since the
     * capture started.
     */
    bool read(LiveOutputSnapshot& out) noexcept;

private:
    static constexpr unsigned freshBit { 4U };
    static constexpr unsigned indexMask { 3U };

    void publish() noexcept;

    // The audio thread owns ring_, write_, pending_, back_, and published_.
    std::array<float, LiveOutputSnapshot::capacity> ring_ {};
    std::size_t write_ { 0 };
    std::size_t pending_ { 0 };
    std::uint64_t published_ { 0 };
    unsigned back_ { 0 };
    // The message thread owns front_.
    unsigned front_ { 2 };
    std::array<LiveOutputSnapshot, 3> buffers_ {};
    std::atomic<unsigned> middle_ { 1 };
    std::atomic<double> sampleRate_ { 0.0 };
    std::atomic<std::uint64_t> available_ { 0 };
};
} // namespace solstice::synth

namespace solstice::host
{
using LiveOutputSnapshot = synth::LiveOutputSnapshot;
using LiveOutputCapture = synth::LiveOutputCapture;
} // namespace solstice::host
