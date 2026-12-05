#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace solstice::ui
{
/**
 * Finds a sibling of the same type for arrow-key movement in a group, for
 * example tabs or list rows. The group is each visible, enabled sibling of
 * that type in the parent child order.
 *
 * An offset of 1 gives the next item. If wrap is true, the movement wraps at
 * the ends. If wrap is false, it stops at the first or last item. Use a large
 * offset with wrap false for Home and End.
 *
 * The parent owns all items. The returned pointer is valid while the parent
 * keeps the item. Call it on the JUCE message thread. If the component has no
 * parent or is not in the group, it returns nullptr. It cannot fail.
 */
template <typename Item>
Item* groupSibling(juce::Component& component, int offset, bool wrap)
{
    auto* parent = component.getParentComponent();

    if (parent == nullptr)
        return nullptr;

    std::vector<Item*> group;
    auto index = -1;

    for (auto* child : parent->getChildren())
    {
        auto* item = dynamic_cast<Item*>(child);

        if (item == nullptr || (!item->isVisible() || !item->isEnabled()))
            continue;

        if (child == &component)
            index = static_cast<int>(group.size());

        group.push_back(item);
    }

    if (index < 0)
        return nullptr;

    const auto count = static_cast<int>(group.size());
    const auto target = wrap ? ((index + offset) % count + count) % count : juce::jlimit(0, count - 1, index + offset);
    return group[static_cast<std::size_t>(target)];
}
} // namespace solstice::ui
