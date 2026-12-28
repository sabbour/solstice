#pragma once

#include "components/SelectorMenu.h"
#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * Selector: a discrete value control with a closed box and an open choice
 * menu. It shows the label, the box with the shown choice, and the error
 * text. Each choice has a stored value. setChoices sets the stored values.
 * setOptions makes the values the model minimum plus the option index.
 *
 * - A click, Return, or Space opens a ChoiceMenu in the menu style, as a
 *   canvas overlay next to the box. One click on a choice sends Commit with
 *   the stored value of the choice and closes the menu. A click on the
 *   current choice or outside the menu, and Escape, close the menu with no
 *   event.
 * - Up and Down step through the choices without the menu and send Commit.
 *   They stop at the first and last choices. Left and Right do the same.
 * - A disabled choice shows in the disabled ink in the open menu. It takes no
 *   click and no focus, and a step goes past it. A stored value can select a
 *   disabled choice, and the box then shows it.
 * - Delete sends Reset.
 * - A model value that matches no choice shows the model value text, the
 *   stored token, and selects no choice. Down then goes to the first choice,
 *   and Up goes to the last choice.
 *
 * Its parent owns it. It owns its open menu. Construct, update, and use it on
 * the JUCE message thread. A disabled, read-only, or busy model shows the
 * same box and its value text, opens no menu, and sends no event. It does
 * not store the committed value. The owner sends a new model. It cannot fail
 * and writes no disk state.
 */
class ComboBox final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    ComboBox();
    /** Closes an open menu. */
    ~ComboBox() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Sets the option labels. The value of each option is the model minimum plus its index. If the list is empty, each integer of the range is an option. */
    void setOptions(juce::StringArray options);
    /** Sets the choices with their stored values, in menu order. */
    void setChoices(std::vector<SelectorChoice> choices);
    /** Sets the open view. The default is List. */
    void setMenuStyle(SelectorMenuStyle style);
    /** Returns the open view style. */
    SelectorMenuStyle menuStyle() const noexcept { return style_; }
    /**
     * Sets the function that gives the menu rectangle in the coordinates of
     * this box when the menu opens. An empty function or an empty rectangle
     * opens the menu next to the box. The function must not delete the box.
     */
    void setMenuArea(std::function<juce::Rectangle<int>()> area);
    /**
     * Sets the function that opens the view of an owner in place of the
     * choice menu, for example the source content browser. A click, Return,
     * or Space then calls it if the model accepts input. The Up, Down, Left,
     * and Right steps do not change. An empty function opens the choice menu.
     * The function must not delete the box.
     */
    void setOpenCallback(std::function<void()> open);
    /** Sets the first filter tile position in the open menu. See ChoiceMenu::setGridOrigin. */
    void setMenuGridOrigin(juce::Point<int> origin);
    /** Sets the title of the open menu. See ChoiceMenu::setHeading. The default is empty. */
    void setMenuHeading(juce::String heading);
    /** Shows the closed box text in upper case. The menu keeps the choice labels. The default is false. */
    void setUppercaseText(bool uppercase);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** Returns the choices in menu order. */
    const std::vector<SelectorChoice>& choices() const noexcept { return choices_; }
    /** Returns the index of the choice with the model value, or -1 if no choice has that value. A model value text that differs from the label of that choice also gives -1. */
    int selectedIndex() const;
    /** Returns the text of the closed box. */
    juce::String shownText() const;
    /** Opens the menu, the same as a click. A model that refuses input opens no menu. */
    void showMenu();
    /** Returns the open menu, or nullptr. */
    ChoiceMenu* openMenu() const noexcept;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Handles the value keys. JUCE and the inner box call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The inner box holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    class Box;

    void choose(int index);
    void stepChoice(int delta);
    void rebuildItems();
    void sync();

    ValueControl control_;
    std::vector<SelectorChoice> choices_;
    juce::StringArray options_;
    bool explicitChoices_ { false };
    SelectorMenuStyle style_ { SelectorMenuStyle::List };
    std::function<juce::Rectangle<int>()> menuArea_;
    std::function<void()> open_;
    std::optional<juce::Point<int>> gridOrigin_;
    juce::String heading_;
    bool uppercase_ { false };
    std::unique_ptr<Box> box_;
    std::unique_ptr<KeyForwarder> keys_;
    std::unique_ptr<SelectorPopup> popup_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ComboBox)
};
} // namespace solstice::ui
