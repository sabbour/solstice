#include "editor/EditorRegistration.h"

#include "components/Knob.h"
#include "panels/ControlFactory.h"
#include "panels/ModulationPopup.h"
#include "schema/ControlCatalog.h"

#include "Preset.h"

#include <memory>
#include <optional>
#include <utility>

namespace solstice::app::editor
{
namespace
{
// A target without MODMATRIX destination text cannot take a new connection.
const juce::String structuralReason { "The app cannot add a connection to this setting." };
const juce::String structuralAction { "Change the amount of a connection that the preset has." };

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
    double amountScale { 1.0 }; // the shown percent is weight * 100 * amountScale
};

struct PopupState
{
    ui::ModulationPopup popup;
    std::vector<Connection> connections;
    std::uint64_t revision { 0 };
    std::optional<std::size_t> focusConnection; // the document connection whose amount gets the focus next
};

// Projects the document connections to the target in document order.
ui::ModulationPopupModel project(const EditorParts& parts, PopupState& state)
{
    ui::ModulationPopupModel model;
    model.target = parts.panel.modulationTarget;
    model.structural = routeDestinationText(model.target.toStdString()).has_value();
    model.structuralReason = structuralReason;
    model.structuralAction = structuralAction;
    model.readOnly = !parts.session.editable();
    // A locked preset gives the reason of the session owner, the same notice as the target control.
    if (model.readOnly)
        if (const auto found = parts.state.values.find(model.target); found != parts.state.values.end())
            model.notices = found->second.notices;
    state.connections.clear();
    state.revision = parts.session.revision();

    const auto& document = *parts.session.document();
    for (std::size_t index = 0; index < document.connections().size(); ++index)
    {
        const auto& connection = document.connections()[index];
        const auto field = preset::routeDestinationField(connection.destination);
        if (!field || juce::String(field->field) != model.target)
            continue;
        // A document source has an output index, for example "LFO 1:0". The pop-up shows the modulator name.
        auto source = juce::String(connection.source);
        if (source.fromLastOccurrenceOf(":", false, false).containsOnly("0123456789"))
            source = source.upToLastOccurrenceOf(":", false, false);
        const auto weight = juce::String(connection.weight.value).getDoubleValue();
        const auto id = sourceId(source);
        model.rows.push_back({ id ? ui::modulationSourceName(*id) : source, id, weight * 100.0 * field->amountScale });
        state.connections.push_back({ index, field->amountScale });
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
        // The pop-up disables the structural requests when the target has no route text.
        const auto& target = parts.panel.modulationTarget;
        if (action.request == ui::ModulationPopupRequest::Add)
        {
            const auto source = action.source ? routeSourceText(*action.source) : std::nullopt;
            const auto destination = routeDestinationText(target.toStdString());
            if (!source || !destination)
                return;
            // A pair that the preset has already gets the focus. The add writes nothing.
            if (const auto existing = parts.wiring.findConnection(*source, *destination))
            {
                state->focusConnection = existing;
                if (parts.refresh)
                    parts.refresh();
                return;
            }
            const auto scale = preset::routeDestinationField(*destination).value_or(preset::RouteDestinationField {}).amountScale;
            const auto result = parts.wiring.setConnection(*source, *destination,
                                                           ui::newConnectionAmount / 100.0 / scale);
            state->focusConnection = parts.wiring.findConnection(*source, *destination);
            finishEdit(parts, result);
            return;
        }
        if (action.row < 0 || action.row >= static_cast<int>(state->connections.size()))
            return;
        const auto& connection = state->connections[static_cast<std::size_t>(action.row)];
        if (action.request == ui::ModulationPopupRequest::Delete)
        {
            finishEdit(parts, parts.wiring.removeConnection(connection.index, parts.wiring.documentGeneration()));
            return;
        }
        if (action.request == ui::ModulationPopupRequest::Source)
        {
            const auto source = action.source ? routeSourceText(*action.source) : std::nullopt;
            const auto& stored = parts.session.document()->connections()[connection.index];
            if (!source || *source == stored.source)
                return;
            const auto destination = stored.destination;
            const auto result = parts.wiring.replaceConnection(connection.index, *source, destination);
            state->focusConnection = parts.wiring.findConnection(*source, destination);
            finishEdit(parts, result);
            return;
        }
        // Only a committed amount changes the document.
        if (action.request != ui::ModulationPopupRequest::Amount || action.gesture != ui::ControlGesture::Commit)
            return;

        // The slider gives -100 to 100 percent. A half-scale destination stores up to twice that weight.
        const auto amount = juce::jlimit(-100.0, 100.0, action.amount);
        const auto result = parts.wiring.connectionWeight(connection.index, state->revision,
                                                          amount / 100.0 / connection.amountScale);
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
            if (const auto focus = std::exchange(state->focusConnection, std::nullopt))
                for (std::size_t row = 0; row < state->connections.size(); ++row)
                    if (state->connections[row].index == *focus && popup.isShowing())
                        popup.amountSlider(static_cast<int>(row)).grabKeyboardFocus();
        }
        else if (parts.shell.modal() == &popup)
        {
            parts.shell.closeModal();
        }
    });
}
} // namespace solstice::app::editor
