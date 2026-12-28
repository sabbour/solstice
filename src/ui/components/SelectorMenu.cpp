#include "components/SelectorMenu.h"

#include "components/Icons.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
namespace editor = tokens::editor;

constexpr int padding { tokens::space::xs };
constexpr int samples { 48 };

int waveButtonHeight()
{
    return tokens::size::controlHeight + tokens::space::sm;
}

int waveIconWidth()
{
    return tokens::size::controlColumn;
}

// A schematic response for each filter family. The tile only names the shape, so the curves need no filter math.
float filterIconLevel(const juce::String& label, float x)
{
    const auto steep = label.endsWith("24") ? 2.0f : 1.0f;
    const auto bump = [](float centre, float width, float position)
    { return std::exp(-std::pow((position - centre) / width, 2.0f)); };
    const auto top = 0.3f;
    const auto bottom = 0.85f;
    const auto span = bottom - top;
    // The state-variable types get a resonance peak at the corner.
    const auto peak = label.startsWith("SV") ? 0.15f : 0.0f;

    if (label.contains("LP"))
        return juce::jlimit(0.05f, bottom, top - peak * bump(0.55f, 0.06f, x)
                                               + span * juce::jlimit(0.0f, 1.0f, (x - 0.55f) * 2.5f * steep));
    if (label.contains("HP"))
        return juce::jlimit(0.05f, bottom, top - peak * bump(0.45f, 0.06f, x)
                                               + span * juce::jlimit(0.0f, 1.0f, (0.45f - x) * 2.5f * steep));
    if (label.contains("BP"))
        return bottom - (span + peak) * bump(0.5f, label.endsWith("24") ? 0.1f : 0.15f, x);
    if (label == "NOTCH")
        return top + span * bump(0.5f, 0.06f, x);
    if (label == "COMB")
        return top + span * 0.5f * (1.0f - std::cos(x * juce::MathConstants<float>::twoPi * 4.0f));
    if (label == "SATURATION")
        return 0.5f - 0.35f * std::tanh((x - 0.5f) * 6.0f);
    if (label == "WAVEFOLDER")
        return 0.5f - 0.35f * std::sin(2.5f * std::sin(x * juce::MathConstants<float>::twoPi));
    return 0.5f;
}

// Two cycles of each LFO wave. The random waves use a fixed table, so the icon is the same at each draw.
float waveIconLevel(const juce::String& label, float x)
{
    static constexpr float table[] { 0.2f, -0.7f, 0.8f, -0.1f, 0.5f, -0.8f, 0.4f, -0.3f, 0.2f };
    const auto cycle = x * 2.0f - std::floor(x * 2.0f);

    if (label == "Square")
        return cycle < 0.5f ? 1.0f : -1.0f;
    if (label == "Rising Sawtooth")
        return cycle * 2.0f - 1.0f;
    if (label == "Falling Sawtooth")
        return 1.0f - cycle * 2.0f;
    if (label == "Sine")
        return std::sin(cycle * juce::MathConstants<float>::twoPi);
    if (label == "Triangle")
        return 1.0f - 4.0f * std::abs(cycle - 0.5f);

    const auto position = x * 8.0f;
    const auto index = juce::jlimit(0, 7, static_cast<int>(position));
    if (label == "Random SH")
        return table[index];
    if (label == "Random")
    {
        const auto t = 0.5f - 0.5f * std::cos((position - static_cast<float>(index)) * juce::MathConstants<float>::pi);
        return table[index] + (table[index + 1] - table[index]) * t;
    }
    return 0.0f;
}

juce::Path iconPath(SelectorMenuStyle style, const juce::String& label, juce::Rectangle<float> area)
{
    juce::Path path;
    for (int index = 0; index < samples; ++index)
    {
        const auto x = static_cast<float>(index) / (samples - 1);
        const auto level = style == SelectorMenuStyle::FilterGrid ? filterIconLevel(label, x)
                                                                  : 0.5f - 0.5f * waveIconLevel(label, x);
        const juce::Point<float> point { area.getX() + x * area.getWidth(), area.getY() + level * area.getHeight() };
        if (index == 0)
            path.startNewSubPath(point);
        else
            path.lineTo(point);
    }
    return path;
}
} // namespace

// One choice. A list choice is a menu item, a grid choice is a filter tile, and a wave choice is a waveform button.
class ChoiceMenu::Choice final : public juce::Button
{
public:
    Choice(ChoiceMenu& owner, int index, const juce::String& label, bool selected)
        : juce::Button(label), owner_(owner), index_(index)
    {
        setTitle(label);
        setWantsKeyboardFocus(true);
        setToggleable(true);
        setToggleState(selected, juce::dontSendNotification);
        onClick = [this] { owner_.choose(index_); };
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        return owner_.handleChoiceKey(index_, key);
    }

    void paintButton(juce::Graphics& graphics, bool highlighted, bool down) override
    {
        const auto selected = getToggleState();
        const auto area = getLocalBounds().toFloat();
        const auto ink = colour(!isEnabled() ? tokens::colour::disabledInk
                                : selected   ? tokens::colour::primaryInk
                                             : tokens::colour::secondaryInk);
        const auto fill = selected ? tokens::colour::selected
                                   : (highlighted || down ? tokens::colour::raisedControl : tokens::colour::controlWell);

        switch (owner_.style())
        {
            case SelectorMenuStyle::List:
            {
                if (selected || highlighted || down)
                {
                    graphics.setColour(colour(fill));
                    graphics.fillRect(area);
                }
                paintMark(graphics, area);
                auto textArea = getLocalBounds().withTrimmedLeft(tokens::space::sm).withTrimmedRight(tokens::space::xs);
                textArea.removeFromRight(tokens::size::compactIcon + tokens::space::xs);
                if (const auto& marker = owner_.markers_[static_cast<std::size_t>(index_)]; marker.has_value())
                {
                    // The icon has the size and the colour of the preset browser row marker.
                    const auto size = tokens::size::icon;
                    drawIcon(graphics, marker->icon,
                             textArea.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(),
                             colour(isEnabled() ? marker->colour : tokens::colour::disabledInk));
                    textArea.removeFromLeft(tokens::space::sm);
                }
                if (const auto& detail = owner_.details_[static_cast<std::size_t>(index_)]; detail.isNotEmpty())
                {
                    const auto width = static_cast<int>(std::ceil(textWidth(detail, tokens::type::caption)));
                    drawText(graphics, detail, textArea.removeFromRight(width), tokens::type::caption,
                             colour(tokens::colour::caption), juce::Justification::centredRight);
                    textArea.removeFromRight(tokens::space::md);
                }
                drawText(graphics, getButtonText(), textArea, tokens::type::controlValue, ink);
                return;
            }
            case SelectorMenuStyle::FilterGrid:
            {
                paintFrame(graphics, area, fill, selected);
                auto inner = getLocalBounds().reduced(tokens::space::sm, tokens::space::xs);
                const auto label = inner.removeFromBottom(tokens::type::caption.lineHeight);
                inner.removeFromBottom(tokens::space::xs);
                strokeIcon(graphics, inner.toFloat(), ink);
                drawText(graphics, getButtonText(), label, tokens::type::caption, ink, juce::Justification::centred);
                return;
            }
            case SelectorMenuStyle::Waveforms:
            {
                paintFrame(graphics, area, fill, selected);
                auto inner = getLocalBounds().reduced(tokens::space::md, tokens::space::sm);
                strokeIcon(graphics, inner.removeFromLeft(waveIconWidth()).toFloat(), ink);
                inner.removeFromLeft(tokens::space::lg);
                const auto check = inner.removeFromRight(tokens::size::compactIcon);
                if (selected)
                    drawIcon(graphics, Icon::Check, check.toFloat(), colour(tokens::colour::focus));
                drawText(graphics, getButtonText(), inner, tokens::type::controlValue, ink);
                return;
            }
            case SelectorMenuStyle::EffectGrid:
            {
                paintFrame(graphics, area, fill, selected);
                auto inner = getLocalBounds().reduced(tokens::space::sm, tokens::space::xs);
                const auto& marker = owner_.markers_[static_cast<std::size_t>(index_)];
                if (!marker.has_value())
                {
                    drawText(graphics, getButtonText().toUpperCase(), inner, tokens::type::caption, ink,
                             juce::Justification::centred);
                    return;
                }
                const auto label = inner.removeFromBottom(tokens::type::caption.lineHeight);
                inner.removeFromBottom(tokens::space::xs);
                const auto size = editor::effectTileIcon;
                drawIcon(graphics, marker->icon, inner.withSizeKeepingCentre(size, size).toFloat(), ink);
                drawText(graphics, getButtonText().toUpperCase(), label, tokens::type::caption, ink,
                         juce::Justification::centred);
                return;
            }
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        // A list choice is a menu item. A tile and a waveform button are buttons. Each reports its checked state.
        class Handler final : public juce::AccessibilityHandler
        {
        public:
            Handler(Choice& choice, juce::AccessibilityRole role)
                : juce::AccessibilityHandler(choice,
                                             role,
                                             juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                                                    [&choice] { choice.triggerClick(); })),
                  choice_(choice)
            {
            }

            juce::AccessibleState getCurrentState() const override
            {
                const auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
                return choice_.getToggleState() ? state.withChecked() : state;
            }

        private:
            Choice& choice_;
        };

        return std::make_unique<Handler>(*this, owner_.style() == SelectorMenuStyle::List
                                                    ? juce::AccessibilityRole::menuItem
                                                    : juce::AccessibilityRole::button);
    }

private:
    // The selected list row has an accent bar at the left and a check at the right.
    void paintMark(juce::Graphics& graphics, juce::Rectangle<float> area) const
    {
        if (!getToggleState())
            return;

        graphics.setColour(colour(tokens::colour::focus));
        graphics.fillRect(area.withWidth(tokens::size::indicatorWidth));
        const auto check = area.removeFromRight(static_cast<float>(tokens::size::compactIcon + tokens::space::sm))
                               .withTrimmedRight(static_cast<float>(tokens::space::sm));
        drawIcon(graphics, Icon::Check, check, colour(tokens::colour::focus));
    }

    static void paintFrame(juce::Graphics& graphics, juce::Rectangle<float> area, std::uint32_t fill, bool selected)
    {
        const auto frame = area.reduced(tokens::size::hairline * 0.5f);
        graphics.setColour(colour(fill));
        graphics.fillRoundedRectangle(frame, tokens::size::controlRadius);
        graphics.setColour(colour(selected ? tokens::colour::focus : tokens::colour::hairline));
        graphics.drawRoundedRectangle(frame, tokens::size::controlRadius, tokens::size::hairline);
    }

    void strokeIcon(juce::Graphics& graphics, juce::Rectangle<float> area, juce::Colour ink) const
    {
        graphics.setColour(ink);
        graphics.strokePath(iconPath(owner_.style(), getButtonText(), area),
                            juce::PathStrokeType(tokens::size::indicatorWidth * 0.75f));
    }

    ChoiceMenu& owner_;
    int index_;
};

ChoiceMenu::ChoiceMenu(SelectorMenuStyle style, const juce::StringArray& labels, int selected)
    : style_(style),
      selected_(selected >= 0 && selected < labels.size() ? selected : -1),
      gridOrigin_(padding, padding),
      scroll_(content_, [this](int width) { return contentHeight(width); })
{
    // The canvas tests and the help shell find an open menu by this name, the same name as a JUCE menu window.
    setName("menu");
    setWantsKeyboardFocus(false);
    addAndMakeVisible(scroll_);
    for (int index = 0; index < labels.size(); ++index)
    {
        choices_.push_back(std::make_unique<Choice>(*this, index, labels[index], index == selected_));
        content_.addAndMakeVisible(*choices_.back());
    }
    details_.resize(choices_.size());
    markers_.resize(choices_.size());
}

ChoiceMenu::~ChoiceMenu() = default;

void ChoiceMenu::setChooseCallback(std::function<void(int)> callback)
{
    chooseCallback_ = std::move(callback);
}

void ChoiceMenu::setDismissCallback(std::function<void()> callback)
{
    dismissCallback_ = std::move(callback);
}

juce::Button& ChoiceMenu::choice(int index) const
{
    return *choices_.at(static_cast<std::size_t>(index));
}

void ChoiceMenu::setSelectedIndex(int index)
{
    selected_ = index >= 0 && index < choiceCount() ? index : -1;
    for (int choiceIndex = 0; choiceIndex < choiceCount(); ++choiceIndex)
        choice(choiceIndex).setToggleState(choiceIndex == selected_, juce::dontSendNotification);
}

void ChoiceMenu::setDetail(int index, const juce::String& detail)
{
    details_.at(static_cast<std::size_t>(index)) = detail;
    choice(index).repaint();
}

void ChoiceMenu::setMarker(int index, std::optional<RowMarker> marker)
{
    markers_.at(static_cast<std::size_t>(index)) = std::move(marker);
    choice(index).repaint();
}

int ChoiceMenu::preferredWidth(int gridColumns) const
{
    if (isGrid())
        return padding * 2 + editor::filterTileStepX * (juce::jmax(1, gridColumns) - 1) + editor::filterTileWidth;

    auto widest = 0.0f;
    for (std::size_t index = 0; index < choices_.size(); ++index)
    {
        auto width = textWidth(choices_[index]->getButtonText(), tokens::type::controlValue);
        if (details_[index].isNotEmpty())
            width += static_cast<float>(tokens::space::md) + std::ceil(textWidth(details_[index], tokens::type::caption));
        if (markers_[index].has_value())
            width += static_cast<float>(tokens::size::icon + tokens::space::sm);
        widest = juce::jmax(widest, width);
    }
    const auto textSpan = static_cast<int>(std::ceil(widest));

    if (style_ == SelectorMenuStyle::Waveforms)
        return padding * 2 + tokens::space::md * 2 + waveIconWidth() + tokens::space::lg + textSpan + tokens::space::lg
             + tokens::size::compactIcon;

    // A list that scrolls gives the width of the scroll bar to the bar, so the labels keep their width.
    const auto bar = contentHeight(0) > editor::menuMaxHeight ? scroll_.getScrollBarThickness() : 0;
    return padding * 2 + tokens::space::sm * 2 + textSpan + tokens::space::xs + tokens::size::compactIcon + bar;
}

void ChoiceMenu::setGridOrigin(juce::Point<int> origin)
{
    gridOrigin_ = origin;
    resized();
}

void ChoiceMenu::setHeading(const juce::String& heading)
{
    heading_ = heading;
    repaint();
}

bool ChoiceMenu::isGrid() const noexcept
{
    return style_ == SelectorMenuStyle::FilterGrid || style_ == SelectorMenuStyle::EffectGrid;
}

int ChoiceMenu::columns(int width) const
{
    if (!isGrid())
        return 1;

    const auto gap = editor::filterTileStepX - editor::filterTileWidth;
    return juce::jmax(1, (width - gridOrigin_.x - padding + gap) / editor::filterTileStepX);
}

juce::Rectangle<int> ChoiceMenu::choiceBounds(int index, int width) const
{
    switch (style_)
    {
        case SelectorMenuStyle::List:
            return { padding, padding + index * editor::menuRowHeight, width - padding * 2, editor::menuRowHeight };
        case SelectorMenuStyle::FilterGrid:
        case SelectorMenuStyle::EffectGrid:
        {
            const auto count = columns(width);
            const auto column = index % count;
            // The last effect tile, EMPTY, fills the rest of its row.
            const auto span = style_ == SelectorMenuStyle::EffectGrid && index == choiceCount() - 1 ? count - column : 1;
            return { gridOrigin_.x + column * editor::filterTileStepX,
                     gridOrigin_.y + (index / count) * editor::filterTileStepY,
                     editor::filterTileWidth + (span - 1) * editor::filterTileStepX,
                     editor::filterTileHeight };
        }
        case SelectorMenuStyle::Waveforms:
            break;
    }

    return { padding, padding + index * (waveButtonHeight() + tokens::space::xs), width - padding * 2,
             waveButtonHeight() };
}

int ChoiceMenu::contentHeight(int width) const
{
    return choices_.empty() ? padding * 2 : choiceBounds(choiceCount() - 1, width).getBottom() + padding;
}

int ChoiceMenu::preferredHeight(int width) const
{
    return juce::jmin(contentHeight(width), editor::menuMaxHeight);
}

void ChoiceMenu::showChoice(int index)
{
    // The view moves the smallest distance that shows the choice and the menu padding around it.
    const auto area = choice(index).getBounds().expanded(0, padding);
    const auto view = scroll_.getViewArea();
    auto top = view.getY();
    if (area.getY() < top)
        top = area.getY();
    else if (area.getBottom() > view.getBottom())
        top = area.getBottom() - view.getHeight();
    scroll_.setViewPosition(view.getX(), top);
}

void ChoiceMenu::focusSelected()
{
    // A disabled choice takes no focus, so the focus goes to the first enabled choice.
    auto index = juce::jmax(0, selected_);
    if (index < choiceCount() && !choice(index).isEnabled())
        for (index = 0; index < choiceCount() && !choice(index).isEnabled(); ++index) {}
    if (index < choiceCount())
    {
        showChoice(index);
        choice(index).grabKeyboardFocus();
    }
}

void ChoiceMenu::paint(juce::Graphics& graphics)
{
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f),
                                  tokens::size::controlRadius);
    if (heading_.isNotEmpty())
    {
        // The title sits in the space above the first tile, aligned with the left tile edge.
        const juce::Rectangle<int> area { gridOrigin_.x, 0, getWidth() - gridOrigin_.x * 2, gridOrigin_.y };
        drawText(graphics, heading_, area, tokens::type::compactButton, colour(tokens::colour::secondaryInk),
                 juce::Justification::centredLeft);
    }
}

void ChoiceMenu::paintOverChildren(juce::Graphics& graphics)
{
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f),
                                  tokens::size::controlRadius,
                                  tokens::size::hairline);
}

void ChoiceMenu::resized()
{
    // The scroll view sizes the content. The choices then use the content width, which leaves room for a scroll bar.
    scroll_.setBounds(getLocalBounds());
    scroll_.relayout();
    for (int index = 0; index < choiceCount(); ++index)
        choice(index).setBounds(choiceBounds(index, content_.getWidth()));
}

bool ChoiceMenu::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (dismissCallback_)
            dismissCallback_();
        return true;
    }
    return false;
}

bool ChoiceMenu::handleChoiceKey(int index, const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::spaceKey)
    {
        choose(index);
        return true;
    }

    const auto row = columns(content_.getWidth());
    auto next = index;
    if (code == juce::KeyPress::upKey)
        next -= row;
    else if (code == juce::KeyPress::downKey)
    {
        next += row;
        // A short last row has no choice under some tiles. Down then goes to the last choice.
        if (next >= choiceCount() && index / row < (choiceCount() - 1) / row)
            next = choiceCount() - 1;
    }
    else if (code == juce::KeyPress::leftKey)
        next -= 1;
    else if (code == juce::KeyPress::rightKey)
        next += 1;
    else if (code == juce::KeyPress::tabKey)
        next += key.getModifiers().isShiftDown() ? -1 : 1;
    else
        return keyPressed(key);

    // The focus skips a disabled choice and stops at the first and last choices. Tab stays inside the open menu.
    const auto step = next - index;
    while (step != 0 && next >= 0 && next < choiceCount() && !choice(next).isEnabled())
        next += step;
    if (next >= 0 && next < choiceCount())
    {
        showChoice(next);
        choice(next).grabKeyboardFocus();
    }
    return true;
}

void ChoiceMenu::choose(int index)
{
    if (chooseCallback_)
        chooseCallback_(index);
}

// The layer under an open overlay. A click on it closes the overlay and goes nowhere else.
class OverlayPopup::Layer final : public juce::Component
{
public:
    explicit Layer(OverlayPopup& owner) : owner_(owner)
    {
        setName("menu layer");
        setWantsKeyboardFocus(false);
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        owner_.close();
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return createIgnoredAccessibilityHandler(*this);
    }

private:
    OverlayPopup& owner_;
};

juce::Component* OverlayPopup::parentFor(juce::Component& opener)
{
    if (auto* lookAndFeel = dynamic_cast<SolsticeLookAndFeel*>(&opener.getLookAndFeel()))
        if (auto* parent = lookAndFeel->menuParent(); parent != nullptr && parent->isParentOf(&opener))
            return parent;

    return opener.getTopLevelComponent();
}

OverlayPopup::OverlayPopup(juce::Component& opener, std::unique_ptr<juce::Component> content,
                           const std::function<juce::Rectangle<int>(juce::Component&)>& place)
    : opener_(&opener), parent_(parentFor(opener)), layer_(std::make_unique<Layer>(*this)), content_(std::move(content))
{
    if (parent_ == nullptr)
        return;

    auto& parent = *parent_;
    auto bounds = place ? place(parent) : juce::Rectangle<int> {};
    if (bounds.isEmpty())
    {
        // With no area, the overlay keeps its size and opens under the opener.
        const auto anchor = parent.getLocalArea(&opener, opener.getLocalBounds());
        bounds = content_->getLocalBounds().withPosition(anchor.getBottomLeft());
    }
    bounds = bounds.constrainedWithin(parent.getLocalBounds());

    layer_->setBounds(parent.getLocalBounds());
    content_->setBounds(bounds);
    for (auto* component : { static_cast<juce::Component*>(layer_.get()), content_.get() })
    {
        component->setAlwaysOnTop(true);
        parent.addAndMakeVisible(*component);
        component->toFront(false);
    }

    open_ = true;
}

OverlayPopup::~OverlayPopup()
{
    remove();
}

void OverlayPopup::setClosedCallback(std::function<void()> callback)
{
    closed_ = std::move(callback);
}

void OverlayPopup::remove()
{
    open_ = false;
    for (auto* component : { static_cast<juce::Component*>(layer_.get()), content_.get() })
        if (auto* parent = component->getParentComponent())
            parent->removeChildComponent(component);
}

void OverlayPopup::close()
{
    if (!open_)
        return;

    remove();
    if (opener_ != nullptr && opener_->isShowing())
        opener_->grabKeyboardFocus();
    if (closed_)
        closed_();
}

SelectorPopup::SelectorPopup(juce::Component& opener, std::unique_ptr<ChoiceMenu> menu, juce::Rectangle<int> area)
    : menu_(menu.get())
{
    menu_->setDismissCallback([this] { close(); });
    auto* shown = menu_;
    const auto place = [&opener, shown, area](juce::Component& parent)
    {
        if (!area.isEmpty())
            return parent.getLocalArea(&opener, area);

        const auto anchor = parent.getLocalArea(&opener, opener.getLocalBounds());
        const auto width = juce::jmin(parent.getWidth(),
                                      juce::jmax(shown->preferredWidth(),
                                                 shown->style() == SelectorMenuStyle::List ? anchor.getWidth() : 0));
        const auto height = juce::jmin(parent.getHeight(), shown->preferredHeight(width));

        // The menu opens under the opener. If it does not fit there, it opens above. It stays inside the parent.
        auto y = anchor.getBottom();
        if (y + height > parent.getHeight() && anchor.getY() - height >= 0)
            y = anchor.getY() - height;
        y = juce::jlimit(0, juce::jmax(0, parent.getHeight() - height), y);
        const auto x = juce::jlimit(0, juce::jmax(0, parent.getWidth() - width), anchor.getX());
        return juce::Rectangle<int> { x, y, width, height };
    };
    overlay_ = std::make_unique<OverlayPopup>(opener, std::move(menu), place);
    if (overlay_->isOpen())
        menu_->focusSelected();
}

SelectorPopup::~SelectorPopup() = default;

void SelectorPopup::setClosedCallback(std::function<void()> callback)
{
    overlay_->setClosedCallback(std::move(callback));
}

void SelectorPopup::close()
{
    overlay_->close();
}
} // namespace solstice::ui
