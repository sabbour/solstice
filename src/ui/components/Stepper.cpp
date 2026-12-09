#include "components/Stepper.h"

namespace solstice::ui
{
namespace
{
int rowHeight(const ControlModel& model)
{
    return model.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

// A model without a value grid steps by whole units, for example a choice index.
double stepSize(const ControlModel& model)
{
    return model.step > 0.0 ? model.step : 1.0;
}

void drawSign(juce::Graphics& graphics, juce::Rectangle<float> area, bool plus, juce::Colour ink)
{
    const auto length = static_cast<float>(tokens::space::md) * 0.5f;
    const auto centre = area.getCentre();
    graphics.setColour(ink);
    graphics.drawLine(centre.x - length, centre.y, centre.x + length, centre.y, tokens::size::indicatorWidth * 0.75f);

    if (plus)
        graphics.drawLine(centre.x, centre.y - length, centre.x, centre.y + length, tokens::size::indicatorWidth * 0.75f);
}
} // namespace

class Stepper::Row final : public juce::Component
{
public:
    explicit Row(Stepper& owner) : owner_(owner)
    {
        // The row takes focus, so the focus ring wraps both buttons and the value.
        setWantsKeyboardFocus(true);

        for (auto* button : { &decrease_, &increase_ })
        {
            // The buttons do not take focus. The arrow keys on the row step the value.
            button->setWantsKeyboardFocus(false);
            button->getProperties().set("solstice.variant", "secondary");
            addAndMakeVisible(*button);
        }

        decrease_.onClick = [this] {
            owner_.stepBy(-stepSize(owner_.model()));
        };
        increase_.onClick = [this] {
            owner_.stepBy(stepSize(owner_.model()));
        };
    }

    void sync()
    {
        const auto& model = owner_.model();
        const auto accepts = owner_.control_.acceptsInput();
        decrease_.setTitle("Decrease " + model.label);
        increase_.setTitle("Increase " + model.label);
        // A read-only value cannot change, so it gets no step buttons.
        decrease_.setVisible(!model.readOnly);
        increase_.setVisible(!model.readOnly);
        // A button is disabled at its end of the range, so the user sees the limit.
        decrease_.setEnabled(accepts && model.value > model.minimum);
        increase_.setEnabled(accepts && model.value < model.maximum);
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        decrease_.setBounds(area.removeFromLeft(getHeight()));
        increase_.setBounds(area.removeFromRight(getHeight()));
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto palette = controlPalette(controlState(*this));
        const auto well = wellBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
        graphics.setColour(palette.field);
        graphics.fillRoundedRectangle(well, tokens::size::controlRadius);
        graphics.setColour(palette.outline);
        graphics.drawRoundedRectangle(well, tokens::size::controlRadius, tokens::size::hairline);
        drawValueText(graphics, owner_.valueText(), owner_.model().unit, wellBounds(), palette.ink,
                      juce::Justification::centred);
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        // The signs are lines, so their stroke width comes from the tokens and not from a font glyph.
        for (auto* button : { &decrease_, &increase_ })
            if (button->isVisible())
                drawSign(graphics, button->getBounds().toFloat(), button == &increase_,
                         colour(button->isEnabled() ? tokens::colour::primaryInk : tokens::colour::disabledInk));
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        // Only the value well resets. A double-click on a button steps two times.
        if (wellBounds().contains(event.getPosition()))
        {
            owner_.control_.reset();
            owner_.sync();
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return makeValueAccessibility(
            *this,
            owner_.control_,
            [this] { return owner_.valueText(); },
            stepSize(owner_.model()));
    }

private:
    juce::Rectangle<int> wellBounds() const
    {
        if (owner_.model().readOnly)
            return getLocalBounds();
        return getLocalBounds().reduced(getHeight() + tokens::space::xs, 0);
    }

    Stepper& owner_;
    juce::TextButton decrease_;
    juce::TextButton increase_;
};

Stepper::Stepper()
    : row_(std::make_unique<Row>(*this))
{
    keys_ = std::make_unique<KeyForwarder>(*row_, *this);
    addAndMakeVisible(*row_);
    setModel({});
}

Stepper::~Stepper()
{
    keys_.reset();
}

void Stepper::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    sync();
    resized();
}

void Stepper::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int Stepper::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + rowHeight(model()) + errorLineHeight(model());
}

juce::String Stepper::valueText() const
{
    return control_.valueText(model().value, 0);
}

void Stepper::stepBy(double delta)
{
    control_.step(delta);
    sync();
}

void Stepper::sync()
{
    applyModel(*this, *row_, control_, valueText());
    row_->sync();
}

void Stepper::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, *row_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);
    area.removeFromTop(tokens::space::xs + rowHeight(current));
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void Stepper::resized()
{
    row_->setBounds(getLocalBounds()
                        .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                        .withHeight(rowHeight(model())));
}

bool Stepper::keyPressed(const juce::KeyPress& key)
{
    if (!control_.handleKey(key, stepSize(model()), stepSize(model())))
        return false;

    sync();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> Stepper::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}

std::optional<HelpModel> Stepper::helpModel() const
{
    return control_.help(valueText());
}
} // namespace solstice::ui
