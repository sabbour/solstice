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

double number (const Parameters& parameters, const std::string& name, double fallback = 0.0)
{
    const auto entry = parameters.find (name);
    if (entry == parameters.end())
        return fallback;
    const auto token = entry->second;
    const auto end = token.data() + token.size();
    double value = 0.0;
    const auto result = std::from_chars (token.data(), end, value, std::chars_format::fixed);
    return result.ec == std::errc {} && result.ptr == end && std::isfinite (value) ? value : fallback;
}

float mixerGain (double raw)
{
    constexpr int lastIndex = 127;
    const auto position = std::clamp (raw, 0.0, 1.0) * lastIndex;
    const auto index = static_cast<int> (position);
    const auto gain = [] (int index)
    {
        const double minGain = std::pow (10.0, -0.6);
        return (std::pow (10.0, -0.6 * (1.0 - static_cast<double> (index) / lastIndex)) - minGain)
             / (1.0 - minGain);
    };
    const auto lower = gain (index);
    const auto upper = gain (std::min (index + 1, lastIndex));
    return static_cast<float> (lower + (upper - lower) * (position - index));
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
    if (! source.enabled || source.muted || (soloActive && ! source.solo) || source.config.level <= 0.0F)
        return false;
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
    const auto outputReachable = [&preset, &effectLaneGain] (std::size_t input, std::size_t output)
    {
        if (preset.outputGains[output] <= 0.0F)
            return false;
        if (output == 2)
            return input == 2;
        if (input == 2)
            return false;
        if (input == output)
            return effectLaneGain (input) > 0.0F;
        return input == 0 && output == 1 && ! preset.effects.bypass
            && preset.effects.routing == EffectRouting::Mixed
            && preset.outputGains[0] > 0.0F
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

FilterConfig compileFilter (const Parameters& parameters, std::size_t index)
{
    const auto prefix = "Filter " + std::to_string (index + 1) + " ";
    const auto raw = [&] (const char* field, double fallback = 0.0)
    {
        return number (parameters, prefix + field, fallback);
    };
    const auto unit = [&] (const char* field, double fallback = 0.0)
    {
        return std::clamp (raw (field, fallback), 0.0, 1.0);
    };

    FilterConfig filter;
    const auto type = raw ("Type");
    if (type >= static_cast<int> (FilterType::LP12) && type <= static_cast<int> (FilterType::Wavefolder)
        && type == std::floor (type))
    {
        filter.type = static_cast<FilterType> (static_cast<int> (type));
        filter.enabled = raw ("Enabled") > 0.5;
    }
    filter.cutoffHz = 20.0 * std::pow (750.0, unit ("Cutoff", 55.0 / 93.0));
    filter.resonance = unit ("Resonance", 0.1);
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
        if (slot.type != EffectType::UtilityGain)
        {
            result.diagnostics.push_back ({
                RuntimePresetError::UnsupportedEffectType, 0, {}, i + 1});
            continue;
        }

        slot.utilityGain = utilityGain (number (parameters, prefix + "Utility Gain", 0.5));
        const bool supportedSettings =
               neutralEffectSetting (parameters, prefix + "Utility Pan", 0.0)
            && neutralEffectSetting (parameters, prefix + "Utility Width", 0.5)
            && neutralEffectSetting (parameters, prefix + "Utility Phase Shift L", 0.0)
            && neutralEffectSetting (parameters, prefix + "Utility Phase Shift R", 0.0)
            && neutralEffectSetting (parameters, prefix + "Utility Output Config", 0.0);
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
        runtime.filters[i] = compileFilter (parameters, i);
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
    for (std::size_t i = 0; i < runtime.outputGains.size(); ++i)
        runtime.outputGains[i] = mixerGain (number (parameters,
            "Output to " + std::string (busNames[outputStart + i]) + " Mixer Gain"));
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
    : filters {FilterProcessor (preset.filters[0], sampleRate), FilterProcessor (preset.filters[1], sampleRate)},
      effects (preset.effects), filterSends (preset.filterSends), outputGains (preset.outputGains)
{
    if (! std::isfinite (sampleRate) || sampleRate < 1.0 || sampleRate > 384000.0)
        sampleRate = 48000.0;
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
    for (auto& filter : filters)
        filter.reset();
}

void PresetProcessor::processBlock (StereoBlock& output, const MidiEvent* events, std::size_t eventCount) noexcept
{
    for (auto& bus : buses)
        bus = {};

    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& sends = sourceSends[i];
        if (std::none_of (sends.begin(), sends.end(), [] (float gain) { return gain > 0.0F; }))
            continue;
        auto& buffer = sourceBuffers[i];
        sources[i].processBlock (buffer.left.data(), buffer.right.data(), StereoBlock::frames, events, eventCount);
        for (std::size_t bus = 0; bus < buses.size(); ++bus)
            mix (buses[bus], buffer, sends[bus]);
    }

    for (std::size_t filter = 0; filter < filters.size(); ++filter)
    {
        filters[filter].processBlock (buses[filter].left.data(), buses[filter].right.data(), StereoBlock::frames);
        for (std::size_t bus = 0; bus < filterSends[filter].size(); ++bus)
            mix (buses[outputStart + bus], buses[filter], filterSends[filter][bus]);
    }

    for (std::size_t bus = 0; bus < outputGains.size(); ++bus)
        mix (buses[outputStart + bus], buses[outputStart + bus], outputGains[bus] - 1.0F);
    effects.processBlock (buses[2].left.data(), buses[2].right.data(),
                          buses[3].left.data(), buses[3].right.data(), StereoBlock::frames);

    output = buses[outputStart];
    for (std::size_t bus = outputStart + 1; bus < buses.size(); ++bus)
        mix (output, buses[bus], 1.0F);
}
} // namespace solstice::synth
