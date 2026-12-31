#include "SourceProcessor.h"
#include "AssetDecoder.h"
#include "Biquad.h"
#include "GrainWindow.h"
#include "MpeSlide.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace solstice::synth
{
namespace
{
inline constexpr std::size_t voiceCount = mpeVoiceCount;
inline constexpr std::size_t grainsPerVoice = 8;
// Equator2 starts two grains on each launch, one for each side of the stereo field.
inline constexpr std::size_t grainsPerLaunch = 2;
inline constexpr int maxUnison = 5;
// Built-in wavetable cycles peak at 0.5 in the reference.
inline constexpr float singleWavetableGain = 0.5F;
inline constexpr int middleC = 60;
inline constexpr std::size_t wavetableSize = 1024;
inline constexpr std::size_t storedCycleSize = 2048;
inline constexpr double defaultSampleRate = 48000.0;
inline constexpr double routedMinimumAttackSeconds = 0.00225;
inline constexpr double routedReleaseStepSeconds = 109.0 / 48000.0;
inline constexpr double routedAttackThresholdSeconds = 0.0023;
// Equator2 starts a routed attack one 109-frame voice segment after note-on.
inline constexpr double routedAttackHoldSeconds = 109.0 / 48000.0;
inline constexpr double pi = 3.14159265358979323846;
inline constexpr float inverseSqrt2 = 0.7071067811865475F;
inline constexpr float wavetableDcStep = 0.001308068F;
inline constexpr float noiseBinWidth = 2.0F / 16777216.0F;
// One unit of FM input moves the read phase by 16 cycles.
inline constexpr double fmDepthCycles = 16.0;

inline constexpr float crackleGain = 0.433F;
inline constexpr std::size_t crackleStartupFrames = 192;

// Equator2 Pink Noise: a signed 32-bit LCG into a third-order pinking filter with a gain of 2.
constexpr std::array pinkFeedback {2.49496007F, -2.01727009F, 0.522189021F};
constexpr std::array pinkForward {0.0998440012F, -0.191986993F, 0.101225398F, -0.0088175796F};
constexpr float pinkInputScale = 4.6566101e-10F;
constexpr float pinkGateMaximum = 0.2976F;
// Equator2 renders a voice in segments that also end every 109 frames at 48 kHz after its note-on.
constexpr double pinkGridSeconds = 109.0 / 48000.0;

// One Noise generator. Each voice slot keeps one across notes.
struct NoiseGenerator
{
    std::uint32_t seed = 1;
    std::array<float, 3> history {};
};

struct StereoFrame
{
    float left = 0.0F;
    float right = 0.0F;
};

float bounded (float value, float low, float high, float fallback = 0.0F) noexcept
{
    return std::isfinite (value) ? std::clamp (value, low, high) : fallback;
}

double routedAttackHold (float seconds, bool routed) noexcept
{
    return routed && seconds > routedAttackThresholdSeconds ? routedAttackHoldSeconds : 0.0;
}

// The reference converts a source pitch offset to a frequency ratio with
// ((128 + x) / (128 - x))^64, where x is ln 2 times the offset in octaves.
// At +12 semitones, the ratio is 6.8 ppm above 2.
double referencePitchRatio (double semitones) noexcept
{
    const auto x = 0.693147182 * semitones / 12.0;
    auto ratio = (128.0 + x) / (128.0 - x);
    for (int i = 0; i < 6; ++i)
        ratio *= ratio;
    return ratio;
}

bool usesSampleRegions (SourceType source) noexcept
{
    return source == SourceType::Sampler || source == SourceType::Granular;
}

bool sourceSpecific (RuntimeModulationDestination destination) noexcept
{
    return destination == RuntimeModulationDestination::SourceLevel
        || destination == RuntimeModulationDestination::SourceFine
        || destination == RuntimeModulationDestination::SourcePan
        || destination == RuntimeModulationDestination::SourceRingModAmount
        || destination == RuntimeModulationDestination::SourceFmAmount1
        || destination == RuntimeModulationDestination::SourceFmAmount2
        || destination == RuntimeModulationDestination::SourceNoiseWidth
        || destination == RuntimeModulationDestination::SourceNoiseDensity
        || destination == RuntimeModulationDestination::SourceSend
        || destination == RuntimeModulationDestination::SourceFilterCutoff
        || destination == RuntimeModulationDestination::SourceFilterResonance
        || destination == RuntimeModulationDestination::SourceFilterDrive
        || destination == RuntimeModulationDestination::SourceFilterCombDelay
        || destination == RuntimeModulationDestination::SourceFilterCombMix
        || destination == RuntimeModulationDestination::SourceFilterCombFeedback
        || destination == RuntimeModulationDestination::SourceFilterWaveshaperBias
        || destination == RuntimeModulationDestination::SourceFilterWaveshaperLevel
        || destination == RuntimeModulationDestination::SourceFilterToneHpf
        || destination == RuntimeModulationDestination::SourceFilterToneLpf
        || destination == RuntimeModulationDestination::SourceSampleStartOffset
        || destination == RuntimeModulationDestination::WavetablePosition
        || destination == RuntimeModulationDestination::WavetablePulseWidth
        || destination == RuntimeModulationDestination::WavetableDetune
        || destination == RuntimeModulationDestination::GranularTilt
        || destination == RuntimeModulationDestination::GranularRate
        || destination == RuntimeModulationDestination::GranularSize
        || destination == RuntimeModulationDestination::GranularPitchRandom
        || destination == RuntimeModulationDestination::GranularScanRate
        || destination == RuntimeModulationDestination::GranularPosition
        || destination == RuntimeModulationDestination::GranularShape
        || destination == RuntimeModulationDestination::GranularStartRandom
        || destination == RuntimeModulationDestination::GranularStereoWidth
        || destination == RuntimeModulationDestination::GranularSamplerIndex
        || destination == RuntimeModulationDestination::GranularDirection
        || destination == RuntimeModulationDestination::SourceCoarse
        || (destination >= RuntimeModulationDestination::WavetablePosition
            && destination <= RuntimeModulationDestination::WavetableStereoSpread);
}

std::size_t routeCacheIndex (RuntimeModulationDestination destination, std::size_t parameter) noexcept
{
    constexpr auto destinations = runtimeDestinationCount;
    if (destination == RuntimeModulationDestination::SourceSend && parameter > 0)
        return destinations + parameter - 1;
    if (destination == RuntimeModulationDestination::Filter1Send && parameter > 0)
        return destinations + 4 + parameter - 1;
    if (destination == RuntimeModulationDestination::Filter2Send && parameter > 0)
        return destinations + 6 + parameter - 1;
    return static_cast<std::size_t> (destination);
}

float transferCurveValue (const ModulationCurve& curve, float value) noexcept
{
    return curve.pointCount == 0 ? value : evaluateModulationCurve (curve, value);
}

float interpolate (float first, float second, float fraction) noexcept
{
    return first + (second - first) * fraction;
}

// The reference pans with this polynomial cosine for angles from 0 to pi/2.
// The center gain is 0.701467, not 1/sqrt(2).
float panCosine (float angle) noexcept
{
    const auto square = angle * angle;
    return 1.0F - (0.510187924F - square * 0.0425156616F) * square;
}

float sourcePanGain (float pan) noexcept
{
    return panCosine (
        (1.0F - std::clamp (pan, -1.0F, 1.0F)) * static_cast<float> (pi / 4.0));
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

// The measured crossover pitches use cycles per output frame.
constexpr auto wavetableBandSteps = []
{
    std::array<double, 14> steps {};
    steps.back() = 0.195117;
    for (std::size_t i = steps.size() - 1; i > 0; --i)
        steps[i - 1] = steps[i] / 1.601638;
    return steps;
}();
inline constexpr double wavetableHarmonicLimit = 0.377125;

struct WavetableRead
{
    std::size_t band = 0;
    float blend = 0.0F;
};

WavetableRead selectWavetableBand (double phaseStep) noexcept
{
    const auto next = std::upper_bound (wavetableBandSteps.begin(), wavetableBandSteps.end(), phaseStep);
    const auto band = static_cast<std::size_t> (next - wavetableBandSteps.begin());
    if (next == wavetableBandSteps.end())
        return {band, 0.0F};
    const auto start = band == 0 ? 0.0 : next[-1];
    return {band, static_cast<float> ((phaseStep - start) / (*next - start))};
}

void transformCycle (std::vector<std::complex<double>>& values, bool inverse)
{
    const auto size = values.size();
    for (std::size_t i = 1, reversed = 0; i < size; ++i)
    {
        auto bit = size >> 1;
        for (; (reversed & bit) != 0; bit >>= 1)
            reversed ^= bit;
        reversed ^= bit;
        if (i < reversed)
            std::swap (values[i], values[reversed]);
    }
    for (std::size_t width = 2; width <= size; width *= 2)
    {
        const auto root = std::polar (1.0, (inverse ? 2.0 : -2.0) * pi / static_cast<double> (width));
        for (std::size_t base = 0; base < size; base += width)
        {
            std::complex<double> factor {1.0};
            for (std::size_t i = base; i < base + width / 2; ++i)
            {
                const auto even = values[i];
                const auto odd = factor * values[i + width / 2];
                values[i] = even + odd;
                values[i + width / 2] = even - odd;
                factor *= root;
            }
        }
    }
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
    bool granularInstrument;
    int sequencePosition;
};

std::optional<PreparedRegion> prepareRegion (const SampleRegion& region, int keyShift = 0) noexcept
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
        region.lowNote - keyShift,
        region.highNote - keyShift,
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
            * (region.pan >= 0.0F ? 1.0F : 1.0F + region.pan / 100.0F),
        region.granularInstrument,
        region.sequencePosition
    };
}

std::vector<PreparedRegion> prepareRegions (const SourceProcessorConfig& config)
{
    std::vector<PreparedRegion> regions;
    if (! usesSampleRegions (config.source))
        return regions;

    const auto keyShift = config.source == SourceType::Sampler
        ? std::clamp (config.samplerKeyShift, -95, 95) : 0;
    if (config.sampleRegions != nullptr && config.sampleRegionCount > 0)
    {
        for (std::size_t i = 0; i < config.sampleRegionCount; ++i)
            if (const auto region = prepareRegion (config.sampleRegions[i], keyShift))
                regions.push_back (*region);
    }
    else if (const auto region = prepareRegion (SampleRegion {config.sampleAudio}, keyShift))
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

struct GrainRandom
{
    using Generator = std::linear_congruential_engine<std::uint64_t, 0x5deece66dULL, 11, 1ULL << 48>;
    Generator settings {1};
    Generator direction {0};

    static float next (Generator& generator) noexcept
    {
        const auto value = static_cast<float> (generator() >> 16) * 0x1p-32F;
        return value < 1.0F ? value : 1.0F - std::numeric_limits<float>::epsilon();
    }

    struct Draw
    {
        float start, pitch, direction;
    };

    Draw grain (float shared, float depth) noexcept
    {
        const auto start = shared + 0.999F * depth * next (settings);
        const auto pitch = next (settings);
        settings(); // The stereo draw advances the sequence even at full width.
        return {start, pitch, next (direction)};
    }
};

float pinkSample (NoiseGenerator& generator) noexcept
{
    generator.seed = generator.seed * 1103515245U + 12345U;
    const auto white = static_cast<float> (static_cast<std::int32_t> (generator.seed)) * pinkInputScale;
    auto& h = generator.history;
    const auto next = pinkFeedback[0] * h[0] + pinkFeedback[1] * h[1] + pinkFeedback[2] * h[2] + white;
    const auto output = pinkForward[0] * next + pinkForward[1] * h[0]
        + pinkForward[2] * h[1] + pinkForward[3] * h[2];
    h = {next, h[0], h[1]};
    return output;
}

// Each Noise voice slot starts from the same seed, so notes that start together sum in phase.
NoiseGenerator noiseSlotGenerator (const std::uint32_t salt) noexcept
{
    const auto seed = 0x9E3779B9U ^ salt;
    return {seed == 0 ? 1U : seed, {}};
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
        double launchStep = 0.0;
        float pan = 0.0F;
        const PreparedRegion* sample = nullptr;
        bool rightChannel = false;
        double length = 0.0; // Window length in frames. Zero uses the span as the window.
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
        Pluck,
        Release
    };

    struct Voice
    {
        bool active = false;
        // A fast release of a Noise or built-in source mutes the output at once.
        // The voice still feeds FM in its release.
        bool outputMuted = false;
        EnvelopeStage envelopeStage = EnvelopeStage::Sustain;
        EnvelopeRepeat envelopeRepeat = EnvelopeRepeat::AdsR;
        bool gate = false;
        int note = 0;
        double portamentoOffsetSemitones = 0.0;
        double portamentoStep = 0.0;
        double portamentoDrive = 0.0;
        double portamentoSpeed = 0.0;
        int channel = 1;
        float velocity = 0.0F;
        float velocityGain = 0.0F;
        float strikeInput = 0.0F;
        float strikeValue = 0.0F;
        VoiceEnvelope envelope2;
        float sourceOffset = 0.0F;
        float coarseValue = 0.0F;
        float fineValue = 0.0F;
        float pan = 0.0F;
        float wavetablePulseWidth = 0.25F;
        float wavetableDetune = 0.0F;
        float noiseWidth = 0.0F;
        float noiseDensity = 1.0F;
        float granularRate = 0.0F;
        float granularSize = 0.0F;
        float granularPosition = 0.0F;
        float granularPitchRandom = 0.0F;
        float granularScanRate = 0.5F;
        float granularShape = 0.0F;
        float granularStartRandom = 0.0F;
        float granularStereoWidth = 0.0F;
        float granularSamplerIndex = 0.0F;
        float granularDirection = 1.0F;
        float ampEnvelopeOffset = 0.0F;
        double ampAttackSeconds = 0.0;
        double ampReleaseSeconds = 0.0;
        double ampDecaySeconds = 0.0;
        double ampPluckWidthSeconds = 0.0;
        float ampPluckLevel = 1.0F;
        bool ampDecayInitialized = false;
        float normalizedLevelOffset = 0.0F;
        // LFO and Envelope 2 to 5 routes to Source Level move the gain on a tick grid that starts at note-on.
        float levelTickGain = 0.0F;
        float levelTickStep = 0.0F;
        std::size_t levelTickCountdown = 0;
        bool levelTickHeld = false;
        // The Source Level offset at the end of the tick that starts in this frame.
        float levelTickOffset = 0.0F;
        // The gain at the end of a tick that does not hold, or -1.
        float levelTickTarget = -1.0F;
        float cutoffOffset = 0.0F;
        float sourceFilterOffset = 0.0F;
        float sourceFilterResonance = 0.0F;
        float sourceFilterDrive = 0.0F;
        float sourceFilterCombDelay = 0.0F;
        float sourceFilterCombMix = 0.0F;
        float sourceFilterCombFeedback = 0.0F;
        float sourceFilterWaveshaperBias = 0.0F;
        float sourceFilterWaveshaperLevel = 0.0F;
        float sourceFilterToneHpf = 0.0F;
        float sourceFilterToneLpf = 0.0F;
        float sampleStartOffset = 0.0F;
        bool sampleStartApplied = false;
        std::array<std::array<float, 10>, 2> filterOffsets {};
        std::array<float, 3> outputValues {};
        std::array<float, 5> sourceSendValues {};
        std::array<std::array<float, 3>, 2> filterSendValues {};
        std::array<float, 2> fmAmounts {};
        std::size_t samplesSinceNote = 0;
        bool local = false;
        int slideOrigin = detail::defaultMpeSlide;
        bool slideOriginPending = false;
        MpeVoiceValues mpe;
        int unison = 0;
        float detune = 0.0F, spread = 0.0F, symmetry = 0.0F;
        std::array<WavetableOscillator, maxUnison> oscillators {};
        std::array<double, maxUnison> phases {};
        std::array<WavetableRead, maxUnison> wavetableReads {};
        std::array<float, maxUnison> wavetableDc {};
        double phaseStep = 0.0;
        double pitchKey = 0.0;
        double pitchBend = 0.0;
        int pitchNote = 0;
        bool pitchValid = false;
        int tuningCents = 0;
        double envelope = 0.0;
        bool routedEnvelope = false;
        // A routed voice outlives its Amp Envelope until no output bus carries it.
        bool heldAfterEnvelope = false;
        double envelopeStepPosition = 0.0;
        double attackStartEnvelope = 0.0;
        double attackSamples = 0.0;
        double attackPosition = 0.0;
        double decaySamples = 0.0;
        double decayPosition = 0.0;
        double sustainLevel = 1.0;
        double releaseSamples = 0.0;
        double releasePosition = 0.0;
        double releaseStartEnvelope = 0.0;
        double pluckSamples = 0.0;
        double pluckPosition = 0.0;
        double pluckStartEnvelope = 0.0;
        // A routed Pluck waits for the tick grid, then ramps to one Pluck value at each tick.
        double pluckDelay = 0.0;
        double pluckTickStep = 0.0;
        std::size_t pluckTickCountdown = 0;
        bool pluckTickHeld = false;
        // A routed Amp Envelope ramps over each tick from note-on. A tick that crosses the end of
        // the block holds the gain until the block ends, and the next tick catches up.
        std::size_t ampTickPosition = 0;
        double ampTickGain = 0.0;
        double ampTickStep = 0.0;
        bool ampTickRamp = false;
        bool ampTickHeld = false;
        bool ampTickHeldTick = false;
        // After a routed Pluck, the first tick ramps from the Pluck gain.
        bool ampTickResume = false;
        // The first tick of a note does not hold, so the note starts on time.
        bool ampTickFirst = true;
        std::uint32_t noiseState = 1;
        std::uint32_t grainStartSeed = 1;
        NoiseGenerator pinkLeft;
        NoiseGenerator pinkRight;
        bool pinkReady = false;
        std::uint64_t serial = 0;
        bool inPreset = false, routedAttack = false, sampleEnded = false;
        // The first modulation update after note-on sets the onset hold from the routed Attack.
        bool attackHoldPending = false;
        double glideAttackHold = 0.0;
        const PreparedRegion* sample = nullptr;
        double samplePosition = 0.0;
        double sampleStep = 0.0;
        bool looping = false;
        // Equator2 plays every region whose key and velocity ranges hold the note. The first
        // match uses the fields above. Other matches play here with the same gain.
        struct SampleLayer
        {
            const PreparedRegion* sample = nullptr;
            double position = 0.0;
            double step = 0.0;
            bool looping = false;
            bool ended = false;
        };
        std::array<SampleLayer, 3> layers {};
        std::size_t layerCount = 0;
        double grainClock = 0.0;
        double grainScanOffset = 0.0;
        double grainScanRange = 0.0; // Start range of the last grain in frames. Zero before the first grain.
        double lfoPhase = 0.0;
        float slideValue = 0.0F;
        bool firstGrain = true;
        std::array<Grain, grainsPerVoice * grainsPerLaunch> grains {};
        std::size_t crackleFrames = 0;
        std::size_t noiseFrames = 0;
        std::array<detail::Biquad::History, 4> wavetableShape {};
    };

    using VoiceFilters = std::array<std::optional<FilterProcessor>, voiceCount>;

    Impl() : routeCache (std::make_unique<RouteCache>())
    {
        channelSlide.fill (detail::defaultMpeSlide);
        channelGlide = {};
        channelPress = {};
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
        for (std::size_t note = 0; note < noteFrequencies.size(); ++note)
            noteFrequencies[note] = 440.0 * std::pow (
                2.0, (static_cast<double> (note) - 69.0) / 12.0);
        prepareWavetableShapeFilters();
        updatePreparedState();
    }

    void prepare (const double requestedSampleRate)
    {
        const double nextRate = std::isfinite (requestedSampleRate) && requestedSampleRate >= 1.0
            ? requestedSampleRate : defaultSampleRate;
        const bool rateChanged = nextRate != sampleRate;
        if (rateChanged)
            for (auto& voice : voices)
                voice.pitchValid = false;
        if (rateChanged)
            filters = prepareFilters (config.filter, nextRate);
        if (config.source == SourceType::Granular && nextRate != sampleRate)
        {
            const double scale = nextRate / sampleRate;
            for (auto& voice : voices)
            {
                voice.grainClock *= scale;
                for (auto& grain : voice.grains)
                    if (grain.age < grain.span)
                    {
                        grain.age *= scale;
                        grain.span *= scale;
                        grain.length *= scale;
                        grain.launchStep /= scale;
                    }
            }
        }
        const auto nextEnvelopeStep = std::max (1.0, std::round (routedReleaseStepSeconds * nextRate));
        for (auto& voice : voices)
        {
            voice.portamentoStep *= sampleRate / nextRate;
            if (voice.attackPosition < 0.0)
                voice.attackPosition *= nextRate / sampleRate;
            if (voice.releasePosition < 0.0)
                voice.releasePosition *= nextRate / sampleRate;
            voice.pluckDelay = std::round (voice.pluckDelay * nextRate / sampleRate);
            voice.envelopeStepPosition = std::floor (
                voice.envelopeStepPosition * nextEnvelopeStep / routedEnvelopeStep);
        }
        routedEnvelopeStep = nextEnvelopeStep;
        sampleRate = nextRate;
        prepareWavetableShapeFilters();
        updatePreparedState (true);
    }

    void configure (const SourceProcessorConfig& requested)
    {
        auto newRegions = prepareRegions (requested);
        auto newFilters = prepareFilters (requested.filter, sampleRate);
        std::vector<RuntimeModulationRoute> newRoutes;
        std::array<bool, runtimeDestinationCount> newAmpRoutes {};
        std::array<bool, runtimeDestinationCount> newDynamicRoutes {};
        std::array<bool, runtimeDestinationCount> newSampleEnvelopeRoutes {};
        for (std::size_t i = 0; i < requested.noteModulationRouteCount
             && requested.noteModulationRoutes != nullptr; ++i)
        {
            const auto& route = requested.noteModulationRoutes[i];
            if (sourceSpecific (route.destination) && route.target != requested.noteModulationTarget)
                continue;
            newRoutes.push_back (route);
            if (route.source == RuntimeModulationSource::AmpEnvelope)
                newAmpRoutes[static_cast<std::size_t> (route.destination)] = true;
            if (route.source == RuntimeModulationSource::Envelope && route.sourceTarget == 0)
                newSampleEnvelopeRoutes[static_cast<std::size_t> (route.destination)] = true;
            if (route.source == RuntimeModulationSource::AmpEnvelope
                || route.source == RuntimeModulationSource::Lfo1
                || route.source == RuntimeModulationSource::Lfo
                || route.source == RuntimeModulationSource::Envelope
                || route.source == RuntimeModulationSource::Math
                || route.source == RuntimeModulationSource::MultiMod)
                newDynamicRoutes[static_cast<std::size_t> (route.destination)] = true;
        }
        if (usesSampleRegions (config.source) || usesSampleRegions (requested.source))
            reset();
        const auto builtInSine = [] (const SourceProcessorConfig& item)
        {
            return item.source == SourceType::WavetableAsset && item.wavetable != nullptr
                && item.wavetable->id == "sine";
        };
        const auto sine = builtInSine (requested);
        if (sine != configuredBuiltInSine || sineProcessed)
            sineWarmupPending.fill (sine && ! configuredBuiltInSine);
        if (! sine)
            sineWarmup = {};
        configuredBuiltInSine = sine;
        sineProcessed = false;
        const auto levelRoute = [&] (const bool envelopeSource)
        {
            return std::any_of (newRoutes.begin(), newRoutes.end(), [envelopeSource] (const auto& route)
            {
                return route.destination == RuntimeModulationDestination::SourceLevel
                    && (envelopeSource
                        ? route.source == RuntimeModulationSource::Envelope2
                            || route.source == RuntimeModulationSource::Envelope
                        : route.source == RuntimeModulationSource::Lfo1
                            || route.source == RuntimeModulationSource::Lfo);
            }) && ! newAmpRoutes[static_cast<std::size_t> (RuntimeModulationDestination::SourceLevel)];
        };
        envelopeLevelTicks = levelRoute (true);
        lfoLevelTicks = envelopeLevelTicks || levelRoute (false);
        regions = std::move (newRegions);
        filters = std::move (newFilters);
        const bool newNoiseSeed = requested.noiseSeedSalt != config.noiseSeedSalt;
        config = requested;
        if (newNoiseSeed)
            noiseGenerators.fill (noiseSlotGenerator (config.noiseSeedSalt));
        for (auto& voice : voices)
            voice.pitchValid = false;
        noteRoutes = std::move (newRoutes);
        ampRoutes = newAmpRoutes;
        dynamicRoutes = newDynamicRoutes;
        sampleEnvelopeRoutes = newSampleEnvelopeRoutes;
        invalidateRoutes();
        clearRouteCache();
        config.noteModulationRoutes = noteRoutes.data();
        config.noteModulationRouteCount = noteRoutes.size();
        routeGroups.build (config.noteModulationRoutes, config.noteModulationRouteCount);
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
        config.pluckLevel = bounded (config.pluckLevel, 0.0F, 1.0F, 1.0F);
        config.pluckWidthSeconds = bounded (config.pluckWidthSeconds, 0.0F, 60.0F);
        config.normalizedAttack = bounded (config.normalizedAttack, 0.0F, 1.0F);
        config.normalizedDecay = bounded (config.normalizedDecay, 0.0F, 1.0F);
        config.normalizedRelease = bounded (config.normalizedRelease, 0.0F, 1.0F);
        config.normalizedPluckWidth = bounded (config.normalizedPluckWidth, 0.0F, 1.0F, 0.1F);
        config.pitchSemitones = bounded (config.pitchSemitones, -97.0F, 97.0F);
        config.portamentoDuration = bounded (config.portamentoDuration, 0.0F, 1.0F);
        config.coarseValue = bounded (config.coarseValue, -1.0F, 1.0F);
        config.wavetablePosition = bounded (config.wavetablePosition, 0.0F, 1.0F);
        config.wavetablePulseWidth = bounded (
            config.wavetablePulseWidth, 0.0F, 1.0F, 0.25F);
        config.wavetableSymmetry = bounded (config.wavetableSymmetry, -1.0F, 1.0F);
        config.wavetableUnison = std::clamp (config.wavetableUnison, 1, maxUnison);
        config.wavetableDetune = bounded (config.wavetableDetune, 0.0F, 1.0F);
        config.wavetableStereoSpread = bounded (config.wavetableStereoSpread, 0.0F, 1.0F);
        config.sampleStartOffset = bounded (config.sampleStartOffset, 0.0F, 1.0F);
        config.grainSamplerIndex = bounded (config.grainSamplerIndex, 0.0F, 1.0F, 0.5F);
        config.grainPosition = bounded (config.grainPosition, 0.0F, 1.0F);
        config.grainScanRate = bounded (config.grainScanRate, 0.0F, 1.0F, 0.5F);
        config.grainRateHz = bounded (config.grainRateHz, 0.0F, 200.0F);
        config.grainSizeSeconds = bounded (config.grainSizeSeconds, 0.001F, 16.0F, 0.08F);
        config.grainTilt = bounded (config.grainTilt, 0.0F, 1.0F, 0.5F);
        config.grainShape = bounded (config.grainShape, 0.0F, 1.0F);
        config.grainRandomDepth = bounded (config.grainRandomDepth, 0.0F, 1.0F);
        config.grainStartRandomDepth = bounded (config.grainStartRandomDepth, 0.0F, 1.0F);
        config.granularSamplerIndex = bounded (
            config.granularSamplerIndex, 0.0F, 1.0F);
        config.grainWidth = bounded (config.grainWidth, 0.0F, 1.0F);
        config.grainReverseChance = bounded (config.grainReverseChance, 0.0F, 1.0F, 0.5F);
        config.noiseWidth = bounded (config.noiseWidth, 0.0F, 1.0F);
        config.noiseDensity = bounded (config.noiseDensity, 0.0F, 1.0F, 1.0F);
        config.mpePitchBendRange = bounded (config.mpePitchBendRange, 0.0F, 96.0F);
        presetBendRange = config.mpePitchBendRange;
        if (! std::isfinite (config.mpe.glidePitchWeight))
            config.mpe.glidePitchWeight = 0.0F;
        if (! std::isfinite (config.mpe.strikeAmpEnvelopeWeight))
            config.mpe.strikeAmpEnvelopeWeight = 0.0F;
        prepareWavetable (config.source == SourceType::WavetableAsset ? config.wavetable : nullptr);
        updatePreparedState (true);
    }

    void reset() noexcept
    {
        voices = {};
        grainGenerators = {};
        noiseGenerators.fill (noiseSlotGenerator (config.noiseSeedSalt));
        invalidateRoutes();
        clearRouteCache();
        channelSlide.fill (detail::defaultMpeSlide);
        channelGlide = {};
        channelGlobalBend = {};
        channelPress = {};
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
                noiseSegmentPending = true;
            }
            if (noiseSegmentPending)
                beginNoiseSegment();
            for (auto& voice : voices)
                voice.slideOriginPending = false;

            double leftOutput = 0.0;
            double rightOutput = 0.0;
            for (auto& voice : voices)
            {
                if (! voice.active)
                    continue;
                if (voice.outputMuted)
                {
                    voice.active = false;
                    continue;
                }

                voice.noiseWidth = config.noiseWidth;
                voice.noiseDensity = config.noiseDensity;
                if (advancePortamento (voice))
                    updateVoicePitch (voice);
                const double envelope = advanceAmpEnvelope (voice);
                const double voiceLevel = ampEnvelopeLevel (voice);
                const auto frame = renderFilteredVoice (voice, envelope > 0.0, static_cast<float> (envelope * voiceLevel));
                const auto velocity = config.mpe.strikeAmpEnvelopeRouted
                    ? 1.0F : voice.velocityGain;
                leftOutput += frame.left * velocity * envelope * voiceLevel;
                rightOutput += frame.right * velocity * envelope * voiceLevel;
            }

            left[sample] = static_cast<float> (leftOutput);
            right[sample] = static_cast<float> (rightOutput);
            advanceFrame();
        }
    }

    // Equator2 fills the left channel of each voice segment from the Pink Noise generator of
    // the voice, then the right channel. A segment ends at an event and every pinkGridFrames
    // after the note-on.
    void beginNoiseSegment() noexcept
    {
        noiseSegmentPending = false;
        for (auto& voice : voices)
            voice.pinkReady = false;
    }

    void beginPresetBlock (
        const std::array<float, 5>& performance, const double tempoBpm,
        const int bendRange, const int globalRange) noexcept
    {
        const float range = bendRange < 0 ? presetBendRange : static_cast<float> (bendRange);
        if (range != config.mpePitchBendRange || globalRange != globalBendRange)
        {
            config.mpePitchBendRange = range;
            globalBendRange = globalRange;
            invalidateRoutes();
            for (auto& voice : voices)
                if (voice.active)
                    updateVoicePitch (voice);
        }
        for (std::size_t i = 0; i < performanceValues.size(); ++i)
        {
            const auto value = std::isfinite (performance[i])
                ? std::clamp (performance[i], 0.0F, 1.0F) : 0.0F;
            if (performanceValues[i] != value)
            {
                performanceValues[i] = value;
                invalidateRoutes();
            }
        }
        currentTempoBpm = std::isfinite (tempoBpm) && tempoBpm > 0.0
            ? tempoBpm : 120.0;
        if (config.grainBpmSync)
        {
            const auto rate =
                granularRateHz (config.performance.normalizedRate, currentTempoBpm, true);
            updateGrains (static_cast<float> (rate),
                         static_cast<float> (grainSpanSeconds (
                             config.performance.normalizedSize, rate)));
        }
        const auto previousAttack = config.attackSeconds;
        const auto previousDecay = config.decaySeconds;
        if (config.envelopeSync)
        {
            config.attackSeconds = static_cast<float> (
                syncedEnvelopeSeconds (config.normalizedAttack, tempoBpm));
            config.decaySeconds = static_cast<float> (
                syncedEnvelopeSeconds (config.normalizedDecay, tempoBpm));
        }
        const bool timingChanged = previousAttack != config.attackSeconds
            || previousDecay != config.decaySeconds;
        for (auto& voice : voices)
            if (voice.active)
            {
                if (timingChanged)
                {
                    if (! config.ampAttackRouted)
                        voice.ampAttackSeconds = config.attackSeconds;
                    if (! config.ampReleaseRouted)
                        voice.ampReleaseSeconds = config.releaseSeconds;
                    if (! config.ampDecayRouted)
                        voice.ampDecaySeconds = config.decaySeconds;
                    updateVoiceTiming (voice);
                }
                else
                    updateVoicePitch (voice);
            }
    }

    void processPresetEvent (
        const MidiEvent& event, const bool hasRoutes, const bool routedAttack) noexcept
    {
        processEvent (event, true, hasRoutes, routedAttack);
        noiseSegmentPending = true;
    }

    void stopPresetVoice (const std::size_t index) noexcept
    {
        if (index >= voices.size())
            return;
        invalidateRoutes();
        voices[index] = {};
    }

    [[nodiscard]] bool presetVoiceEnvelopeEnded (const std::size_t index) const noexcept
    {
        return index >= voices.size() || ! voices[index].active || voices[index].heldAfterEnvelope;
    }

    [[nodiscard]] float presetAmpEnvelope (const std::size_t index) const noexcept
    {
        if (index >= voices.size())
            return 0.0F;
        const auto& voice = voices[index];
        return voice.active ? static_cast<float> (voice.envelope * ampEnvelopeLevel (voice)) : 0.0F;
    }

    [[nodiscard]] std::optional<float> presetFilterCutoff (
        const std::size_t voice) const noexcept
    {
        if (!filters || voice >= filters->size())
            return std::nullopt;
        const auto& filter = (*filters)[voice];
        return filter ? filter->cutoffPosition() : std::nullopt;
    }

    [[nodiscard]] std::optional<float> presetFilterResonance (
        const std::size_t voice) const noexcept
    {
        if (!filters || voice >= filters->size())
            return std::nullopt;
        const auto& filter = (*filters)[voice];
        return filter ? filter->resonancePosition() : std::nullopt;
    }

    [[nodiscard]] std::optional<float> presetFilterDrive (
        const std::size_t voice) const noexcept
    {
        if (!filters || voice >= filters->size())
            return std::nullopt;
        const auto& filter = (*filters)[voice];
        return filter ? filter->drivePosition() : std::nullopt;
    }

    [[nodiscard]] std::optional<float> presetLevelPosition (
        const std::size_t index) const noexcept
    {
        if (index >= voices.size() || ! voices[index].active)
            return std::nullopt;
        const auto& voice = voices[index];
        return std::clamp (
            normalizedLevel + voice.normalizedLevelOffset, 0.0F, 1.0F);
    }

    [[nodiscard]] std::optional<float> presetPanPosition (
        const std::size_t index) const noexcept
    {
        if (index >= voices.size() || ! voices[index].active)
            return std::nullopt;
        return (std::clamp (voices[index].pan, -1.0F, 1.0F) + 1.0F) * 0.5F;
    }

    [[nodiscard]] std::optional<float> presetWavetablePosition (
        const std::size_t index) const noexcept
    {
        if (config.source != SourceType::WavetableAsset
            || index >= voices.size() || ! voices[index].active)
            return std::nullopt;
        return std::clamp (
            config.wavetablePosition + voices[index].sourceOffset,
            0.0F, 1.0F);
    }

    [[nodiscard]] std::optional<float> presetWavetableSymmetry (
        const std::size_t index) const noexcept
    {
        if (config.source != SourceType::WavetableAsset
            || index >= voices.size() || ! voices[index].active)
            return std::nullopt;
        return (std::clamp (voices[index].symmetry, -1.0F, 1.0F) + 1.0F) * 0.5F;
    }

    std::array<SourceVoiceFrame, mpeVoiceCount> renderPresetFrame (
        const SourceOutputModulation& modulation, bool hasRoutes,
        const std::array<VoiceModulationFrame, mpeVoiceCount>& noteValues,
        const std::array<
            const std::array<SourceVoiceFrame, mpeVoiceCount>*, 2>& fmSources) noexcept
    {
        std::array<SourceVoiceFrame, mpeVoiceCount> output {};
        if (noiseSegmentPending)
            beginNoiseSegment();
        for (std::size_t i = 0; i < voices.size(); ++i)
        {
            auto& voice = voices[i];
            voice.slideOriginPending = false;
            if (! voice.active)
                continue;
            (void) advancePortamento (voice);
            routeVoice = &voice;
            updateNoteModulation (voice, noteValues[i], modulation);
            if (envelopeLevelTicks && voice.levelTickCountdown == 0)
            {
                // Equator2 ramps an envelope-routed Source Level to the value at the end of the tick.
                auto ahead = noteValues[i];
                ahead.envelopes = ahead.envelopeTicks;
                const auto base = config.performance.normalizedLevel;
                routeVoice = nullptr;
                voice.levelTickOffset = ahead.active
                    ? std::clamp (routedValue (RuntimeModulationDestination::SourceLevel,
                                               0, 0, ahead, base), 0.0F, 1.0F) - base
                    : voice.normalizedLevelOffset;
                routeVoice = &voice;
            }
            float envelope2 = 0.0F;
            if (modulation.usesEnvelope2)
            {
                const auto level = std::clamp (modulation.envelope2.level
                    + modulation.strikeEnvelope2.offset (voice.strikeValue), 0.0F, 1.0F);
                envelope2 = level * voice.envelope2.next (modulation.envelope2, sampleRate,
                    ! voice.gate);
            }
            const auto continuousSourceOffset =
                config.sourceControl.offset (voice.strikeValue, envelope2);
            voice.sourceOffset += continuousSourceOffset;
            const auto envelope = advanceAmpEnvelope (voice);
            const auto level = static_cast<float> (envelope * ampEnvelopeLevel (voice));
            const auto values = noteValues[i];
            const auto ampRouted = [&] (
                RuntimeModulationDestination destination, std::size_t target,
                std::size_t parameter, float base, float current)
            {
                return ampRoutes[static_cast<std::size_t> (destination)]
                    ? routedValue (destination, target, parameter, values, base, 0.0F, level)
                    : current;
            };
            if (ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::SourceLevel)])
                voice.normalizedLevelOffset = std::clamp (
                    routedValue (RuntimeModulationDestination::SourceLevel, 0, 0, values,
                                 config.performance.normalizedLevel, 0.0F, level),
                    0.0F, 1.0F) - config.performance.normalizedLevel;
            voice.cutoffOffset = ampRouted (
                RuntimeModulationDestination::Filter1Cutoff, 0, 0,
                0.0F, voice.cutoffOffset);
            voice.sourceFilterOffset = ampRouted (
                RuntimeModulationDestination::SourceFilterCutoff, 0, 0,
                0.0F, voice.sourceFilterOffset);
            voice.sourceFilterResonance = ampRouted (
                RuntimeModulationDestination::SourceFilterResonance, 0, 0,
                0.0F, voice.sourceFilterResonance);
            voice.sourceFilterDrive = ampRouted (
                RuntimeModulationDestination::SourceFilterDrive, 0, 0,
                0.0F, voice.sourceFilterDrive);
            voice.sourceFilterCombDelay = ampRouted (
                RuntimeModulationDestination::SourceFilterCombDelay, 0, 0,
                0.0F, voice.sourceFilterCombDelay);
            voice.sourceFilterCombMix = ampRouted (
                RuntimeModulationDestination::SourceFilterCombMix, 0, 0,
                0.0F, voice.sourceFilterCombMix);
            voice.sourceFilterCombFeedback = ampRouted (
                RuntimeModulationDestination::SourceFilterCombFeedback, 0, 0,
                0.0F, voice.sourceFilterCombFeedback);
            voice.sourceFilterWaveshaperBias = ampRouted (
                RuntimeModulationDestination::SourceFilterWaveshaperBias, 0, 0,
                0.0F, voice.sourceFilterWaveshaperBias);
            voice.sourceFilterWaveshaperLevel = ampRouted (
                RuntimeModulationDestination::SourceFilterWaveshaperLevel, 0, 0,
                0.0F, voice.sourceFilterWaveshaperLevel);
            voice.sourceFilterToneHpf = ampRouted (
                RuntimeModulationDestination::SourceFilterToneHpf, 0, 0,
                0.0F, voice.sourceFilterToneHpf);
            voice.sourceFilterToneLpf = ampRouted (
                RuntimeModulationDestination::SourceFilterToneLpf, 0, 0,
                0.0F, voice.sourceFilterToneLpf);
            for (std::size_t filter = 0; filter < voice.filterOffsets.size(); ++filter)
                for (std::size_t control = 1; control < voice.filterOffsets[filter].size(); ++control)
                    voice.filterOffsets[filter][control] = ampRouted (
                        sharedFilterDestination (filter, control), filter, 0,
                        0.0F, voice.filterOffsets[filter][control]);
            voice.coarseValue = std::clamp (
                ampRouted (RuntimeModulationDestination::SourceCoarse,
                             0, 0, config.coarseValue, voice.coarseValue),
                -1.0F, 1.0F);
            voice.fineValue = std::clamp (
                ampRouted (RuntimeModulationDestination::SourceFine,
                             0, 0, config.fineValue, voice.fineValue),
                -1.0F, 1.0F);
            voice.pan = std::clamp (
                ampRouted (RuntimeModulationDestination::SourcePan,
                             0, 0, config.pan, voice.pan),
                -1.0F, 1.0F);
            if (config.source == SourceType::WavetableAsset)
            {
                if (movingUnison && (ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::WavetableSymmetry)]
                    || ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::WavetableUnison)]
                    || ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::WavetableDetune)]
                    || ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::WavetableStereoSpread)]))
                    updateWavetableModulation (voice, values, level);
                voice.fmAmounts = {{
                    std::clamp (
                        routedValue (RuntimeModulationDestination::SourceFmAmount1,
                                     0, 0, values, config.fmAmounts[0],
                                     0.0F, level),
                        0.0F, 1.0F),
                    std::clamp (
                        routedValue (RuntimeModulationDestination::SourceFmAmount2,
                                     0, 0, values, config.fmAmounts[1],
                                     0.0F, level),
                        0.0F, 1.0F)}};
                voice.wavetableDetune = std::clamp (
                    ampRouted (RuntimeModulationDestination::WavetableDetune,
                                 0, 0, config.wavetableDetune, voice.wavetableDetune),
                    0.0F, 1.0F);
                voice.wavetablePulseWidth = std::clamp (
                    ampRouted (RuntimeModulationDestination::WavetablePulseWidth,
                                 0, 0, config.wavetablePulseWidth, voice.wavetablePulseWidth),
                    0.0F, 1.0F);
                if (ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::WavetablePosition)])
                    voice.sourceOffset =
                        routedValue (RuntimeModulationDestination::WavetablePosition,
                                     0, 0, values, config.wavetablePosition, 0.0F, level)
                        - config.wavetablePosition + continuousSourceOffset;
            }
            else if (config.source == SourceType::Granular)
            {
                voice.granularRate = std::clamp (
                    ampRouted (RuntimeModulationDestination::GranularRate,
                                 0, 0, config.performance.normalizedRate, voice.granularRate),
                    0.0F, 1.0F);
                voice.granularSize = std::clamp (
                    ampRouted (RuntimeModulationDestination::GranularSize,
                                 0, 0, config.performance.normalizedSize, voice.granularSize),
                    0.0F, 1.0F);
                voice.granularPosition = std::clamp (
                    ampRouted (RuntimeModulationDestination::GranularPosition,
                                 0, 0, config.grainPosition, voice.granularPosition),
                    0.0F, 1.0F);
                voice.granularPitchRandom = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularPitchRandom,
                        0, 0, config.grainRandomDepth, voice.granularPitchRandom),
                    0.0F, 1.0F);
                voice.granularShape = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularShape,
                        0, 0, config.grainShape, voice.granularShape),
                    0.0F, 1.0F);
                voice.granularStartRandom = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularStartRandom,
                        0, 0, config.grainStartRandomDepth, voice.granularStartRandom),
                    0.0F, 1.0F);
                voice.granularStereoWidth = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularStereoWidth,
                        0, 0, config.grainWidth, voice.granularStereoWidth),
                    0.0F, 1.0F);
                voice.granularSamplerIndex = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularSamplerIndex,
                        0, 0, config.granularSamplerIndex, voice.granularSamplerIndex),
                    0.0F, 1.0F);
                voice.granularDirection = std::clamp (
                    ampRouted (
                        RuntimeModulationDestination::GranularDirection,
                        0, 0, 1.0F - config.grainReverseChance, voice.granularDirection),
                    0.0F, 1.0F);
                if (ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::GranularTilt)])
                    voice.sourceOffset =
                        routedValue (RuntimeModulationDestination::GranularTilt,
                                     0, 0, values, config.grainTilt, 0.0F, level)
                        - config.grainTilt + continuousSourceOffset;
            }
            else if (config.source == SourceType::Noise)
            {
                voice.noiseWidth = std::clamp (
                    routedValue (RuntimeModulationDestination::SourceNoiseWidth,
                                 0, 0, values, config.noiseWidth,
                                 0.0F, level),
                    0.0F, 1.0F);
                voice.noiseDensity = std::clamp (
                    routedValue (RuntimeModulationDestination::SourceNoiseDensity,
                                 0, 0, values, config.noiseDensity,
                                 0.0F, level),
                    0.0F, 1.0F);
            }
            updateVoicePitch (voice);
            for (std::size_t send = 0; send < voice.sourceSendValues.size(); ++send)
                if (ampRoutes[static_cast<std::size_t> (RuntimeModulationDestination::SourceSend)])
                    voice.sourceSendValues[send] = routedValue (
                        RuntimeModulationDestination::SourceSend, 0, send,
                        values, config.sourceSendValues[send], 0.0F, level)
                        - config.sourceSendValues[send];
            for (std::size_t filter = 0; filter < voice.filterSendValues.size(); ++filter)
                for (std::size_t send = 0; send < voice.filterSendValues[filter].size(); ++send)
                {
                    const auto destination = filter == 0 ? RuntimeModulationDestination::Filter1Send
                                                         : RuntimeModulationDestination::Filter2Send;
                    if (ampRoutes[static_cast<std::size_t> (destination)])
                        voice.filterSendValues[filter][send] = routedValue (
                            destination, filter, send, values, config.filterSendValues[filter][send], 0.0F, level)
                            - config.filterSendValues[filter][send];
                }
            // Without an Amp Envelope output route, the Amp Envelope and its Level do not change
            // the output gain. A current preset plays at full level. An Equator 1 voice is audible
            // until its Amp Envelope ends.
            const auto fullLevel = ! hasRoutes && ! config.legacyOutputEnvelope;
            const auto audible = fullLevel || envelope > 0.0 || voice.heldAfterEnvelope
                || (voice.attackPosition <= 0.0 && (voice.glideAttackHold > 0.0 || routedAttackHold (
                    static_cast<float> (voice.ampAttackSeconds), voice.routedAttack) > 0.0));
            // Under FM, the reference renders the carrier stack in mono, even with a silent modulator.
            std::optional<float> phaseModulation;
            for (std::size_t source = 0; source < fmSources.size(); ++source)
            {
                if (config.fmModulators[source] == 0 || voice.fmAmounts[source] <= 0.0F)
                    continue;
                phaseModulation = phaseModulation.value_or (0.0F);
                if (fmSources[source] == nullptr)
                    continue;
                const auto& input = (*fmSources[source])[i];
                if (input.serial == voice.serial)
                    *phaseModulation += voice.fmAmounts[source] * input.fmInput;
            }
            const auto frame = renderFilteredVoice (
                voice, audible, level, phaseModulation);
            // Equator2 plays a preset at unity velocity unless Strike routes to the Amp Envelope.
            // This includes Equator 1 Sampler and Noise sources. The reference also plays Noise at
            // unity velocity.
            const auto velocity = config.mpe.strikeAmpEnvelopeRouted
                    || voice.inPreset
                    || ((hasRoutes || fullLevel) && config.source == SourceType::Noise)
                ? 1.0F : voice.velocityGain;
            auto& out = output[i];
            out.serial = voice.serial;
            out.sourceRendered = !usesSampleRegions (config.source)
                || (voice.sample != nullptr && !voice.sampleEnded);
            out.note = voice.note;
            out.slide = voice.slideValue;
            out.cutoffOffsets[0] = routedValue (
                RuntimeModulationDestination::Filter1Cutoff, 0, 0, noteValues[i], 0.0F, 0.0F, level)
                + modulation.filter1Cutoff.offset (voice.strikeValue, envelope2)
                + modulation.slideCutoff.offset (out.slide);
            out.filterOffsets = voice.filterOffsets;
            out.cutoffOffsets[1] = routedValue (
                RuntimeModulationDestination::Filter2Cutoff, 1, 0, noteValues[i], 0.0F, 0.0F, level);
            out.left = voice.outputMuted ? 0.0F : frame.left;
            out.right = voice.outputMuted ? 0.0F : frame.right;
            const auto leftPan = sourcePanGain (-voice.pan);
            if (config.ringInput)
            {
                out.ringLeft = frame.left;
                out.ringRight = frame.right;
                out.left *= leftPan;
                out.right *= sourcePanGain (voice.pan);
            }
            // The reference reads FM from the first channel of the modulator before pan.
            out.fmInput = ! audible ? 0.0F : config.ringInput ? frame.left
                : leftPan > 0.0F ? frame.left / leftPan : 0.0F;
            // During the routed minimum attack, the reference output follows the square of a
            // linear ramp, and the FM input follows the ramp itself.
            const auto inputRamp = voice.envelopeStage == EnvelopeStage::Attack && usesRoutedMinimumAttack (voice)
                ? static_cast<float> (std::sqrt (std::max (0.0, envelope))) : 1.0F;
            out.fmInput *= inputRamp;
            for (std::size_t bus = 0; bus < out.outputGains.size(); ++bus)
            {
                auto gain = modulation.bases[bus];
                if (modulation.routed[bus])
                {
                    const auto routed = evaluateModulationRoute (
                        modulation.curves[bus], modulation.weights[bus], level);
                    gain = std::clamp (gain + routed, 0.0F, 1.0F);
                }
                if (voice.outputValues[bus] != 0.0F)
                {
                    const auto routedBase = modulation.routed[bus]
                        ? evaluateModulationRoute (
                            modulation.curves[bus], modulation.weights[bus], level)
                        : 0.0F;
                    gain = std::clamp (
                        mixerGain (modulation.normalizedBases[bus]
                            + voice.outputValues[bus]) + routedBase,
                        0.0F, 1.0F);
                }
                out.outputGains[bus] = velocity * gain;
            }
            out.ringModAmount = inputRamp * std::clamp (
                routedValue (
                    RuntimeModulationDestination::SourceRingModAmount,
                    0, 0, values, config.ringModAmount, 0.0F, level),
                0.0F, 1.0F);
            out.sourceSendOffsets = voice.sourceSendValues;
            out.filterSendOffsets = voice.filterSendValues;
        }
        advanceFrame();
        return output;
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
            voice.mpe,
            voice.tuningCents
        };
        return true;
    }

    // Audio thread. A held voice keeps its phase, envelope, and filter state
    // when the source type and the sample region stay the same. Another held
    // note starts again in the same slot with the new settings. A note in its
    // release does not start again.
    void adoptPresetVoices (const Impl* same, const std::array<const Impl*, 6>& peers) noexcept
    {
        if (same != nullptr && same->sampleRate != sampleRate)
            return;
        // A second load primes unused slots only after the first load processed audio.
        if (configuredBuiltInSine && same != nullptr && same->configuredBuiltInSine)
        {
            sineWarmupPending = same->sineWarmupPending;
            if (same->sineProcessed)
                sineWarmupPending.fill (false);
            sineWarmup = same->sineWarmup;
        }
        for (const auto* peer : peers)
            if (peer != nullptr)
                nextVoiceSerial = std::max (nextVoiceSerial, peer->nextVoiceSerial);
        const Impl* slidePeer = same;
        if (slidePeer == nullptr)
        {
            const auto peer = std::find_if (
                peers.begin(), peers.end(),
                [this] (const Impl* peer)
                {
                    return peer != nullptr && peer->sampleRate == sampleRate;
                });
            if (peer != peers.end())
                slidePeer = *peer;
        }
        if (slidePeer != nullptr)
        {
            channelSlide = slidePeer->channelSlide;
            channelGlide = slidePeer->channelGlide;
            channelGlobalBend = slidePeer->channelGlobalBend;
            channelPress = slidePeer->channelPress;
        }
        for (std::size_t slot = 0; slot < voices.size(); ++slot)
        {
            const Voice* held = same != nullptr && same->voices[slot].active ? &same->voices[slot] : nullptr;
            const bool continues = held != nullptr && canContinue (*same, *held);
            for (std::size_t peer = 0; held == nullptr && peer < peers.size(); ++peer)
                if (peers[peer] != nullptr && peers[peer]->sampleRate == sampleRate
                    && peers[peer]->voices[slot].active)
                    held = &peers[peer]->voices[slot];
            if (held == nullptr)
                continue;
            auto& voice = voices[slot];
            if (continues)
            {
                voice = *held;
                grainGenerators[slot] = same->grainGenerators[slot];
                voice.pitchValid = false;
                if (voice.sample != nullptr)
                    voice.sample = &regions[static_cast<std::size_t> (voice.sample - same->regions.data())];
                for (std::size_t i = 0; i < voice.layerCount; ++i)
                    voice.layers[i].sample = &regions[static_cast<std::size_t> (
                        voice.layers[i].sample - same->regions.data())];
                if (filters)
                {
                    auto& filter = *(*filters)[slot];
                    if (same->filters)
                        filter.continueFrom (*(*same->filters)[slot], voice.note);
                    else
                        filter.startNote (voice.note);
                }
                updateVoiceTiming (voice);
                continue;
            }
            if (! held->gate || held->envelopeStage == EnvelopeStage::Release
                || held->envelopeStage == EnvelopeStage::Pluck)
                continue;
            const auto velocity = static_cast<int> (std::lround (held->velocity * 127.0F));
            const PreparedRegion* sample = nullptr;
            if (! matchRegion (held->note, velocity, held->inPreset, sample))
                continue;
            startVoice (voice, held->serial, held->channel, held->note, velocity, held->local,
                        held->inPreset, held->routedEnvelope, held->routedAttack, sample,
                        held->tuningCents);
            voice.strikeInput = held->strikeInput;
            voice.envelope2 = held->envelope2;
            voice.mpe = held->mpe;
            voice.slideOrigin = held->slideOrigin;
            voice.slideOriginPending = held->slideOriginPending;
            voice.slideValue = transferCurveValue (config.mpe.curves.slide[0], voice.mpe.slide);
            updateVoicePitch (voice);
        }
    }

private:
    bool canContinue (const Impl& previous, const Voice& voice) const noexcept
    {
        if (previous.config.source != config.source)
            return false;
        if (voice.sample == nullptr)
            return true;
        const auto index = static_cast<std::size_t> (voice.sample - previous.regions.data());
        if (index >= previous.regions.size() || index >= regions.size())
            return false;
        const auto& before = previous.regions[index];
        const auto& after = regions[index];
        return before.left == after.left && before.right == after.right
            && before.start == after.start && before.end == after.end;
    }

    struct CyclePair
    {
        const float* first = nullptr;
        const float* next = nullptr;
        float blend = 0.0F;
    };

    CyclePair selectCycles (const float* data, std::size_t stride, float value) const noexcept
    {
        const auto last = config.wavetable->waveformCount() - 1;
        auto position = value * static_cast<double> (last);
        if (! config.wavetableMorph)
            position = std::round (position);
        const auto index = static_cast<std::size_t> (position);
        return {data + index * stride, data + std::min (index + 1, last) * stride,
                static_cast<float> (position - static_cast<double> (index))};
    }

    float pulseHighTime (float width) const noexcept
    {
        // Equator 1 reserves 0.5% of the cycle for each plateau.
        return legacyPulse ? 0.005F + 0.99F * width : width;
    }

    void prepareWavetable (const DecodedWavetable* table)
    {
        cycles = {};
        wavetableBands.clear();
        pulseCycle.clear();
        legacyPulse = table != nullptr && config.wavetablePulse && table->id == "0";
        if (table == nullptr || table->waveformCount() == 0)
            return;
        cycleLength = table->cycleLength;
        movingUnison = false;
        for (std::size_t i = 0; i < config.noteModulationRouteCount; ++i)
        {
            const auto& route = config.noteModulationRoutes[i];
            if (route.target == config.noteModulationTarget
                && route.destination >= RuntimeModulationDestination::WavetableSymmetry
                && route.destination <= RuntimeModulationDestination::WavetableStereoSpread)
                movingUnison = true;
        }
        movingPosition = config.sourceControl.strike.weight != 0.0F
            || config.sourceControl.envelope2.weight != 0.0F
            || std::any_of (
                config.noteModulationRoutes,
                config.noteModulationRoutes == nullptr
                    ? config.noteModulationRoutes
                    : config.noteModulationRoutes
                        + config.noteModulationRouteCount,
                [] (const RuntimeModulationRoute& route)
                {
                    return route.destination
                        == RuntimeModulationDestination::WavetablePosition;
                });
        const bool pulse = table->id == "pulse" || legacyPulse;
        if (pulse)
        {
            const auto width = pulseHighTime (config.wavetablePulseWidth);
            const auto height = std::abs (table->samples.front());
            const auto offset = height * (2.0F * width - 1.0F);
            pulseCycle.resize (cycleLength);
            for (std::size_t index = 0; index < cycleLength; ++index)
                pulseCycle[index] =
                    static_cast<double> (index) / static_cast<double> (cycleLength)
                        < width
                    ? height - offset : -height - offset;
            std::reverse (pulseCycle.begin(), pulseCycle.end());
        }
        cycles = selectCycles (
            pulse ? pulseCycle.data() : table->samples.data(),
            cycleLength, config.wavetablePosition);
        if (cycleLength != storedCycleSize)
            return;

        // A moving position needs the pitch bands of each cycle before the callback starts.
        const auto count = movingPosition ? table->waveformCount() : 1;
        wavetableBands.resize (count * bandStride);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto* cycle =
                (pulse ? pulseCycle.data() : table->samples.data()) + i * cycleLength;
            prepareBands (wavetableBands.data() + i * bandStride,
                          movingPosition ? CyclePair {cycle, cycle, 0.0F} : cycles);
        }
        cycles = {wavetableBands.data(), nullptr, 0.0F};
    }

    static void prepareBands (float* bands, CyclePair pair)
    {
        // Equator2 keeps the DC of each cycle in every pitch band.
        for (std::size_t i = 0; i < storedCycleSize; ++i)
            bands[i] = interpolate (pair.first[i], pair.next[i], pair.blend);

        std::vector<std::complex<double>> spectrum (bands, bands + storedCycleSize);
        transformCycle (spectrum, false);
        std::vector<std::complex<double>> filtered (spectrum.size());
        for (std::size_t band = 0; band < wavetableBandSteps.size(); ++band)
        {
            const auto lastHarmonic = static_cast<std::ptrdiff_t> (
                wavetableHarmonicLimit / wavetableBandSteps[band]);
            filtered = spectrum;
            std::fill (filtered.begin() + lastHarmonic + 1, filtered.end() - lastHarmonic, 0.0);
            transformCycle (filtered, true);
            for (std::size_t i = 0; i < storedCycleSize; ++i)
                bands[(band + 1) * storedCycleSize + i] =
                    static_cast<float> (filtered[i].real() / storedCycleSize);
        }
    }

    void updatePreparedState (const bool updateVoices = false)
    {
        // Two speed stages fit the onset of the 1.25 s Mono Legato glide in #692.
        portamentoDriveRate = -std::expm1 (-1.0 / (sampleRate * 0.01545));
        portamentoSpeedRate = -std::expm1 (-1.0 / (sampleRate * 0.00475));
        normalizedLevel = config.performance.normalizedLevel;
        pinkGridFrames = std::max<std::size_t> (1, static_cast<std::size_t> (
            std::lround (sampleRate * pinkGridSeconds)));
        const auto pitch = std::exp2 (static_cast<double> (config.pitchSemitones) / 12.0);
        for (int note = 0; note < 128; ++note)
            phaseSteps[static_cast<std::size_t> (note)] =
                noteFrequencies[static_cast<std::size_t> (note)] * pitch / sampleRate;

        const auto rate = config.grainBpmSync
            ? granularRateHz (config.performance.normalizedRate, currentTempoBpm, true)
            : config.grainRateHz;
        const auto seconds = config.grainBpmSync
            ? grainSpanSeconds (config.performance.normalizedSize, rate)
            : config.grainSizeSeconds;
        updateGrains (static_cast<float> (rate), static_cast<float> (seconds));
        updateLevel (config.level);

        if (updateVoices)
        {
            for (auto& voice : voices)
                updateVoiceTiming (voice);
        }
    }

    static void tuneOscillators (Voice& voice, int oscillatorCount, float detune, float spread) noexcept
    {
        if (voice.unison == oscillatorCount && voice.detune == detune && voice.spread == spread)
            return;
        voice.unison = oscillatorCount;
        voice.detune = detune;
        voice.spread = spread;
        for (int i = 0; i < oscillatorCount; ++i)
        {
            const auto offset = oscillatorCount == 1 ? 0.0F
                : 2.0F * static_cast<float> (i) / static_cast<float> (oscillatorCount - 1) - 1.0F;
            // From left to right: root, up one step, down one, up two, down two.
            const auto ratio = 1.0 + ((i + 1) / 2) * 0.05 * detune;
            const auto angle = static_cast<float> ((1.0 + offset * spread) * (pi / 4.0));
            // A stereo stack pans each oscillator, then the reference raises the stack by sqrt(2).
            voice.oscillators[static_cast<std::size_t> (i)] = {
                i % 2 == 0 ? 1.0 / ratio : ratio,
                singleWavetableGain * panCosine (angle) / inverseSqrt2,
                singleWavetableGain
                    * panCosine (static_cast<float> (pi / 2.0) - angle) / inverseSqrt2
            };
        }
    }

    void updateGrains (float rate, float seconds) noexcept
    {
        grainRate = std::min (sampleRate, static_cast<double> (rate));
        grainSpan = std::max (2.0, std::round (seconds * sampleRate) - 1.0);
        grainGain = 1.0F / std::clamp (0.5F * rate * seconds, 1.0F, static_cast<float> (grainsPerVoice));
    }

    static double granularRateHz (
        const double normalizedRate, const double tempoBpm, const bool sync) noexcept
    {
        if (! sync)
            return 1.0 + 99.0 * std::clamp (normalizedRate, 0.0, 1.0);
        return tempoBpm / (60.0 * granularSyncBeats (normalizedRate));
    }

    static double grainSpanSeconds (
        const double normalizedSize, const double rate) noexcept
    {
        const auto intervals = 0.1 + 15.9 * std::clamp (normalizedSize, 0.0, 1.0);
        return rate > 0.0 ? intervals / rate : 0.0;
    }

    void updateLevel (float gain) noexcept
    {
        const float level = gain
            * (config.source == SourceType::Sampler && config.normalizeSample
                ? 3.9810717F : 1.0F);
        leftBaseGain = config.ringInput ? level : level * sourcePanGain (-config.pan);
        rightBaseGain = config.ringInput ? level : level * sourcePanGain (config.pan);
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
        pitchBend += channelGlobalBend[static_cast<std::size_t> (voice.channel - 1)] * globalBendRange;
        pitchBend += voice.portamentoOffsetSemitones;
        // Equator2 adds Fine routes as 99 cents per unit on top of the cubic stored Fine.
        const auto fineCents = 99.0 * (static_cast<double> (voice.fineValue)
            - static_cast<double> (config.fineValue));
        const auto coarse = 48.0 * static_cast<double> (voice.coarseValue)
            - static_cast<double> (std::round (
                48.0 * static_cast<double> (config.coarseValue)));
        const auto key = coarse + 0.01 * fineCents;
        const auto note = config.pitchKeytracking ? voice.note : middleC;
        if (voice.pitchValid && voice.pitchKey == key
            && voice.pitchBend == pitchBend && voice.pitchNote == note)
            return;
        voice.pitchKey = key;
        voice.pitchBend = pitchBend;
        voice.pitchNote = note;
        voice.pitchValid = true;
        const auto pitch = referencePitchRatio (
            static_cast<double> (config.pitchSemitones) + key + pitchBend);
        voice.phaseStep =
            noteFrequencies[static_cast<std::size_t> (note)] * pitch / sampleRate;
        if (config.pitchKeytracking && voice.tuningCents)
            voice.phaseStep *= std::exp2 (
                static_cast<double> (voice.tuningCents) / 1200.0);
        if (! wavetableBands.empty())
        {
            for (int i = 0; i < voice.unison; ++i)
            {
                const auto index = static_cast<std::size_t> (i);
                voice.wavetableReads[index] = selectWavetableBand (
                    voice.phaseStep * voice.oscillators[index].pitchRatio);
            }
        }
        if (voice.sample != nullptr)
        {
            const auto keyOffset = config.source == SourceType::Sampler || config.pitchKeytracking
                ? note - granularRoot (*voice.sample) : 0;
            const auto semitones = keyOffset + static_cast<double> (config.pitchSemitones)
                + key
                + voice.sample->pitchSemitones + pitchBend;
            voice.sampleStep = (voice.sample->sampleRate / sampleRate) * std::exp2 (semitones / 12.0);
            if (config.pitchKeytracking && voice.tuningCents)
                voice.sampleStep *= std::exp2 (
                    static_cast<double> (voice.tuningCents) / 1200.0);
            for (std::size_t i = 0; i < voice.layerCount; ++i)
            {
                auto& layer = voice.layers[i];
                const auto layerKey = note - layer.sample->rootNote;
                const auto layerSemitones = layerKey + static_cast<double> (config.pitchSemitones)
                    + key + layer.sample->pitchSemitones + pitchBend;
                layer.step = (layer.sample->sampleRate / sampleRate) * std::exp2 (layerSemitones / 12.0);
                if (config.pitchKeytracking && voice.tuningCents)
                    layer.step *= std::exp2 (static_cast<double> (voice.tuningCents) / 1200.0);
            }
        }
    }

    [[nodiscard]] bool advancePortamento (Voice& voice) const noexcept
    {
        if (voice.portamentoOffsetSemitones == 0.0)
            return false;
        // Ease the speed, not the pitch. The glide keeps its steady rate up to the target.
        voice.portamentoDrive += portamentoDriveRate * (1.0 - voice.portamentoDrive);
        voice.portamentoSpeed += portamentoSpeedRate * (voice.portamentoDrive - voice.portamentoSpeed);
        const auto step = voice.portamentoStep * voice.portamentoSpeed;
        voice.portamentoOffsetSemitones = std::abs (step) >= std::abs (voice.portamentoOffsetSemitones)
            ? 0.0 : voice.portamentoOffsetSemitones - step;
        return true;
    }

    bool usesRoutedMinimumAttack (const Voice& voice) const noexcept
    {
        return voice.routedEnvelope && voice.ampAttackSeconds > 0.0
            && voice.ampAttackSeconds < routedMinimumAttackSeconds;
    }

    // Equator2 plays the first attack step 109 frames after note-on at 48 kHz.
    double attackHoldStart (float seconds, bool routed) const noexcept
    {
        const auto hold = routedAttackHold (seconds, routed) * sampleRate;
        return hold > 0.0 ? 1.0 - hold : 0.0;
    }

    double attackDuration (const Voice& voice) const noexcept
    {
        if (config.envelopeSync && voice.ampAttackSeconds <= 0.0)
            return 1.0;
        if (usesRoutedMinimumAttack (voice))
            return configuredBuiltInSine ? 2.0 * routedEnvelopeStep : routedMinimumAttackSeconds * sampleRate;
        // Equator2 plays an unsynced routed Attack of one tick or more for a whole number of ticks.
        // ADADR keeps the full Attack time.
        const auto samples = voice.ampAttackSeconds * sampleRate;
        return voice.routedEnvelope && ! config.envelopeSync && samples >= routedEnvelopeStep
            && voice.envelopeRepeat != EnvelopeRepeat::AdAdr
            ? std::floor (samples / routedEnvelopeStep) * routedEnvelopeStep : samples;
    }

    double attackLevel (const Voice& voice) const noexcept
    {
        const auto level = voice.attackSamples > 0.0
            ? std::max (0.0, voice.attackPosition) / voice.attackSamples : 1.0;
        const auto minimum = usesRoutedMinimumAttack (voice);
        const auto first = configuredBuiltInSine && minimum
            ? std::max (0.0, voice.attackPosition + 1.0) / routedEnvelopeStep : level;
        const auto input = minimum ? first * first : level;
        const auto progress = config.attackCurve.progress (
            std::clamp (input, 0.0, 1.0));
        const auto gain = voice.attackStartEnvelope + (1.0 - voice.attackStartEnvelope) * progress;
        if (configuredBuiltInSine && voice.routedAttack && ! minimum && voice.attackPosition < routedEnvelopeStep)
            return gain * std::max (0.0, voice.attackPosition) / routedEnvelopeStep;
        return gain;
    }

    // In ADADR, Equator2 ignores Sustain. Each Decay falls to zero before the next Attack.
    static double decayEnd (const Voice& voice) noexcept
    {
        return voice.envelopeRepeat == EnvelopeRepeat::AdAdr ? 0.0 : voice.sustainLevel;
    }

    double decayLevel (const Voice& voice) const noexcept
    {
        const auto progress = voice.decayPosition / voice.decaySamples;
        return 1.0 + (decayEnd (voice) - 1.0)
            * config.decayCurve.progress (progress);
    }

    double releaseLevel (const Voice& voice) const noexcept
    {
        const auto progress = std::max (0.0, voice.releasePosition) / voice.releaseSamples;
        return voice.releaseStartEnvelope * (1.0 - config.releaseCurve.progress (progress));
    }

    double pluckLevel (const Voice& voice) const noexcept
    {
        const auto progress = std::clamp (
            voice.pluckSamples > 0.0
                ? voice.pluckPosition / voice.pluckSamples
                : 1.0,
            0.0, 1.0);
        const auto rising = progress <= 0.5;
        const auto fraction = rising ? 2.0 * progress : 2.0 * progress - 1.0;
        const auto peak = voice.pluckStartEnvelope
            + (1.0 - voice.pluckStartEnvelope) * voice.ampPluckLevel;
        const auto end = rising ? peak : voice.pluckStartEnvelope;
        const auto start = rising ? voice.pluckStartEnvelope : peak;
        return start + (end - start) * fraction;
    }

    double releaseDuration (const Voice& voice) const noexcept
    {
        const auto samples = voice.ampReleaseSeconds * sampleRate;
        if (config.envelopeSync && samples <= 0.0)
            return 1.0;
        if (! voice.routedEnvelope)
            return samples;
        return samples < routedEnvelopeStep ? samples
            : std::floor (samples / routedEnvelopeStep) * routedEnvelopeStep;
    }

    // Equator2 ramps a routed Decay that is shorter than one tick over one whole tick. A longer
    // unsynced routed Decay lasts a whole number of ticks, except in ADADR.
    double decayDuration (const Voice& voice, double seconds) const noexcept
    {
        const auto samples = seconds * sampleRate;
        if (config.envelopeSync && samples <= 0.0)
            return 1.0;
        if (! voice.routedEnvelope || samples <= 0.0)
            return samples;
        if (config.envelopeSync || voice.envelopeRepeat == EnvelopeRepeat::AdAdr)
            return std::max (samples, routedEnvelopeStep);
        return samples < routedEnvelopeStep ? routedEnvelopeStep
            : std::floor (samples / routedEnvelopeStep) * routedEnvelopeStep;
    }

    double pluckDuration (const Voice& voice) const noexcept
    {
        const auto samples = std::max (1.0, voice.ampPluckWidthSeconds * sampleRate);
        if (! voice.routedEnvelope || samples < routedEnvelopeStep)
            return samples;
        return std::floor (samples / routedEnvelopeStep) * routedEnvelopeStep;
    }

    void updateVoiceTiming (Voice& voice) const noexcept
    {
        if (! voice.active)
            return;

        voice.strikeValue = transferCurveValue (config.mpe.curves.strike[0], voice.strikeInput);
        voice.slideValue = transferCurveValue (config.mpe.curves.slide[0], voice.mpe.slide);
        if (config.source == SourceType::WavetableAsset)
        {
            voice.symmetry = config.wavetableSymmetry;
            voice.wavetablePulseWidth = config.wavetablePulseWidth;
            tuneOscillators (voice, config.wavetableUnison, config.wavetableDetune, config.wavetableStereoSpread);
        }
        updateVoicePitch (voice);
        if (voice.envelopeStage == EnvelopeStage::Pluck)
        {
            const double progress =
                voice.pluckSamples > 0.0
                    ? voice.pluckPosition / voice.pluckSamples
                    : 1.0;
            if (! config.ampPluckWidthRouted)
                voice.ampPluckWidthSeconds = config.pluckWidthSeconds;
            voice.pluckSamples = pluckDuration (voice);
            voice.pluckPosition = std::clamp (progress, 0.0, 1.0) * voice.pluckSamples;
            if (! voice.routedEnvelope)
                voice.envelope = pluckLevel (voice);
            return;
        }
        if (voice.envelopeStage == EnvelopeStage::Release)
        {
            const double progress =
                voice.releaseSamples > 0.0
                    ? voice.releasePosition / voice.releaseSamples
                    : 1.0;
            voice.releaseSamples = releaseDuration (voice);
            if (voice.releaseSamples <= 0.0)
            {
                endEnvelope (voice);
                return;
            }
            if (voice.releasePosition >= 0.0)
                voice.releasePosition = std::clamp (progress, 0.0, 1.0) * voice.releaseSamples;
            voice.envelope = releaseLevel (voice);
            return;
        }

        if (voice.envelopeStage == EnvelopeStage::Attack)
        {
            const auto hold = routedAttackHold (
                static_cast<float> (voice.ampAttackSeconds), voice.routedAttack);
            const double progress =
                voice.attackSamples > 0.0
                    ? voice.attackPosition / voice.attackSamples
                    : 1.0;
            voice.attackSamples = attackDuration (voice);
            if (voice.attackPosition >= 0.0 || (hold == 0.0 && voice.glideAttackHold == 0.0))
                voice.attackPosition = std::clamp (progress, 0.0, 1.0) * voice.attackSamples;
            voice.envelope = attackLevel (voice);
            return;
        }
        if (voice.envelopeStage == EnvelopeStage::Decay)
        {
            const double progress =
                voice.decaySamples > 0.0
                    ? voice.decayPosition / voice.decaySamples
                    : 1.0;
            voice.decaySamples = decayDuration (voice, voice.ampDecaySeconds);
            voice.decayPosition = std::clamp (progress, 0.0, 1.0) * voice.decaySamples;
            if (! config.ampSustainRouted)
                voice.sustainLevel = config.sustainLevel;
            voice.envelope = voice.decaySamples > 0.0
                ? decayLevel (voice)
                : decayEnd (voice);
        }
        else
            voice.envelope = voice.sustainLevel;
    }

    void processEvent (const MidiEvent& event, bool inPreset = false,
                       bool routedEnvelope = false, bool routedAttack = false) noexcept
    {
        invalidateRoutes();
        if (event.type == MidiEvent::Type::MidiOverflow)
        {
            for (auto& voice : voices)
                if (voice.active && voice.local == event.local)
                    voice = {};
            return;
        }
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
                    event.channel, event.note, event.velocity, event.local, event.performanceSerial);
            return;
        case MidiEvent::Type::NoteOn:
        {
            if (event.note < 0 || event.note > 127
                || event.velocity < 0 || event.velocity > 127)
                return;
            if (event.velocity == 0)
            {
                noteOff (
                    event.channel, event.note, event.velocity, event.local, event.performanceSerial);
                return;
            }
            if (event.legato && event.presetVoice >= 0
                && static_cast<std::size_t> (event.presetVoice) < voices.size()
                && voices[static_cast<std::size_t> (event.presetVoice)].active)
            {
                moveVoice (voices[static_cast<std::size_t> (event.presetVoice)], event);
                return;
            }
            const auto transfersVoice = event.monoTransfer && event.presetVoice >= 0
                && static_cast<std::size_t> (event.presetVoice) < voices.size()
                && voices[static_cast<std::size_t> (event.presetVoice)].active;
            const auto currentPitch = transfersVoice
                ? static_cast<double> (voices[static_cast<std::size_t> (event.presetVoice)].note)
                    + voices[static_cast<std::size_t> (event.presetVoice)].portamentoOffsetSemitones
                : 0.0;
            noteOn (
                event.channel, event.note, event.velocity, event.local, inPreset,
                routedEnvelope, routedAttack, event.presetVoice, event.presetSerial,
                event.tuningCents);
            if (transfersVoice)
            {
                auto& voice = voices[static_cast<std::size_t> (event.presetVoice)];
                if (voice.active && voice.channel == event.channel && voice.note == event.note)
                    beginPortamento (voice, currentPitch, event.monoFadeFrames);
            }
            return;
        }
        case MidiEvent::Type::PitchBend:
            if (event.value >= 0 && event.value <= 16383)
                pitchBend (event.channel, event.value, event.performanceSerial, event.globalBend);
            return;
        case MidiEvent::Type::ControlChange:
            if (event.controller == 74 && event.value >= 0 && event.value <= 127)
                slide (event.channel, event.value, event.performanceSerial);
            return;
        case MidiEvent::Type::ChannelPressure:
            if (event.value >= 0 && event.value <= 127)
                pressure (event.channel, event.value, event.performanceSerial);
            return;
        case MidiEvent::Type::AllNotesOff:
            if (event.performanceSerial != 0)
            {
                for (auto& voice : voices)
                    if (voice.active && voice.serial == event.performanceSerial)
                        releaseVoice (voice, std::clamp (event.velocity, 0, 127));
                return;
            }
            noteOffChannel (event.channel, event.velocity);
            return;
        case MidiEvent::Type::AllSoundOff:
            if (event.performanceSerial != 0)
            {
                for (auto& voice : voices)
                    if (voice.active && voice.serial == event.performanceSerial)
                        voice = {};
                return;
            }
            allSoundOffChannel (event.channel);
            return;
        case MidiEvent::Type::Reset:
        case MidiEvent::Type::MidiOverflow:
            return;
        }
    }

    void moveVoice (Voice& voice, const MidiEvent& event) noexcept
    {
        const auto currentPitch =
            static_cast<double> (voice.note) + voice.portamentoOffsetSemitones;
        voice.channel = event.channel;
        voice.note = event.note;
        voice.local = event.local;
        voice.tuningCents = event.tuningCents;
        voice.gate = true;
        if (filters)
            (*filters)[static_cast<std::size_t> (&voice - voices.data())]->moveNote (event.note);
        beginPortamento (voice, currentPitch);
    }

    void beginPortamento (Voice& voice, const double currentPitch, std::uint16_t faded = 0) noexcept
    {
        const auto durationSeconds = config.portamentoSync
            ? portamentoSyncSeconds (config.portamentoDuration, currentTempoBpm)
            : 10.0 * config.portamentoDuration * config.portamentoDuration
                * config.portamentoDuration;
        const auto frames = static_cast<std::uint64_t> (std::llround (
            std::clamp (durationSeconds, 0.0, 60.0) * sampleRate));
        if (faded != 0 && voice.routedAttack && currentPitch != voice.note && durationSeconds > 0.0)
        {
            // A glide holds the gain, not the oscillator. The measured onset includes the old voice fade.
            const auto segment = std::round (64.0 * sampleRate / defaultSampleRate);
            voice.glideAttackHold = (frames <= segment ? segment : 2.0 * segment) - faded;
        }
        voice.portamentoOffsetSemitones = frames > 0
            ? currentPitch - static_cast<double> (voice.note) : 0.0;
        voice.portamentoStep = frames > 0
            ? voice.portamentoOffsetSemitones / static_cast<double> (frames) : 0.0;
        voice.portamentoDrive = 0.0;
        voice.portamentoSpeed = 0.0;
        updateVoicePitch (voice);
    }

    void allSoundOffChannel (const int channel) noexcept
    {
        for (auto& voice : voices)
            if (voice.active && voice.channel == channel)
                voice = {};
        channelSlide[static_cast<std::size_t> (channel - 1)] =
            detail::defaultMpeSlide;
    }

    void noteOffChannel (const int channel, const int velocity) noexcept
    {
        for (auto& voice : voices)
            if (voice.active && voice.gate && voice.channel == channel)
                releaseVoice (voice, std::clamp (velocity, 0, 127));
        resetSlideChannelIfIdle (channel);
    }

    void noteOn (
        const int channel,
        const int note,
        const int velocity,
        const bool local, const bool inPreset, const bool routedEnvelope,
        const bool routedAttack, const std::int8_t presetVoice,
        const std::uint64_t presetSerial, const int tuningCents) noexcept
    {
        const PreparedRegion* sample = nullptr;
        if (! matchRegion (note, velocity, inPreset, sample))
            return;

        Voice* selected = presetVoice >= 0
            && static_cast<std::size_t> (presetVoice) < voices.size()
                ? &voices[static_cast<std::size_t> (presetVoice)] : nullptr;
        for (auto& voice : voices)
        {
            if (selected != nullptr)
                break;
            if (voice.active
                && voice.gate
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

        const auto serial = presetSerial != 0 ? presetSerial : ++nextVoiceSerial;
        nextVoiceSerial = std::max (nextVoiceSerial, serial);
        startVoice (*selected, serial, channel, note, velocity, local, inPreset,
                    routedEnvelope, routedAttack, sample, tuningCents);
    }

    bool matchRegion (const int note, const int velocity, const bool inPreset,
                      const PreparedRegion*& sample) const noexcept
    {
        sample = nullptr;
        if (! usesSampleRegions (config.source))
            return true;
        if (config.source == SourceType::Granular && config.grainUseIndex && ! regions.empty())
        {
            const auto last = static_cast<double> (regions.size() - 1);
            sample = &regions[static_cast<std::size_t> (std::round (config.grainSamplerIndex * last))];
            return true;
        }
        const auto match = std::find_if (regions.begin(), regions.end(),
            [note, velocity] (const PreparedRegion& region)
            {
                return note >= region.lowNote && note <= region.highNote
                       && velocity >= region.lowVelocity && velocity <= region.highVelocity;
            });
        if (match != regions.end())
            sample = &*match;
        return match != regions.end() || inPreset;
    }

    void startVoice (
        Voice& voice, const std::uint64_t serial, const int channel, const int note,
        const int velocity, const bool local, const bool inPreset, const bool routedEnvelope,
        const bool routedAttack, const PreparedRegion* sample,
        const int tuningCents = 0) noexcept
    {
        auto* selected = &voice;
        *selected = {};
        if (filters)
            (*filters)[static_cast<std::size_t> (selected - voices.data())]->startNote (note);
        selected->active = true;
        selected->gate = true;
        selected->envelopeRepeat = config.envelopeRepeat;
        selected->fineValue = config.fineValue;
        selected->pan = config.pan;
        selected->note = note;
        selected->channel = channel;
        selected->local = local;
        selected->tuningCents = tuningCents;
        selected->velocity = static_cast<float> (velocity) / 127.0F;
        selected->velocityGain =
            config.source == SourceType::Sine
            || config.source == SourceType::WavetableAsset
                ? 1.0F : selected->velocity;
        // Preserve the MIDI midpoint when expanding to the Strike curve's 14-bit range.
        const auto strike = velocity == 127 ? 16383 : 128 * velocity + 2 * std::max (0, velocity - 64);
        selected->strikeInput = static_cast<float> (strike) / 16383.0F;
        selected->strikeValue = transferCurveValue (config.mpe.curves.strike[0], selected->strikeInput);
        selected->coarseValue = config.coarseValue;
        selected->wavetablePulseWidth = config.wavetablePulseWidth;
        selected->wavetableDetune = config.wavetableDetune;
        selected->granularRate = config.performance.normalizedRate;
        selected->granularSize = config.performance.normalizedSize;
        selected->granularPosition = config.grainPosition;
        selected->granularPitchRandom = config.grainRandomDepth;
        selected->granularScanRate = config.grainScanRate;
        selected->granularShape = config.grainShape;
        selected->granularStartRandom = config.grainStartRandomDepth;
        selected->granularStereoWidth = config.grainWidth;
        selected->granularSamplerIndex = config.granularSamplerIndex;
        selected->granularDirection = 1.0F - config.grainReverseChance;
        selected->mpe.strike = selected->velocity;
        selected->mpe.glide =
            channelGlide[static_cast<std::size_t> (channel - 1)];
        selected->slideOrigin = channelSlide[static_cast<std::size_t> (channel - 1)];
        selected->slideOriginPending = true;
        selected->mpe.slide = detail::mpeSlidePosition (
            config.mpeSlideRelative, selected->slideOrigin, selected->slideOrigin);
        selected->slideValue = transferCurveValue (config.mpe.curves.slide[0], selected->mpe.slide);
        selected->mpe.press =
            channelPress[static_cast<std::size_t> (channel - 1)];
        selected->sample = sample;
        if (config.source == SourceType::Sampler && sample != nullptr)
            for (const auto& region : regions)
            {
                if (selected->layerCount == selected->layers.size())
                    break;
                // A region at another sequence position is a round-robin alternative, not a layer.
                if (&region != sample && region.sequencePosition == sample->sequencePosition
                    && note >= region.lowNote && note <= region.highNote
                    && velocity >= region.lowVelocity && velocity <= region.highVelocity)
                    selected->layers[selected->layerCount++].sample = &region;
            }
        selected->inPreset = inPreset;
        selected->routedAttack = routedAttack;
        if (config.source == SourceType::WavetableAsset)
        {
            voice.symmetry = config.wavetableSymmetry;
            tuneOscillators (voice, config.wavetableUnison, config.wavetableDetune, config.wavetableStereoSpread);
        }
        updateVoicePitch (*selected);
        if (config.source == SourceType::Sampler && sample != nullptr)
        {
            selected->samplePosition = static_cast<double> (sample->start)
                + config.sampleStartOffset * static_cast<double> (sample->end - sample->start - 1);
            selected->looping = selected->samplePosition < static_cast<double> (sample->loopEnd);
            for (std::size_t i = 0; i < selected->layerCount; ++i)
            {
                auto& layer = selected->layers[i];
                layer.position = static_cast<double> (layer.sample->start)
                    + config.sampleStartOffset
                        * static_cast<double> (layer.sample->end - layer.sample->start - 1);
                layer.looping = layer.position < static_cast<double> (layer.sample->loopEnd);
            }
        }
        selected->routedEnvelope = routedEnvelope;
        selected->ampTickPosition = 0;
        selected->ampTickRamp = selected->ampTickHeld = selected->ampTickHeldTick = false;
        selected->ampTickResume = false;
        selected->ampTickFirst = true;
        selected->attackStartEnvelope = 0.0;
        selected->ampAttackSeconds = config.attackSeconds;
        selected->ampReleaseSeconds = config.releaseSeconds;
        selected->ampDecaySeconds = config.decaySeconds;
        selected->ampPluckWidthSeconds = config.pluckWidthSeconds;
        selected->ampPluckLevel = config.pluckLevel;
        selected->attackPosition = attackHoldStart (
            static_cast<float> (selected->ampAttackSeconds), routedAttack);
        selected->attackHoldPending = routedAttack;
        selected->attackSamples = attackDuration (*selected);
        selected->decaySamples = decayDuration (*selected, selected->ampDecaySeconds);
        selected->sustainLevel = config.sustainLevel;
        if (selected->envelopeRepeat == EnvelopeRepeat::AdAdr
            && selected->attackSamples <= 0.0 && selected->decaySamples <= 0.0)
            selected->attackSamples = 1.0;
        selected->envelopeStage = selected->attackSamples > 0.0
            ? EnvelopeStage::Attack : selected->decaySamples > 0.0
                ? EnvelopeStage::Decay : afterDecayStage (*selected);
        selected->envelope = selected->attackSamples > 0.0 ? 0.0
            : selected->decaySamples > 0.0 ? 1.0 : selected->sustainLevel;
        if (selected->envelopeStage == EnvelopeStage::Release)
            beginRelease (*selected);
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
        // The first tick ramps from the unmodulated Source Level gain.
        selected->levelTickGain = mixerGain (normalizedLevel);
        const auto index = static_cast<std::size_t> (selected - voices.data());
        if (sineWarmupPending[index])
        {
            sineWarmupPending[index] = false;
            sineWarmup[index] = {1, 0.25F};
        }
    }

    void noteOff (
        const int channel,
        const int note,
        const int velocity,
        const bool local,
        const std::uint64_t serial = 0) noexcept
    {
        for (auto& voice : voices)
        {
            if (! voice.active || ! voice.gate
                || voice.channel != channel || voice.note != note
                || voice.local != local || (serial != 0 && voice.serial != serial))
                continue;
            releaseVoice (voice, velocity);
        }
        if (! std::any_of (
                voices.begin(), voices.end(),
                [channel] (const Voice& voice)
                {
                    return voice.active && voice.gate && voice.channel == channel;
                }))
            channelPress[static_cast<std::size_t> (channel - 1)] = 0.0F;
        resetSlideChannelIfIdle (channel);
    }

    void releaseVoice (Voice& voice, const int velocity) noexcept
    {
        if (! voice.gate)
            return;
        voice.mpe.lift = static_cast<float> (velocity) / 127.0F;
        voice.gate = false;
        if (config.source != SourceType::WavetableAsset
            && config.source != SourceType::Sampler
            && config.source != SourceType::Granular
            && config.pitchKeytracking && config.mpe.strikeAmpEnvelopeRouted
            && static_cast<float> (velocity) >= voice.velocity * 127.0F)
            voice.outputMuted = true;
        if (voice.envelopeRepeat == EnvelopeRepeat::AdsPr)
        {
            voice.pluckSamples = pluckDuration (voice);
            voice.pluckPosition = 0.0;
            voice.pluckStartEnvelope = voice.envelope;
            voice.releaseSamples = releaseDuration (voice);
            voice.envelopeStage = EnvelopeStage::Pluck;
            // Equator2 starts a routed Pluck at the second tick after note-off, as a routed release.
            voice.pluckDelay = 0.0;
            voice.pluckTickCountdown = 0;
            voice.pluckTickHeld = false;
            if (voice.routedEnvelope)
                voice.pluckDelay = (voice.envelopeStepPosition == 0.0 ? 0.0
                    : routedEnvelopeStep - voice.envelopeStepPosition) + routedEnvelopeStep - 1.0;
            return;
        }
        if (voice.envelopeStage == EnvelopeStage::Release)
            return;
        beginRelease (voice);
    }

    // Without an Amp Envelope output route, Equator2 keeps the voice at full level after the release.
    // The voice then ends only when it is stolen. An Equator 1 voice ends with its envelope.
    void endEnvelope (Voice& voice) const noexcept
    {
        voice.envelope = 0.0;
        if (voice.inPreset && ! config.legacyOutputEnvelope
            && (! voice.routedEnvelope || config.holdAfterEnvelope))
        {
            voice.envelopeStage = EnvelopeStage::Release;
            voice.releasePosition = std::max (voice.releaseSamples, 0.0);
            voice.heldAfterEnvelope = voice.routedEnvelope;
        }
        else
            voice.active = false;
    }

    // A routed Release after note-off waits for the second tick. A Release that follows Decay or
    // Pluck starts at once, on the tick where that stage ends.
    void beginRelease (Voice& voice, bool waitForTick = true) const noexcept
    {
        voice.releaseSamples = releaseDuration (voice);
        if (voice.releaseSamples <= 0.0
            || voice.envelope <= 0.0)
        {
            endEnvelope (voice);
            return;
        }
        voice.envelopeStage = EnvelopeStage::Release;
        const auto toNextStep = voice.envelopeStepPosition == 0.0 ? 0.0
            : routedEnvelopeStep - voice.envelopeStepPosition;
        voice.releasePosition = voice.routedEnvelope && waitForTick
            ? -(toNextStep + routedEnvelopeStep - 1.0) : 0.0;
        voice.releaseStartEnvelope = voice.envelope;
    }

    void pitchBend (const int channel, const int value, const std::uint64_t serial, const bool global) noexcept
    {
        const auto bend = static_cast<float> (value - 8192) / 8192.0F;
        if (serial == 0)
            (global ? channelGlobalBend : channelGlide)[static_cast<std::size_t> (channel - 1)] = bend;
        for (auto& voice : voices)
            if (voice.active && voice.gate && voice.channel == channel && (serial == 0 || voice.serial == serial))
            {
                if (! global)
                    voice.mpe.glide = bend;
                updateVoicePitch (voice);
            }
    }

    void slide (const int channel, const int value, const std::uint64_t serial = 0) noexcept
    {
        if (serial == 0)
            channelSlide[static_cast<std::size_t> (channel - 1)] = value;
        for (auto& voice : voices)
            if (voice.active && voice.gate && voice.channel == channel && (serial == 0 || voice.serial == serial))
            {
                if (voice.slideOriginPending)
                    voice.slideOrigin = value;
                voice.mpe.slide = detail::mpeSlidePosition (
                    config.mpeSlideRelative, voice.slideOrigin, value);
                voice.slideValue = transferCurveValue (config.mpe.curves.slide[0], voice.mpe.slide);
            }
    }

    void resetSlideChannelIfIdle (const int channel) noexcept
    {
        const auto held = std::any_of (
            voices.begin(), voices.end(),
            [channel] (const Voice& voice)
            {
                return voice.active && voice.gate && voice.channel == channel;
            });
        if (! held)
            channelSlide[static_cast<std::size_t> (channel - 1)] =
                detail::defaultMpeSlide;
    }

    void pressure (const int channel, const int value, const std::uint64_t serial = 0) noexcept
    {
        const auto amount = static_cast<float> (value) / 127.0F;
        if (serial == 0)
            channelPress[static_cast<std::size_t> (channel - 1)] = amount;
        for (auto& voice : voices)
            if (voice.active && voice.gate && voice.channel == channel && (serial == 0 || voice.serial == serial))
                voice.mpe.press = amount;
    }

    [[nodiscard]] float noteSourceValue (
        const RuntimeModulationRoute& route,
        const VoiceModulationFrame& values,
        const float ampEnvelope, bool& bipolar) const noexcept
    {
        bipolar = false;
        switch (route.source)
        {
        case RuntimeModulationSource::AmpEnvelope:
            return ampEnvelope;
        case RuntimeModulationSource::Macro1:
        case RuntimeModulationSource::Macro2:
        case RuntimeModulationSource::Macro3:
        case RuntimeModulationSource::Macro4:
        case RuntimeModulationSource::Macro5:
            return performanceValues[
                static_cast<std::size_t> (route.source)
                - static_cast<std::size_t> (RuntimeModulationSource::Macro1)];
        case RuntimeModulationSource::Strike:
            return route.sourceTarget < values.strike.size()
                ? values.strike[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Glide:
            bipolar = true;
            return route.sourceTarget < values.glide.size()
                ? values.glide[route.sourceTarget] : values.glideTracking;
        case RuntimeModulationSource::Slide:
            bipolar = values.slideBipolar;
            return route.sourceTarget < values.slide.size()
                ? values.slide[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Press:
            return route.sourceTarget < values.press.size()
                ? values.press[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Lift:
            return route.sourceTarget < values.lift.size()
                ? values.lift[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Keytracking:
            if (config.keytracking == nullptr || route.sourceTarget >= 4)
                return 0.0F;
            return config.keytracking[route.sourceTarget].amount (values.note);
        case RuntimeModulationSource::Randomise:
            if (route.sourceTarget >= values.randomise.size())
                return 0.0F;
            bipolar = config.randomiseBipolar[route.sourceTarget];
            return bipolar ? 2.0F * values.randomise[route.sourceTarget] - 1.0F
                           : values.randomise[route.sourceTarget];
        case RuntimeModulationSource::MultiMod:
            if (route.sourceTarget >= values.multiMod.size())
                return 0.0F;
            bipolar = config.multiModBipolar != nullptr
                && config.multiModBipolar[route.sourceTarget];
            return values.multiMod[route.sourceTarget];
        case RuntimeModulationSource::FlipFlop:
            bipolar = config.flipFlopBipolar;
            return config.flipFlopBipolar
                ? (values.flipFlop ? 1.0F : -1.0F)
                : (values.flipFlop ? 1.0F : 0.0F);
        case RuntimeModulationSource::Envelope:
            return route.sourceTarget < values.envelopes.size()
                ? values.envelopes[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Lfo:
            bipolar = route.sourceTarget < config.lfoBipolar.size()
                && config.lfoBipolar[route.sourceTarget];
            return route.sourceTarget < values.lfos.size()
                ? values.lfos[route.sourceTarget] : 0.0F;
        case RuntimeModulationSource::Math:
            return route.sourceTarget < values.maths.size()
                ? values.maths[route.sourceTarget] : 0.0F;
        default:
            return 0.0F;
        }
    }

    [[nodiscard]] float routedValue (
        const RuntimeModulationDestination destination,
        const std::size_t target,
        const std::size_t parameter,
        const VoiceModulationFrame& values,
        const float base,
        const float existingOffset = 0.0F,
        const float ampEnvelope = 0.0F) const noexcept
    {
        if (routeGroups.begin (destination) == routeGroups.end (destination))
            return base + existingOffset;
        return evaluateRoutedValue (
            destination, target, parameter, values, base, existingOffset, ampEnvelope);
    }

    [[nodiscard]] float evaluateRoutedValue (
        const RuntimeModulationDestination destination,
        const std::size_t target,
        const std::size_t parameter,
        const VoiceModulationFrame& values,
        const float base,
        const float existingOffset,
        const float ampEnvelope) const noexcept
    {
        const auto first = routeGroups.begin (destination);
        const auto last = routeGroups.end (destination);
        const auto slot = static_cast<std::size_t> (destination);
        const auto index = routeCacheIndex (destination, parameter);
        RuntimeRouteCache::Entry* cached = nullptr;
        std::uint64_t generation = 0;
        std::uint64_t frame = 0, boundary = 0, change = 0;
        std::size_t phase = 0;
        const bool dynamic = dynamicRoutes[slot] && ! ampRoutes[slot];
        if (values.active && routeVoice != nullptr && index < (*routeCache)[0].size())
        {
            const auto voice = static_cast<std::size_t> (routeVoice - voices.data());
            if (config.globalRouteCache != nullptr && ! sourceSpecific (destination)
                && ! ampRoutes[slot])
            {
                cached = &config.globalRouteCache->voices[voice][index];
                generation = config.globalRouteCache->change;
            }
            else if (! dynamicRoutes[slot])
            {
                cached = &(*routeCache)[voice][index];
                generation = routeGeneration;
            }
            else if (dynamic && config.globalRouteCache != nullptr)
                cached = &(*routeCache)[voice][index];
            if (cached != nullptr)
            {
                if (dynamic)
                {
                    frame = config.globalRouteCache->generation;
                    change = config.globalRouteCache->change;
                    const std::size_t interval = sampleEnvelopeRoutes[slot]
                        || (lfoLevelTicks
                            && destination == RuntimeModulationDestination::SourceLevel)
                        ? 1 : 16;
                    phase = static_cast<std::size_t> ((frame - 1) % interval);
                    boundary = frame - phase;
                    if (cached->frame == boundary && cached->change == change
                        && cached->base == base && cached->existing == existingOffset)
                        return cached->previous + (cached->result - cached->previous)
                            * (static_cast<float> (phase) / static_cast<float> (interval));
                }
                else if (cached->generation == generation && cached->base == base
                         && cached->existing == existingOffset)
                    return cached->result;
            }
        }
        double additive = existingOffset;
        float scale = 1.0F;
        float minimum = 0.0F;
        float maximum = 0.0F;
        // Equator2 combines Keytracking modes on the summed offset. A Scale input
        // without an additive input gives the product. A limit without another input
        // gives the limit value.
        bool scaled = false, limitedMin = false, limitedMax = false;
        bool added = existingOffset != 0.0F;
        bool combined = added;
        bool gatedOscillatorAmp = false;
        const bool gate = config.legacyLevelGate
            && destination == RuntimeModulationDestination::SourceLevel;
        for (std::size_t position = first; position < last; ++position)
        {
            const auto& route = config.noteModulationRoutes[routeGroups.route (position)];
            if (route.destination != destination)
                continue;
            if (route.source != RuntimeModulationSource::Keytracking
                && route.weight != 0.0F
                && route.target == (sourceSpecific (destination)
                    ? config.noteModulationTarget : target)
                && route.parameter == parameter)
            {
                added = true;
                const bool envelope = route.source == RuntimeModulationSource::AmpEnvelope
                    || route.source == RuntimeModulationSource::Envelope2
                    || route.source == RuntimeModulationSource::Envelope;
                const bool gatedEnvelope = gate && envelope && route.weight > 0.0F;
                if (! gatedEnvelope)
                    combined = true;
                gatedOscillatorAmp |= gatedEnvelope && config.source == SourceType::WavetableAsset
                    && route.source == RuntimeModulationSource::AmpEnvelope;
            }
            const bool ampInput =
                destination == RuntimeModulationDestination::AmpAttack
                || destination == RuntimeModulationDestination::AmpEnvelopeDecay
                || destination == RuntimeModulationDestination::AmpEnvelopeRelease
                || destination == RuntimeModulationDestination::AmpEnvelopeSustain
                || destination == RuntimeModulationDestination::AmpEnvelopeLevel
                || destination == RuntimeModulationDestination::AmpEnvelopePluckLevel
                || destination == RuntimeModulationDestination::AmpEnvelopePluckWidth;
            const bool macro = route.source >= RuntimeModulationSource::Macro1
                && route.source <= RuntimeModulationSource::Macro5;
            const bool gesture = route.source >= RuntimeModulationSource::Strike
                && route.source <= RuntimeModulationSource::Lift;
            const bool ampSource = route.source
                == RuntimeModulationSource::AmpEnvelope;
            if (! ampInput && ! macro && ! gesture && ! ampSource
                && route.source < RuntimeModulationSource::Keytracking)
                continue;
            // PresetProcessor applies these gesture routes through dedicated controls. Strike and Slide
            // lanes 2 to 4 move Filter 1 Cutoff here, so they do not replace the lane 1 route.
            if ((destination == RuntimeModulationDestination::Filter1Cutoff
                 && (route.source == RuntimeModulationSource::Slide
                     || route.source == RuntimeModulationSource::Strike)
                 && route.sourceTarget == 0)
                || ((destination == RuntimeModulationDestination::WavetablePosition
                     || destination == RuntimeModulationDestination::GranularTilt)
                    && route.source == RuntimeModulationSource::Strike))
                continue;
            if (destination == RuntimeModulationDestination::AmpEnvelopeLevel
                && route.source == RuntimeModulationSource::Strike
                && route.sourceTarget == 0
                && config.mpe.strikeAmpEnvelopeRouted)
                continue;
            if (destination == RuntimeModulationDestination::SourceCoarse
                && route.source == RuntimeModulationSource::Glide
                && route.sourceTarget == 4 && config.mpe.glidePitchRouted)
                continue;
            if (route.target != (sourceSpecific (destination)
                    ? config.noteModulationTarget : target)
                || route.parameter != parameter)
                continue;
            bool bipolar = false;
            const auto source = noteSourceValue (route, values, ampEnvelope, bipolar);
            auto value = route.macro.active
                ? route.macro.offset (route.curve, route.weight, source)
                : bipolar
                ? evaluateBipolarModulationRoute (route.curve, route.weight, source)
                : evaluateModulationRoute (route.curve, route.weight, source);
            if (destination == RuntimeModulationDestination::SourceCoarse && route.macro.active)
                value *= route.macro.scale * config.mpePitchBendRange;
            if (route.source == RuntimeModulationSource::Keytracking
                && config.keytracking != nullptr && route.sourceTarget < 4)
            {
                switch (config.keytracking[route.sourceTarget].mode)
                {
                case KeytrackingMode::Scale:
                    scale *= value;
                    scaled = combined = true;
                    break;
                case KeytrackingMode::LimitMax:
                    maximum = limitedMax ? std::min (maximum, value) : value;
                    limitedMax = added = true;
                    break;
                case KeytrackingMode::LimitMin:
                    minimum = limitedMin ? std::max (minimum, value) : value;
                    limitedMin = added = true;
                    break;
                case KeytrackingMode::Add:
                    additive += value;
                    added = combined = true;
                    break;
                }
            }
            else
                additive += value;
        }
        auto offset = additive;
        if (scaled)
            offset = added ? offset * scale : scale;
        if (limitedMax)
            offset = combined || gatedOscillatorAmp
                ? std::min (static_cast<double> (maximum), offset) : maximum;
        if (limitedMin)
            offset = combined ? std::max (static_cast<double> (minimum), offset) : minimum;
        const auto result = gate
            ? static_cast<double> (base) * offset
            : static_cast<double> (base) + offset;
        const auto limited = static_cast<float> (result);
        if (cached != nullptr)
        {
            if (dynamic)
            {
                const auto previous = cached->frame != 0 && cached->change == change
                    && phase == 0 && cached->base == base && cached->existing == existingOffset
                    ? cached->result : limited;
                *cached = {0, boundary, change, base, existingOffset, limited, previous};
                return previous;
            }
            *cached = {generation, 0, 0, base, existingOffset, limited, 0.0F};
        }
        return limited;
    }

    void updateAmpEnvelopeTargets (
        Voice& voice, const VoiceModulationFrame& values) noexcept
    {
        const auto normalizedAttack = std::clamp (
            routedValue (RuntimeModulationDestination::AmpAttack, 0, 0,
                         values, config.normalizedAttack),
            0.0F, 1.0F);
        const auto attackSeconds = config.envelopeSync
            ? static_cast<float> (syncedEnvelopeSeconds (
                normalizedAttack, currentTempoBpm))
            : static_cast<float> (0.0001 + 31.9999
                * normalizedAttack * normalizedAttack);
        if (voice.attackHoldPending && voice.envelopeStage == EnvelopeStage::Attack)
        {
            voice.ampAttackSeconds = attackSeconds;
            voice.attackPosition = attackHoldStart (attackSeconds, voice.routedAttack);
            voice.attackSamples = attackDuration (voice);
            if (voice.glideAttackHold > 0.0 && voice.attackPosition == 0.0)
            {
                voice.attackPosition = 1.0 - voice.glideAttackHold;
                if (usesRoutedMinimumAttack (voice))
                    voice.attackSamples = routedEnvelopeStep;
            }
            else if (voice.glideAttackHold > 64.0 * sampleRate / defaultSampleRate)
                voice.attackPosition = 1.0 - voice.glideAttackHold
                    - std::round (128.0 * sampleRate / defaultSampleRate);
            voice.envelope = attackLevel (voice);
        }
        else if (voice.ampAttackSeconds != attackSeconds
            && voice.envelopeStage == EnvelopeStage::Attack)
        {
            const auto progress = voice.attackSamples > 0.0
                ? std::max (0.0, voice.attackPosition) / voice.attackSamples
                : 1.0;
            voice.ampAttackSeconds = attackSeconds;
            voice.attackSamples = attackDuration (voice);
            if (voice.attackPosition >= 0.0)
                voice.attackPosition = std::clamp (progress, 0.0, 1.0)
                    * voice.attackSamples;
            voice.envelope = attackLevel (voice);
        }
        else
            voice.ampAttackSeconds = attackSeconds;

        const auto normalizedDecay = std::clamp (
            routedValue (RuntimeModulationDestination::AmpEnvelopeDecay, 0, 0,
                         values, config.normalizedDecay), 0.0F, 1.0F);
        const auto decaySeconds = ! config.ampDecayRouted ? config.decaySeconds
            : config.envelopeSync
            ? syncedEnvelopeSeconds (normalizedDecay, currentTempoBpm)
            : 0.0001 + 31.9999 * static_cast<double> (normalizedDecay) * normalizedDecay;
        if (voice.ampDecaySeconds != decaySeconds && voice.envelopeStage == EnvelopeStage::Decay)
        {
            const auto progress = voice.decaySamples > 0.0
                ? std::max (0.0, voice.decayPosition) / voice.decaySamples : 1.0;
            voice.ampDecaySeconds = decaySeconds;
            voice.decaySamples = decayDuration (voice, decaySeconds);
            if (voice.decayPosition >= 0.0)
                voice.decayPosition = std::clamp (progress, 0.0, 1.0) * voice.decaySamples;
            voice.envelope = voice.decaySamples > 0.0 ? decayLevel (voice) : decayEnd (voice);
        }
        else
        {
            if (voice.ampDecaySeconds != decaySeconds)
            {
                if (voice.envelopeStage == EnvelopeStage::Sustain && voice.gate
                    && ! voice.ampDecayInitialized && voice.decaySamples == 0.0
                    && decaySeconds > 0.0)
                {
                    voice.envelopeStage = EnvelopeStage::Decay;
                    voice.decayPosition = 0.0;
                    voice.envelope = 1.0;
                }
                if (voice.envelopeStage == EnvelopeStage::Attack
                    || voice.envelopeStage == EnvelopeStage::Decay)
                    voice.decaySamples = decayDuration (voice, decaySeconds);
            }
            voice.ampDecaySeconds = decaySeconds;
        }
        voice.ampDecayInitialized = true;

        const auto normalizedRelease = std::clamp (
            routedValue (RuntimeModulationDestination::AmpEnvelopeRelease, 0, 0,
                         values, config.normalizedRelease),
            0.0F, 1.0F);
        const auto releaseSeconds = 0.005 + 31.995
            * static_cast<double> (normalizedRelease)
            * static_cast<double> (normalizedRelease);
        if (voice.ampReleaseSeconds != releaseSeconds
            && voice.envelopeStage == EnvelopeStage::Release)
        {
            const auto progress = voice.releaseSamples > 0.0
                ? std::max (0.0, voice.releasePosition) / voice.releaseSamples
                : 1.0;
            voice.ampReleaseSeconds = releaseSeconds;
            voice.releaseSamples = releaseDuration (voice);
            if (voice.releasePosition >= 0.0)
                voice.releasePosition = std::clamp (progress, 0.0, 1.0)
                    * voice.releaseSamples;
            voice.envelope = releaseLevel (voice);
        }
        else
            voice.ampReleaseSeconds = releaseSeconds;

        voice.ampPluckLevel = std::clamp (
            routedValue (RuntimeModulationDestination::AmpEnvelopePluckLevel, 0, 0,
                         values, config.pluckLevel), 0.0F, 1.0F);
        const auto normalizedPluckWidth = std::clamp (
            routedValue (RuntimeModulationDestination::AmpEnvelopePluckWidth, 0, 0,
                         values, config.normalizedPluckWidth), 0.0F, 1.0F);
        const auto pluckWidth = config.ampPluckWidthRouted ? 0.0001 + 1.9999
            * static_cast<double> (normalizedPluckWidth) * normalizedPluckWidth
            : static_cast<double> (config.pluckWidthSeconds);
        if (voice.ampPluckWidthSeconds != pluckWidth && voice.envelopeStage == EnvelopeStage::Pluck)
        {
            const auto progress = voice.pluckSamples > 0.0
                ? std::max (0.0, voice.pluckPosition) / voice.pluckSamples : 1.0;
            voice.ampPluckWidthSeconds = pluckWidth;
            voice.pluckSamples = pluckDuration (voice);
            voice.pluckPosition = std::clamp (progress, 0.0, 1.0) * voice.pluckSamples;
        }
        else
            voice.ampPluckWidthSeconds = pluckWidth;
        if (voice.envelopeStage == EnvelopeStage::Pluck && ! voice.routedEnvelope)
            voice.envelope = pluckLevel (voice);

        if (voice.gate && voice.envelopeStage != EnvelopeStage::Release
            && voice.envelopeStage != EnvelopeStage::Pluck)
        {
            voice.sustainLevel = std::clamp (
                routedValue (RuntimeModulationDestination::AmpEnvelopeSustain, 0, 0,
                             values, config.sustainLevel),
                0.0F, 1.0F);
            if (voice.envelopeStage == EnvelopeStage::Decay)
                voice.envelope = decayLevel (voice);
            else if (voice.envelopeStage == EnvelopeStage::Sustain)
                voice.envelope = voice.sustainLevel;
        }
    }

    void updateWavetableModulation (
        Voice& voice, const VoiceModulationFrame& values, float ampEnvelope = 0.0F) const noexcept
    {
        const auto control = [&] (RuntimeModulationDestination dest, float base, float low = 0.0F)
        {
            return std::clamp (routedValue (dest, 0, 0, values, base, 0.0F, ampEnvelope), low, 1.0F);
        };
        using Dest = RuntimeModulationDestination;
        voice.symmetry = control (Dest::WavetableSymmetry, config.wavetableSymmetry, -1.0F);
        const auto unison = control (Dest::WavetableUnison, config.normalizedUnison);
        voice.wavetableDetune = control (Dest::WavetableDetune, config.wavetableDetune);
        tuneOscillators (voice, 1 + static_cast<int> (std::round (4.0F * unison)),
            voice.wavetableDetune,
            control (Dest::WavetableStereoSpread, config.wavetableStereoSpread));
    }

    void updateNoteModulation (
        Voice& voice, const VoiceModulationFrame& values,
        const SourceOutputModulation& outputModulation) noexcept
    {
        voice.sourceOffset = 0.0F;
        voice.cutoffOffset = 0.0F;
        voice.sourceFilterOffset = 0.0F;
        voice.sourceFilterResonance = 0.0F;
        voice.sourceFilterDrive = 0.0F;
        voice.sourceFilterCombDelay = 0.0F;
        voice.sourceFilterCombMix = 0.0F;
        voice.sourceFilterCombFeedback = 0.0F;
        voice.sourceFilterWaveshaperBias = 0.0F;
        voice.sourceFilterWaveshaperLevel = 0.0F;
        voice.sourceFilterToneHpf = 0.0F;
        voice.sourceFilterToneLpf = 0.0F;
        voice.filterOffsets = {};
        voice.outputValues = {};
        voice.sourceSendValues = {};
        voice.filterSendValues = {};
        voice.coarseValue = config.coarseValue;
        voice.fineValue = config.fineValue;
        voice.pan = config.pan;
        voice.wavetablePulseWidth = config.wavetablePulseWidth;
        voice.wavetableDetune = config.wavetableDetune;
        voice.granularRate = config.performance.normalizedRate;
        voice.granularSize = config.performance.normalizedSize;
        voice.granularPosition = config.grainPosition;
        voice.granularPitchRandom = config.grainRandomDepth;
        voice.granularScanRate = config.grainScanRate;
        voice.granularShape = config.grainShape;
        voice.granularStartRandom = config.grainStartRandomDepth;
        voice.granularStereoWidth = config.grainWidth;
        voice.granularSamplerIndex = config.granularSamplerIndex;
        voice.granularDirection = 1.0F - config.grainReverseChance;
        voice.sampleStartOffset = config.sampleStartOffset;
        voice.ampEnvelopeOffset = 0.0F;
        voice.normalizedLevelOffset = 0.0F;
        if (! values.active)
            return;

        voice.fineValue = std::clamp (
            routedValue (RuntimeModulationDestination::SourceFine, 0, 0,
                         values, config.fineValue),
            -1.0F, 1.0F);
        voice.pan = std::clamp (
            routedValue (RuntimeModulationDestination::SourcePan, 0, 0,
                         values, config.pan),
            -1.0F, 1.0F);
        voice.coarseValue = std::clamp (
            routedValue (RuntimeModulationDestination::SourceCoarse, 0, 0,
                         values, config.coarseValue),
            -1.0F, 1.0F);
        if (config.source == SourceType::WavetableAsset && movingUnison)
            updateWavetableModulation (voice, values);
        updateVoicePitch (voice);

        const auto baseLevel = config.performance.normalizedLevel;
        voice.normalizedLevelOffset =
            std::clamp (routedValue (RuntimeModulationDestination::SourceLevel,
                                     0, 0, values, baseLevel), 0.0F, 1.0F) - baseLevel;
        updateAmpEnvelopeTargets (voice, values);
        const auto strikeLevel = config.mpe.strikeAmpEnvelopeRouted
            ? evaluateModulationCurve (
                config.mpe.strikeAmpEnvelope, voice.strikeValue)
                * config.mpe.strikeAmpEnvelopeWeight
            : 0.0F;
        voice.ampEnvelopeOffset =
            std::clamp (routedValue (RuntimeModulationDestination::AmpEnvelopeLevel,
                                     0, 0, values, config.envelopeLevel, strikeLevel),
                        0.0F, 1.0F)
            - config.envelopeLevel - strikeLevel;
        voice.cutoffOffset =
            routedValue (RuntimeModulationDestination::Filter1Cutoff,
                         0, 0, values, 0.0F);
        voice.sourceFilterOffset =
            routedValue (RuntimeModulationDestination::SourceFilterCutoff,
                         0, 0, values, 0.0F);
        voice.sourceFilterResonance =
            routedValue (RuntimeModulationDestination::SourceFilterResonance,
                         0, 0, values, 0.0F);
        voice.sourceFilterDrive =
            routedValue (RuntimeModulationDestination::SourceFilterDrive,
                         0, 0, values, 0.0F);
        voice.sourceFilterCombDelay =
            routedValue (RuntimeModulationDestination::SourceFilterCombDelay,
                         0, 0, values, 0.0F);
        voice.sourceFilterCombMix =
            routedValue (RuntimeModulationDestination::SourceFilterCombMix,
                         0, 0, values, 0.0F);
        voice.sourceFilterCombFeedback =
            routedValue (RuntimeModulationDestination::SourceFilterCombFeedback,
                         0, 0, values, 0.0F);
        voice.sourceFilterWaveshaperBias =
            routedValue (RuntimeModulationDestination::SourceFilterWaveshaperBias,
                         0, 0, values, 0.0F);
        voice.sourceFilterWaveshaperLevel =
            routedValue (RuntimeModulationDestination::SourceFilterWaveshaperLevel,
                         0, 0, values, 0.0F);
        voice.sourceFilterToneHpf =
            routedValue (RuntimeModulationDestination::SourceFilterToneHpf,
                         0, 0, values, 0.0F);
        voice.sourceFilterToneLpf =
            routedValue (RuntimeModulationDestination::SourceFilterToneLpf,
                         0, 0, values, 0.0F);
        if (config.source == SourceType::Sampler)
        {
            voice.sampleStartOffset = std::clamp (
                routedValue (
                    RuntimeModulationDestination::SourceSampleStartOffset,
                    0, 0, values, config.sampleStartOffset),
                0.0F, 1.0F);
            if (! voice.sampleStartApplied && voice.sample != nullptr)
            {
                voice.samplePosition =
                    static_cast<double> (voice.sample->start)
                    + voice.sampleStartOffset
                        * static_cast<double> (
                            voice.sample->end - voice.sample->start - 1);
                for (std::size_t i = 0; i < voice.layerCount; ++i)
                {
                    auto& layer = voice.layers[i];
                    layer.position = static_cast<double> (layer.sample->start)
                        + voice.sampleStartOffset
                            * static_cast<double> (layer.sample->end - layer.sample->start - 1);
                }
                voice.sampleStartApplied = true;
            }
        }
        for (std::size_t filter = 0; filter < voice.filterOffsets.size(); ++filter)
            for (std::size_t control = 1; control < voice.filterOffsets[filter].size(); ++control)
                voice.filterOffsets[filter][control] = routedValue (
                    sharedFilterDestination (filter, control), filter, 0, values, 0.0F);

        if (config.source == SourceType::WavetableAsset)
        {
            voice.wavetablePulseWidth = std::clamp (
                routedValue (
                    RuntimeModulationDestination::WavetablePulseWidth,
                    0, 0, values, config.wavetablePulseWidth),
                0.0F, 1.0F);
            voice.sourceOffset = routedValue (
                RuntimeModulationDestination::WavetablePosition, 0, 0,
                values, config.wavetablePosition) - config.wavetablePosition;
        }
        else if (config.source == SourceType::Granular)
        {
            voice.sourceOffset = routedValue (
                RuntimeModulationDestination::GranularTilt, 0, 0,
                values, config.grainTilt) - config.grainTilt;
            voice.granularRate = std::clamp (
                routedValue (RuntimeModulationDestination::GranularRate, 0, 0,
                             values, config.performance.normalizedRate),
                0.0F, 1.0F);
            voice.granularSize = std::clamp (
                routedValue (RuntimeModulationDestination::GranularSize, 0, 0,
                             values, config.performance.normalizedSize),
                0.0F, 1.0F);
            voice.granularPosition = std::clamp (
                routedValue (RuntimeModulationDestination::GranularPosition, 0, 0,
                             values, config.grainPosition),
                0.0F, 1.0F);
            voice.granularPitchRandom = std::clamp (
                routedValue (RuntimeModulationDestination::GranularPitchRandom, 0, 0,
                             values, config.grainRandomDepth),
                0.0F, 1.0F);
            voice.granularScanRate = std::clamp (
                routedValue (RuntimeModulationDestination::GranularScanRate, 0, 0,
                             values, config.grainScanRate),
                0.0F, 1.0F);
            voice.granularShape = std::clamp (
                routedValue (RuntimeModulationDestination::GranularShape,
                             0, 0, values, config.grainShape),
                0.0F, 1.0F);
            voice.granularStartRandom = std::clamp (
                routedValue (RuntimeModulationDestination::GranularStartRandom,
                             0, 0, values, config.grainStartRandomDepth),
                0.0F, 1.0F);
            voice.granularStereoWidth = std::clamp (
                routedValue (RuntimeModulationDestination::GranularStereoWidth,
                             0, 0, values, config.grainWidth),
                0.0F, 1.0F);
            voice.granularSamplerIndex = std::clamp (
                routedValue (RuntimeModulationDestination::GranularSamplerIndex,
                             0, 0, values, config.granularSamplerIndex),
                0.0F, 1.0F);
            voice.granularDirection = std::clamp (
                routedValue (
                    RuntimeModulationDestination::GranularDirection,
                    0, 0, values, 1.0F - config.grainReverseChance),
                0.0F, 1.0F);
        }

        for (std::size_t send = 0; send < voice.sourceSendValues.size(); ++send)
            voice.sourceSendValues[send] = routedValue (
                RuntimeModulationDestination::SourceSend, 0, send,
                values, config.sourceSendValues[send]) - config.sourceSendValues[send];
        for (std::size_t filter = 0; filter < voice.filterSendValues.size(); ++filter)
            for (std::size_t send = 0; send < voice.filterSendValues[filter].size(); ++send)
            {
                const auto destination = filter == 0 ? RuntimeModulationDestination::Filter1Send
                                                     : RuntimeModulationDestination::Filter2Send;
                voice.filterSendValues[filter][send] = routedValue (
                    destination, filter, send, values, config.filterSendValues[filter][send])
                    - config.filterSendValues[filter][send];
            }
        for (std::size_t output = 0; output < voice.outputValues.size(); ++output)
            voice.outputValues[output] = routedValue (
                static_cast<RuntimeModulationDestination> (output), 0, 0,
                values, outputModulation.normalizedBases[output])
                - outputModulation.normalizedBases[output];
    }

    [[nodiscard]] float ampEnvelopeLevel (const Voice& voice) const noexcept
    {
        auto level = config.envelopeLevel;
        if (config.mpe.strikeAmpEnvelopeRouted)
            level += evaluateModulationCurve (
                config.mpe.strikeAmpEnvelope, voice.strikeValue)
                * config.mpe.strikeAmpEnvelopeWeight;
        level += voice.ampEnvelopeOffset;
        return std::clamp (level, 0.0F, 1.0F);
    }

    // Equator2 reads a routed Pluck once per tick and ramps the gain to it over the tick.
    // A tick that crosses the end of the block holds its gain until the block ends.
    void advanceRoutedPluck (Voice& voice) const noexcept
    {
        if (voice.pluckDelay > 0.0)
        {
            voice.pluckDelay -= 1.0;
            return;
        }
        if (voice.pluckTickCountdown == 0)
        {
            // Release starts at once. The Amp Envelope tick ramp catches up a held last tick.
            if (voice.pluckPosition >= voice.pluckSamples)
            {
                voice.envelope = voice.pluckStartEnvelope;
                beginRelease (voice, false);
                return;
            }
            const auto tick = std::max<std::size_t> (
                1, static_cast<std::size_t> (routedEnvelopeStep));
            voice.pluckPosition = std::min (
                voice.pluckPosition + static_cast<double> (tick), voice.pluckSamples);
            voice.pluckTickStep = (pluckLevel (voice) - voice.envelope) / static_cast<double> (tick);
            voice.pluckTickCountdown = tick;
            // This update sets the gain of the next frame.
            const auto next = holdGridPosition + 1;
            voice.pluckTickHeld = next < holdGridFrames && holdGridFrames - next < tick;
        }
        --voice.pluckTickCountdown;
        if (! voice.pluckTickHeld)
            voice.envelope += voice.pluckTickStep;
    }

    // Equator2 ramps a routed Amp Envelope gain to the envelope value at the end of each tick.
    // A tick that crosses the end of the block holds its gain until the block ends. The next
    // tick then ramps to the envelope value again. Pluck has its own tick ramp.
    [[nodiscard]] double advanceAmpEnvelope (Voice& voice) const noexcept
    {
        const bool sineAttack = configuredBuiltInSine && voice.envelopeStage == EnvelopeStage::Attack;
        const double generated = advanceEnvelope (voice);
        const auto tick = std::max<std::size_t> (
            1, static_cast<std::size_t> (routedEnvelopeStep));
        const auto position = voice.ampTickPosition;
        voice.ampTickPosition = (position + 1) % tick;
        if (! voice.routedEnvelope || voice.envelopeStage == EnvelopeStage::Pluck)
        {
            voice.ampTickRamp = false;
            voice.ampTickResume = voice.routedEnvelope;
            voice.ampTickGain = generated;
            return generated;
        }
        if (position == 0)
        {
            const bool held = ! voice.ampTickFirst && holdGridFrames - holdGridPosition < tick;
            voice.ampTickFirst = false;
            // Decay and Release move in straight lines between ticks. The Attack follows its
            // curve unless a held tick must catch up.
            const bool ramp = held || voice.ampTickHeldTick
                || voice.envelopeStage != EnvelopeStage::Attack;
            if (! ramp)
                voice.ampTickRamp = false;
            else
            {
                // A held Sine attack repeats the previous sample. It resumes on the first
                // frame of the next block and reaches the target on the last frame of the tick.
                if (! sineAttack && ! voice.ampTickRamp && ! voice.ampTickResume)
                    voice.ampTickGain = generated;
                voice.ampTickResume = false;
                auto ahead = voice;
                for (std::size_t frame = sineAttack ? 2 : 1; frame < tick; ++frame)
                    (void) advanceEnvelope (ahead);
                voice.ampTickStep = (ahead.envelope - voice.ampTickGain) / static_cast<double> (tick);
                voice.ampTickRamp = true;
                voice.ampTickHeld = voice.ampTickHeldTick = held;
            }
        }
        if (! voice.ampTickRamp)
        {
            if (voice.ampTickResume || sineAttack)
                voice.ampTickGain = generated;
            return generated;
        }
        const double output = voice.ampTickGain;
        if (! voice.ampTickHeld)
            voice.ampTickGain += voice.ampTickStep;
        return sineAttack ? voice.ampTickGain : output;
    }

    [[nodiscard]] double advanceEnvelope (Voice& voice) const noexcept
    {
        const double output = voice.envelope;
        voice.attackHoldPending = false;
        if (voice.routedEnvelope && voice.envelopeStage != EnvelopeStage::Pluck
            && voice.envelopeStage != EnvelopeStage::Release
            && ++voice.envelopeStepPosition >= routedEnvelopeStep)
            voice.envelopeStepPosition = 0.0;
        if (voice.envelopeStage == EnvelopeStage::Pluck && voice.routedEnvelope)
            advanceRoutedPluck (voice);
        else if (voice.envelopeStage == EnvelopeStage::Pluck)
        {
            voice.pluckPosition += 1.0;
            if (voice.pluckPosition >= voice.pluckSamples)
            {
                voice.envelope = voice.pluckStartEnvelope;
                beginRelease (voice);
            }
            else
                voice.envelope = pluckLevel (voice);
        }
        else if (voice.envelopeStage == EnvelopeStage::Release)
        {
            voice.releasePosition += 1.0;
            if (voice.releasePosition >= voice.releaseSamples)
                endEnvelope (voice);
            else
            {
                voice.envelope = releaseLevel (voice);
            }
        }
        else if (voice.envelopeStage == EnvelopeStage::Attack)
        {
            voice.attackPosition += 1.0;
            if (voice.attackPosition >= voice.attackSamples)
            {
                voice.envelope = 1.0;
                voice.envelopeStage = voice.decaySamples > 0.0
                    ? EnvelopeStage::Decay : afterDecayStage (voice);
                voice.attackPosition = 0.0;
                voice.decayPosition = 0.0;
                if (voice.envelopeStage == EnvelopeStage::Attack)
                    restartAttack (voice);
                else if (voice.envelopeStage == EnvelopeStage::Release)
                {
                    beginRelease (voice, false);
                    return output;
                }
            }
            else
                voice.envelope = attackLevel (voice);
        }
        else if (voice.envelopeStage == EnvelopeStage::Decay)
        {
            voice.decayPosition += 1.0;
            if (voice.decayPosition >= voice.decaySamples)
            {
                voice.envelope = decayEnd (voice);
                voice.decayPosition = 0.0;
                voice.envelopeStage = afterDecayStage (voice);
                if (voice.envelopeStage == EnvelopeStage::Attack)
                    restartAttack (voice);
                else if (voice.envelopeStage == EnvelopeStage::Release)
                    beginRelease (voice, false);
            }
            else
                voice.envelope = decayLevel (voice);
        }
        else
            voice.envelope = voice.sustainLevel;
        return output;
    }

    [[nodiscard]] EnvelopeStage afterDecayStage (const Voice& voice) const noexcept
    {
        if (voice.envelopeRepeat == EnvelopeRepeat::Adr)
            return EnvelopeStage::Release;
        if (voice.envelopeRepeat == EnvelopeRepeat::AdAdr)
            return EnvelopeStage::Attack;
        return EnvelopeStage::Sustain;
    }

    void restartAttack (Voice& voice) const noexcept
    {
        voice.attackStartEnvelope = voice.envelope;
        voice.attackPosition = 0.0;
        voice.decayPosition = 0.0;
        voice.attackSamples = attackDuration (voice);
    }

    static StereoFrame renderLayer (Voice::SampleLayer& layer) noexcept
    {
        if (layer.ended)
            return {};
        const auto& region = *layer.sample;
        const auto frame = readFrames (region, layer.position, layer.looping);
        layer.position += layer.step;
        if (layer.looping && layer.position >= static_cast<double> (region.loopEnd))
            layer.position = static_cast<double> (region.loopStart)
                + std::fmod (layer.position - static_cast<double> (region.loopEnd),
                             static_cast<double> (region.loopEnd - region.loopStart));
        else if (layer.position >= static_cast<double> (region.end))
            layer.ended = true;
        return frame;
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
            voice.sampleEnded = true;
            if (! voice.inPreset)
                voice.active = false;
        }
        return frame;
    }

    // Equator2 plays a region of a Granular instrument chosen by index as if its root were middle C.
    // Regions of Sampler instruments keep their root in Index mode.
    [[nodiscard]] int granularRoot (const PreparedRegion& region) const noexcept
    {
        return config.source == SourceType::Granular && config.grainUseIndex && region.granularInstrument
            ? 60 : region.rootNote;
    }

    [[nodiscard]] const PreparedRegion* granularRegion (
        const Voice& voice) const noexcept
    {
        if (voice.sample == nullptr || regions.empty())
            return voice.sample;
        if (config.grainUseIndex || config.grainIndexRouted)
        {
            const auto last = static_cast<double> (regions.size() - 1);
            return &regions[static_cast<std::size_t> (
                std::round (voice.granularSamplerIndex * last))];
        }
        std::size_t matches = 0;
        for (const auto& region : regions)
            if (voice.note >= region.lowNote && voice.note <= region.highNote
                && voice.velocity * 127.0F >= region.lowVelocity
                && voice.velocity * 127.0F <= region.highVelocity)
                ++matches;
        if (matches == 0)
            return voice.sample;
        const auto selected = std::min (
            matches - 1,
            static_cast<std::size_t> (
                std::round (voice.granularSamplerIndex
                    * static_cast<float> (matches - 1))));
        std::size_t match = 0;
        for (const auto& region : regions)
            if (voice.note >= region.lowNote && voice.note <= region.highNote
                && voice.velocity * 127.0F >= region.lowVelocity
                && voice.velocity * 127.0F <= region.highVelocity
                && match++ == selected)
                return &region;
        return voice.sample;
    }

    void startGrain (Voice& voice, double scanStep) noexcept
    {
        std::array<GrainRandom::Draw, grainsPerLaunch> draws {};
        if (voice.inPreset)
        {
            auto& slot = grainGenerators[static_cast<std::size_t> (&voice - voices.data())];
            const auto shared = 0.001F * GrainRandom::next (slot.settings);
            for (auto& draw : draws)
                draw = slot.grain (shared, voice.granularStartRandom);
        }
        std::array<Grain*, grainsPerLaunch> free {};
        std::size_t found = 0;
        for (auto& grain : voice.grains)
            if (grain.age >= grain.span && found < free.size())
                free[found++] = &grain;
        // Skip launches when all eight grain pairs are active.
        if (found < free.size())
            return;
        voice.firstGrain = false;
        // Each grain of the pair takes its own random pitch, direction, and start position.
        // The first grain reads the left sample channel and the second grain reads the right
        // channel. Stereo Width moves the first grain to the left and the second to the right.
        const auto width = voice.inPreset ? voice.granularStereoWidth : config.grainWidth;
        launchGrain (voice, *free[0], -width, scanStep, draws[0]);
        launchGrain (voice, *free[1], width, scanStep, draws[1]);
        free[0]->rightChannel = false;
        free[1]->rightChannel = true;
    }

    void launchGrain (Voice& voice, Grain& grain, float pan, double scanStep,
                      GrainRandom::Draw draw) const noexcept
    {
        const auto pitchRandom = voice.inPreset ? draw.pitch
            : noiseSample (voice.noiseState) + noiseBinWidth * 0.5F;
        const bool reverse = voice.inPreset
            ? draw.direction >= voice.granularDirection
            : config.grainDirection == GrainDirection::Reverse
                || (config.grainDirection == GrainDirection::Random
                    && noiseSample (voice.noiseState)
                        < 2.0F * config.grainReverseChance - 1.0F);
        const auto upper = 1.0F + voice.granularPitchRandom;
        double pitch = voice.inPreset ? interpolate (1.0F / upper, upper, pitchRandom)
            : std::exp2 (pitchRandom * std::log2 (1.0 + static_cast<double> (config.grainRandomDepth)));
        if (config.mpe.lfoPitch.weight != 0.0F)
        {
            // With Update Grain Pitch off, each launch keeps the current pitch through its window.
            const auto level = config.mpe.slideLfoLevel.apply (config.mpe.lfoLevel, voice.slideValue);
            const auto triangle = static_cast<float> (1.0 - 4.0 * std::abs (voice.lfoPhase - 0.5));
            const auto& route = config.mpe.lfoPitch;
            const auto value = evaluateModulationCurve (route.curve, 0.5F + 0.5F * level * triangle);
            pitch *= std::exp2 (4.0 * route.weight * (2.0F * value - 1.0F));
        }
        const auto& region = *granularRegion (voice);
        // A routed index can play a region other than the note-on region. Equator2 plays it at the same note pitch.
        const auto regionRatio = &region == voice.sample ? 1.0
            : region.sampleRate / voice.sample->sampleRate
                * std::exp2 ((static_cast<double> (config.pitchKeytracking
                                  ? granularRoot (*voice.sample) - granularRoot (region) : 0)
                              + region.pitchSemitones - voice.sample->pitchSemitones) / 12.0);
        const auto last = static_cast<double> (region.end - region.start - 1);
        const auto step = voice.sampleStep * pitch * regionRatio;
        const auto routedGrainRate = config.grainBpmSync
            ? granularRateHz (voice.granularRate, currentTempoBpm, true)
            : 1.0 + 99.0 * static_cast<double> (voice.granularRate);
        // Equator2 plays a window of one frame more than the grain size.
        const auto routedGrainSpan = std::max (
            2.0, (config.grainBpmSync
                ? grainSpanSeconds (voice.granularSize, routedGrainRate)
                : (0.1 + 15.9 * static_cast<double> (voice.granularSize))
                    / routedGrainRate)
                * sampleRate + 1.0);
        const auto voiceSpan = voice.inPreset ? routedGrainSpan : grainSpan;
        // The reverse lead is the nominal window length, independent of the read step.
        const auto travel = voice.inPreset
            ? std::min (last * 0.999, voiceSpan - 1.0)
            : std::min (last, step * voiceSpan);
        const auto range = last - travel;
        double offset = 0.0;
        if (voice.inPreset)
        {
            voice.grainScanRange = range;
            const auto start = voice.granularPosition * range;
            const auto jitter = (range - start) * draw.start;
            const bool negativeScan = scanStep < 0.0;
            auto base = start + voice.grainScanOffset + (negativeScan ? -jitter : jitter);
            // Wrap a negative scan before the grain reads. A positive overflow still skips the grain.
            if (negativeScan && base < 0.0 && range > 0.0)
                base = std::min (base + range + 1.0, range);
            if (base < 0.0 || base > range)
                return;
            offset = static_cast<float> (base + (reverse ? travel : 0.0));
        }
        else
        {
            auto start = config.grainPosition;
            const auto startRandom = config.grainStartRandomDepth;
            if (startRandom > 0.0F)
                start = interpolate (std::max (0.0F, start - startRandom),
                                     std::min (1.0F, start + startRandom),
                                     0.5F * (noiseSample (voice.grainStartSeed) + 1.0F));
            offset = start * range + (reverse ? travel : 0.0) + voice.grainScanOffset;
            if (offset < 0.0)
                offset += last + 1.0;
            else if (offset >= last + 1.0)
                offset -= last + 1.0;
        }
        const auto position = static_cast<double> (region.start) + offset;
        const auto available = reverse ? offset : last - offset;
        const auto span = available >= step * voiceSpan
            ? voiceSpan : std::floor (available / step);
        if (span < 2.0)
            return;
        const auto age = 1.0;
        voice.firstGrain = false;
        grain = {age, span, position, (reverse ? -pitch : pitch) * regionRatio, voice.sampleStep, pan, &region};
        if (voice.inPreset)
        {
            grain.length = span;
            grain.span = preset::grainWindowEnd (span, grainTilt (voice), minimumGrainRampFrames());
        }
    }

    [[nodiscard]] double grainTilt (const Voice& voice) const noexcept
    {
        return static_cast<double> (std::clamp (config.grainTilt + voice.sourceOffset, 0.0F, 1.0F));
    }

    // Equator2 2.0.11 gives each side of a grain window at least 48 frames at 48 kHz.
    [[nodiscard]] double minimumGrainRampFrames() const noexcept
    {
        return 0.001 * sampleRate;
    }

    StereoFrame renderGrains (Voice& voice, float ampLevel) noexcept
    {
        const auto grainPeak = grainTilt (voice);
        const auto grainShape = voice.inPreset
            ? voice.granularShape : config.grainShape;
        const auto bend = preset::grainWindowScale (grainShape);
        const auto bendGain = preset::grainWindowGain (bend);
        const auto noteGrainRate = voice.inPreset
            ? std::min (
                sampleRate,
                config.grainBpmSync
                    ? granularRateHz (voice.granularRate, currentTempoBpm, true)
                    : 1.0 + 99.0 * static_cast<double> (voice.granularRate))
            : grainRate;
        // Equator2 starts to divide by the overlap above two grains at a time.
        const auto gain = voice.inPreset
            ? 1.0F / std::clamp (static_cast<float> (
                    0.5 * (0.1 + 15.9 * static_cast<double> (voice.granularSize))),
                    1.0F, static_cast<float> (grainsPerVoice))
            : grainGain;
        const bool running = voice.active && noteGrainRate > 0.0;
        const bool launch = running && voice.grainClock <= 0.0;
        const auto scanStep = running
            ? 4.0 * (std::clamp ((voice.inPreset ? voice.granularScanRate : config.grainScanRate)
                                     + config.ampEnvelopeScan.offset (ampLevel), 0.0F, 1.0F) - 0.5)
            : 0.0;
        // Equator2 moves the scan before it starts a grain in the same frame.
        if (voice.inPreset && running)
            voice.grainScanOffset += scanStep;
        // The first grain starts after the silent onset. Later grains sound on the clock tick.
        const bool onTick = sampleRate >= 40000.0 && ! voice.firstGrain;
        if (launch && onTick)
            startGrain (voice, scanStep);
        StereoFrame output;
        for (auto& grain : voice.grains)
        {
            if (grain.age >= grain.span)
                continue;
            const auto& region = *grain.sample;
            const auto step = config.updateGrainPitch ? voice.sampleStep : grain.launchStep;
            // Equator2 tracks the phase in double but interpolates at a float frame index.
            const auto phase = grain.start + grain.age * (step * grain.pitch);
            const auto position = voice.inPreset ? static_cast<float> (phase) : phase;
            if (! (position >= static_cast<double> (region.start)
                   && position < static_cast<double> (region.end)))
            {
                grain.age = grain.span;
                continue;
            }

            const auto ramp = grain.length > 0.0
                ? preset::grainWindowRampFrames (grain.age, grain.length, grainPeak, minimumGrainRampFrames())
                : preset::grainWindowRamp (grain.age / grain.span, grainPeak);
            const auto window = preset::grainWindowValue (ramp, bend) * bendGain * gain;
            const auto frame = readFrames (region, position, false);
            const auto sample = grain.rightChannel ? frame.right : frame.left;
            // Each grain of a pair plays at half level. The pan moves level from one side to the
            // other and keeps the mid level.
            output.left += 0.5F * sample * (1.0F - grain.pan) * window;
            output.right += 0.5F * sample * (1.0F + grain.pan) * window;

            grain.age += 1.0;
        }

        if (running)
        {
            // Equator2 counts whole frames between free-running launches: one frame less than
            // the sample rate divided by the 32-bit Rate in Hz, rounded down.
            const bool wholeFrames = voice.inPreset && ! config.grainBpmSync;
            if (launch)
            {
                if (! onTick)
                    startGrain (voice, scanStep);
                // The first grain sounds one frame after its launch, so the next launch waits one
                // frame more.
                voice.grainClock += wholeFrames
                    ? std::max (1.0, std::floor (sampleRate / static_cast<double> (
                                         1.0F + 99.0F * voice.granularRate)) - 1.0) + (onTick ? 0.0 : 1.0)
                    : sampleRate;
            }
            // Count in rate units. Adding 16 / 48000 to a fraction can miss frame 3000.
            voice.grainClock -= wholeFrames ? 1.0 : noteGrainRate;
            if (config.mpe.lfoPitch.weight != 0.0F)
            {
                voice.lfoPhase += config.mpe.lfoHz / sampleRate;
                voice.lfoPhase -= std::floor (voice.lfoPhase);
            }
            if (voice.inPreset)
            {
                if (voice.grainScanRange > 0.0)
                {
                    const auto base = static_cast<double> (voice.granularPosition) * voice.grainScanRange
                        + voice.grainScanOffset;
                    if (base < 0.0)
                        voice.grainScanOffset += voice.grainScanRange + 1.0;
                    else if (base > voice.grainScanRange)
                        voice.grainScanOffset -= voice.grainScanRange + 1.0;
                }
            }
            else
            {
                voice.grainScanOffset += scanStep;
                const auto length = static_cast<double> (
                    voice.sample->end - voice.sample->start);
                if (std::abs (voice.grainScanOffset) >= length)
                    voice.grainScanOffset = std::fmod (voice.grainScanOffset, length);
            }
        }
        return output;
    }

    float renderCrackle (std::uint32_t& seed, float density) const noexcept
    {
        const auto uniform = noiseSample (seed);
        const auto threshold = interpolate (0.99875F, 0.96F, density);
        return std::abs (uniform) > threshold ? uniform * crackleGain : 0.0F;
    }

    StereoFrame projectNoise (
        float left, float right, float width) const noexcept
    {
        const auto mono = (left + right) * inverseSqrt2;
        return {interpolate (mono, left, width), interpolate (mono, right, width)};
    }

    StereoFrame renderPinkNoise (
        Voice& voice, NoiseGenerator& slot, const std::size_t noiseFrame) const noexcept
    {
        const auto toGrid = pinkGridFrames - noiseFrame % pinkGridFrames;
        if (! voice.pinkReady || toGrid == pinkGridFrames)
        {
            // The left channel takes this segment of the stream. The right channel takes the next one.
            voice.pinkLeft = slot;
            for (std::size_t i = 0; i < toGrid; ++i)
                (void) pinkSample (slot);
            voice.pinkRight = slot;
            for (std::size_t i = 0; i < toGrid; ++i)
                (void) pinkSample (slot);
            voice.pinkReady = true;
        }
        const auto left = pinkSample (voice.pinkLeft);
        const auto right = pinkSample (voice.pinkRight);
        const auto threshold = pinkGateMaximum * (1.0F - voice.noiseDensity);
        return projectNoise (std::abs (left) >= threshold ? left : 0.0F,
                             std::abs (right) >= threshold ? right : 0.0F,
                             voice.noiseWidth);
    }

    StereoFrame renderWhiteNoise (
        std::uint32_t& seed, float width, float density) const noexcept
    {
        auto left = noiseSample (seed);
        auto right = noiseSample (seed);
        const auto densitySquared = density * density;
        const auto threshold = 1.0F - densitySquared * densitySquared;
        if (threshold > 0.0F)
        {
            if (std::abs (left) <= threshold)
                left = 0.0F;
            if (std::abs (right) <= threshold)
                right = 0.0F;
        }
        return projectNoise (left, right, width);
    }

    StereoFrame renderWavetable (
        Voice& voice, bool audible, std::optional<float> phaseModulation) noexcept
    {
        StereoFrame output;
        auto pair = cycles;
        if (movingPosition && pair.first != nullptr)
        {
            const auto position = std::clamp (config.wavetablePosition + voice.sourceOffset, 0.0F, 1.0F);
            pair = wavetableBands.empty()
                ? selectCycles (config.wavetable->samples.data(), cycleLength, position)
                : selectCycles (wavetableBands.data(), bandStride, position);
        }
        for (int i = 0; i < voice.unison; ++i)
        {
            const auto index = static_cast<std::size_t> (i);
            const auto& oscillator = voice.oscillators[index];
            auto& phase = voice.phases[index];
            if (audible && pair.first != nullptr)
            {
                auto warped = phase;
                if (phaseModulation && *phaseModulation != 0.0F)
                {
                    warped = std::fmod (
                        phase + fmDepthCycles * static_cast<double> (*phaseModulation), 1.0);
                    if (warped < 0.0)
                        warped += 1.0;
                }
                if (config.wavetablePulse)
                {
                    const auto width = 1.0F - pulseHighTime (voice.wavetablePulseWidth);
                    const auto baseWidth = 1.0F - pulseHighTime (config.wavetablePulseWidth);
                    warped = width <= 0.0F ? baseWidth
                        : width >= 1.0F ? 0.0F
                        : warped < width
                            ? baseWidth * warped / width
                            : baseWidth + (1.0F - baseWidth)
                                * (warped - width) / (1.0F - width);
                }
                warped = warp (voice.symmetry, warped);
                const auto read = wavetableBands.empty() ? WavetableRead {} : voice.wavetableReads[index];
                const auto sampleAt = [&] (const float* cycle)
                {
                    const auto* wider = cycle + read.band * cycleLength;
                    auto sample = readCycle (wider, cycleLength, warped);
                    if (read.blend > 0.0F)
                        sample = interpolate (sample, readCycle (wider + cycleLength, cycleLength, warped), read.blend);
                    return sample;
                };
                auto sample = sampleAt (pair.first);
                if (pair.blend > 0.0F)
                    sample = interpolate (sample, sampleAt (pair.next), pair.blend);
                auto& dc = voice.wavetableDc[index];
                dc += wavetableDcStep * (sample - dc);
                if (voice.symmetry != 0.0F)
                    sample -= dc;
                if (phaseModulation)
                {
                    output.left += sample * singleWavetableGain;
                    output.right += sample * singleWavetableGain;
                }
                else
                {
                    output.left += sample * oscillator.left;
                    output.right += sample * oscillator.right;
                }
            }
            // Round the accumulated phase before the wrap.
            phase = static_cast<float> (phase + voice.phaseStep * oscillator.pitchRatio);
            if (phase >= 1.0)
                phase -= std::floor (phase);
        }
        return output;
    }

    double warp (float symmetry, double phase) const noexcept
    {
        if (symmetry == 0.0F)
            return phase;
        const auto kneePhase = 0.5 + 0.3 * static_cast<double> (symmetry);
        const auto kneeAddress = 0.5 - 0.3 * static_cast<double> (symmetry);
        if (phase <= kneePhase)
            return phase * kneeAddress / kneePhase;
        return kneeAddress
            + (phase - kneePhase) * (1.0 - kneeAddress) / (1.0 - kneePhase);
    }

    static std::unique_ptr<VoiceFilters> prepareFilters (const FilterConfig& config, double rate)
    {
        if (! config.enabled)
            return {};
        auto result = std::make_unique<VoiceFilters>();
        for (auto& filter : *result)
            filter.emplace (config, rate);
        return result;
    }

    // The first note on each voice after Equator2 loads the built-in Sine table plays at 1/4 gain
    // for one tick, then ramps to full gain at four ticks.
    [[nodiscard]] float sineWarmupGain (const Voice& voice) const noexcept
    {
        return sineWarmup[static_cast<std::size_t> (&voice - voices.data())].gain;
    }

    void advanceFrame() noexcept
    {
        if (++holdGridPosition >= holdGridFrames)
        {
            holdGridPosition = 0;
            for (auto& voice : voices)
                voice.levelTickHeld = voice.pluckTickHeld = voice.ampTickHeld = false;
        }
        if (! configuredBuiltInSine)
            return;
        sineProcessed = true;
        const auto tick = static_cast<std::size_t> (routedEnvelopeStep);
        for (auto& ramp : sineWarmup)
        {
            if (! ramp.position)
                continue;
            const auto frame = ramp.position++;
            if (frame >= 4 * tick)
                ramp = {};
            else if (frame >= tick)
            {
                if (frame % tick == 0)
                {
                    const auto target = 0.25F * static_cast<float> (frame / tick + 1);
                    ramp.step = (target - ramp.gain) / static_cast<float> (tick);
                    ramp.held = holdGridFrames - holdGridPosition < tick;
                }
                if (holdGridPosition == 0)
                    ramp.held = false;
                if (! ramp.held)
                    ramp.gain += ramp.step;
            }
        }
    }

    StereoFrame renderFilteredVoice (
        Voice& voice, bool audible, float ampLevel,
        std::optional<float> phaseModulation = {}) noexcept
    {
        auto frame = renderVoice (voice, audible, ampLevel, phaseModulation);
        if (lfoLevelTicks)
        {
            // Equator2 moves an LFO- or envelope-routed Source Level gain once per tick and ramps to it over
            // the tick. A tick that crosses the end of the block holds its gain until the block ends.
            const auto tick = std::max<std::size_t> (
                1, static_cast<std::size_t> (routedEnvelopeStep));
            if (voice.levelTickCountdown == 0)
            {
                const auto offset = envelopeLevelTicks
                    ? voice.levelTickOffset : voice.normalizedLevelOffset;
                const auto target = mixerGain (std::clamp (
                    normalizedLevel + offset, 0.0F, 1.0F));
                voice.levelTickStep = (target - voice.levelTickGain) / static_cast<float> (tick);
                voice.levelTickCountdown = tick;
                voice.levelTickHeld = holdGridFrames - holdGridPosition < tick;
                voice.levelTickTarget = voice.levelTickHeld ? -1.0F : target;
            }
            --voice.levelTickCountdown;
            if (! voice.levelTickHeld)
                voice.levelTickGain += voice.levelTickStep;
            // An envelope tick that does not hold ends exactly on its target.
            if (envelopeLevelTicks && voice.levelTickCountdown == 0 && voice.levelTickTarget >= 0.0F)
                voice.levelTickGain = voice.levelTickTarget;
            auto level = voice.levelTickGain * sineWarmupGain (voice);
            if (config.source == SourceType::Sampler && config.normalizeSample)
                level *= 3.9810717F;
            frame.left *= config.ringInput ? level : level * sourcePanGain (-voice.pan);
            frame.right *= config.ringInput ? level : level * sourcePanGain (voice.pan);
        }
        else if (voice.normalizedLevelOffset != 0.0F || voice.pan != config.pan)
        {
            auto level = mixerGain (std::clamp (
                normalizedLevel + voice.normalizedLevelOffset, 0.0F, 1.0F)) * sineWarmupGain (voice);
            if (config.source == SourceType::Sampler && config.normalizeSample)
                level *= 3.9810717F;
            frame.left *= config.ringInput ? level : level * sourcePanGain (-voice.pan);
            frame.right *= config.ringInput ? level : level * sourcePanGain (voice.pan);
        }
        else
        {
            const auto warmup = sineWarmupGain (voice);
            frame.left *= leftBaseGain * warmup;
            frame.right *= rightBaseGain * warmup;
        }
        if (config.source == SourceType::WavetableAsset && ! configuredBuiltInSine && voice.note <= 48
            && voice.samplesSinceNote < 4096)
        {
            const auto scale = [] (float sample)
            {
                return 0.90F + 0.08F * std::clamp (
                    std::abs (sample) / 0.14F, 0.0F, 1.0F);
            };
            frame.left *= scale (frame.left);
            frame.right *= scale (frame.right);
            ++voice.samplesSinceNote;
        }
        if (config.source == SourceType::WavetableAsset && ! configuredBuiltInSine && voice.note <= 48
            && sampleRate >= 40000.0)
            for (std::size_t filter = 0; filter < wavetableShape.size(); ++filter)
            {
                frame.left = static_cast<float> (wavetableShape[filter].process (
                    frame.left, voice.wavetableShape[filter * 2]));
                frame.right = static_cast<float> (wavetableShape[filter].process (
                    frame.right, voice.wavetableShape[filter * 2 + 1]));
            }
        if (filters)
        {
            auto& filter =
                *(*filters)[static_cast<std::size_t> (&voice - voices.data())];
            filter.modulateCutoff (voice.sourceFilterOffset);
            filter.modulateResonance (voice.sourceFilterResonance);
            filter.modulateDrive (voice.sourceFilterDrive);
            filter.modulateCombDelay (voice.sourceFilterCombDelay);
            filter.modulateCombMix (voice.sourceFilterCombMix);
            filter.modulateCombFeedback (voice.sourceFilterCombFeedback);
            filter.modulateWaveshaperBias (
                voice.sourceFilterWaveshaperBias);
            filter.modulateWaveshaperLevel (
                voice.sourceFilterWaveshaperLevel);
            filter.modulateToneHighpass (voice.sourceFilterToneHpf);
            filter.modulateToneLowpass (voice.sourceFilterToneLpf);
            filter.processBlock (&frame.left, &frame.right, 1);
        }
        return frame;
    }

    void prepareWavetableShapeFilters() noexcept
    {
        wavetableShape[0] = detail::Biquad (
            detail::BiquadResponse::Peaking,
            detail::frequencyAngle (17.0, sampleRate), 1.414, -0.3);
        wavetableShape[1] = detail::Biquad (
            detail::BiquadResponse::Peaking,
            detail::frequencyAngle (33.0, sampleRate), 1.414, 0.69);
    }

    StereoFrame renderVoice (
        Voice& voice, bool audible, float ampLevel,
        std::optional<float> phaseModulation = {}) noexcept
    {
        float mono = 0.0F;
        switch (config.source)
        {
        case SourceType::Sampler:
        {
            auto frame = voice.sample != nullptr && ! voice.sampleEnded ? renderSample (voice) : StereoFrame {};
            for (std::size_t i = 0; i < voice.layerCount; ++i)
            {
                const auto layer = renderLayer (voice.layers[i]);
                frame.left += layer.left;
                frame.right += layer.right;
            }
            return frame;
        }
        case SourceType::Granular:
            return voice.sample != nullptr ? renderGrains (voice, ampLevel) : StereoFrame {};
        case SourceType::Noise:
        {
            voice.phases[0] = std::fmod (voice.phases[0] + voice.phaseStep, 1.0);
            const auto noiseFrame = voice.noiseFrames++;
            if (! audible)
                return {};
            // The generator belongs to the voice slot. It keeps its position across notes.
            auto& slot = noiseGenerators[static_cast<std::size_t> (&voice - voices.data())];
            if (config.noiseType == NoiseType::White)
                return renderWhiteNoise (slot.seed, voice.noiseWidth, voice.noiseDensity);
            if (config.noiseType == NoiseType::Pink)
                return renderPinkNoise (voice, slot, noiseFrame);
            if (voice.crackleFrames++ < crackleStartupFrames)
                return {};
            const auto left = renderCrackle (slot.seed, voice.noiseDensity);
            const auto right = renderCrackle (slot.seed, voice.noiseDensity);
            return projectNoise (left, right, voice.noiseWidth);
        }
        case SourceType::WavetableAsset:
            return renderWavetable (voice, audible, phaseModulation);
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
    static constexpr auto bandStride = (wavetableBandSteps.size() + 1) * storedCycleSize;
    CyclePair cycles;
    bool movingPosition = false;
    bool legacyPulse = false;
    std::size_t cycleLength = 0;
    std::vector<float> wavetableBands;
    std::vector<float> pulseCycle;
    std::vector<RuntimeModulationRoute> noteRoutes;
    std::array<bool, runtimeDestinationCount> ampRoutes {};
    std::array<bool, runtimeDestinationCount> dynamicRoutes {};
    std::array<bool, runtimeDestinationCount> sampleEnvelopeRoutes {};
    bool lfoLevelTicks = false;
    // Equator2 holds a tick that crosses the end of a 512-frame host block. Solstice uses a fixed
    // 512-frame grid from the processor start, so any host block size gives the same output.
    static constexpr std::size_t holdGridFrames = 512;
    std::size_t holdGridPosition = 0;
    bool envelopeLevelTicks = false;
    // Frames into the first note on each voice after configure for the built-in Sine table.
    // 0 means not started.
    struct SineWarmup
    {
        std::size_t position = 0;
        float gain = 1.0F;
        float step = 0.0F;
        bool held = false;
    };
    std::array<SineWarmup, voiceCount> sineWarmup {};
    std::array<bool, voiceCount> sineWarmupPending {};
    bool configuredBuiltInSine = false;
    bool sineProcessed = false;
    RuntimeRouteGroups routeGroups;
    using RouteCache = std::array<std::array<RuntimeRouteCache::Entry,
        runtimeDestinationCount + 6>, voiceCount>;
    std::unique_ptr<RouteCache> routeCache;
    std::uint64_t routeGeneration = 1;
    Voice* routeVoice = nullptr;
    void clearRouteCache() noexcept
    {
        for (auto& voice : *routeCache)
            for (auto& entry : voice)
                entry = {};
    }
    void invalidateRoutes() noexcept
    {
        if (++routeGeneration == 0)
            ++routeGeneration;
    }
    bool movingUnison = false;
    double grainRate = 0.0;
    double grainSpan = 0.0;
    float grainGain = 1.0F;
    double sampleRate = defaultSampleRate;
    double portamentoDriveRate = 0.0;
    double portamentoSpeedRate = 0.0;
    double routedEnvelopeStep = routedReleaseStepSeconds * defaultSampleRate;
    std::array<double, 128> phaseSteps {};
    std::array<double, 128> noteFrequencies {};
    std::array<float, wavetableSize> sineTable {};
    std::array<float, wavetableSize> sawTable {};
    std::array<Voice, voiceCount> voices {};
    std::array<GrainRandom, voiceCount> grainGenerators {};
    std::array<NoiseGenerator, voiceCount> noiseGenerators = []
    {
        std::array<NoiseGenerator, voiceCount> generators {};
        generators.fill (noiseSlotGenerator (0));
        return generators;
    }();
    std::size_t pinkGridFrames = 109;
    bool noiseSegmentPending = false;
    std::array<int, 16> channelSlide {};
    std::array<float, 16> channelGlide {};
    std::array<float, 16> channelGlobalBend {};
    float presetBendRange = 48.0F;
    int globalBendRange = 12;
    std::array<float, 16> channelPress {};
    std::unique_ptr<VoiceFilters> filters;
    std::array<detail::Biquad, 2> wavetableShape;
    std::array<float, 5> performanceValues {};
    double currentTempoBpm = 120.0;
    float leftBaseGain = 0.0F;
    float rightBaseGain = 0.0F;
    float normalizedLevel = 0.0F;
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

void SourceProcessor::beginPresetBlock (
    const std::array<float, 5>& performance, const double tempoBpm,
    const int bendRange, const int globalRange) noexcept
{
    impl->beginPresetBlock (performance, tempoBpm, bendRange, globalRange);
}

void SourceProcessor::processPresetEvent (
    const MidiEvent& event, const bool hasRoutes, const bool routedAttack) noexcept
{
    impl->processPresetEvent (event, hasRoutes, routedAttack);
}

std::array<SourceVoiceFrame, mpeVoiceCount> SourceProcessor::renderPresetFrame (
    const SourceOutputModulation& modulation, bool hasRoutes,
    const std::array<VoiceModulationFrame, mpeVoiceCount>& noteValues,
    const std::array<
        const std::array<SourceVoiceFrame, mpeVoiceCount>*, 2>& fmSources) noexcept
{
    return impl->renderPresetFrame (modulation, hasRoutes, noteValues, fmSources);
}

bool SourceProcessor::voiceSnapshot (
    const std::size_t voice, MpeVoiceSnapshot& output) const noexcept
{
    return impl->voiceSnapshot (voice, output);
}

void SourceProcessor::stopPresetVoice (const std::size_t voice) noexcept
{
    impl->stopPresetVoice (voice);
}

bool SourceProcessor::presetVoiceEnvelopeEnded (const std::size_t voice) const noexcept
{
    return impl->presetVoiceEnvelopeEnded (voice);
}

float SourceProcessor::presetAmpEnvelope (const std::size_t voice) const noexcept
{
    return impl->presetAmpEnvelope (voice);
}

std::optional<float> SourceProcessor::presetFilterCutoff (
    const std::size_t voice) const noexcept
{
    return impl->presetFilterCutoff (voice);
}

std::optional<float> SourceProcessor::presetFilterResonance (
    const std::size_t voice) const noexcept
{
    return impl->presetFilterResonance (voice);
}

std::optional<float> SourceProcessor::presetFilterDrive (
    const std::size_t voice) const noexcept
{
    return impl->presetFilterDrive (voice);
}

std::optional<float> SourceProcessor::presetLevelPosition (
    const std::size_t voice) const noexcept
{
    return impl->presetLevelPosition (voice);
}

std::optional<float> SourceProcessor::presetPanPosition (
    const std::size_t voice) const noexcept
{
    return impl->presetPanPosition (voice);
}

std::optional<float> SourceProcessor::presetWavetablePosition (
    const std::size_t voice) const noexcept
{
    return impl->presetWavetablePosition (voice);
}

std::optional<float> SourceProcessor::presetWavetableSymmetry (
    const std::size_t voice) const noexcept
{
    return impl->presetWavetableSymmetry (voice);
}

void SourceProcessor::adoptPresetVoices (
    const SourceProcessor* same, const std::array<const SourceProcessor*, 6>& peers) noexcept
{
    std::array<const Impl*, 6> peerImpls {};
    for (std::size_t i = 0; i < peers.size(); ++i)
        peerImpls[i] = peers[i] != nullptr ? peers[i]->impl.get() : nullptr;
    impl->adoptPresetVoices (same != nullptr ? same->impl.get() : nullptr, peerImpls);
}

} // namespace solstice::synth
