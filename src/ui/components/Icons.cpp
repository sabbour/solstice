#include "components/Icons.h"

#include "theme/Tokens.h"

#include <SolsticeIcons.h>

#include <array>
#include <memory>

namespace solstice::ui
{
namespace
{
struct IconData
{
    const char* data;
    int size;
};

IconData iconData(Icon icon)
{
    switch (icon)
    {
        case Icon::Add:
            return { SolsticeIcons::add_svg, SolsticeIcons::add_svgSize };
        case Icon::Remove:
            return { SolsticeIcons::remove_svg, SolsticeIcons::remove_svgSize };
        case Icon::Duplicate:
            return { SolsticeIcons::duplicate_svg, SolsticeIcons::duplicate_svgSize };
        case Icon::Import:
            return { SolsticeIcons::import_svg, SolsticeIcons::import_svgSize };
        case Icon::Folder:
            return { SolsticeIcons::folder_svg, SolsticeIcons::folder_svgSize };
        case Icon::Search:
            return { SolsticeIcons::search_svg, SolsticeIcons::search_svgSize };
        case Icon::Clear:
            return { SolsticeIcons::clear_svg, SolsticeIcons::clear_svgSize };
        case Icon::Close:
            return { SolsticeIcons::close_svg, SolsticeIcons::close_svgSize };
        case Icon::Menu:
            return { SolsticeIcons::menu_svg, SolsticeIcons::menu_svgSize };
        case Icon::Check:
            return { SolsticeIcons::check_svg, SolsticeIcons::check_svgSize };
        case Icon::Warning:
            return { SolsticeIcons::warning_svg, SolsticeIcons::warning_svgSize };
        case Icon::Error:
            return { SolsticeIcons::error_svg, SolsticeIcons::error_svgSize };
        case Icon::Information:
            return { SolsticeIcons::info_svg, SolsticeIcons::info_svgSize };
        case Icon::Chevron:
            return { SolsticeIcons::chevron_svg, SolsticeIcons::chevron_svgSize };
        case Icon::Reset:
            return { SolsticeIcons::reset_svg, SolsticeIcons::reset_svgSize };
        case Icon::Expand:
            return { SolsticeIcons::expand_svg, SolsticeIcons::expand_svgSize };
        case Icon::Collapse:
            return { SolsticeIcons::collapse_svg, SolsticeIcons::collapse_svgSize };
        case Icon::Settings:
            return { SolsticeIcons::settings_svg, SolsticeIcons::settings_svgSize };
        case Icon::Save:
            return { SolsticeIcons::save_svg, SolsticeIcons::save_svgSize };
        case Icon::Faders:
            return { SolsticeIcons::faders_svg, SolsticeIcons::faders_svgSize };
    }

    return { nullptr, 0 };
}

constexpr std::size_t iconCount { static_cast<std::size_t>(Icon::Faders) + 1 };
} // namespace

const juce::Array<Icon>& allIcons()
{
    static const juce::Array<Icon> icons { Icon::Add,     Icon::Remove,      Icon::Duplicate, Icon::Import, Icon::Folder,
                                           Icon::Search,  Icon::Clear,       Icon::Close,     Icon::Menu,   Icon::Check,
                                           Icon::Warning, Icon::Error,       Icon::Information, Icon::Chevron,
                                           Icon::Reset,   Icon::Expand,      Icon::Collapse,  Icon::Settings,
                                           Icon::Save,    Icon::Faders };
    return icons;
}

const juce::Drawable* iconDrawable(Icon icon)
{
    // Each icon parses once. Static storage keeps the drawables until the process exits.
    static std::array<std::unique_ptr<juce::Drawable>, iconCount> cache;
    static std::array<bool, iconCount> loaded {};
    const auto index = static_cast<std::size_t>(icon);

    if (index >= iconCount)
        return nullptr;

    if (!loaded[index])
    {
        loaded[index] = true;
        const auto source = iconData(icon);
        cache[index] = juce::Drawable::createFromImageData(source.data, static_cast<std::size_t>(source.size));
        jassert(cache[index] != nullptr);
    }

    return cache[index].get();
}

void drawIcon(juce::Graphics& graphics, Icon icon, juce::Rectangle<float> area, juce::Colour ink)
{
    const auto* drawable = iconDrawable(icon);

    if (drawable == nullptr)
        return;

    // The cached drawable stays black. A copy takes the token color for this one draw.
    auto copy = drawable->createCopy();
    copy->replaceColour(juce::Colours::black, ink);
    // Fit the SVG viewBox, not the path bounds, so all icons keep the same scale and stroke weight.
    const auto* composite = dynamic_cast<const juce::DrawableComposite*>(drawable);
    const auto viewBox = composite != nullptr ? composite->getContentArea() : drawable->getDrawableBounds();
    copy->draw(graphics, 1.0f, juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(viewBox, area));
}

int iconSize(bool compact)
{
    return compact ? tokens::size::compactIcon : tokens::size::icon;
}
} // namespace solstice::ui
