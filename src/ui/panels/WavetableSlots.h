#pragma once

#include "components/CurveGraph.h"
#include "components/SectionTile.h"
#include "panels/GeneratedControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * One wavetable slot of a source. The preview is a fixture shape in graph
 * space. It shows no audio. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct WavetableSlot
{
    juce::String name;
    std::vector<GraphPoint> preview;
};

/**
 * View model for WavetableSlots. The slots are fixture data. The preset
 * format keeps them in a structural block that issue #6 reads. The selected
 * slot is -1 if no slot is selected. The owner makes a copy for each update
 * and sends it with setModel. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct WavetableSlotsModel
{
    juce::String id;
    juce::String label;
    std::vector<WavetableSlot> slots;
    int selectedSlot { -1 };
    bool enabled { true };
    bool readOnly { false };
    bool modified { false };
};

/**
 * Request to select one slot. The list sends it on the JUCE message thread.
 * The event is a copy. The receiver can keep it.
 */
struct SlotEvent
{
    juce::String id;
    int slot { -1 };
};

/** Receives each action from WavetableSlots. */
using WavetableSlotsCallback = std::function<void(const SlotEvent&)>;

/**
 * Tile with the numbered wavetable slot list of a source. Each row shows the
 * slot number, a static preview, and the slot name. The selected row has the
 * selected surface. An empty list shows one line of text.
 *
 * Input:
 * - A click on a row sends a SlotEvent for that row.
 * - Up and Down send a SlotEvent for the previous or next row. Home and End
 *   send it for the first or last row.
 *
 * The list does not store the selection. The owner sends a new model. A
 * disabled or read-only model sends no event. Its parent owns it. Construct,
 * update, and use it on the JUCE message thread. The callback can send a new
 * model. The callback must not delete the tile. It cannot fail and writes no
 * disk state.
 */
class WavetableSlots final : public SectionTile
{
public:
    /** Construction cannot fail. Allocation can throw an exception. */
    WavetableSlots();
    /** Destruction cannot fail. */
    ~WavetableSlots() override;

    /** Shows a model. The model ID is the ID of the list and of each event. */
    void setModel(WavetableSlotsModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const WavetableSlotsModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setActionCallback(WavetableSlotsCallback callback);
    /** Returns the list that takes the keyboard focus. */
    juce::Component& list() noexcept;
    /** Returns the bounds of a row in the coordinates of the list. A row outside the slots gives an empty rectangle. */
    juce::Rectangle<int> rowBounds(int slot) const;
    /** Returns the tile height for a width and the current model. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class List;

    void select(int slot);

    WavetableSlotsModel model_;
    WavetableSlotsCallback callback_;
    std::unique_ptr<List> list_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WavetableSlots)
};
} // namespace solstice::ui
