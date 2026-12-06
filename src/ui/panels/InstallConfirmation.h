#pragma once

#include "components/ActionButton.h"
#include "components/ValidationMessage.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Batch confirmation modal of INSTALL. It covers the whole AppShell with the
 * scrim and shows one card: the title, the Soundpacks target, one row for
 * each planned pack, the batch validation, the snapshot note, and Cancel and
 * the install button. A replacement row shows the installed version, the
 * backup path, and an approval checkbox. confirmationReadiness gives the
 * enabled state of the install button and the text beside it.
 *
 * AppShell::showModal shows the panel. The panel is a keyboard focus
 * container, so Tab stays in the card. The first approval checkbox gets the
 * focus when the panel opens. With no replacement, Cancel gets it. The card
 * has the token modal width and scrolls its rows when the window is too
 * short.
 *
 * A checkbox sends Approve. Escape and Cancel send Cancel. An enabled install
 * button sends Install with each approved replacement. A disabled one sends
 * nothing. Each event carries the model previewId. The panel does not store
 * an approval and does not remove itself. The owner sends a new model or
 * calls AppShell::closeModal.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It opens no file and starts no install job. It writes no disk
 * state. Allocation can throw an exception. Other operations cannot fail.
 */
class InstallConfirmation final : public juce::Component
{
public:
    /** Makes an empty panel. */
    InstallConfirmation();
    /** Destruction cannot fail. */
    ~InstallConfirmation() override;

    /** Shows a model. The model ID is the component ID. Surplus rows hide and stay alive. */
    void setModel(InstallConfirmationModel model);
    /** Returns the last model. */
    const InstallConfirmationModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(ConfirmationCallback callback);
    /** Returns the install button state of the current model. */
    const ConfirmationReadiness& readiness() const noexcept { return readiness_; }

    /** Sends Cancel. Escape and the Cancel button call it. */
    void cancel();
    /** Sends Install with the approved replacements if the install button is enabled. */
    void install();

    /** Returns the Cancel button. The panel owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns the install button. The panel owns it. */
    ActionButton& installButton() noexcept { return install_; }
    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the panel height that shows the full card with no scroll bar at a width. */
    int naturalHeight(int width) const;

    /** Draws the scrim. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Cancel. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Card;
    class Body;
    class PackRow;

    void send(ConfirmationEvent event);
    int cardHeightForWidth(int width) const;

    InstallConfirmationModel model_;
    ConfirmationReadiness readiness_;
    ConfirmationCallback callback_;
    std::unique_ptr<Card> card_;
    std::unique_ptr<Body> body_;
    juce::Viewport viewport_;
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ActionButton install_ { "Install", ActionButton::Variant::Primary };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstallConfirmation)
};
} // namespace solstice::ui
