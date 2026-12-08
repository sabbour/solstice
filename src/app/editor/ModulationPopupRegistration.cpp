#include "editor/EditorRegistration.h"

#include "components/Knob.h"
#include "panels/ControlFactory.h"
#include "panels/ModulationPopup.h"
#include "schema/ControlCatalog.h"

#include <array>
#include <memory>
#include <optional>

namespace solstice::app::editor
{
namespace
{
// Issue #108 adds the exact structural plans for a new, changed, or removed connection.
const juce::String structuralReason {
    "The app cannot add, change, or delete a connection yet. Issue #108 adds these edits."
};

// The schema names of the Source N:k route indexes in docs/specs/PRESET_FORMAT.md.
constexpr std::array<const char*, 27> sourceRouteNames {
    "Level", "Coarse", "Fine", "Pan", "Wavetable Position", "Wavetable Pulse Width", "Wavetable Symmetry",
    "Wavetable Unison", "Wavetable Detune", "Wavetable Stereo Spread", "Wavetable FM Amount 1",
    "Wavetable FM Amount 2", "Wavetable Ring Mod Amount", "Noise Width", "Noise Density", "Granular Rate",
    "Granular Position", "Granular Grain Width", "Granular Grain Tilt", "Granular Grain Shape",
    "Granular Frequency Random Depth", "Granular Start Position Random Depth", "Granular Stereo Width",
    "Granular Sampler Index", "Granular Scan Rate", "Granular Grain Direction", "Sampler Start Offset"
};

// Returns the schema ID of a document destination such as "Source 1:3", or an empty string.
juce::String destinationSchemaId(const std::string& destination)
{
    const auto text = juce::String(destination);
    const auto owner = text.upToLastOccurrenceOf(":", false, false);
    const auto index = text.fromLastOccurrenceOf(":", false, false);
    if (!owner.startsWith("Source ") || !index.containsOnly("0123456789") || index.isEmpty())
        return {};
    const auto route = index.getIntValue();
    if (route < 0 || route >= static_cast<int>(sourceRouteNames.size()))
        return {};
    return owner + " " + sourceRouteNames[static_cast<std::size_t>(route)];
}

std::optional<ui::ModulationSourceId> sourceId(const juce::String& name)
{
    for (const auto& category : ui::modulationSourceCategories())
        for (const auto& source : category.instances)
            if (ui::modulationSourceName(source).equalsIgnoreCase(name))
                return source;
    return std::nullopt;
}

// One shown row and the document connection that it edits.
struct Connection
{
    std::size_t index { 0 };
    double weight { 0.0 };
};

struct PopupState
{
    ui::ModulationPopup popup;
    std::vector<Connection> connections;
    std::uint64_t revision { 0 };
};

// Projects the document connections to the target in document order.
ui::ModulationPopupModel project(const EditorParts& parts, PopupState& state)
{
    ui::ModulationPopupModel model;
    model.target = parts.panel.modulationTarget;
    model.structural = false;
    model.structuralReason = structuralReason;
    model.readOnly = !parts.session.editable();
    state.connections.clear();
    state.revision = parts.session.revision();

    const auto& document = *parts.session.document();
    for (std::size_t index = 0; index < document.connections().size(); ++index)
    {
        const auto& connection = document.connections()[index];
        if (destinationSchemaId(connection.destination) != model.target)
            continue;
        // A document source has an output index, for example "LFO 1:0". The pop-up shows the modulator name.
        auto source = juce::String(connection.source);
        if (source.fromLastOccurrenceOf(":", false, false).containsOnly("0123456789"))
            source = source.upToLastOccurrenceOf(":", false, false);
        const auto weight = juce::String(connection.weight.value).getDoubleValue();
        const auto id = sourceId(source);
        model.rows.push_back({ id ? ui::modulationSourceName(*id) : source, id, weight * 100.0 });
        state.connections.push_back({ index, weight });
    }
    return model;
}

// Returns the shown knob of a schema ID. The shell gives the focus back to it when the pop-up closes.
juce::Component* findKnob(juce::Component& root, const juce::String& id)
{
    if (auto* knob = dynamic_cast<ui::Knob*>(&root); knob != nullptr && knob->model().id == id && knob->isShowing())
        return knob;
    for (auto* child : root.getChildren())
        if (auto* found = findKnob(*child, id))
            return found;
    return nullptr;
}

// Gives each destination knob the context callback that opens its pop-up.
void connectKnobs(EditorParts& parts, juce::Component& root, ui::FocusArea area)
{
    if (auto* knob = dynamic_cast<ui::Knob*>(&root))
    {
        if (ui::findControl(knob->model().id.toStdString()) != nullptr)
            ui::setControlContextCallback(*knob, [&parts, area](const ui::ControlContextRequest& request)
            {
                if (parts.panelAction)
                    parts.panelAction(ui::OpenModulation { { area, request.id } });
            });
        return;
    }
    for (auto* child : root.getChildren())
        connectKnobs(parts, *child, area);
}

void connectAllKnobs(EditorParts& parts)
{
    connectKnobs(parts, parts.synth, ui::FocusArea::Page);
    connectKnobs(parts, parts.routing, ui::FocusArea::Page);
    connectKnobs(parts, parts.effects, ui::FocusArea::Page);
    connectKnobs(parts, parts.workspace, ui::FocusArea::Workspace);
}
} // namespace

void registerModulationPopup(EditorParts& parts)
{
    auto state = std::make_shared<PopupState>();

    // The state owns the pop-up, so the callback cannot outlive the state.
    state->popup.setActionCallback([&parts, state = state.get()](const ui::ModulationPopupAction& action)
    {
        if (action.request == ui::ModulationPopupRequest::Close)
        {
            if (parts.panelAction)
                parts.panelAction(ui::CloseOverlay {});
            return;
        }
        // The pop-up disables the structural requests. Only a committed amount changes the document.
        if (action.request != ui::ModulationPopupRequest::Amount || action.gesture != ui::ControlGesture::Commit
            || action.row < 0 || action.row >= static_cast<int>(state->connections.size()))
            return;

        const auto& connection = state->connections[static_cast<std::size_t>(action.row)];
        const auto result = parts.wiring.connectionWeight(connection.index, state->revision, action.amount / 100.0);
        if (!result.ok() && parts.showMessage)
            parts.showMessage(result.error);
        if (parts.refresh)
            parts.refresh();
    });

    connectAllKnobs(parts);
    parts.modelUpdates.push_back([&parts, state]
    {
        connectAllKnobs(parts);
        auto& popup = state->popup;
        if (parts.panel.overlay == ui::EditorOverlay::Modulation)
        {
            popup.setModel(project(parts, *state));
            if (parts.shell.modal() != &popup)
            {
                const auto& target = parts.panel.modulationTarget;
                auto* opener = findKnob(parts.synth, target);
                for (auto* root : { static_cast<juce::Component*>(&parts.routing), static_cast<juce::Component*>(&parts.effects),
                                    static_cast<juce::Component*>(&parts.workspace) })
                    if (opener == nullptr)
                        opener = findKnob(*root, target);
                parts.shell.showModal(&popup, opener);
            }
        }
        else if (parts.shell.modal() == &popup)
        {
            parts.shell.closeModal();
        }
    });
}
} // namespace solstice::app::editor
