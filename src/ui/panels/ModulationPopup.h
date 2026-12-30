#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/HelpModel.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/ScrollPanel.h"
#include "components/TextLine.h"
#include "panels/EditorPanelState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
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
 * "Multi-mod 2", or "Strike". An Expression source with a lane adds the lane
 * number, for example "Press 2". A source outside the catalog gives an empty
 * string. Any thread can call it. Allocation can throw an exception.
 */
juce::String modulationSourceName(const ModulationSourceId& source);

/**
 * Returns the pop-up title of a destination schema ID. "Source 1 Pan" gives
 * "Source 1 - Pan". An ID without a word and a number in front stays as it
 * is. Any thread can call it. Allocation can throw an exception.
 */
juce::String modulationPopupTitle(const juce::String& target);

/**
 * One destination that a connection of a source can move, in the source
 * mode of the pop-up. group is the first menu level, for example "Filter 1"
 * or "Output Routing". name is the submenu entry, for example "Cutoff" or
 * "Dry". id is the destination schema ID. enabled false shows the entry
 * without an action, and reason tells why the source cannot move it. Plain
 * data. Copy can throw an allocation exception.
 */
struct ModulationDestinationChoice
{
    juce::String group;
    juce::String name;
    juce::String id;
    bool enabled { true };
    juce::String reason;
};

/**
 * One connection row of the pop-up. In the destination mode, source and id
 * name the source of the row. In the source mode, destination and
 * destinationText name the destination of the row, and curve gives its
 * transfer function nodes in graph space, 0 to 1 on each axis, from left to
 * right. Plain data. Copy can throw an allocation exception.
 */
struct ModulationPopupRow
{
    juce::String source;                    // the shown source name
    std::optional<ModulationSourceId> id;   // the source in the catalog, or no value for a source that it does not name
    double amount { 0.0 };                  // percent, -100 to 100
    juce::String destination;               // source mode: the destination schema ID, or empty for an unknown destination
    juce::String destinationText;           // source mode: the shown destination, for example "Filter 1 - Cutoff"
    juce::String storedSource;              // exact MODMATRIX source, when supplied by the editor
    juce::String storedDestination;         // exact MODMATRIX destination, when supplied by the editor
    std::vector<GraphPoint> curve;          // source mode: the transfer function nodes
    std::vector<double> bends;              // source mode: the bend of the segment after each node, -1 to 1, or empty for none
    std::vector<GraphPoint> trace;          // source mode: the line that the engine plays, or empty for straight segments
    juce::String curveLocked;               // source mode: why the curve cannot change, for example unknown bytes, or empty
};

/**
 * The view model of the pop-up. The pop-up has two modes. In the destination
 * mode, source has no value, target is the destination schema ID, and rows
 * are the connections to the target. In the source mode, source names the
 * modulator, rows are the connections from it, and destinations are the
 * choices of each DESTINATION selector. Rows are in the order of the shared
 * connection list. structural false disables each SOURCE selector, ADD NEW CONNECTION,
 * and each DELETE. Their help then gives an Unsupported notice with
 * structuralReason and structuralAction. enabled false or readOnly true also
 * stops the amount sliders. notices are the reasons of the owner for
 * enabled false or readOnly true, for example a factory preset or a
 * play-only version. Each editing control and the pop-up topic show them
 * first. Plain data. Copy can throw an allocation exception.
 */
struct ModulationPopupModel
{
    juce::String target;
    std::optional<ModulationSourceId> source;
    std::vector<ModulationDestinationChoice> destinations;
    std::vector<ModulationPopupRow> rows;
    bool structural { true };
    juce::String structuralReason;
    juce::String structuralAction;
    bool enabled { true };
    bool readOnly { false };
    std::vector<HelpNotice> notices;
};

/** The kind of a pop-up request. */
enum class ModulationPopupRequest
{
    Add,         // add a connection with amount 50: from source to the target, or from the source of the model to destination
    Amount,      // set the amount of the connection in row
    Source,      // replace the source of the connection in row
    Destination, // source mode: replace the destination of the connection in row
    Curve,       // source mode: change the transfer function of the connection in row, as change tells
    ResetCurve,  // source mode: set the transfer function of the connection in row to the straight line
    CopyCurve,   // source mode: copy the transfer function points and bends of the connection in row
    ExportCurve, // save the transfer function of the selected row
    ImportCurve, // load a transfer function into the selected row
    Delete,      // remove the connection in row
    Close        // X, Escape, or a click outside the card
};

/**
 * One typed request from the pop-up. row is the index of the connection row,
 * or -1 for Add and Close. source is set for Add and Source in the
 * destination mode. destination is the schema ID for Add and Destination in
 * the source mode. amount is in percent for Add and Amount. node, position,
 * change, and bend give the transfer function change of a Curve request, the
 * same as the NodeEvent of the curve graph. Position is in graph space.
 * gesture is the gesture of an Amount or a Curve request. The pop-up sends it on the JUCE message thread. The value is a
 * copy. The receiver can keep it.
 */
struct ModulationPopupAction
{
    ModulationPopupRequest request { ModulationPopupRequest::Close };
    int row { -1 };
    std::optional<ModulationSourceId> source;
    double amount { 0.0 };
    ControlGesture gesture { ControlGesture::Commit };
    juce::String destination;
    int node { -1 };
    GraphPoint position;
    NodeChange change { NodeChange::Move };
    double bend { 0.0 };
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
 * container, so Tab stays in the card, and Tab from the last control goes to
 * the first. The card grows with the rows up to the maxCardHeight token or
 * the pop-up height. Then the connection rows scroll in the card, and
 * AppShell scrolls the focused control into view.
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
 * Help: the pop-up is a help target with the "dialog.modulation" topic for
 * the target. The close icon, each SOURCE selector, each amount slider, each
 * DELETE, and ADD NEW CONNECTION have their own help with the ID of the
 * control, for example "modulation.amount.1". The pop-up owns this text,
 * because the catalog has no entry for these controls. The destination text
 * gives the catalog topic of the target schema ID. An unavailable control
 * gives the notices of the model, the structural notice, or the reason why
 * ADD NEW CONNECTION waits for a source. A disabled DELETE or ADD NEW
 * CONNECTION keeps a frame that takes the pointer and the keyboard focus, so
 * pointer, keyboard, and screen reader users can read its help. The frame
 * accepts no action. Reading the help sends no request.
 *
 * Source mode: the title is the source name, for example "Amp Envelope". The
 * column header is TRANSFER FUNCTION, DESTINATION, and AMOUNT. Each row shows
 * its transfer function, Edit, a DESTINATION selector, the amount, and
 * DELETE. The DESTINATION selector opens a group menu, and a group opens a
 * submenu of its destinations. A destination sends a Destination request.
 * A destination choice with enabled false shows its reason right of its
 * name, and it cannot be selected.
 * Edit opens the transfer function editor of that row under the add row, and
 * a second Edit closes it. The pop-up scrolls the edited row into view. Each
 * node move in the editor sends a Curve
 * request. The first and the last node move only up and down. An inner node
 * stays between its neighbors. The editor also shows a bend handle on each
 * segment. A bend, a new inner node, or the removal of an inner node sends
 * a Curve request with that change. Reset curve sends a ResetCurve request,
 * and Copy curve sends a CopyCurve request for the edited row. Export curve
 * and Import curve send file requests for that row. In a
 * read-only or disabled model, Edit still opens the editor for inspection,
 * and Copy curve stays available. The add row has the "No Destination"
 * selector and ADD NEW CONNECTION.
 *
 * Its owner keeps it alive while the shell shows it. The pop-up owns its
 * controls and its open submenu. It keeps the row controls when a model has
 * fewer rows and hides them, so a request can come from a control that the
 * next model hides. Construct, update, and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class ModulationPopup final : public juce::Component, public HelpTarget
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
    /** Returns the destination schema ID that the add row holds in the source mode, or an empty string. */
    const juce::String& pendingDestination() const noexcept { return pendingDestination_; }
    /** Returns the row whose transfer function editor is open, or no value. */
    std::optional<int> editedCurve() const noexcept { return editing_; }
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
    /** Source mode: returns the DESTINATION selector of a connection row. The row must be less than the model row count. */
    ComboBox& destinationSelector(int row);
    /** Source mode: returns Edit of a connection row. The row must be less than the model row count. */
    ActionButton& editButton(int row);
    /** Source mode: returns the DESTINATION selector of the add row. */
    ComboBox& addDestinationSelector();
    /** Source mode: returns the transfer function editor. It shows only while editedCurve has a value. */
    CurveGraph& curveEditor() noexcept { return curve_; }
    /** Source mode: returns Reset curve of the transfer function editor. */
    ActionButton& resetCurveButton();
    /** Source mode: returns Copy curve of the transfer function editor. */
    ActionButton& copyCurveButton();
    /** Returns Export curve of the transfer function editor. */
    IconButton& exportCurveButton();
    /** Returns Import curve of the transfer function editor. */
    IconButton& importCurveButton();
    /** Returns the SOURCE selector of the add row. */
    ComboBox& addSourceSelector();
    /** Returns ADD NEW CONNECTION. */
    ActionButton& addButton();
    /** Returns the open instance or destination submenu, or nullptr. */
    ChoiceMenu* instanceMenu() const noexcept;

    /** Returns the pop-up topic for the target. Called on the JUCE message thread. It sends no request. */
    std::optional<HelpModel> helpModel() const override;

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
    class CurveTools;

    void send(ModulationPopupAction action);
    void openInstances(ComboBox& opener, int category, std::function<void(const ModulationSourceId&)> chosen);
    void openDestinations(ComboBox& opener, int group, std::function<void(const juce::String&)> chosen);
    // reasons has one entry for each label, or none. A non-empty reason disables its choice.
    void openMenu(ComboBox& opener, const juce::StringArray& labels, std::function<void(int)> chosen,
                  const juce::StringArray& reasons = {});
    juce::StringArray destinationGroups() const;
    bool sourceMode() const noexcept { return model_.source.has_value(); }
    void sync();
    // The notices of the model and, while structural edits are off, the structural notice.
    std::vector<HelpNotice> structuralNotices() const;
    int rowsHeight() const;
    int cardHeight() const;
    void revealRow(int row);

    ModulationPopupModel model_;
    std::optional<ModulationSourceId> pending_;
    juce::String pendingDestination_;
    std::optional<int> editing_;
    std::optional<std::pair<juce::String, juce::String>> editingIdentity_;
    std::optional<int> focusAfterDelete_;
    ModulationPopupCallback callback_;
    IconButton close_;
    juce::Component rowsContent_;
    ScrollPanel rowsScroll_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::unique_ptr<AddRow> addRow_;
    CurveGraph curve_;
    std::unique_ptr<CurveTools> curveTools_;
    std::unique_ptr<SelectorPopup> instances_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulationPopup)
};
} // namespace solstice::ui
