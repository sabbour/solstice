#include "RuntimePreset.h"
#include "Preset.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

namespace solstice::synth
{
namespace
{
constexpr std::array<std::string_view, 5> busNames {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"};
constexpr std::size_t outputStart = 2;

using Parameters = std::unordered_map<std::string_view, std::string_view>;

std::optional<double> parsedNumber (std::string_view token)
{
    const auto end = token.data() + token.size();
    double value = 0.0;
    const auto result = std::from_chars (token.data(), end, value, std::chars_format::fixed);
    if (result.ec == std::errc {} && result.ptr == end && std::isfinite (value))
        return value;
    return std::nullopt;
}

double number (const Parameters& parameters, const std::string& name, double fallback = 0.0)
{
    const auto entry = parameters.find (name);
    if (entry == parameters.end())
        return fallback;
    const auto token = entry->second;
    return parsedNumber (token).value_or (fallback);
}

bool hasSolo (const RuntimePreset& preset) noexcept
{
    return std::any_of (preset.sources.begin(), preset.sources.end(), [] (const RuntimeSource& source)
    {
        return source.enabled && ! source.muted && source.solo;
    });
}

bool hasSend (const RuntimePreset& preset, const RuntimeSource& source, bool soloActive) noexcept
{
    if (! source.enabled || source.muted || (soloActive && ! source.solo)
        || source.config.level <= 0.0F)
        return false;
    const auto outputCanSound = [&preset] (std::size_t output)
    {
        if (preset.outputGains[output] > 0.0F)
            return true;
        for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
        {
            const auto& modulation = preset.modulationRoutes[route];
            if (static_cast<std::size_t> (modulation.destination) != output)
                continue;
            const auto maximumInput = preset.ampEnvelope.level;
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
    const auto effectLaneGain = [&preset] (std::size_t lane)
    {
        if (preset.effects.bypass)
            return 1.0F;
        auto gain = 1.0F;
        const auto first = lane * 6;
        for (std::size_t slot = first; slot < first + 6; ++slot)
            if (preset.effects.slots[slot].enabled
                && preset.effects.slots[slot].type == EffectType::UtilityGain)
                gain *= preset.effects.slots[slot].utilityGain;
        return gain;
    };
    const auto outputReachable = [&preset, &effectLaneGain, &outputCanSound] (
        std::size_t input, std::size_t output)
    {
        if (output == 2)
            return input == 2 && outputCanSound (output);
        if (input == 2)
            return false;
        if (input == output)
            return outputCanSound (output) && effectLaneGain (input) > 0.0F;
        return input == 0 && output == 1 && ! preset.effects.bypass
            && preset.effects.routing == EffectRouting::Mixed
            && outputCanSound (0)
            && effectLaneGain (0) > 0.0F && effectLaneGain (1) > 0.0F;
    };
    for (std::size_t i = 0; i < preset.filterSends.size(); ++i)
    {
        if (source.sends[i] <= 0.0F)
            continue;
        for (std::size_t input = 0; input < preset.filterSends[i].size(); ++input)
            for (std::size_t output = 0; output < preset.outputGains.size(); ++output)
                if (preset.filterSends[i][input] > 0.0F && outputReachable (input, output))
                    return true;
    }
    for (std::size_t input = 0; input < preset.outputGains.size(); ++input)
        for (std::size_t output = 0; output < preset.outputGains.size(); ++output)
            if (source.sends[outputStart + input] > 0.0F && outputReachable (input, output))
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
    config.pitchSemitones = source.coarseSemitones + 0.01F * source.fineCents;
    config.pitchKeytracking = raw ("Pitch Keytracking Enabled", 1.0) > 0.5;
    config.pan = static_cast<float> (std::clamp (raw ("Pan"), -1.0, 1.0));
    config.level = mixerGain (raw ("Level", index == 0 ? 0.659695 : 0.661516));
    for (std::size_t i = 0; i < source.sends.size(); ++i)
        source.sends[i] = mixerGain (raw ("to " + std::string (busNames[i]) + " Mixer Gain"));

    const auto type = raw ("Type");
    if (type == static_cast<int> (preset::SourceType::Wavetable))
    {
        config.source = SourceType::WavetableAsset;
        config.wavetablePosition = unit ("Wavetable Position");
        config.wavetableMorph = raw ("Wavetable Morph", 1.0) > 0.5;
        config.wavetablePulseWidth = unit ("Wavetable Pulse Width", 0.25);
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
        // These rate and size scales define the native engine, not an Equator2 time conversion.
        config.grainRateHz = 200.0F * unit ("Granular Rate", 0.1);
        config.grainSizeSeconds = 0.001F + 0.999F * unit ("Granular Grain Size",
            (config.grainSizeSeconds - 0.001F) / 0.999F);
        config.grainTilt = unit ("Granular Grain Tilt", 0.5);
        config.grainShape = unit ("Granular Grain Shape", 0.5);
        config.grainRandomDepth = unit ("Granular Pitch Random Depth");
        config.grainStartRandomDepth = unit ("Granular Start Position Random Depth", 0.1);
        config.grainWidth = unit ("Granular Stereo Width", 1.0);
        config.grainReverseChance = unit ("Granular Grain Direction", 0.5);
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

std::optional<RuntimeAmpEnvelope> compileAmpEnvelope (const Parameters& parameters)
{
    if (number (parameters, "Amp Envelope Repeat Type") != 0.0
        || number (parameters, "Amp Envelope BPM Sync Enabled") != 0.0)
        return std::nullopt;
    if (number (parameters, "Amp Envelope Attack Slope") != 0.0
        || number (parameters, "Amp Envelope Decay Slope") != 0.0
        || number (parameters, "Amp Envelope Release Slope") != 0.0)
        return std::nullopt;

    const auto time = [&] (const std::string& field, double offset)
    {
        const auto raw = std::clamp (number (parameters, field), 0.0, 1.0);
        return static_cast<float> (offset + (32.0 - offset) * raw * raw);
    };
    return RuntimeAmpEnvelope {
        static_cast<float> (std::clamp (number (parameters, "Amp Envelope Level", 1.0), 0.0, 1.0)),
        time ("Amp Envelope Attack", 0.0001),
        time ("Amp Envelope Decay", 0.0001),
        static_cast<float> (std::clamp (number (parameters, "Amp Envelope Sustain", 1.0), 0.0, 1.0)),
        time ("Amp Envelope Release", 0.005),
    };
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
    filter.drive = unit ("Drive");
    // The native comb uses 0.5 to 50 ms. The preset format does not give a time conversion.
    filter.combDelaySeconds = 0.0005 * std::pow (100.0, unit ("Comb Delay", 0.5));
    filter.combMix = std::clamp (raw ("Comb Mix"), -1.0, 1.0);
    filter.combFeedback = std::clamp (raw ("Comb Feedback"), -1.0, 1.0);
    filter.waveshaperBias = unit ("Waveshaper Bias");
    filter.waveshaperLevel = unit ("Waveshaper Level", 1.0);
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
                                                        1.0 / 2.254249);
    return static_cast<float> (std::pow (10.0, decibels / 20.0));
}

bool neutralEffectSetting (const Parameters& parameters, const std::string& id, double neutral)
{
    return std::abs (number (parameters, id, neutral) - neutral) < 1.0e-7;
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
        bool supportedSettings = true;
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
                    if (typeValue < 0.0 || typeValue > 2.0 || typeValue != std::floor (typeValue))
                        supportedSettings = false;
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
            case EffectType::Filter:
            {
                const auto typeValue = raw ("Filter Type", 7.0);
                if (typeValue < 0.0 || typeValue > 14.0 || typeValue != std::floor (typeValue))
                    supportedSettings = false;
                slot.filter.filter = compileFilter (
                    parameters, prefix + "Filter ", 7.0, 1.0, 0.0);
                slot.filter.filter.enabled = true;
                slot.filter.dryWet = unit ("Filter Dry / Wet", 1.0);
                break;
            }
            case EffectType::UtilityGain:
                slot.utilityGain = utilityGain (raw ("Utility Gain", 0.5));
                supportedSettings =
                       neutralEffectSetting (parameters, prefix + "Utility Pan", 0.0)
                    && neutralEffectSetting (parameters, prefix + "Utility Width", 0.5)
                    && neutralEffectSetting (parameters, prefix + "Utility Phase Shift L", 0.0)
                    && neutralEffectSetting (parameters, prefix + "Utility Phase Shift R", 0.0)
                    && neutralEffectSetting (parameters, prefix + "Utility Output Config", 0.0);
                break;
            default:
                result.diagnostics.push_back ({
                    RuntimePresetError::UnsupportedEffectType, 0, {}, i + 1});
                continue;
        }
        if (! supportedSettings)
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedEffectSetting, 0, {}, i + 1});
    }
}

float addSample (float current, float input, float gain) noexcept
{
    const float sum = current + gain * input;
    if (! std::isfinite (sum))
        return current;
    return std::abs (sum) < std::numeric_limits<float>::min() ? 0.0F : sum;
}

void mix (StereoBlock& target, const StereoBlock& input, float gain) noexcept
{
    if (gain == 0.0F)
        return;
    for (std::size_t frame = 0; frame < StereoBlock::frames; ++frame)
    {
        target.left[frame] = addSample (target.left[frame], input.left[frame], gain);
        target.right[frame] = addSample (target.right[frame], input.right[frame], gain);
    }
}
} // namespace

RuntimePresetResult compileRuntimePreset (const preset::PresetDocument& document, const AssetResolver& assets)
{
    if (! document.valid())
        return {std::nullopt, {{RuntimePresetError::InvalidDocument, 0, {}}}};

    Parameters parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace (parameter.id, parameter.value.value);
    RuntimePreset runtime;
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
            runtime.filterSends[i][output] = mixerGain (number (parameters, "Input "
                + std::to_string (i + 1) + " to " + std::string (busNames[outputStart + output]) + " Mixer Gain"));
    }

    RuntimePresetResult result;
    for (std::size_t i = 0; i < runtime.sources.size(); ++i)
        if (! compileSource (runtime.sources[i], parameters, i))
            result.diagnostics.push_back ({RuntimePresetError::UnsupportedSourceType, i + 1, {}});
    if (number (parameters, "Filter Routing Type") != 1.0)
        result.diagnostics.push_back ({RuntimePresetError::UnsupportedFilterRouting, 0, {}});
    compileEffects (runtime.effects, parameters, result);

    const auto ampEnvelope = compileAmpEnvelope (parameters);
    if (! ampEnvelope)
    {
        const bool unsupportedShape =
            number (parameters, "Amp Envelope Attack Slope") != 0.0
            || number (parameters, "Amp Envelope Decay Slope") != 0.0
            || number (parameters, "Amp Envelope Release Slope") != 0.0;
        result.diagnostics.push_back ({
            unsupportedShape ? RuntimePresetError::UnsupportedCurveShape
                             : RuntimePresetError::UnsupportedEnvelopeRule,
            0, {}});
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
        }
    }
    runtime.outputGains[0] = static_cast<float> (std::clamp (
        number (parameters, "Output to FX 1 Mixer Gain"), 0.0, 1.0));
    runtime.outputGains[1] = static_cast<float> (std::clamp (
        number (parameters, "Output to FX 2 Mixer Gain"), 0.0, 1.0));
    runtime.outputGains[2] = static_cast<float> (std::clamp (
        number (parameters, "Output to Dry Mixer Gain"), 0.0, 1.0));

    if (document.connections().size() > runtime.modulationRoutes.size())
    {
        result.diagnostics.push_back ({
            RuntimePresetError::UnsupportedRoute, 0, {}, 0, runtime.modulationRoutes.size() + 1});
    }
    std::array<bool, 3> ampOutputs {};
    for (std::size_t route = 0;
         route < document.connections().size() && route < runtime.modulationRoutes.size();
         ++route)
    {
        const auto& connection = document.connections()[route];
        const auto destination = outputDestination (connection.destination);
        if (connection.source != "Amp Envelope:0" || ! destination)
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1});
            continue;
        }

        std::array<ModulationCurveInput, maxCurvePoints> points {};
        if (connection.nodes.size() > points.size())
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, route + 1});
            continue;
        }
        bool parsed = true;
        for (std::size_t node = 0; node < connection.nodes.size(); ++node)
        {
            const auto& input = connection.nodes[node];
            const auto x = parsedNumber (input.x.value);
            const auto y = parsedNumber (input.y.value);
            const auto coefficient = input.coef ? parsedNumber (input.coef->value) : std::optional<double> {0.0};
            if (! x || ! y || ! coefficient
                || *x < -std::numeric_limits<float>::max()
                || *x > std::numeric_limits<float>::max()
                || *y < -std::numeric_limits<float>::max()
                || *y > std::numeric_limits<float>::max()
                || *coefficient < -std::numeric_limits<float>::max()
                || *coefficient > std::numeric_limits<float>::max())
            {
                parsed = false;
                break;
            }
            points[node] = {
                static_cast<float> (*x),
                static_cast<float> (*y),
                static_cast<float> (*coefficient),
            };
        }
        const auto weight = parsedNumber (connection.weight.value);
        const auto curve = compileModulationCurve (points.data(), connection.nodes.size());
        if (! parsed || ! weight || ! curve.valid()
            || *weight < -std::numeric_limits<float>::max()
            || *weight > std::numeric_limits<float>::max()
            || ! std::isfinite (static_cast<float> (*weight)))
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedCurveShape, 0, {}, 0, route + 1});
            continue;
        }
        runtime.modulationRoutes[runtime.modulationRouteCount++] = {
            RuntimeModulationSource::AmpEnvelope, *destination,
            static_cast<float> (*weight), curve.curve};
        const auto output = static_cast<std::size_t> (*destination);
        if (ampOutputs[output])
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedRoute, 0, {}, 0, route + 1});
        ampOutputs[output] = true;
    }
    if (! result.diagnostics.empty())
        return result;

    const bool soloActive = hasSolo (runtime);
    for (std::size_t i = 0; i < runtime.sources.size(); ++i)
    {
        auto& source = runtime.sources[i];
        if (! hasSend (runtime, source, soloActive))
            continue;

        auto& config = source.config;
        const bool wavetable = config.source == SourceType::WavetableAsset;
        const auto& assetId = wavetable ? source.wavetableId : source.instrumentId;
        if (! assetId.empty())
        {
            if (wavetable)
                config.wavetable = assets.resolveWavetable (assetId);
            else if (config.source == SourceType::Sampler || config.source == SourceType::Granular)
            {
                const auto sample = assets.resolveSample (assetId);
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

PresetProcessor::PresetProcessor (const RuntimePreset& preset, double sampleRate)
    : effects (preset.effects, sampleRate), filterSends (preset.filterSends)
{
    if (! std::isfinite (sampleRate) || sampleRate < 1.0 || sampleRate > 384000.0)
        sampleRate = 48000.0;
    for (std::size_t filter = 0; filter < filters.size(); ++filter)
        for (auto& output : filters[filter])
            output = std::make_unique<FilterProcessor> (preset.filters[filter], sampleRate);
    outputModulation.bases = preset.outputGains;
    for (std::size_t route = 0; route < preset.modulationRouteCount; ++route)
    {
        const auto& modulation = preset.modulationRoutes[route];
        const auto destination = static_cast<std::size_t> (modulation.destination);
        outputModulation.routed[destination] = true;
        outputModulation.curves[destination] = modulation.curve;
        outputModulation.weights[destination] = modulation.weight;
    }
    const bool soloActive = hasSolo (preset);
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& source = preset.sources[i];
        if (hasSend (preset, source, soloActive))
        {
            sources[i].configure (source.config);
            sources[i].prepare (sampleRate);
            sourceSends[i] = source.sends;
        }
    }
}

void PresetProcessor::reset() noexcept
{
    for (auto& source : sources)
        source.reset();
    for (auto& outputs : filters)
        for (auto& filter : outputs)
            filter->reset();
    effects.reset();
}

void PresetProcessor::processBlock (StereoBlock& output, const MidiEvent* events, std::size_t eventCount) noexcept
{
    for (auto& bus : outputBuses)
        bus = {};
    for (auto& filter : filterBuses)
        for (auto& bus : filter)
            bus = {};

    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& sends = sourceSends[i];
        if (std::none_of (sends.begin(), sends.end(), [] (float gain) { return gain > 0.0F; }))
            continue;
        auto& buffers = sourceBuffers[i];
        std::array<float*, 3> left {};
        std::array<float*, 3> right {};
        for (std::size_t destination = 0; destination < buffers.size(); ++destination)
        {
            left[destination] = buffers[destination].left.data();
            right[destination] = buffers[destination].right.data();
        }
        sources[i].processBlockWithModulation (
            left, right, outputModulation,
            StereoBlock::frames, events, eventCount);
        for (std::size_t filter = 0; filter < filters.size(); ++filter)
            for (std::size_t destination = 0; destination < buffers.size(); ++destination)
                mix (filterBuses[filter][destination], buffers[destination], sends[filter]);
        for (std::size_t destination = 0; destination < buffers.size(); ++destination)
            mix (outputBuses[destination], buffers[destination], sends[outputStart + destination]);
    }

    for (std::size_t filter = 0; filter < filters.size(); ++filter)
    {
        for (std::size_t destination = 0; destination < outputBuses.size(); ++destination)
        {
            auto& bus = filterBuses[filter][destination];
            filters[filter][destination]->processBlock (
                bus.left.data(), bus.right.data(), StereoBlock::frames);
            mix (outputBuses[destination], bus, filterSends[filter][destination]);
        }
    }

    effects.processBlock (outputBuses[0].left.data(), outputBuses[0].right.data(),
                          outputBuses[1].left.data(), outputBuses[1].right.data(), StereoBlock::frames);

    output = outputBuses[0];
    mix (output, outputBuses[1], 1.0F);
    mix (output, outputBuses[2], 1.0F);
}
} // namespace solstice::synth
