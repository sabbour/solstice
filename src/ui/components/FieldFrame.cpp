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
} // namespace solstice::ui
