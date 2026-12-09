#include "panels/UnsavedDialog.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"

#include <array>
#include <utility>

namespace solstice::ui
{
namespace
{
namespace geometry = tokens::canvas::unsaved;

// The layout contract reads these component properties.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
const juce::Identifier controlKey { "solstice.control" };

juce::Rectangle<int> rect(tokens::canvas::Bounds bounds)
{
    return canvasRectangle(bounds);
}

juce::Rectangle<int> actionsBounds()
{
    return rect(geometry::actions.front()).getUnion(rect(geometry::actions.back()));
}

/** A transparent container at a canvas rectangle. A region area carries the region and side of the layout contract. */
class Area : public juce::Component
{
public:
    explicit Area(bool tile = false) : tile_(tile)
    {
        setInterceptsMouseClicks(tile, true);
    }

    void setRegion(const juce::String& region, const juce::String& side)
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, juce::String::fromUTF8("\xe2\x80\x94"));
        values.set(pageKey, "Unsaved dialog");
    }

    void setCanvas(juce::Rectangle<int> canvas) { canvas_ = canvas; }

    // Puts a child at a canvas rectangle. A child area keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* area = dynamic_cast<Area*>(&child))
            area->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCaption(juce::String text) { caption_ = std::move(text); }

    void paint(juce::Graphics& graphics) override
    {
        if (tile_)
            drawTileFrame(graphics, getLocalBounds().toFloat());
        if (caption_.isNotEmpty())
            drawText(graphics, caption_, getLocalBounds().withTrimmedLeft(tokens::space::sm), tokens::type::sectionTitle);
    }

private:
    bool tile_;
    juce::Rectangle<int> canvas_;
    juce::String caption_;
};

/** Starts the focus on Cancel. Tab keeps the order of the card: Close, Save, Discard, Cancel. */
class Traverser final : public juce::KeyboardFocusTraverser
{
public:
    explicit Traverser(juce::Component& first) : first_(first) {}

    juce::Component* getDefaultComponent(juce::Component*) override { return &first_; }

private:
    juce::Component& first_;
};
} // namespace

struct UnsavedDialog::Parts
{
    Area card;
    Area body { true };
    Area title;
    IconButton close;
    Area messageArea;
    TextLine message { tokens::type::controlLabel, juce::Justification::centred };
    Area actions;
    ActionButton save { "Save", ActionButton::Variant::Primary };
    ActionButton discard { "Discard", ActionButton::Variant::Secondary };
    ActionButton cancel { "Cancel", ActionButton::Variant::Secondary };
    std::array<ActionButton*, 3> buttons { &save, &discard, &cancel };
};

UnsavedDialog::UnsavedDialog() : parts_(std::make_unique<Parts>())
{
    setTitle(titleText);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    auto& parts = *parts_;
    parts.title.setRegion("Title", "Right");
    parts.title.setCaption(titleText);

    IconButtonModel close;
    close.id = "unsaved.close";
    close.label = "Close";
    close.icon = Icon::Close;
    close.framed = false;
    close.compact = true;
    parts.close.setModel(close);
    attachHelp(parts.close, catalogHelp("unsaved.close"));
    parts.close.setEventCallback([this](const ItemEvent&) { choose(UnsavedChoice::Cancel); });
    parts.title.addAndMakeVisible(parts.close);

    parts.messageArea.setRegion("Message", "Center");
    parts.message.setText(messageText);
    parts.message.getProperties().set(controlKey, "Read-only text");
    parts.messageArea.addAndMakeVisible(parts.message);

    parts.actions.setRegion("Actions", "Center");
    constexpr std::array<UnsavedChoice, 3> choices { UnsavedChoice::Save, UnsavedChoice::Discard, UnsavedChoice::Cancel };
    for (std::size_t index = 0; index < choices.size(); ++index)
    {
        auto& button = *parts.buttons[index];
        button.setComponentID("unsaved." + button.getButtonText().toLowerCase());
        attachHelp(button, catalogHelp(button.getComponentID().toStdString()));
        button.getProperties().set(controlKey, "Button");
        button.setCompact(true);
        button.onClick = [this, choice = choices[index]] { choose(choice); };
        parts.actions.addAndMakeVisible(button);
    }

    for (auto* group : { &parts.title, &parts.messageArea, &parts.actions })
        parts.body.addAndMakeVisible(*group);
    parts.card.addAndMakeVisible(parts.body);
    addAndMakeVisible(parts.card);
}

UnsavedDialog::~UnsavedDialog() = default;

void UnsavedDialog::setChoiceCallback(UnsavedChoiceCallback callback)
{
    callback_ = std::move(callback);
}

void UnsavedDialog::choose(UnsavedChoice choice)
{
    // The callback can replace itself, so it runs from a copy.
    if (auto callback = callback_)
        callback(choice);
}

IconButton& UnsavedDialog::closeButton() noexcept
{
    return parts_->close;
}

ActionButton& UnsavedDialog::button(UnsavedChoice choice) noexcept
{
    return *parts_->buttons[static_cast<std::size_t>(choice)];
}

TextLine& UnsavedDialog::message() noexcept
{
    return parts_->message;
}

juce::Component& UnsavedDialog::card() noexcept
{
    return parts_->card;
}

juce::Component& UnsavedDialog::body() noexcept
{
    return parts_->body;
}

std::optional<HelpModel> UnsavedDialog::helpModel() const
{
    return catalogHelp("dialog.unsaved");
}

void UnsavedDialog::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
}

void UnsavedDialog::resized()
{
    auto& parts = *parts_;
    const auto card = rect(geometry::card);
    parts.card.setCanvas(card);
    parts.card.setBounds(card);
    parts.card.place(parts.body, rect(geometry::body));
    parts.body.place(parts.title, rect(geometry::title));
    parts.title.place(parts.close, rect(geometry::close));
    parts.body.place(parts.messageArea, rect(geometry::message));
    parts.messageArea.place(parts.message, rect(geometry::message));
    parts.body.place(parts.actions, actionsBounds());
    for (std::size_t index = 0; index < parts.buttons.size(); ++index)
        parts.actions.place(*parts.buttons[index], rect(geometry::actions[index]));
}

bool UnsavedDialog::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control in the card comes here, because the buttons do not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        choose(UnsavedChoice::Cancel);
        return true;
    }

    return false;
}

std::unique_ptr<juce::ComponentTraverser> UnsavedDialog::createKeyboardFocusTraverser()
{
    return std::make_unique<Traverser>(button(UnsavedChoice::Cancel));
}
} // namespace solstice::ui
