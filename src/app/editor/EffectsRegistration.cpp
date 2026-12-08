#include "editor/EditorRegistration.h"

namespace solstice::app::editor
{
// Slice F connects the EFFECTS page to the shared editor state. A click on a slot card sends SelectEffectSlot. The
// shared state applies it, and the model update shows the selected slot. Main.cpp keeps the edit callback and the
// model of the page.
void registerEffects(EditorParts& parts)
{
    parts.effects.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.modelUpdates.push_back([&parts] { parts.effects.setPanelState(parts.panel); });
    parts.effects.setPanelState(parts.panel);
}
} // namespace solstice::app::editor