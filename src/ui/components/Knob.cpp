#include "components/Knob.h"
#include "components/Tooltip.h"

#include <cmath>
#include <utility>

namespace solstice::ui
{
namespace
{
const tokens::TypeRole& labelRole(const ControlModel& model)
{
    return model.compact ? tokens::type::caption : tokens::type::controlLabel;
}
} // namespace

bool Knob::Dial::inRing(juce::Point<float> position) const
{
    if (!owner_.ringAmount_ || !owner_.ring_ || !owner_.control_.acceptsInput())
        return false;
    const auto radius = static_cast<float>(juce::jmin(getWidth(), getHeight())) * 0.5f;
    const auto distance = position.getDistanceFrom(getLocalBounds().toFloat().getCentre());
    return distance >= radius - tokens::size::knobRingBand && distance <= radius + tokens::size::hairline;
}

void Knob::Dial::mouseMove(const juce::MouseEvent& event)
{
    setMouseCursor(inRing(event.position) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    juce::Slider::mouseMove(event);
}

void Knob::Dial::mouseDown(const juce::MouseEvent& event)
{
    held_ = false;
    ringStart_.reset();

    // A right-click asks for the context action. juce::Slider would start a drag with it.
    if (event.mods.isPopupMenu())
    {
        held_ = true;
        owner_.requestContext(ContextSource::Pointer);
        return;
    }

    // EDITOR_UI.md: with an active source, a drag on the outer ring sets the connection amount and keeps the value.
    if (inRing(event.position))
    {
        held_ = true;
        ringStart_ = owner_.ringAmount_;
        return;
    }

    // EDITOR_UI.md: Alt+click resets the value. A drag after the Alt press keeps the default.
    if (event.mods.isAltDown())
    {
        held_ = true;
        owner_.binding_.reset();
        return;
    }

    juce::Slider::mouseDown(event);
}

void Knob::Dial::mouseDrag(const juce::MouseEvent& event)
{
    if (ringStart_ && owner_.ring_)
    {
        const auto amount = juce::jlimit(-100.0, 100.0,
                                         *ringStart_ - event.getDistanceFromDragStartY() * tokens::size::knobRingAmountPerPx);
        owner_.ring_({ owner_.model().id, amount, ControlGesture::Preview });
        return;
    }
    if (!held_)
        juce::Slider::mouseDrag(event);
}

void Knob::Dial::mouseUp(const juce::MouseEvent& event)
{
    if (const auto start = std::exchange(ringStart_, std::nullopt); start && owner_.ring_)
    {
        held_ = false;
        const auto amount = juce::jlimit(-100.0, 100.0,
                                         *start - event.getDistanceFromDragStartY() * tokens::size::knobRingAmountPerPx);
        // A click without travel changes nothing.
        if (amount != *start)
            owner_.ring_({ owner_.model().id, amount, ControlGesture::Commit });
        return;
    }
    if (std::exchange(held_, false))
        return;

    juce::Slider::mouseUp(event);
}

Knob::Knob()
{
    // EDITOR_UI.md: a vertical drag changes the value. A click grabs the knob and keeps the value.
    slider_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    // The drag uses local coordinates, so the same canvas travel covers the full range at each canvas scale.
    slider_.setMouseDragSensitivity(tokens::size::knobDragTravel);
    // Ctrl+drag uses the JUCE velocity mode: the value follows the drag speed, and JUCE hides the pointer.
    // Only Ctrl swaps the mode, because Alt+click is the reset.
    slider_.setVelocityModeParameters(1.0, 1, 0.0, true, juce::ModifierKeys::ctrlModifier);
    // A 270 degree sweep leaves the gap at the bottom, the same as a hardware dial.
    slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    // The knob sets the wheel step itself, so the slider passes each wheel event to the knob.
    slider_.setScrollWheelEnabled(false);
    // AppShell draws a round focus ring around the dial.
    slider_.getProperties().set(property::focusRound, true);
    addAndMakeVisible(slider_);
    setModel({});
}

void Knob::setModel(ControlModel model)
{
    const auto previous = control_.model().modulation;
    control_.setModel(std::move(model));
    binding_.sync();
    applyModel(*this, slider_, control_, control_.valueText(binding_.shownValue(), 3));
    if (slider_.getProperties()[property::capText].toString() != control_.model().capText)
    {
        slider_.getProperties().set(property::capText, control_.model().capText);
        slider_.repaint();
    }
    showModulation();
    if (context_)
        refreshContextHelp();
    if (previous != control_.model().modulation)
        slider_.repaint();
    resized();
}

void Knob::setModulationCurrent(const std::optional<double> offset)
{
    if (!control_.model().modulation || offset == modulationCurrent())
        return;
    auto& sliderProperties = slider_.getProperties();
    if (offset)
        sliderProperties.set(property::modulationCurrent, *offset);
    else
        sliderProperties.remove(property::modulationCurrent);
    slider_.repaint();
}

std::optional<double> Knob::modulationCurrent() const
{
    const auto* value = slider_.getProperties().getVarPointer(property::modulationCurrent);
    return value != nullptr ? std::optional<double>(static_cast<double>(*value)) : std::nullopt;
}

void Knob::showModulation()
{
    auto& sliderProperties = slider_.getProperties();
    const auto& model = control_.model();
    const auto& modulation = model.modulation;
    if (!modulation)
    {
        for (const auto* name : { property::modulationMinimum, property::modulationMaximum,
                                  property::modulationDimension, property::modulationCurrent })
            sliderProperties.remove(name);
        return;
    }

    sliderProperties.set(property::modulationMinimum, modulation->minimum);
    sliderProperties.set(property::modulationMaximum, modulation->maximum);
    sliderProperties.set(property::modulationDimension, static_cast<int>(modulation->dimension));
    if (modulation->current)
        sliderProperties.set(property::modulationCurrent, *modulation->current);
    else
        sliderProperties.remove(property::modulationCurrent);

    const auto endpoint = [&model](const double offset)
    {
        const auto value = juce::jlimit(model.minimum, model.maximum,
                                        model.value + offset * (model.maximum - model.minimum));
        auto text = model.format ? model.format(value) : formatValue(value, 3);
        if (model.unit.isNotEmpty())
            text << " " << model.unit;
        return text;
    };
    auto description = slider_.getDescription();
    if (description.isNotEmpty())
        description << "\n";
    description << "Modulation range: " << endpoint(modulation->minimum) << " to "
                << endpoint(modulation->maximum) << ".";
    slider_.setDescription(description);
    if (!model.enabled)
        setDescription(description);
}

void Knob::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

void Knob::setContextCallback(ControlContextCallback callback)
{
    context_ = std::move(callback);
    refreshContextHelp();
}

void Knob::refreshContextHelp()
{
    const auto help = helpModel();
    const auto text = help ? tooltipText(*help)
                           : tooltipText(model(), control_.exactValueText(binding_.shownValue(), 3));
    setTooltip(text);
    slider_.setTooltip(text);
}

void Knob::setRing(std::optional<double> amount, KnobRingCallback callback)
{
    ringAmount_ = amount;
    ring_ = std::move(callback);
}

void Knob::requestContext(ContextSource source)
{
    if (context_ && control_.acceptsInput() && !control_.gestureActive())
        context_({ model().id, source });
}

int Knob::diameter() const
{
    return model().compact ? tokens::size::compactKnobDiameter : tokens::size::knobDiameter;
}

int Knob::preferredHeight() const
{
    return diameter() + tokens::space::xs + labelRole(model()).lineHeight + errorLineHeight(model());
}

bool Knob::showsValue() const
{
    return model().valueLine || control_.gestureActive() || slider_.hasKeyboardFocus(false)
        || primitiveState(*this, slider_).hover;
}

void Knob::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, slider_));
    auto area = getLocalBounds().withTrimmedTop(diameter() + tokens::space::xs);
    const auto& role = labelRole(current);
    const auto line = area.removeFromTop(role.lineHeight);

    // The value takes the place of the label while the user points at, drags, or focuses the knob.
    if (showsValue())
        drawValueText(graphics, control_.valueText(binding_.shownValue(), 3), current.unit, line, palette.ink,
                      juce::Justification::centred);
    else
        drawControlLabel(graphics, current, line, role, palette.labelInk, juce::Justification::centred);

    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centred);
}

void Knob::resized()
{
    const auto size = diameter();
    // The slider is only the dial square, so the focus ring circles the dial and not the text.
    slider_.setBounds(getLocalBounds().removeFromTop(size).withSizeKeepingCentre(size, size));
}

void Knob::mouseEnter(const juce::MouseEvent&)
{
    repaint();
}

void Knob::mouseExit(const juce::MouseEvent&)
{
    repaint();
}

void Knob::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner slider. The slider then sends one wheel event to the knob twice:
    // once as a listener call and once as its parent. The knob uses only the parent call.
    if (event.eventComponent != this)
        return;

    const auto amount = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
    const auto direction = (wheel.isReversed ? -amount : amount) > 0.0f ? 1.0 : -1.0;

    // A knob that refuses input gives the wheel to the page, so the page can scroll.
    if (!control_.acceptsInput() || amount == 0.0f)
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    // During a drag the mouse sets the value.
    if (control_.gestureActive())
        return;

    // Equator2 uses the same notch with Shift or Ctrl.
    control_.step(direction * wheelStep(model()));
    binding_.sync();
}

bool Knob::keyPressed(const juce::KeyPress& key)
{
    // Shift+F10 is the Windows keyboard equivalent of a right-click.
    if (key == juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
    {
        requestContext(ContextSource::Keyboard);
        return context_ != nullptr;
    }

    return binding_.handleKey(key);
}

void Knob::focusOfChildComponentChanged(FocusChangeType)
{
    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> Knob::createAccessibilityHandler()
{
    return makePrimitiveAccessibility(*this, control_, [this] { return control_.exactValueText(binding_.shownValue(), 3); });
}

std::optional<HelpModel> Knob::helpModel() const
{
    auto help = control_.help(control_.exactValueText(binding_.shownValue(), 3));
    if (context_ && control_.acceptsInput())
    {
        if (!help)
        {
            help.emplace();
            help->id = model().id;
            help->title = model().label;
            help->value = control_.exactValueText(binding_.shownValue(), 3);
        }
        help->summary = juce::String(model().modulation ? "Modulation connected. " : "")
            + "Right-click or press Shift+F10 to edit modulation. " + help->summary;
    }
    return help;
}
} // namespace solstice::ui
