#include "shell/AppShell.h"

namespace solstice::ui
{
AppShell::AppShell()
{
    setLookAndFeel(&lookAndFeel_);
    setTitle("Solstice");
    setOpaque(true);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

AppShell::~AppShell()
{
    juce::Desktop::getInstance().removeFocusChangeListener(this);

    if (page_ != nullptr)
        removeChildComponent(page_.getComponent());

    setLookAndFeel(nullptr);
}

void AppShell::setPage(juce::Component* page, juce::String pageName)
{
    if (page_ != nullptr && page_.getComponent() != page)
        removeChildComponent(page_.getComponent());

    page_ = page;
    pageName_ = std::move(pageName);
    setDescription(pageName_);

    if (page != nullptr)
        addAndMakeVisible(page);

    resized();
    repaint();
}

juce::Rectangle<int> AppShell::pageBounds() const
{
    return getLocalBounds().withTrimmedTop(tokens::size::topBarHeight);
}

void AppShell::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    const auto topBar = getLocalBounds().removeFromTop(tokens::size::topBarHeight);
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(topBar);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(topBar.withTop(topBar.getBottom() - static_cast<int>(tokens::size::hairline)));

    const auto text = topBar.reduced(tokens::space::lg, 0);
    drawText(graphics, "SOLSTICE", text, tokens::type::wordmark);
    drawText(graphics, pageName_, text, tokens::type::pageName, juce::Justification::centredRight);
}

void AppShell::paintOverChildren(juce::Graphics& graphics)
{
    // The shell draws one focus ring so every nested control uses the same token.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused == nullptr || !isParentOf(focused) || !focused->isShowing())
        return;

    const auto ring = getLocalArea(focused, focused->getLocalBounds())
                          .toFloat()
                          .expanded(tokens::size::focusRingOffset + tokens::size::focusRingWidth * 0.5f);
    graphics.setColour(colour(tokens::colour::focus));
    graphics.drawRoundedRectangle(ring,
                                  tokens::size::controlRadius + tokens::size::focusRingOffset,
                                  tokens::size::focusRingWidth);
}

void AppShell::resized()
{
    // Pages receive space below the top bar and never draw window chrome.
    if (page_ != nullptr)
        page_->setBounds(pageBounds());
}

void AppShell::globalFocusChanged(juce::Component*)
{
    repaint();
}
} // namespace solstice::ui
