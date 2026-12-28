#pragma once

#include "components/HelpModel.h"
#include "components/ScrollPanel.h"
#include "components/WorkflowModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * The open view of a selector. List gives one menu item for each choice.
 * FilterGrid gives one filter tile with a response icon for each choice.
 * Waveforms gives one waveform button for each choice. EffectGrid gives one
 * effect tile with the marker icon over the label in upper case for each
 * choice, and the last tile fills the rest of its row. Any thread can read
 * the values. Conversion cannot fail.
 */
enum class SelectorMenuStyle
{
    List,
    FilterGrid,
    Waveforms,
    EffectGrid
};

/**
 * One choice of a selector: the visible label and the stored value that a
 * choice command sends. A choice that is not enabled shows in the disabled
 * ink, takes no focus, and sends no choice command. A List choice with a
 * marker shows its icon before the label, in the open menu and in the closed
 * box. An EffectGrid choice shows its marker icon over the label. Plain data. Any thread can make or copy it. Copy can throw an
 * allocation exception.
 */
struct SelectorChoice
{
    juce::String label;
    double value { 0.0 };
    bool enabled { true };
    std::optional<RowMarker> marker; // icon before the label. No marker shows no icon.
};

/**
 * The open choices of a selector in choice order. It shows the selected
 * choice with the accent mark and a check. One click on a choice calls the
 * choose callback with the choice index. Up and Down move the focus through
 * the choices and stop at the first and last choices. A grid also uses Left
 * and Right. Down from a row above the last row goes to the last choice if
 * the choice under the focus is missing. Return or Space on a focused choice chooses it. Escape
 * calls the dismiss callback. The component name is "menu". The opener sets
 * the help of its control, so each choice shows the help of the selector.
 * The choices are in an inner scroll view. A menu with more choices than
 * its height holds shows a vertical scroll bar. Each focus move scrolls the
 * focused choice into view. preferredHeight is not more than the
 * menuMaxHeight token.
 *
 * Its owner is a SelectorPopup or a gallery fixture. The menu owns its choice
 * buttons and the scroll view. Construct and use it on the JUCE message
 * thread. A callback must not delete the menu. It cannot fail and writes no
 * disk state.
 */
class ChoiceMenu final : public juce::Component, public SettableHelpTarget
{
public:
    /** Copies the labels. selected is the index of the current choice, or -1 if the value matches no choice. */
    ChoiceMenu(SelectorMenuStyle style, const juce::StringArray& labels, int selected);
    /** Destruction cannot fail. */
    ~ChoiceMenu() override;

    /** Sets the callback for a chosen choice index. */
    void setChooseCallback(std::function<void(int)> callback);
    /** Sets the callback for Escape. */
    void setDismissCallback(std::function<void()> callback);

    /** Returns the style. */
    SelectorMenuStyle style() const noexcept { return style_; }
    /** Returns the count of choices. */
    int choiceCount() const noexcept { return static_cast<int>(choices_.size()); }
    /** Returns the button of a choice. The index must be less than choiceCount. */
    juce::Button& choice(int index) const;
    /** Returns the selected index, or -1. */
    int selectedIndex() const noexcept { return selected_; }
    /** Moves the accent mark and the check to a choice. -1 or an index out of range clears them. */
    void setSelectedIndex(int index);
    /**
     * List style: sets a second text of a choice, for example the reason why
     * the choice is not available. It shows right of the label in the caption
     * ink and adds to preferredWidth. The index must be less than choiceCount.
     */
    void setDetail(int index, const juce::String& detail);
    /**
     * List style: sets the icon before the label of a choice and adds the
     * icon width to preferredWidth. EffectGrid style: sets the icon over the
     * label. The index must be less than choiceCount.
     */
    void setMarker(int index, std::optional<RowMarker> marker);

    /**
     * Sets the top-left corner of the first grid tile, in menu coordinates.
     * The other tiles follow at the tile steps of Tokens.h. The default is the
     * menu padding. The List and Waveforms styles ignore it.
     */
    void setGridOrigin(juce::Point<int> origin);
    /**
     * Sets the title text at the top-left of the menu, above the first grid
     * tile. Give the title room with setGridOrigin. An empty text shows no
     * title. The default is empty.
     */
    void setHeading(const juce::String& heading);
    /** Returns the title text. */
    const juce::String& heading() const noexcept { return heading_; }

    /** Returns the width that shows each label in full. A grid gets the count of tiles in a row. */
    int preferredWidth(int gridColumns = 3) const;
    /**
     * Returns the height for a width, not more than the menuMaxHeight token.
     * A grid puts as many tiles in a row as the width holds.
     */
    int preferredHeight(int width) const;
    /** Scrolls the selected choice, or the first enabled choice, into view and gives it the keyboard focus. */
    void focusSelected();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Draws the menu outline over a scrolled choice. JUCE calls it on the message thread. It cannot fail. */
    void paintOverChildren(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Handles Escape. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Choice;

    bool isGrid() const noexcept;
    int columns(int width) const;
    juce::Rectangle<int> choiceBounds(int index, int width) const;
    int contentHeight(int width) const;
    void showChoice(int index);
    bool handleChoiceKey(int index, const juce::KeyPress& key);
    void choose(int index);

    SelectorMenuStyle style_;
    int selected_;
    juce::Point<int> gridOrigin_;
    juce::String heading_;
    std::vector<std::unique_ptr<Choice>> choices_;
    std::vector<juce::String> details_;
    std::vector<std::optional<RowMarker>> markers_;
    juce::Component content_;
    ScrollPanel scroll_;
    std::function<void(int)> chooseCallback_;
    std::function<void()> dismissCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChoiceMenu)
};

/**
 * Shows one component as a canvas overlay over the window. The component goes
 * into the menu parent of the SolsticeLookAndFeel, the AppShell canvas, so it
 * draws at the canvas scale. Outside a shell it goes into the top-level
 * component of the opener. The place function gives the rectangle in the
 * coordinates of that parent. The popup moves it inside the parent. An empty
 * rectangle keeps the component size and puts it under the opener. A
 * transparent layer under the component covers the rest of the parent. A
 * click on that layer closes the popup and does not reach the control under
 * the pointer.
 *
 * The opener owns the popup and keeps it while it is open. The popup owns the
 * component and the layer. close removes them, gives the keyboard focus to
 * the opener, and calls the closed callback. Destruction removes an open
 * component without a focus change or a callback. Construct and use it on the
 * JUCE message thread. If the opener has no parent, nothing opens. It cannot
 * fail.
 */
class OverlayPopup final
{
public:
    /** Takes ownership of the component and shows it. The place function must not delete the opener. */
    OverlayPopup(juce::Component& opener, std::unique_ptr<juce::Component> content,
                 const std::function<juce::Rectangle<int>(juce::Component& parent)>& place = {});
    /** Removes an open component. */
    ~OverlayPopup();

    /** Returns the parent that an overlay of this opener goes into, or nullptr. */
    static juce::Component* parentFor(juce::Component& opener);

    /** Returns the component. */
    juce::Component& content() const noexcept { return *content_; }
    /** Returns true until the popup closes. */
    bool isOpen() const noexcept { return open_; }
    /** Sets the callback that close calls. */
    void setClosedCallback(std::function<void()> callback);
    /** Removes the component, gives the focus to the opener, and calls the closed callback. A second call does nothing. */
    void close();

private:
    class Layer;

    void remove();

    juce::Component::SafePointer<juce::Component> opener_;
    juce::Component::SafePointer<juce::Component> parent_;
    std::unique_ptr<Layer> layer_;
    std::unique_ptr<juce::Component> content_;
    std::function<void()> closed_;
    bool open_ { false };

    JUCE_DECLARE_NON_COPYABLE(OverlayPopup)
};

/**
 * Shows one ChoiceMenu in an OverlayPopup next to its opener. The menu sits
 * under the opener, or above it if the space under it is too small, and
 * stays inside its parent. An owner with a fixed panel rectangle, such as the
 * filter type panel, gives that area, and the menu fills it. A click outside
 * the menu closes it and does not reach the control under the pointer.
 *
 * The opener owns the popup and keeps it while the menu is open. The popup
 * owns the menu. Escape in the menu and a click outside it close the menu,
 * give the keyboard focus to the opener, and call the closed callback.
 * Destruction removes an open menu without a focus change or a callback.
 * Construct and use it on the JUCE message thread. It cannot fail.
 */
class SelectorPopup final
{
public:
    /**
     * Takes ownership of the menu and shows it. A non-empty area is the menu
     * rectangle in the coordinates of the opener, moved inside the parent. An
     * empty area puts the menu next to the opener.
     */
    SelectorPopup(juce::Component& opener, std::unique_ptr<ChoiceMenu> menu, juce::Rectangle<int> area = {});
    /** Removes an open menu. */
    ~SelectorPopup();

    /** Returns the menu. */
    ChoiceMenu& menu() const noexcept { return *menu_; }
    /** Returns true until the menu closes. */
    bool isOpen() const noexcept { return overlay_->isOpen(); }
    /** Sets the callback that close calls. */
    void setClosedCallback(std::function<void()> callback);
    /** Removes the menu, gives the focus to the opener, and calls the closed callback. A second call does nothing. */
    void close();

private:
    ChoiceMenu* menu_;
    std::unique_ptr<OverlayPopup> overlay_;

    JUCE_DECLARE_NON_COPYABLE(SelectorPopup)
};
} // namespace solstice::ui