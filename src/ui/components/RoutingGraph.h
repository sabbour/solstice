#pragma once

#include "components/ControlModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace solstice::ui
{
/** One route from a source row to a destination column. Plain data. Any thread can make or copy it. It cannot fail. */
struct RoutingCell
{
    double amount { 0.0 }; // 0 to 1
    bool active { false };
    MpeDimension dimension { MpeDimension::None }; // the hue of a named MPE dimension, or None for secondary ink
    bool available { true }; // false if the grid has no route here. The cell shows an empty outline and takes no edit.
    bool readOnly { false }; // true if the field of the route takes no edit. The cell shows the read-only colors.
};

/**
 * View model for a RoutingGraph. The owner makes a copy for each update and
 * sends it with setModel. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct RoutingGraphModel
{
    juce::String id;    // automation ID
    juce::String label; // accessible name
    juce::StringArray sources;      // rows
    juce::StringArray destinations; // columns
    std::vector<RoutingCell> cells; // row-major. A missing cell is an inactive cell with amount 0.
    bool enabled { true };
    bool readOnly { false };
    bool compact { false };

    /** Returns the cell at a row and a column. Out-of-range indexes and missing cells give an inactive cell. */
    RoutingCell cell(int source, int destination) const;
};

/** Row and column of one cell. -1 means no cell. Plain data. It cannot fail. */
struct RoutingIndex
{
    int source { -1 };
    int destination { -1 };

    bool isValid() const noexcept { return source >= 0 && destination >= 0; }
    bool operator==(const RoutingIndex& other) const noexcept
    {
        return source == other.source && destination == other.destination;
    }
    bool operator!=(const RoutingIndex& other) const noexcept { return !(*this == other); }
};

/**
 * One user action on a routing cell. Commit carries the new active state and
 * amount. Preview carries the amount during a drag. Cancel carries the cell
 * state from before the drag. The graph sends it on the JUCE message thread.
 * The event is a copy. The receiver can keep it.
 */
struct RoutingEvent
{
    juce::String id;
    ControlGesture gesture { ControlGesture::Commit };
    int source { 0 };
    int destination { 0 };
    bool active { false };
    double amount { 0.0 };
};

/** Receives each event from a RoutingGraph. */
using RoutingEventCallback = std::function<void(const RoutingEvent&)>;

/**
 * Grid of routing cells with source rows and destination columns. A cell
 * shows its amount as a fill from the bottom. An active cell of a named MPE
 * dimension uses the hue of that dimension. A line under the grid shows the
 * selected cell, for example "Env 1 to Osc 2, 0.45".
 *
 * Input:
 * - A click on a cell selects it and sends Commit with the other active state.
 * - A vertical drag on a cell sends Preview amounts and one Commit on release.
 *   A drag makes the cell active. Escape during the drag sends Cancel.
 * - The arrow keys move the selected cell. Space or Return toggles it.
 * - The + and - keys change the amount by 0.05, send Commit, and make the cell active.
 * - A cell that is not available or is read-only can get the selection. It
 *   sends no event and takes no drag.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled or read-only model sends no event. It does not store the
 * committed state. The owner sends a new model. It cannot fail and writes no
 * disk state.
 */
class RoutingGraph final : public juce::Component, public juce::TooltipClient
{
public:
    /** Construction cannot fail. */
    RoutingGraph();

    /** Shows a model. The selected cell moves into the new grid. An active drag continues. */
    void setModel(RoutingGraphModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const RoutingGraphModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(RoutingEventCallback callback);

    /** Returns the selected cell. It is invalid if the grid has no cells. */
    RoutingIndex selectedCell() const noexcept { return selected_; }
    /** Selects a cell. An index outside the grid moves to the nearest cell. */
    void setSelectedCell(RoutingIndex index);
    /** Returns the text that screen readers read for the selected cell. */
    juce::String announcement() const;

    /** Returns the cell under a local point, or an invalid index. */
    RoutingIndex cellAt(juce::Point<float> position) const;
    /** Returns the drawn square of a cell in local coordinates. The geometry does not depend on the component size. */
    juce::Rectangle<float> cellBounds(RoutingIndex index) const;

    /** Returns the width that shows all headers and cells. */
    int preferredWidth() const;
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls the mouse methods on the message thread. */
    void mouseMove(const juce::MouseEvent&) override;
    /** Clears the hovered cell. */
    void mouseExit(const juce::MouseEvent&) override;
    /** Selects the cell under the mouse and starts a press. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Sends Preview amounts after the mouse moves past the JUCE drag threshold. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Sends the Commit of a click or a drag. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow, Space, Return, +, -, and Escape keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Returns the label, or the text of the hovered cell. JUCE calls it on the message thread. */
    juce::String getTooltip() override;
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;
    bool cellAcceptsInput(RoutingIndex index) const;
    bool isEmpty() const noexcept;
    int pitch() const noexcept;
    int rowHeaderWidth() const noexcept;
    int columnWidth() const noexcept;
    void measureHeaders();
    juce::Rectangle<int> slotBounds(RoutingIndex index) const;
    RoutingCell shownCell(RoutingIndex index) const;
    juce::String cellText(RoutingIndex index) const;
    void send(ControlGesture gesture, RoutingIndex index, bool active, double amount);
    void changeAmount(double delta);
    void clearPress();

    RoutingGraphModel model_;
    int rowHeaderWidth_ { 0 };
    int columnWidth_ { 0 };
    RoutingEventCallback callback_;
    RoutingIndex selected_;
    RoutingIndex hovered_;
    RoutingIndex pressed_;
    bool dragging_ { false };
    bool cancelled_ { false };
    RoutingCell start_;
    double previewAmount_ { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingGraph)
};
} // namespace solstice::ui
