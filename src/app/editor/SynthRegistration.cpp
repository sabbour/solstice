#include "editor/EditorRegistration.h"

namespace solstice::app::editor
{
// The SYNTH page sends source clicks to the shared state. After each change it shows the selected source, or the
// analyzer when no source is selected. The page sends its preset edits through the callback that the main window sets.
void registerSynth(EditorParts& parts)
{
    parts.synth.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.modelUpdates.push_back([&parts] { parts.synth.setSelectedSource(parts.panel.source); });
}
} // namespace solstice::app::editor
