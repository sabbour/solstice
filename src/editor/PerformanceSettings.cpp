#include "PerformanceSettings.h"

namespace solstice::editor
{
namespace
{
ui::PerformanceLayerSettings layerSettings(const synth::ArpLayer& layer)
{
    return { layer.hits, layer.offset, layer.rate, layer.fineSubdivision, static_cast<int>(layer.feel), layer.octaves,
             static_cast<int>(layer.order), layer.gate };
}

synth::ArpLayer arpLayer(const ui::PerformanceLayerSettings& layer)
{
    synth::ArpLayer result;
    result.hits = layer.hits;
    result.offset = layer.offset;
    result.rate = layer.rate;
    result.fineSubdivision = layer.fineSubdivision;
    result.feel = static_cast<synth::ArpFeel>(layer.feel);
    result.octaves = layer.octaves;
    result.order = static_cast<synth::ArpOrder>(layer.order);
    result.gate = layer.gate;
    return result;
}
} // namespace

ui::PerformancePlayback performancePlayback(const synth::PerformanceActivity& activity)
{
    ui::PerformancePlayback result;
    result.steps = activity.steps;
    result.availableSources = activity.availableSources;
    for (std::size_t index = 0; index < result.steps.size(); ++index)
        if (result.steps[index] >= 0)
            result.effective[index] = layerSettings(activity.effective[index]);
    for (std::size_t note = 0; note < result.generated.size(); ++note)
        result.generated.set(note, ((activity.notes[note / 64] >> (note % 64)) & 1U) != 0);
    return result;
}

ui::PerformanceSettings performanceSettings(const synth::PerformanceConfig& config)
{
    ui::PerformanceSettings result;
    const auto& chords = config.chords;
    result.chords = chords.enabled;
    result.root = chords.root;
    result.scale = chords.scale == synth::PerformanceScale::Major ? 0 : 1;
    for (std::size_t index = 0; index < chords.shapes.size(); ++index)
        result.shapes[index] = static_cast<int>(chords.shapes[index]);
    result.bass = chords.bass;
    result.invert = chords.invert;
    result.strum = chords.strum;
    result.subdivision = chords.subdivision;
    result.chordPress = chords.gestures.press;
    result.chordGlide = chords.gestures.glide;
    result.chordSlide = chords.gestures.slide;
    result.chordStrike = chords.gestures.strike;
    result.chordLift = chords.gestures.lift;

    result.arpeggiator = config.arpeggiator;
    result.patternId = config.patternId;
    for (std::size_t index = 0; index < config.layers.size(); ++index)
    {
        result.layers[index] = layerSettings(config.layers[index]);
        for (std::size_t slot = 0; slot < config.routes[index].size(); ++slot)
        {
            const auto& route = config.routes[index][slot];
            result.routes[index][slot] = { static_cast<int>(route.source), route.amount, route.bypassed };
        }
    }
    result.swing = config.swing;
    result.hold = config.hold;
    result.sync = config.sync;
    result.freeBeatMs = config.freeBeatMs;
    result.gridStart = config.arpStart == synth::ArpStart::DawGrid;

    result.effects = config.audioEffects;
    for (std::size_t index = 0; index < config.pads.size(); ++index)
    {
        const auto& pad = config.pads[index];
        result.pads[index] = { pad.effect != synth::PerformanceEffect::None, pad.x, pad.y, pad.hold, pad.contact };
    }
    return result;
}

synth::PerformanceConfig performanceConfig(const ui::PerformanceSettings& settings)
{
    synth::PerformanceConfig result;
    auto& chords = result.chords;
    chords.enabled = settings.chords;
    chords.root = settings.root;
    // Only Major and Minor have native interval tables. The view does not offer the other scales.
    chords.scale = settings.scale == 0 ? synth::PerformanceScale::Major : synth::PerformanceScale::Minor;
    for (std::size_t index = 0; index < chords.shapes.size(); ++index)
        chords.shapes[index] = static_cast<synth::ChordShape>(settings.shapes[index]);
    chords.bass = settings.bass;
    chords.invert = settings.invert;
    chords.strum = settings.strum;
    chords.subdivision = settings.subdivision;
    chords.gestures = {settings.chordPress, settings.chordGlide, settings.chordSlide,
                       settings.chordStrike, settings.chordLift};

    result.arpeggiator = settings.arpeggiator;
    result.patternId = settings.patternId;
    for (std::size_t index = 0; index < result.layers.size(); ++index)
    {
        result.layers[index] = arpLayer(settings.layers[index]);
        for (std::size_t slot = 0; slot < result.routes[index].size(); ++slot)
        {
            const auto& route = settings.routes[index][slot];
            result.routes[index][slot] = { static_cast<synth::ArpSource>(route.source), route.amount, route.bypassed };
        }
    }
    result.swing = settings.swing;
    result.hold = settings.hold;
    result.sync = settings.sync;
    result.freeBeatMs = settings.freeBeatMs;
    result.arpStart = settings.gridStart ? synth::ArpStart::DawGrid : synth::ArpStart::KeyPress;

    result.audioEffects = settings.effects;
    for (std::size_t index = 0; index < result.pads.size(); ++index)
    {
        const auto& pad = settings.pads[index];
        result.pads[index] = { pad.assigned ? synth::performancePadEffects[index] : synth::PerformanceEffect::None,
                               pad.x, pad.y, pad.hold, pad.contact };
    }
    return result;
}

ui::PerformancePanelModel performanceModel(const synth::PerformanceConfig& config,
                                           const ui::LiveMacros& live,
                                           bool pianoEnabled,
                                           const juce::String& pianoStatus)
{
    ui::PerformancePanelModel model;
    model.settings = performanceSettings(config);
    model.patternLayers = performanceSettings(synth::PerformanceConfig {}).layers;
    model.playableScales[0] = true;
    model.playableScales[1] = true;
    model.live = live;
    model.pianoEnabled = pianoEnabled;
    model.pianoStatus = pianoStatus;
    return model;
}
} // namespace solstice::editor
