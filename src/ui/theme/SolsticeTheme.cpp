#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
bool hasDesignFace()
{
    static const auto installed = juce::Font::findAllTypefaceNames().contains("Red Hat Display");
    return installed;
}

juce::String styleFor(int weight, bool designFace)
{
    if (weight >= 700)
        return "Bold";

    if (designFace)
        return weight >= 600 ? "SemiBold" : weight >= 500 ? "Medium" : "Regular";

    // Segoe UI has no Medium face. Semibold is the nearest match for 500.
    return weight >= 500 ? "Semibold" : "Regular";
}

bool isSecondary(const juce::Button& button)
{
    return button.getProperties()["solstice.variant"].toString() == "secondary";
}
} // namespace

juce::Colour colour(std::uint32_t argb)
{
    return juce::Colour { argb };
}

juce::Font font(const tokens::TypeRole& role)
{
    const auto designFace = hasDesignFace();
    juce::Font result { juce::FontOptions {}
                            .withName(designFace ? "Red Hat Display" : "Segoe UI")
                            .withStyle(styleFor(role.weight, designFace))
                            .withPointHeight(role.size) };
    // JUCE tracking is a fraction of the font height. The token is a fraction of the em size.
    return result.withExtraKerningFactor(role.tracking * role.size / result.getHeight());
}

float textWidth(const juce::String& text, const tokens::TypeRole& role)
{
    return juce::GlyphArrangement::getStringWidth(font(role), text);
}

void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Justification justification)
{
    drawText(graphics, text, area, role, colour(role.colour), justification);
}

void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Colour textColour,
              juce::Justification justification)
{
    graphics.setFont(font(role));
    graphics.setColour(textColour);
    graphics.drawText(text, area, justification, true);
}

void drawTileFrame(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::window));
    graphics.fillRoundedRectangle(frame, tokens::size::tileRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::tileRadius, tokens::size::hairline);
}

void drawInsetFrame(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::controlWell));
    graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);
}

void drawStatusDot(juce::Graphics& graphics, juce::Point<float> centre, StatusTone tone)
{
    const auto dot = tokens::size::statusDot;
    graphics.setColour(colour(toneColour(tone)));
    graphics.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre(centre));
}

const tokens::TypeRole& buttonRole(const juce::Button& button)
{
    return button.getProperties()["solstice.compact"] ? tokens::type::compactButton : tokens::type::button;
}

SolsticeLookAndFeel::SolsticeLookAndFeel()
{
    setColour(juce::ResizableWindow::backgroundColourId, colour(tokens::colour::window));
    setColour(juce::TextButton::buttonColourId, colour(tokens::colour::raisedControl));
    setColour(juce::TextButton::buttonOnColourId, colour(tokens::colour::activeTrack));
    setColour(juce::TextButton::textColourOffId, colour(tokens::colour::primaryInk));
    setColour(juce::TextButton::textColourOnId, colour(tokens::colour::primaryInk));
}

juce::Font SolsticeLookAndFeel::getTextButtonFont(juce::TextButton& button, int)
{
    return font(buttonRole(button));
}

void SolsticeLookAndFeel::drawButtonBackground(
    juce::Graphics& graphics,
    juce::Button& button,
    const juce::Colour&,
    bool isMouseOver,
    bool isButtonDown)
{
    const auto primary = !isSecondary(button) && button.isEnabled();
    auto fill = colour(primary ? tokens::colour::primaryInk : tokens::colour::raisedControl);

    if (button.isEnabled() && isButtonDown)
        fill = colour(primary ? tokens::colour::secondaryInk : tokens::colour::selected);
    else if (button.isEnabled() && isMouseOver)
        fill = primary ? fill.withMultipliedBrightness(0.92f) : colour(tokens::colour::selected);

    graphics.setColour(fill);
    graphics.fillRoundedRectangle(button.getLocalBounds().toFloat(), tokens::size::controlRadius);
}

void SolsticeLookAndFeel::drawButtonText(
    juce::Graphics& graphics,
    juce::TextButton& button,
    bool,
    bool)
{
    const auto primary = !isSecondary(button) && button.isEnabled();
    const auto ink = !button.isEnabled() ? tokens::colour::disabledInk
                     : primary           ? tokens::colour::chrome
                                         : tokens::colour::primaryInk;
    drawText(graphics,
             button.getButtonText(),
             button.getLocalBounds(),
             buttonRole(button),
             colour(ink),
             juce::Justification::centred);
}
} // namespace solstice::ui
