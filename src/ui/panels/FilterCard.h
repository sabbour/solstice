#pragma once

#include "components/CurveGraph.h"
#include "components/SectionTile.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a FilterCard. The owner makes a copy for each update and
 * sends it with setModel. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct FilterCardModel
{
    ControlValues values;
    bool selected { false };
    bool enabled { true };
    bool advancedOpen { false };
};

/** One user action from a FilterCard. */
using FilterCardAction = std::variant<ControlEvent, AdvancedEvent, SelectEvent>;
/** Receives each action from a FilterCard. */
using FilterCardCallback = std::function<void(const FilterCardAction&)>;

/**
 * Returns the response trace of a 24 dB low-pass filter in graph space. X is
 * the raw cutoff scale from 0 to 1. Y maps -60 dB to 0 and +12 dB to 1.
 * Values outside 0 to 1 move to the nearest end. The trace is a display aid.
 * Issue #6 adds the real filter types and ranges. Any thread can call it.
 * Allocation can throw an exception.
 */
std::vector<GraphPoint> filterResponse(double cutoff, double resonance);

/**
 * Card for one "Filter N" catalog section. It makes one value control for
 * each visible spec of the section through SchemaControlGrid. The header row
 * holds the type and the switch of the filter. The body holds a response
 * graph and the Main grid. The AdvancedArea holds the Advanced specs. A
 * Hidden spec has no control.
 *
 * The response graph shows filterResponse for the Cutoff and Resonance
 * values. It is display only. It takes no focus and sends no event.
 *
 * Each control sends a ControlEvent with its schema ID. The advanced button
 * sends an AdvancedEvent. A click on the card background sends a SelectEvent.
 * The ID of each AdvancedEvent and SelectEvent is the section name. A
 * disabled model sends no event. The card does not store a committed value.
 * The owner sends a new model.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. The callback must not delete the
 * card. A filter number outside 1 to 2 gives a card with no controls and a
 * flat response. It cannot fail and writes no disk state.
 */
class FilterCard final : public SectionTile
{
public:
    /** Makes the controls of the section "Filter N". Allocation can throw an exception. */
    explicit FilterCard(int filter);
    /** Destruction cannot fail. */
    ~FilterCard() override;

    /** Returns the catalog section name, for example "Filter 1". It is also the component ID. */
    const juce::String& section() const noexcept { return section_; }
    /** Shows a model. Each control gets its value from the model, or the fixture value. */
    void setModel(FilterCardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const FilterCardModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(FilterCardCallback callback);
    /** Returns the generated control with a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the response graph. */
    const CurveGraph& response() const noexcept { return response_; }
    /** Returns the advanced area. */
    AdvancedArea& advanced() noexcept { return *advanced_; }
    /** Returns the card height for a width and the current model. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the group captions. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Sends a SelectEvent for a click on the background. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;

private:
    int layout(juce::Rectangle<int> content, bool apply) const;
    void send(FilterCardAction action);
    const ControlSpec* specWithLabel(const juce::String& label) const;

    juce::String section_;
    std::vector<const ControlSpec*> specs_;
    FilterCardModel model_;
    FilterCardCallback callback_;
    CurveGraph response_;
    std::unique_ptr<SchemaControlGrid> header_;
    std::vector<std::unique_ptr<SchemaControlGrid>> grids_;
    std::unique_ptr<AdvancedArea> advanced_;
    mutable std::vector<FlowItem> body_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FilterCard)
};
} // namespace solstice::ui
