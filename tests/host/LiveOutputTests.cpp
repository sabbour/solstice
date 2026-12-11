#include <doctest/doctest.h>

#include "LiveOutput.h"

#include <atomic>
#include <thread>
#include <vector>

namespace
{
using solstice::host::LiveOutputCapture;
using solstice::host::LiveOutputSnapshot;

constexpr auto capacity = LiveOutputSnapshot::capacity;

void pushConstant(LiveOutputCapture& capture, float left, float right, std::size_t count)
{
    std::vector<float> l(count, left);
    std::vector<float> r(count, right);
    const float* channels[] { l.data(), r.data() };
    capture.push(channels, 2, static_cast<int>(count));
}
} // namespace

TEST_CASE("Live output capture publishes nothing before a full interval")
{
    LiveOutputCapture capture;
    LiveOutputSnapshot snapshot;
    CHECK_FALSE(capture.read(snapshot));
    pushConstant(capture, 0.5F, 0.5F, LiveOutputCapture::publishInterval - 1);
    CHECK_FALSE(capture.read(snapshot));
    CHECK(snapshot.sequence == 0);
}

TEST_CASE("Live output capture mixes the channels to mono and records the rate and peak")
{
    LiveOutputCapture capture;
    capture.setSampleRate(48000.0);
    pushConstant(capture, 0.5F, 0.3F, LiveOutputCapture::publishInterval);

    LiveOutputSnapshot snapshot;
    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.sequence == 1);
    CHECK(snapshot.sampleRate == doctest::Approx(48000.0));
    CHECK(snapshot.samples[capacity - 1] == doctest::Approx(0.4F));
    CHECK(snapshot.samples[capacity - LiveOutputCapture::publishInterval] == doctest::Approx(0.4F));
    // The samples before the first block are the silent start of the ring.
    CHECK(snapshot.samples[0] == 0.0F);
    CHECK(snapshot.peak == doctest::Approx(0.4F));

    // A null channel does not count in the mix.
    std::vector<float> left(LiveOutputCapture::publishInterval, -0.8F);
    const float* channels[] { left.data(), nullptr };
    capture.push(channels, 2, static_cast<int>(left.size()));
    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.sequence == 2);
    CHECK(snapshot.samples[capacity - 1] == doctest::Approx(-0.8F));
    CHECK(snapshot.peak == doctest::Approx(0.8F));
}

TEST_CASE("Live output capture keeps an anti-phase stereo signal in its trace and peak")
{
    LiveOutputCapture capture;
    std::vector<float> left(LiveOutputCapture::publishInterval, 0.7F);
    std::vector<float> right(LiveOutputCapture::publishInterval, -0.7F);
    const float* channels[] { left.data(), right.data() };
    capture.push(channels, 2, static_cast<int>(left.size()));

    LiveOutputSnapshot snapshot;
    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.samples.back() == doctest::Approx(0.7F));
    CHECK(snapshot.peak == doctest::Approx(0.7F));
}

TEST_CASE("A device boundary resets output samples and keeps sequences monotonic")
{
    LiveOutputCapture capture;
    capture.setSampleRate(48000.0);
    pushConstant(capture, 0.5F, 0.5F, LiveOutputCapture::publishInterval);

    LiveOutputSnapshot snapshot;
    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.sequence == 1);
    CHECK(snapshot.samples.back() == doctest::Approx(0.5F));

    capture.setSampleRate(96000.0);
    CHECK_FALSE(capture.read(snapshot));
    CHECK(snapshot.sequence == 1);
    pushConstant(capture, 0.25F, 0.25F, LiveOutputCapture::publishInterval);

    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.sequence == 2);
    CHECK(snapshot.sampleRate == doctest::Approx(96000.0));
    CHECK(snapshot.samples.front() == doctest::Approx(0.0F));
    CHECK(snapshot.samples.back() == doctest::Approx(0.25F));
}

TEST_CASE("Live output capture keeps the oldest sample first and gives the latest publish")
{
    LiveOutputCapture capture;
    std::vector<float> ramp(capacity * 2);
    for (std::size_t index = 0; index < ramp.size(); ++index)
        ramp[index] = static_cast<float>(index);
    const float* channels[] { ramp.data() };
    capture.push(channels, 1, static_cast<int>(ramp.size()));

    LiveOutputSnapshot snapshot;
    REQUIRE(capture.read(snapshot));
    CHECK(snapshot.sequence == 2 * capacity / LiveOutputCapture::publishInterval);
    CHECK(snapshot.samples.front() == static_cast<float>(capacity));
    CHECK(snapshot.samples.back() == static_cast<float>(2 * capacity - 1));

    // A read with no new publish gives the same snapshot again.
    LiveOutputSnapshot again;
    REQUIRE(capture.read(again));
    CHECK(again.sequence == snapshot.sequence);
    CHECK(again.samples == snapshot.samples);
}

TEST_CASE("Live output capture never gives a torn snapshot while the audio thread writes")
{
    LiveOutputCapture capture;
    std::atomic<bool> done { false };
    std::thread writer([&capture, &done]
    {
        // Each sample is one more than the sample before it. A float holds these integers exactly.
        std::vector<float> block(128);
        float next = 0.0F;
        for (int round = 0; round < 4000; ++round)
        {
            for (auto& sample : block)
                sample = next++;
            const float* channels[] { block.data() };
            capture.push(channels, 1, static_cast<int>(block.size()));
        }
        done.store(true);
    });

    LiveOutputSnapshot snapshot;
    std::uint64_t last = 0;
    int reads = 0;
    bool consecutive = true;
    while (! done.load() || reads == 0)
    {
        if (! capture.read(snapshot) || snapshot.sequence == last)
            continue;
        CHECK(snapshot.sequence > last);
        last = snapshot.sequence;
        ++reads;
        // The first publishes start with the silent part of the ring.
        for (std::size_t index = 1; index < capacity; ++index)
            if (snapshot.samples[index - 1] != 0.0F && snapshot.samples[index] != snapshot.samples[index - 1] + 1.0F)
                consecutive = false;
    }
    writer.join();
    CHECK(reads > 0);
    CHECK(consecutive);
}
