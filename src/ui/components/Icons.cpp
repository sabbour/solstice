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
        case Icon::ChevronLeft:
            return { SolsticeIcons::chevronleft_svg, SolsticeIcons::chevronleft_svgSize };
        case Icon::Synth:
            return { SolsticeIcons::synth_svg, SolsticeIcons::synth_svgSize };
        case Icon::Routing:
            return { SolsticeIcons::routing_svg, SolsticeIcons::routing_svgSize };
        case Icon::Effects:
            return { SolsticeIcons::effects_svg, SolsticeIcons::effects_svgSize };
        case Icon::Undo:
            return { SolsticeIcons::undo_svg, SolsticeIcons::undo_svgSize };
        case Icon::Redo:
            return { SolsticeIcons::redo_svg, SolsticeIcons::redo_svgSize };
        case Icon::Analyzer:
            return { SolsticeIcons::analyzer_svg, SolsticeIcons::analyzer_svgSize };
        case Icon::MidiReset:
            return { SolsticeIcons::midireset_svg, SolsticeIcons::midireset_svgSize };
        case Icon::Keys:
            return { SolsticeIcons::keys_svg, SolsticeIcons::keys_svgSize };
        case Icon::StandardKeys:
            return { SolsticeIcons::keysstandard_svg, SolsticeIcons::keysstandard_svgSize };
        case Icon::Book:
            return { SolsticeIcons::book_svg, SolsticeIcons::book_svgSize };
        case Icon::External:
            return { SolsticeIcons::external_svg, SolsticeIcons::external_svgSize };
        case Icon::File:
            return { SolsticeIcons::file_svg, SolsticeIcons::file_svgSize };
        case Icon::EffectBitcrusher:
            return { SolsticeIcons::effectbitcrusher_svg, SolsticeIcons::effectbitcrusher_svgSize };
        case Icon::EffectDistortion:
            return { SolsticeIcons::effectdistortion_svg, SolsticeIcons::effectdistortion_svgSize };
        case Icon::EffectEq:
            return { SolsticeIcons::effecteq_svg, SolsticeIcons::effecteq_svgSize };
        case Icon::EffectChorus:
            return { SolsticeIcons::effectchorus_svg, SolsticeIcons::effectchorus_svgSize };
        case Icon::EffectDelay:
            return { SolsticeIcons::effectdelay_svg, SolsticeIcons::effectdelay_svgSize };
        case Icon::EffectModelDelay:
            return { SolsticeIcons::effectmodeldelay_svg, SolsticeIcons::effectmodeldelay_svgSize };
        case Icon::EffectGrainDelay:
            return { SolsticeIcons::effectgraindelay_svg, SolsticeIcons::effectgraindelay_svgSize };
        case Icon::EffectRoomReverb:
            return { SolsticeIcons::effectroomreverb_svg, SolsticeIcons::effectroomreverb_svgSize };
        case Icon::EffectBigReverb:
            return { SolsticeIcons::effectbigreverb_svg, SolsticeIcons::effectbigreverb_svgSize };
        case Icon::EffectFilter:
            return { SolsticeIcons::effectfilter_svg, SolsticeIcons::effectfilter_svgSize };
        case Icon::EffectCompressor:
            return { SolsticeIcons::effectcompressor_svg, SolsticeIcons::effectcompressor_svgSize };
        case Icon::EffectModelDistortion:
            return { SolsticeIcons::effectmodeldistortion_svg, SolsticeIcons::effectmodeldistortion_svgSize };
        case Icon::EffectFlanger:
            return { SolsticeIcons::effectflanger_svg, SolsticeIcons::effectflanger_svgSize };
        case Icon::EffectPhaser:
            return { SolsticeIcons::effectphaser_svg, SolsticeIcons::effectphaser_svgSize };
        case Icon::EffectNoiseGate:
            return { SolsticeIcons::effectnoisegate_svg, SolsticeIcons::effectnoisegate_svgSize };
        case Icon::EffectUtility:
            return { SolsticeIcons::effectutility_svg, SolsticeIcons::effectutility_svgSize };
        case Icon::Seaboard:
            return { SolsticeIcons::seaboard_svg, SolsticeIcons::seaboard_svgSize };
    }

    return { nullptr, 0 };
}

constexpr std::size_t iconCount { static_cast<std::size_t>(Icon::Seaboard) + 1 };

// The mark on the 1024 px app icon grid: the horizon bar, the sun, the path, and the dot.
const juce::Rectangle<float> markArea { 128.0f, 194.0f, 768.0f, 504.0f };
// The app icon tile and the gap around the dot use the window token.
const juce::Colour markTile { tokens::colour::window };

std::unique_ptr<juce::Drawable> parse(const char* data, int size)
{
    auto drawable = juce::Drawable::createFromImageData(data, static_cast<std::size_t>(size));
    jassert(drawable != nullptr);
    return drawable;
}
} // namespace

const juce::Array<Icon>& allIcons()
{
    static const juce::Array<Icon> icons {
        Icon::Add, Icon::Remove, Icon::Duplicate, Icon::Import, Icon::Folder,
        Icon::Search, Icon::Clear, Icon::Close, Icon::Menu, Icon::Check,
        Icon::Warning, Icon::Error, Icon::Information, Icon::Chevron,
        Icon::Reset, Icon::Expand, Icon::Collapse, Icon::Settings, Icon::Save, Icon::Faders,
        Icon::ChevronLeft, Icon::Synth, Icon::Routing, Icon::Effects, Icon::Undo, Icon::Redo,
        Icon::Analyzer, Icon::MidiReset, Icon::Keys, Icon::StandardKeys, Icon::Book, Icon::External, Icon::File,
        Icon::EffectBitcrusher, Icon::EffectDistortion, Icon::EffectEq, Icon::EffectChorus, Icon::EffectDelay, Icon::EffectModelDelay, Icon::EffectGrainDelay, Icon::EffectRoomReverb, Icon::EffectBigReverb, Icon::EffectFilter, Icon::EffectCompressor, Icon::EffectModelDistortion, Icon::EffectFlanger, Icon::EffectPhaser, Icon::EffectNoiseGate, Icon::EffectUtility, Icon::Seaboard };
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
        cache[index] = parse(source.data, source.size);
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

float solsticeMarkWidth(float height)
{
    return height * markArea.getWidth() / markArea.getHeight();
}

void drawSolsticeMark(juce::Graphics& graphics, juce::Rectangle<float> area, juce::Colour surface)
{
    static const auto mark = parse(SolsticeIcons::solsticeappicon_svg, SolsticeIcons::solsticeappicon_svgSize);
    if (mark == nullptr)
        return;

    auto copy = mark->createCopy();
    copy->replaceColour(markTile, surface);
    const auto target = juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(markArea, area);
    // The tile is larger than the mark. The clip keeps the tile color inside the mark area.
    juce::Graphics::ScopedSaveState state(graphics);
    graphics.reduceClipRegion(target.getSmallestIntegerContainer());
    copy->draw(graphics, 1.0f, juce::RectanglePlacement(juce::RectanglePlacement::stretchToFit).getTransformToFit(markArea, target));
}

const juce::Drawable* aboutBanner()
{
    static const auto banner = parse(SolsticeIcons::solsticeaboutbanner_svg, SolsticeIcons::solsticeaboutbanner_svgSize);
    return banner.get();
}

const juce::Drawable* seaboardArt(bool contrast)
{
    if (contrast)
    {
        static const auto lighter = parse(SolsticeIcons::seaboardblockcontrast_svg, SolsticeIcons::seaboardblockcontrast_svgSize);
        return lighter.get();
    }
    static const auto art = parse(SolsticeIcons::seaboardblock_svg, SolsticeIcons::seaboardblock_svgSize);
    return art.get();
}
} // namespace solstice::ui
