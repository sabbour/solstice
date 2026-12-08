#include "editor/EditorRegistration.h"

namespace solstice::app::editor
{
// Slice G connects the lower workspace to the shared editor state. The workspace sends each tab, source, curve, and
// expansion click as a typed action. The shared state applies it, and the model update shows the new selections.
// Main.cpp keeps the edit, live macro, and piano callbacks of the workspace.
void registerWorkspace(EditorParts& parts)
{
    parts.workspace.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.modelUpdates.push_back([&parts] { parts.workspace.setPanelState(parts.panel); });
    parts.workspace.setPanelState(parts.panel);
}
} // namespace solstice::app::editor
