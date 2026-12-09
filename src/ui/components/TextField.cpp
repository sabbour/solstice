#include "components/TextField.h"

#include "components/ValueControl.h"

namespace solstice::ui
{
namespace
{
int clearButtonSize(bool compact)
{
    return fieldWellHeight(compact) - tokens::space::xs * 2;
}

int wellHeight(TextField::Style style, bool compact)
{
    return style == TextField::Style::Multiline ? tokens::size::controlHeight * 2 : fieldWellHeight(compact);
}
} // namespace

TextField::TextField(Style style) : style_(style)
{
    if (style_ == Style::Multiline)
    {
        editor_.setMultiLine(true, true);
        editor_.setReturnKeyStartsNewLine(true);
        editor_.setJustification(juce::Justification::topLeft);
    }

    editor_.edited = [this] { edited(); };
    // Return and Escape are used only when they end an edit. Otherwise a parent, for example a dialog, gets the key.
    editor_.returnKey = [this]
    {
        const auto used = acceptsInput() && hasChanges();
        commitEdit();
        return used;
    };
    editor_.escapeKey = [this]
    {
        const auto used = acceptsInput() && hasChanges();
        cancelEdit();
        return used;
    };
    // A field that is not in use shows the start of its text. Focus moves the caret to the end for typing.
    // A mouse click sets the caret after this. Focus loss ends the edit like Return, so typed text stays.
    editor_.focusChange = [this](bool gained)
    {
        if (gained)
            editor_.moveCaretToEnd();
        else
            commitEdit();
    };
    // A value from an assistive tool acts like typed text and then Return.
    editor_.accessibleSet = [this](const juce::String& value)
    {
        if (!acceptsInput())
            return;

        editor_.setText(value, false);
        edited();
        commitEdit();
    };

    // The clear button does not take focus. A focus change would commit the old text before the clear.
    clearButton_.setWantsKeyboardFocus(false);
    clearButton_.setEventCallback([this](const ItemEvent&) { clear(); });

    addAndMakeVisible(editor_);
    addChildComponent(clearButton_);
    setModel({});
}

TextField::~TextField()
{
    editor_.edited = nullptr;
    editor_.returnKey = nullptr;
    editor_.escapeKey = nullptr;
    editor_.focusChange = nullptr;
    editor_.accessibleSet = nullptr;
}

void TextField::setModel(TextModel model)
{
    model_ = std::move(model);
    sync();
    resized();
}

void TextField::setEventCallback(TextEventCallback callback)
{
    callback_ = std::move(callback);
}

int TextField::preferredHeight() const
{
    return fieldLabelHeight(model_.labelVisible) + wellHeight(style_, model_.compact) + fieldFooterHeight(model_.compact);
}

juce::Rectangle<int> TextField::wellBounds() const
{
    const auto top = fieldLabelHeight(model_.labelVisible);
    auto height = wellHeight(style_, model_.compact);
    // A multiline well grows into the extra height that the parent gives.
    if (style_ == Style::Multiline)
        height = juce::jmax(height, getHeight() - top - fieldFooterHeight(model_.compact));
    return getLocalBounds().withTrimmedTop(top).withHeight(height);
}

juce::String TextField::text() const
{
    return editor_.getText();
}

bool TextField::isDirty() const
{
    return text() != startText_;
}

bool TextField::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly && !model_.busy;
}

void TextField::send(TextGesture gesture, const juce::String& text)
{
    if (callback_)
        callback_({ model_.id, gesture, text });
}

bool TextField::hasChanges() const
{
    // A search can preview text and then return to the start text. The owner still needs the end of the edit then.
    return isDirty() || lastPreview_ != startText_;
}

void TextField::commitEdit()
{
    if (!acceptsInput() || !hasChanges())
        return;

    // The editor keeps the committed text until the owner sends a model. A model echo in the callback is not an edit.
    startText_ = text();
    lastPreview_ = startText_;
    send(TextGesture::Commit, startText_);
    updateClearButton();
}

void TextField::cancelEdit()
{
    if (!acceptsInput() || !hasChanges())
        return;

    editor_.setText(startText_, false);
    lastPreview_ = startText_;
    send(TextGesture::Cancel, startText_);
    updateClearButton();
}

void TextField::clear()
{
    if (!acceptsInput())
        return;

    editor_.setText({}, false);
    commitEdit();
}

void TextField::updateClearButton()
{
    clearButton_.setVisible(acceptsInput() && text().isNotEmpty());
}

void TextField::edited()
{
    const auto current = text();
    updateClearButton();

    // The editor can report one change twice. Only a new text gives a Preview.
    if (style_ == Style::Search && acceptsInput() && current != lastPreview_)
    {
        lastPreview_ = current;
        send(TextGesture::Preview, current);
    }
}

void TextField::sync()
{
    // During an edit the typed text stays. A field that refuses input always shows the model text.
    if (!isDirty() || !acceptsInput())
    {
        editor_.setText(model_.text, false);
        startText_ = model_.text;
        lastPreview_ = model_.text;

        // setText puts the caret at the end and scrolls there. A field that is not in use shows the start of its text.
        if (!editor_.hasKeyboardFocus(false))
            editor_.setCaretPosition(0);
    }

    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);
    editor_.setTitle(model_.label);
    juce::StringArray description { model_.invalid ? model_.errorText : juce::String(),
                                    model_.help.has_value() ? descriptionText(*model_.help) : juce::String() };
    description.removeEmptyStrings();
    editor_.setDescription(description.joinIntoString("\n"));
    editor_.setReadOnly(!acceptsInput());
    editor_.setCaretVisible(acceptsInput());
    editor_.setPlaceholder(model_.placeholder);
    setControlFlags(editor_, model_.readOnly, model_.invalid, model_.busy, model_.compact);
    editor_.applyStyle(controlPalette(controlState(editor_)).ink);

    IconButtonModel clearModel;
    clearModel.id = model_.id + ".clear";
    clearModel.label = "Clear " + model_.label;
    clearModel.icon = Icon::Clear;
    clearModel.framed = false;
    clearModel.compact = true;
    clearButton_.setModel(clearModel);
    updateClearButton();

    setTooltip(fieldTooltip(model_.label, model_.text, model_.invalid, model_.errorText));
    repaint();
}

std::optional<HelpModel> TextField::helpModel() const
{
    auto help = model_.help;
    // A multiline text is too long for the value line of the tooltip.
    if (help.has_value() && model_.text.isNotEmpty() && style_ != Style::Multiline)
        help->value = model_.text;
    return help;
}

void TextField::paint(juce::Graphics& graphics)
{
    const auto palette = controlPalette(primitiveState(*this, editor_));
    auto area = getLocalBounds();

    if (model_.labelVisible)
        drawFieldLabel(graphics, model_.label, model_.busy, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                       palette.labelInk);

    const auto well = wellBounds();
    drawFieldWell(graphics, well, palette);

    if (style_ == Style::Search)
    {
        const auto size = iconSize(model_.compact);
        const auto icon = well.withTrimmedLeft(tokens::space::md).removeFromLeft(size).withSizeKeepingCentre(size, size);
        drawIcon(graphics, Icon::Search, icon.toFloat(), palette.labelInk);
    }

    drawFieldFooter(graphics, getLocalBounds().withTop(well.getBottom()).withHeight(fieldFooterHeight(model_.compact)),
                    model_.enabled, model_.invalid, model_.errorText, model_.detail);
}

void TextField::resized()
{
    const auto well = wellBounds();
    const auto clearSize = clearButtonSize(model_.compact);
    // The search icon sits in the left padding of the editor. The clear button sits in the right padding.
    const auto left = tokens::space::md + (style_ == Style::Search ? iconSize(model_.compact) + tokens::space::sm : 0);
    const auto right = clearSize + tokens::space::xs * 2;

    // A multiline editor starts its text at the top of the well, with a small inset.
    const auto vertical = style_ == Style::Multiline ? tokens::space::sm : 0;

    editor_.setBounds(well);
    editor_.setBorder({ vertical, left, vertical, right });
    clearButton_.setBounds(well.withHeight(fieldWellHeight(model_.compact))
                               .withTrimmedRight(tokens::space::xs)
                               .removeFromRight(clearSize)
                               .withSizeKeepingCentre(clearSize, clearSize));
}

std::unique_ptr<juce::AccessibilityHandler> TextField::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
