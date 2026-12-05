#include "GallerySection.h"

namespace solstice::gallery
{
const std::vector<SectionEntry>& gallerySections()
{
    // Each slice adds one line here for its section.
    static const std::vector<SectionEntry> sections {
        { "values", &makeValueSection },
    };
    return sections;
}
} // namespace solstice::gallery
