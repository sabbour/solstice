#include "components/ListRow.h"

#include "components/FocusGroup.h"
#include "components/ValueControl.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
class RowAccessibility final : public juce::AccessibilityHandler
{
public:
    explicit RowAccessibility(ListRow& row)
        : juce::AccessibilityHandler(row, juce::AccessibilityRole::listItem, actions(row)), row_(row)
    {
    }

    juce::AccessibleState getCurrentState() const override
    {
        auto state = juce::AccessibilityHandler::getCurrentState().withSelectable();
        const auto& model = row_.model();

        if (model.selected)
            state = state.withSelected();

        if (model.checkable)
            state = state.withCheckable();

        if (model.checkable && model.checked)
            state = state.withChecked();

        return state;
    }

private:
    static juce::AccessibilityActions actions(ListRow& row)
    {
        return juce::AccessibilityActions {}
            .addAction(juce::AccessibilityActionType::press, [&row] { row.select(); })
            .addAction(juce::AccessibilityActionType::toggle, [&row] { row.toggleCheck(); });
    }

    ListRow& row_;
};

const tokens::TypeRole& titleRole(const ListRowModel& model)
{
    return model.compact ? tokens::type::controlLabel : tokens::type::itemTitle;
}
} // namespace

ListRow::ListRow()
{
    setWantsKeyboardFocus(true);
    // A click selects the row. The focus ring is for keyboard use, as with ActionButton.
    setMouseClickGrabsKeyboardFocus(false);

    check_.getProperties().set(property::style, "checkbox");
    check_.setClickingTogglesState(false);
    check_.setWantsKeyboardFocus(false);
    // The row handler exposes the check state, so the inner button stays out of the accessibility tree.
    check_.setAccessible(false);
    check_.onClick = [this] { toggleCheck(); };
    addChildComponent(check_);
    addChildComponent(badge_);
    setModel({});
}

ListRow::~ListRow()
{
    check_.onClick = nullptr;
}

void ListRow::setModel(ListRowModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.title);
    const auto markerLabel = model_.marker.has_value() ? model_.marker->label : juce::String();
    juce::StringArray description { markerLabel, model_.detail, model_.statusText };
    description.removeEmptyStrings();
    auto text = description.joinIntoString(", ");
    if (model_.help.has_value())
    {
        setHelpModel(model_.help);
        text << (text.isEmpty() ? "" : "\n") << descriptionText(*model_.help);
    }
    setDescription(text);
    setEnabled(model_.enabled);
    juce::StringArray tooltip { model_.title, markerLabel, model_.detail };
    tooltip.removeEmptyStrings();
    setTooltip(tooltip.joinIntoString("\n"));
    setControlFlags(*this, false, model_.invalid, model_.busy, model_.compact);

    check_.setVisible(model_.checkable);
    check_.setToggleState(model_.checked, juce::dontSendNotification);
    check_.setInterceptsMouseClicks(acceptsInput(), false);
    badge_.setVisible(model_.statusText.isNotEmpty());
    badge_.setStatus(model_.statusText, model_.statusTone);
    resized();
    repaint();
}

void ListRow::setEventCallback(ItemEventCallback callback)
{
    callback_ = std::move(callback);
}

bool ListRow::acceptsInput() const noexcept
{
    return model_.enabled && !model_.busy;
}

bool ListRow::showsDetail() const noexcept
{
    return !model_.compact && model_.detail.isNotEmpty();
}

int ListRow::preferredHeight() const
{
    if (model_.compact)
        return tokens::size::compactControlHeight;

    if (!showsDetail())
        return tokens::size::denseRowHeight;

    return tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight + tokens::space::sm * 2;
}

void ListRow::send(ItemGesture gesture, bool checked)
{
    if (acceptsInput() && callback_)
        callback_({ model_.id, gesture, checked });
}

void ListRow::select()
{
    send(ItemGesture::Select, model_.checked);
}

void ListRow::toggleCheck()
{
    if (model_.checkable)
        send(ItemGesture::Check, !model_.checked);
}

void ListRow::paint(juce::Graphics& graphics)
{
    const auto state = controlState(*this);
    const auto bounds = getLocalBounds();
    auto fill = colour(tokens::colour::controlWell);

    if (model_.selected)
        fill = colour(tokens::colour::selected);
    else if (state.hover && acceptsInput())
        fill = colour(tokens::colour::raisedControl);

    graphics.setColour(fill);
    graphics.fillRect(bounds);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(bounds.withTop(bounds.getBottom() - static_cast<int>(tokens::size::hairline)));

    if (model_.selected)
    {
        graphics.setColour(colour(model_.enabled ? tokens::colour::primaryInk : tokens::colour::caption));
        graphics.fillRect(bounds.withWidth(static_cast<int>(tokens::size::indicatorWidth)));
    }

    if (model_.invalid)
    {
        graphics.setColour(colour(tokens::colour::error));
        graphics.drawRect(bounds, static_cast<int>(tokens::size::hairline));
    }

    auto content = bounds.reduced(tokens::space::rowPaddingX, 0).withTrimmedRight(model_.trailingWidth);
    content.removeFromLeft(model_.leadingWidth);

    if (model_.checkable)
        content.removeFromLeft(tokens::size::checkboxSize + tokens::space::md);

    if (model_.marker.has_value())
    {
        // The full icon size keeps the inner lines of a type icon readable in a compact row.
        const auto size = tokens::size::icon;
        drawIcon(graphics, model_.marker->icon,
                 content.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(),
                 colour(model_.enabled ? model_.marker->colour : tokens::colour::disabledInk));
        content.removeFromLeft(tokens::space::sm);
    }

    if (badge_.isVisible())
        content.setRight(badge_.getX() - tokens::space::md);

    const auto& role = titleRole(model_);
    const auto titleInk = colour(model_.enabled ? tokens::colour::primaryInk : tokens::colour::disabledInk);

    // Two-line rows centre the title and detail as one block. One-line rows centre the title.
    const auto block = showsDetail() ? role.lineHeight + tokens::type::detail.lineHeight : role.lineHeight;
    auto text = content.withSizeKeepingCentre(content.getWidth(), block);
    ControlModel label;
    label.label = model_.title;
    label.busy = model_.busy;
    drawControlLabel(graphics, label, text.removeFromTop(role.lineHeight), role, titleInk, juce::Justification::centredLeft);

    if (showsDetail())
        drawText(graphics, model_.detail, text, tokens::type::detail,
                 colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk));
}

void ListRow::resized()
{
    const auto content = getLocalBounds().reduced(tokens::space::rowPaddingX, 0).withTrimmedRight(model_.trailingWidth)
                             .withTrimmedLeft(model_.leadingWidth);
    check_.setBounds(content.withWidth(tokens::size::checkboxSize)
                         .withSizeKeepingCentre(tokens::size::checkboxSize, tokens::size::checkboxSize));

    // A long status keeps at most half of the row, so the title stays in view.
    const auto badgeWidth = std::min(content.getWidth() / 2,
                                     StatusBadge::textOffset()
                                         + static_cast<int>(std::ceil(textWidth(model_.statusText, tokens::type::detail))));
    badge_.setBounds(content.withTrimmedLeft(content.getWidth() - badgeWidth)
                         .withSizeKeepingCentre(badgeWidth, tokens::type::detail.lineHeight));
}

void ListRow::mouseUp(const juce::MouseEvent& event)
{
    if (event.eventComponent == this && event.mouseWasClicked()
        && getLocalBounds().contains(event.getPosition()))
        select();
}

bool ListRow::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::returnKey))
    {
        select();
        return true;
    }

    if (key.isKeyCode(juce::KeyPress::spaceKey))
    {
        if (model_.checkable)
            toggleCheck();
        else
            select();
        return true;
    }

    // Up and Down move focus only. Selection stays with the owner, so a long list does not select each row on the way.
    const auto up = key.isKeyCode(juce::KeyPress::upKey);

    if (up || key.isKeyCode(juce::KeyPress::downKey))
    {
        if (auto* next = groupSibling<ListRow>(*this, up ? -1 : 1, false); next != nullptr && next != this)
            next->grabKeyboardFocus();
        return true;
    }

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> ListRow::createAccessibilityHandler()
{
    return std::make_unique<RowAccessibility>(*this);
}
} // namespace solstice::ui
