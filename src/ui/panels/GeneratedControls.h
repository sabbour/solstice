#pragma once

#include "components/ActionButton.h"
#include "components/CurveGraph.h"
#include "components/SectionTile.h"
#include "components/ValueControl.h"
#include "schema/ControlCatalog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Control values by schema ID. A missing ID shows the fixture value of its
 * spec. An ID outside the composite has no effect. Plain data. Any thread can
 * make or copy it. It cannot fail.
 */
using ControlValues = std::map<juce::String, double>;

/**
 * Request to open or close the advanced area of a composite. The ID is the
 * composite ID. The composite sends it on the JUCE message thread. The event
 * is a copy. The receiver can keep it.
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
struct ControlGroupRule
{
    juce::String caption;
    juce::String prefix;
    juce::String suffix;
    bool strip { true };
};

/**
 * One captioned group of controls in a flow layout. An empty caption draws no
 * caption line. A note is a caption line under the control at the same index.
 * layoutFlow writes the group, caption, and note bounds and the divider flag.
 * The divider is a hairline before a group that is not first on its line.
 * Plain data that points to components of the composite. Use it on the JUCE
 * message thread.
 */
struct FlowGroup
{
    juce::String caption;
    std::vector<juce::Component*> controls;
    std::vector<juce::String> notes;
    juce::Rectangle<int> bounds;
    juce::Rectangle<int> captionBounds;
    std::vector<juce::Rectangle<int>> noteBounds;
    bool divider { false };
};

/**
 * Places the controls of each group from left to right and wraps to a new
 * line when a group does not fit. A group wider than the area wraps its own
 * controls. The cell width of a Knob, Toggle, or Stepper fits its label.
 * Another component keeps its width. Returns the used height. If apply is
 * false, it only measures. Call it on the JUCE message thread. It cannot fail.
 */
int layoutFlow(std::vector<FlowGroup>& groups, juce::Rectangle<int> area, bool apply);

/**
 * Draws the captions, the notes, and the dividers of the groups at the bounds
 * of the last layoutFlow call. Call it on the JUCE message thread. It cannot fail.
 */
void paintFlow(juce::Graphics& graphics, const std::vector<FlowGroup>& groups, bool enabled);

/**
 * Draws the state of a composite tile over its frame: a selection outline and
 * a modified marker at the right of the title row. Call it on the JUCE message
 * thread. It cannot fail.
 */
void paintTileState(juce::Graphics& graphics, const SectionTile& tile, bool selected, bool modified);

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

/**
 * Value controls of one or more catalog sections, made through ControlFactory.
 * It makes one control for each Primary or Advanced spec and none for a
 * Hidden spec. It sorts the controls into groups with the rules. A Primary
 * Toggle or Stepper that no rule matches goes into the header. It also makes
 * the button that opens the advanced area, if the sections have an Advanced
 * spec. The button ID is "advanced".
 *
 * The composite owns the instance and passes itself as the parent. The
 * instance adds each control and the button to the parent as children. It
 * must be destroyed before the parent. Construct and use it on the JUCE
 * message thread. An unknown section gives no controls. It cannot fail.
 * Allocation can throw an exception.
 */
class GeneratedControls final
{
public:
    /**
     * One generated control and its spec. The spec points into the static
     * catalog. The label is the shown label. The group is 0 for the default
     * group, or the rule index plus 1. A header entry goes into the header row.
     */
    struct Entry
    {
        const ControlSpec* spec;
        std::unique_ptr<juce::Component> control;
        juce::String label;
        int group;
        bool header;
    };

    /**
     * Makes the controls. Each control sends its events through the callback.
     * The advanced button calls the advanced function with the requested state.
     */
    GeneratedControls(juce::Component& parent,
                      const std::vector<juce::String>& sections,
                      std::vector<ControlGroupRule> rules,
                      juce::String defaultCaption,
                      ControlEventCallback callback,
                      std::function<void(bool open)> advanced);

    /**
     * Sends a model to each control with the value from the map, or the
     * fixture value. Shows the advanced controls only if advancedOpen is true.
     */
    void setState(const ControlValues& values, bool enabled, bool compact, bool advancedOpen);

    /** Returns the entries in catalog order. */
    const std::vector<Entry>& entries() const noexcept { return entries_; }
    /** Returns the control with a schema ID, or nullptr. */
    juce::Component* find(const juce::String& schemaId) const;
    /** Returns the value from the map, or the fixture value. A spec outside the entries returns its fixture value. */
    static double valueOf(const ControlSpec& spec, const ControlValues& values);
    /** Returns true if a value in the map differs from the fixture value of its entry. */
    bool modified(const ControlValues& values) const;

    /** Returns the header controls of the Primary placement. */
    std::vector<juce::Component*> header() const;
    /** Returns the groups of a placement in rule order. The default group is first. Empty groups are left out. */
    std::vector<FlowGroup> groups(ControlPlacement placement) const;
    /** Returns the advanced button, or nullptr if no spec is Advanced. */
    ActionButton* advancedButton() const noexcept { return advancedButton_.get(); }
    /** Returns true if the last state opened the advanced area. */
    bool advancedOpen() const noexcept { return advancedOpen_; }

private:
    std::vector<ControlGroupRule> rules_;
    juce::String defaultCaption_;
    std::vector<Entry> entries_;
    std::unique_ptr<ActionButton> advancedButton_;
    std::function<void(bool)> advanced_;
    bool advancedOpen_ { false };
    int advancedCount_ { 0 };

    JUCE_DECLARE_NON_COPYABLE(GeneratedControls)
};
} // namespace solstice::ui
