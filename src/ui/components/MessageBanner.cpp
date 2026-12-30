#include "components/MessageBanner.h"

#include "components/StatusBadge.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
constexpr int trailingHeight { tokens::size::compactControlHeight };
} // namespace

MessageBanner::MessageBanner() = default;

void MessageBanner::setMessage(juce::String text, StatusTone tone)
{
    text_ = std::move(text);
    tone_ = tone;
    setTitle(text_);
    repaint();
}

void MessageBanner::setTrailing(juce::Component* trailing, int width)
{
    // The SafePointer drops a stale control without changing banner ownership.
    if (trailing_ != nullptr && trailing_.getComponent() != trailing)
        removeChildComponent(trailing_.getComponent());

    trailing_ = trailing;
    trailingWidth_ = trailing == nullptr ? 0 : width;

    if (trailing != nullptr)
        addAndMakeVisible(trailing);

    resized();
    repaint();
}

int MessageBanner::preferredHeight()
{
    return tokens::size::controlHeight + tokens::space::sm;
}

juce::TextLayout MessageBanner::wrappedText(int width) const
{
    juce::AttributedString text;
    text.setJustification(juce::Justification::centredLeft);
    text.append(text_, font(tokens::type::detail), colour(tokens::colour::primaryInk));
    juce::TextLayout layout;
    layout.createLayout(text, static_cast<float>(juce::jmax(1, width)));
    return layout;
}

int MessageBanner::wrappedHeight(int width) const
{
    width -= tokens::space::rowPaddingX * 2 + StatusBadge::textOffset();
    if (trailingWidth_ > 0)
        width -= trailingWidth_ + tokens::space::md;
    return juce::jmax(preferredHeight(), wrappedText(width).getNumLines() * tokens::type::detail.lineHeight
                                           + tokens::space::sm * 2);
}

void MessageBanner::paint(juce::Graphics& graphics)
{
    drawInsetFrame(graphics, getLocalBounds().toFloat());
    auto content = getLocalBounds().reduced(tokens::space::rowPaddingX, 0);
    drawStatusDot(graphics,
                  { static_cast<float>(content.getX()) + tokens::size::statusDot * 0.5f,
                    static_cast<float>(content.getCentreY()) },
                  tone_);
    content.removeFromLeft(StatusBadge::textOffset());

    if (trailingWidth_ > 0)
        content.removeFromRight(trailingWidth_ + tokens::space::md);

    if (getHeight() > preferredHeight())
        wrappedText(content.getWidth()).draw(graphics, content.toFloat());
    else
        drawText(graphics, text_, content, tokens::type::detail, colour(tokens::colour::primaryInk));
}

void MessageBanner::resized()
{
    if (trailing_ == nullptr)
        return;

    // Keep the trailing control on the banner centre line.
    trailing_->setBounds(getLocalBounds()
                             .reduced(tokens::space::sm, 0)
                             .removeFromRight(trailingWidth_)
                             .withSizeKeepingCentre(trailingWidth_, trailingHeight));
}

std::unique_ptr<juce::AccessibilityHandler> MessageBanner::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}
} // namespace solstice::ui
