#include "panels/EditorPanelState.h"

#include <algorithm>
#include <type_traits>

namespace solstice::ui
{
namespace
{
bool inRange(int index, int count) noexcept
{
    return index >= 0 && index < count;
}

int modulatorCount(ModulatorKind kind) noexcept
{
    switch (kind)
    {
        case ModulatorKind::Envelope: return editorEnvelopeCount;
        case ModulatorKind::Lfo: return editorLfoTabCount;
        case ModulatorKind::Random:
        case ModulatorKind::Keytracking: return 4;
        case ModulatorKind::FlipFlop: return 1;
        default: return 0;
    }
}

template <typename Value>
EditorPanelResult setField(Value& field, const Value& value)
{
    if (field == value)
        return {};
    field = value;
    return { true, {} };
}

EditorPanelResult apply(EditorPanelState& state, const SelectSource& action)
{
    if (!inRange(action.source, editorSourceCount))
        return {};

    const auto changed = state.source != action.source || state.lastSource != action.source;
    state.lastSource = action.source;
    if (state.source == action.source && !action.poweredOff)
    {
        // A second click on the badge of the selected source shows the analyzer, as in Equator2.
        if (action.click == SourceClick::Badge)
            return setField(state.source, std::optional<int> {});
        return { changed, {} };
    }

    EditorPanelResult result { changed, {} };
    state.source = action.source;
    if (action.poweredOff)
    {
        const auto id = "Source " + juce::String(action.source + 1) + " Enabled";
        result.request = SynthPageAction { ControlEvent { id, ControlGesture::Commit, 1.0 } };
    }
    return result;
}

EditorPanelResult apply(EditorPanelState& state, const SelectModulator& action)
{
    const auto& modulator = action.modulator;
    if (!inRange(modulator.index, modulatorCount(modulator.kind)))
        return {};
    if (modulator.lane)
        return {};

    if (state.activeSource == modulator)
    {
        state.activeSource.reset();
        return { true, {} };
    }

    if (modulator.kind == ModulatorKind::Envelope)
        state.envelope = modulator.index;
    else if (modulator.kind == ModulatorKind::Lfo)
        state.lfo = modulator.index;
    state.activeSource = modulator;
    return { true, {} };
}

EditorPanelResult apply(EditorPanelState& state, const SelectKeytrackingCurve& action)
{
    if (!inRange(action.curve, 4) || !state.activeSource
        || state.activeSource->kind != ModulatorKind::Keytracking)
        return {};
    const auto source = ModulationSourceId { ModulatorKind::Keytracking, action.curve };
    return setField(state.activeSource, std::optional<ModulationSourceId> { source });
}

EditorPanelResult apply(EditorPanelState& state, const SelectPage& action)
{
    if (state.page == action.page)
        return {};

    state.page = action.page;
    // The old page leaves the canvas, so its focused control does too. The shared panels keep the focus.
    if (state.focus && state.focus->area == FocusArea::Page)
        state.focus = FocusTarget { FocusArea::TopBar, editorTabId(action.page) };
    return { true, {} };
}

EditorPanelResult openOverlay(EditorPanelState& state, EditorOverlay overlay, FocusTarget opener, juce::String target,
                              std::optional<ModulationSourceId> source = std::nullopt)
{
    if (state.overlay != EditorOverlay::None)
        return {};

    state.overlay = overlay;
    state.opener = std::move(opener);
    state.modulationTarget = std::move(target);
    state.modulationSource = source;
    state.focus = FocusTarget { FocusArea::Overlay, overlay == EditorOverlay::Global ? "GLOBAL" : state.modulationTarget };
    return { true, {} };
}

EditorPanelResult closeOverlay(EditorPanelState& state)
{
    if (state.overlay == EditorOverlay::None)
        return {};

    state.overlay = EditorOverlay::None;
    state.modulationTarget.clear();
    state.modulationSource.reset();
    state.focus = state.opener;
    state.opener.reset();
    return { true, {} };
}

EditorPanelResult apply(EditorPanelState& state, const RingDrag& action)
{
    // Without an active source the knob handles the drag as a value change. Only a commit adds a connection.
    if (!state.activeSource || action.gesture != ControlGesture::Commit || action.destination.isEmpty())
        return {};
    return { false, ConnectionEdit { ConnectionChange::Set, { *state.activeSource, action.destination, action.amount } } };
}
} // namespace

bool operator==(const ModulationSourceId& left, const ModulationSourceId& right) noexcept
{
    return left.kind == right.kind && left.index == right.index && left.lane == right.lane;
}

bool operator==(const ModulationLink& left, const ModulationLink& right) noexcept
{
    return left.source == right.source && left.destination == right.destination && left.amount == right.amount;
}

bool operator==(const ConnectionEdit& left, const ConnectionEdit& right) noexcept
{
    return left.change == right.change && left.link == right.link;
}

bool operator==(const FocusTarget& left, const FocusTarget& right) noexcept
{
    return left.area == right.area && left.id == right.id;
}

bool operator==(const EditorPanelState& left, const EditorPanelState& right) noexcept
{
    return left.page == right.page && left.source == right.source && left.lastSource == right.lastSource
        && left.envelope == right.envelope && left.lfo == right.lfo && left.curve == right.curve
        && left.math == right.math
        && left.activeSource == right.activeSource && left.expansion == right.expansion
        && left.effectSlot == right.effectSlot && left.overlay == right.overlay
        && left.modulationTarget == right.modulationTarget && left.modulationSource == right.modulationSource
        && left.focus == right.focus
        && left.opener == right.opener && left.pointed == right.pointed;
}

EditorPanelResult applyPanelAction(EditorPanelState& state, const EditorPanelAction& action)
{
    return std::visit(
        [&state](const auto& value) -> EditorPanelResult
        {
            using Action = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Action, SelectSource> || std::is_same_v<Action, SelectModulator>
                          || std::is_same_v<Action, SelectKeytrackingCurve>
                          || std::is_same_v<Action, SelectPage> || std::is_same_v<Action, RingDrag>)
            {
                return apply(state, value);
            }
            else if constexpr (std::is_same_v<Action, ShowAnalyzer>)
            {
                if (state.source)
                {
                    state.lastSource = *state.source;
                    return setField(state.source, std::optional<int> {});
                }
                return setField(state.source, std::optional<int> { state.lastSource });
            }
            else if constexpr (std::is_same_v<Action, SelectCurve>)
            {
                return inRange(value.curve, editorCurveCount) ? setField(state.curve, value.curve) : EditorPanelResult {};
            }
            else if constexpr (std::is_same_v<Action, SelectMathTab>)
            {
                return setField(state.math, value.tab);
            }
            else if constexpr (std::is_same_v<Action, ToggleExpansion>)
            {
                // Collapse keeps every tab selection, so the restored rows show the same tabs.
                const auto next = state.expansion == value.panel ? WorkspaceExpansion::None : value.panel;
                return setField(state.expansion, next);
            }
            else if constexpr (std::is_same_v<Action, SelectEffectSlot>)
            {
                return inRange(value.slot, editorEffectSlotCount) ? setField(state.effectSlot, value.slot)
                                                                  : EditorPanelResult {};
            }
            else if constexpr (std::is_same_v<Action, ToggleGlobal>)
            {
                if (state.overlay == EditorOverlay::Global)
                    return closeOverlay(state);
                return openOverlay(state, EditorOverlay::Global, { FocusArea::TopBar, "GLOBAL" }, {});
            }
            else if constexpr (std::is_same_v<Action, OpenModulation>)
            {
                return value.target.id.isEmpty()
                         ? EditorPanelResult {}
                         : openOverlay(state, EditorOverlay::Modulation, value.target, value.target.id, value.source);
            }
            else if constexpr (std::is_same_v<Action, CloseOverlay>)
            {
                return closeOverlay(state);
            }
            else if constexpr (std::is_same_v<Action, PointControl>)
            {
                if (value.inside)
                    return setField(state.pointed, value.id);
                return state.pointed == value.id ? setField(state.pointed, juce::String()) : EditorPanelResult {};
            }
            else if constexpr (std::is_same_v<Action, FocusControl>)
            {
                // An overlay keeps the focus until it closes.
                if (state.overlay != EditorOverlay::None && (!value.target || value.target->area != FocusArea::Overlay))
                    return {};
                return setField(state.focus, value.target);
            }
            else if constexpr (std::is_same_v<Action, EditPreset>)
            {
                return { false, value.edit };
            }
            else if constexpr (std::is_same_v<Action, EditConnection>)
            {
                return { false, value.edit };
            }
            else if constexpr (std::is_same_v<Action, RouteCurveFileAction>)
            {
                return { false, value };
            }
            else if constexpr (std::is_same_v<Action, ExpressionCurveFileAction>
                               || std::is_same_v<Action, MultiModFileAction>)
            {
                return { false, value };
            }
            else if constexpr (std::is_same_v<Action, MoveMacro>)
            {
                return { false, value.macro };
            }
            else
            {
                static_assert(std::is_same_v<Action, PlayNote>);
                return { false, value.note };
            }
        },
        action);
}

std::vector<juce::String> activeDestinations(const EditorPanelState& state,
                                             const std::vector<ModulationLink>& connections)
{
    std::vector<juce::String> result;
    if (!state.activeSource)
        return result;
    for (const auto& link : connections)
    {
        if (link.source == *state.activeSource)
            result.push_back(link.destination);
    }
    return result;
}

juce::String helpControl(const EditorPanelState& state)
{
    if (state.pointed.isNotEmpty())
        return state.pointed;
    if (state.focus && state.focus->area != FocusArea::Overlay)
        return state.focus->id;
    return {};
}

bool applyConnectionEdit(std::vector<ModulationLink>& connections, const ConnectionEdit& edit)
{
    const auto found = std::find_if(connections.begin(), connections.end(), [&edit](const ModulationLink& link)
    {
        return link.source == edit.link.source && link.destination == edit.link.destination;
    });

    if (edit.change == ConnectionChange::Delete)
    {
        if (found == connections.end())
            return false;
        connections.erase(found);
        return true;
    }

    if (found == connections.end())
    {
        connections.push_back(edit.link);
        return true;
    }
    if (found->amount == edit.link.amount)
        return false;
    found->amount = edit.link.amount;
    return true;
}

std::optional<FocusTarget> focusTargetOf(const AppShell& shell, const juce::Component* focused)
{
    if (focused == nullptr || !shell.isParentOf(focused))
        return {};

    const auto within = [focused](const juce::Component* parent)
    {
        return parent != nullptr && (parent == focused || parent->isParentOf(focused));
    };
    auto area = FocusArea::TopBar;
    if (within(shell.modal()))
        area = FocusArea::Overlay;
    else if (within(shell.page()))
        area = FocusArea::Page;
    else if (within(shell.workspace()))
        area = FocusArea::Workspace;

    const auto id = focused->getComponentID();
    return FocusTarget { area, id.isNotEmpty() ? id : focused->getTitle() };
}
} // namespace solstice::ui