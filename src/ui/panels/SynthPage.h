#pragma once

#include "components/ScrollPanel.h"
#include "panels/FilterCard.h"
#include "panels/SourceCard.h"
#include "panels/SynthStructure.h"
#include "panels/WavetableSlots.h"

#include <array>
#include <memory>

namespace solstice::ui
{
/**
 * View model for SynthPage. The owner makes a copy for each update. Plain
 * data. Any thread can make or copy it. Allocation can throw an exception.
 */
struct SynthPageModel
{
    ControlValues values; // a missing ID shows the fixture value
    SynthStructure structure;
    bool enabled { true };
};

/**
 * SYNTH page. It fills the top panel of the fixed editor canvas. Sources 1 to
 * 3 are in the left stack and Sources 4 to 6 in the right stack, one
 * SourceCard in each source row. The center shows a static analyzer well
 * above the WavetableSlots of the selected source. The two FilterCards are in
 * the filter strips under the stacks. The rectangles come from
 * tokens::canvas. A composite that needs more height than its rectangle
 * scrolls in its own panel. The analyzer shows no audio in Phase 2. The lower
 * workspace is a separate component that AppShell places under the page.
 *
 * The page owns the presentation state: the selected source, the selected
 * wavetable slot of each source, and the open advanced areas. It sends each
 * edit to the callback. It does not store an edit. The owner sends a new
 * model.
 *
 * The app owns the page. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state and calls no plugin. A disabled model sends
 * no edit. Allocation can throw an exception. Other operations cannot fail.
 */
class SynthPage final : public juce::Component
{
public:
    /** Makes the composites at the fixture values. Source 1 is selected. */
    SynthPage();
    /** Destruction cannot fail. */
    ~SynthPage() override;

    /** Shows a model in each composite. */
    void setModel(SynthPageModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SynthPageModel& model() const noexcept { return model_; }
    /** Sets the one callback for all edits. An empty callback drops each edit. */
    void setActionCallback(SynthPageCallback callback);

    /** Returns the index of the selected source: 0 is Source 1. */
    int selectedSource() const noexcept { return selectedSource_; }
    /** Returns a source card: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    SourceCard& source(int index) noexcept { return *sources_[static_cast<std::size_t>(index)]; }
    /** Returns the panel of a source row: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    ScrollPanel& sourcePanel(int index) noexcept { return *sourcePanels_[static_cast<std::size_t>(index)]; }
    /** Returns the left stack (0) or the right stack (1). The page owns it. */
    juce::Component& sourceStack(int side) noexcept { return stacks_[static_cast<std::size_t>(side)]; }
    /** Returns the center panel. The page owns it. */
    juce::Component& center() noexcept { return center_; }
    /** Returns the panel of Filter 1 (0) or Filter 2 (1). The page owns it. */
    ScrollPanel& filterPanel(int index) noexcept { return *filterPanels_[static_cast<std::size_t>(index)]; }
    /** Returns the wavetable slot list. The page owns it. */
    WavetableSlots& wavetableSlots() noexcept { return slots_; }

    /** Places the panels at their canvas rectangles. JUCE calls it on the message thread. */
    void resized() override;

private:
    class Analyzer;

    void updateComposites();
    void relayout();
    void send(const SynthPageAction& action);
    void selectSource(int index);

    SynthPageModel model_;
    SynthPageCallback callback_;
    int selectedSource_ { 0 };
    std::array<int, 6> selectedSlots_ {};
    std::array<bool, 6> sourceAdvanced_ {};
    std::array<bool, 2> filterAdvanced_ {};

    std::array<std::unique_ptr<SourceCard>, 6> sources_;
    std::unique_ptr<Analyzer> analyzer_;
    WavetableSlots slots_;
    std::array<std::unique_ptr<FilterCard>, 2> filters_;

    std::array<juce::Component, 2> stacks_;
    juce::Component center_;
    std::array<std::unique_ptr<ScrollPanel>, 6> sourcePanels_;
    std::unique_ptr<ScrollPanel> slotsPanel_;
    std::array<std::unique_ptr<ScrollPanel>, 2> filterPanels_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthPage)
};
} // namespace solstice::ui