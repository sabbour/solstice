#include "GallerySection.h"

namespace solstice::gallery
{
const std::vector<SectionEntry>& gallerySections()
{
    // Each slice adds one line here for its section.
    static const std::vector<SectionEntry> sections {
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
    return sections;
}
} // namespace solstice::gallery
