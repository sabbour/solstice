#include "components/SegmentedSelector.h"

namespace solstice::ui
{
namespace
{
// Without labels, each integer in the range gets a segment.
// The limit stops a wrong range from making hundreds of segments.
constexpr int maximumGeneratedOptions { 32 };

int stripHeight(const ControlModel& model)
{
    return model.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}
} // namespace

class SegmentedSelector::Strip final : public juce::Component
{
public:
    explicit Strip(SegmentedSelector& owner) : owner_(owner)
    {
        // The strip takes focus, so the focus ring wraps the segments and not the label.
        setWantsKeyboardFocus(true);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto state = controlState(*this);
        const auto palette = controlPalette(state);
        const auto count = owner_.optionCount();
        const auto selected = owner_.selectedIndex();
        const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
        const auto width = area.getWidth() / static_cast<float>(count);
        const auto& role = owner_.model().compact ? tokens::type::compactButton : tokens::type::button;

        graphics.setColour(palette.field);
        graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
        graphics.setColour(palette.outline);
        graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

        for (int index = 0; index < count; ++index)
        {
            const auto segment = juce::Rectangle<float>(area.getX() + width * static_cast<float>(index), area.getY(),
                                                        width, area.getHeight());
            const auto inner = segment.reduced(static_cast<float>(tokens::space::xs) * 0.5f);

            if (index == selected)
            {
                graphics.setColour(colour(state.enabled ? tokens::colour::selected : tokens::colour::raisedControl));
                graphics.fillRoundedRectangle(inner, tokens::size::controlRadius);
                graphics.setColour(state.invalid ? palette.outline : colour(tokens::colour::caption));
                graphics.drawRoundedRectangle(inner.reduced(tokens::size::hairline * 0.5f),
                                              tokens::size::controlRadius,
                                              tokens::size::hairline);
            }
            // Hover shows only on a control that accepts input.
            else if (index == hovered_ && owner_.control_.acceptsInput())
            {
                graphics.setColour(colour(tokens::colour::raisedControl));
                graphics.fillRoundedRectangle(inner, tokens::size::controlRadius);
            }

            // No separator touches the selected segment, so its outline stays clear.
            if (index > 0 && index != selected && index - 1 != selected)
            {
                graphics.setColour(colour(tokens::colour::hairline));
                graphics.fillRect(juce::Rectangle<float>(segment.getX(), inner.getY() + static_cast<float>(tokens::space::xs),
                                                         tokens::size::hairline,
                                                         inner.getHeight() - static_cast<float>(tokens::space::sm)));
            }

            drawText(graphics, owner_.optionText(index), segment.getSmallestIntegerContainer(), role,
                     index == selected ? palette.ink : palette.labelInk, juce::Justification::centred);
        }
    }

    void mouseMove(const juce::MouseEvent& event) override { setHovered(indexAt(event.position.x)); }
    void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        // The first click already selects a segment, so a double-click does not reset. Delete is the reset.
        owner_.select(indexAt(event.position.x));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return makeValueAccessibility(*this, owner_.control_,
                                      [this] { return owner_.optionText(owner_.selectedIndex()); }, 1.0);
    }

private:
    int indexAt(float x) const
    {
        const auto count = owner_.optionCount();
        const auto index = static_cast<int>(x * static_cast<float>(count) / static_cast<float>(juce::jmax(1, getWidth())));
        return juce::jlimit(0, count - 1, index);
    }

    void setHovered(int index)
    {
        if (hovered_ != index)
        {
            hovered_ = index;
            repaint();
        }
    }

    SegmentedSelector& owner_;
    int hovered_ { -1 };
};

SegmentedSelector::SegmentedSelector()
    : strip_(std::make_unique<Strip>(*this))
{
    keys_ = std::make_unique<KeyForwarder>(*strip_, *this);
    addAndMakeVisible(*strip_);
    setModel({});
}

SegmentedSelector::~SegmentedSelector()
{
    keys_.reset();
}

void SegmentedSelector::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    sync();
    resized();
}

void SegmentedSelector::setOptions(juce::StringArray options)
{
    options_ = std::move(options);
    sync();
}

void SegmentedSelector::keepFocusOnClick()
{
    setMouseClickGrabsKeyboardFocus(false);
    strip_->setMouseClickGrabsKeyboardFocus(false);
}

void SegmentedSelector::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int SegmentedSelector::optionCount() const
{
    if (!options_.isEmpty())
        return options_.size();

    const auto span = juce::roundToInt(model().maximum - model().minimum);
    return juce::jlimit(1, maximumGeneratedOptions, span + 1);
}

int SegmentedSelector::selectedIndex() const
{
    return juce::jlimit(0, optionCount() - 1, juce::roundToInt(model().value - model().minimum));
}

juce::String SegmentedSelector::optionText(int index) const
{
    if (index >= 0 && index < options_.size())
        return options_[index];

    return formatValue(model().minimum + index, 0);
}

void SegmentedSelector::select(int index)
{
    // A click on the selected segment sends nothing.
    if (index != selectedIndex())
        control_.commit(model().minimum + index);

    sync();
}

void SegmentedSelector::sync()
{
    applyModel(*this, *strip_, control_,
               model().valueText.isNotEmpty() ? model().valueText : optionText(selectedIndex()));
    strip_->repaint();
}

int SegmentedSelector::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + stripHeight(model()) + errorLineHeight(model());
}

void SegmentedSelector::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, *strip_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);
    area.removeFromTop(tokens::space::xs + stripHeight(current));
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void SegmentedSelector::resized()
{
    strip_->setBounds(getLocalBounds()
                          .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                          .withHeight(stripHeight(model())));
}

bool SegmentedSelector::keyPressed(const juce::KeyPress& key)
{
    // A discrete control steps by one option. Shift gives the same step.
    if (!control_.handleKey(key, 1.0, 1.0))
        return false;

    sync();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> SegmentedSelector::createAccessibilityHandler()
{
    return makePrimitiveAccessibility(*this, control_, [this] { return model().valueText.isNotEmpty() ? model().valueText : optionText(selectedIndex()); });
}

std::optional<HelpModel> SegmentedSelector::helpModel() const
{
    return control_.help(model().valueText.isNotEmpty() ? model().valueText : optionText(selectedIndex()));
}
} // namespace solstice::ui
