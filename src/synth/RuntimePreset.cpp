#include "RuntimePreset.h"
#include "MpeSlide.h"
#include "Preset.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace solstice::synth
{
namespace
{
constexpr std::array<std::string_view, 5> busNames {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"};
constexpr std::size_t outputStart = 2;
constexpr std::size_t performanceControlCount = 5;
constexpr std::array<double, 17> multiModSyncBeats {
    1.0 / 128.0, 1.0 / 96.0, 1.0 / 64.0, 1.0 / 48.0, 1.0 / 32.0,
    1.0 / 24.0, 1.0 / 16.0, 1.0 / 12.0, 1.0 / 8.0, 1.0 / 6.0,
    1.0 / 4.0, 1.0 / 3.0, 1.0 / 2.0, 2.0 / 3.0, 1.0, 1.5, 2.0};

using Parameters = std::unordered_map<std::string_view, std::string_view>;

// A compile on one thread records the parameter IDs that it reads in each open log.
struct ParameterReadLog
{
    ParameterReadLog* outer = nullptr;
    std::uint64_t hash = 14695981039346656037ULL;
    std::vector<std::string>* names = nullptr;
};

thread_local ParameterReadLog* parameterReads = nullptr;

class ScopedParameterReads
{
public:
    explicit ScopedParameterReads (ParameterReadLog& log) noexcept
        : log_ (log)
    {
        log_.outer = parameterReads;
        parameterReads = &log_;
    }

    ~ScopedParameterReads()
    {
        parameterReads = log_.outer;
    }

    ScopedParameterReads (const ScopedParameterReads&) = delete;
    ScopedParameterReads& operator= (const ScopedParameterReads&) = delete;

private:
    ParameterReadLog& log_;
};

void hashText (std::uint64_t& hash, std::string_view text) noexcept
{
    for (const auto character : text)
    {
        hash ^= static_cast<unsigned char> (character);
        hash *= 1099511628211ULL;
    }
    hash ^= 0xFFU;
    hash *= 1099511628211ULL;
}

void recordRead (std::string_view name, const std::string_view* token)
{
    for (auto* log = parameterReads; log != nullptr; log = log->outer)
    {
        hashText (log->hash, name);
        hashText (log->hash, token != nullptr ? *token : std::string_view {"\x01"});
        if (log->names != nullptr)
            log->names->emplace_back (name);
    }
}

std::optional<std::size_t> macroSourceIndex (const std::string_view source)
{
    constexpr std::string_view prefix {"Macro:"};
    if (source.size() != prefix.size() + 1
        || source.substr (0, prefix.size()) != prefix)
        return std::nullopt;
    const auto index = static_cast<std::size_t> (
        source.back() - '0');
    return index < performanceControlCount
        ? std::optional<std::size_t> {index}
        : std::nullopt;
}

std::optional<double> parsedNumber (std::string_view token)
{
    const auto end = token.data() + token.size();
    double value = 0.0;
    const auto result = std::from_chars (token.data(), end, value, std::chars_format::fixed);
    if (result.ec == std::errc {} && result.ptr == end && std::isfinite (value))
        return value;
    return std::nullopt;
}

enum class CurveConversion
{
    None,
    AbsoluteToRelative,
    RelativeToAbsolute
};

template <typename StoredPoints>
ModulationCurveResult compileStoredCurve (
    const StoredPoints& stored, const float minimum, const float maximum,
    const CurveConversion conversion = CurveConversion::None) noexcept
{
    if (stored.size() > maxCurvePoints)
        return {{}, ModulationCurveError::TooManyPoints};
    std::array<ModulationCurveInput, maxCurvePoints> points {};
    std::optional<double> previousX;
    for (std::size_t point = 0; point < stored.size(); ++point)
    {
        const auto& node = stored[point];
        auto x = parsedNumber (node.x.value);
        auto y = parsedNumber (node.y.value);
        const auto coefficient = node.coef
            ? parsedNumber (node.coef->value)
            : std::optional<double> {0.0};
        if (! x || ! y || ! coefficient)
            return {{}, ModulationCurveError::InvalidCoordinate};
        if (conversion == CurveConversion::AbsoluteToRelative)
        {
            *x = 2.0 * *x - 1.0;
            *y = 2.0 * *y - 1.0;
        }
        else if (conversion == CurveConversion::RelativeToAbsolute)
        {
            *x = (*x + 1.0) * 0.5;
            *y = (*y + 1.0) * 0.5;
        }
        if (*x < minimum || *x > maximum || *y < minimum || *y > maximum)
            return {{}, ModulationCurveError::InvalidCoordinate};
        if (*coefficient < -1.0 || *coefficient > 1.0)
            return {{}, ModulationCurveError::UnsupportedCoefficient};
        if (previousX && *x < *previousX)
            return {{}, ModulationCurveError::UnorderedPoints};
        previousX = *x;
        points[point] = {
            static_cast<float> (*x),
            static_cast<float> (*y),
            static_cast<float> (*coefficient)
        };
    }
    return compileModulationCurve (points.data(), stored.size(), minimum, maximum);
}

double number (const Parameters& parameters, const std::string& name, double fallback = 0.0)
{
    const auto entry = parameters.find (name);
    if (parameterReads != nullptr)
        recordRead (name, entry == parameters.end() ? nullptr : &entry->second);
    if (entry == parameters.end())
        return fallback;
    const auto token = entry->second;
    return preset::parseStoredNumber (token).value_or (fallback);
}

bool hasSolo (const RuntimePreset& preset) noexcept
{
    return std::any_of (preset.sources.begin(), preset.sources.end(), [] (const RuntimeSource& source)
    {
        return source.enabled && ! source.muted && source.solo;
    });
}

bool hasSend (const RuntimePreset& preset, std::size_t index, bool soloActive) noexcept
{
    const auto& source = preset.sources[index];
    if (! source.enabled || source.muted || (soloActive && ! source.solo))
        return false;
    bool levelCanSound = source.config.level > 0.0F;
    auto maximumAmpEnvelope = source.config.envelopeLevel;
    for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
    {
        const auto& modulation = preset.modulationRoutes[route];
        const auto sourceLevel = modulation.destination == RuntimeModulationDestination::SourceLevel
                              && modulation.target == index;
        if (! sourceLevel && modulation.destination != RuntimeModulationDestination::AmpEnvelopeLevel)
            continue;
        auto routeMaximum = 0.0F;
        for (std::size_t point = 0; point < modulation.curve.pointCount; ++point)
            routeMaximum = std::max (
                routeMaximum,
                modulation.weight * modulation.curve.points[point].y);
        if (sourceLevel)
        {
            levelCanSound |= routeMaximum > 0.0F
                || (modulation.source == RuntimeModulationSource::Randomise
                    || modulation.source == RuntimeModulationSource::MultiMod
                    || modulation.source == RuntimeModulationSource::FlipFlop)
                    && std::abs (modulation.weight) > 0.0F;
            continue;
        }
        maximumAmpEnvelope = std::max (
            maximumAmpEnvelope,
            std::clamp (
                source.config.envelopeLevel + routeMaximum, 0.0F, 1.0F));
        const auto& curve = preset.mpeCurves.strike[0];
        const auto addStrike = [&] (float strike)
        {
            const auto expression = std::clamp (
                evaluateModulationCurve (curve, strike), 0.0F, 1.0F);
            maximumAmpEnvelope = std::max (
                maximumAmpEnvelope,
                std::clamp (source.config.envelopeLevel
                    + evaluateModulationRoute (
                        modulation.curve,
                        modulation.weight,
                        expression),
                    0.0F, 1.0F));
        };
        addStrike (0.0F);
        addStrike (1.0F);
        for (std::size_t point = 0; point < curve.pointCount; ++point)
            addStrike (curve.points[point].x);
    }
    if (! levelCanSound)
        return false;
    const auto outputCanSound = [&preset, maximumAmpEnvelope] (std::size_t output)
    {
        if (preset.outputGains[output] > 0.0F)
            return true;
        for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
        {
            const auto& modulation = preset.modulationRoutes[route];
            if (modulation.destination != static_cast<RuntimeModulationDestination> (output))
                continue;
            if (modulation.source != RuntimeModulationSource::AmpEnvelope
                && std::abs (modulation.weight) > 0.0F)
                return true;
            if (modulation.source != RuntimeModulationSource::AmpEnvelope)
                continue;
            const auto maximumInput = maximumAmpEnvelope;
            if (evaluateModulationRoute (modulation.curve, modulation.weight, maximumInput) > 0.0F)
                return true;
            for (const auto& point : modulation.curve.points)
                if (point.x <= maximumInput
                    && evaluateModulationRoute (
                           modulation.curve, modulation.weight, std::max (0.0F, point.x)) > 0.0F)
                    return true;
        }
        return false;
    };
    const auto laneMuted = [&preset] (std::size_t lane)
    {
        const auto first = preset.effects.slots.begin() + lane * 6;
        return std::any_of (first, first + 6, [] (const EffectSlotConfig& slot)
        {
            return slot.enabled && slot.type == EffectType::UtilityGain && slot.utilityGain == 0.0F;
        });
    };
    const auto outputReachable = [&] (std::size_t input)
    {
        if (! outputCanSound (input))
            return false;
        if (input == 2 || preset.effects.bypass)
            return true;
        return ! laneMuted (input)
            && (input != 0 || preset.effects.routing != EffectRouting::Mixed || ! laneMuted (1));
    };
    const auto sourceSendCanSound = [&preset, index] (std::size_t bus)
    {
        if (preset.sources[index].sends[bus] > 0.0F)
            return true;
        for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
        {
            const auto& modulation = preset.modulationRoutes[route];
            if (modulation.destination == RuntimeModulationDestination::SourceSend
                && modulation.target == index && modulation.parameter == bus
                && std::abs (modulation.weight) > 0.0F)
                return true;
        }
        return false;
    };
    const bool first = sourceSendCanSound (0);
    const bool second = sourceSendCanSound (1);
    std::array<bool, 2> filterOutputs {};
    switch (preset.filterRouting)
    {
        case FilterRouting::Serial: filterOutputs = {first, false}; break;
        case FilterRouting::Parallel: filterOutputs = {first, second}; break;
        case FilterRouting::Summed: filterOutputs = {first || second, false}; break;
        case FilterRouting::Mixed: filterOutputs = {first, first || second}; break;
    }
    for (std::size_t i = 0; i < filterOutputs.size(); ++i)
    {
        if (! filterOutputs[i])
            continue;
        for (std::size_t input = 0; input < preset.filterSends[i].size(); ++input)
        {
            bool sendCanSound = preset.filterSends[i][input] > 0.0F;
            if (i == 0)
            {
                for (std::size_t route = 0;
                     route < preset.modulationRouteCount && ! sendCanSound;
                     ++route)
                {
                    const auto& modulation = preset.modulationRoutes[route];
                    if (modulation.destination
                            != RuntimeModulationDestination::Filter1Send
                        || modulation.parameter != input)
                        continue;
                    sendCanSound = std::abs (modulation.weight) > 0.0F
                        && (modulation.source == RuntimeModulationSource::Randomise
                            || modulation.source == RuntimeModulationSource::MultiMod
                            || modulation.source == RuntimeModulationSource::FlipFlop)
                        || std::any_of (
                        modulation.curve.points.begin(),
                        modulation.curve.points.begin()
                            + modulation.curve.pointCount,
                        [weight = modulation.weight] (const ModulationCurveInput& point)
                        {
                            return weight * point.y > 0.0F;
                        });
                }
            }
            if (sendCanSound && outputReachable (input))
                return true;
        }
    }
    for (std::size_t input = 0; input < preset.outputGains.size(); ++input)
        if (sourceSendCanSound (outputStart + input) && outputReachable (input))
            return true;
    return false;
}

bool compileSource (RuntimeSource& source, const Parameters& parameters, std::size_t index)
{
    const auto prefix = "Source " + std::to_string (index + 1) + " ";
    const auto raw = [&] (std::string_view field, double fallback = 0.0)
    {
        return number (parameters, prefix + std::string (field), fallback);
    };
    const auto unit = [&] (std::string_view field, double fallback = 0.0)
    {
        return static_cast<float> (std::clamp (raw (field, fallback), 0.0, 1.0));
    };

    source.enabled = raw ("Enabled") > 0.5;
    source.muted = raw ("Mute") > 0.5;
    source.solo = raw ("Solo") > 0.5;
    source.coarseSemitones = static_cast<float> (std::round (48.0 * std::clamp (raw ("Coarse"), -1.0, 1.0)));
    const auto fine = std::clamp (raw ("Fine"), -1.0, 1.0);
    source.fineCents = static_cast<float> (99.0 * fine * fine * fine);
    auto& config = source.config;
    config.fineValue = static_cast<float> (fine);
    config.pitchSemitones = source.coarseSemitones + 0.01F * source.fineCents;
    config.pitchKeytracking = raw ("Pitch Keytracking Enabled", 1.0) > 0.5;
    config.pan = static_cast<float> (std::clamp (raw ("Pan"), -1.0, 1.0));
    config.performance.normalizedLevel = unit ("Level", index == 0 ? 0.659695 : 0.661516);
    config.level = mixerGain (config.performance.normalizedLevel);
    for (std::size_t i = 0; i < source.sends.size(); ++i)
    {
        source.sendValues[i] = unit ("to " + std::string (busNames[i]) + " Mixer Gain");
        source.sends[i] = source.sendValues[i];
    }

    const auto type = raw ("Type");
    if (type == static_cast<int> (preset::SourceType::Wavetable))
    {
        config.source = SourceType::WavetableAsset;
        config.wavetablePosition = unit ("Wavetable Position", raw ("Oscillator Wavetable Position"));
        config.wavetableMorph = raw ("Wavetable Morph", 1.0) > 0.5;
        config.wavetableSymmetry = static_cast<float> (std::clamp (raw ("Wavetable Symmetry"), -1.0, 1.0));
        config.wavetableUnison = static_cast<int> (std::round (9.0F * unit ("Wavetable Unison"))) + 1;
        config.wavetableDetune = unit ("Wavetable Detune", 0.1);
        config.wavetableStereoSpread = unit ("Wavetable Stereo Spread");
    }
    else if (type == static_cast<int> (preset::SourceType::Sampler))
    {
        config.source = SourceType::Sampler;
        config.sampleStartOffset = unit ("Sampler Start Offset");
        config.normalizeSample = raw ("Sampler Normalisation Gain") > 0.5;
    }
    else if (type == static_cast<int> (preset::SourceType::Noise))
    {
        config.source = SourceType::Noise;
        const auto colour = raw ("Noise Type", 1.0);
        config.noiseType = colour == 0.0 ? NoiseType::White
                       : colour == 2.0 ? NoiseType::Crackle : NoiseType::Pink;
        config.noiseWidth = unit ("Noise Width", 0.5);
        config.noiseDensity = unit ("Noise Density", 1.0);
    }
    else if (type == static_cast<int> (preset::SourceType::Granular))
    {
        config.source = SourceType::Granular;
        config.grainPosition = unit ("Granular Position");
        config.grainScanRate = unit ("Granular Scan Rate", 0.5);
        config.performance.normalizedRate = unit ("Granular Rate", 15.0 / 99.0);
        config.performance.normalizedSize = unit ("Granular Grain Size", 7.9 / 15.9);
        config.grainRateHz = 1.0F + 99.0F * config.performance.normalizedRate;
        const auto spanInIntervals = 0.1F + 15.9F * config.performance.normalizedSize;
        config.grainSizeSeconds = spanInIntervals / config.grainRateHz;
        config.grainTilt = unit ("Granular Grain Tilt", 0.5);
        config.grainShape = unit ("Granular Grain Shape", 0.5);
        config.grainRandomDepth = unit ("Granular Pitch Random Depth");
        config.updateGrainPitch = unit ("Granular Update Grain Pitch") > 0.5F;
        config.grainStartRandomDepth = unit ("Granular Start Position Random Depth", 0.1);
        config.grainWidth = unit ("Granular Stereo Width", 1.0);
        config.grainReverseChance = 1.0F - unit ("Granular Grain Direction", 0.5);
        config.grainDirection = config.grainReverseChance == 0.0F ? GrainDirection::Forward
                              : config.grainReverseChance == 1.0F ? GrainDirection::Reverse
                              : GrainDirection::Random;
    }
    else
        return false;
    return true;
}

std::optional<RuntimeModulationDestination> outputDestination (
    std::string_view destination) noexcept
{
    if (destination == "Output Mixer Gain:0")
        return RuntimeModulationDestination::OutputFx1;
    if (destination == "Output Mixer Gain:1")
        return RuntimeModulationDestination::OutputFx2;
    if (destination == "Output Mixer Gain:2")
        return RuntimeModulationDestination::OutputDry;
    return std::nullopt;
}

std::optional<std::size_t> slotDestination (
    std::string_view destination, std::string_view suffix, std::string_view prefix = "Source ") noexcept
{
    if (destination.size() <= prefix.size() + suffix.size()
        || destination.substr (0, prefix.size()) != prefix
        || destination.substr (destination.size() - suffix.size()) != suffix)
        return std::nullopt;
    const auto numberText = destination.substr (
        prefix.size(), destination.size() - prefix.size() - suffix.size());
    if (numberText.size() > 2 || numberText.front() == '0')
        return std::nullopt;
    unsigned slot = 0;
    const auto end = numberText.data() + numberText.size();
    const auto parsed = std::from_chars (numberText.data(), end, slot);
    if (parsed.ec != std::errc {} || parsed.ptr != end || slot > (prefix == "Effect " ? 12U : 6U))
        return std::nullopt;
    return slot - 1;
}

struct IndexedSource
{
    RuntimeModulationSource kind;
    std::size_t target;
};

std::optional<IndexedSource> indexedSource (std::string_view source) noexcept
{
    const auto indexed = [] (std::string_view text, std::string_view prefix,
                            std::size_t maximum)
        -> std::optional<std::size_t>
    {
        constexpr std::string_view suffix {":0"};
        if (text.size() <= prefix.size() + suffix.size()
            || text.substr (0, prefix.size()) != prefix
            || text.substr (text.size() - suffix.size()) != suffix)
            return std::nullopt;
        unsigned instance = 0;
        const auto number = text.substr (
            prefix.size(), text.size() - prefix.size() - suffix.size());
        if (number.empty() || number.front() == '0')
            return std::nullopt;
        const auto end = number.data() + number.size();
        const auto parsed = std::from_chars (number.data(), end, instance);
        if (parsed.ec != std::errc {} || parsed.ptr != end
            || instance == 0 || instance > maximum)
            return std::nullopt;
        return static_cast<std::size_t> (instance - 1);
    };
    if (const auto key = indexed (source, "Keytracking ", 4))
        return IndexedSource {RuntimeModulationSource::Keytracking, *key};
    if (const auto random = indexed (source, "Note On Randomise ", 4))
        return IndexedSource {RuntimeModulationSource::Randomise, *random};
    if (const auto multi = indexed (source, "Multi-mod ", 2))
        return IndexedSource {RuntimeModulationSource::MultiMod, *multi};
    if (const auto flip = indexed (source, "Note On Flip Flop ", 1))
        return IndexedSource {RuntimeModulationSource::FlipFlop, *flip};
    return std::nullopt;
}

std::optional<IndexedSource> indexedAmpSource (std::string_view source) noexcept
{
    if (const auto macro = macroSourceIndex (source))
        return IndexedSource {
            static_cast<RuntimeModulationSource> (
                static_cast<int> (RuntimeModulationSource::Macro1) + *macro),
            0};
    if (source == "Glidetracking:0")
        return IndexedSource {RuntimeModulationSource::Glide, 4};
    const auto indexed = [] (std::string_view text, std::string_view prefix,
                            std::size_t maximum)
        -> std::optional<std::size_t>
    {
        constexpr std::string_view suffix {":0"};
        if (text.size() <= prefix.size() + suffix.size()
            || text.substr (0, prefix.size()) != prefix
            || text.substr (text.size() - suffix.size()) != suffix)
            return std::nullopt;
        unsigned instance = 0;
        const auto number = text.substr (
            prefix.size(), text.size() - prefix.size() - suffix.size());
        const auto end = number.data() + number.size();
        if (number.empty() || number.front() == '0')
            return std::nullopt;
        const auto parsed = std::from_chars (number.data(), end, instance);
        if (parsed.ec != std::errc {} || parsed.ptr != end
            || instance == 0 || instance > maximum)
            return std::nullopt;
        return static_cast<std::size_t> (instance - 1);
    };
    if (const auto strike = indexed (source, "Strike ", 4))
        return IndexedSource {RuntimeModulationSource::Strike, *strike};
    if (const auto glide = indexed (source, "Glide ", 4))
        return IndexedSource {RuntimeModulationSource::Glide, *glide};
    if (const auto slide = indexed (source, "Slide ", 4))
        return IndexedSource {RuntimeModulationSource::Slide, *slide};
    if (const auto press = indexed (source, "Press ", 4))
        return IndexedSource {RuntimeModulationSource::Press, *press};
    if (const auto lift = indexed (source, "Lift ", 4))
        return IndexedSource {RuntimeModulationSource::Lift, *lift};
    if (const auto envelope = indexed (source, "Envelope ", 5))
    {
        if (*envelope >= 1)
            return IndexedSource {RuntimeModulationSource::Envelope, *envelope - 1};
        return std::nullopt;
    }
    if (const auto lfo = indexed (source, "LFO ", 5))
        return IndexedSource {RuntimeModulationSource::Lfo, *lfo};
    if (const auto math = indexed (source, "Math ", 4))
        return IndexedSource {RuntimeModulationSource::Math, *math};
    return indexedSource (source);
}

std::optional<RuntimeModulationDestination> ampDestination (
    const std::string_view destination) noexcept
{
    if (destination == "Amp Envelope:0")
        return RuntimeModulationDestination::AmpAttack;
    if (destination == "Amp Envelope:2")
        return RuntimeModulationDestination::AmpEnvelopeSustain;
    if (destination == "Amp Envelope:3")
        return RuntimeModulationDestination::AmpEnvelopeRelease;
    if (destination == "Amp Envelope:4")
        return RuntimeModulationDestination::AmpEnvelopeLevel;
    return std::nullopt;
}

std::optional<std::pair<std::size_t, std::size_t>> mixerDestination (
    std::string_view destination, std::string_view prefix,
    std::size_t slotMaximum, std::size_t parameterMaximum) noexcept
{
    if (destination.substr (0, std::min (prefix.size(), destination.size())) != prefix)
        return std::nullopt;
    const auto middle = destination.find (" Mixer Gain:", prefix.size());
    if (middle == std::string_view::npos)
        return std::nullopt;
    unsigned slot = 0;
    unsigned parameter = 0;
    const auto slotText = destination.substr (
        prefix.size(), middle - prefix.size());
    const auto parameterText = destination.substr (
        middle + std::string_view (" Mixer Gain:").size());
    if (slotText.empty() || slotText.front() == '0'
        || parameterText.size() != 1
        || parameterText.front() < '0' || parameterText.front() > '9')
        return std::nullopt;
    const auto slotEnd = slotText.data() + slotText.size();
    const auto parameterEnd = parameterText.data() + parameterText.size();
    const auto parsedSlot = std::from_chars (slotText.data(), slotEnd, slot);
    const auto parsedParameter = std::from_chars (
        parameterText.data(), parameterEnd, parameter);
    if (parsedSlot.ec != std::errc {} || parsedSlot.ptr != slotEnd
        || parsedParameter.ec != std::errc {}
        || parsedParameter.ptr != parameterEnd
        || slot == 0 || slot > slotMaximum
        || parameter >= parameterMaximum)
        return std::nullopt;
    return std::pair {static_cast<std::size_t> (slot - 1),
                      static_cast<std::size_t> (parameter)};
}

bool validRouteDestinationInstance (const std::string_view destination)
{
    const auto colon = destination.rfind (':');
    if (colon == std::string_view::npos)
        return false;
    const auto module = destination.substr (0, colon);
    const auto valid = [&module] (
        std::string_view prefix, std::string_view suffix,
        unsigned first, unsigned last)
    {
        if (module.size() <= prefix.size() + suffix.size()
            || module.substr (0, prefix.size()) != prefix
            || module.substr (module.size() - suffix.size()) != suffix)
            return false;
        const auto text = module.substr (
            prefix.size(), module.size() - prefix.size() - suffix.size());
        unsigned instance = 0;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars (text.data(), end, instance);
        return parsed.ec == std::errc {} && parsed.ptr == end
            && instance >= first && instance <= last;
    };
    if (module.substr (0, 7) == "Source ")
        return valid ("Source ", " Mixer Gain", 1, 6)
            || valid ("Source ", " Filter", 1, 6)
            || valid ("Source ", "", 1, 6);
    if (module.substr (0, 7) == "Filter ")
        return valid ("Filter ", " Mixer Gain", 1, 2)
            || valid ("Filter ", "", 1, 2);
    if (module.substr (0, 7) == "Effect ")
        return valid ("Effect ", "", 1, 12);
    if (module.substr (0, 9) == "Envelope ")
        return valid ("Envelope ", "", 2, 5);
    if (module.substr (0, 4) == "LFO ")
        return valid ("LFO ", "", 1, 5);
    if (module.substr (0, 10) == "Multi-mod ")
        return valid ("Multi-mod ", "", 1, 2);
    if (module.substr (0, 5) == "Math ")
        return valid ("Math ", "", 1, 4);
    return true;
}

// An empty result means the upgraded preset can keep the destination at its base setting.
std::string rejectedRouteField (
    const preset::ModMatrixConnection& connection, const Parameters& parameters)
{
    const std::string_view source = connection.source;
    const auto instance = [source] (std::string_view prefix, char first, char last)
    {
        return source.size() == prefix.size() + 3 && source.substr (0, prefix.size()) == prefix
            && source[prefix.size()] >= first && source[prefix.size()] <= last
            && source.substr (prefix.size() + 1) == ":0";
    };
    const bool known = macroSourceIndex (source) || source == "Amp Envelope:0"
        || source == "Glidetracking:0" || source == "Note On Flip Flop 1:0"
        || instance ("Envelope ", '2', '5') || instance ("LFO ", '1', '5')
        || instance ("Math ", '1', '4') || instance ("Strike ", '1', '4')
        || instance ("Slide ", '1', '4') || instance ("Press ", '1', '4')
        || instance ("Glide ", '1', '4') || instance ("Lift ", '1', '4')
        || instance ("Keytracking ", '1', '4') || instance ("Note On Randomise ", '1', '4')
        || instance ("Multi-mod ", '1', '2');
    const auto destination = preset::routeDestinationField (connection.destination);
    const bool validDestination = destination
        && validRouteDestinationInstance (connection.destination);
    // An inherited slot with one empty endpoint has no effect. The other endpoint must be known.
    const bool emptySource = source == "No Modulation:0";
    const bool emptyDestination = connection.destination == "No Modulation:0";
    if (connection.inherited && emptySource != emptyDestination)
        return emptySource ? (validDestination ? std::string {} : "dest")
                           : (known ? std::string {} : "source");
    if (! validDestination)
        return "dest";
    // A setting of an inactive effect or source type is not in the document.
    // Check the slot type, not the setting name.
    const auto module = connection.destination.substr (0, connection.destination.find (':'));
    const auto slot = slotDestination (connection.destination, connection.destination.substr (module.size()))
                   || slotDestination (connection.destination, connection.destination.substr (module.size()), "Effect ");
    const auto field = slot ? module + " Type" : destination->field;
    const auto& defaults = preset::baseline().parameters;
    if (! parameters.count (field)
        && std::none_of (defaults.begin(), defaults.end(),
            [&] (const auto& item) { return item.id == field; }))
        return field;
    if (known && connection.inherited)
        return {};
    return known ? "pair" : "source";
}

void compileMpeCurves (
    const preset::PresetDocument& document, RuntimePreset& runtime,
    RuntimePresetResult& result)
{
    struct Family
    {
        std::string_view prefix;
        std::array<ModulationCurve, 4>* curves;
        float minimum;
        float maximum;
    };
    const std::array<Family, 5> families {{
        {"STRIKE", &runtime.mpeCurves.strike, 0.0F, 1.0F},
        {"GLIDE", &runtime.mpeCurves.glide, -1.0F, 1.0F},
        {"SLIDE", &runtime.mpeCurves.slide,
            runtime.mpeSlideRelative ? -1.0F : 0.0F,
            1.0F},
        {"PRESS", &runtime.mpeCurves.press, 0.0F, 1.0F},
        {"LIFT", &runtime.mpeCurves.lift, 0.0F, 1.0F},
    }};

    for (const auto& expression : document.expressionCurves())
    {
        const auto family = std::find_if (
            families.begin(), families.end(), [&expression] (const Family& candidate)
            {
                return expression.name.size() == candidate.prefix.size() + 1
                    && std::string_view (expression.name).substr (
                        0, candidate.prefix.size()) == candidate.prefix;
            });
        if (family == families.end()
            || expression.name.back() < '0' || expression.name.back() > '3')
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, 0, expression.name});
            continue;
        }

        const auto instance =
            static_cast<std::size_t> (expression.name.back() - '0');
        if (expression.points.empty())
        {
            const std::array<ModulationCurveInput, 2> identity {{
                {family->minimum, family->minimum, 0.0F},
                {family->maximum, family->maximum, 0.0F}
            }};
            const auto curve = compileModulationCurve (
                identity.data(), identity.size(),
                family->minimum, family->maximum);
            if (! curve.valid())
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, 0, expression.name, curve.error});
                continue;
            }
            (*family->curves)[instance] = curve.curve;
            continue;
        }
        bool parsed = true;
        auto conversion = CurveConversion::None;
        if (family->prefix == "SLIDE")
        {
            const auto first = parsedNumber (expression.points.front().x.value);
            if (! first)
                parsed = false;
            else if (runtime.mpeSlideRelative && *first == 0.0)
                conversion = CurveConversion::AbsoluteToRelative;
            else if (! runtime.mpeSlideRelative && *first == -1.0)
                conversion = CurveConversion::RelativeToAbsolute;
            else if (*first != (runtime.mpeSlideRelative ? -1.0 : 0.0))
                parsed = false;
        }
        const auto curve = parsed
            ? compileStoredCurve (
                expression.points, family->minimum, family->maximum, conversion)
            : ModulationCurveResult { {}, ModulationCurveError::InvalidCoordinate};
        if (! curve.valid())
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, 0, expression.name, curve.error});
            continue;
        }
        (*family->curves)[instance] = curve.curve;
    }
}

bool compileKeytrackingLane (
    const preset::PresetDocument& document, const std::size_t instance,
    RuntimeKeytracking& runtime)
{
    const auto curve = std::find_if (
        document.keytrackingCurves().begin(), document.keytrackingCurves().end(),
        [instance] (const preset::KeytrackingCurve& candidate)
        {
            return candidate.curve == instance + 1;
        });
    if (curve == document.keytrackingCurves().end()
        || std::count_if (
            document.keytrackingCurves().begin(), document.keytrackingCurves().end(),
            [instance] (const preset::KeytrackingCurve& candidate)
            {
                return candidate.curve == instance + 1;
            }) != 1)
        return false;
    const auto mode = parsedNumber (curve->mode.value);
    if (! mode || (*mode != 0.0 && *mode != 2.0))
        return false;
    std::array<ModulationCurveInput, maxCurvePoints> points {};
    if (curve->points.size() < 2 || curve->points.size() > maxRouteCurvePoints)
        return false;
    const bool descending = [&]
    {
        const auto first = parsedNumber (curve->points.front().pitch.value);
        const auto last = parsedNumber (curve->points.back().pitch.value);
        return first && last && *first > *last;
    }();
    for (std::size_t index = 0; index < curve->points.size(); ++index)
    {
        const auto& point = curve->points[
            descending ? curve->points.size() - index - 1U : index];
        const auto x = parsedNumber (point.pitch.value);
        const auto y = parsedNumber (point.amount.value);
        if (! x || ! y)
            return false;
        points[index] = {
            static_cast<float> (*x), static_cast<float> (*y), 0.0F};
    }
    const auto compiled = compileModulationCurve (
        points.data(), curve->points.size());
    if (! compiled.valid())
        return false;
    runtime = {
        KeytrackingMode::Add,
        compiled.curve};
    return true;
}

std::optional<float> requiredNumber (
    const Parameters& parameters, const std::string& id)
{
    const auto entry = parameters.find (id);
    if (parameterReads != nullptr)
        recordRead (id, entry == parameters.end() ? nullptr : &entry->second);
    if (entry == parameters.end())
        return std::nullopt;
    const auto value = preset::parseStoredNumber (entry->second);
    return value ? std::optional<float> {static_cast<float> (*value)}
                 : std::nullopt;
}

bool compileMultiModLane (
    const preset::PresetDocument& document, const Parameters& parameters,
    const std::size_t instance, RuntimeMultiMod& runtime)
{
    const auto source = std::find_if (
        document.multiModCurves().begin(), document.multiModCurves().end(),
        [instance] (const preset::MultiModCurve& candidate)
        {
            return candidate.instance == instance + 1;
        });
    if (source == document.multiModCurves().end()
        || std::count_if (
            document.multiModCurves().begin(), document.multiModCurves().end(),
            [instance] (const preset::MultiModCurve& candidate)
            {
                return candidate.instance == instance + 1;
            }) != 1
        || source->points.size() < 2
        || source->points.size() > maxMultiModCurvePoints)
        return false;
    std::array<ModulationCurveInput, maxMultiModCurvePoints> points {};
    for (std::size_t point = 0; point < source->points.size(); ++point)
    {
        const auto x = parsedNumber (source->points[point].x.value);
        const auto y = parsedNumber (source->points[point].y.value);
        const auto coefficient = source->points[point].coef
            ? parsedNumber (source->points[point].coef->value)
            : std::optional<double> {0.0};
        if (! x || ! y || ! coefficient)
            return false;
        points[point] = {
            static_cast<float> (*x), static_cast<float> (*y),
            static_cast<float> (*coefficient)};
    }
    const auto curve = compileMultiModCurve (
        points.data(), source->points.size());
    if (! curve.valid())
        return false;

    const auto prefix = "Multi-mod " + std::to_string (instance + 1) + " ";
    const auto raw = [&parameters, &prefix] (const char* field)
    {
        return requiredNumber (parameters, prefix + field);
    };
    const auto mode = raw ("Mode");
    const auto trigger = raw ("Trigger Enabled");
    const auto release = raw ("Release Enabled");
    const auto sync = raw ("BPM Sync Enabled");
    const auto polarity = raw ("Polarity");
    const auto level = raw ("Level");
    const auto frequency = raw ("Frequency");
    const auto loopStart = raw ("Loop Start Position");
    const auto loopEnd = raw ("Loop End Position");
    const auto sustain = raw ("Sustain Position");
    const auto toggle = [] (const std::optional<float>& value)
    {
        return value && (*value == 0.0F || *value == 1.0F);
    };
    if (! mode || *mode != std::floor (*mode) || *mode < 0.0F || *mode > 2.0F
        || ! toggle (trigger) || ! toggle (release) || ! toggle (sync)
        || ! toggle (polarity)
        || ! level || *level < 0.0F || *level > 1.0F
        || ! frequency || *frequency < 0.0F || *frequency > 1.0F
        || ! loopStart || ! loopEnd
        || *loopStart < 0.0F || *loopEnd > 1.0F || *loopStart >= *loopEnd
        || ! sustain || *sustain < 0.0F || *sustain > 1.0F)
        return false;
    if (*trigger == 0.0F && *mode != static_cast<float> (MultiModMode::Loop))
        return false;
    runtime = {
        static_cast<MultiModMode> (static_cast<int> (*mode)),
        curve.curve, *trigger > 0.5F, *release > 0.5F, *sync > 0.5F,
        *polarity > 0.5F, *level, *frequency, *loopStart, *loopEnd, *sustain};
    return true;
}

bool compileLfoLane (
    const Parameters& parameters, const std::size_t instance, RuntimeLfo& runtime)
{
    const auto prefix = "LFO " + std::to_string (instance + 1) + " ";
    const auto raw = [&parameters, &prefix] (const char* field)
    {
        return requiredNumber (parameters, prefix + field);
    };
    const auto sync = raw ("BPM Sync Enabled");
    const auto trigger = raw ("Trigger");
    const auto frequency = raw ("Frequency");
    const auto fade = raw ("Fade");
    const auto level = raw ("Level");
    const auto polarity = raw ("Polarity");
    const auto shape = raw ("Wave Shape");
    const auto unit = [] (const std::optional<float>& value)
    {
        return value && *value >= 0.0F && *value <= 1.0F;
    };
    const auto toggle = [] (const std::optional<float>& value)
    {
        return value && (*value == 0.0F || *value == 1.0F);
    };
    if (! toggle (sync) || ! toggle (trigger)
        || ! unit (frequency) || ! unit (fade) || ! unit (level)
        || ! toggle (polarity) || ! shape || *shape != std::floor (*shape)
        || *shape < 0.0F || *shape > 6.0F)
        return false;
    runtime = {
        static_cast<RuntimeLfo::Shape> (static_cast<int> (*shape)),
        *trigger > 0.5F, *sync > 0.5F, *polarity > 0.5F, *frequency, *level,
        0.0001F + 4.9999F * *fade};
    return true;
}

bool compileMathLane (
    const Parameters& parameters, const std::size_t instance, RuntimeMath& runtime)
{
    const auto prefix = "Math " + std::to_string (instance + 1) + " ";
    const auto raw = [&parameters, &prefix] (const char* field)
    {
        return requiredNumber (parameters, prefix + field);
    };
    const auto mode = raw ("Mode");
    const auto first = raw ("Source 1 Amount");
    const auto second = raw ("Source 2 Amount");
    const auto scale = raw ("Scale Factor");
    const auto lag = raw ("Lag Amount");
    const auto quantise = raw ("Quantise Resolution");
    const auto unit = [] (const std::optional<float>& value)
    {
        return value && *value >= 0.0F && *value <= 1.0F;
    };
    if (! mode || *mode != std::floor (*mode) || *mode < 0.0F || *mode > 6.0F
        || ! unit (first) || ! unit (second) || ! unit (scale)
        || ! unit (lag) || ! unit (quantise))
        return false;
    runtime = {
        static_cast<RuntimeMath::Mode> (static_cast<int> (*mode)),
        *first, *second, *scale, *lag, *quantise};
    return true;
}

std::optional<EnvelopeSettings> compileEnvelope (
    const Parameters& parameters, const std::string& prefix,
    const bool ampEnvelope, std::string& rejected)
{
    const auto value = [&] (const char* field, const double fallback = 0.0)
    {
        const auto name = prefix + field;
        const auto entry = parameters.find (name);
        if (parameterReads != nullptr)
            recordRead (name, entry == parameters.end() ? nullptr : &entry->second);
        return entry == parameters.end()
            ? std::optional<double> {fallback}
            : preset::parseStoredNumber (entry->second);
    };
    const auto repeatValue = value ("Repeat Type");
    const auto syncValue = value ("BPM Sync Enabled");
    if (! repeatValue || *repeatValue < 0.0 || *repeatValue > 3.0
        || *repeatValue != std::floor (*repeatValue))
    {
        rejected = prefix + "Repeat Type";
        return std::nullopt;
    }
    if (! syncValue || (*syncValue != 0.0 && *syncValue != 1.0))
    {
        rejected = prefix + "BPM Sync Enabled";
        return std::nullopt;
    }
    const auto attackSlope = value ("Attack Slope");
    const auto decaySlope = value ("Decay Slope");
    const auto releaseSlope = value ("Release Slope");
    if (! attackSlope || std::abs (*attackSlope) > 1.0)
        rejected = prefix + "Attack Slope";
    else if (! decaySlope || std::abs (*decaySlope) > 1.0)
        rejected = prefix + "Decay Slope";
    else if (! releaseSlope || std::abs (*releaseSlope) > 1.0)
        rejected = prefix + "Release Slope";
    if (! attackSlope || ! decaySlope || ! releaseSlope
        || std::abs (*attackSlope) > 1.0 || std::abs (*decaySlope) > 1.0
        || std::abs (*releaseSlope) > 1.0)
        return std::nullopt;
    if (! ampEnvelope && (*repeatValue != 0.0 || *syncValue != 0.0
                          || *attackSlope != 0.0))
    {
        rejected = prefix + (*repeatValue != 0.0 ? "Repeat Type"
            : *syncValue != 0.0 ? "BPM Sync Enabled" : "Attack Slope");
        return std::nullopt;
    }

    const auto unitValue = [&] (const char* field, const double fallback = 0.0)
    {
        const auto raw = value (field, fallback);
        return raw && *raw >= 0.0 && *raw <= 1.0
            ? std::optional<double> {*raw} : std::nullopt;
    };
    const auto attack = unitValue ("Attack");
    const auto decay = unitValue ("Decay");
    const auto sustain = unitValue ("Sustain", 1.0);
    const auto release = unitValue ("Release");
    const auto level = unitValue ("Level", 1.0);
    const auto pluckLevel = unitValue ("Pluck Off Level", 1.0);
    const auto pluckWidth = unitValue ("Pluck Off Width", 0.1);
    rejected = prefix + (! attack ? "Attack" : ! decay ? "Decay"
        : ! sustain ? "Sustain" : ! release ? "Release"
        : ! level ? "Level" : ! pluckLevel ? "Pluck Off Level" : "Pluck Off Width");
    if (! attack || ! decay || ! sustain || ! release || ! level
        || ! pluckLevel || ! pluckWidth)
        return std::nullopt;
    const auto seconds = [] (double raw, double offset, double maximum)
    {
        return static_cast<float> (offset + (maximum - offset) * raw * raw);
    };
    EnvelopeSettings result {
        static_cast<float> (*level),
        seconds (*attack, 0.0001, 32.0),
        seconds (*decay, 0.0001, 32.0),
        static_cast<float> (*sustain),
        seconds (*release, 0.005, 32.0),
        EnvelopeCurve (*decaySlope),
        EnvelopeCurve (*releaseSlope),
        static_cast<float> (*attack),
        EnvelopeCurve (-*attackSlope),
        static_cast<EnvelopeRepeat> (static_cast<int> (*repeatValue)),
        static_cast<float> (*pluckLevel),
        seconds (*pluckWidth, 0.0001, 2.0),
        *syncValue == 1.0,
        static_cast<float> (*decay),
        static_cast<float> (*release),
    };
    if (result.sync)
    {
        result.attackSeconds = static_cast<float> (
            syncedEnvelopeSeconds (*attack, 120.0));
        result.decaySeconds = static_cast<float> (
            syncedEnvelopeSeconds (*decay, 120.0));
    }
    rejected.clear();
    return result;
}

FilterConfig compileFilter (const Parameters& parameters, const std::string& prefix,
                            double defaultType = 0.0, double defaultCutoff = 55.0 / 93.0,
                            double defaultResonance = 0.1)
{
    const auto raw = [&] (const char* field, double fallback = 0.0)
    {
        return number (parameters, prefix + field, fallback);
    };
    const auto unit = [&] (const char* field, double fallback = 0.0)
    {
        return std::clamp (raw (field, fallback), 0.0, 1.0);
    };

    FilterConfig filter;
    const auto type = raw ("Type", defaultType);
    if (type >= static_cast<int> (FilterType::LP12) && type <= static_cast<int> (FilterType::Wavefolder)
        && type == std::floor (type))
    {
        filter.type = static_cast<FilterType> (static_cast<int> (type));
        filter.enabled = raw ("Enabled") > 0.5;
    }
    filter.cutoffHz = 20.0 * std::pow (750.0, unit ("Cutoff", defaultCutoff));
    filter.resonance = unit ("Resonance", defaultResonance);
    filter.keytracking = std::clamp (raw ("Keytracking"), -1.0, 1.0);
    filter.drive = unit ("Drive");
    // The native comb uses 0.5 to 50 ms. The preset format does not give a time conversion.
    filter.combDelaySeconds = 0.0005 * std::pow (100.0, unit ("Comb Delay", 0.5));
    filter.combMix = std::clamp (raw ("Comb Mix"), -1.0, 1.0);
    filter.combFeedback = std::clamp (raw ("Comb Feedback"), -1.0, 1.0);
    filter.waveshaperBias = unit ("Waveshaper Bias");
    filter.waveshaperLevel = mixerGain (static_cast<float> (unit ("Waveshaper Level", 1.0)));
    filter.toneEnabled = raw ("Tone Enabled") > 0.5;
    filter.tonePost = raw ("Tone Post Mode Enabled") > 0.5;
    filter.toneHighpassHz = 10.0 * std::pow (1500.0, unit ("Tone HPF"));
    filter.toneLowpassHz = 10.0 * std::pow (1500.0, unit ("Tone LPF", 1.0));
    return filter;
}

float utilityGain (double raw)
{
    if (raw <= 0.0)
        return 0.0F;
    const double decibels = -100.0 + 136.0 * std::pow (std::clamp (raw, 0.0, 1.0),
                                                        1.0 / 2.254249334335327);
    return static_cast<float> (std::pow (10.0, decibels / 20.0));
}

void compileEffects (EffectRackConfig& effects, const Parameters& parameters,
                     RuntimePresetResult& result)
{
    effects.bypass = number (parameters, "Effects Bypass") > 0.5;
    if (effects.bypass)
        return;
    const auto routing = number (parameters, "Effect Routing Type");
    if (routing == 0.0)
        effects.routing = EffectRouting::Mixed;
    else if (routing == 1.0)
        effects.routing = EffectRouting::Parallel;
    else
        result.diagnostics.push_back ({RuntimePresetError::UnsupportedEffectRouting, 0, {}});

    for (std::size_t i = 0; i < effects.slots.size(); ++i)
    {
        auto& slot = effects.slots[i];
        const auto prefix = "Effect " + std::to_string (i + 1) + " ";
        const auto type = number (parameters, prefix + "Type");
        slot.enabled = number (parameters, prefix + "Enabled") > 0.5;
        if (type >= static_cast<int> (EffectType::Empty)
            && type <= static_cast<int> (EffectType::UtilityGain) && type == std::floor (type))
            slot.type = static_cast<EffectType> (static_cast<int> (type));
        else
            slot.type = EffectType::Unknown;

        if (slot.type == EffectType::Empty || ! slot.enabled)
            continue;
        const auto raw = [&] (const std::string& field, double fallback = 0.0)
        {
            return number (parameters, prefix + field, fallback);
        };
        const auto unit = [&] (const std::string& field, double fallback)
        {
            return static_cast<float> (std::clamp (raw (field, fallback), 0.0, 1.0));
        };
        std::string rejected;
        const auto setting = [&] (const char* field, double fallback)
        {
            return std::clamp (raw (field, fallback), 0.0, 1.0);
        };
        const auto toggle = [&] (const char* field, bool fallback)
        {
            const auto value = raw (field, fallback ? 1.0 : 0.0);
            if (rejected.empty() && value != 0.0 && value != 1.0)
                rejected = field;
            return value == 1.0;
        };
        if (slot.type == EffectType::SimpleDelay || slot.type == EffectType::ModelDelay
            || slot.type == EffectType::GrainDelay)
            slot.delay.sync = toggle ("Delay BPM Sync Enabled", false);
        if (slot.type == EffectType::SimpleDelay)
        {
            const auto right = setting ("Delay Right Length", 0.25);
            slot.delay.length = {right, right};
            slot.delay.link = toggle ("LR Delay Link Enabled", true);
        }
        else if (slot.type == EffectType::ModelDelay)
        {
            const auto right = setting ("Delay Right Length", 0.25);
            slot.delay.length = {right, right};
            slot.delay.link = toggle ("LR Delay Link Enabled", true);
        }
        switch (slot.type)
        {
            case EffectType::Bitcrusher:
                slot.bitcrusher = {
                    unit ("Bitcrusher Drive", 0.0), unit ("Bitcrusher Crush", 0.0),
                    unit ("Bitcrusher Reduce", 0.0), unit ("Bitcrusher Tone", 1.0),
                    unit ("Bitcrusher Dry / Wet", 1.0), unit ("Bitcrusher Level", 1.0)};
                break;
            case EffectType::SimpleDistortion:
                slot.simpleDistortion = {
                    unit ("Simple Distortion Drive", 0.2),
                    unit ("Simple Distortion Bass", 0.5),
                    unit ("Simple Distortion Tone", 1.0),
                    unit ("Simple Distortion Fuzz", 0.75),
                    unit ("Simple Distortion Bite", 0.2),
                    unit ("Simple Distortion Dry / Wet", 1.0),
                    unit ("Simple Distortion Level", 0.4)};
                break;
            case EffectType::Equalizer:
                for (std::size_t band = 0; band < slot.equalizer.bands.size(); ++band)
                {
                    const auto numberText = std::to_string (band + 1);
                    const double frequencyDefault = (static_cast<double> (band) + 1.0) / 6.0;
                    const auto typeValue = raw ("EQ Type " + numberText, 0.0);
                    if (rejected.empty() && (typeValue < 0.0 || typeValue > 2.0 || typeValue != std::floor (typeValue)))
                        rejected = "EQ Type " + numberText;
                    auto& compiled = slot.equalizer.bands[band];
                    compiled.frequency = unit ("EQ Frequency " + numberText, frequencyDefault);
                    compiled.gain = static_cast<float> (std::clamp (
                        raw ("EQ Gain " + numberText), -1.0, 1.0));
                    compiled.q = unit ("EQ Q " + numberText, 0.2);
                    compiled.type = typeValue == 1.0 ? EqualizerBandType::LowShelf
                        : typeValue == 2.0 ? EqualizerBandType::HighShelf
                                           : EqualizerBandType::Peak;
                }
                break;
            case EffectType::Compressor:
            {
                auto& c = slot.compressor;
                c.inGain = unit ("Compressor In Gain", c.inGain);
                c.threshold = unit ("Compressor Threshold", c.threshold);
                c.ratio = unit ("Compressor Ratio", c.ratio);
                c.attack = unit ("Compressor Attack", c.attack);
                c.release = unit ("Compressor Release", c.release);
                c.outGain = unit ("Compressor Out Gain", c.outGain);
                c.dryWet = unit ("Compressor Dry / Wet", unit ("Compressor Mix", c.dryWet));
                break;
            }
            case EffectType::Phaser:
            {
                const auto stages = raw ("Phaser Stages", slot.phaser.stages);
                if (rejected.empty()
                    && (stages < 0.0 || stages > 3.0 || stages != std::floor (stages)))
                    rejected = "Phaser Stages";
                auto& p = slot.phaser;
                p.pitch = unit ("Phaser Pitch", p.pitch);
                p.resonance = unit ("Phaser Resonance", p.resonance);
                p.depth = unit ("Phaser Depth", p.depth);
                p.rate = unit ("Phaser Rate", p.rate);
                p.phaseOffset = unit ("Phaser Phase Offset", p.phaseOffset);
                p.dryWet = unit ("Phaser Dry / Wet", p.dryWet);
                p.sync = toggle ("Phaser Sync", p.sync);
                p.feedback = toggle ("Phaser Feedback", p.feedback);
                p.stages = static_cast<int> (std::clamp (stages, 0.0, 3.0));
                break;
            }
            case EffectType::NoiseGate:
                slot.noiseGate = {
                    unit ("Noise Gate Attack", slot.noiseGate.attack),
                    unit ("Noise Gate Hold", slot.noiseGate.hold),
                    unit ("Noise Gate Release", slot.noiseGate.release),
                    unit ("Noise Gate Threshold", slot.noiseGate.threshold),
                    unit ("Noise Gate Hysteresis", slot.noiseGate.hysteresis),
                    unit ("Noise Gate Dry / Wet", slot.noiseGate.dryWet),
                    unit ("Noise Gate Low Pass", slot.noiseGate.lowPass),
                    unit ("Noise Gate High Pass", slot.noiseGate.highPass)};
                break;
            case EffectType::ModelDistortion:
            {
                const auto kind = raw ("Model Distortion Kind", slot.modelDistortion.kind);
                if (rejected.empty() && (kind < 0.0 || kind > 24.0 || kind != std::floor (kind)))
                    rejected = "Model Distortion Kind";
                auto& model = slot.modelDistortion;
                model.drive = unit ("Model Distortion Drive", model.drive);
                model.kind = static_cast<int> (std::clamp (kind, 0.0, 24.0));
                model.lowCut = unit ("Model Distortion Low Cut", model.lowCut);
                model.highCut = unit ("Model Distortion High Cut", model.highCut);
                model.inputGain = unit ("Model Distortion Input Gain", model.inputGain);
                model.outputGain = unit ("Model Distortion Output Gain", model.outputGain);
                model.dryWet = unit ("Model Distortion Dry / Wet", model.dryWet);
                break;
            }
            case EffectType::Chorus:
                slot.chorus = {
                    unit ("Chorus Depth", slot.chorus.depth),
                    unit ("Chorus Speed", slot.chorus.speed),
                    unit ("Chorus Stereo Width", slot.chorus.stereoWidth),
                    unit ("Chorus Dry / Wet", slot.chorus.dryWet)};
                break;
            case EffectType::RoomReverb:
                slot.roomReverb = {
                    unit ("Room Reverb Delay", 0.15),
                    unit ("Room Reverb Size", 0.1),
                    unit ("Room Reverb Damping", 0.7),
                    unit ("Room Reverb Dry / Wet", 0.25)};
                break;
            case EffectType::BigReverb:
                slot.bigReverb = {
                    unit ("Big Reverb Room Size", 0.5),
                    unit ("Big Reverb Decay", 0.7),
                    unit ("Big Reverb Density", 0.14),
                    unit ("Big Reverb Damping Gain", 0.8),
                    unit ("Big Reverb Damping Frequency", 0.78),
                    unit ("Big Reverb Pre Delay", 0.33),
                    unit ("Big Reverb Early Gain", 0.75),
                    unit ("Big Reverb Late Gain", 0.75),
                    unit ("Big Reverb Stereo Width", 0.6),
                    unit ("Big Reverb Dry / Wet", 0.4)};
                break;
            case EffectType::Filter:
            {
                const auto typeValue = raw ("Filter Type", 7.0);
                if (typeValue < 0.0 || typeValue > 14.0 || typeValue != std::floor (typeValue))
                    rejected = "Filter Type";
                slot.filter.filter = compileFilter (
                    parameters, prefix + "Filter ", 7.0, 1.0, 0.0);
                slot.filter.filter.enabled = true;
                slot.filter.dryWet = unit ("Filter Dry / Wet", 1.0);
                break;
            }
            case EffectType::SimpleDelay:
            {
                const auto feedback = setting ("Simple Delay Right Feedback", 0.1);
                const auto wet = setting ("Simple Delay Right Wet", 0.6);
                slot.simpleDelay = {
                    {feedback, feedback}, {wet, wet}};
                break;
            }
            case EffectType::ModelDelay:
            {
                const auto model = raw ("Model Delay Model");
                const auto validModel = model == 0.0 || model == 1.0 || model == 2.0;
                if (! validModel && rejected.empty())
                    rejected = "Model Delay Model";
                slot.modelDelay = {
                    validModel ? static_cast<int> (model) : 0,
                    toggle ("Model Delay Ping Pong Enabled", false),
                    setting ("Model Delay LPF Frequency", 1.0),
                    setting ("Model Delay HPF Frequency", 0.0),
                    setting ("Model Delay Input Gain", 0.0),
                    setting ("Model Delay Drive", 0.0),
                    setting ("Model Delay Slew", 0.5),
                    setting ("Model Delay Feedback", 0.1),
                    setting ("Model Delay Crossover", 0.0),
                    setting ("Model Delay Tone", 1.0),
                    setting ("Model Delay Width", 1.0),
                    setting ("Model Delay Dry / Wet", 0.5)};
                break;
            }
            case EffectType::GrainDelay:
                slot.grainDelay = {
                    setting ("Grain Delay Time", 0.1157894730567932),
                    setting ("Grain Delay Rate", 0.2),
                    setting ("Grain Delay Density", 0.6),
                    setting ("Grain Delay Tilt", 0.5),
                    setting ("Grain Delay Spread", 0.5),
                    setting ("Grain Delay Detune", 0.0),
                    setting ("Grain Delay Pitch", 1.0),
                    setting ("Grain Delay Width", 0.4),
                    setting ("Grain Delay Dry", 1.0),
                    setting ("Grain Delay Wet", 0.4),
                    setting ("Grain Delay Feedback", 0.15)};
                break;
            case EffectType::Flanger:
            {
                auto& f = slot.flanger;
                f.rate = unit ("Flanger Rate", f.rate);
                f.depth = unit ("Flanger Depth", f.depth);
                f.position = unit ("Flanger Position", f.position);
                f.feedback = unit ("Flanger Feedback", f.feedback);
                f.stereoWidth = unit ("Flanger Stereo Width", f.stereoWidth);
                f.phase = unit ("Flanger Phase", f.phase);
                f.mode = toggle ("Flanger Mode", f.mode);
                f.dryWet = unit ("Flanger Dry / Wet", f.dryWet);
                break;
            }
            case EffectType::UtilityGain:
            {
                constexpr float halfPi = 1.5707963267948966F;
                slot.utilityGain = utilityGain (raw ("Utility Gain", 0.5));
                const auto pan = static_cast<float> (std::clamp (
                    raw ("Utility Pan", 0.0), -1.0, 1.0));
                slot.utilityPanAngle = 0.5F * (pan + 1.0F) * halfPi;
                slot.utilitySide = 2.0F * unit ("Utility Width", 0.5);
                const auto output = raw ("Utility Output Config");
                const auto phaseLeft = raw ("Utility Phase Shift L");
                const auto phaseRight = raw ("Utility Phase Shift R");
                if (output != 0.0 && output != 1.0 && output != 2.0 && output != 3.0)
                    rejected = "Utility Output Config";
                else if (phaseLeft != 0.0 && phaseLeft != 1.0)
                    rejected = "Utility Phase Shift L";
                else if (phaseRight != 0.0 && phaseRight != 1.0)
                    rejected = "Utility Phase Shift R";
                slot.utilityOutput = {{{1.0F, 0.0F}, {0.0F, 1.0F}}};
                if (output == 1.0)
                    slot.utilityOutput = {{{1.0F, 0.0F}, {1.0F, 0.0F}}};
                else if (output == 2.0)
                    slot.utilityOutput = {{{0.0F, 1.0F}, {0.0F, 1.0F}}};
                else if (output == 3.0)
                    slot.utilityOutput = {{{0.0F, 1.0F}, {1.0F, 0.0F}}};
                slot.utilityPhaseLeft = phaseLeft == 1.0;
                slot.utilityPhaseRight = phaseRight == 1.0;
                break;
            }
            default:
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedEffectType, 0, {}, i + 1});
                continue;
        }
        if (! rejected.empty())
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedEffectSetting, 0, {}, i + 1, 0, prefix + rejected});
    }
    const auto storage = planSimpleDelayStorage (effects, maximumEffectSampleRate);
    if (! storage.valid)
        result.diagnostics.push_back ({
            RuntimePresetError::EffectStorageLimitExceeded, 0, {}, storage.exceededSlot});
}

float addSample (float current, float input, float gain) noexcept
{
    const float sum = current + gain * input;
    if (! std::isfinite (sum))
        return current;
    return std::abs (sum) < std::numeric_limits<float>::min() ? 0.0F : sum;
}

void mix (StereoBlock& target, const StereoBlock& input, float gain,
          std::size_t frameCount = StereoBlock::frames) noexcept
{
    if (gain == 0.0F)
        return;
    for (std::size_t frame = 0;
         frame < std::min (frameCount, StereoBlock::frames);
         ++frame)
    {
        target.left[frame] = addSample (target.left[frame], input.left[frame], gain);
        target.right[frame] = addSample (target.right[frame], input.right[frame], gain);
    }
}
} // namespace

std::string RuntimePresetResult::errorMessage (const preset::PresetDocument& document) const
{
    if (diagnostics.empty())
        return "The Solstice preset cannot compile.";

    const auto& first = diagnostics.front();
    if (first.error == RuntimePresetError::InvalidDocument)
    {
        if (! first.field.empty())
            return "The Solstice engine cannot import preset format "
                + document.version().value + ": " + first.field;
        return "The Solstice engine cannot play preset format " + document.version().value + ".";
    }
    if (first.route != 0 && first.route <= document.connections().size())
    {
        const auto& connection = document.connections()[first.route - 1];
        const auto route = "Modulation route " + std::to_string (first.route)
            + " (" + connection.source + " to " + connection.destination + ")";
        switch (first.error)
        {
            case RuntimePresetError::UnsupportedRoute:
                return route + " is unsupported.";
            case RuntimePresetError::DuplicateRoute:
                return route + " duplicates an earlier route.";
            case RuntimePresetError::RouteLimitExceeded:
                return route + " exceeds the limit of " + std::to_string (maxRuntimeRoutes) + " routes.";
            case RuntimePresetError::UnsupportedCurveShape:
                return route + " has an unsupported curve or amount.";
            case RuntimePresetError::UnsupportedModulationRule:
                return route + " has an unsupported source shape or setting.";
            default:
                break;
        }
    }

    const auto parameter = [&document] (const std::string& id) -> std::optional<double>
    {
        for (const auto& item : document.parameters())
            if (item.id == id)
                return preset::parseStoredNumber (item.value.value);
        return std::nullopt;
    };
    const auto source = "Source " + std::to_string (first.source);
    const auto effect = [&] (std::size_t slot)
    {
        static constexpr std::array<std::string_view, 17> names {
            "Empty", "Bitcrusher", "Simple Distortion", "Equalizer", "Chorus",
            "Simple Delay", "Model Delay", "Grain Delay", "Room Reverb", "Big Reverb",
            "Filter", "Compressor", "Model Distortion", "Flanger", "Phaser",
            "Noise Gate", "Utility Gain"};
        auto text = "Effect " + std::to_string (slot);
        const auto type = parameter (text + " Type");
        if (type && *type >= 0.0 && *type < static_cast<double> (names.size()) && *type == std::floor (*type))
            text += " (" + std::string (names[static_cast<std::size_t> (*type)]) + ")";
        return text;
    };
    switch (first.error)
    {
        case RuntimePresetError::MissingAsset:
            return source + " needs the asset " + first.assetId + ", which is unavailable.";
        case RuntimePresetError::UnsupportedSourceType:
            return source + " has an unsupported source type.";
        case RuntimePresetError::UnsupportedEffectType:
            return effect (first.effectSlot) + " is unsupported.";
        case RuntimePresetError::UnsupportedEffectSetting:
            return effect (first.effectSlot) + " has an unsupported setting.";
        case RuntimePresetError::EffectStorageLimitExceeded:
            return effect (first.effectSlot) + " exceeds the delay storage limit of "
                + std::to_string (maximumSimpleDelayRackFrames) + " frames.";
        case RuntimePresetError::UnsupportedEffectRouting:
            return "The effect routing type is unsupported.";
        case RuntimePresetError::UnsupportedFilterRouting:
            return "The filter routing type is unsupported.";
        case RuntimePresetError::UnsupportedEnvelopeRule:
            return first.field.empty()
                ? "The Amp Envelope rule is unsupported."
                : "The Amp Envelope field " + first.field + " has an unsupported value.";
        case RuntimePresetError::UnsupportedEnvelope2Rule:
            return "The Envelope 2 repeat, sync, or slope rule is unsupported.";
        case RuntimePresetError::UnsupportedModulationRule:
            return "A note modulation source has an unsupported shape or setting.";
        case RuntimePresetError::UnsupportedCurveShape:
            for (const char* slope : {"Attack", "Decay", "Release"})
                if (parameter (std::string ("Amp Envelope ") + slope + " Slope").value_or (0.0) != 0.0)
                    return "The Amp Envelope curve shape is unsupported.";
            return "An MPE expression curve has an unsupported shape.";
        default:
            break;
    }
    if (first.route != 0)
        return "Modulation route " + std::to_string (first.route) + " is unsupported.";
    return "The Solstice preset cannot compile.";
}

static RuntimePresetResult compileParameters (const preset::PresetDocument& document,
                                       const Parameters& parameters, const AssetResolver* assets)
{
    RuntimePreset runtime;
    std::uint64_t presetIdentity = 14695981039346656037ULL;
    hashText (presetIdentity, document.uuid().value);
    runtime.presetIdentity = presetIdentity;
    runtime.noteSources = std::make_shared<RuntimeModulationSources>();
    runtime.presetGain = mixerGain (static_cast<float> (
        number (parameters, "Preset Level", 0.6615158319473267))) * std::pow (10.0F, 0.3F);
    for (const auto& slot : document.wavetableSlots())
        if (slot.source < runtime.sources.size())
            runtime.sources[slot.source].wavetableId = slot.id.value;
    for (const auto& instrument : document.samplerInstruments())
        if (instrument.source < runtime.sources.size())
            runtime.sources[instrument.source].instrumentId = instrument.uuid.value;

    for (std::size_t i = 0; i < runtime.filterSends.size(); ++i)
    {
        runtime.filters[i] = compileFilter (
            parameters, "Filter " + std::to_string (i + 1) + " ");
        for (std::size_t output = 0; output < runtime.filterSends[i].size(); ++output)
        {
            runtime.filterSendValues[i][output] = static_cast<float> (std::clamp (
                number (parameters, "Input " + std::to_string (i + 1) + " to "
                    + std::string (busNames[outputStart + output]) + " Mixer Gain"),
                0.0, 1.0));
            runtime.filterSends[i][output] = mixerGain (
                runtime.filterSendValues[i][output]);
        }
    }

    RuntimePresetResult result;
    for (std::size_t i = 0; i < runtime.sources.size(); ++i)
    {
        if (! compileSource (runtime.sources[i], parameters, i))
            result.diagnostics.push_back ({RuntimePresetError::UnsupportedSourceType, i + 1, {}});
        runtime.sources[i].config.filter = compileFilter (
            parameters, "Source " + std::to_string (i + 1) + " Filter ");
    }
    const auto filterRouting = number (parameters, "Filter Routing Type");
    if (filterRouting == 0.0)
        runtime.filterRouting = FilterRouting::Serial;
    else if (filterRouting == 2.0)
        runtime.filterRouting = FilterRouting::Summed;
    else if (filterRouting == 3.0)
        runtime.filterRouting = FilterRouting::Mixed;
    else if (filterRouting != 1.0)
        result.diagnostics.push_back ({RuntimePresetError::UnsupportedFilterRouting, 0, {}});
    {
        ParameterReadLog effectReads;
        const ScopedParameterReads scope {effectReads};
        compileEffects (runtime.effects, parameters, result);
        runtime.effectsIdentity = effectReads.hash;
    }
    runtime.mpeSlideRelative =
        number (parameters, "Slide Absolute To Relative Mode Enabled", 1.0) > 0.5;
    compileMpeCurves (document, runtime, result);

    std::string ampField;
    const auto ampEnvelope = compileEnvelope (
        parameters, "Amp Envelope ", true, ampField);
    if (! ampEnvelope)
    {
        const bool unsupportedShape =
            std::abs (number (parameters, "Amp Envelope Attack Slope")) > 1.0
            || std::abs (number (parameters, "Amp Envelope Decay Slope")) > 1.0
            || std::abs (number (parameters, "Amp Envelope Release Slope")) > 1.0;
        result.diagnostics.push_back ({
            unsupportedShape ? RuntimePresetError::UnsupportedCurveShape
                             : RuntimePresetError::UnsupportedEnvelopeRule,
            0, {}, 0, 0, ampField});
    }
    else
    {
        runtime.ampEnvelope = *ampEnvelope;
        for (auto& source : runtime.sources)
        {
            source.config.envelopeLevel = runtime.ampEnvelope.level;
            source.config.attackSeconds = runtime.ampEnvelope.attackSeconds;
            source.config.decaySeconds = runtime.ampEnvelope.decaySeconds;
            source.config.sustainLevel = runtime.ampEnvelope.sustainLevel;
            source.config.releaseSeconds = runtime.ampEnvelope.releaseSeconds;
            source.config.attackCurve = runtime.ampEnvelope.attackCurve;
            source.config.decayCurve = runtime.ampEnvelope.decayCurve;
            source.config.releaseCurve = runtime.ampEnvelope.releaseCurve;
            source.config.envelopeRepeat = runtime.ampEnvelope.repeat;
            source.config.pluckLevel = runtime.ampEnvelope.pluckLevel;
            source.config.pluckWidthSeconds = runtime.ampEnvelope.pluckWidthSeconds;
            source.config.envelopeSync = runtime.ampEnvelope.sync;
            source.config.normalizedAttack = runtime.ampEnvelope.normalizedAttack;
            source.config.normalizedDecay = runtime.ampEnvelope.normalizedDecay;
            source.config.normalizedRelease = runtime.ampEnvelope.normalizedRelease;
        }
    }
    runtime.outputValues = {{
        static_cast<float> (std::clamp (number (parameters, "Output to FX 1 Mixer Gain"), 0.0, 1.0)),
        static_cast<float> (std::clamp (number (parameters, "Output to FX 2 Mixer Gain"), 0.0, 1.0)),
        static_cast<float> (std::clamp (number (parameters, "Output to Dry Mixer Gain"), 0.0, 1.0))}};
    runtime.outputGains = runtime.outputValues;

    if (document.connections().size() > runtime.modulationRoutes.size())
    {
        result.diagnostics.push_back ({
            RuntimePresetError::RouteLimitExceeded, 0, {}, 0, runtime.modulationRoutes.size() + 1});
    }
    std::string envelopeField;
    const auto envelope2 = compileEnvelope (
        parameters, "Envelope 2 ", false, envelopeField);
    if (envelope2)
        runtime.envelope2 = *envelope2;
    const auto triggeredTriangle = [&]
    {
        return number (parameters, "LFO 1 Wave Shape", 3.0) == 4.0
            && number (parameters, "LFO 1 Polarity") == 1.0
            && number (parameters, "LFO 1 Trigger", 1.0) == 1.0
            && number (parameters, "LFO 1 BPM Sync Enabled") == 0.0
            && number (parameters, "LFO 1 Fade") == 0.0;
    };
    const auto legacyLfoCoarse = triggeredTriangle()
        && std::any_of (
            document.connections().begin(), document.connections().end(),
            [&runtime] (const preset::ModMatrixConnection& connection)
            {
                if (connection.source != "LFO 1:0")
                    return false;
                const auto target = slotDestination (
                    connection.destination, ":1");
                return target
                    && runtime.sources[*target].config.source
                        == SourceType::Granular
                    && ! runtime.sources[*target].config.updateGrainPitch;
            });
    std::set<std::pair<std::string_view, std::string_view>> routes;
    std::array<bool, 4> keytrackingCompiled {};
    std::array<bool, 2> multiModCompiled {};
    std::array<bool, 4> envelopeCompiled {};
    std::array<bool, 5> lfoCompiled {};
    std::array<bool, 4> mathCompiled {};
    for (std::size_t route = 0;
         route < document.connections().size() && route < runtime.modulationRoutes.size();
         ++route)
    {
        const auto& connection = document.connections()[route];
        RuntimeModulationSource source {};
        RuntimeModulationDestination destination {};
        std::size_t sourceTarget = 0;
        std::size_t target = 0;
        std::size_t parameter = 0;
        bool baseSetting = false;
        const auto native = indexedSource (connection.source);
        const auto output = outputDestination (connection.destination);
        const auto volume = slotDestination (connection.destination, ":0");
        const auto targetSource = slotDestination (connection.destination, ":1");
        const auto wavetable = slotDestination (connection.destination, ":4");
        const auto rate = slotDestination (connection.destination, ":15");
        const auto size = slotDestination (connection.destination, ":17");
        const auto tilt = slotDestination (connection.destination, ":18");
        const auto random = slotDestination (connection.destination, ":20");
        const auto scan = slotDestination (connection.destination, ":24");
        const auto chorusSpeed = slotDestination (connection.destination, ":14", "Effect ");
        const auto chorusMix = slotDestination (connection.destination, ":16", "Effect ");
        const auto reverbMix = slotDestination (connection.destination, ":57", "Effect ");
        const auto sourceFine = slotDestination (connection.destination, ":2");
        const auto sourcePan = slotDestination (connection.destination, ":3");
        const auto sourceFmAmount1 = slotDestination (connection.destination, ":10");
        const auto sourceFmAmount2 = slotDestination (connection.destination, ":11");
        const auto sourceSend = mixerDestination (
            connection.destination, "Source ", 6, 5);
        const auto filter1Send = mixerDestination (
            connection.destination, "Filter ", 2, 3);
        const auto multiFrequency = slotDestination (
            connection.destination, ":0", "Multi-mod ");
        const auto multiLevel = slotDestination (
            connection.destination, ":1", "Multi-mod ");
        const auto lfoFrequency = slotDestination (
            connection.destination, ":0", "LFO ");
        const auto lfoLevel = slotDestination (
            connection.destination, ":1", "LFO ");
        const auto mathSource1 = slotDestination (
            connection.destination, ":0", "Math ");
        const auto envelopeSustain = slotDestination (
            connection.destination, ":2", "Envelope ");
        const auto envelopeDecay = slotDestination (
            connection.destination, ":1", "Envelope ");
        const auto envelopeLevel = slotDestination (
            connection.destination, ":4", "Envelope ");
        const auto ampInput = indexedAmpSource (connection.source);
        const bool gestureInput = ampInput
            && (connection.source.compare (0, 7, "Strike ") == 0
                || connection.source.compare (0, 6, "Slide ") == 0
                || connection.source.compare (0, 6, "Glide ") == 0
                || connection.source.compare (0, 6, "Press ") == 0
                || connection.source.compare (0, 5, "Lift ") == 0);
        const auto ampOutput = ampDestination (connection.destination);
        if (ampInput && ampOutput)
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = *ampOutput;
        }
        else if (ampInput && envelopeSustain
                 && *envelopeSustain >= 1 && *envelopeSustain < 5)
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = RuntimeModulationDestination::EnvelopeSustain;
            target = *envelopeSustain - 1;
        }
        else if (ampInput && envelopeDecay
                 && *envelopeDecay >= 1 && *envelopeDecay < 5)
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = RuntimeModulationDestination::EnvelopeDecay;
            target = *envelopeDecay - 1;
        }
        else if (ampInput && envelopeLevel
                 && *envelopeLevel >= 2 && *envelopeLevel < 5)
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = RuntimeModulationDestination::EnvelopeLevel;
            target = *envelopeLevel - 1;
        }
        else if (ampInput && (lfoFrequency || lfoLevel)
                 && lfoFrequency.value_or (lfoLevel.value_or (5)) < 5
                 && ! (connection.source == "Slide 1:0"
                       && connection.destination == "LFO 1:1"
                       && legacyLfoCoarse))
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = lfoFrequency
                ? RuntimeModulationDestination::LfoFrequency
                : RuntimeModulationDestination::LfoLevel;
            target = lfoFrequency.value_or (lfoLevel.value_or (0));
        }
        else if (ampInput && mathSource1 && *mathSource1 < 4)
        {
            source = ampInput->kind;
            sourceTarget = ampInput->target;
            destination = RuntimeModulationDestination::MathSource1;
            target = *mathSource1;
        }
        else if (connection.source == "Amp Envelope:0" && output)
        {
            source = RuntimeModulationSource::AmpEnvelope;
            destination = *output;
        }
        else if (connection.source == "Amp Envelope:0" && volume)
        {
            source = RuntimeModulationSource::AmpEnvelope;
            destination = RuntimeModulationDestination::SourceLevel;
            target = *volume;
        }
        else if (connection.source == "Amp Envelope:0" && scan)
        {
            source = RuntimeModulationSource::AmpEnvelope;
            destination = RuntimeModulationDestination::GranularScanRate;
            target = *scan;
            baseSetting = runtime.sources[target].config.source != SourceType::Granular;
        }
        else if (connection.source == "Strike 1:0"
                 && (connection.destination == "Amp Envelope:4"
                     || connection.destination == "Envelope 2:4"))
        {
            source = RuntimeModulationSource::Strike;
            destination = connection.destination == "Amp Envelope:4"
                ? RuntimeModulationDestination::AmpEnvelopeLevel
                : RuntimeModulationDestination::Envelope2Level;
        }
        else if ((connection.source == "Envelope 2:0" || connection.source == "Strike 1:0")
                 && (connection.destination == "Filter 1:0" || wavetable || tilt))
        {
            source = connection.source == "Envelope 2:0"
                ? RuntimeModulationSource::Envelope2 : RuntimeModulationSource::Strike;
            destination = wavetable ? RuntimeModulationDestination::WavetablePosition
                        : tilt ? RuntimeModulationDestination::GranularTilt
                               : RuntimeModulationDestination::Filter1Cutoff;
            target = wavetable.value_or (tilt.value_or (0));
            const auto type = runtime.sources[target].config.source;
            baseSetting = (wavetable && type != SourceType::WavetableAsset)
                       || (tilt && type != SourceType::Granular);
        }
        else if (connection.source == "Slide 1:0" && connection.destination == "Filter 1:0")
        {
            source = RuntimeModulationSource::Slide;
            destination = RuntimeModulationDestination::Filter1Cutoff;
        }
        else if (connection.source == "Slide 1:0" && connection.destination == "LFO 1:1"
                 && legacyLfoCoarse)
        {
            source = RuntimeModulationSource::Slide;
            destination = RuntimeModulationDestination::Lfo1Level;
        }
        else if (connection.source == "LFO 1:0" && targetSource && legacyLfoCoarse
                 && runtime.sources[*targetSource].config.source == SourceType::Granular
                 && ! runtime.sources[*targetSource].config.updateGrainPitch)
        {
            runtime.lfo1Level = static_cast<float> (std::clamp (number (parameters, "LFO 1 Level", 1.0), 0.0, 1.0));
            runtime.lfo1Hz = static_cast<float> (40.0 * std::clamp (number (parameters, "LFO 1 Frequency", 0.1), 0.0, 1.0));
            source = RuntimeModulationSource::Lfo1;
            destination = RuntimeModulationDestination::SourceCoarse;
            target = *targetSource;
        }
        else if (connection.source == "Press 1:0" && random)
        {
            source = RuntimeModulationSource::Press;
            destination = RuntimeModulationDestination::GranularPitchRandom;
            target = *random;
            baseSetting = runtime.sources[target].config.source != SourceType::Granular;
        }
        else if (const auto macro = macroSourceIndex (connection.source);
                 macro && volume)
        {
            source = static_cast<RuntimeModulationSource> (
                static_cast<int> (RuntimeModulationSource::Macro1) + *macro);
            destination = RuntimeModulationDestination::SourceLevel;
            target = *volume;
        }
        else if (connection.source == "Macro:0" && connection.destination == "Filter 2:0")
        {
            source = RuntimeModulationSource::Macro1;
            destination = RuntimeModulationDestination::Filter2Cutoff;
        }
        else if (connection.source == "Macro:1" && (rate || size))
        {
            source = RuntimeModulationSource::Macro2;
            destination = rate ? RuntimeModulationDestination::GranularRate : RuntimeModulationDestination::GranularSize;
            target = rate.value_or (size.value_or (0));
            baseSetting = runtime.sources[target].config.source != SourceType::Granular;
        }
        else if (connection.source == "Macro:2" && (connection.destination == "Amp Envelope:0"
                 || connection.destination == "Envelope 2:0"))
        {
            source = RuntimeModulationSource::Macro3;
            destination = connection.destination == "Amp Envelope:0"
                ? RuntimeModulationDestination::AmpAttack : RuntimeModulationDestination::Envelope2Attack;
        }
        else if ((connection.source == "Macro:3" && chorusSpeed) || (connection.source == "Macro:4" && chorusMix))
        {
            source = chorusSpeed ? RuntimeModulationSource::Macro4 : RuntimeModulationSource::Macro5;
            destination = chorusSpeed ? RuntimeModulationDestination::ChorusSpeed : RuntimeModulationDestination::ChorusMix;
            target = chorusSpeed.value_or (chorusMix.value_or (0));
            const auto& slot = runtime.effects.slots[target];
            baseSetting = ! slot.enabled || slot.type != EffectType::Chorus;
        }
        else if (connection.source == "Slide 1:0" && reverbMix)
        {
            source = RuntimeModulationSource::Slide;
            destination = RuntimeModulationDestination::BigReverbMix;
            target = *reverbMix;
            const auto& slot = runtime.effects.slots[target];
            baseSetting = ! slot.enabled || slot.type != EffectType::BigReverb;
        }
        else if (connection.source == "Glidetracking:0" && targetSource)
        {
            source = RuntimeModulationSource::Glide;
            destination = RuntimeModulationDestination::SourceCoarse;
            target = *targetSource;
        }
        else if (const auto pitchMacro = macroSourceIndex (connection.source);
                 pitchMacro && targetSource)
        {
            source = static_cast<RuntimeModulationSource> (
                static_cast<int> (RuntimeModulationSource::Macro1) + *pitchMacro);
            destination = RuntimeModulationDestination::SourceCoarse;
            target = *targetSource;
        }
        else if ((native || ampInput)
                 && (output || volume || (gestureInput && targetSource)
                     || sourceFine || sourcePan
                     || (gestureInput && (sourceFmAmount1 || sourceFmAmount2)) || wavetable
                     || connection.destination == "Amp Envelope:4"
                     || connection.destination == "Filter 1:0"
                     || sourceSend || (filter1Send && filter1Send->first == 0)))
        {
            const auto input = native ? *native : *ampInput;
            source = input.kind;
            sourceTarget = input.target;
            if (output)
                destination = *output;
            else if (connection.destination == "Amp Envelope:4")
                destination = RuntimeModulationDestination::AmpEnvelopeLevel;
            else if (connection.destination == "Filter 1:0")
                destination = RuntimeModulationDestination::Filter1Cutoff;
            else if (volume)
            {
                destination = RuntimeModulationDestination::SourceLevel;
                target = *volume;
            }
            else if (targetSource)
            {
                destination = RuntimeModulationDestination::SourceCoarse;
                target = *targetSource;
            }
            else if (sourceFine || sourcePan)
            {
                destination = sourceFine ? RuntimeModulationDestination::SourceFine
                                         : RuntimeModulationDestination::SourcePan;
                target = sourceFine.value_or (sourcePan.value_or (0));
            }
            else if (sourceFmAmount1 || sourceFmAmount2)
            {
                destination = sourceFmAmount1
                    ? RuntimeModulationDestination::SourceFmAmount1
                    : RuntimeModulationDestination::SourceFmAmount2;
                target = sourceFmAmount1.value_or (sourceFmAmount2.value_or (0));
                baseSetting = runtime.sources[target].config.source
                    != SourceType::WavetableAsset;
            }
            else if (sourceSend)
            {
                destination = RuntimeModulationDestination::SourceSend;
                target = sourceSend->first;
                parameter = sourceSend->second;
            }
            else if (filter1Send)
            {
                destination = RuntimeModulationDestination::Filter1Send;
                target = 0;
                parameter = filter1Send->second;
            }
            else
            {
                destination = RuntimeModulationDestination::WavetablePosition;
                target = *wavetable;
                baseSetting =
                    runtime.sources[target].config.source != SourceType::WavetableAsset;
            }
        }
        else if ((multiFrequency || multiLevel)
                 && (native || macroSourceIndex (connection.source)
                     || connection.source == "Strike 1:0"
                     || connection.source == "Slide 1:0"
                     || connection.source == "Press 1:0"))
        {
            if (native)
            {
                source = native->kind;
                sourceTarget = native->target;
            }
            else if (const auto multiMacro = macroSourceIndex (connection.source))
                source = static_cast<RuntimeModulationSource> (
                    static_cast<int> (RuntimeModulationSource::Macro1) + *multiMacro);
            else
                source = connection.source == "Strike 1:0"
                    ? RuntimeModulationSource::Strike
                    : connection.source == "Slide 1:0"
                        ? RuntimeModulationSource::Slide
                        : RuntimeModulationSource::Press;
            destination = multiFrequency ? RuntimeModulationDestination::MultiModFrequency
                                         : RuntimeModulationDestination::MultiModLevel;
            target = multiFrequency.value_or (multiLevel.value_or (0));
            if (target >= runtime.noteSources->multiMods.size())
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1});
                continue;
            }
        }
        else
        {
            const auto rejected = rejectedRouteField (connection, parameters);
            if (! rejected.empty())
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1, rejected});
                continue;
            }
            baseSetting = true;
        }

        const auto weight = preset::parseStoredNumber (connection.weight.value);
        // A route with zero weight and no curve points has no effect. It still counts as a pair.
        if (connection.nodes.empty() && weight && *weight == 0.0)
        {
            if (! routes.emplace (connection.source, connection.destination).second)
                result.diagnostics.push_back ({
                    RuntimePresetError::DuplicateRoute, 0, {}, 0, route + 1});
            continue;
        }
        const auto curve = compileStoredCurve (connection.nodes, 0.0F, 1.0F);
        if (! weight || ! curve.valid()
            || *weight < -std::numeric_limits<float>::max()
            || *weight > std::numeric_limits<float>::max()
            || ! std::isfinite (static_cast<float> (*weight)))
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, route + 1,
                curve.error == ModulationCurveError::None ? "weight" : "curve", curve.error});
            continue;
        }
        if (! routes.emplace (connection.source, connection.destination).second)
            result.diagnostics.push_back ({
                RuntimePresetError::DuplicateRoute, 0, {}, 0, route + 1});
        // Keep the stored setting when an older file routes a control outside the live graph.
        if (baseSetting)
            continue;
        if ((source == RuntimeModulationSource::Envelope2 || destination == RuntimeModulationDestination::Envelope2Attack)
            && ! envelope2)
        {
            if (! connection.inherited)
                result.diagnostics.push_back ({RuntimePresetError::UnsupportedEnvelope2Rule, 0, {}, 0, 0, envelopeField});
            continue;
        }
        if (destination == RuntimeModulationDestination::LfoLevel
            || destination == RuntimeModulationDestination::LfoFrequency)
        {
            if (target >= lfoCompiled.size()
                || (! lfoCompiled[target]
                    && ! compileLfoLane (
                        parameters, target, runtime.noteSources->lfos[target])))
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            lfoCompiled[target] = true;
            runtime.noteSources->lfoCompiled[target] = true;
        }
        if (destination == RuntimeModulationDestination::MathSource1)
        {
            if (target >= mathCompiled.size()
                || (! mathCompiled[target]
                    && ! compileMathLane (
                        parameters, target, runtime.noteSources->maths[target])))
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            mathCompiled[target] = true;
            runtime.noteSources->mathCompiled[target] = true;
        }
        if (destination == RuntimeModulationDestination::EnvelopeSustain
            || destination == RuntimeModulationDestination::EnvelopeDecay
            || destination == RuntimeModulationDestination::EnvelopeLevel)
        {
            if (target >= envelopeCompiled.size()
                || (! envelopeCompiled[target]
                    && ! [&]
                    {
                        std::string rejected;
                        const auto envelope = compileEnvelope (
                            parameters,
                            "Envelope " + std::to_string (target + 2) + " ",
                            false, rejected);
                        if (! envelope)
                            return false;
                        runtime.noteSources->envelopes[target] = *envelope;
                        return true;
                    }()))
            {
                if (! connection.inherited)
                    result.diagnostics.push_back ({
                        RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            envelopeCompiled[target] = true;
            runtime.noteSources->envelopeCompiled[target] = true;
        }
        if (source == RuntimeModulationSource::Keytracking)
        {
            if (! keytrackingCompiled[sourceTarget])
                keytrackingCompiled[sourceTarget] = compileKeytrackingLane (
                    document, sourceTarget,
                    runtime.noteSources->keytracking[sourceTarget]);
            if (! keytrackingCompiled[sourceTarget])
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
        }
        else if (source == RuntimeModulationSource::Randomise)
        {
            const auto polarity = requiredNumber (
                parameters, "Randomise " + std::to_string (sourceTarget + 1));
            if (! polarity || (*polarity != 0.0F && *polarity != 1.0F))
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            runtime.noteSources->randomiseBipolar[sourceTarget] =
                *polarity == 0.0F;
        }
        else if (source == RuntimeModulationSource::FlipFlop)
        {
            const auto polarity = requiredNumber (parameters, "Flip Flop 1");
            if (! polarity || (*polarity != 0.0F && *polarity != 1.0F))
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            runtime.noteSources->flipFlopBipolar = *polarity == 0.0F;
        }
        else if (source == RuntimeModulationSource::Envelope)
        {
            if (! envelopeCompiled[sourceTarget])
            {
                std::string rejected;
                const auto envelope = compileEnvelope (
                    parameters, "Envelope " + std::to_string (sourceTarget + 2) + " ",
                    false, rejected);
                if (envelope)
                {
                    runtime.noteSources->envelopes[sourceTarget] = *envelope;
                    envelopeCompiled[sourceTarget] = true;
                    runtime.noteSources->envelopeCompiled[sourceTarget] = true;
                }
            }
            if (! envelopeCompiled[sourceTarget])
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
        }
        else if (source == RuntimeModulationSource::Lfo)
        {
            if (! lfoCompiled[sourceTarget]
                && compileLfoLane (
                    parameters, sourceTarget,
                    runtime.noteSources->lfos[sourceTarget]))
            {
                lfoCompiled[sourceTarget] = true;
                runtime.noteSources->lfoCompiled[sourceTarget] = true;
            }
            if (! lfoCompiled[sourceTarget])
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
        }
        else if (source == RuntimeModulationSource::Math)
        {
            if (! mathCompiled[sourceTarget]
                && compileMathLane (
                    parameters, sourceTarget,
                    runtime.noteSources->maths[sourceTarget]))
            {
                mathCompiled[sourceTarget] = true;
                runtime.noteSources->mathCompiled[sourceTarget] = true;
            }
            if (! mathCompiled[sourceTarget])
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
        }
        const auto multiTarget =
            source == RuntimeModulationSource::MultiMod
                ? std::optional<std::size_t> {sourceTarget}
                : destination == RuntimeModulationDestination::MultiModFrequency
                    || destination == RuntimeModulationDestination::MultiModLevel
                        ? std::optional<std::size_t> {target}
                        : std::nullopt;
        if (multiTarget)
        {
            if (! multiModCompiled[*multiTarget])
                multiModCompiled[*multiTarget] = compileMultiModLane (
                    document, parameters, *multiTarget,
                    runtime.noteSources->multiMods[*multiTarget]);
            if (! multiModCompiled[*multiTarget])
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedModulationRule, 0, {}, 0, route + 1});
                continue;
            }
            if (destination == RuntimeModulationDestination::MultiModFrequency
                && ! runtime.noteSources->multiMods[*multiTarget].trigger
                && static_cast<float> (*weight) != 0.0F
                && ! (source >= RuntimeModulationSource::Macro1
                      && source <= RuntimeModulationSource::Macro5))
            {
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1});
                continue;
            }
        }
        if (source == RuntimeModulationSource::MultiMod
            && (destination == RuntimeModulationDestination::MultiModFrequency
                || destination == RuntimeModulationDestination::MultiModLevel)
            && static_cast<float> (*weight) != 0.0F)
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1});
            continue;
        }
        runtime.modulationRoutes[runtime.modulationRouteCount++] = {
            source, destination, target, static_cast<float> (*weight),
            curve.curve, sourceTarget, parameter};
    }
    if (! result.diagnostics.empty() || assets == nullptr)
        return result;

    const bool soloActive = hasSolo (runtime);
    for (std::size_t i = 0; i < runtime.sources.size(); ++i)
    {
        auto& source = runtime.sources[i];
        if (! hasSend (runtime, i, soloActive))
            continue;

        auto& config = source.config;
        const bool wavetable = config.source == SourceType::WavetableAsset;
        const auto& assetId = wavetable ? source.wavetableId : source.instrumentId;
        if (! assetId.empty())
        {
            if (wavetable)
                config.wavetable = assets->resolveWavetable (assetId);
            else if (config.source == SourceType::Sampler || config.source == SourceType::Granular)
            {
                const auto sample = assets->resolveSample (assetId);
                config.sampleAudio = sample.audio;
                config.sampleRegions = sample.regions;
                config.sampleRegionCount = sample.regionCount;
            }
        }
        if (! config.hasUsableAsset())
            result.diagnostics.push_back ({RuntimePresetError::MissingAsset, i + 1, assetId});
    }
    if (result.diagnostics.empty())
        result.preset = std::move (runtime);
    return result;
}

RuntimePresetResult compileRuntimePreset (const preset::PresetDocument& document, const AssetResolver& assets)
{
    if (! document.valid())
    {
        // Most factory presets use an older format. The compiler reads the same 2.0.11 copy that Save As writes.
        if (! preset::playable (document))
            return {std::nullopt, {{RuntimePresetError::InvalidDocument, 0, {}}}};
        const auto upgraded = preset::upgradeTo2011 (document);
        if (! upgraded.valid())
        {
            if (upgraded.diagnostics.front().code == "unsupported-version")
                return {std::nullopt, {{
                    RuntimePresetError::InvalidDocument, 0, {}}}};
            return {std::nullopt, {{
                RuntimePresetError::InvalidDocument, 0, {}, 0, 0,
                upgraded.diagnostics.front().message,
                ModulationCurveError::None}}};
        }
        return compileRuntimePreset (*upgraded.document, assets);
    }

    Parameters parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace (parameter.id, parameter.value.value);
    return compileParameters (document, parameters, &assets);
}

std::vector<std::size_t> rejectedRuntimeRoutes (const preset::PresetDocument& document)
{
    if (! document.valid())
    {
        if (! preset::playable (document))
            return {};
        const auto upgraded = preset::upgradeTo2011 (document);
        return upgraded.valid() ? rejectedRuntimeRoutes (*upgraded.document) : std::vector<std::size_t> {};
    }

    Parameters parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace (parameter.id, parameter.value.value);
    const auto result = compileParameters (document, parameters, nullptr);
    std::set<std::size_t> routes;
    for (const auto& diagnostic : result.diagnostics)
    {
        if (diagnostic.error == RuntimePresetError::RouteLimitExceeded && diagnostic.route != 0)
        {
            for (auto route = diagnostic.route; route <= document.connections().size(); ++route)
                routes.insert (route);
            continue;
        }
        routes.insert (diagnostic.route);
    }
    return {routes.begin(), routes.end()};
}

std::vector<std::string> runtimePresetParameterIds (const preset::PresetDocument& document)
{
    if (! document.valid())
        return {};

    static constexpr std::array<std::string_view, 21> choices {
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
        "11", "12", "13", "14", "15", "16", "17", "18", "19", "20"};
    const auto endsWith = [] (std::string_view text, std::string_view suffix)
    {
        return text.size() >= suffix.size() && text.substr (text.size() - suffix.size()) == suffix;
    };
    Parameters parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace (parameter.id, parameter.value.value);
    // The map keys borrow these strings. Set nodes do not move when the set grows.
    std::set<std::string> found;
    const auto compile = [&]
    {
        std::vector<std::string> names;
        ParameterReadLog log;
        log.names = &names;
        const ScopedParameterReads scope {log};
        static_cast<void> (compileParameters (document, parameters, nullptr));
        found.insert (names.begin(), names.end());
    };
    // Sets one value for a compile, then restores the document value.
    const auto withValue = [&] (std::string_view name, std::string_view value, const auto& action)
    {
        const auto entry = parameters.find (name);
        const auto previous = entry == parameters.end() ? std::optional<std::string_view> {}
                                                         : std::optional<std::string_view> {entry->second};
        parameters[name] = value;
        action();
        if (previous)
            parameters[name] = *previous;
        else
            parameters.erase (name);
    };

    // Each type and switch selects other settings, so try every type with all switches off, then on.
    compile();
    std::size_t known = 0;
    while (found.size() != known)
    {
        known = found.size();
        for (const auto state : {choices[0], choices[1]})
        {
            std::vector<std::string_view> switches;
            std::vector<std::string_view> types;
            for (const auto& name : found)
            {
                if (endsWith (name, " Enabled"))
                    switches.push_back (name);
                else if (endsWith (name, " Type"))
                    types.push_back (name);
            }
            std::vector<std::optional<std::string_view>> saved;
            for (const auto name : switches)
            {
                const auto entry = parameters.find (name);
                saved.push_back (entry == parameters.end() ? std::optional<std::string_view> {}
                                                           : std::optional<std::string_view> {entry->second});
                parameters[name] = state;
            }
            withValue ("Effects Bypass", choices[0], [&]
            {
                compile();
                for (const auto type : types)
                    for (const auto choice : choices)
                        withValue (type, choice, compile);
            });
            for (std::size_t i = 0; i < switches.size(); ++i)
            {
                if (saved[i])
                    parameters[switches[i]] = *saved[i];
                else
                    parameters.erase (switches[i]);
            }
        }
    }
    return {found.begin(), found.end()};
}

bool PresetProcessor::sourceActive (const std::size_t source) const noexcept
{
    return source < configuredSources.size() && configuredSources[source];
}

void PresetProcessor::releaseModulationChannel (
    const int channel, const bool allSoundOff) noexcept
{
    for (auto& voice : noteModulation)
    {
        if (! voice.active || voice.channel != channel)
            continue;
        if (allSoundOff)
        {
            voice = {};
            continue;
        }
        voice.release = true;
        for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
        {
            auto& playhead = voice.multiMod[lane];
            const auto& config = multiMods[lane];
            playhead.release = true;
            if (config.mode == MultiModMode::Loop && config.release)
                playhead.position = config.loopEnd;
        }
    }
    channelSlide[static_cast<std::size_t> (channel - 1)] =
        detail::defaultMpeSlide;
}

MidiEvent PresetProcessor::annotateModulationEvent (const MidiEvent& event) noexcept
{
    auto annotated = event;
    if (event.type == MidiEvent::Type::Reset)
    {
        noteModulation = {};
        channelSlide.fill (detail::defaultMpeSlide);
        freeMultiMod = {};
        for (std::size_t lane = 0; lane < freeLfos.size(); ++lane)
            freeLfos[lane] = {
                0.0, 0.0, 0.0F,
                0x9E3779B9U ^ static_cast<std::uint32_t> (lane + 1) * 0x85EBCA6BU};
        for (std::size_t stream = 0; stream < streams.size(); ++stream)
            for (std::size_t lane = 0; lane < streams[stream].randomise.size(); ++lane)
                streams[stream].randomise[lane] =
                    detail::noteRandomiseSeed (stream, lane);
        for (auto& stream : streams)
            stream.nextFlipFlop = false;
        nextModulationSerial = 0;
        lastTempoBpm = 120.0;
        return annotated;
    }
    if (event.channel < 1 || event.channel > 16)
        return annotated;
    if (event.type == MidiEvent::Type::PitchBend)
    {
        if (event.value < 0 || event.value > 16383)
            return annotated;
        const auto glide = static_cast<float> (event.value - 8192) / 8192.0F;
        for (auto& voice : noteModulation)
            if (voice.active && ! voice.release && voice.channel == event.channel)
                voice.glide = glide;
        return annotated;
    }
    if (event.type == MidiEvent::Type::ControlChange)
    {
        if (event.controller != 74 || event.value < 0 || event.value > 127)
            return annotated;
        channelSlide[static_cast<std::size_t> (event.channel - 1)] = event.value;
        for (auto& voice : noteModulation)
            if (voice.active && ! voice.release && voice.channel == event.channel)
            {
                if (voice.slideOriginPending)
                    voice.slideOrigin = event.value;
                voice.slide = detail::mpeSlidePosition (
                    mpeSlideRelative, voice.slideOrigin, event.value);
            }
        return annotated;
    }
    if (event.type == MidiEvent::Type::ChannelPressure)
    {
        if (event.value < 0 || event.value > 127)
            return annotated;
        const auto press = static_cast<float> (event.value) / 127.0F;
        for (auto& voice : noteModulation)
            if (voice.active && ! voice.release && voice.channel == event.channel)
                voice.press = press;
        return annotated;
    }
    if (event.type == MidiEvent::Type::AllNotesOff)
    {
        releaseModulationChannel (event.channel, false);
        return annotated;
    }
    if (event.type == MidiEvent::Type::AllSoundOff)
    {
        releaseModulationChannel (event.channel, true);
        return annotated;
    }
    if (event.type != MidiEvent::Type::NoteOn && event.type != MidiEvent::Type::NoteOff)
        return annotated;
    if (event.note < 0 || event.note > 127
        || event.velocity < 0 || event.velocity > 127)
        return annotated;
    const bool noteOff = event.type == MidiEvent::Type::NoteOff || event.velocity == 0;
    if (noteOff)
    {
        for (auto& voice : noteModulation)
        {
            if (! voice.active || voice.release || voice.channel != event.channel
                || voice.note != event.note || voice.local != event.local)
                continue;
            voice.release = true;
            voice.lift = static_cast<float> (event.velocity) / 127.0F;
            for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
            {
                auto& playhead = voice.multiMod[lane];
                playhead.release = true;
                const auto& config = multiMods[lane];
                if (config.mode == MultiModMode::Loop && config.release)
                    playhead.position = config.loopEnd;
            }
        }
        const auto held = std::any_of (
            noteModulation.begin(), noteModulation.end(),
            [event] (const NoteModulationState& voice)
            {
                return voice.active && ! voice.release
                    && voice.channel == event.channel;
            });
        if (! held)
            channelSlide[static_cast<std::size_t> (event.channel - 1)] =
                detail::defaultMpeSlide;
        return annotated;
    }

    auto selected = noteModulation.end();
    for (auto voice = noteModulation.begin(); voice != noteModulation.end(); ++voice)
    {
        if (voice->active && ! voice->release && voice->channel == event.channel
            && voice->note == event.note && voice->local == event.local)
        {
            selected = voice;
            break;
        }
    }
    if (selected == noteModulation.end())
    {
        selected = std::find_if (
            noteModulation.begin(), noteModulation.end(),
            [] (const NoteModulationState& voice) { return ! voice.active; });
    }
    if (selected == noteModulation.end())
    {
        selected = std::min_element (
            noteModulation.begin(), noteModulation.end(),
            [] (const NoteModulationState& first, const NoteModulationState& second)
            {
                return first.serial < second.serial;
            });
    }
    const auto streamIndex = static_cast<std::size_t> (
        std::min<int> (event.stream, static_cast<int> (streams.size() - 1)));
    auto& stream = streams[streamIndex];
    *selected = {};
    selected->active = true;
    selected->channel = event.channel;
    selected->note = event.note;
    selected->local = event.local;
    selected->stream = event.stream;
    selected->serial = ++nextModulationSerial;
    selected->strike = static_cast<float> (event.velocity) / 127.0F;
    selected->slideOrigin =
        channelSlide[static_cast<std::size_t> (event.channel - 1)];
    selected->slideOriginPending = true;
    selected->slide = detail::mpeSlidePosition (
        mpeSlideRelative, selected->slideOrigin, selected->slideOrigin);
    for (std::size_t lane = 0; lane < selected->lfos.size(); ++lane)
    {
        selected->lfos[lane].random =
            0x6D2B79F5U ^ static_cast<std::uint32_t> (selected->serial * (lane + 1));
        selected->lfos[lane].sample =
            detail::noteRandomiseValue (selected->lfos[lane].random);
    }
    for (std::size_t lane = 0; lane < stream.randomise.size(); ++lane)
    {
        stream.randomise[lane] =
            detail::nextNoteRandomise (stream.randomise[lane]);
        selected->randomise[lane] =
            detail::noteRandomiseValue (stream.randomise[lane]);
    }
    selected->flipFlop = stream.nextFlipFlop;
    stream.nextFlipFlop = ! stream.nextFlipFlop;
    annotated.presetVoice = static_cast<std::int8_t> (selected - noteModulation.begin());
    annotated.presetSerial = selected->serial;
    return annotated;
}

float PresetProcessor::modulationSourceValue (
    const RuntimeModulationRoute& route, const NoteModulationState* voice,
    const PerformanceSnapshot& performance, bool& bipolar) const noexcept
{
    bipolar = false;
    switch (route.source)
    {
    case RuntimeModulationSource::Macro1:
    case RuntimeModulationSource::Macro2:
    case RuntimeModulationSource::Macro3:
    case RuntimeModulationSource::Macro4:
    case RuntimeModulationSource::Macro5:
    {
        const std::array<float, 5> controls {{
            performance.macro1, performance.macro2, performance.macro3,
            performance.x, performance.y}};
        const auto index = static_cast<std::size_t> (route.source)
            - static_cast<std::size_t> (RuntimeModulationSource::Macro1);
        return std::isfinite (controls[index])
            ? std::clamp (controls[index], 0.0F, 1.0F) : 0.0F;
    }
    case RuntimeModulationSource::Strike:
        return voice == nullptr || route.sourceTarget >= mpeCurves.strike.size()
            ? 0.0F : evaluateModulationCurve (
                mpeCurves.strike[route.sourceTarget], voice->strike);
    case RuntimeModulationSource::Glide:
        if (voice == nullptr)
            return 0.0F;
        bipolar = true;
        return route.sourceTarget < mpeCurves.glide.size()
            ? evaluateModulationCurve (mpeCurves.glide[route.sourceTarget], voice->glide)
            : voice->glide;
    case RuntimeModulationSource::Slide:
        bipolar = mpeSlideRelative;
        return voice == nullptr || route.sourceTarget >= mpeCurves.slide.size()
            ? 0.0F : evaluateModulationCurve (
                mpeCurves.slide[route.sourceTarget], voice->slide);
    case RuntimeModulationSource::Press:
        return voice == nullptr || route.sourceTarget >= mpeCurves.press.size()
            ? 0.0F : evaluateModulationCurve (
                mpeCurves.press[route.sourceTarget], voice->press);
    case RuntimeModulationSource::Lift:
        return voice == nullptr || route.sourceTarget >= mpeCurves.lift.size()
            ? 0.0F : evaluateModulationCurve (
                mpeCurves.lift[route.sourceTarget], voice->lift);
    case RuntimeModulationSource::Keytracking:
        return voice == nullptr ? 0.0F
            : evaluateModulationCurve (
                keytracking[route.sourceTarget].curve,
                std::min (static_cast<float> (voice->note) / 120.0F, 1.0F));
    case RuntimeModulationSource::Randomise:
        if (voice == nullptr)
            return 0.0F;
        bipolar = randomiseBipolar[route.sourceTarget];
        return bipolar ? 2.0F * voice->randomise[route.sourceTarget] - 1.0F
                       : voice->randomise[route.sourceTarget];
    case RuntimeModulationSource::FlipFlop:
        if (voice == nullptr)
            return 0.0F;
        bipolar = flipFlopBipolar;
        return flipFlopBipolar ? (voice->flipFlop ? 1.0F : -1.0F)
                               : (voice->flipFlop ? 1.0F : 0.0F);
    default:
        return 0.0F;
    }
}

std::array<VoiceModulationFrame, mpeVoiceCount>
PresetProcessor::modulationFrames (
    const PerformanceSnapshot& performance) noexcept
{
    std::array<VoiceModulationFrame, mpeVoiceCount> frames {};
    const std::array<float, 5> performanceValues {{
        std::isfinite (performance.macro1) ? std::clamp (performance.macro1, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.macro2) ? std::clamp (performance.macro2, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.macro3) ? std::clamp (performance.macro3, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.x) ? std::clamp (performance.x, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.y) ? std::clamp (performance.y, 0.0F, 1.0F) : 0.0F}};
    for (std::size_t voiceIndex = 0; voiceIndex < noteModulation.size(); ++voiceIndex)
    {
        auto& voice = noteModulation[voiceIndex];
        auto& frame = frames[voiceIndex];
        frame.active = voice.active;
        frame.note = voice.note;
        frame.performance = performanceValues;
        frame.slideBipolar = mpeSlideRelative;
        frame.randomise = voice.randomise;
        frame.flipFlop = voice.flipFlop;
        if (! voice.active)
            continue;
        for (std::size_t lane = 0; lane < frame.strike.size(); ++lane)
        {
            frame.strike[lane] = evaluateModulationCurve (
                mpeCurves.strike[lane], voice.strike);
            frame.glide[lane] = evaluateModulationCurve (
                mpeCurves.glide[lane], voice.glide);
            frame.slide[lane] = evaluateModulationCurve (
                mpeCurves.slide[lane], voice.slide);
            frame.press[lane] = evaluateModulationCurve (
                mpeCurves.press[lane], voice.press);
            frame.lift[lane] = evaluateModulationCurve (
                mpeCurves.lift[lane], voice.lift);
        }
        frame.glideTracking = voice.glide;

        const auto routeSum = [&] (
            const RuntimeModulationDestination destination,
            const std::size_t lane)
        {
            float offset = 0.0F;
            for (std::size_t routeIndex = 0;
                 routeIndex < modulationRouteCount; ++routeIndex)
            {
                const auto& route = (*modulationRoutes)[routeIndex];
                if (route.destination != destination || route.target != lane)
                    continue;
                bool bipolar = false;
                const auto value = modulationSourceValue (
                    route, &voice, performance, bipolar);
                offset += bipolar
                    ? evaluateBipolarModulationRoute (
                        route.curve, route.weight, value)
                    : evaluateModulationRoute (
                        route.curve, route.weight, value);
            }
            return offset;
        };

        for (std::size_t lane = 0; lane < modulationEnvelopes.size(); ++lane)
            if (envelopeCompiled[lane])
            {
                auto settings = modulationEnvelopes[lane];
                settings.sustainLevel = std::clamp (
                    settings.sustainLevel + routeSum (
                        RuntimeModulationDestination::EnvelopeSustain, lane),
                    0.0F, 1.0F);
                settings.level = std::clamp (
                    settings.level + routeSum (
                        RuntimeModulationDestination::EnvelopeLevel, lane),
                    0.0F, 1.0F);
                settings.normalizedDecay = std::clamp (
                    settings.normalizedDecay + routeSum (
                        RuntimeModulationDestination::EnvelopeDecay, lane),
                    0.0F, 1.0F);
                settings.decaySeconds = 0.0001F
                    + (32.0F - 0.0001F)
                        * settings.normalizedDecay * settings.normalizedDecay;
                frame.envelopes[lane] = settings.level
                    * voice.envelopes[lane].next (
                        settings, rate, voice.release);
            }

        const auto wave = [] (const RuntimeLfo::Shape shape, const double phase)
        {
            switch (shape)
            {
            case RuntimeLfo::Shape::Square:
                return phase < 0.5 ? 0.0F : 1.0F;
            case RuntimeLfo::Shape::SawRise:
                return static_cast<float> (phase);
            case RuntimeLfo::Shape::SawFall:
                return static_cast<float> (1.0 - phase);
            case RuntimeLfo::Shape::Sine:
                return static_cast<float> (
                    0.5 + 0.5 * std::sin (2.0 * 3.141592653589793 * phase));
            case RuntimeLfo::Shape::Triangle:
                return static_cast<float> (1.0 - 4.0 * std::abs (phase - 0.5));
            case RuntimeLfo::Shape::Random:
            case RuntimeLfo::Shape::SampleHold:
                return 0.0F;
            }
            return 0.0F;
        };
        for (std::size_t lane = 0; lane < lfos.size(); ++lane)
        {
            if (! lfoCompiled[lane])
                continue;
            const auto& config = lfos[lane];
            const auto& playhead = config.trigger
                ? voice.lfos[lane] : freeLfos[lane];
            const auto raw = config.shape == RuntimeLfo::Shape::Random
                    || config.shape == RuntimeLfo::Shape::SampleHold
                ? playhead.sample : wave (config.shape, playhead.phase);
            const auto fade = std::clamp (
                static_cast<float> (playhead.age / config.fadeSeconds), 0.0F, 1.0F);
            const auto value = config.bipolar ? 2.0F * raw - 1.0F : raw;
            const auto level = std::clamp (
                config.level + routeSum (
                    RuntimeModulationDestination::LfoLevel, lane),
                0.0F, 1.0F);
            frame.lfos[lane] = level * fade * value;
        }

        for (std::size_t lane = 0; lane < maths.size(); ++lane)
        {
            if (! mathCompiled[lane])
                continue;
            const auto& config = maths[lane];
            auto& state = voice.maths[lane];
            const auto first = std::clamp (
                config.first + routeSum (
                    RuntimeModulationDestination::MathSource1, lane),
                0.0F, 1.0F);
            float value = 0.0F;
            switch (config.mode)
            {
            case RuntimeMath::Mode::Add:
                value = (first + config.second) * config.scale;
                break;
            case RuntimeMath::Mode::Multiply:
                value = first * config.second * config.scale;
                break;
            case RuntimeMath::Mode::Quantise:
            {
                const auto steps = std::max (2.0F, std::round (253.0F * config.quantise + 2.0F));
                value = std::round (first * (steps - 1.0F)) / (steps - 1.0F);
                break;
            }
            case RuntimeMath::Mode::MaxThreshold:
                value = first >= config.second ? 1.0F : 0.0F;
                break;
            case RuntimeMath::Mode::MinThreshold:
                value = first <= config.second ? 1.0F : 0.0F;
                break;
            case RuntimeMath::Mode::Lag:
            {
                const auto amount = std::clamp (
                    1.0F - std::exp (-1.0F / std::max (
                        1.0F, config.lag * static_cast<float> (rate))), 0.0F, 1.0F);
                state.previous += amount * (first - state.previous);
                value = state.previous;
                break;
            }
            case RuntimeMath::Mode::RateOfChange:
                value = state.valid ? std::abs (first - state.previous) : 0.0F;
                break;
            }
            state.previous = value;
            state.valid = true;
            frame.maths[lane] = std::clamp (value, 0.0F, 1.0F);
        }

        for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
        {
            const auto& config = multiMods[lane];
            const auto& playhead = config.trigger
                ? voice.multiMod[lane] : freeMultiMod[lane];
            const auto y = evaluateMultiModCurve (
                config.curve, static_cast<float> (playhead.position));
            const auto level = std::clamp (
                config.level + routeSum (
                    RuntimeModulationDestination::MultiModLevel, lane),
                0.0F, 1.0F);
            const auto value = config.bipolar ? 2.0F * y - 1.0F : y;
            frame.multiMod[lane] = level * value;
        }
    }
    return frames;
}

void PresetProcessor::advanceModulation (
    const PerformanceSnapshot& performance) noexcept
{
    if (std::isfinite (performance.tempoBpm) && performance.tempoBpm > 0.0)
        lastTempoBpm = performance.tempoBpm;
    const auto advanceLfo = [this, &performance] (
        const std::size_t lane, LfoPlayhead& playhead,
        const NoteModulationState* voice)
    {
        const auto& config = lfos[lane];
        auto frequency = config.frequency;
        for (std::size_t routeIndex = 0;
             routeIndex < modulationRouteCount; ++routeIndex)
        {
            const auto& route = (*modulationRoutes)[routeIndex];
            if (route.destination
                    != RuntimeModulationDestination::LfoFrequency
                || route.target != lane)
                continue;
            bool bipolar = false;
            const auto source = modulationSourceValue (
                route, voice, performance, bipolar);
            frequency += bipolar
                ? evaluateBipolarModulationRoute (
                    route.curve, route.weight, source)
                : evaluateModulationRoute (
                    route.curve, route.weight, source);
        }
        frequency = std::clamp (frequency, 0.0F, 1.0F);
        playhead.age += 1.0 / rate;
        playhead.phase += config.sync
            ? lastTempoBpm / (
                60.0 * multiModSyncBeats[static_cast<std::size_t> (
                    std::round (
                        frequency * static_cast<double> (
                            multiModSyncBeats.size() - 1)))] * rate)
            : 40.0 * static_cast<double> (frequency) / rate;
        const bool wrapped = playhead.phase >= 1.0;
        playhead.phase -= std::floor (playhead.phase);
        if (config.shape == RuntimeLfo::Shape::Random || wrapped)
        {
            playhead.random =
                detail::nextNoteRandomise (playhead.random);
            playhead.sample =
                detail::noteRandomiseValue (playhead.random);
        }
    };
    for (std::size_t lane = 0; lane < lfos.size(); ++lane)
    {
        if (! lfoCompiled[lane])
            continue;
        if (! lfos[lane].trigger)
        {
            advanceLfo (lane, freeLfos[lane], nullptr);
            continue;
        }
        for (auto& voice : noteModulation)
            if (voice.active)
                advanceLfo (lane, voice.lfos[lane], &voice);
    }
    const auto advanceLane = [this, &performance] (
        const std::size_t lane, MultiModPlayhead& playhead,
        const NoteModulationState* voice)
    {
        if (playhead.complete)
            return;
        const auto& config = multiMods[lane];
        auto frequency = config.frequency;
        for (std::size_t routeIndex = 0;
             routeIndex < modulationRouteCount; ++routeIndex)
        {
            const auto& route = (*modulationRoutes)[routeIndex];
            if (route.destination != RuntimeModulationDestination::MultiModFrequency
                || route.target != lane)
                continue;
            bool bipolar = false;
            const auto source = modulationSourceValue (
                route, voice, performance, bipolar);
            frequency += bipolar
                ? evaluateBipolarModulationRoute (route.curve, route.weight, source)
                : evaluateModulationRoute (route.curve, route.weight, source);
        }
        frequency = std::clamp (frequency, 0.0F, 1.0F);
        double advance = 40.0 * static_cast<double> (frequency) / rate;
        if (config.sync)
        {
            const auto division = static_cast<std::size_t> (
                std::round (frequency * static_cast<double> (
                    multiModSyncBeats.size() - 1)));
            advance = lastTempoBpm / (
                60.0 * multiModSyncBeats[division] * rate);
        }
        if (advance == 0.0)
            return;
        if (config.mode == MultiModMode::Sustain
            && ! playhead.release)
        {
            playhead.position = std::min (
                playhead.position + advance,
                static_cast<double> (config.sustain));
            return;
        }
        playhead.position += advance;
        if (config.mode == MultiModMode::OneShot
            || (config.mode == MultiModMode::Sustain && playhead.release)
            || (config.mode == MultiModMode::Loop && playhead.release && config.release))
        {
            if (playhead.position >= 1.0)
            {
                playhead.position = 1.0;
                playhead.complete = true;
            }
            return;
        }
        if (config.mode == MultiModMode::Loop)
        {
            if (playhead.position >= config.loopEnd)
            {
                const auto length = static_cast<double> (config.loopEnd - config.loopStart);
                playhead.position = config.loopStart + std::fmod (
                    playhead.position - config.loopEnd, length);
            }
        }
    };
    for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
    {
        if (! multiMods[lane].trigger)
            advanceLane (lane, freeMultiMod[lane], nullptr);
        for (auto& voice : noteModulation)
            if (voice.active && multiMods[lane].trigger)
                advanceLane (lane, voice.multiMod[lane], &voice);
    }
}

void PresetProcessor::adoptVoicesFrom (PresetProcessor& previous) noexcept
{
    if (&previous == this || previous.rate != rate)
        return;
    std::array<const SourceProcessor*, 6> peers {};
    for (std::size_t i = 0; i < sources.size(); ++i)
        if (previous.sourceActive (i))
            peers[i] = &previous.sources[i];
    for (std::size_t i = 0; i < sources.size(); ++i)
        if (sourceActive (i))
            sources[i].adoptPresetVoices (peers[i], peers);

    filterVoiceSerials = previous.filterVoiceSerials;
    for (std::size_t voice = 0; voice < filters.size(); ++voice)
    {
        int note = -1;
        for (std::size_t i = 0; i < sources.size() && note < 0; ++i)
        {
            MpeVoiceSnapshot snapshot;
            if (sourceActive (i) && sources[i].voiceSnapshot (voice, snapshot) && snapshot.active)
                note = snapshot.note;
        }
        for (std::size_t filter = 0; filter < filters[voice].size(); ++filter)
        {
            auto& lane = filters[voice][filter];
            if (! lane)
                continue;
            if (note < 0)
                lane->reset();
            else if (const auto& before = previous.filters[voice][filter])
                lane->continueFrom (*before, note);
            else
                lane->startNote (note);
        }
    }
    if (presetIdentity == previous.presetIdentity
        && effectsIdentity == previous.effectsIdentity)
    {
        std::swap (effects, previous.effects);
        lastSlide = previous.lastSlide;
    }
    else if (presetIdentity == previous.presetIdentity)
        effects->adoptUtilityStateFrom (*previous.effects);
    streams = previous.streams;
    channelSlide = previous.channelSlide;
    noteModulation = previous.noteModulation;
    freeMultiMod = previous.freeMultiMod;
    freeLfos = previous.freeLfos;
    for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
    {
        if (multiMods[lane].mode == previous.multiMods[lane].mode
            && multiMods[lane].trigger == previous.multiMods[lane].trigger)
            continue;
        freeMultiMod[lane] = {};
        for (auto& voice : noteModulation)
            voice.multiMod[lane] = {};
    }
    nextModulationSerial = previous.nextModulationSerial;
    lastTempoBpm = previous.lastTempoBpm;
}

PresetProcessor::PresetProcessor (const RuntimePreset& preset, double sampleRate)
    : presetIdentity (preset.presetIdentity),
      effectsIdentity (preset.effectsIdentity),
      effects (std::make_unique<EffectRack> (preset.effects, sampleRate)), filterSends (preset.filterSends),
      filterSendValues (preset.filterSendValues),
      filterRouting (preset.filterRouting),
      presetGain (preset.presetGain),
      mpeCurves (preset.mpeCurves),
      mpeSlideRelative (preset.mpeSlideRelative),
      modulationRouteCount (preset.modulationRouteCount)
{
    if (! std::isfinite (sampleRate) || sampleRate < 1.0 || sampleRate > 384000.0)
        sampleRate = 48000.0;
    rate = sampleRate;
    if (preset.noteSources)
    {
        keytracking = preset.noteSources->keytracking;
        multiMods = preset.noteSources->multiMods;
        modulationEnvelopes = preset.noteSources->envelopes;
        lfos = preset.noteSources->lfos;
        maths = preset.noteSources->maths;
        envelopeCompiled = preset.noteSources->envelopeCompiled;
        lfoCompiled = preset.noteSources->lfoCompiled;
        mathCompiled = preset.noteSources->mathCompiled;
        randomiseBipolar = preset.noteSources->randomiseBipolar;
        flipFlopBipolar = preset.noteSources->flipFlopBipolar;
    }
    mpeCurves = preset.mpeCurves;
    mpeSlideRelative = preset.mpeSlideRelative;
    for (std::size_t lane = 0; lane < multiMods.size(); ++lane)
        multiModBipolar[lane] = multiMods[lane].bipolar;
    modulationRoutes =
        std::make_unique<std::array<RuntimeModulationRoute, maxRuntimeRoutes>> (
            preset.modulationRoutes);
    for (auto& lanes : filters)
        for (std::size_t filter = 0; filter < lanes.size(); ++filter)
            if (preset.filters[filter].enabled)
                lanes[filter] = std::make_unique<FilterProcessor> (preset.filters[filter], sampleRate);
    std::transform (preset.outputGains.begin(), preset.outputGains.end(),
                    outputModulation.bases.begin(), mixerGain);
    outputModulation.normalizedBases = preset.outputValues;
    outputModulation.envelope2 = preset.envelope2;
    for (std::size_t i = 0; i < effectModulation.size(); ++i)
    {
        const auto& slot = preset.effects.slots[i];
        if (! slot.enabled)
            continue;
        auto& control = effectModulation[i];
        control.type = slot.type;
        control.baseSpeed = slot.chorus.speed;
        control.baseMix = slot.type == EffectType::Chorus ? slot.chorus.dryWet : slot.bigReverb.dryWet;
    }
    for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
    {
        const auto& modulation = preset.modulationRoutes[route];
        if (modulation.source == RuntimeModulationSource::Envelope2)
            outputModulation.usesEnvelope2 = true;
        if (modulation.source == RuntimeModulationSource::AmpEnvelope
            && static_cast<std::size_t> (modulation.destination) < outputModulation.routed.size())
        {
            const auto destination = static_cast<std::size_t> (modulation.destination);
            outputModulation.routed[destination] = true;
            outputModulation.curves[destination] = modulation.curve;
            outputModulation.weights[destination] = modulation.weight;
        }
        else if (modulation.destination == RuntimeModulationDestination::Envelope2Level)
            outputModulation.strikeEnvelope2 = {modulation.curve, modulation.weight};
        else if (modulation.destination == RuntimeModulationDestination::Envelope2Attack)
            envelope2Attack = {modulation.curve, modulation.weight};
        else if (modulation.destination == RuntimeModulationDestination::Filter2Cutoff)
            filter2Cutoff = {modulation.curve, modulation.weight};
        else if (modulation.destination == RuntimeModulationDestination::Filter1Cutoff
                 && (modulation.source == RuntimeModulationSource::Envelope2
                     || ((modulation.source == RuntimeModulationSource::Slide
                          || modulation.source == RuntimeModulationSource::Strike)
                         && modulation.sourceTarget == 0)))
        {
            auto& cutoff = outputModulation.filter1Cutoff;
            auto& input = modulation.source == RuntimeModulationSource::Slide ? outputModulation.slideCutoff
                        : modulation.source == RuntimeModulationSource::Strike ? cutoff.strike : cutoff.envelope2;
            input = {modulation.curve, modulation.weight};
        }
        else if (modulation.destination == RuntimeModulationDestination::ChorusSpeed
                 || modulation.destination == RuntimeModulationDestination::ChorusMix
                 || modulation.destination == RuntimeModulationDestination::BigReverbMix)
        {
            auto& control = effectModulation[modulation.target];
            auto& input = modulation.destination == RuntimeModulationDestination::ChorusSpeed
                ? control.speed : control.mix;
            input = {modulation.curve, modulation.weight};
            slideReverb |= control.type == EffectType::BigReverb && modulation.weight != 0.0F;
        }
    }
    const bool soloActive = hasSolo (preset);
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& source = preset.sources[i];
        if (hasSend (preset, i, soloActive))
        {
            auto config = source.config;
            config.noiseSeedSalt = static_cast<std::uint32_t> (i) * 0x9E3779B9U;
            config.mpeSlideRelative = preset.mpeSlideRelative;
            config.mpePitchBendRange = preset.mpePitchBendRange;
            config.mpe.curves = preset.mpeCurves;
            config.mpe.lfoLevel = preset.lfo1Level;
            config.mpe.lfoHz = preset.lfo1Hz;
            config.keytracking = keytracking.data();
            config.multiModBipolar = multiModBipolar.data();
            config.randomiseBipolar = randomiseBipolar;
            config.flipFlopBipolar = flipFlopBipolar;
            config.sourceSendValues = source.sendValues;
            config.filter1SendValues = preset.filterSendValues[0];
            config.noteModulationRoutes = modulationRoutes->data();
            config.noteModulationRouteCount = modulationRouteCount;
            config.noteModulationTarget = i;
            config.normalizedRelease = preset.ampEnvelope.normalizedRelease;
            for (std::size_t lane = 0; lane < lfos.size(); ++lane)
                config.lfoBipolar[lane] = lfos[lane].bipolar;
            for (std::size_t route = 0;
                 route < preset.modulationRouteCount;
                 ++route)
            {
                const auto& modulation = preset.modulationRoutes[route];
                if (modulation.source == RuntimeModulationSource::Strike
                    && modulation.destination
                        == RuntimeModulationDestination::AmpEnvelopeLevel)
                {
                    config.mpe.strikeAmpEnvelopeRouted = true;
                    if (modulation.sourceTarget == 0)
                    {
                        config.mpe.strikeAmpEnvelope = modulation.curve;
                        config.mpe.strikeAmpEnvelopeWeight = modulation.weight;
                    }
                }
                if (modulation.destination == RuntimeModulationDestination::AmpAttack)
                    config.ampAttackRouted = true;
                else if (modulation.destination == RuntimeModulationDestination::AmpEnvelopeRelease)
                    config.ampReleaseRouted = true;
                else if (modulation.destination == RuntimeModulationDestination::AmpEnvelopeSustain)
                    config.ampSustainRouted = true;
                else if (modulation.target == i
                         && ((modulation.destination == RuntimeModulationDestination::WavetablePosition
                              && config.source == SourceType::WavetableAsset)
                             || (modulation.destination == RuntimeModulationDestination::GranularTilt
                                 && config.source == SourceType::Granular)))
                {
                    if (modulation.source == RuntimeModulationSource::Strike
                        || modulation.source == RuntimeModulationSource::Envelope2)
                    {
                        auto& input = modulation.source == RuntimeModulationSource::Strike
                            ? config.sourceControl.strike : config.sourceControl.envelope2;
                        input = {modulation.curve, modulation.weight};
                    }
                }
                else if (modulation.target == i
                         && modulation.destination == RuntimeModulationDestination::GranularScanRate)
                    config.ampEnvelopeScan = {modulation.curve, modulation.weight};
                else if (modulation.destination == RuntimeModulationDestination::Lfo1Level)
                    config.mpe.slideLfoLevel = {modulation.curve, modulation.weight};
                else if (modulation.target == i && modulation.source == RuntimeModulationSource::Lfo1)
                    config.mpe.lfoPitch = {modulation.curve, modulation.weight};
                else if (modulation.target == i
                         && modulation.source == RuntimeModulationSource::Press
                         && modulation.destination == RuntimeModulationDestination::GranularPitchRandom)
                    config.mpe.pressPitchRandom = {modulation.curve, modulation.weight};
                else if (modulation.target == i
                         && modulation.source == RuntimeModulationSource::Macro2
                         && modulation.destination == RuntimeModulationDestination::GranularRate)
                    config.performance.grainRate = {modulation.curve, modulation.weight};
                else if (modulation.target == i
                         && modulation.source == RuntimeModulationSource::Macro2
                         && modulation.destination == RuntimeModulationDestination::GranularSize)
                    config.performance.grainSize = {modulation.curve, modulation.weight};
                else if (modulation.source == RuntimeModulationSource::Glide
                         && modulation.destination
                             == RuntimeModulationDestination::SourceCoarse
                         && modulation.target == i)
                {
                    config.mpe.glidePitch = modulation.curve;
                    config.mpe.glidePitchWeight = modulation.weight;
                    config.mpe.glidePitchRouted = true;
                }
                else if (modulation.source >= RuntimeModulationSource::Macro1
                         && modulation.source <= RuntimeModulationSource::Macro5
                         && modulation.destination
                             == RuntimeModulationDestination::SourceCoarse
                         && modulation.target == i)
                {
                    const auto macro = static_cast<std::size_t> (
                        modulation.source)
                        - static_cast<std::size_t> (
                            RuntimeModulationSource::Macro1);
                    config.performance.sourcePitchCurves[macro] =
                        modulation.curve;
                    config.performance.sourcePitchWeights[macro] =
                        modulation.weight;
                    config.performance.sourcePitchRouted[macro] = true;
                }
            }
            sources[i].configure (config);
            sources[i].prepare (sampleRate);
            configuredSources[i] = true;
            sourceSends[i] = source.sends;
            sourceSendValues[i] = source.sendValues;
        }
    }
    reset();
}

void PresetProcessor::reset() noexcept
{
    for (auto& source : sources)
        source.reset();
    filterVoiceSerials = {};
    lastSlide = 0.0F;
    effects->reset();
    noteModulation = {};
    channelSlide.fill (detail::defaultMpeSlide);
    freeMultiMod = {};
    for (std::size_t lane = 0; lane < freeLfos.size(); ++lane)
        freeLfos[lane] = {
            0.0, 0.0, 0.0F,
            0x9E3779B9U ^ static_cast<std::uint32_t> (lane + 1) * 0x85EBCA6BU};
    for (std::size_t stream = 0; stream < streams.size(); ++stream)
        for (std::size_t lane = 0; lane < streams[stream].randomise.size(); ++lane)
            streams[stream].randomise[lane] =
                detail::noteRandomiseSeed (stream, lane);
    for (auto& stream : streams)
        stream.nextFlipFlop = false;
    nextModulationSerial = 0;
    lastTempoBpm = 120.0;
}

void PresetProcessor::processBlock (StereoBlock& output, const MidiEvent* events,
                                    std::size_t eventCount,
                                    std::size_t frameCount) noexcept
{
    processBlock (output, events, eventCount, frameCount, {});
}

void PresetProcessor::processBlock (
    StereoBlock& output, const MidiEvent* events,
    std::size_t eventCount, std::size_t frameCount,
    const PerformanceSnapshot& performance) noexcept
{
    frameCount = std::min (frameCount, StereoBlock::frames);
    const std::array<float, 5> performanceValues {
        std::isfinite (performance.macro1)
            ? std::clamp (performance.macro1, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.macro2)
            ? std::clamp (performance.macro2, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.macro3)
            ? std::clamp (performance.macro3, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.x)
            ? std::clamp (performance.x, 0.0F, 1.0F) : 0.0F,
        std::isfinite (performance.y)
            ? std::clamp (performance.y, 0.0F, 1.0F) : 0.0F};
    if (envelope2Attack.weight != 0.0F)
        outputModulation.envelope2.attackSeconds = envelope2Attack.attackSeconds (
            outputModulation.envelope2.normalizedAttack, performanceValues[2]);
    const auto cutoff2 = filter2Cutoff.offset (performanceValues[0]);
    for (std::size_t i = 0; i < effectModulation.size(); ++i)
    {
        const auto& control = effectModulation[i];
        if (control.type == EffectType::Chorus)
            effects->setChorus (i, control.speed.apply (control.baseSpeed, performanceValues[3]),
                                control.mix.apply (control.baseMix, performanceValues[4]));
    }
    std::size_t effectStart = 0;
    const auto processEffectsTo = [&] (std::size_t end)
    {
        if (effectStart == end)
            return;
        for (std::size_t i = 0; i < effectModulation.size(); ++i)
        {
            const auto& control = effectModulation[i];
            if (control.type == EffectType::BigReverb)
                effects->setBigReverbMix (i, control.mix.apply (control.baseMix, lastSlide));
        }
        effects->processBlock (outputBuses[0].left.data() + effectStart, outputBuses[0].right.data() + effectStart,
                               outputBuses[1].left.data() + effectStart, outputBuses[1].right.data() + effectStart,
                               end - effectStart, performance.tempoBpm);
        effectStart = end;
    };
    for (auto& bus : outputBuses)
        bus = {};
    std::array<std::size_t, 6> activeSources {};
    std::size_t sourceCount = 0;
    for (std::size_t source = 0; source < sources.size(); ++source)
        if (sourceActive (source))
        {
            activeSources[sourceCount++] = source;
            sources[source].beginPresetBlock (
                performanceValues, performance.tempoBpm);
        }
    const bool hasRoutes = std::any_of (outputModulation.routed.begin(), outputModulation.routed.end(),
                                        [] (bool routed) { return routed; });
    struct VoiceMix
    {
        std::uint64_t serial = 0;
        int note = 60;
        float cutoffOffset = 0.0F;
        std::array<float, 5> left {}, right {};
        std::array<float, 3> gains {};
        std::array<float, 3> filter1SendOffsets {};
    };
    std::size_t eventIndex = 0;
    for (std::size_t frame = 0; frame < frameCount; ++frame)
    {
        float slide = -1.0F;
        while (events != nullptr && eventIndex < eventCount && events[eventIndex].sampleOffset <= frame)
        {
            const auto annotated = annotateModulationEvent (events[eventIndex]);
            if (annotated.type == MidiEvent::Type::Reset)
            {
                filterVoiceSerials = {};
                slide = 0.0F;
                lastSlide = 0.0F;
                for (auto& lanes : filters)
                    for (auto& lane : lanes)
                        if (lane)
                            lane->reset();
                effects->reset();
            }
            const bool routedAttack = annotated.type == MidiEvent::Type::NoteOn
                && annotated.velocity > 0 && hasRoutes
                && std::all_of (outputModulation.bases.begin(),
                                outputModulation.bases.end(),
                                [] (float gain) { return gain == 0.0F; });
            for (std::size_t i = 0; i < sourceCount; ++i)
                sources[activeSources[i]].processPresetEvent (
                    annotated, hasRoutes, routedAttack);
            ++eventIndex;
        }
        for (auto& voice : noteModulation)
            voice.slideOriginPending = false;
        const auto noteValues = modulationFrames (performance);
        std::array<VoiceMix, mpeVoiceCount> voices {};
        for (std::size_t i = 0; i < sourceCount; ++i)
        {
            const auto source = activeSources[i];
            const auto frames = sources[source].renderPresetFrame (
                outputModulation, hasRoutes, noteValues);
            for (std::size_t voice = 0; voice < frames.size(); ++voice)
            {
                const auto& input = frames[voice];
                if (input.serial == 0)
                    continue;
                if (slideReverb)
                    slide = std::max (slide, std::max (0.0F, input.slide));
                auto& mix = voices[voice];
                mix.serial = input.serial;
                mix.note = input.note;
                mix.cutoffOffset = input.cutoffOffset;
                mix.gains = input.outputGains;
                mix.filter1SendOffsets = input.filter1SendOffsets;
                for (std::size_t bus = 0; bus < mix.left.size(); ++bus)
                {
                    const auto gain = input.sourceSendOffsets[bus] == 0.0F
                        ? sourceSends[source][bus]
                        : std::clamp (sourceSendValues[source][bus]
                            + input.sourceSendOffsets[bus], 0.0F, 1.0F);
                    mix.left[bus] += input.left * gain;
                    mix.right[bus] += input.right * gain;
                }
            }
        }
        // The rack is shared. Use the strongest voice and keep its last value for the tail.
        if (slideReverb && slide >= 0.0F && slide != lastSlide)
        {
            processEffectsTo (frame);
            lastSlide = slide;
        }
        for (std::size_t voice = 0; voice < voices.size(); ++voice)
        {
            auto& mix = voices[voice];
            if (mix.serial == 0)
                continue;
            for (std::size_t filter = 0; filter < filters[voice].size(); ++filter)
            {
                if (filter == 1)
                {
                    if (filterRouting == FilterRouting::Serial)
                    {
                        mix.left[1] = mix.left[0];
                        mix.right[1] = mix.right[0];
                    }
                    else if (filterRouting == FilterRouting::Mixed)
                    {
                        mix.left[1] += mix.left[0];
                        mix.right[1] += mix.right[0];
                    }
                }
                if (auto& lane = filters[voice][filter])
                {
                    if (filterVoiceSerials[voice] != mix.serial)
                        lane->startNote (mix.note);
                    lane->modulateCutoff (filter == 0 ? mix.cutoffOffset : cutoff2);
                    lane->processBlock (&mix.left[filter], &mix.right[filter], 1);
                }
            }
            if (filterRouting == FilterRouting::Serial)
            {
                mix.left[0] = mix.left[1];
                mix.right[0] = mix.right[1];
            }
            else if (filterRouting == FilterRouting::Summed)
            {
                mix.left[0] += mix.left[1];
                mix.right[0] += mix.right[1];
            }
            filterVoiceSerials[voice] = mix.serial;
            const auto outputs = filterRouting == FilterRouting::Serial || filterRouting == FilterRouting::Summed
                ? 1 : filterSends.size();
            for (std::size_t bus = 0; bus < outputBuses.size(); ++bus)
            {
                for (std::size_t filter = 0; filter < outputs; ++filter)
                {
                    const auto gain = filter == 0 && mix.filter1SendOffsets[bus] != 0.0F
                        ? mixerGain (std::clamp (
                            filterSendValues[filter][bus]
                                + mix.filter1SendOffsets[bus],
                            0.0F, 1.0F))
                        : filterSends[filter][bus];
                    mix.left[outputStart + bus] += mix.left[filter] * gain;
                    mix.right[outputStart + bus] += mix.right[filter] * gain;
                }
                outputBuses[bus].left[frame] += mix.left[outputStart + bus] * mix.gains[bus];
                outputBuses[bus].right[frame] += mix.right[outputStart + bus] * mix.gains[bus];
            }
        }
        advanceModulation (performance);
        std::array<bool, mpeVoiceCount> rendered {};
        for (std::size_t voice = 0; voice < voices.size(); ++voice)
            if (voices[voice].serial != 0)
                rendered[voice] = true;
        for (std::size_t voice = 0; voice < noteModulation.size(); ++voice)
            if (noteModulation[voice].release && ! rendered[voice])
                noteModulation[voice] = {};
    }

    processEffectsTo (frameCount);

    output = outputBuses[0];
    mix (output, outputBuses[1], 1.0F, frameCount);
    mix (output, outputBuses[2], 1.0F, frameCount);
    const auto masterNormalized = std::isfinite (performance.master)
        ? std::clamp (performance.master, 0.0F, 1.0F)
        : 1.0F;
    const auto master = performance.masterEnabled
        ? 2.0F * mixerGain (masterNormalized) : 1.0F;
    const auto outputGain = presetGain * master;
    for (std::size_t frame = 0; frame < frameCount; ++frame)
    {
        output.left[frame] *= outputGain;
        output.right[frame] *= outputGain;
    }
}
} // namespace solstice::synth
