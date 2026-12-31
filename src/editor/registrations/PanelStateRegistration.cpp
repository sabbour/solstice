#include "registrations/EditorRegistration.h"

#include <memory>
#include <type_traits>
#include <variant>

namespace solstice::editor
{
namespace
{
void runModelUpdates(const EditorParts& parts)
{
    for (const auto& update : parts.modelUpdates)
        update();
}

// The main window changes the page and closes modals without an action. The state follows what the shell shows.
void followShell(EditorParts& parts)
{
    if (parts.panel.page != parts.shell.selectedTab())
        static_cast<void>(ui::applyPanelAction(parts.panel, ui::SelectPage { parts.shell.selectedTab() }));
    // GLOBAL and the modulation pop-up are shell modals. A closed modal closes its overlay.
    if ((parts.panel.overlay == ui::EditorOverlay::Global || parts.panel.overlay == ui::EditorOverlay::Modulation)
        && parts.shell.modal() == nullptr)
        static_cast<void>(ui::applyPanelAction(parts.panel, ui::CloseOverlay {}));
}

void showOverlay(EditorParts& parts, ui::EditorOverlay before)
{
    const auto after = parts.panel.overlay;
    if (after == before)
        return;
    if (after == ui::EditorOverlay::Global)
        parts.shell.showModal(&parts.global, &parts.shell.globalButton());
    else if (before == ui::EditorOverlay::Global)
        parts.shell.closeModal();
}

// Sends the control that gets the keyboard focus to the shared state. JUCE calls it after the focus change.
class FocusFollower final : private juce::FocusChangeListener
{
public:
    explicit FocusFollower(EditorParts& parts) : parts_(parts)
    {
        juce::Desktop::getInstance().addFocusChangeListener(this);
    }

    ~FocusFollower() override
    {
        juce::Desktop::getInstance().removeFocusChangeListener(this);
    }

    FocusFollower(const FocusFollower&) = delete;
    FocusFollower& operator=(const FocusFollower&) = delete;

private:
    void globalFocusChanged(juce::Component* focused) override
    {
        if (parts_.panelAction)
            parts_.panelAction(ui::FocusControl { ui::focusTargetOf(parts_.shell, focused) });
    }

    EditorParts& parts_;
};

// Returns true if the request refreshed every view.
bool runRequest(EditorParts& parts, const ui::EditorRequest& request)
{
    return std::visit(
        [&parts](const auto& value)
        {
            using Request = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Request, ui::SynthPageAction>)
            {
                const auto before = parts.session.revision();
                runSynthEdit(parts, value);
                // runSynthEdit refreshes after a change or an error. A wait for confirm refreshes too.
                return parts.session.revision() != before;
            }
            else if constexpr (std::is_same_v<Request, ui::RouteCurveFileAction>)
            {
                if (parts.routeCurveFile)
                    parts.routeCurveFile(value);
                return false;
            }
            else if constexpr (std::is_same_v<Request, ui::ExpressionCurveFileAction>)
            {
                if (parts.expressionCurveFile)
                    parts.expressionCurveFile(value);
                return false;
            }
            else if constexpr (std::is_same_v<Request, ui::MultiModFileAction>)
            {
                if (parts.multiModFile)
                    parts.multiModFile(value);
                return false;
            }
            else if constexpr (std::is_same_v<Request, ui::MacroAction>)
            {
                // A live macro changes no preset byte. The workspace shows the new live value.
                const auto result = parts.wiring.macro(value);
                if (!result.ok() && parts.showMessage)
                    parts.showMessage(result.error);
                parts.workspace.setLiveMacros(parts.engine.liveMacros());
                return false;
            }
            else if constexpr (std::is_same_v<Request, ui::PianoGestureAction>)
            {
                static_cast<void>(parts.engine.pianoGesture(value));
                return false;
            }
            else if constexpr (std::is_same_v<Request, ui::ConnectionEdit>)
            {
                // A ring drag sets or adds a connection. A delete removes the connection with the same pair.
                const auto source = routeSourceText(value.link.source);
                const auto destination = routeDestinationText(value.link.destination.toStdString());
                if (!source || !destination)
                {
                    if (parts.showMessage)
                        parts.showMessage("The preset cannot route this source to this setting.");
                    return false;
                }
                PresetWiringResult result;
                if (value.change == ui::ConnectionChange::Delete)
                {
                    const auto index = parts.wiring.findConnection(*source, *destination);
                    if (!index)
                        return false;
                    result = parts.wiring.removeConnection(*index, parts.wiring.documentGeneration());
                }
                else
                {
                    const auto scale = preset::routeDestinationField(*destination)
                                           .value_or(preset::RouteDestinationField {})
                                           .amountScale;
                    result = parts.wiring.setConnection(*source, *destination,
                                                        juce::jlimit(-100.0, 100.0, value.link.amount) / 100.0 / scale);
                }
                const auto refresh = result.changed || !result.ok();
                finishEdit(parts, result);
                return refresh;
            }
            else
            {
                return false;
            }
        },
        request);
}
} // namespace

void registerPanelState(EditorParts& parts)
{
    // panelAction owns the focus follower, so the follower stops when the main window deletes the parts.
    auto follower = std::make_shared<FocusFollower>(parts);
    parts.panelAction = [&parts, follower](const ui::EditorPanelAction& action)
    {
        followShell(parts);
        const auto overlay = parts.panel.overlay;
        const auto result = ui::applyPanelAction(parts.panel, action);
        showOverlay(parts, overlay);
        const auto refreshed = runRequest(parts, result.request);
        if (result.stateChanged && !refreshed)
            runModelUpdates(parts);
    };

    parts.shell.setGlobalCallback([&parts] { parts.panelAction(ui::ToggleGlobal {}); });
    parts.global.setCloseCallback([&parts] { parts.panelAction(ui::CloseOverlay {}); });
}
} // namespace solstice::editor
