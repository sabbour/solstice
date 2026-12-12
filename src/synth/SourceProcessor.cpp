#include "SourceProcessor.h"
#include "AssetDecoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace solstice::synth
{
namespace
{
inline constexpr std::size_t voiceCount = mpeVoiceCount;
inline constexpr std::size_t grainsPerVoice = 8;
inline constexpr int maxUnison = 10;
inline constexpr int middleC = 60;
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

float transferCurveValue (const ModulationCurve& curve, float value) noexcept
{
    return curve.pointCount == 0 ? value : evaluateModulationCurve (curve, value);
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
    double pitchSemitones;
    float leftGain;
    float rightGain;
};

std::optional<PreparedRegion> prepareRegion (const SampleRegion& region) noexcept
{
    const auto* audio = region.audio;
    if (audio == nullptr || ! std::isfinite (audio->sampleRate)
        || audio->sampleRate < 1.0 || audio->sampleRate > 384000.0
        || region.rootNote < 0 || region.rootNote > 127
        || region.lowNote < 0 || region.highNote > 127 || region.lowNote > region.highNote
        || region.lowVelocity < 0 || region.highVelocity > 127
        || region.lowVelocity > region.highVelocity
        || region.tune < -10'000 || region.tune > 10'000
        || region.transpose < -127 || region.transpose > 127
        || ! std::isfinite (region.volume) || region.volume < -144.0F || region.volume > 48.0F
        || ! std::isfinite (region.pan) || region.pan < -100.0F || region.pan > 100.0F)
        return std::nullopt;

    const auto frames = static_cast<std::size_t> (audio->frameCount());
    const auto end = region.endFrame != 0 ? region.endFrame : frames;
    if (region.startFrame >= end || end > frames
        || (audio->channels.size() > 1 && audio->channels[1].size() != frames))
        return std::nullopt;

    const auto loopStart = region.loopEnd != 0 ? region.loopStart : audio->loopStart;
    const auto loopEnd = region.loopEnd != 0 ? region.loopEnd : audio->loopEnd;
    const bool canLoop = region.loop && loopStart >= region.startFrame
                         && loopStart < loopEnd && loopEnd <= end;
    return PreparedRegion {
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
        canLoop ? static_cast<std::size_t> (loopEnd) : 0,
        static_cast<double> (region.transpose) + 0.01 * static_cast<double> (region.tune),
        static_cast<float> (std::pow (10.0, static_cast<double> (region.volume) / 20.0))
            * (region.pan <= 0.0F ? 1.0F : 1.0F - region.pan / 100.0F),
        static_cast<float> (std::pow (10.0, static_cast<double> (region.volume) / 20.0))
            * (region.pan >= 0.0F ? 1.0F : 1.0F + region.pan / 100.0F)
    };
}

std::vector<PreparedRegion> prepareRegions (const SourceProcessorConfig& config)
{
    std::vector<PreparedRegion> regions;
    if (! usesSampleRegions (config.source))
        return regions;

    if (config.sampleRegions != nullptr && config.sampleRegionCount > 0)
    {
        for (std::size_t i = 0; i < config.sampleRegionCount; ++i)
            if (const auto region = prepareRegion (config.sampleRegions[i]))
                regions.push_back (*region);
    }
    else if (const auto region = prepareRegion (SampleRegion {config.sampleAudio}))
        regions.push_back (*region);
    return regions;
}

StereoFrame readFrames (const PreparedRegion& region, double position, bool looping) noexcept
{
    const auto first = static_cast<std::size_t> (position);
    const auto second = looping && first + 1 == region.loopEnd
                            ? region.loopStart
                            : std::min (first + 1, region.end - 1);
    const auto fraction = static_cast<float> (position - static_cast<double> (first));
    return {interpolate (region.left[first], region.left[second], fraction) * region.leftGain,
            interpolate (region.right[first], region.right[second], fraction) * region.rightGain};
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

bool SourceProcessorConfig::hasUsableAsset() const noexcept
{
    if (source == SourceType::WavetableAsset)
        return wavetable != nullptr && wavetable->waveformCount() != 0;
    if (! usesSampleRegions (source))
        return true;
    if (sampleRegions != nullptr && sampleRegionCount > 0)
        return std::any_of (sampleRegions, sampleRegions + sampleRegionCount,
            [] (const SampleRegion& region) { return prepareRegion (region).has_value(); });
    return prepareRegion (SampleRegion {sampleAudio}).has_value();
}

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

    struct NoiseChannel
    {
        std::array<float, 8> octaves {};
        unsigned frame = 0;
        float sum = 0.0F;
        float crackle = 0.0F;
    };

    struct WavetableOscillator
    {
        double pitchRatio = 1.0;
        float left = 1.0F;
        float right = 1.0F;
    };

    enum class EnvelopeStage
    {
        Attack,
        Decay,
        Sustain,
        Release
    };

    struct Voice
    {
        bool active = false;
        EnvelopeStage envelopeStage = EnvelopeStage::Sustain;
        int note = 0;
        int channel = 1;
        float velocity = 0.0F;
        bool local = false;
        MpeVoiceValues mpe;
        std::array<double, maxUnison> phases {};
        double phaseStep = 0.0;
        double envelope = 0.0;
        double attackSamples = 0.0;
        double attackPosition = 0.0;
        double decaySamples = 0.0;
        double decayPosition = 0.0;
        double sustainLevel = 1.0;
        double releaseSamples = 0.0;
        double releasePosition = 0.0;
        double releaseStartEnvelope = 0.0;
        std::uint32_t noiseState = 1;
        std::uint32_t grainStartSeed = 1;
        NoiseChannel leftNoise;
        NoiseChannel rightNoise;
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
        config.sampleAudio = nullptr;
        config.level = bounded (config.level, 0.0F, 1.0F);
        config.pan = bounded (config.pan, -1.0F, 1.0F);
        config.envelopeLevel = bounded (config.envelopeLevel, 0.0F, 1.0F, 1.0F);
        config.attackSeconds = bounded (config.attackSeconds, 0.0F, 60.0F);
        config.decaySeconds = bounded (config.decaySeconds, 0.0F, 60.0F);
        config.sustainLevel = bounded (config.sustainLevel, 0.0F, 1.0F, 1.0F);
        config.releaseSeconds = bounded (config.releaseSeconds, 0.0F, 60.0F);
        config.pitchSemitones = bounded (config.pitchSemitones, -49.0F, 49.0F);
        config.wavetablePosition = bounded (config.wavetablePosition, 0.0F, 1.0F);
        config.wavetablePulseWidth = bounded (config.wavetablePulseWidth, 0.0F, 1.0F, 0.5F);
        config.wavetableSymmetry = bounded (config.wavetableSymmetry, -1.0F, 1.0F);
        config.wavetableUnison = std::clamp (config.wavetableUnison, 1, maxUnison);
        config.wavetableDetune = bounded (config.wavetableDetune, 0.0F, 1.0F);
        config.wavetableStereoSpread = bounded (config.wavetableStereoSpread, 0.0F, 1.0F);
        config.sampleStartOffset = bounded (config.sampleStartOffset, 0.0F, 1.0F);
        config.grainPosition = bounded (config.grainPosition, 0.0F, 1.0F);
        config.grainRateHz = bounded (config.grainRateHz, 0.0F, 200.0F);
        config.grainSizeSeconds = bounded (config.grainSizeSeconds, 0.001F, 1.0F, 0.08F);
        config.grainTilt = bounded (config.grainTilt, 0.0F, 1.0F, 0.5F);
        config.grainShape = bounded (config.grainShape, 0.0F, 1.0F);
        config.grainRandomDepth = bounded (config.grainRandomDepth, 0.0F, 1.0F);
        config.grainStartRandomDepth = bounded (config.grainStartRandomDepth, 0.0F, 1.0F);
        config.grainWidth = bounded (config.grainWidth, 0.0F, 1.0F);
        config.grainReverseChance = bounded (config.grainReverseChance, 0.0F, 1.0F, 0.5F);
        config.noiseWidth = bounded (config.noiseWidth, 0.0F, 1.0F);
        config.noiseDensity = bounded (config.noiseDensity, 0.0F, 1.0F, 1.0F);
        config.mpePitchBendRange = bounded (config.mpePitchBendRange, 0.0F, 48.0F);
        if (! std::isfinite (config.mpe.glidePitchWeight))
            config.mpe.glidePitchWeight = 0.0F;
        if (! std::isfinite (config.mpe.strikeAmpEnvelopeWeight))
            config.mpe.strikeAmpEnvelopeWeight = 0.0F;
        for (auto& weight : config.performance.sourcePitchWeights)
            if (! std::isfinite (weight))
                weight = 0.0F;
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
                const double voiceLevel = ampEnvelopeLevel (voice);
                const auto velocity = config.mpe.strikeAmpEnvelopeRouted
                    ? 1.0F : voice.velocity;
                leftOutput += frame.left * velocity * envelope * voiceLevel;
                rightOutput += frame.right * velocity * envelope * voiceLevel;
            }

            left[sample] =
                static_cast<float> (
                    leftOutput * static_cast<double> (leftGain));
            right[sample] =
                static_cast<float> (
                    rightOutput * static_cast<double> (rightGain));
        }
    }

    void processBlockWithModulation (
        std::array<float*, 3> left,
        std::array<float*, 3> right,
        const SourceOutputModulation& modulation,
        const std::array<float, 5>& performance,
        const std::size_t sampleCount,
        const MidiEvent* events,
        const std::size_t eventCount) noexcept
    {
        if (std::any_of (
                left.begin(), left.end(), [] (const float* buffer) { return buffer == nullptr; })
            || std::any_of (
                right.begin(), right.end(), [] (const float* buffer) { return buffer == nullptr; }))
            return;

        const bool hasRoutes = std::any_of (
            modulation.routed.begin(), modulation.routed.end(), [] (bool routed) { return routed; });
        for (std::size_t index = 0; index < performanceValues.size(); ++index)
            performanceValues[index] = std::isfinite (performance[index])
                ? std::clamp (performance[index], 0.0F, 1.0F)
                : 0.0F;
        for (auto& voice : voices)
            if (voice.active)
                updateVoicePitch (voice);
        std::size_t eventIndex = 0;
        for (std::size_t sample = 0; sample < sampleCount; ++sample)
        {
            while (events != nullptr
                   && eventIndex < eventCount
                   && events[eventIndex].sampleOffset <= sample)
            {
                processEvent (events[eventIndex]);
                ++eventIndex;
            }

            std::array<float, 3> leftOutput {};
            std::array<float, 3> rightOutput {};
            for (auto& voice : voices)
            {
                if (! voice.active)
                    continue;

                const double envelope = advanceEnvelope (voice);
                const float sourceEnvelope = static_cast<float> (
                    envelope * ampEnvelopeLevel (voice));
                const auto frame = renderVoice (voice, envelope > 0.0);
                for (std::size_t destination = 0; destination < leftOutput.size(); ++destination)
                {
                    float gain;
                    if (modulation.routed[destination])
                    {
                        const float normalized = std::clamp (
                            modulation.bases[destination]
                                + evaluateModulationRoute (
                                    modulation.curves[destination],
                                    modulation.weights[destination],
                                    sourceEnvelope),
                            0.0F, 1.0F);
                        gain = mixerGain (normalized);
                    }
                    else if (hasRoutes)
                        gain = mixerGain (modulation.bases[destination]);
                    else
                        gain = mixerGain (modulation.bases[destination]) * sourceEnvelope;
                    const auto velocity = config.mpe.strikeAmpEnvelopeRouted
                        ? 1.0F : voice.velocity;
                    leftOutput[destination] += static_cast<float> (
                        frame.left * velocity * gain);
                    rightOutput[destination] += static_cast<float> (
                        frame.right * velocity * gain);
                }
            }
            for (std::size_t destination = 0; destination < left.size(); ++destination)
            {
                left[destination][sample] =
                    leftOutput[destination] * leftBaseGain;
                right[destination][sample] =
                    rightOutput[destination] * rightBaseGain;
            }
        }
    }

    [[nodiscard]] bool voiceSnapshot (
        const std::size_t index, MpeVoiceSnapshot& output) const noexcept
    {
        if (index >= voices.size())
        {
            output = {};
            return false;
        }
        const auto& voice = voices[index];
        output = {
            voice.active,
            voice.channel,
            voice.note,
            voice.mpe
        };
        return true;
    }

private:
    void prepareWavetable (const DecodedWavetable* table) noexcept
    {
        firstCycle = nullptr;
        if (table == nullptr || table->waveformCount() == 0)
            return;
        cycleLength = table->cycleLength;
        const auto last = table->waveformCount() - 1;
        auto position = config.wavetablePosition * static_cast<double> (last);
        if (! config.wavetableMorph)
            position = std::round (position);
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

        pulseSplit = std::clamp (static_cast<double> (config.wavetablePulseWidth), 0.001, 0.999);
        pulseFirstScale = 0.5 / pulseSplit;
        pulseSecondScale = 0.5 / (1.0 - pulseSplit);
        const auto oscillatorCount = config.wavetableUnison;
        const float unisonGain = 1.0F / static_cast<float> (oscillatorCount);
        for (int i = 0; i < oscillatorCount; ++i)
        {
            const auto offset = oscillatorCount == 1 ? 0.0F
                : 2.0F * static_cast<float> (i) / static_cast<float> (oscillatorCount - 1) - 1.0F;
            const auto stereoOffset = offset * config.wavetableStereoSpread;
            wavetableOscillators[static_cast<std::size_t> (i)] = {
                std::exp2 (offset * config.wavetableDetune * (30.0 / 1200.0)),
                unisonGain * (1.0F - stereoOffset),
                unisonGain * (1.0F + stereoOffset)
            };
        }

        grainIntervalStep = std::min (1.0, config.grainRateHz / sampleRate);
        grainSpan = std::max (2.0, std::round (config.grainSizeSeconds * sampleRate) - 1.0);
        grainPeak = 0.1 + 0.8 * static_cast<double> (config.grainTilt);
        grainGain = 1.0F / std::clamp (config.grainRateHz * config.grainSizeSeconds,
                                       1.0F, static_cast<float> (grainsPerVoice));

        const double panAngle =
            (static_cast<double> (config.pan) + 1.0)
            * pi
            * 0.25;
        const float level = config.level * (config.source == SourceType::Sampler && config.normalizeSample
            ? 3.9810717F : 1.0F);
        leftBaseGain = level * static_cast<float> (std::cos (panAngle));
        rightBaseGain = level * static_cast<float> (std::sin (panAngle));
        leftGain = leftBaseGain;
        rightGain = rightBaseGain;

        if (updateVoices)
        {
            for (auto& voice : voices)
                updateVoiceTiming (voice);
        }
    }

    void updateVoicePitch (Voice& voice) const noexcept
    {
        double pitchBend = 0.0;
        if (config.mpe.glidePitchRouted)
        {
            const auto expression = std::clamp (
                transferCurveValue (config.mpe.curves.glide[0], voice.mpe.glide),
                -1.0F, 1.0F);
            const auto routeValue = evaluateModulationCurve (
                config.mpe.glidePitch, 0.5F + 0.5F * expression);
            pitchBend = static_cast<double> (config.mpePitchBendRange)
                * static_cast<double> (config.mpe.glidePitchWeight)
                * static_cast<double> (2.0F * routeValue - 1.0F);
        }
        for (std::size_t macro = 0; macro < performanceValues.size(); ++macro)
        {
            if (! config.performance.sourcePitchRouted[macro])
                continue;
            pitchBend += static_cast<double> (config.mpePitchBendRange)
                * static_cast<double> (evaluateModulationRoute (
                    config.performance.sourcePitchCurves[macro],
                    config.performance.sourcePitchWeights[macro],
                    performanceValues[macro]));
        }
        const auto pitch = std::exp2 (
            (static_cast<double> (config.pitchSemitones) + pitchBend) / 12.0);
        voice.phaseStep =
            noteFrequency (config.pitchKeytracking ? voice.note : middleC)
            * pitch / sampleRate;
        if (voice.sample != nullptr)
        {
            const auto keyOffset = config.pitchKeytracking ? voice.note - voice.sample->rootNote : 0;
            const auto semitones = keyOffset + static_cast<double> (config.pitchSemitones)
                + voice.sample->pitchSemitones + pitchBend;
            voice.sampleStep = (voice.sample->sampleRate / sampleRate) * std::exp2 (semitones / 12.0);
        }
    }

    void updateVoiceTiming (Voice& voice) const noexcept
    {
        if (! voice.active)
            return;

        updateVoicePitch (voice);
        if (voice.envelopeStage == EnvelopeStage::Release)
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

        if (voice.envelopeStage == EnvelopeStage::Attack)
        {
            const double progress =
                voice.attackSamples > 0.0
                    ? voice.attackPosition / voice.attackSamples
                    : 1.0;
            voice.attackSamples = static_cast<double> (config.attackSeconds) * sampleRate;
            voice.attackPosition = std::clamp (progress, 0.0, 1.0) * voice.attackSamples;
            voice.envelope = voice.attackSamples > 0.0
                ? voice.attackPosition / voice.attackSamples : 1.0;
            return;
        }
        if (voice.envelopeStage == EnvelopeStage::Decay)
        {
            const double progress =
                voice.decaySamples > 0.0
                    ? voice.decayPosition / voice.decaySamples
                    : 1.0;
            voice.decaySamples = static_cast<double> (config.decaySeconds) * sampleRate;
            voice.decayPosition = std::clamp (progress, 0.0, 1.0) * voice.decaySamples;
            voice.sustainLevel = config.sustainLevel;
            voice.envelope = voice.decaySamples > 0.0
                ? 1.0 + (voice.sustainLevel - 1.0) * voice.decayPosition / voice.decaySamples
                : voice.sustainLevel;
        }
        else
            voice.envelope = voice.sustainLevel;
    }

    void processEvent (const MidiEvent& event) noexcept
    {
        if (event.type == MidiEvent::Type::Reset)
        {
            reset();
            return;
        }
        if (event.channel < 1 || event.channel > 16)
            return;

        switch (event.type)
        {
        case MidiEvent::Type::NoteOff:
            if (event.note >= 0 && event.note <= 127
                && event.velocity >= 0 && event.velocity <= 127)
                noteOff (
                    event.channel, event.note, event.velocity, event.local);
            return;
        case MidiEvent::Type::NoteOn:
            if (event.note < 0 || event.note > 127
                || event.velocity < 0 || event.velocity > 127)
                return;
            if (event.velocity == 0)
            {
                noteOff (
                    event.channel, event.note, event.velocity, event.local);
                return;
            }
            noteOn (
                event.channel, event.note, event.velocity, event.local);
            return;
        case MidiEvent::Type::PitchBend:
            if (event.value >= 0 && event.value <= 16383)
                pitchBend (event.channel, event.value);
            return;
        case MidiEvent::Type::ControlChange:
            if (event.controller == 74 && event.value >= 0 && event.value <= 127)
                slide (event.channel, event.value);
            return;
        case MidiEvent::Type::ChannelPressure:
            if (event.value >= 0 && event.value <= 127)
                pressure (event.channel, event.value);
            return;
        case MidiEvent::Type::AllNotesOff:
            noteOffChannel (event.channel, event.velocity);
            return;
        case MidiEvent::Type::AllSoundOff:
            allSoundOffChannel (event.channel);
            return;
        case MidiEvent::Type::Reset:
            return;
        }
    }

    void allSoundOffChannel (const int channel) noexcept
    {
        for (auto& voice : voices)
            if (voice.active && voice.channel == channel)
                voice = {};
    }

    void noteOffChannel (const int channel, const int velocity) noexcept
    {
        for (auto& voice : voices)
            if (voice.active && voice.envelopeStage != EnvelopeStage::Release
                && voice.channel == channel)
                releaseVoice (voice, std::clamp (velocity, 0, 127));
    }

    void noteOn (
        const int channel,
        const int note,
        const int velocity,
        const bool local) noexcept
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
                && voice.envelopeStage != EnvelopeStage::Release
                && voice.channel == channel && voice.note == note
                && voice.local == local)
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
        selected->channel = channel;
        selected->local = local;
        selected->velocity = static_cast<float> (velocity) / 127.0F;
        selected->mpe.strike = selected->velocity;
        selected->mpe.slide =
            config.mpeSlideRelative ? 0.0F : 64.0F / 127.0F;
        selected->sample = sample;
        updateVoicePitch (*selected);
        if (config.source == SourceType::WavetableAsset)
            for (int i = 1; i < config.wavetableUnison; ++i)
                selected->phases[static_cast<std::size_t> (i)] = 0.25 * i / config.wavetableUnison;
        if (config.source == SourceType::Sampler)
        {
            selected->samplePosition = static_cast<double> (sample->start)
                + config.sampleStartOffset * static_cast<double> (sample->end - sample->start - 1);
            selected->looping = selected->samplePosition < static_cast<double> (sample->loopEnd);
        }
        selected->attackSamples =
            static_cast<double> (config.attackSeconds)
            * sampleRate;
        selected->decaySamples =
            static_cast<double> (config.decaySeconds)
            * sampleRate;
        selected->sustainLevel = config.sustainLevel;
        selected->envelopeStage = selected->attackSamples > 0.0
            ? EnvelopeStage::Attack
            : selected->decaySamples > 0.0 ? EnvelopeStage::Decay : EnvelopeStage::Sustain;
        selected->envelope = selected->attackSamples > 0.0 ? 0.0
            : selected->decaySamples > 0.0 ? 1.0 : selected->sustainLevel;
        selected->noiseState =
            0x9E3779B9U
            ^ static_cast<std::uint32_t> (note) * 0x85EBCA6BU
            ^ static_cast<std::uint32_t> (serial);
        if (config.source == SourceType::Granular)
        {
            selected->noiseState = mixSeed (selected->noiseState);
            selected->grainStartSeed = mixSeed (selected->noiseState ^ 0xA0761D65U);
            if (selected->grainStartSeed == 0)
                selected->grainStartSeed = 1;
        }
        if (selected->noiseState == 0)
            selected->noiseState = 1;
        selected->serial = serial;
    }

    void noteOff (
        const int channel,
        const int note,
        const int velocity,
        const bool local) noexcept
    {
        for (auto& voice : voices)
        {
            if (! voice.active || voice.envelopeStage == EnvelopeStage::Release
                || voice.channel != channel || voice.note != note
                || voice.local != local)
                continue;
            releaseVoice (voice, velocity);
        }
    }

    void releaseVoice (Voice& voice, const int velocity) noexcept
    {
        voice.mpe.lift = static_cast<float> (velocity) / 127.0F;
        voice.releaseSamples =
            static_cast<double> (config.releaseSeconds)
            * sampleRate;
        if (voice.releaseSamples <= 0.0
            || voice.envelope <= 0.0)
        {
            voice.active = false;
            return;
        }
        voice.envelopeStage = EnvelopeStage::Release;
        voice.releasePosition = 0.0;
        voice.releaseStartEnvelope = voice.envelope;
    }

    void pitchBend (const int channel, const int value) noexcept
    {
        const auto bend = static_cast<float> (value - 8192) / 8192.0F;
        for (auto& voice : voices)
            if (voice.active && voice.envelopeStage != EnvelopeStage::Release
                && voice.channel == channel)
            {
                voice.mpe.glide = bend;
                updateVoicePitch (voice);
            }
    }

    void slide (const int channel, const int value) noexcept
    {
        const auto position = config.mpeSlideRelative
            ? static_cast<float> (value - 64) / 64.0F
            : static_cast<float> (value) / 127.0F;
        for (auto& voice : voices)
            if (voice.active && voice.envelopeStage != EnvelopeStage::Release
                && voice.channel == channel)
                voice.mpe.slide = std::clamp (position, -1.0F, 1.0F);
    }

    void pressure (const int channel, const int value) noexcept
    {
        const auto amount = static_cast<float> (value) / 127.0F;
        for (auto& voice : voices)
            if (voice.active && voice.envelopeStage != EnvelopeStage::Release
                && voice.channel == channel)
                voice.mpe.press = amount;
    }

    [[nodiscard]] float ampEnvelopeLevel (const Voice& voice) const noexcept
    {
        auto level = config.envelopeLevel;
        if (config.mpe.strikeAmpEnvelopeRouted)
        {
            const auto expression = std::clamp (
                transferCurveValue (
                    config.mpe.curves.strike[0], voice.mpe.strike),
                0.0F, 1.0F);
            level += evaluateModulationCurve (
                config.mpe.strikeAmpEnvelope, expression)
                * config.mpe.strikeAmpEnvelopeWeight;
        }
        return std::clamp (level, 0.0F, 1.0F);
    }

    [[nodiscard]] static double advanceEnvelope (Voice& voice) noexcept
    {
        const double output = voice.envelope;
        if (voice.envelopeStage == EnvelopeStage::Release)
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
        else if (voice.envelopeStage == EnvelopeStage::Attack)
        {
            voice.attackPosition += 1.0;
            if (voice.attackPosition >= voice.attackSamples)
            {
                voice.envelope = 1.0;
                voice.envelopeStage = voice.decaySamples > 0.0
                    ? EnvelopeStage::Decay : EnvelopeStage::Sustain;
                voice.attackPosition = 0.0;
            }
            else
                voice.envelope = std::min (
                    1.0,
                    voice.attackPosition / voice.attackSamples);
        }
        else if (voice.envelopeStage == EnvelopeStage::Decay)
        {
            voice.decayPosition += 1.0;
            if (voice.decayPosition >= voice.decaySamples)
            {
                voice.envelope = voice.sustainLevel;
                voice.envelopeStage = EnvelopeStage::Sustain;
                voice.decayPosition = 0.0;
            }
            else
                voice.envelope = 1.0 + (voice.sustainLevel - 1.0)
                    * voice.decayPosition / voice.decaySamples;
        }
        else
            voice.envelope = voice.sustainLevel;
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
            || (config.grainDirection == GrainDirection::Random
                && noiseSample (voice.noiseState) < 2.0F * config.grainReverseChance - 1.0F);
        const auto pitch = std::exp2 (static_cast<double> (pitchRandom * config.grainRandomDepth));
        const auto& region = *voice.sample;
        const auto last = static_cast<double> (region.end - region.start - 1);
        const auto step = voice.sampleStep * pitch;
        const auto span = std::min (grainSpan, std::floor (last / step));
        const auto travel = std::min (last, step * grainSpan);
        auto start = config.grainPosition;
        if (config.grainStartRandomDepth > 0.0F)
        {
            const auto lower = std::max (0.0F, start - config.grainStartRandomDepth);
            const auto upper = std::min (1.0F, start + config.grainStartRandomDepth);
            start = interpolate (lower, upper, 0.5F * (noiseSample (voice.grainStartSeed) + 1.0F));
        }
        const auto position = static_cast<double> (region.start)
            + start * (last - travel) + (reverse ? travel : 0.0);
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

        if (voice.envelopeStage != EnvelopeStage::Release && grainIntervalStep > 0.0)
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

    float renderNoise (std::uint32_t& seed, NoiseChannel& channel) const noexcept
    {
        const auto white = noiseSample (seed);
        if (config.noiseType == NoiseType::Pink)
        {
            // Each octave replaces one held random value at half the rate of the previous octave.
            auto changed = ++channel.frame;
            for (auto& octave : channel.octaves)
            {
                if ((changed & 1U) != 0U)
                {
                    const auto next = noiseSample (seed);
                    channel.sum += next - octave;
                    octave = next;
                    break;
                }
                changed >>= 1U;
            }
            return (channel.sum + white) * (0.25F * config.noiseDensity);
        }
        if (config.noiseType == NoiseType::Crackle)
        {
            channel.crackle = std::abs (white) > 1.0F - 0.04F * config.noiseDensity
                ? white : channel.crackle * 0.4F;
            return channel.crackle;
        }
        return white * config.noiseDensity;
    }

    StereoFrame renderWavetable (Voice& voice, bool audible) const noexcept
    {
        StereoFrame output;
        for (int i = 0; i < config.wavetableUnison; ++i)
        {
            const auto index = static_cast<std::size_t> (i);
            const auto& oscillator = wavetableOscillators[index];
            auto& phase = voice.phases[index];
            if (audible && firstCycle != nullptr)
            {
                const auto splitPhase = phase < pulseSplit ? phase * pulseFirstScale
                    : 0.5 + (phase - pulseSplit) * pulseSecondScale;
                const auto warped = splitPhase + config.wavetableSymmetry * splitPhase * (1.0 - splitPhase);
                auto sample = readCycle (firstCycle, cycleLength, warped);
                if (cycleBlend > 0.0F)
                    sample = interpolate (sample, readCycle (nextCycle, cycleLength, warped), cycleBlend);
                output.left += sample * oscillator.left;
                output.right += sample * oscillator.right;
            }
            phase += voice.phaseStep * oscillator.pitchRatio;
            phase -= std::floor (phase);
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
            voice.phases[0] = std::fmod (voice.phases[0] + voice.phaseStep, 1.0);
            if (! audible)
                return {};
            mono = renderNoise (voice.noiseState, voice.leftNoise);
            return {mono, config.noiseWidth > 0.0F
                ? interpolate (mono, renderNoise (voice.noiseState, voice.rightNoise), config.noiseWidth)
                : mono};
        case SourceType::WavetableAsset:
            return renderWavetable (voice, audible);
        default:
            if (audible)
            {
                const auto& table = config.source == SourceType::Saw ? sawTable : sineTable;
                mono = readCycle (table.data(), table.size(), voice.phases[0]);
            }
            break;
        }
        voice.phases[0] = std::fmod (voice.phases[0] + voice.phaseStep, 1.0);
        return {mono, mono};
    }

    SourceProcessorConfig config {};
    std::vector<PreparedRegion> regions;
    const float* firstCycle = nullptr;
    const float* nextCycle = nullptr;
    std::size_t cycleLength = 0;
    float cycleBlend = 0.0F;
    double pulseSplit = 0.5;
    double pulseFirstScale = 1.0;
    double pulseSecondScale = 1.0;
    std::array<WavetableOscillator, maxUnison> wavetableOscillators {};
    double grainIntervalStep = 0.0;
    double grainSpan = 0.0;
    double grainPeak = 0.5;
    float grainGain = 1.0F;
    double sampleRate = defaultSampleRate;
    std::array<double, 128> phaseSteps {};
    std::array<float, wavetableSize> sineTable {};
    std::array<float, wavetableSize> sawTable {};
    std::array<Voice, voiceCount> voices {};
    std::array<float, 5> performanceValues {};
    float leftGain = 0.0F;
    float rightGain = 0.0F;
    float leftBaseGain = 0.0F;
    float rightBaseGain = 0.0F;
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

void SourceProcessor::processBlockWithModulation (
    std::array<float*, 3> left,
    std::array<float*, 3> right,
    const SourceOutputModulation& modulation,
    const std::array<float, 5>& performance,
    const std::size_t sampleCount,
    const MidiEvent* events,
    const std::size_t eventCount) noexcept
{
    impl->processBlockWithModulation (
        left,
        right,
        modulation,
        performance,
        sampleCount,
        events,
        eventCount);
}

bool SourceProcessor::voiceSnapshot (
    const std::size_t voice, MpeVoiceSnapshot& output) const noexcept
{
    return impl->voiceSnapshot (voice, output);
}

} // namespace solstice::synth
