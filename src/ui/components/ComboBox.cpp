#include "components/ComboBox.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
// Without labels, each integer in the range gets an item.
// The limit stops a wrong range from making a very long list.
constexpr int maximumGeneratedOptions { 64 };

int boxHeight(const ControlModel& model)
{
    return model.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

bool sameValue(double left, double right)
{
    return std::abs(left - right) < 1.0e-9;
}
} // namespace

// The JUCE box draws the closed selector and gives it the combo box role. Its menu is the Solstice ChoiceMenu.
class ComboBox::Box final : public juce::ComboBox
{
public:
    explicit Box(ui::ComboBox& owner) : owner_(owner) {}

    void showPopup() override
    {
        owner_.showMenu();
    }

    // The marker of the shown choice sits before the text, as in the open menu.
    void setMarker(std::optional<RowMarker> marker)
    {
        const auto hadMarker = marker_.has_value();
        marker_ = std::move(marker);
        if (hadMarker != marker_.has_value())
        {
            getProperties().set(property::leadingIcon, marker_.has_value());
            resized();
        }
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        juce::ComboBox::paint(graphics);
        if (!marker_.has_value())
            return;
        const auto size = tokens::size::icon;
        const auto area = getLocalBounds().withTrimmedLeft(tokens::space::sm).removeFromLeft(size);
        drawIcon(graphics, marker_->icon, area.withSizeKeepingCentre(size, size).toFloat(),
                 colour(isEnabled() ? marker_->colour : tokens::colour::disabledInk));
    }

private:
    ui::ComboBox& owner_;
    std::optional<RowMarker> marker_;
};

ComboBox::ComboBox()
    : box_(std::make_unique<Box>(*this))
{
    keys_ = std::make_unique<KeyForwarder>(*box_, *this);
    box_->setWantsKeyboardFocus(true);
    // Accessibility clients can select an item without the menu. That is one choice.
    box_->onChange = [this] { choose(box_->getSelectedItemIndex()); };
    addAndMakeVisible(*box_);
    setModel({});
}

ComboBox::~ComboBox()
{
    popup_.reset();
}

void ComboBox::setModel(ControlModel model)
{
    // Generated choices depend only on the range and the labels. A value change keeps the choices.
    const auto rangeChanged = !sameValue(model.minimum, this->model().minimum) || !sameValue(model.maximum, this->model().maximum);
    control_.setModel(std::move(model));

    if (!explicitChoices_ && (rangeChanged || choices_.empty()))
        rebuildItems();

    if (popup_ != nullptr && popup_->isOpen() && !control_.acceptsInput())
        popup_->close();

    sync();
    resized();
}

void ComboBox::setOptions(juce::StringArray options)
{
    options_ = std::move(options);
    explicitChoices_ = false;
    rebuildItems();
    sync();
}

void ComboBox::setChoices(std::vector<SelectorChoice> choices)
{
    choices_ = std::move(choices);
    explicitChoices_ = true;
    rebuildItems();
    sync();
}

void ComboBox::setMenuStyle(SelectorMenuStyle style)
{
    style_ = style;
}

void ComboBox::setMenuArea(std::function<juce::Rectangle<int>()> area)
{
    menuArea_ = std::move(area);
}

void ComboBox::setOpenCallback(std::function<void()> open)
{
    open_ = std::move(open);
}

void ComboBox::setMenuGridOrigin(juce::Point<int> origin)
{
    gridOrigin_ = origin;
}

void ComboBox::setMenuHeading(juce::String heading)
{
    heading_ = std::move(heading);
}

void ComboBox::setUppercaseText(bool uppercase)
{
    uppercase_ = uppercase;
    rebuildItems();
    sync();
}

void ComboBox::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int ComboBox::selectedIndex() const
{
    for (std::size_t index = 0; index < choices_.size(); ++index)
        if (sameValue(choices_[index].value, model().value))
        {
            // A stored token that is not a number, for example "abc", parses to a choice value. The owner then
            // sends the token as value text, and the box selects no choice.
            const auto& text = model().valueText;
            return text.isEmpty() || text == choices_[index].label ? static_cast<int>(index) : -1;
        }
    return -1;
}

juce::String ComboBox::shownText() const
{
    return box_->getText();
}

ChoiceMenu* ComboBox::openMenu() const noexcept
{
    return popup_ != nullptr && popup_->isOpen() ? &popup_->menu() : nullptr;
}

void ComboBox::rebuildItems()
{
    if (!explicitChoices_)
    {
        choices_.clear();
        const auto count = options_.isEmpty()
                             ? juce::jlimit(1, maximumGeneratedOptions, juce::roundToInt(model().maximum - model().minimum) + 1)
                             : options_.size();
        for (int index = 0; index < count; ++index)
        {
            const auto value = model().minimum + index;
            choices_.push_back({ index < options_.size() ? options_[index] : formatValue(value, 0), value });
        }
    }

    box_->clear(juce::dontSendNotification);
    for (std::size_t index = 0; index < choices_.size(); ++index)
    {
        const auto& label = choices_[index].label;
        box_->addItem(uppercase_ ? label.toUpperCase() : label, static_cast<int>(index) + 1);
        box_->setItemEnabled(static_cast<int>(index) + 1, choices_[index].enabled);
    }
}

void ComboBox::sync()
{
    // A value with no choice shows its stored token and selects no choice, so the box offers no default.
    const auto index = selectedIndex();
    if (index >= 0)
        box_->setSelectedItemIndex(index, juce::dontSendNotification);
    else
        box_->setText(model().valueText.isNotEmpty() ? model().valueText : formatValue(model().value, 3),
                      juce::dontSendNotification);
    box_->setMarker(index >= 0 && style_ == SelectorMenuStyle::List ? choices_[static_cast<std::size_t>(index)].marker
                                                                    : std::nullopt);

    applyModel(*this, *box_, control_, model().valueText.isNotEmpty() ? model().valueText : shownText());
}

void ComboBox::showMenu()
{
    popup_.reset();

    if (open_)
    {
        box_->hidePopup();
        if (control_.acceptsInput())
            open_();
        return;
    }

    if (control_.acceptsInput() && !choices_.empty())
    {
        juce::StringArray labels;
        for (const auto& choice : choices_)
            labels.add(choice.label);

        auto menu = std::make_unique<ChoiceMenu>(style_, labels, selectedIndex());
        menu->setChooseCallback([this](int index) { choose(index); });
        // The open choices are canvas children, so they carry the help of this selector.
        menu->setHelpModel(helpModel());
        // A screen reader reads the selector help on each choice. A disabled choice takes no click and no focus.
        for (auto index = 0; index < menu->choiceCount(); ++index)
        {
            const auto& choice = choices_[static_cast<std::size_t>(index)];
            // A screen reader names the marker, as on a preset browser row.
            const auto description = box_->getDescription();
            menu->choice(index).setDescription(!choice.marker.has_value() || choice.marker->label.isEmpty() ? description
                                               : description.isEmpty()    ? choice.marker->label
                                                                          : choice.marker->label + "\n" + description);
            menu->choice(index).setEnabled(choice.enabled);
            if (choice.marker.has_value())
                menu->setMarker(index, choice.marker);
        }
        if (gridOrigin_)
            menu->setGridOrigin(*gridOrigin_);
        menu->setHeading(heading_);
        const auto area = menuArea_ ? box_->getLocalArea(this, menuArea_()) : juce::Rectangle<int> {};
        popup_ = std::make_unique<SelectorPopup>(*box_, std::move(menu), area);
        // juce::ComboBox marks its menu as active when it asks for a menu. hidePopup clears that mark.
        popup_->setClosedCallback([this] { box_->hidePopup(); });
        if (popup_->isOpen())
            return;
        popup_.reset();
    }

    box_->hidePopup();
}

void ComboBox::choose(int index)
{
    const auto current = selectedIndex();
    if (popup_ != nullptr)
        popup_->close();

    // Choice commands send the stored value. The current choice and a disabled choice send no event.
    if (index >= 0 && index < static_cast<int>(choices_.size()) && index != current
        && choices_[static_cast<std::size_t>(index)].enabled)
        control_.commit(choices_[static_cast<std::size_t>(index)].value);

    sync();
}

void ComboBox::stepChoice(int delta)
{
    const auto count = static_cast<int>(choices_.size());
    if (count == 0)
        return;

    // A step skips each disabled choice and stops at the first and last enabled choices.
    const auto current = selectedIndex();
    auto next = current < 0 ? (delta > 0 ? 0 : count - 1) : current + delta;
    const auto step = delta > 0 ? 1 : -1;
    while (next >= 0 && next < count && !choices_[static_cast<std::size_t>(next)].enabled)
        next += step;
    if (next >= 0 && next < count && next != current)
        control_.commit(choices_[static_cast<std::size_t>(next)].value);

    sync();
}

int ComboBox::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + boxHeight(model()) + errorLineHeight(model());
}

void ComboBox::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, *box_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);
    area.removeFromTop(tokens::space::xs + boxHeight(current));
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void ComboBox::resized()
{
    box_->setBounds(getLocalBounds()
                        .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                        .withHeight(boxHeight(model())));
}

bool ComboBox::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    const auto modifiers = key.getModifiers();

    // Key chords with Ctrl or Alt belong to the app.
    if (modifiers.isCtrlDown() || modifiers.isAltDown() || modifiers.isCommandDown())
        return false;

    // Return and Space open the menu. A control that refuses input also uses the key, so no menu opens.
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::spaceKey)
    {
        showMenu();
        return true;
    }

    // In a list, Down moves to the next item, so Down and Right go to the next choice.
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey
        || code == juce::KeyPress::rightKey)
    {
        if (control_.acceptsInput())
            stepChoice(code == juce::KeyPress::downKey || code == juce::KeyPress::rightKey ? 1 : -1);
        return true;
    }

    // Delete is the keyboard reset. A double-click opens the menu, so it does not reset.
    if (!control_.handleKey(key, 1.0, 1.0))
        return false;

    sync();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> ComboBox::createAccessibilityHandler()
{
    return makePrimitiveAccessibility(*this, control_, [this] { return model().valueText.isNotEmpty() ? model().valueText : shownText(); });
}

std::optional<HelpModel> ComboBox::helpModel() const
{
    return control_.help(model().valueText.isNotEmpty() ? model().valueText : shownText());
}
} // namespace solstice::ui
