#pragma once

#include "components/CurveGraph.h"
#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

/**
 * Parts that SourceCard, FilterCard, MacroPad, WavetableSlots, and
 * PianoKeytracking share: their action events, the label groups, the
 * captioned flow of grids, and the static waveform preview. The generated
 * controls come from SchemaControls.
 */
namespace solstice::ui
{
/**
 * Request to open or close the advanced area of a composite. The ID is the
 * composite ID. The composite sends it on the JUCE message thread. The owner
 * must lay out the composite again, because its height changes. The event is
 * a copy. The receiver can keep it.
 */
struct AdvancedEvent
{
    juce::String id;
    bool open { false };
};

/**
 * Request to select a composite. The ID is the composite ID. The composite
 * sends it on the JUCE message thread when the user clicks its background.
 * The event is a copy. The receiver can keep it.
 */
struct SelectEvent
{
    juce::String id;
};

/**
 * One rule that puts a spec into a captioned group. The rule matches a label
 * that starts with the prefix. If strip is true, the shown label loses the
 * prefix and the suffix. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct LabelGroupRule
{
    juce::String caption;
    juce::String prefix;
    juce::String suffix;
    bool strip { true };
};

/** One captioned group of specs. The pointers stay in the static catalog. Plain data. It cannot fail. */
struct SpecGroup
{
    juce::String caption;
    std::vector<const ControlSpec*> specs;
};

/**
 * The specs of a section, split by placement and by label rule. Plain data.
 * The pointers stay in the static catalog. It cannot fail.
 */
struct SplitSpecs
{
    /** Primary Toggle and Stepper specs that no rule matches, for example the type and the switches. */
    std::vector<const ControlSpec*> header;
    /** Other Primary specs. The default group is first. Empty groups are left out. */
    std::vector<SpecGroup> groups;
    /** Advanced specs in catalog order. */
    std::vector<const ControlSpec*> advanced;
};

/**
 * Splits visible specs with the rules. The first rule that matches a label
 * takes the spec. The default caption names the group of the other knobs. A
 * Hidden spec must not be in the list. Any thread can call it. Allocation can
 * throw an exception.
 */
SplitSpecs splitSpecs(const std::vector<const ControlSpec*>& specs,
                      const std::vector<LabelGroupRule>& rules,
                      const juce::String& defaultCaption);

/**
 * Returns the label function for SchemaControlGrid that applies the strip
 * rules. A spec that no rule matches keeps its label. Any thread can call the
 * function. Allocation can throw an exception.
 */
ControlLabel ruleLabel(std::vector<LabelGroupRule> rules);

/**
 * One captioned component in a composite flow: a grid, a graph, or a preview.
 * The width function gives the preferred width. The height function gives the
 * height for a width. layoutFlow writes the bounds, the caption bounds, and
 * the divider flag. The divider is a hairline before an item that is not
 * first on its line. Use it on the JUCE message thread.
 */
struct FlowItem
{
    juce::String caption;
    juce::Component* component { nullptr };
    std::function<int()> width;
    std::function<int(int)> height;
    juce::Rectangle<int> bounds;
    juce::Rectangle<int> captionBounds;
    bool divider { false };
};

/**
 * Places the items from left to right and starts a new line when an item does
 * not fit. An item wider than the area gets the area width. An item with no
 * height takes no space. Returns the used height. If apply is false, it only
 * measures. Call it on the JUCE message thread. It cannot fail.
 */
int layoutFlow(std::vector<FlowItem>& items, juce::Rectangle<int> area, bool apply);

/**
 * Draws the captions and the dividers of the items at the bounds of the last
 * layoutFlow call. Call it on the JUCE message thread. It cannot fail.
 */
void paintFlow(juce::Graphics& graphics, const std::vector<FlowItem>& items, bool enabled);

/**
 * Lays out a composite from top to bottom: the header grid, the flow items,
 * and the advanced area. An empty header or advanced area takes no space.
 * Returns the used height. If apply is false, it only measures. Call it on
 * the JUCE message thread. It cannot fail.
 */
int layoutComposite(SchemaControlGrid& header,
                    std::vector<FlowItem>& body,
                    AdvancedArea& advanced,
                    juce::Rectangle<int> content,
                    bool apply);

/**
 * Draws a static waveform in a recessed well. The points are in graph space
 * from left to right. Fewer than two points draw a flat line. The preview is
 * fixture data and shows no audio. Call it on the JUCE message thread. It
 * cannot fail.
 */
void drawPreviewWell(juce::Graphics& graphics,
                     juce::Rectangle<float> area,
                     const std::vector<GraphPoint>& points,
                     bool enabled);
} // namespace solstice::ui
