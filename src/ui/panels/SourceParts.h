#pragma once

#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/HelpModel.h"
#include "components/Knob.h"
#include "components/SegmentedSelector.h"
#include "components/Toggle.h"
#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

/**
 * Parts that the SYNTH composites, MacroPad, and PianoKeytracking share:
 * their action events, the label groups, the captioned flow of grids, the
 * static waveform preview, the glyph buttons, and the fixed field controls.
 * The generated controls come from SchemaControls.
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

/**
 * Returns the help of the catalog topic with the ID, with the value and the
 * notices. A UI part with no topic of its own uses the topic of the field
 * that it shows. An empty value gives no value line. An ID with no topic
 * gives nothing. Any thread can call it. Allocation can throw an exception.
 * Pass a juce::String, because the catalogHelp of HelpModel.h also takes a
 * string literal.
 */
std::optional<HelpModel> catalogHelp(const juce::String& id,
                                     std::optional<juce::String> value = std::nullopt,
                                     std::vector<HelpNotice> notices = {});

/**
 * Returns the help of a field model from makeControlModel, with the value
 * text of the model if the help has no value, and the notices after the
 * notices of the model. A model with no help gives nothing. Any thread can
 * call it. Allocation can throw an exception.
 */
std::optional<HelpModel> fieldHelp(const ControlModel& model, const std::vector<HelpNotice>& notices = {});

/**
 * Small square button of the SYNTH source rows and filters. It shows a letter
 * or a number, or it draws an arrow, a keyboard, or a pitch bend glyph. The
 * role gives the kind of control: a button sends one press, a toggle shows its
 * model value, and a badge shows the selected state with the accent fill. A
 * read-only badge looks like a badge, but it takes no click and no keyboard
 * focus.
 *
 * The model gives the ID, the accessible name, the value, and the state. A
 * toggle sends Commit with the other end of the range. A button sends Commit
 * with the value of its press. A badge sends no event: the owner reads the
 * click through onClick. A read-only badge sends no event and calls no
 * onClick. A disabled, read-only, or busy model sends no event.
 *
 * The button is a help target. setHelp sets the help and the accessible
 * description. A read of the help or the description sends no event.
 *
 * A disabled model keeps the component enabled, so the button keeps its
 * keyboard focus, its accessible title, and its help description. It draws
 * the disabled state, ignores clicks and keys, calls no onClick, and gives an
 * accessibility handler with no press or toggle action.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It cannot fail and writes no disk state.
 */
class GlyphButton final : public juce::Button, public SettableHelpTarget
{
public:
    /** The drawn content. Text draws the text of the constructor. */
    enum class Glyph
    {
        Text,
        Previous,
        Next,
        Keyboard,
        PitchBend
    };

    /** The kind of control. */
    enum class Role
    {
        Button,
        Toggle,
        Badge,
        ReadOnlyBadge
    };

    /** Construction cannot fail. */
    GlyphButton(Glyph glyph, Role role, juce::String text = {});

    /** Shows a model. The model ID is the component ID. The label is the accessible title and the tooltip. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return model_; }
    /** Sets the help. The full help text is the accessible description. Nothing removes the description. */
    void setHelp(std::optional<HelpModel> help);
    /** Sets the value that a Button role sends on a press. */
    void setPressValue(double value) noexcept { pressValue_ = value; }
    /** Sets the one callback for the events of the Toggle and Button roles. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns the glyph. */
    Glyph glyph() const noexcept { return glyph_; }
    /** Returns the role. */
    Role role() const noexcept { return role_; }
    /** Returns true if a toggle is on or a badge is selected. */
    bool isOn() const noexcept;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    /** JUCE calls this method on the message thread after a click. */
    void clicked() override;
    /** JUCE calls these methods on the message thread. A disabled model ignores the mouse press and the keys. */
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    /** JUCE calls this method on the message thread. A disabled model gives a handler with no actions. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;

    Glyph glyph_;
    Role role_;
    juce::String text_;
    ControlModel model_;
    double pressValue_ { 0.0 };
    ControlEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlyphButton)
};

/**
 * Holds one ComboBox or SegmentedSelector without its label line. The
 * editor rows have no space for the label line, so the holder clips it. The
 * control keeps its label as the accessible name. The holder passes clicks
 * to the control and to the component under it.
 *
 * Its parent owns it. The holder owns the control. Construct and use it on the
 * JUCE message thread. It cannot fail.
 */
class LabelClip final : public juce::Component
{
public:
    /** Takes ownership of the control. */
    explicit LabelClip(std::unique_ptr<juce::Component> control);
    /** Returns the control. */
    juce::Component& control() const noexcept { return *control_; }
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    std::unique_ptr<juce::Component> control_;
};

/**
 * A transparent help area over one display component, such as a graph, a
 * status badge, or a line of text. The display takes no pointer input, so
 * the zone takes the pointer for it and gives its help. The zone follows the
 * bounds and the visibility of the display. It draws nothing, takes no
 * keyboard focus, and is not in the accessibility tree. setHelp puts the
 * full help text into the accessible description of the display.
 *
 * The zone sends no event. A click on the zone reaches the mouse listeners
 * of its ancestors only. The owner adds the zone to the parent of the
 * display, above the display in the child order. The display must exist for
 * the full life of the zone. Construct and use it on the JUCE message
 * thread. It cannot fail.
 */
class HelpZone final : public juce::Component, public SettableHelpTarget, private juce::ComponentListener
{
public:
    /** Starts to follow the display. */
    explicit HelpZone(juce::Component& display);
    /** Stops to follow the display. */
    ~HelpZone() override;

    /** Sets the help. The full help text is the accessible description of the display. */
    void setHelp(std::optional<HelpModel> help);
    /** Returns the display. */
    juce::Component& display() const noexcept { return display_; }

    /** JUCE calls this method on the message thread when the zone gets a parent. */
    void parentHierarchyChanged() override;

private:
    void componentMovedOrResized(juce::Component&, bool, bool) override;
    void componentVisibilityChanged(juce::Component&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void follow();

    juce::Component& display_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HelpZone)
};

/**
 * Holds one control that has no help of its own, for example an
 * ActionButton, and gives its help. The control fills the frame. The frame
 * passes clicks to the control. setHelp puts the full help text into the
 * accessible description of the control.
 *
 * Its parent owns it. The owner of the control keeps the control alive while
 * the frame exists. Construct and use it on the JUCE message thread. It
 * cannot fail.
 */
class HelpFrame final : public juce::Component, public SettableHelpTarget
{
public:
    /** Adds the control as the child of the frame. Its visibility does not change. */
    explicit HelpFrame(juce::Component& control);

    /** Sets the help. The full help text is the accessible description of the control. */
    void setHelp(std::optional<HelpModel> help);
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    juce::Component& control_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HelpFrame)
};

/**
 * The value controls of a fixed editor layout. Each control binds one schema
 * ID from the catalog and shows a fixed label. The label is also the
 * accessible name. setValues sends each control its model from
 * makeControlModel, in the compact state. A control of a field that the
 * preset does not have is not visible. The owner can also hide a control with
 * show.
 *
 * The object owns each control and its LabelClip. The parent component of
 * each function shows the control, so the parent must stay alive while the
 * object exists, or the object must go first. A function that finds no
 * visible catalog spec for its ID makes no control and returns nullptr. Each
 * control event goes to the callback. Construct and use it on the JUCE
 * message thread. Allocation can throw an exception.
 */
class FieldControls
{
public:
    /** Copies the callback. */
    explicit FieldControls(ControlEventCallback callback);

    /** Adds a Knob. */
    Knob* knob(juce::Component& parent, const juce::String& id, const juce::String& label);
    /** Adds a Toggle switch. Its label shows at the right of the switch if the bounds have space for it. */
    Toggle* toggle(juce::Component& parent, const juce::String& id, const juce::String& label);
    /** Adds a GlyphButton with the Toggle or the Button role. */
    GlyphButton* glyph(juce::Component& parent,
                       const juce::String& id,
                       const juce::String& label,
                       GlyphButton::Glyph glyph,
                       GlyphButton::Role role,
                       const juce::String& text = {});
    /**
     * Adds the shared selector of makeControl in a LabelClip and returns the
     * clip. The selector shows the choices of the spec with their stored
     * values and opens the menu style of the spec.
     */
    LabelClip* selector(juce::Component& parent, const juce::String& id, const juce::String& label);
    /** Adds a SegmentedSelector with the options in a LabelClip and returns the clip. */
    LabelClip* segments(juce::Component& parent,
                        const juce::String& id,
                        const juce::String& label,
                        juce::StringArray options);

    /**
     * Sends a model to each control. A disabled set sends no event. The
     * controls of the unavailable schema IDs show the disabled state and send
     * no event. Each GlyphButton gets the help of the model from
     * makeControlModel, with the value text of the model.
     */
    void setValues(const ControlValues& values, bool enabled, const juce::StringArray& unavailable = {});
    /**
     * Sets a function that changes the model of the control of an ID after
     * makeControlModel and before the control gets it. setValues calls it with
     * the same values. For example, a rate shows a beat division while its
     * SYNC field is on. An unknown ID does nothing.
     */
    void setModelAdjuster(const juce::String& id, std::function<void(ControlModel&, const ControlValues&)> adjust);
    /** Shows or hides each control of an ID. The control of a missing field stays hidden. */
    void show(const juce::String& id, bool shown);
    /** Returns the first placed component of an ID: the control, or its LabelClip. Returns nullptr for an unknown ID. */
    juce::Component* placed(const juce::String& id) const;
    /** Returns the IDs of all controls, in the order of their creation. */
    juce::StringArray ids() const;

private:
    struct Entry
    {
        const ControlSpec* spec;
        juce::String label;
        juce::Component* control;
        juce::Component* placed;
        bool shown;
        bool present;
        std::function<void(ControlModel&, const ControlValues&)> adjust;
    };

    Entry* add(const juce::String& id, const juce::String& label);
    void apply(Entry& entry, const ControlValues& values, bool enabled);

    template <typename Control>
    Control* own(std::unique_ptr<Control> control)
    {
        auto* raw = control.get();
        owned_.push_back(std::move(control));
        return raw;
    }

    ControlEventCallback callback_;
    std::vector<Entry> entries_;
    std::vector<std::unique_ptr<juce::Component>> owned_;

    JUCE_DECLARE_NON_COPYABLE(FieldControls)
};

/**
 * One send cell on ROUTING. It holds one Knob and centres it in the cell. A
 * modulated cell draws a dashed ring around the dial, so a send with a
 * modulation connection differs from a plain send. The cell has no input of
 * its own: clicks go to the knob or to the component under the cell.
 *
 * Its parent owns it. The knob is a child of the cell, and its owner keeps it
 * alive while the cell exists. Construct and use it on the JUCE message
 * thread. It cannot fail.
 */
class SendCell final : public juce::Component
{
public:
    /**
     * The destination of the send. A FilterSend draws a bright value arc and
     * an OutputSend a grey arc, as the ROUTING mock shows.
     */
    enum class Role
    {
        FilterSend,
        OutputSend
    };

    /** Construction cannot fail. The cell starts with the OutputSend role. */
    SendCell();

    /** Sets the role and repaints. */
    void setRole(Role role);
    /** Returns the role. */
    Role role() const noexcept { return role_; }
    /** Shows or hides the modulation ring. */
    void setModulated(bool modulated);
    /** Returns true if the cell shows the modulation ring. */
    bool modulated() const noexcept { return modulated_; }
    /** Returns the knob of the cell, or nullptr before the owner adds one. */
    Knob* knob() const;

    /** Centres the knob. JUCE calls it on the message thread. It cannot fail. */
    void resized() override;
    /** Draws the modulation ring over the knob. JUCE calls it on the message thread. It cannot fail. */
    void paintOverChildren(juce::Graphics&) override;

private:
    Role role_ { Role::OutputSend };
    bool modulated_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SendCell)
};

/**
 * The kind of a SYNTH source from its "Source N Type" field. A missing field
 * or an unknown value gives Unknown. Any thread can call it. It cannot fail.
 */
enum class SourceKind
{
    Wavetable,
    Sampler,
    Noise,
    Granular,
    Unknown
};

/** Returns the kind of a source: 1 is Source 1. Any thread can call it. Allocation can throw an exception. */
SourceKind sourceKind(const ControlValues& values, int source);

/** Returns true for a Sampler or Granular source. These sources play an instrument. Any thread can call it. It cannot fail. */
constexpr bool playsInstrument(SourceKind kind) noexcept
{
    return kind == SourceKind::Sampler || kind == SourceKind::Granular;
}
} // namespace solstice::ui
