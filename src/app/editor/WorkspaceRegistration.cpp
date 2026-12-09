#include "editor/EditorRegistration.h"

namespace solstice::app::editor
{
// The lower workspace sends each tab, source, curve, and expansion click to the shared editor state. Preset edits,
// MOD MATRIX route edits, and Keytracking point edits go to PresetWiring. Main.cpp keeps the live macro and piano
// callbacks of the workspace.
void registerWorkspace(EditorParts& parts)
{
    parts.workspace.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.workspace.setActionCallback([&parts](const ui::SynthPageAction& action) { runSynthEdit(parts, action); });
    parts.modelUpdates.push_back([&parts] { parts.workspace.setPanelState(parts.panel); });
    parts.workspace.setPanelState(parts.panel);
}
} // namespace solstice::app::editor
