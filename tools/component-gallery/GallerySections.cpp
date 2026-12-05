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
    };
    return sections;
}
} // namespace solstice::gallery
