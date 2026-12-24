#include "registrations/EditorRegistration.h"

#include <optional>
#include <utility>

namespace solstice::editor
{
namespace
{
// Reads the source number from a "Source N Type" commit. Another event gives no value.
std::optional<std::size_t> sourceTypeSource(const ui::ControlEvent& event)
{
    if (event.gesture != ui::ControlGesture::Commit)
        return std::nullopt;
    for (std::size_t source = 1; source <= 6; ++source)
        if (event.id == "Source " + juce::String(static_cast<int>(source)) + " Type")
            return source;
    return std::nullopt;
}
} // namespace

void finishEdit(EditorParts& parts, const PresetWiringResult& result, bool showWarnings)
{
    if (! result.ok())
    {
        if (parts.showMessage)
            parts.showMessage(result.error);
    }
    else if (! result.changed)
        return;
    else if (showWarnings && ! result.warnings.empty() && parts.showMessage)
        parts.showMessage(presetWarningText(result.warnings));
    if (parts.refresh)
        parts.refresh();
}

void runSynthEdit(EditorParts& parts, const ui::SynthPageAction& action)
{
    const auto* control = std::get_if<ui::ControlEvent>(&action);
    const auto source = control != nullptr ? sourceTypeSource(*control) : std::nullopt;
    if (source && parts.confirm)
    {
        const auto type = static_cast<preset::SourceType>(juce::roundToInt(control->value));
        const auto preview = parts.wiring.previewSourceType(*source, type);
        if (preview.ok() && ! preview.warnings.empty())
        {
            // The selector shows the stored type until the user accepts the change.
            if (parts.refresh)
                parts.refresh();
            parts.confirm(presetWarningText(preview.warnings) + "\n\nChange the source type?",
                          [&parts, action] { finishEdit(parts, parts.wiring.synth(action), false); });
            return;
        }
    }
    finishEdit(parts, parts.wiring.synth(action));
}

// The SYNTH page sends source clicks to the shared state. After each change it shows the selected source, or the
// analyzer when no source is selected. Preset edits, source type changes, and wavetable choices go to PresetWiring.
void registerSynth(EditorParts& parts)
{
    parts.synth.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.synth.setActionCallback([&parts](const ui::SynthPageAction& action) { runSynthEdit(parts, action); });
    parts.synth.setContentCallback([&parts](const ui::ContentEvent& event)
    {
        finishEdit(parts, event.kind == ui::ContentKind::Instrument
                              ? parts.wiring.instrumentChoice(event.source, event.content)
                              : parts.wiring.contentChoice(event.source, event.content));
    });
    parts.synth.setContentBrowserCallback([&parts](const ui::ContentBrowserAction& action)
    {
        if (const auto* event = std::get_if<ui::ContentEvent>(&action))
            parts.synth.chooseContent(event->source, event->content);
        else if (parts.contentBrowser)
            parts.contentBrowser(action);
    });
    parts.modelUpdates.push_back([&parts] { parts.synth.setSelectedSource(parts.panel.source); });
}
} // namespace solstice::editor
