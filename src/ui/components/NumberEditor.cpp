#include "components/NumberEditor.h"

namespace solstice::ui
{
namespace
{
int fieldHeight(const ControlModel& model)
{
    return model.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

constexpr int arrowWidth()
{
    return tokens::space::lg + tokens::space::xs;
}

bool parseNumber(juce::String text, const juce::String& unit, double& value)
{
    text = text.trim();

    // A typed unit is accepted, so "140 BPM" and "140" give the same value.
    if (unit.isNotEmpty() && text.endsWithIgnoreCase(unit))
        text = text.dropLastCharacters(unit.length()).trim();

    // getDoubleValue reads "12abc" as 12. The character check rejects such text first.
    if (text.isEmpty() || !text.containsOnly("0123456789.-+eE") || !text.containsAnyOf("0123456789"))
        return false;

    value = text.getDoubleValue();
    return std::isfinite(value);
}

void drawArrow(juce::Graphics& graphics, juce::Rectangle<float> area, bool up, juce::Colour ink)
{
    const auto chevron = area.withSizeKeepingCentre(static_cast<float>(tokens::space::sm),
                                                    static_cast<float>(tokens::space::xs));
    juce::Path path;
    path.startNewSubPath(up ? chevron.getBottomLeft() : chevron.getTopLeft());
    path.lineTo(chevron.getCentreX(), up ? chevron.getY() : chevron.getBottom());
    path.lineTo(up ? chevron.getBottomRight() : chevron.getTopRight());
    graphics.setColour(ink);
    graphics.strokePath(path, { tokens::size::hairline * 1.5f, juce::PathStrokeType::curved,
                                juce::PathStrokeType::rounded });
}
} // namespace

class NumberEditor::Field final : public juce::Label
{
public:
    explicit Field(NumberEditor& owner) : owner_(owner)
    {
        // setEditable changes the focus flag, so the field asks for focus after it.
        setEditable(false, false, false);
        setWantsKeyboardFocus(true);
        setJustificationType(juce::Justification::centredLeft);
        setFont(solstice::ui::font(tokens::type::controlValue));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return makeValueAccessibility(*this, owner_.control_, [this] { return owner_.valueText(); },
                                      coarseStep(owner_.model()));
    }

protected:
    void textEditorReturnKeyPressed(juce::TextEditor& textEditor) override { owner_.finishEdit(textEditor.getText()); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { owner_.cancelEdit(); }

    void textEditorFocusLost(juce::TextEditor& textEditor) override
    {
        // Label calls this method again while it deletes the editor. Only an open editor commits.
        if (isBeingEdited())
            owner_.finishEdit(textEditor.getText());
    }

private:
    NumberEditor& owner_;
};

NumberEditor::NumberEditor()
    : field_(std::make_unique<Field>(*this))
{
    keys_ = std::make_unique<KeyForwarder>(*field_, *this);
    field_->addMouseListener(this, false);
    addAndMakeVisible(*field_);
    setModel({});
}

NumberEditor::~NumberEditor()
{
    field_->removeMouseListener(this);
    keys_.reset();
}

void NumberEditor::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    sync();
    resized();
}

void NumberEditor::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int NumberEditor::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + fieldHeight(model()) + errorLineHeight(model());
}

juce::String NumberEditor::valueText() const
{
    return control_.valueText(model().value, 3);
}

void NumberEditor::sync()
{
    if (!isEditing())
        field_->setText(valueText(), juce::dontSendNotification);

    applyModel(*this, *field_, control_, valueText());
    field_->setColour(juce::Label::textColourId, controlPalette(controlState(*field_)).ink);
}

void NumberEditor::beginEdit()
{
    if (!control_.acceptsInput() || isEditing())
        return;

    // The edit is a gesture, so Escape can send Cancel with the start value.
    control_.beginGesture(model().value);
    field_->showEditor();
}

bool NumberEditor::isEditing() const
{
    return field_->isBeingEdited();
}

void NumberEditor::finishEdit(const juce::String& text)
{
    double value {};

    // Text that is not a number cancels the edit. The field then shows the model value again.
    if (parseNumber(text, model().unit, value))
        control_.commit(control_.clamp(value));
    else
        control_.cancelGesture();

    // endGesture sends nothing after a Commit or a Cancel, or if the model now refuses input.
    control_.endGesture(model().value);
    field_->hideEditor(true);
    sync();
}

void NumberEditor::cancelEdit()
{
    control_.cancelGesture();
    control_.endGesture(model().value);
    field_->hideEditor(true);
    sync();
}

juce::Rectangle<int> NumberEditor::fieldBounds() const
{
    return getLocalBounds()
        .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
        .withHeight(fieldHeight(model()));
}

juce::Rectangle<int> NumberEditor::arrowBounds() const
{
    return fieldBounds().removeFromRight(arrowWidth());
}

void NumberEditor::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, *field_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);

    const auto field = fieldBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(palette.field);
    graphics.fillRoundedRectangle(field, tokens::size::controlRadius);
    graphics.setColour(palette.outline);
    graphics.drawRoundedRectangle(field, tokens::size::controlRadius, tokens::size::hairline);

    auto inner = fieldBounds().withTrimmedRight(arrowWidth());
    drawText(graphics, current.unit, inner, tokens::type::caption, juce::Justification::centredRight);

    if (!current.readOnly)
    {
        const auto arrows = arrowBounds().reduced(0, tokens::space::xs).toFloat();
        drawArrow(graphics, arrows.withTrimmedBottom(arrows.getHeight() * 0.5f), true, palette.labelInk);
        drawArrow(graphics, arrows.withTrimmedTop(arrows.getHeight() * 0.5f), false, palette.labelInk);
    }

    area = getLocalBounds().withTrimmedTop(fieldBounds().getBottom());
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void NumberEditor::resized()
{
    const auto unitWidth = model().unit.isEmpty()
                             ? 0
                             : juce::roundToInt(std::ceil(textWidth(model().unit, tokens::type::caption))) + tokens::space::sm;
    field_->setBounds(fieldBounds());
    // The right border keeps the typed text clear of the unit and the arrows.
    field_->setBorderSize({ 0, tokens::space::md, 0, arrowWidth() + unitWidth });
}

void NumberEditor::mouseUp(const juce::MouseEvent& event)
{
    if (event.eventComponent != field_.get() || !event.mouseWasClicked() || !control_.acceptsInput() || isEditing())
        return;

    const auto position = event.getEventRelativeTo(this).getPosition();
    const auto arrows = arrowBounds();

    // The arrow column steps the value. A click on the rest of the field opens the editor.
    if (!arrows.contains(position))
    {
        beginEdit();
        return;
    }

    const auto step = coarseStep(model());
    control_.step(position.y < arrows.getCentreY() ? step : -step);
    sync();
}

void NumberEditor::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner control. A wheel event from it was already handled once.
    if (event.eventComponent == this)
        juce::Component::mouseWheelMove(event, wheel);
}

bool NumberEditor::keyPressed(const juce::KeyPress& key)
{
    // While the editor is open, the text editor gets every key.
    if (isEditing())
        return false;

    if (key.getKeyCode() == juce::KeyPress::returnKey || key.getKeyCode() == juce::KeyPress::F2Key)
    {
        beginEdit();
        return true;
    }

    // The first click opens the editor, so a double-click does not reset. Delete is the reset.
    if (!control_.handleKey(key, coarseStep(model()), fineStep(model())))
        return false;

    sync();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> NumberEditor::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}

std::optional<HelpModel> NumberEditor::helpModel() const
{
    return control_.help(valueText());
}
} // namespace solstice::ui
