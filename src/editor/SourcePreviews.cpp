#include "SourcePreviews.h"

#include "AssetDecoder.h"
#include "LocalAssetResolver.h"
#include "Preset.h"

#include <algorithm>
#include <cmath>

namespace solstice::editor
{
namespace
{
using Trace = std::vector<ui::GraphPoint>;

Trace peaks(const float* samples, std::size_t count)
{
    if (count == 0)
        return {};
    const auto bounds = std::minmax_element(samples, samples + count);
    const auto peak = std::max(std::abs(*bounds.first), std::abs(*bounds.second));
    if (!(peak > 0.0f))
        return {};
    const auto columns = std::min<std::size_t>(count, 256);
    Trace trace;
    trace.reserve(columns * 2);
    for (std::size_t i = 0; i < columns; ++i)
    {
        const auto range = std::minmax_element(samples + i * count / columns, samples + (i + 1) * count / columns);
        const auto x = static_cast<double>(i) / std::max<std::size_t>(1, columns - 1);
        trace.push_back({ x, 0.5 + 0.42 * *range.first / peak });
        if (*range.first != *range.second)
            trace.push_back({ x, 0.5 + 0.42 * *range.second / peak });
    }
    return trace;
}

Trace preview(const PreviewSource& source, const synth::LocalAssetResolver& resolver)
{
    if (ui::playsInstrument(source.kind))
    {
        const auto selected = resolver.previewSample(source.id, source.grainIndex);
        const auto* audio = &selected;
        if (selected.channels.empty() && !source.legacyName.empty())
        {
            const auto sample = resolver.resolveSampleByName(source.legacyName);
            audio = sample.regionCount ? sample.regions->audio : sample.audio;
        }
        if (!audio || audio->channels.empty())
            return {};
        const auto& channel = audio->channels.front();
        return peaks(channel.data(), channel.size());
    }

    synth::SourceProcessorConfig config;
    if (source.kind == ui::SourceKind::Wavetable)
    {
        config.source = synth::SourceType::WavetableAsset;
        config.wavetable = resolver.resolveWavetable(source.id);
        if (!config.wavetable)
            return {};
        config.wavetablePosition = static_cast<float>(source.position);
        config.wavetableSymmetry = static_cast<float>(source.symmetry);
        config.wavetablePulseWidth = static_cast<float>(source.width);
        config.wavetablePulse = source.id == "0";
        config.wavetableMorph = source.morph;
    }
    else if (source.kind == ui::SourceKind::Noise)
    {
        config.source = synth::SourceType::Noise;
        config.noiseType = source.noise == 0 ? synth::NoiseType::White
            : source.noise == 2 ? synth::NoiseType::Crackle : synth::NoiseType::Pink;
        config.noiseWidth = static_cast<float>(source.width);
        config.noiseDensity = static_cast<float>(source.density);
    }
    else
        return {};

    // At 56,320 Hz an A3 cycle spans 256 frames. Skip the first cycle to let the voice start.
    synth::SourceProcessor processor;
    processor.prepare(56320.0);
    processor.configure(config);
    synth::MidiEvent note;
    note.note = 57;
    std::array<float, 512> left {}, right {};
    processor.processBlock(left.data(), right.data(), left.size(), &note, 1);
    auto trace = peaks(left.data() + 256, 256);
    // Sparse crackle can start with a silent window.
    for (int block = 0; trace.empty() && source.kind == ui::SourceKind::Noise && block < 16; ++block)
    {
        processor.processBlock(left.data(), right.data(), left.size(), nullptr, 0);
        trace = peaks(left.data(), left.size());
    }
    return trace;
}
}

PreviewSources previewSources(const preset::PresetDocument& document, const ui::ControlValues& values)
{
    PreviewSources sources;
    const bool legacy = preset::isEquator1Version(document.version().value);
    for (int i = 0; i < static_cast<int>(sources.size()); ++i)
    {
        auto& source = sources[static_cast<std::size_t>(i)];
        const auto prefix = "Source " + juce::String(i + 1) + " ";
        const auto read = [&](const char* name, double fallback) {
            const auto found = values.find(prefix + name);
            return found != values.end() && found->second.present ? found->second.raw : fallback;
        };
        source.kind = ui::sourceKind(values, i + 1);
        if (source.kind == ui::SourceKind::Wavetable)
        {
            source.position = read("Wavetable Position", read("Oscillator Wavetable Position", 0));
            source.symmetry = read("Wavetable Symmetry", 0);
            source.width = read("Wavetable Pulse Width", 0.25);
            source.morph = read("Wavetable Morph", 1) > 0.5;
        }
        else if (source.kind == ui::SourceKind::Granular && read("Granular Note or Index", 0) > 0.5)
            source.grainIndex = read("Granular Sampler Index", 0.5);
        else if (source.kind == ui::SourceKind::Noise)
        {
            source.noise = juce::roundToInt(read("Noise Type", 1));
            source.width = read("Noise Width", 0.5);
            source.density = read("Noise Density", 1);
        }
    }
    for (const auto& slot : document.wavetableSlots())
        if (slot.source < sources.size() && sources[slot.source].kind == ui::SourceKind::Wavetable)
            sources[slot.source].id = slot.id.value;
    for (const auto& slot : document.samplerInstruments())
        if (slot.source < sources.size() && ui::playsInstrument(sources[slot.source].kind))
        {
            sources[slot.source].id = slot.uuid.value;
            if (legacy)
                sources[slot.source].legacyName = slot.name.value;
        }
    if (legacy)
        for (int i : { 0, 1, 2, 5 })
        {
            auto& source = sources[static_cast<std::size_t>(i)];
            const auto prefix = std::string(*preset::equator1SourcePrefix(i + 1));
            const auto wave = prefix + "Waveform";
            const auto width = prefix + (i == 5 ? "Width" : "PulseWidth");
            source.width = 0.5;
            for (const auto& parameter : document.parameters())
                if (parameter.id == width)
                    source.width = ui::specText(parameter.value.value).getDoubleValue();
                else if (parameter.id == wave && i == 5)
                    source.noise = ui::specText(parameter.value.value).getIntValue();
                else if (parameter.id == wave)
                    source.id = parameter.value.value;
        }
    return sources;
}

std::vector<Trace> sourcePreviews(const PreviewSources& sources, const ContentRoots& roots,
                                  std::shared_ptr<synth::LocalAssetCatalog>& catalog)
{
    if (!catalog)
    {
        const auto standard = standardContentRoots();
        if (roots.factoryWavetables == standard.factoryWavetables && roots.factoryInstruments == standard.factoryInstruments
            && roots.userWavetables == standard.userWavetables && roots.userInstruments == standard.userInstruments
            && roots.soundpacks == standard.soundpacks)
            catalog = std::make_shared<synth::LocalAssetCatalog>();
        else
            catalog = std::make_shared<synth::LocalAssetCatalog>(
                std::vector<std::filesystem::path>{roots.factoryWavetables, roots.soundpacks, roots.userWavetables},
                std::vector<std::filesystem::path>{roots.factoryInstruments, roots.soundpacks, roots.userInstruments}, 0);
    }
    synth::LocalAssetResolver resolver(catalog);
    std::vector<Trace> results(sources.size());
    for (std::size_t i = 0; i < sources.size(); ++i)
        results[i] = preview(sources[i], resolver);
    return results;
}
}
