#include "components/ValueControl.h"

#include "components/Tooltip.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
void setTooltipTree(juce::Component& component, const juce::String& text)
{
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&component))
        client->setTooltip(text);

    for (auto* child : component.getChildren())
        setTooltipTree(*child, text);
}

bool isArrow(int keyCode)
{
    return keyCode == juce::KeyPress::upKey || keyCode == juce::KeyPress::downKey
        || keyCode == juce::KeyPress::leftKey || keyCode == juce::KeyPress::rightKey;
}
} // namespace

void ValueControl::setModel(ControlModel model)
{
    model_ = std::move(model);
}

void ValueControl::setEventCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

bool ValueControl::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly && !model_.busy;
}

double ValueControl::clamp(double value) const noexcept
{
    const auto maximum = juce::jmax(model_.minimum, model_.maximum);
    if (model_.step > 0.0)
        value = model_.minimum + std::round((value - model_.minimum) / model_.step) * model_.step;
    return juce::jlimit(model_.minimum, maximum, value);
}

// A gesture is open from beginGesture until Cancel, Reset, or Commit closes it.
// A closed gesture sends no more events until endGesture.
void ValueControl::beginGesture(double startValue)
{
    if (!acceptsInput())
        return;

    gesture_ = true;
    closed_ = false;
    start_ = startValue;
}

void ValueControl::preview(double value)
{
    // The owner can send a busy or disabled model during a drag. From then on, the drag sends nothing.
    if (gesture_ && !closed_ && acceptsInput())
        send(ControlGesture::Preview, clamp(value));
}

void ValueControl::endGesture(double value)
{
    const auto open = gesture_ && !closed_;
    gesture_ = false;
    closed_ = false;

    // A release without a value change sends no Commit.
    // A model that refuses input also refuses a late Commit from a drag or an edit.
    if (open && acceptsInput() && clamp(value) != start_)
        send(ControlGesture::Commit, clamp(value));
}

bool ValueControl::cancelGesture()
{
    if (!gesture_ || closed_)
        return false;

    closed_ = true;
    // Cancel returns to the drag-start value. The owner then discards all previews with one event.
    closedValue_ = start_;
    send(ControlGesture::Cancel, start_);
    return true;
}

void ValueControl::commit(double value)
{
    if (!acceptsInput())
        return;

    // A Commit or Reset during a drag closes it, so the release does not send a second Commit.
    closed_ = gesture_;
    closedValue_ = clamp(value);
    send(ControlGesture::Commit, closedValue_);
}

void ValueControl::reset()
{
    if (!acceptsInput())
        return;

    closed_ = gesture_;
    closedValue_ = clamp(model_.defaultValue);
    send(ControlGesture::Reset, closedValue_);
}

void ValueControl::step(double delta)
{
    const auto next = clamp(model_.value + delta);

    if (next != model_.value)
        commit(next);
}

bool ValueControl::handleKey(const juce::KeyPress& key, double stepSize, double fineStepSize)
{
    const auto code = key.getKeyCode();
    const auto modifiers = key.getModifiers();

    // Escape is a value key only during a drag. Otherwise the parent gets it, for example to close a panel.
    if (code == juce::KeyPress::escapeKey)
        return cancelGesture();

    // Key chords with Ctrl or Alt belong to the app.
    if (modifiers.isCtrlDown() || modifiers.isAltDown() || modifiers.isCommandDown())
        return false;

    // Delete is the keyboard reset. Discrete controls and the number editor use only Delete,
    // because a click on them selects an option or opens the editor.
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        if (!gesture_)
            reset();
        return true;
    }

    // The control uses an arrow key also when it refuses input.
    // Then juce::Slider and juce::ComboBox get no arrow keys.
    if (!isArrow(code))
        return false;

    // During a drag the mouse sets the value. An arrow key then does nothing.
    if (!gesture_)
    {
        const auto size = modifiers.isShiftDown() ? fineStepSize : stepSize;
        const auto up = code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey;
        step(up ? size : -size);
    }

    return true;
}

juce::String ValueControl::valueText(double shownValue, int maximumDecimals) const
{
    // During a drag the model text shows the old value, so the live value is formatted.
    if (!gesture_ && model_.valueText.isNotEmpty())
        return model_.valueText;

    if (model_.format)
        return model_.format(shownValue);

    return formatValue(shownValue, maximumDecimals);
}

juce::String ValueControl::exactValueText(double shownValue, int maximumDecimals) const
{
    if (!gesture_ && model_.exactText.isNotEmpty())
        return model_.exactText;

    return valueText(shownValue, maximumDecimals);
}

std::optional<HelpModel> ValueControl::help(const juce::String& valueText) const
{
    auto help = model_.help;
    if (help.has_value() && !help->value.has_value() && valueText.isNotEmpty())
        help->value = model_.unit.isNotEmpty() ? valueText + " " + model_.unit : valueText;
    return help;
}

void ValueControl::send(ControlGesture gesture, double value)
{
    if (callback_)
        callback_({ model_.id, gesture, value });
}

juce::String formatValue(double value, int maximumDecimals)
{
    auto text = juce::String(value, juce::jmax(0, maximumDecimals));

    // juce::String pads to the count of decimals. Trailing zeros go, so 0.5 shows as 0.5 and not as 0.500.
    if (text.containsChar('.'))
        text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");

    return text == "-0" ? juce::String("0") : text;
}

namespace
{
// A step on a value grid moves a whole count of grid steps, so it cannot round back to the same value.
double onGrid(const ControlModel& model, double step)
{
    return model.step > 0.0 ? juce::jmax(model.step, std::round(step / model.step) * model.step) : step;
}
} // namespace

double coarseStep(const ControlModel& model)
{
    const auto range = model.maximum - model.minimum;

    // This test also catches a NaN range.
    if (!(range > 0.0))
        return 1.0;

    // The step is the power of ten at or below 1/100 of the range.
    // A range of 0 to 1 steps by 0.01. A range of 20 to 300 steps by 1.
    return onGrid(model, std::pow(10.0, std::floor(std::log10(range / 100.0))));
}

double fineStep(const ControlModel& model)
{
    return onGrid(model, coarseStep(model) / 10.0);
}

double wheelStep(const ControlModel& model)
{
    const auto range = model.maximum - model.minimum;
    if (!(range > 0.0))
        return 1.0;

    return onGrid(model, range * tokens::size::knobWheelStep);
}

namespace
{
class ValueInterface final : public juce::AccessibilityValueInterface
{
public:
    ValueInterface(ValueControl& control, std::function<juce::String()> valueText, double interval)
        : control_(control), valueText_(std::move(valueText)), interval_(interval)
    {
    }

    bool isReadOnly() const override { return !control_.acceptsInput(); }
    double getCurrentValue() const override { return control_.model().value; }
    juce::String getCurrentValueAsString() const override { return valueText_(); }
    void setValue(double value) override { control_.commit(value); }
    void setValueAsString(const juce::String& text) override { control_.commit(text.getDoubleValue()); }

    AccessibleValueRange getRange() const override
    {
        const auto& model = control_.model();
        return { { model.minimum, juce::jmax(model.minimum, model.maximum) }, interval_ };
    }

private:
    ValueControl& control_;
    std::function<juce::String()> valueText_;
    double interval_;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> makeValueAccessibility(juce::Component& target,
                                                                   ValueControl& control,
                                                                   std::function<juce::String()> valueText,
                                                                   double interval)
{
    return std::make_unique<juce::AccessibilityHandler>(
        target,
        juce::AccessibilityRole::slider,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<ValueInterface>(control, std::move(valueText), interval) });
}

namespace
{
class ReadOnlyText final : public juce::AccessibilityTextValueInterface
{
public:
    explicit ReadOnlyText(std::function<juce::String()> valueText) : valueText_(std::move(valueText)) {}

    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return valueText_(); }
    void setValueAsString(const juce::String&) override {}

private:
    std::function<juce::String()> valueText_;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> makePrimitiveAccessibility(juce::Component& primitive,
                                                                       const ValueControl& control,
                                                                       std::function<juce::String()> valueText)
{
    if (control.model().enabled)
        return std::make_unique<juce::AccessibilityHandler>(primitive, juce::AccessibilityRole::ignored);
    return std::make_unique<juce::AccessibilityHandler>(
        primitive,
        juce::AccessibilityRole::group,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<ReadOnlyText>(std::move(valueText)) });
}

void applyModel(juce::Component& primitive,
                juce::Component& focusTarget,
                const ValueControl& control,
                const juce::String& valueText)
{
    const auto& model = control.model();
    primitive.setComponentID(model.id);
    primitive.setTitle(model.label);
    // JUCE gives no keyboard focus to a disabled component. So only the editing child is disabled, and an
    // unavailable primitive takes the focus itself. Keyboard and screen reader users can then reach its help.
    const auto unavailable = !model.enabled;
    const auto changed = primitive.getWantsKeyboardFocus() != unavailable;
    primitive.setEnabled(true);
    primitive.setWantsKeyboardFocus(unavailable);
    focusTarget.setEnabled(model.enabled);
    focusTarget.setTitle(model.label);
    // The title and the value have their own accessible properties, so the description starts at the notices.
    juce::StringArray description;
    if (model.help.has_value())
        description.add(descriptionText(*model.help));
    // The factory puts the note and the error into the help. Each line shows one time.
    for (const auto& line : { model.note, model.invalid ? model.errorText : juce::String() })
        if (!description.joinIntoString("\n").contains(line))
            description.add(line);
    description.removeEmptyStrings();
    focusTarget.setDescription(description.joinIntoString("\n"));
    primitive.setDescription(unavailable ? focusTarget.getDescription() : juce::String());
    if (changed)
        primitive.invalidateAccessibilityHandler();
    // A read-only or busy control stays enabled, so it can keep focus and give its value to a screen reader.
    // It ignores the mouse instead.
    focusTarget.setInterceptsMouseClicks(control.acceptsInput(), control.acceptsInput());
    setControlFlags(focusTarget, model.readOnly, model.invalid, model.busy, model.compact);
    // A rounded value shows in the control. The tooltip keeps the exact text.
    setTooltipTree(primitive, tooltipText(model, model.exactText.isNotEmpty() ? model.exactText : valueText));
    primitive.repaint();
}

ControlState primitiveState(const juce::Component& primitive, const juce::Component& focusTarget)
{
    auto state = controlState(focusTarget);
    // The pointer can be over the label, outside the inner control. That is also hover.
    state.hover = state.hover || (state.enabled && primitive.isMouseOver(true));
    return state;
}

namespace
{
// A diamond for a value that PRISM set, and a pin for a value that the user set in a PRISM candidate. Each shape
// differs, so the state does not rely on color alone.
void drawPrismMark(juce::Graphics& graphics, PrismMark mark, juce::Point<float> centre)
{
    const auto size = tokens::size::statusDot;
    const auto half = size / 2.0f;
    juce::Path path;
    if (mark == PrismMark::Changed)
    {
        path.startNewSubPath(centre.x, centre.y - half);
        path.lineTo(centre.x + half, centre.y);
        path.lineTo(centre.x, centre.y + half);
        path.lineTo(centre.x - half, centre.y);
        path.closeSubPath();
        graphics.setColour(colour(tokens::colour::information));
    }
    else
    {
        const auto head = size * 0.625f;
        path.addEllipse(juce::Rectangle<float>(head, head).withCentre({ centre.x, centre.y - half + head / 2.0f }));
        path.addTriangle(centre.x - head / 4.0f, centre.y, centre.x + head / 4.0f, centre.y, centre.x, centre.y + half);
        graphics.setColour(colour(tokens::colour::primaryInk));
    }
    graphics.fillPath(path);
}
} // namespace

void drawControlLabel(juce::Graphics& graphics,
                      const ControlModel& model,
                      juce::Rectangle<int> area,
                      const tokens::TypeRole& role,
                      juce::Colour ink,
                      juce::Justification justification)
{
    const auto marked = model.prism != PrismMark::None;
    if (!model.busy && !marked)
    {
        drawText(graphics, model.label, area, role, ink, justification);
        return;
    }

    const auto dot = static_cast<int>(tokens::size::statusDot);
    const auto marks = (model.busy ? 1 : 0) + (marked ? 1 : 0);
    const auto width = juce::jmin(area.getWidth(),
                                  marks * (dot + tokens::space::xs) + static_cast<int>(std::ceil(textWidth(model.label, role))));
    auto line = area;

    if (justification.testFlags(juce::Justification::horizontallyCentred))
        line = line.withSizeKeepingCentre(width, line.getHeight());
    else if (justification.testFlags(juce::Justification::right))
        line = line.withTrimmedLeft(line.getWidth() - width);

    if (model.busy)
    {
        const auto dotArea = line.removeFromLeft(dot);
        drawStatusDot(graphics, dotArea.getCentre().toFloat(), StatusTone::Information);
        line.removeFromLeft(tokens::space::xs);
    }
    if (marked)
    {
        const auto markArea = line.removeFromLeft(dot);
        drawPrismMark(graphics, model.prism, markArea.getCentre().toFloat());
        line.removeFromLeft(tokens::space::xs);
    }
    drawText(graphics, model.label, line, role, ink, juce::Justification::centredLeft);
}

void drawControlError(juce::Graphics& graphics,
                      const ControlModel& model,
                      juce::Rectangle<int> area,
                      juce::Justification justification)
{
    // A compact control has no error line. Its error outline and its tooltip show the error.
    if (model.invalid && !model.compact && model.enabled)
        drawText(graphics, model.errorText, area, tokens::type::detail, colour(tokens::colour::error), justification);
}

int errorLineHeight(const ControlModel& model)
{
    return model.compact ? 0 : tokens::type::detail.lineHeight;
}

SliderBinding::SliderBinding(juce::Slider& slider, ValueControl& control, juce::Component& primitive)
    : slider_(slider), control_(control), primitive_(primitive)
{
    slider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider_.setWantsKeyboardFocus(true);
    // juce::Slider would set the default as a drag. The primitive sends Reset instead.
    slider_.setDoubleClickReturnValue(false, 0.0);
    // The primitive gets the slider mouse events for the double-click reset and for wheel events.
    slider_.addMouseListener(&primitive_, false);
    // Key listeners run before juce::Slider::keyPressed, so each value step goes through ValueControl.
    slider_.addKeyListener(this);
    slider_.textFromValueFunction = [this](double value)
    {
        auto text = control_.exactValueText(value, 3);
        if (control_.model().unit.isNotEmpty())
            text << " " << control_.model().unit;
        return text;
    };
    slider_.onDragStart = [this]
    {
        control_.beginGesture(slider_.getValue());
        primitive_.repaint();
    };
    slider_.onValueChange = [this] { valueChanged(); };
    slider_.onDragEnd = [this]
    {
        control_.endGesture(slider_.getValue());
        sync();
    };
}

SliderBinding::~SliderBinding()
{
    slider_.removeMouseListener(&primitive_);
    slider_.removeKeyListener(this);
    slider_.textFromValueFunction = nullptr;
    slider_.onDragStart = nullptr;
    slider_.onValueChange = nullptr;
    slider_.onDragEnd = nullptr;
}

void SliderBinding::sync()
{
    const auto& model = control_.model();
    // juce::Slider needs a range with a positive size.
    const auto maximum = model.maximum > model.minimum ? model.maximum : model.minimum + 1.0;
    // A slider interval puts each drag value on the step grid of the model.
    slider_.setRange(model.minimum, maximum, model.step > 0.0 ? model.step : 0.0);

    // During a drag the slider keeps the dragged value.
    // If the owner follows the previews, the thumb must not jump back.
    if (!control_.gestureActive())
        slider_.setValue(model.value, juce::dontSendNotification);

    primitive_.repaint();
}

double SliderBinding::shownValue() const
{
    return slider_.getValue();
}

bool SliderBinding::handleKey(const juce::KeyPress& key)
{
    if (!control_.handleKey(key, coarseStep(control_.model()), fineStep(control_.model())))
        return false;

    // After Escape the drag continues until release. The thumb stays at the value that closed the gesture.
    if (control_.gestureActive() && control_.gestureClosed())
        slider_.setValue(control_.closedValue(), juce::dontSendNotification);
    else
        sync();

    primitive_.repaint();
    return true;
}

void SliderBinding::reset()
{
    control_.reset();
    sync();
}

bool SliderBinding::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    return handleKey(key);
}

void SliderBinding::valueChanged()
{
    if (!control_.gestureActive())
    {
        // Accessibility clients set the value without a drag. Treat that as one commit.
        control_.commit(slider_.getValue());
        sync();
        return;
    }

    // juce::Slider continues the drag after Cancel. Each move puts the thumb back to the closing value.
    if (control_.gestureClosed())
        slider_.setValue(control_.closedValue(), juce::dontSendNotification);
    else
        control_.preview(slider_.getValue());

    primitive_.repaint();
}

KeyForwarder::KeyForwarder(juce::Component& target, juce::Component& primitive)
    : target_(target), primitive_(primitive)
{
    target_.addKeyListener(this);
}

KeyForwarder::~KeyForwarder()
{
    target_.removeKeyListener(this);
}

bool KeyForwarder::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    return primitive_.keyPressed(key);
}
} // namespace solstice::ui
