#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/TextLine.h"
#include "panels/EditorPanelState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * One category of the SOURCE menu and its instances in submenu order. Plain
 * data. Any thread can copy it. Copy can throw an allocation exception.
 */
struct ModulationSourceCategory
{
    juce::String name; // for example "LFO"
    std::vector<ModulationSourceId> instances;
};

/**
 * Returns the twelve SOURCE categories in Equator2 menu order: Envelope,
 * Glide, Keytracking, LFO, Lift, Macro, Math, Multi-mod, Press, Random, Slide,
 * and Strike. The list has static lifetime. Any thread can call it after the
 * first call returns. It cannot fail after the first call.
 */
const std::vector<ModulationSourceCategory>& modulationSourceCategories();

/**
 * Returns the submenu name of a source, for example "Amp Envelope", "LFO 1",
 * "Multi-mod 2", or "Strike". A source outside the catalog gives an empty
 * string. Any thread can call it. Allocation can throw an exception.
 */
juce::String modulationSourceName(const ModulationSourceId& source);

/**
 * Returns the pop-up title of a destination schema ID. "Source 1 Pan" gives
 * "Source 1 - Pan". An ID without a word and a number in front stays as it
 * is. Any thread can call it. Allocation can throw an exception.
 */
juce::String modulationPopupTitle(const juce::String& target);

/** One connection row of the pop-up. Plain data. Copy can throw an allocation exception. */
struct ModulationPopupRow
{
    juce::String source;                    // the shown source name
    std::optional<ModulationSourceId> id;   // the source in the catalog, or no value for a source that it does not name
    double amount { 0.0 };                  // percent, -100 to 100
};

/**
 * The view model of the pop-up. target is the destination schema ID. rows
 * are the connections to the target, in the order of the shared connection
 * list. structural false disables each SOURCE selector, ADD NEW CONNECTION,
 * and each DELETE, and the disabled controls show structuralReason as their
 * tooltip and accessible description. enabled false or readOnly true also
 * stops the amount sliders. Plain data. Copy can throw an allocation
 * exception.
 */
struct ModulationPopupModel
{
    juce::String target;
    std::vector<ModulationPopupRow> rows;
    bool structural { true };
    juce::String structuralReason;
    bool enabled { true };
    bool readOnly { false };
};

/** The kind of a pop-up request. */
enum class ModulationPopupRequest
{
    Add,    // add a connection from source to the target with amount 50
    Amount, // set the amount of the connection in row
    Source, // replace the source of the connection in row
    Delete, // remove the connection in row
    Close   // X, Escape, or a click outside the card
};

/**
 * One typed request from the pop-up. row is the index of the connection row,
 * or -1 for Add and Close. source is set for Add and Source. amount is in
 * percent for Add and Amount. gesture is the slider gesture of an Amount
 * request. The pop-up sends it on the JUCE message thread. The value is a
 * copy. The receiver can keep it.
 */
struct ModulationPopupAction
{
    ModulationPopupRequest request { ModulationPopupRequest::Close };
    int row { -1 };
    std::optional<ModulationSourceId> source;
    double amount { 0.0 };
    ControlGesture gesture { ControlGesture::Commit };
};

/** Receives each pop-up request. The callback can send a new model. It must not delete the pop-up. */
using ModulationPopupCallback = std::function<void(const ModulationPopupAction&)>;

/** The amount in percent of a new connection. */
inline constexpr double newConnectionAmount { 50.0 };

/**
 * The modulation pop-up of one destination control. It covers the whole
 * AppShell with the scrim and shows one card at the canvas geometry of
 * docs/specs/EDITOR_UI.md: a title row with the close icon, the SOURCE,
 * DESTINATION, and AMOUNT column header, one row for each connection, and the
 * add row. AppShell::showModal shows it. The pop-up is a keyboard focus
 * container, so Tab stays in the card.
 *
 * The SOURCE selector opens a category menu. A category opens a submenu of
 * its instances. In the add row an instance only arms ADD NEW CONNECTION. In
 * a connection row an instance sends a Source request. ADD NEW CONNECTION
 * stays disabled until the add row has an instance. A new target or a change
 * to the connection rows clears that choice. After a Delete request the next model gives the
 * focus to the SOURCE selector of the next row, or of the add row.
 *
 * The pop-up stores no connection. The owner applies each request and sends
 * a new model. The close icon, Escape, and a click outside the card send one
 * Close request. The pop-up does not remove itself. The owner calls
 * AppShell::closeModal, which gives the focus back to the opener.
 *
 * Its owner keeps it alive while the shell shows it. The pop-up owns its
 * controls and its open submenu. It keeps the row controls when a model has
 * fewer rows and hides them, so a request can come from a control that the
 * next model hides. Construct, update, and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class ModulationPopup final : public juce::Component
{
public:
    /** Makes an empty pop-up with no target. */
    ModulationPopup();
    /** Closes an open submenu. */
    ~ModulationPopup() override;

    /** Shows a model. A new target or a changed connection list clears the add row choice. */
    void setModel(ModulationPopupModel model);
    /** Returns the last model. */
    const ModulationPopupModel& model() const noexcept { return model_; }
    /** Sets the one callback for all requests. An empty callback drops each request. */
    void setActionCallback(ModulationPopupCallback callback);
    /** Sends a Close request. The close icon, Escape, and a click outside the card call it. */
    void requestClose();

    /** Returns the title text, for example "Source 1 - Pan". */
    juce::String titleText() const;
    /** Returns the instance that the add row holds, or no value. */
    const std::optional<ModulationSourceId>& pendingSource() const noexcept { return pending_; }
    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the close icon. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the SOURCE selector of a connection row. The row must be less than the model row count. */
    ComboBox& sourceSelector(int row);
    /** Returns the destination text of a connection row. The row must be less than the model row count. */
    TextLine& destinationText(int row);
    /** Returns the amount slider of a connection row. The row must be less than the model row count. */
    HorizontalSlider& amountSlider(int row);
    /** Returns the DELETE button of a connection row. The row must be less than the model row count. */
    ActionButton& deleteButton(int row);
    /** Returns the SOURCE selector of the add row. */
    ComboBox& addSourceSelector();
    /** Returns ADD NEW CONNECTION. */
    ActionButton& addButton();
    /** Returns the open instance submenu, or nullptr. */
    ChoiceMenu* instanceMenu() const noexcept;

    /** Draws the scrim, the card, the title, and the column header. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends a Close request. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** A click outside the card sends a Close request. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    class Row;
    class AddRow;

    void send(ModulationPopupAction action);
    void openInstances(ComboBox& opener, int category, std::function<void(const ModulationSourceId&)> chosen);
    void sync();
    int cardHeight() const;

    ModulationPopupModel model_;
    std::optional<ModulationSourceId> pending_;
    std::optional<int> focusAfterDelete_;
    ModulationPopupCallback callback_;
    IconButton close_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::unique_ptr<AddRow> addRow_;
    std::unique_ptr<SelectorPopup> instances_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulationPopup)
};
} // namespace solstice::ui
