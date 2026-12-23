#include "panels/YouTubeSignInPage.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
YouTubeSignInPage::YouTubeSignInPage()
{
    setTitle(titleText);
    status_.setText(startText);
    status_.setMaximumLines(2);
    addAndMakeVisible(status_);
    cancel_.setTitle("Cancel the YouTube sign-in");
    cancel_.onClick = [this]
    {
        if (onCancel)
            onCancel();
    };
    addAndMakeVisible(cancel_);
}

YouTubeSignInPage::~YouTubeSignInPage()
{
    setBrowser(nullptr);
}

void YouTubeSignInPage::setStatus(juce::String status)
{
    status_.setText(std::move(status));
}

void YouTubeSignInPage::setBrowser(juce::Component* browser)
{
    if (browser_ == browser)
        return;
    if (browser_ != nullptr)
        removeChildComponent(browser_);
    browser_ = browser;
    if (browser_ != nullptr)
        addAndMakeVisible(browser_);
    resized();
}

void YouTubeSignInPage::resized()
{
    auto area = getLocalBounds().reduced(tokens::space::xl, 0);
    area.removeFromTop(tokens::space::lg);
    auto header = area.removeFromTop(tokens::type::pageTitle.lineHeight);
    const auto cancelWidth = cancel_.preferredWidth(tokens::space::lg);
    cancel_.setBounds(header.removeFromRight(cancelWidth).withSizeKeepingCentre(cancelWidth, cancel_.preferredHeight()));
    title_ = header;
    area.removeFromTop(tokens::space::xs);
    status_.setBounds(area.removeFromTop(tokens::type::detail.lineHeight * 2));
    area.removeFromTop(tokens::space::md);
    area.removeFromBottom(tokens::space::lg);
    if (browser_ != nullptr)
        browser_->setBounds(area);
}

void YouTubeSignInPage::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));
    drawText(graphics, titleText, title_, tokens::type::pageTitle);
}
} // namespace solstice::ui
