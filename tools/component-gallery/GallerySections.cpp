#include "GallerySection.h"
#include "editor/GalleryRegistration.h"

namespace solstice::gallery
{
const std::vector<SectionEntry>& gallerySections()
{
    static const auto sections = []
    {
        std::vector<SectionEntry> result {
            { "values", &makeValueSection },
            { "graphs", &makeGraphSection },
            { "performance", &makePerformanceSection },
            { "workflow", &makeWorkflowSection },
            { "routing", &makeRoutingSection },
            { "source", &makeSourceSection },
            { "install", &makeInstallSection },
            { "modulation", &makeModulationSection },
            { "shell", &makeShellSection },
            { "editing", &makeEditingSection },
            { "install-cover-crop", &makeCoverCropSection },
        };

        // Each Equator2 replica slice adds its sections in its own file under editor/, in this fixed order.
        editor::addPanelStateSections(result);
        editor::addTopBarSections(result);
        editor::addSynthSections(result);
        editor::addRoutingSections(result);
        editor::addEffectsSections(result);
        editor::addWorkspaceSections(result);
        editor::addGlobalSections(result);
        editor::addModulationPopupSections(result);
        editor::addGesturesSections(result);
        editor::addUnsavedSections(result);
        editor::addPresetBrowserSections(result);
        editor::addSaveAsSections(result);
        editor::addHelpSections(result);
        return result;
    }();
    return sections;
}
} // namespace solstice::gallery