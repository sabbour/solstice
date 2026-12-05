#include "panels/GlobalPanel.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
int cardWidth(int panelWidth)
{
    return juce::jmin(tokens::size::modalMaxWidth, panelWidth - tokens::space::pageMinMargin * 2);
}

// The card starts under the top bar, so the selected tab stays visible through the scrim.
constexpr int cardTop()
{
    return tokens::size::topBarHeight + tokens::space::gutter;
}
} // namespace

GlobalPanel::GlobalPanel()
{
    setTitle("Global preset settings");
    // The panel is a focus container, so Tab and Shift+Tab stay in the modal card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    IconButtonModel close;
    close.id = "global.close";
    close.label = "Close";
    close.icon = Icon::Close;
    close.framed = false;
    close.compact = true;
    close_.setModel(close);
    close_.setEventCallback([this](const ItemEvent&) { requestClose(); });

    settings_.setActionCallback([this](const SchemaPanelAction& action)
    {
        if (action.kind == SchemaPanelAction::Kind::ShowAdvanced)
            resized();
        else if (action.kind == SchemaPanelAction::Kind::Control && controlCallback_)
            controlCallback_(action.control);
    });

    viewport_.setViewedComponent(&settings_, false);
    viewport_.setScrollBarsShown(true, false);
    // The viewport is not a Tab stop. AppShell scrolls it to the focused control.
    viewport_.setWantsKeyboardFocus(false);
    card_.addAndMakeVisible(close_);
    card_.addAndMakeVisible(viewport_);
    addAndMakeVisible(card_);
}

GlobalPanel::~GlobalPanel() = default;

void GlobalPanel::setModel(GlobalSettingsModel model)
{
    settings_.setModel(std::move(model));
}

void GlobalPanel::setControlCallback(ControlEventCallback callback)
{
    controlCallback_ = std::move(callback);
}

void GlobalPanel::setCloseCallback(std::function<void()> callback)
{
    closeCallback_ = std::move(callback);
}

void GlobalPanel::requestClose()
{
    if (closeCallback_)
        closeCallback_();
}

juce::Rectangle<int> GlobalPanel::cardBounds() const
{
    const auto width = cardWidth(getWidth());
    // A short window gives the card less height. The viewport in the card then scrolls the settings.
    const auto height = juce::jmin(cardHeightForWidth(width), getHeight() - cardTop() - tokens::space::gutter);
    return { (getWidth() - width) / 2, cardTop(), width, juce::jmax(0, height) };
}

int GlobalPanel::naturalHeight(int width) const
{
    return cardTop() + cardHeightForWidth(cardWidth(width)) + tokens::space::gutter;
}

int GlobalPanel::cardHeightForWidth(int width) const
{
    return SectionTile::heightForContent(settings_.heightForWidth(width - tokens::space::tilePaddingX * 2));
}

void GlobalPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
}

void GlobalPanel::resized()
{
    card_.setBounds(cardBounds());

    // The Close button sits at the right end of the card title row.
    const auto size = close_.preferredSize();
    const auto titleCentre = tokens::space::tilePaddingY + tokens::type::sectionTitle.lineHeight / 2;
    close_.setBounds(card_.getWidth() - tokens::space::tilePaddingX - size + tokens::space::xs, titleCentre - size / 2,
                     size, size);

    const auto content = card_.contentBounds();
    viewport_.setBounds(content);

    // A vertical scroll bar takes width from the settings. They then lay out again at the smaller width.
    auto width = content.getWidth();
    auto height = settings_.heightForWidth(width);
    if (height > content.getHeight())
    {
        width -= viewport_.getScrollBarThickness();
        height = settings_.heightForWidth(width);
    }
    settings_.setSize(width, height);
}

bool GlobalPanel::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control in the card comes here, because a control without a drag does not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        requestClose();
        return true;
    }

    return false;
}
} // namespace solstice::ui
