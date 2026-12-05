#include "components/TagInput.h"

#include "components/ValueControl.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
int chipHeight(bool compact)
{
    return fieldWellHeight(compact) - tokens::space::xs * 2;
}

int removeSize(bool compact)
{
    return juce::jmin(chipHeight(compact), iconSize(compact) + tokens::space::xs);
}

const tokens::TypeRole& chipRole(bool compact)
{
    return compact ? tokens::type::compactButton : tokens::type::controlLabel;
}

constexpr int minimumEditorWidth()
{
    return tokens::space::xxl * 2;
}
} // namespace

class TagInput::Chip final : public juce::Component
{
public:
    explicit Chip(TagInput& owner) : owner_(owner)
    {
        // The chip body passes clicks to the editor under it. Only the remove button takes clicks.
        setInterceptsMouseClicks(false, true);
        remove_.setEventCallback([this](const ItemEvent&) { owner_.removeTag(tag_); });
        addAndMakeVisible(remove_);
    }

    void setTag(const juce::String& tag, bool removable, bool compact)
    {
        tag_ = tag;
        compact_ = compact;
        setTitle(tag);
        IconButtonModel model;
        model.id = owner_.model().id + ".remove." + tag;
        model.label = "Remove " + tag;
        model.icon = Icon::Clear;
        model.framed = false;
        model.compact = true;
        remove_.setModel(model);
        remove_.setVisible(removable);
        resized();
        repaint();
    }

    int preferredWidth() const
    {
        const auto text = static_cast<int>(std::ceil(textWidth(tag_, chipRole(compact_))));
        const auto trailing = remove_.isVisible() ? tokens::space::xs + removeSize(compact_) + tokens::space::xs
                                                  : tokens::space::sm;
        return tokens::space::sm + text + trailing;
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto enabled = owner_.model().enabled;
        const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
        // The chip uses the active surface, so it stays distinct from the raised well of a hovered field.
        graphics.setColour(colour(enabled ? tokens::colour::activeTrack : tokens::colour::controlWell));
        graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

        auto text = getLocalBounds().withTrimmedLeft(tokens::space::sm);
        if (remove_.isVisible())
            text.setRight(remove_.getX() - tokens::space::xs);

        const auto& model = owner_.model();
        const auto ink = !model.enabled                    ? tokens::colour::disabledInk
                         : model.readOnly || model.busy    ? tokens::colour::secondaryInk
                                                           : tokens::colour::primaryInk;
        drawText(graphics, tag_, text, chipRole(compact_), colour(ink));
    }

    void resized() override
    {
        const auto size = removeSize(compact_);
        remove_.setBounds(getLocalBounds().withTrimmedRight(tokens::space::xs).removeFromRight(size).withSizeKeepingCentre(size, size));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

    const juce::String& tag() const noexcept { return tag_; }

private:
    TagInput& owner_;
    IconButton remove_;
    juce::String tag_;
    bool compact_ { false };
};

TagInput::TagInput()
{
    editor_.edited = [this] { edited(); };
    // Return is used only when it adds typed text. Otherwise a parent, for example a dialog, gets the key.
    editor_.returnKey = [this]
    {
        const auto used = acceptsInput() && pendingText().isNotEmpty();
        addPending();
        return used;
    };
    editor_.escapeKey = [this]
    {
        // Escape clears typed text first. With no text, the key goes to the parent, for example a dialog.
        if (pendingText().isEmpty())
            return false;

        editor_.setText({}, false);
        return true;
    };
    editor_.keyFilter = [this](const juce::KeyPress& key)
    {
        if (!key.isKeyCode(juce::KeyPress::backspaceKey) || editor_.getText().isNotEmpty())
            return false;

        if (acceptsInput() && !model_.tags.isEmpty())
            removeTag(model_.tags[model_.tags.size() - 1]);

        return true;
    };
    // Focus loss keeps the typed text as a tag. The user does not lose text when tabbing away.
    editor_.focusChange = [this](bool gained)
    {
        if (!gained)
            addPending();
    };

    addAndMakeVisible(editor_);
    setModel({});
}

TagInput::~TagInput()
{
    editor_.edited = nullptr;
    editor_.returnKey = nullptr;
    editor_.escapeKey = nullptr;
    editor_.keyFilter = nullptr;
    editor_.focusChange = nullptr;
}

void TagInput::setModel(TagInputModel model)
{
    model_ = std::move(model);
    sync();
    resized();
}

void TagInput::setEventCallback(TagEventCallback callback)
{
    callback_ = std::move(callback);
}

bool TagInput::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly && !model_.busy;
}

juce::String TagInput::pendingText() const
{
    return editor_.getText().trim();
}

void TagInput::addPending()
{
    addTag(editor_.getText());
}

void TagInput::addTag(const juce::String& text)
{
    const auto tag = text.trim();
    editor_.setText({}, false);

    if (!acceptsInput() || tag.isEmpty() || model_.tags.contains(tag))
        return;

    if (callback_)
        callback_({ model_.id, TagGesture::Add, tag });
}

void TagInput::removeTag(const juce::String& tag)
{
    if (!acceptsInput() || !model_.tags.contains(tag))
        return;

    if (callback_)
        callback_({ model_.id, TagGesture::Remove, tag });
}

void TagInput::edited()
{
    // A typed or pasted comma ends each tag before it. The text after the last comma stays in the editor.
    const auto text = editor_.getText();

    if (!text.containsChar(','))
        return;

    const auto last = text.lastIndexOfChar(',');
    const auto rest = text.substring(last + 1).trimStart();

    for (const auto& part : juce::StringArray::fromTokens(text.substring(0, last), ",", ""))
        addTag(part);

    editor_.setText(rest, false);
}

void TagInput::sync()
{
    const auto accepts = acceptsInput();

    if (!accepts)
        editor_.setText({}, false);

    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);
    editor_.setTitle(model_.label);
    editor_.setDescription(model_.invalid ? model_.errorText : model_.tags.joinIntoString(", "));
    editor_.setReadOnly(!accepts);
    editor_.setCaretVisible(accepts);
    editor_.setPlaceholder(accepts || model_.tags.isEmpty() ? model_.placeholder : juce::String());
    setControlFlags(editor_, model_.readOnly, model_.invalid, model_.busy, model_.compact);
    editor_.applyStyle(controlPalette(controlState(editor_)).ink);

    // Chips are reused, not deleted. A remove button can be inside its click callback when the owner sends a model.
    while (chips_.size() < static_cast<std::size_t>(model_.tags.size()))
    {
        chips_.push_back(std::make_unique<Chip>(*this));
        addChildComponent(*chips_.back());
    }

    for (std::size_t index = 0; index < chips_.size(); ++index)
    {
        const auto shown = index < static_cast<std::size_t>(model_.tags.size());
        if (shown)
            chips_[index]->setTag(model_.tags[static_cast<int>(index)], accepts, model_.compact);
        chips_[index]->setVisible(shown);
    }

    setTooltip(fieldTooltip(model_.label, model_.tags.joinIntoString(", "), model_.invalid, model_.errorText));
    repaint();
}

TagInput::Layout TagInput::layout(int width) const
{
    // Chips flow left to right and wrap. The editor takes the rest of the last line, or a new line if too little is left.
    Layout result;
    const auto line = chipHeight(model_.compact);
    const auto left = tokens::space::sm;
    const auto right = juce::jmax(left + minimumEditorWidth(), width - tokens::space::sm);
    auto x = left;
    auto y = tokens::space::xs;

    for (int index = 0; index < model_.tags.size(); ++index)
    {
        const auto chipWidth = juce::jmin(right - left, chips_[static_cast<std::size_t>(index)]->preferredWidth());

        if (x > left && x + chipWidth > right)
        {
            x = left;
            y += line + tokens::space::xs;
        }

        result.chips.emplace_back(x, y, chipWidth, line);
        x += chipWidth + tokens::space::xs;
    }

    const auto needsEditor = acceptsInput() || model_.tags.isEmpty();

    if (needsEditor && x > left && x + minimumEditorWidth() > right)
    {
        x = left;
        y += line + tokens::space::xs;
    }

    // The editor text starts one small gap after the last chip, the same gap as the left padding.
    const auto editorX = x == left ? tokens::space::md : x + tokens::space::xs;
    result.editorLine = { editorX, y, juce::jmax(0, right - editorX), line };
    result.wellHeight = y + line + tokens::space::xs;
    return result;
}

int TagInput::preferredHeight(int width) const
{
    // Width 0 means no layout yet. Measure one line so the first layout has a stable height.
    const auto well = width > 0 ? layout(width).wellHeight : fieldWellHeight(model_.compact);
    return fieldLabelHeight(model_.labelVisible) + well + fieldFooterHeight(model_.compact);
}

void TagInput::paint(juce::Graphics& graphics)
{
    const auto palette = controlPalette(primitiveState(*this, editor_));
    auto area = getLocalBounds();

    if (model_.labelVisible)
        drawFieldLabel(graphics, model_.label, model_.busy, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                       palette.labelInk);

    const auto well = editor_.getBounds();
    drawFieldWell(graphics, well, palette);
    drawFieldFooter(graphics, getLocalBounds().withTop(well.getBottom()).withHeight(fieldFooterHeight(model_.compact)),
                    model_.enabled, model_.invalid, model_.errorText, {});
}

void TagInput::resized()
{
    const auto shape = layout(getWidth());
    const auto well = getLocalBounds().withTrimmedTop(fieldLabelHeight(model_.labelVisible)).withHeight(shape.wellHeight);

    // The editor covers the full well, so a click anywhere in the well focuses it and the focus ring surrounds the well.
    editor_.setBounds(well);
    const auto& line = shape.editorLine;
    editor_.setBorder({ line.getY(), line.getX(), shape.wellHeight - line.getBottom(), tokens::space::sm });

    for (std::size_t index = 0; index < shape.chips.size(); ++index)
        chips_[index]->setBounds(shape.chips[index] + well.getPosition());
}

std::unique_ptr<juce::AccessibilityHandler> TagInput::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}
} // namespace solstice::ui
