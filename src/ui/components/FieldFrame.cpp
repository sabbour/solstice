#include "components/FieldFrame.h"

#include "components/Tooltip.h"
#include "components/ValueControl.h"

namespace solstice::ui
{
int fieldWellHeight(bool compact)
{
    return compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

int fieldLabelHeight(bool labelVisible)
{
    return labelVisible ? tokens::type::controlLabel.lineHeight + tokens::space::xs : 0;
}

int fieldFooterHeight(bool compact)
{
    return compact ? 0 : tokens::type::detail.lineHeight;
}

void drawFieldLabel(juce::Graphics& graphics,
                    const juce::String& label,
                    bool busy,
                    juce::Rectangle<int> area,
                    juce::Colour ink)
{
    // The value primitives own the busy-dot rule. A field reuses it through a label-only model.
    ControlModel model;
    model.label = label;
    model.busy = busy;
    drawControlLabel(graphics, model, area, tokens::type::controlLabel, ink, juce::Justification::centredLeft);
}

void drawFieldWell(juce::Graphics& graphics, juce::Rectangle<int> area, const ControlPalette& palette)
{
    const auto well = area.toFloat().reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(palette.field);
    graphics.fillRoundedRectangle(well, tokens::size::controlRadius);
    graphics.setColour(palette.outline);
    graphics.drawRoundedRectangle(well, tokens::size::controlRadius, tokens::size::hairline);
}

void drawFieldFooter(juce::Graphics& graphics,
                     juce::Rectangle<int> area,
                     bool enabled,
                     bool invalid,
                     const juce::String& errorText,
                     const juce::String& detail)
{
    if (invalid && enabled && errorText.isNotEmpty())
        drawText(graphics, errorText, area, tokens::type::detail, colour(tokens::colour::error));
    else
        drawText(graphics, detail, area, tokens::type::caption);
}

juce::String fieldTooltip(const juce::String& label, const juce::String& text, bool invalid, const juce::String& errorText)
{
    ControlModel model;
    model.label = label;
    model.invalid = invalid;
    model.errorText = errorText;
    return tooltipText(model, text);
}

FieldEditor::FieldEditor()
{
    setMultiLine(false);
    setReturnKeyStartsNewLine(false);
    setScrollbarsShown(false);
    setEscapeAndReturnKeysConsumed(true);
    setIndents(0, 0);
    setJustification(juce::Justification::centredLeft);
    // The parent draws the well, so the editor paints only text, caret, and selection.
    setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    applyStyle(colour(tokens::colour::primaryInk));
    // JUCE posts text-change messages. This catches edits that do not pass through keyPressed, such as a menu paste.
    onTextChange = [this]
    {
        if (edited)
            edited();
    };
}

void FieldEditor::setPlaceholder(juce::String text)
{
    if (placeholder_ != text)
    {
        placeholder_ = std::move(text);
        repaint();
    }
}

void FieldEditor::applyStyle(juce::Colour ink)
{
    setFont(font(tokens::type::controlValue));
    applyFontToAllText(font(tokens::type::controlValue));
    setColour(juce::TextEditor::textColourId, ink);
    applyColourToAllText(ink);
}

bool FieldEditor::keyPressed(const juce::KeyPress& key)
{
    if (keyFilter && keyFilter(key))
        return true;

    // The JUCE editor posts Return and Escape as messages. The field must act on them before focus moves.
    // A multiline editor inserts a line break for a plain Return. Only Ctrl+Return goes to the hook.
    const auto lineBreak = isMultiLine() && getReturnKeyStartsNewLine() && !key.getModifiers().isCommandDown();

    if (key.isKeyCode(juce::KeyPress::returnKey) && !lineBreak)
        return returnKey ? returnKey() : false;

    if (key.isKeyCode(juce::KeyPress::escapeKey))
        return escapeKey ? escapeKey() : false;

    // A delete key changes the text without insertTextAtCaret, so compare the text after the key.
    const auto before = getText();
    const auto used = juce::TextEditor::keyPressed(key);

    if (edited && getText() != before)
        edited();

    return used;
}

void FieldEditor::insertTextAtCaret(const juce::String& text)
{
    juce::TextEditor::insertTextAtCaret(text);

    if (edited)
        edited();
}

void FieldEditor::focusGained(FocusChangeType cause)
{
    juce::TextEditor::focusGained(cause);

    if (focusChange)
        focusChange(true);
}

void FieldEditor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);

    if (focusChange)
        focusChange(false);
}

void FieldEditor::paintOverChildren(juce::Graphics& graphics)
{
    // The base class draws an outline over the parent well. This override draws only the placeholder.
    if (placeholder_.isEmpty() || !isEmpty())
        return;

    const auto area = getBorder().subtractedFrom(getLocalBounds());
    drawText(graphics, placeholder_, area, tokens::type::controlValue, colour(tokens::colour::caption));
}

void FieldEditor::setAccessibleText(const juce::String& text)
{
    if (isReadOnly())
        return;

    // Typed text has "\n" line breaks. A single-line editor turns pasted line breaks into spaces.
    auto normalized = text.replace("\r\n", "\n").replaceCharacter('\r', '\n');

    if (!isMultiLine())
        normalized = normalized.replaceCharacter('\n', ' ');

    if (accessibleSet)
    {
        accessibleSet(normalized);
        return;
    }

    setText(normalized, false);

    if (edited)
        edited();
}

void FieldEditor::takeKeyboardFocus()
{
    if (isShowing() && getWantsKeyboardFocus())
        grabKeyboardFocus();
}

namespace
{
class FieldValue final : public juce::AccessibilityTextValueInterface
{
public:
    explicit FieldValue(FieldEditor& editor) : editor_(editor) {}

    bool isReadOnly() const override { return editor_.isReadOnly(); }
    juce::String getCurrentValueAsString() const override { return editor_.getText(); }
    void setValueAsString(const juce::String& value) override { editor_.setAccessibleText(value); }

private:
    FieldEditor& editor_;
};

class FieldText final : public juce::AccessibilityTextInterface
{
public:
    explicit FieldText(FieldEditor& editor) : editor_(editor) {}

    bool isDisplayingProtectedText() const override { return false; }
    bool isReadOnly() const override { return editor_.isReadOnly(); }
    int getTotalNumCharacters() const override { return editor_.getText().length(); }
    juce::Range<int> getSelection() const override { return editor_.getHighlightedRegion(); }
    void setSelection(juce::Range<int> range) override { editor_.setHighlightedRegion(range); }
    int getTextInsertionOffset() const override { return editor_.getCaretPosition(); }
    juce::String getText(juce::Range<int> range) const override { return editor_.getTextInRange(range); }
    void setText(const juce::String& text) override { editor_.setAccessibleText(text); }

    juce::RectangleList<int> getTextBounds(juce::Range<int> range) const override
    {
        juce::RectangleList<int> bounds;

        for (const auto& area : editor_.getTextBounds(range))
            bounds.add(editor_.localAreaToGlobal(area));

        return bounds;
    }

    int getOffsetAtPoint(juce::Point<int> point) const override
    {
        return editor_.getTextIndexAt(editor_.getLocalPoint(nullptr, point));
    }

private:
    FieldEditor& editor_;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> FieldEditor::createAccessibilityHandler()
{
    // JUCE makes a new handler when the read-only state changes, so the role follows that state.
    // UI Automation sends SetFocus as Focus and Invoke as Press. Both give the editor keyboard focus.
    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        isReadOnly() ? juce::AccessibilityRole::staticText : juce::AccessibilityRole::editableText,
        juce::AccessibilityActions()
            .addAction(juce::AccessibilityActionType::focus, [this] { takeKeyboardFocus(); })
            .addAction(juce::AccessibilityActionType::press, [this] { takeKeyboardFocus(); }),
        juce::AccessibilityHandler::Interfaces { std::make_unique<FieldValue>(*this), std::make_unique<FieldText>(*this),
                                                 nullptr, nullptr });
}
} // namespace solstice::ui
