#include "SourceProcessor.h"
#include "AssetDecoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace solstice::synth
{
namespace
{
inline constexpr std::size_t voiceCount = 8;
inline constexpr std::size_t grainsPerVoice = 8;
inline constexpr std::size_t wavetableSize = 1024;
inline constexpr double defaultSampleRate = 48000.0;
inline constexpr double pi = 3.14159265358979323846;
inline constexpr float noiseBinWidth = 2.0F / 16777216.0F;

struct StereoFrame
{
    float left = 0.0F;
    float right = 0.0F;
};

float bounded (float value, float low, float high, float fallback = 0.0F) noexcept
{
    return std::isfinite (value) ? std::clamp (value, low, high) : fallback;
}

bool usesSampleRegions (SourceType source) noexcept
{
    return source == SourceType::Sampler || source == SourceType::Granular;
}

double noteFrequency (int note) noexcept
{
    return 440.0 * std::pow (2.0, static_cast<double> (note - 69) / 12.0);
}

float interpolate (float first, float second, float fraction) noexcept
{
    return first + (second - first) * fraction;
}

float readCycle (const float* data, std::size_t length, double phase) noexcept
{
    const auto position = phase * static_cast<double> (length);
    const auto index = static_cast<std::size_t> (position);
    if (index >= length)
        return data[0];
    const auto next = index + 1 == length ? 0 : index + 1;
    return interpolate (data[index], data[next],
                        static_cast<float> (position - static_cast<double> (index)));
}

struct PreparedRegion
{
    const float* left;
    const float* right;
    double sampleRate;
    int rootNote;
    int lowNote;
    int highNote;
    int lowVelocity;
    int highVelocity;
    std::size_t start;
    std::size_t end;
    std::size_t loopStart;
    std::size_t loopEnd;
};

std::vector<PreparedRegion> prepareRegions (const SourceProcessorConfig& config)
{
    std::vector<PreparedRegion> regions;
    if (! usesSampleRegions (config.source) || config.sampleRegions == nullptr)
        return regions;

    for (std::size_t i = 0; i < config.sampleRegionCount; ++i)
    {
        const auto& region = config.sampleRegions[i];
        const auto* audio = region.audio;
        if (audio == nullptr || ! std::isfinite (audio->sampleRate)
            || audio->sampleRate < 1.0 || audio->sampleRate > 384000.0
            || region.rootNote < 0 || region.rootNote > 127
            || region.lowNote < 0 || region.highNote > 127 || region.lowNote > region.highNote
            || region.lowVelocity < 0 || region.highVelocity > 127
            || region.lowVelocity > region.highVelocity)
            continue;

        const auto frames = static_cast<std::size_t> (audio->frameCount());
        const auto end = region.endFrame != 0 ? region.endFrame : frames;
        if (region.startFrame >= end || end > frames
            || (audio->channels.size() > 1 && audio->channels[1].size() != frames))
            continue;

        const auto loopStart = region.loopEnd != 0 ? region.loopStart : audio->loopStart;
        const auto loopEnd = region.loopEnd != 0 ? region.loopEnd : audio->loopEnd;
        const bool canLoop = region.loop && loopStart >= region.startFrame
                             && loopStart < loopEnd && loopEnd <= end;
        regions.push_back ({
            audio->channels[0].data(),
            audio->channels[audio->channels.size() > 1 ? 1 : 0].data(),
            audio->sampleRate,
            region.rootNote,
            region.lowNote,
            region.highNote,
            region.lowVelocity,
            region.highVelocity,
            region.startFrame,
            end,
            canLoop ? static_cast<std::size_t> (loopStart) : 0,
            canLoop ? static_cast<std::size_t> (loopEnd) : 0
        });
    }
    return regions;
}

StereoFrame readFrames (const PreparedRegion& region, double position, bool looping) noexcept
{
    const auto first = static_cast<std::size_t> (position);
    const auto second = looping && first + 1 == region.loopEnd
                            ? region.loopStart
                            : std::min (first + 1, region.end - 1);
    const auto fraction = static_cast<float> (position - static_cast<double> (first));
    return {interpolate (region.left[first], region.left[second], fraction),
            interpolate (region.right[first], region.right[second], fraction)};
}

float noiseSample (std::uint32_t& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float> (state >> 8) * noiseBinWidth - 1.0F;
}

std::uint32_t mixSeed (std::uint32_t seed) noexcept
{
    seed = (seed ^ (seed >> 16)) * 0x7FEB352DU;
    seed = (seed ^ (seed >> 15)) * 0x846CA68BU;
    return seed ^ (seed >> 16);
}
} // namespace

class SourceProcessor::Impl
{
public:
    struct Grain
    {
        double age = 0.0;
        double span = 0.0;
        double start = 0.0;
        double pitch = 0.0;
        float pan = 0.0F;
    };

    struct Voice
    {
        bool active = false;
        bool releasing = false;
        int note = 0;
        float velocity = 0.0F;
        double phase = 0.0;
        double phaseStep = 0.0;
        double envelope = 0.0;
        double attackSamples = 0.0;
        double attackPosition = 0.0;
        double releaseSamples = 0.0;
        double releasePosition = 0.0;
        double releaseStartEnvelope = 0.0;
        std::uint32_t noiseState = 1;
        std::uint64_t serial = 0;
        const PreparedRegion* sample = nullptr;
        double samplePosition = 0.0;
        double sampleStep = 0.0;
        bool looping = false;
        double grainClock = 1.0;
        std::array<Grain, grainsPerVoice> grains {};
    };

    Impl()
    {
        for (std::size_t index = 0; index < wavetableSize; ++index)
        {
            const auto phase =
                static_cast<double> (index)
                / static_cast<double> (wavetableSize);
            sineTable[index] =
                static_cast<float> (std::sin (2.0 * pi * phase));
            sawTable[index] =
                static_cast<float> (2.0 * phase - 1.0);
        }
        updatePreparedState();
    }

    void prepare (const double requestedSampleRate)
    {
        const double nextRate = std::isfinite (requestedSampleRate) && requestedSampleRate >= 1.0
            ? requestedSampleRate : defaultSampleRate;
        if (config.source == SourceType::Granular && nextRate != sampleRate)
        {
            const double scale = nextRate / sampleRate;
            for (auto& voice : voices)
                for (auto& grain : voice.grains)
                    if (grain.age < grain.span)
                    {
                        grain.age *= scale;
                        grain.span *= scale;
                    }
        }
        sampleRate = nextRate;
        updatePreparedState (true);
    }

    void configure (const SourceProcessorConfig& requested)
    {
        auto newRegions = prepareRegions (requested);
        if (usesSampleRegions (config.source) || usesSampleRegions (requested.source))
            reset();
        regions = std::move (newRegions);
        config = requested;
        config.sampleRegions = nullptr;
        config.sampleRegionCount = 0;
        config.level = bounded (config.level, 0.0F, 1.0F);
        config.pan = bounded (config.pan, -1.0F, 1.0F);
        config.attackSeconds = bounded (config.attackSeconds, 0.0F, 60.0F);
        config.releaseSeconds = bounded (config.releaseSeconds, 0.0F, 60.0F);
        config.pitchSemitones = bounded (config.pitchSemitones, -48.0F, 48.0F);
        config.wavetablePosition = bounded (config.wavetablePosition, 0.0F, 1.0F);
        config.sampleStartOffset = bounded (config.sampleStartOffset, 0.0F, 1.0F);
        config.grainPosition = bounded (config.grainPosition, 0.0F, 1.0F);
        config.grainRateHz = bounded (config.grainRateHz, 0.0F, 200.0F);
        config.grainSizeSeconds = bounded (config.grainSizeSeconds, 0.001F, 1.0F, 0.08F);
        config.grainTilt = bounded (config.grainTilt, 0.0F, 1.0F, 0.5F);
        config.grainShape = bounded (config.grainShape, 0.0F, 1.0F);
        config.grainRandomDepth = bounded (config.grainRandomDepth, 0.0F, 1.0F);
        config.grainWidth = bounded (config.grainWidth, 0.0F, 1.0F);
        prepareWavetable (config.source == SourceType::WavetableAsset ? config.wavetable : nullptr);
        updatePreparedState (true);
    }

    void reset() noexcept
    {
        voices = {};
        nextVoiceSerial = 0;
    }

    void processBlock (
        float* left,
        float* right,
        const std::size_t sampleCount,
        const MidiEvent* events,
        const std::size_t eventCount) noexcept
    {
        if (left == nullptr || right == nullptr)
            return;

        std::size_t eventIndex = 0;
        for (std::size_t sample = 0;
             sample < sampleCount;
             ++sample)
        {
            while (events != nullptr
                   && eventIndex < eventCount
                   && events[eventIndex].sampleOffset <= sample)
            {
                processEvent (events[eventIndex]);
                ++eventIndex;
            }

            double leftOutput = 0.0;
            double rightOutput = 0.0;
            for (auto& voice : voices)
            {
                if (! voice.active)
                    continue;

                const double envelope = advanceEnvelope (voice);
                const auto frame = renderVoice (voice, envelope > 0.0);
                leftOutput += frame.left * voice.velocity * envelope;
                rightOutput += frame.right * voice.velocity * envelope;
            }

            left[sample] =
                static_cast<float> (
                    leftOutput * static_cast<double> (leftGain));
            right[sample] =
                static_cast<float> (
                    rightOutput * static_cast<double> (rightGain));
        }
    }

private:
    void prepareWavetable (const DecodedWavetable* table) noexcept
    {
        firstCycle = nullptr;
        if (table == nullptr || table->waveformCount() == 0)
            return;
        cycleLength = table->cycleLength;
        const auto last = table->waveformCount() - 1;
        const auto position = config.wavetablePosition * static_cast<double> (last);
        const auto index = static_cast<std::size_t> (position);
        firstCycle = table->samples.data() + index * cycleLength;
        nextCycle = table->samples.data() + std::min (index + 1, last) * cycleLength;
        cycleBlend = static_cast<float> (position - static_cast<double> (index));
    }

    void updatePreparedState (const bool updateVoices = false)
    {
        const auto pitch = std::exp2 (static_cast<double> (config.pitchSemitones) / 12.0);
        for (int note = 0; note < 128; ++note)
            phaseSteps[static_cast<std::size_t> (note)] =
                noteFrequency (note) * pitch / sampleRate;

        grainIntervalStep = std::min (1.0, config.grainRateHz / sampleRate);
        grainSpan = std::max (2.0, std::round (config.grainSizeSeconds * sampleRate) - 1.0);
        grainPeak = 0.1 + 0.8 * static_cast<double> (config.grainTilt);
        grainGain = 1.0F / std::clamp (config.grainRateHz * config.grainSizeSeconds,
                                       1.0F, static_cast<float> (grainsPerVoice));

        const double panAngle =
            (static_cast<double> (config.pan) + 1.0)
            * pi
            * 0.25;
        leftGain =
            config.level * static_cast<float> (std::cos (panAngle));
        rightGain =
            config.level * static_cast<float> (std::sin (panAngle));

        if (updateVoices)
        {
            for (auto& voice : voices)
                updateVoiceTiming (voice);
        }
    }

    void updateVoicePitch (Voice& voice) const noexcept
    {
        voice.phaseStep = phaseSteps[static_cast<std::size_t> (voice.note)];
        if (voice.sample != nullptr)
        {
            const auto semitones = static_cast<double> (voice.note - voice.sample->rootNote)
                + config.pitchSemitones;
            voice.sampleStep = (voice.sample->sampleRate / sampleRate) * std::exp2 (semitones / 12.0);
        }
    }

    void updateVoiceTiming (Voice& voice) const noexcept
    {
        if (! voice.active)
            return;

        updateVoicePitch (voice);
        if (voice.releasing)
        {
            const double progress =
                voice.releaseSamples > 0.0
                    ? voice.releasePosition / voice.releaseSamples
                    : 1.0;
            voice.releaseSamples =
                static_cast<double> (config.releaseSeconds)
                * sampleRate;
            if (voice.releaseSamples <= 0.0)
            {
                voice.active = false;
                return;
            }
            voice.releasePosition =
                std::clamp (progress, 0.0, 1.0)
                * voice.releaseSamples;
            voice.envelope =
                voice.releaseStartEnvelope
                * (1.0 - voice.releasePosition
                   / voice.releaseSamples);
            return;
        }

        const double progress =
            voice.attackSamples > 0.0
                ? voice.attackPosition / voice.attackSamples
                : 1.0;
        voice.attackSamples =
            static_cast<double> (config.attackSeconds)
            * sampleRate;
        if (voice.attackSamples <= 0.0)
        {
            voice.attackPosition = 0.0;
            voice.envelope = 1.0;
            return;
        }
        voice.attackPosition =
            std::clamp (progress, 0.0, 1.0)
            * voice.attackSamples;
        voice.envelope =
            std::min (
                1.0,
                voice.attackPosition / voice.attackSamples);
    }

    void processEvent (const MidiEvent& event) noexcept
    {
        if (event.note < 0
            || event.note > 127
            || event.velocity < 0
            || event.velocity > 127)
            return;

        switch (event.type)
        {
        case MidiEvent::Type::NoteOff:
            noteOff (event.note);
            return;
        case MidiEvent::Type::NoteOn:
            if (event.velocity == 0)
            {
                noteOff (event.note);
                return;
            }
            noteOn (event.note, event.velocity);
            return;
        }
    }

    void noteOn (const int note, const int velocity) noexcept
    {
        const PreparedRegion* sample = nullptr;
        if (usesSampleRegions (config.source))
        {
            const auto match = std::find_if (regions.begin(), regions.end(),
                [note, velocity] (const PreparedRegion& region)
                {
                    return note >= region.lowNote && note <= region.highNote
                           && velocity >= region.lowVelocity && velocity <= region.highVelocity;
                });
            if (match == regions.end())
                return;
            sample = &*match;
        }

        Voice* selected = nullptr;
        for (auto& voice : voices)
        {
            if (voice.active
                && ! voice.releasing
                && voice.note == note)
            {
                selected = &voice;
                break;
            }
        }
        if (selected == nullptr)
        {
            for (auto& voice : voices)
            {
                if (! voice.active)
                {
                    selected = &voice;
                    break;
                }
            }
        }
        if (selected == nullptr)
        {
            selected = &voices[0];
            for (auto& voice : voices)
                if (voice.serial < selected->serial)
                    selected = &voice;
        }

        const auto serial = ++nextVoiceSerial;
        *selected = {};
        selected->active = true;
        selected->note = note;
        selected->velocity = static_cast<float> (velocity) / 127.0F;
        selected->sample = sample;
        updateVoicePitch (*selected);
        if (config.source == SourceType::Sampler)
        {
            selected->samplePosition = static_cast<double> (sample->start)
                + config.sampleStartOffset * static_cast<double> (sample->end - sample->start - 1);
            selected->looping = selected->samplePosition < static_cast<double> (sample->loopEnd);
        }
        selected->attackSamples =
            static_cast<double> (config.attackSeconds)
            * sampleRate;
        selected->envelope =
            selected->attackSamples > 0.0 ? 0.0 : 1.0;
        selected->noiseState =
            0x9E3779B9U
            ^ static_cast<std::uint32_t> (note) * 0x85EBCA6BU
            ^ static_cast<std::uint32_t> (serial);
        if (config.source == SourceType::Granular)
            selected->noiseState = mixSeed (selected->noiseState);
        if (selected->noiseState == 0)
            selected->noiseState = 1;
        selected->serial = serial;
    }

    void noteOff (const int note) noexcept
    {
        for (auto& voice : voices)
        {
            if (! voice.active || voice.releasing || voice.note != note)
                continue;

            voice.releaseSamples =
                static_cast<double> (config.releaseSeconds)
                * sampleRate;
            if (voice.releaseSamples <= 0.0
                || voice.envelope <= 0.0)
            {
                voice.active = false;
                continue;
            }
            voice.releasing = true;
            voice.releasePosition = 0.0;
            voice.releaseStartEnvelope = voice.envelope;
        }
    }

    [[nodiscard]] static double advanceEnvelope (Voice& voice) noexcept
    {
        const double output = voice.envelope;
        if (voice.releasing)
        {
            voice.releasePosition += 1.0;
            if (voice.releasePosition >= voice.releaseSamples)
            {
                voice.active = false;
                voice.envelope = 0.0;
            }
            else
            {
                voice.envelope =
                    voice.releaseStartEnvelope
                    * (1.0
                       - voice.releasePosition
                             / voice.releaseSamples);
            }
        }
        else
        {
            if (voice.attackSamples <= 0.0)
            {
                voice.envelope = 1.0;
            }
            else
            {
                voice.attackPosition += 1.0;
                voice.envelope = std::min (
                    1.0,
                    voice.attackPosition / voice.attackSamples);
            }
        }
        return output;
    }

    static StereoFrame renderSample (Voice& voice) noexcept
    {
        const auto& region = *voice.sample;
        const auto frame = readFrames (region, voice.samplePosition, voice.looping);
        voice.samplePosition += voice.sampleStep;
        if (voice.looping && voice.samplePosition >= static_cast<double> (region.loopEnd))
        {
            voice.samplePosition = static_cast<double> (region.loopStart)
                + std::fmod (voice.samplePosition - static_cast<double> (region.loopEnd),
                             static_cast<double> (region.loopEnd - region.loopStart));
        }
        else if (voice.samplePosition >= static_cast<double> (region.end))
        {
            voice.active = false;
        }
        return frame;
    }

    void startGrain (Voice& voice) const noexcept
    {
        const auto grain = std::find_if (voice.grains.begin(), voice.grains.end(),
                                        [] (const Grain& g) { return g.age >= g.span; });
        // Skip launches when all eight grains are active.
        if (grain == voice.grains.end())
            return;

        const auto pitchRandom = noiseSample (voice.noiseState) + noiseBinWidth * 0.5F;
        const auto panRandom = noiseSample (voice.noiseState);
        const bool reverse = config.grainDirection == GrainDirection::Reverse
            || (config.grainDirection == GrainDirection::Random && noiseSample (voice.noiseState) < 0.0F);
        const auto pitch = std::exp2 (static_cast<double> (pitchRandom * config.grainRandomDepth));
        const auto& region = *voice.sample;
        const auto last = static_cast<double> (region.end - region.start - 1);
        const auto step = voice.sampleStep * pitch;
        const auto span = std::min (grainSpan, std::floor (last / step));
        const auto travel = std::min (last, step * grainSpan);
        const auto position = static_cast<double> (region.start)
            + config.grainPosition * (last - travel) + (reverse ? travel : 0.0);
        // The launch sample has zero window gain. The next sample starts at age one.
        *grain = {1.0, span, position, reverse ? -pitch : pitch, panRandom * config.grainWidth};
    }

    StereoFrame renderGrains (Voice& voice) const noexcept
    {
        const auto& region = *voice.sample;
        StereoFrame output;
        for (auto& grain : voice.grains)
        {
            if (grain.age >= grain.span)
                continue;
            const auto position = grain.start + grain.age * (voice.sampleStep * grain.pitch);
            if (! (position >= static_cast<double> (region.start)
                   && position < static_cast<double> (region.end)))
            {
                grain.age = grain.span;
                continue;
            }

            const auto phase = grain.age / grain.span;
            const auto ramp = static_cast<float> (phase < grainPeak
                ? phase / grainPeak
                : (1.0 - phase) / (1.0 - grainPeak));
            const auto window = interpolate (ramp, ramp * ramp, config.grainShape) * grainGain;
            const auto frame = readFrames (region, position, false);
            const auto mid = (frame.left + frame.right) * 0.5F;
            const auto side = (frame.left - frame.right) * (0.5F * config.grainWidth);
            output.left += (mid + side) * (1.0F - std::max (grain.pan, 0.0F)) * window;
            output.right += (mid - side) * (1.0F + std::min (grain.pan, 0.0F)) * window;

            grain.age += 1.0;
        }

        if (! voice.releasing && grainIntervalStep > 0.0)
        {
            if (voice.grainClock >= 1.0)
            {
                voice.grainClock -= 1.0;
                startGrain (voice);
            }
            voice.grainClock += grainIntervalStep;
        }
        return output;
    }

    StereoFrame renderVoice (Voice& voice, bool audible) noexcept
    {
        float mono = 0.0F;
        switch (config.source)
        {
        case SourceType::Sampler:
            return renderSample (voice);
        case SourceType::Granular:
            return renderGrains (voice);
        case SourceType::Noise:
            if (audible)
                mono = noiseSample (voice.noiseState);
            break;
        case SourceType::WavetableAsset:
            if (audible && firstCycle != nullptr)
            {
                mono = readCycle (firstCycle, cycleLength, voice.phase);
                if (cycleBlend > 0.0F)
                    mono = interpolate (mono, readCycle (nextCycle, cycleLength, voice.phase), cycleBlend);
            }
            break;
        default:
            if (audible)
            {
                const auto& table = config.source == SourceType::Saw ? sawTable : sineTable;
                mono = readCycle (table.data(), table.size(), voice.phase);
            }
            break;
        }
        voice.phase = std::fmod (voice.phase + voice.phaseStep, 1.0);
        return {mono, mono};
    }

    SourceProcessorConfig config {};
    std::vector<PreparedRegion> regions;
    const float* firstCycle = nullptr;
    const float* nextCycle = nullptr;
    std::size_t cycleLength = 0;
    float cycleBlend = 0.0F;
    double grainIntervalStep = 0.0;
    double grainSpan = 0.0;
    double grainPeak = 0.5;
    float grainGain = 1.0F;
    double sampleRate = defaultSampleRate;
    std::array<double, 128> phaseSteps {};
    std::array<float, wavetableSize> sineTable {};
    std::array<float, wavetableSize> sawTable {};
    std::array<Voice, voiceCount> voices {};
    float leftGain = 0.0F;
    float rightGain = 0.0F;
    std::uint64_t nextVoiceSerial = 0;
};

SourceProcessor::SourceProcessor()
    : impl (std::make_unique<Impl>())
{
}

SourceProcessor::~SourceProcessor() = default;

void SourceProcessor::prepare (const double sampleRate)
{
    impl->prepare (sampleRate);
}

void SourceProcessor::configure (
    const SourceProcessorConfig& config)
{
    impl->configure (config);
}

void SourceProcessor::reset() noexcept
{
    impl->reset();
}

void SourceProcessor::processBlock (
    float* left,
    float* right,
    const std::size_t sampleCount,
    const MidiEvent* events,
    const std::size_t eventCount) noexcept
{
    impl->processBlock (
        left,
        right,
        sampleCount,
        events,
        eventCount);
}

} // namespace solstice::synth
