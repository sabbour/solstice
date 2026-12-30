#include "registrations/EditorRegistration.h"

#include "LiveCurveMarkers.h"

#include "components/Knob.h"
#include "panels/ControlFactory.h"
#include "panels/ModulationPopup.h"
#include "schema/ControlCatalog.h"

#include "Preset.h"

#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace solstice::editor
{
namespace
{
// A target without MODMATRIX destination text cannot take a new connection.
const juce::String structuralReason { "The app cannot add a connection to this setting." };
const juce::String structuralAction { "Change the amount of a connection that the preset has." };

std::optional<ui::ModulationSourceId> sourceId(const juce::String& name)
{
    const auto matches = [&name](const ui::ModulationSourceId& source)
    {
        if (ui::modulationSourceName(source).equalsIgnoreCase(name))
            return true;
        const auto stored = routeSourceText(source);
        return stored
            && juce::String(*stored).upToLastOccurrenceOf(":", false, false).equalsIgnoreCase(name);
    };
    for (const auto& category : ui::modulationSourceCategories())
        for (const auto& source : category.instances)
            if (matches(source))
                return source;

    for (int index = 0; index < 4; ++index)
        if (const ui::ModulationSourceId source { ui::ModulatorKind::Keytracking, index }; matches(source))
            return source;
    const ui::ModulationSourceId flipFlop { ui::ModulatorKind::FlipFlop, 0 };
    if (matches(flipFlop))
        return flipFlop;
    return std::nullopt;
}

// One shown row and the document connection that it edits.
struct Connection
{
    std::size_t index { 0 };
    double amountScale { 1.0 }; // the shown percent is weight * 100 * amountScale
    std::string source;
    std::string destination;
    // The stored range of the transfer function. Graph space 0 to 1 maps to low to high on both axes.
    double low { 0.0 };
    double high { 1.0 };
};

double number(const preset::AttributeValue& value)
{
    return juce::String(value.value).getDoubleValue();
}

// The group and the name of a destination in the destination menu, for example "Filter 1" and "Cutoff". A mixer
// gain shows in the routing group of its owner, the same as the Equator2 menu.
ui::ModulationDestinationChoice destinationChoice(const std::string& destination, const juce::String& field)
{
    auto group = juce::String(destination).upToFirstOccurrenceOf(":", false, false);
    juce::String name;
    if (const auto* spec = ui::findControl(field.toStdString()))
        name = juce::String(spec->label.data(), spec->label.size());
    if (name.isEmpty())
        name = field.isNotEmpty() ? field : juce::String(destination);
    if (group == "FX Routing Gain")
        group = "FX Routing";
    else if (group.endsWith(" Mixer Gain"))
        group = group.dropLastCharacters(juce::String(" Mixer Gain").length()) + " Routing";
    // A label that repeats the group drops it, so "Filter 1 Cutoff" shows as "Cutoff" in the "Filter 1" group.
    if (name.startsWith(group + " "))
        name = name.substring(group.length() + 1);
    return { group, name, field };
}

struct PopupState
{
    ui::ModulationPopup popup;
    std::vector<Connection> connections;
    std::uint64_t revision { 0 };
    // The document generation of the shown rows. An Add or DELETE from an older generation writes nothing.
    std::uint64_t generation { 0 };
    std::optional<std::size_t> focusConnection; // the document connection whose amount gets the focus next
    // The destinations that a new connection from the shown source cannot use, with the reason.
    // The cache key is the document generation and the source text.
    std::map<std::string, juce::String> blocked;
    std::optional<std::pair<std::uint64_t, std::string>> blockedKey;
};

const juce::String plannerReason { "The app cannot add a connection to this setting." };

// Tries each new connection on a copy of the document. A destination that the planner rejects is blocked.
// A connection that the sound engine cannot play is not blocked: the preset keeps it, and the engine keeps the
// previous sound and names the connection.
std::map<std::string, juce::String> blockedDestinations(const preset::PresetDocument& document, const std::string& source,
                                                        const std::vector<std::string>& destinations)
{
    std::map<std::string, juce::String> blocked;
    for (const auto& destination : destinations)
    {
        auto plan = preset::planModMatrixAdd(document, source, destination);
        if (!plan.valid() || (!plan.plan.edits.empty() && !preset::apply(document, std::move(plan.plan)).valid()))
            blocked[destination] = plannerReason;
    }
    return blocked;
}

// Projects the connections from the source of a source tab in document order.
ui::ModulationPopupModel projectSource(const EditorParts& parts, PopupState& state, const ui::ModulationSourceId& id)
{
    ui::ModulationPopupModel model;
    model.target = parts.panel.modulationTarget;
    model.source = id;
    const auto source = routeSourceText(id);
    model.structural = source.has_value();
    model.structuralReason = "The app cannot add a connection from this source.";
    model.structuralAction = "Change the amount of a connection that the preset has.";
    model.readOnly = !parts.session.editable();
    state.connections.clear();
    state.revision = parts.session.revision();
    state.generation = parts.wiring.documentGeneration();

    const auto& document = *parts.session.document();
    std::vector<std::pair<std::string, juce::String>> destinations;
    for (const auto& field : parts.state.synth.modulation.destinations)
        if (const auto text = routeDestinationText(field.toStdString()))
            destinations.emplace_back(*text, field);
    if (source && !model.readOnly)
    {
        const std::pair key { state.generation, *source };
        if (state.blockedKey != key)
        {
            std::vector<std::string> texts;
            for (const auto& destination : destinations)
                texts.push_back(destination.first);
            state.blocked = blockedDestinations(document, *source, texts);
            state.blockedKey = key;
        }
    }
    for (const auto& [text, field] : destinations)
    {
        auto choice = destinationChoice(text, field);
        if (source && !model.readOnly)
            if (const auto found = state.blocked.find(text); found != state.blocked.end())
            {
                choice.enabled = false;
                choice.reason = found->second;
            }
        model.destinations.push_back(std::move(choice));
    }

    for (std::size_t index = 0; source && index < document.connections().size(); ++index)
    {
        const auto& connection = document.connections()[index];
        if (connection.source != *source)
            continue;
        const auto field = preset::routeDestinationField(connection.destination);
        const auto scale = field ? field->amountScale : 1.0;
        Connection shown { index, scale, connection.source, connection.destination };
        if (connection.nodes.size() >= 2)
        {
            shown.low = number(connection.nodes.front().x);
            shown.high = number(connection.nodes.back().x);
            if (shown.high <= shown.low)
                shown = { index, scale, connection.source, connection.destination };
        }
        ui::ModulationPopupRow row;
        row.source = ui::modulationSourceName(id);
        row.id = id;
        row.amount = number(connection.weight) * 100.0 * scale;
        row.destination = field ? juce::String(field->field) : juce::String();
        row.destinationText = destinationChoice(connection.destination, row.destination).group + " - "
                            + destinationChoice(connection.destination, row.destination).name;
        const auto span = shown.high - shown.low;
        for (const auto& node : connection.nodes)
        {
            row.curve.push_back({ juce::jlimit(0.0, 1.0, (number(node.x) - shown.low) / span),
                                  juce::jlimit(0.0, 1.0, (number(node.y) - shown.low) / span) });
            row.bends.push_back(node.coef ? juce::jlimit(-1.0, 1.0, number(*node.coef)) : 0.0);
        }
        row.trace = curveTrace(row.curve, row.bends);
        if (!model.readOnly)
            if (const auto replacement = preset::planModMatrixCurveReplace(document, index,
                    { { "0", "0" }, { "1", "1" } }); !replacement.valid() && !replacement.diagnostics.empty())
                row.curveLocked = juce::String(replacement.diagnostics.front().message);
        model.rows.push_back(std::move(row));
        state.connections.push_back(shown);
    }
    return model;
}

// Projects the document connections to the target in document order.
ui::ModulationPopupModel project(const EditorParts& parts, PopupState& state)
{
    if (parts.panel.modulationSource)
        return projectSource(parts, state, *parts.panel.modulationSource);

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
    state.generation = parts.wiring.documentGeneration();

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
        ui::ModulationPopupRow row;
        row.source = id ? ui::modulationSourceName(*id) : source;
        row.id = id;
        row.amount = weight * 100.0 * field->amountScale;
        row.destination = model.target;
        row.destinationText = ui::modulationPopupTitle(model.target);
        Connection shown { index, field->amountScale, connection.source, connection.destination };
        if (connection.nodes.size() >= 2)
        {
            shown.low = number(connection.nodes.front().x);
            shown.high = number(connection.nodes.back().x);
            if (shown.high <= shown.low)
                shown = { index, field->amountScale, connection.source, connection.destination };
        }
        const auto span = shown.high - shown.low;
        for (const auto& node : connection.nodes)
        {
            row.curve.push_back({ juce::jlimit(0.0, 1.0, (number(node.x) - shown.low) / span),
                                  juce::jlimit(0.0, 1.0, (number(node.y) - shown.low) / span) });
            row.bends.push_back(node.coef ? juce::jlimit(-1.0, 1.0, number(*node.coef)) : 0.0);
        }
        row.trace = curveTrace(row.curve, row.bends);
        if (!model.readOnly)
            if (const auto replacement = preset::planModMatrixCurveReplace(document, index,
                    { { "0", "0" }, { "1", "1" } }); !replacement.valid() && !replacement.diagnostics.empty())
                row.curveLocked = juce::String(replacement.diagnostics.front().message);
        model.rows.push_back(std::move(row));
        state.connections.push_back(shown);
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

// Returns the component of a component ID, for example the workspace tab that opened a source pop-up.
juce::Component* findById(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id && root.isShowing())
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}

// The amount of each connection from the active source, by destination schema ID. No value: no active source.
using RingAmounts = std::optional<std::map<juce::String, double>>;

RingAmounts ringAmounts(const EditorParts& parts)
{
    if (!parts.panel.activeSource || parts.session.document() == nullptr)
        return std::nullopt;
    std::map<juce::String, double> result;
    if (const auto source = routeSourceText(*parts.panel.activeSource))
        for (const auto& connection : parts.session.document()->connections())
            if (connection.source == *source)
                if (const auto field = preset::routeDestinationField(connection.destination))
                    result[juce::String(field->field)] = number(connection.weight) * 100.0 * field->amountScale;
    return result;
}

// Gives each destination knob the context callback that opens its pop-up and the outer ring of the active source.
void connectKnobs(EditorParts& parts, juce::Component& root, ui::FocusArea area, const RingAmounts& rings)
{
    if (auto* knob = dynamic_cast<ui::Knob*>(&root))
    {
        const auto& id = knob->model().id;
        if (ui::findControl(id.toStdString()) == nullptr)
            return;
        ui::setControlContextCallback(*knob, [&parts, area](const ui::ControlContextRequest& request)
        {
            if (parts.panelAction)
                parts.panelAction(ui::OpenModulation { { area, request.id } });
        });
        // Only a target with route text can take a ring connection.
        std::optional<double> ring;
        if (rings && routeDestinationText(id.toStdString()))
        {
            const auto found = rings->find(id);
            ring = found != rings->end() ? found->second : 0.0;
        }
        knob->setRing(ring, [&parts](const ui::KnobRingEvent& event)
        {
            if (parts.panelAction)
                parts.panelAction(ui::RingDrag { event.id, event.amount, event.gesture });
        });
        return;
    }
    for (auto* child : root.getChildren())
        connectKnobs(parts, *child, area, rings);
}

void connectAllKnobs(EditorParts& parts)
{
    const auto rings = ringAmounts(parts);
    connectKnobs(parts, parts.synth, ui::FocusArea::Page, rings);
    connectKnobs(parts, parts.routing, ui::FocusArea::Page, rings);
    connectKnobs(parts, parts.effects, ui::FocusArea::Page, rings);
    connectKnobs(parts, parts.workspace, ui::FocusArea::Workspace, rings);
}
} // namespace

void registerModulationPopup(EditorParts& parts)
{
    auto state = std::make_shared<PopupState>();

    // Only a route from an Expression source has a live input. A closed editor shows no marker.
    parts.showCurveMarkers = [&parts, state](const std::array<std::optional<double>, 5>& markers)
    {
        auto& popup = state->popup;
        const auto& source = popup.model().source;
        popup.curveEditor().setMarker(popup.isShowing() && popup.editedCurve() && source
                                          ? routeMarker(markers, parts.workspace.model().structure.modulation, *source)
                                          : std::nullopt);
    };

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
        const auto& fromSource = parts.panel.modulationSource;
        if (action.request == ui::ModulationPopupRequest::Add)
        {
            // A source pop-up adds from its source to the chosen destination.
            const auto source = fromSource ? routeSourceText(*fromSource)
                                           : (action.source ? routeSourceText(*action.source) : std::nullopt);
            const auto destination = routeDestinationText((fromSource ? action.destination : target).toStdString());
            if (!source || !destination)
                return;
            // A choice from an older document writes nothing. The refresh shows the current rows.
            if (state->generation != parts.wiring.documentGeneration())
            {
                if (parts.refresh)
                    parts.refresh();
                return;
            }
            // A pair that the preset has already gets the focus. The add writes nothing.
            if (const auto existing = parts.wiring.findConnection(*source, *destination))
            {
                state->focusConnection = existing;
                if (parts.refresh)
                    parts.refresh();
                return;
            }
            // A blocked destination writes nothing. The pop-up disables it, so this is a second guard.
            if (fromSource)
                if (const auto found = state->blocked.find(*destination); found != state->blocked.end())
                {
                    if (parts.showMessage)
                        parts.showMessage(found->second.toStdString());
                    return;
                }
            const auto scale = preset::routeDestinationField(*destination).value_or(preset::RouteDestinationField {}).amountScale;
            // The add writes the route and its weight in one edit: one undo step and one engine reload.
            const auto result = parts.wiring.addConnection(*source, *destination, state->generation,
                                                           ui::newConnectionAmount / 100.0 / scale);
            state->focusConnection = parts.wiring.findConnection(*source, *destination);
            finishEdit(parts, result);
            return;
        }
        if (action.row < 0 || action.row >= static_cast<int>(state->connections.size()))
            return;
        const auto& connection = state->connections[static_cast<std::size_t>(action.row)];
        if (action.request == ui::ModulationPopupRequest::ExportCurve
            || action.request == ui::ModulationPopupRequest::ImportCurve)
        {
            if (parts.panelAction)
                parts.panelAction(ui::RouteCurveFileAction {
                    action.request == ui::ModulationPopupRequest::ExportCurve
                        ? ui::RouteCurveFileOperation::Export : ui::RouteCurveFileOperation::Import,
                    connection.index, state->revision, state->generation, connection.source, connection.destination });
            return;
        }
        if (action.request == ui::ModulationPopupRequest::Delete)
        {
            // The row index belongs to the generation of the shown rows. A stale DELETE removes nothing.
            if (state->generation != parts.wiring.documentGeneration())
            {
                if (parts.refresh)
                    parts.refresh();
                return;
            }
            finishEdit(parts, parts.wiring.removeConnection(connection.index, state->generation));
            return;
        }
        if (action.request == ui::ModulationPopupRequest::Destination)
        {
            const auto destination = routeDestinationText(action.destination.toStdString());
            const auto& stored = parts.session.document()->connections()[connection.index];
            if (!destination || *destination == stored.destination)
                return;
            if (fromSource)
                if (const auto found = state->blocked.find(*destination); found != state->blocked.end())
                {
                    if (parts.showMessage)
                        parts.showMessage(found->second.toStdString());
                    return;
                }
            const auto source = stored.source;
            const auto result = parts.wiring.replaceConnection(connection.index, source, *destination);
            state->focusConnection = parts.wiring.findConnection(source, *destination);
            finishEdit(parts, result);
            return;
        }
        if (action.request == ui::ModulationPopupRequest::Curve)
        {
            if (action.change == ui::NodeChange::Bend)
            {
                // A bend drag plays each Preview. Only the release writes the bend.
                if (action.node < 0)
                    return;
                const auto result = parts.wiring.connectionBend(connection.index, state->revision,
                                                                static_cast<std::size_t>(action.node), action.bend,
                                                                action.gesture);
                if (!result.ok() && parts.showMessage)
                    parts.showMessage(result.error);
                if (result.changed && parts.refresh)
                    parts.refresh();
                return;
            }
            // A node drag plays each Preview. Only the release writes the node.
            if (action.gesture != ui::ControlGesture::Commit && action.change != ui::NodeChange::Move)
                return;
            const auto span = connection.high - connection.low;
            const auto x = connection.low + action.position.x * span;
            const auto y = connection.low + action.position.y * span;
            PresetWiringResult result;
            if (action.change == ui::NodeChange::Add)
                result = parts.wiring.connectionNodeAdd(connection.index, state->revision, x, y);
            else if (action.node < 0)
                return;
            else if (action.change == ui::NodeChange::Remove)
                result = parts.wiring.connectionNodeRemove(connection.index, state->revision,
                                                           static_cast<std::size_t>(action.node));
            else
                result = parts.wiring.connectionNode(connection.index, state->revision,
                                                     static_cast<std::size_t>(action.node), x, y, action.gesture);
            if (!result.ok() && parts.showMessage)
                parts.showMessage(result.error);
            if (parts.refresh && action.gesture == ui::ControlGesture::Commit)
                parts.refresh();
            return;
        }
        if (action.request == ui::ModulationPopupRequest::ResetCurve)
        {
            // A stale row writes nothing. The refresh shows the current rows.
            const auto result = parts.wiring.connectionCurveReset(connection.index, state->revision);
            if (!result.ok() && parts.showMessage)
                parts.showMessage(result.error);
            if (parts.refresh)
                parts.refresh();
            return;
        }
        if (action.request == ui::ModulationPopupRequest::CopyCurve)
        {
            if (const auto text = parts.wiring.connectionCurveText(connection.index, state->revision))
                juce::SystemClipboard::copyTextToClipboard(juce::String(*text));
            else if (parts.refresh)
                parts.refresh();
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
                // A source pop-up returns the focus to its workspace tab.
                auto* opener = parts.panel.modulationSource ? findById(parts.workspace, target) : findKnob(parts.synth, target);
                for (auto* root : { static_cast<juce::Component*>(&parts.routing), static_cast<juce::Component*>(&parts.effects),
                                    static_cast<juce::Component*>(&parts.workspace) })
                    if (opener == nullptr && !parts.panel.modulationSource)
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
} // namespace solstice::editor
