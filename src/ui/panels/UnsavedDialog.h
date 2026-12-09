#pragma once

#include "components/ActionButton.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/TextLine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * The choice of the user in the unsaved dialog. Save writes the edits and
 * then continues the pending action. Discard drops the edits and continues
 * the action. Cancel stops the action and keeps the preset and its edits.
 * Any thread can read it. It cannot fail.
 */
enum class UnsavedChoice
{
    Save,
    Discard,
    Cancel
};

/** Sends one choice of the unsaved dialog. */
using UnsavedChoiceCallback = std::function<void(UnsavedChoice)>;

/**
 * The unsaved dialog. AppShell::showModal puts the panel over the whole
 * editor canvas, so the panel origin is the canvas origin. The panel draws
 * the scrim and shows the card at the canvas rectangles of
 * tokens::canvas::unsaved. The card has the title `Unsaved preset`, a Close
 * button, the message, and the Save, Discard, and Cancel buttons from left
 * to right. Each group carries the region of the layout contract.
 *
 * The panel is a keyboard focus container, so Tab stays in the card. Cancel
 * gets the focus when the panel opens. Each button sends its choice one
 * time. Close and Escape send Cancel. A click outside the card sends
 * nothing. The panel does not remove itself and does not know the pending
 * action. The owner closes the modal and applies the choice.
 *
 * Help: Close, Save, Discard, and Cancel have the catalog help of
 * unsaved.close, unsaved.save, unsaved.discard, and unsaved.cancel. The
 * panel itself is a help target with the dialog.unsaved topic, so the title,
 * the message, and the card give that topic. Reading the help or the
 * accessible description sends no choice.
 *
 * The app owns the panel. Construct and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class UnsavedDialog final : public juce::Component, public HelpTarget
{
public:
    /** The title text of the card. */
    static constexpr const char* titleText { "Unsaved preset" };
    /** The message text of the card. */
    static constexpr const char* messageText { "Save the current preset before this action?" };

    /** Makes the card. */
    UnsavedDialog();
    /** Destruction cannot fail. */
    ~UnsavedDialog() override;

    /** Sets the one callback for the choices. An empty callback drops each choice. */
    void setChoiceCallback(UnsavedChoiceCallback callback);
    /** Sends a choice to the callback. The buttons, Close, and Escape call it. */
    void choose(UnsavedChoice choice);

    /** Returns the Close button. The panel owns it. */
    IconButton& closeButton() noexcept;
    /** Returns the button of a choice. The panel owns it. */
    ActionButton& button(UnsavedChoice choice) noexcept;
    /** Returns the message line. The panel owns it. */
    TextLine& message() noexcept;
    /** Returns the card. Its bounds are the canvas bounds of the card. The panel owns it. */
    juce::Component& card() noexcept;
    /** Returns the visible body of the card. The panel owns it. */
    juce::Component& body() noexcept;

    /** Returns the dialog topic. Call it on the JUCE message thread. It sends no choice. */
    std::optional<HelpModel> helpModel() const override;

    /** Draws the scrim. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Cancel. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Returns the traverser that starts the focus on Cancel. JUCE calls it on the message thread. */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
    struct Parts;

    std::unique_ptr<Parts> parts_;
    UnsavedChoiceCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UnsavedDialog)
};
} // namespace solstice::ui
