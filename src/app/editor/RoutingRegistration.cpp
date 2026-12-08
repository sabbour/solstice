#include "editor/EditorRegistration.h"

namespace solstice::app::editor
{
// The ROUTING page shows the same values, the same source content, and the same selected source as SYNTH. A content
// choice in a ROUTING header goes to SYNTH, which owns the choice. The main window sends the page edits through the
// control callback that it sets.
void registerRouting(EditorParts& parts)
{
    parts.routing.setContentLookup([&parts](int source) { return parts.synth.contentIndex(source); });
    parts.routing.setContentCallback([&parts](const ui::ContentEvent& event)
    {
        parts.synth.chooseContent(event.source, event.content);
    });
    parts.modelUpdates.push_back([&parts]
    {
        parts.routing.setModel({ parts.state.values, true, parts.state.synth });
        parts.routing.setSelectedSource(parts.panel.source);
    });
}
} // namespace solstice::app::editor
