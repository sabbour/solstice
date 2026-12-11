#pragma once

#include "components/CurveGraph.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <vector>

namespace solstice::ui
{
/**
 * Returns the response trace of a filter type in graph space. X is the
 * frequency over ten octaves. The cutoff is the X of the corner in 0 to 1.
 * The resonance adds a peak at the cutoff. The type is the raw Filter Type
 * value: low-pass, band-pass, notch, and high-pass types bend the line. The
 * comb and waveshaper types give a flat line. Any thread can call it.
 * Allocation can throw an exception.
 */
std::vector<GraphPoint> filterResponse(double cutoff, double resonance, int type = 0);

/**
 * View model for a FilterCard. The owner makes a copy for each update. Plain
 * data. Any thread can make or copy it. Allocation can throw an exception.
 */
struct FilterCardModel
{
    ControlValues values;
    bool enabled { true };
};

/**
 * One filter strip. The Shared style is FILTER 1 or FILTER 2 under the SYNTH
 * sources. The Source style is the local filter of an expanded source. Both
 * read from left to right: the power switch and the title, the response well
 * with the type selector, four knobs, and the tone stage. The knobs follow
 * the filter type: COMB shows Delay, Mix, Feedback, and Key. SATURATION and
 * WAVEFOLDER show Drive, Level, and Bias. The other types show Cut, Res,
 * Drive, and Key. The shared strip selects the tone position with PRE and
 * POST. The source filter uses two arrows. The response graph shows
 * filterResponse for the Type, Cutoff, and Resonance values. A missing
 * Cutoff or Resonance field gives no response line.
 *
 * Each control sends a ControlEvent with its schema ID. A disabled model
 * sends no event. The strip does not store a committed value. The owner
 * sends a new model.
 *
 * Help: the response graph gives the filter type topic, and the tone arrows
 * give the PRE / POST topic. Both keep the notices of their field, such as a
 * factory or play-only preset. While the filter is off, the response graph
 * and the arrows also give a notice to turn on the filter. The help of the
 * field controls comes from FieldControls.
 *
 * A source filter that is off draws a veil over the strip, as in Equator2.
 * The power switch stays bright, and the controls under the veil stay usable.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback must not delete the strip. A number outside the
 * catalog gives a strip with no controls. It cannot fail and writes no disk
 * state.
 */
class FilterCard final : public juce::Component
{
public:
    /** The placement of the strip. */
    enum class Style
    {
        Shared, // "Filter N" under the SYNTH sources
        Source  // "Source N Filter" in the expanded source
    };

    /** Makes the strip of "Filter N" or of "Source N Filter". Allocation can throw an exception. */
    FilterCard(Style style, int number);
    /** Destruction cannot fail. */
    ~FilterCard() override;

    /** Returns the schema ID prefix, for example "Filter 1 " or "Source 1 Filter ". */
    const juce::String& prefix() const noexcept { return prefix_; }
    /** Shows a model. Each control gets its value from the model, or the fixture value. */
    void setModel(FilterCardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const FilterCardModel& model() const noexcept { return model_; }
    /** Sets the one callback for all control events. An empty callback drops each event. */
    void setActionCallback(ControlEventCallback callback);
    /** Returns the field control or its LabelClip for a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the response graph. */
    const CurveGraph& response() const noexcept { return response_; }
    /** Returns the help area over the response graph. */
    HelpZone& responseHelp() noexcept { return responseHelp_; }
    /** Returns a tone arrow of the Source style: false is Previous, true is Next. */
    GlyphButton& toneArrow(bool next) noexcept { return next ? nextTone_ : previousTone_; }
    /** Returns the tone stage group. */
    juce::Component& tone() noexcept { return tone_; }
    /**
     * Returns the canvas rectangle of the filter type panel of a shared strip.
     * The Filter 1 panel is the measured Equator2 panel. The Filter 2 panel is
     * derived: it has the same offset from the Filter 2 strip. The type
     * selector opens its tile panel in this rectangle. A source filter returns
     * an empty rectangle, so its panel opens next to the selector.
     */
    juce::Rectangle<int> typePanelBounds() const;

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the strip surface and the title. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** Draws the veil of a source filter that is off. JUCE calls it on the message thread. */
    void paintOverChildren(juce::Graphics&) override;

private:
    juce::String field(const juce::String& suffix) const { return prefix_ + suffix; }
    bool poweredOff() const;
    std::vector<juce::Component*> shownKnobs() const;
    void send(const ControlEvent& event);

    Style style_;
    int number_;
    juce::String prefix_;
    juce::String title_;
    FilterCardModel model_;
    ControlEventCallback callback_;
    FieldControls fields_;
    CurveGraph response_;
    HelpZone responseHelp_ { response_ };
    juce::Component tone_;
    GlyphButton previousTone_ { GlyphButton::Glyph::Previous, GlyphButton::Role::Button };
    GlyphButton nextTone_ { GlyphButton::Glyph::Next, GlyphButton::Role::Button };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FilterCard)
};
} // namespace solstice::ui
