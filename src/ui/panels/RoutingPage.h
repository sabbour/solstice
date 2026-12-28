#pragma once

#include "panels/SourceCard.h"
#include "panels/SynthStructure.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace solstice::ui
{
/**
 * View model for RoutingPage. The values give every send, the source
 * headers, the filter configuration, and the filter power switches. A missing
 * ID shows the fixture value. The structure gives the wavetable list and the
 * stored content name of each source header, and the modulation connections.
 * A send whose schema ID is the destination of a connection shows the
 * modulation ring. The owner makes a copy for each update. Plain data. Any
 * thread can make or copy it. Allocation can throw an exception.
 */
struct RoutingPageModel
{
    ControlValues values;
    bool enabled { true };
    SynthStructure structure;
};

/**
 * One tile of FILTER CONFIGURATION. It draws the diagram of one way to
 * connect Filter 1 and Filter 2, with its name under the diagram. The tile
 * of the stored choice shows the selected state.
 *
 * The model is the model of the "Filter Routing Type" field. When the field
 * is editable, selecting a tile sends a commit for its raw choice. Otherwise
 * the tile only shows the stored choice. The tile stays enabled and takes
 * keyboard focus in each state, so the pointer and the keyboard can read its
 * help. A disabled model prevents edits but does not remove its help target.
 *
 * The tile is a help target. Its help is the catalog topic of the field with
 * the stored choice as the value, a line that names the tile and the stored
 * configuration, and the read-only notice of the field. The accessible
 * description has the same notices, summary, detail, and choices.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It cannot fail and writes no disk state.
 */
class ConfigurationTile final : public juce::Button, public HelpTarget
{
public:
    /** The four filter configurations in field order. */
    enum class Diagram
    {
        Serial,
        Parallel,
        Summed,
        Mixed
    };

    /** Makes the tile of a diagram. The name is the visible label, for example "SERIAL". Construction cannot fail. */
    ConfigurationTile(Diagram diagram, juce::String name, double raw);

    /** Shows the field model. The tile keeps its own name as the accessible title. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return model_; }
    /** Returns the visible label. */
    const juce::String& name() const noexcept { return name_; }
    /** Returns the stored raw value of the tile. */
    double raw() const noexcept { return raw_; }
    /** Returns true if the model value is the raw value of the tile. */
    bool selected() const noexcept;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    /**
     * Returns the help of the field for this tile, or nothing if the field
     * has no catalog topic. Call it on the JUCE message thread. Allocation can
     * throw an exception.
     */
    std::optional<HelpModel> helpModel() const override;

private:
    Diagram diagram_;
    juce::String name_;
    double raw_;
    ControlModel model_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ConfigurationTile)
};

/**
 * ROUTING page. It fills the top panel of the fixed editor canvas with the
 * layout of the ROUTING mock. Sources 1 to 3 are in the left stack and
 * Sources 4 to 6 in the right stack, one SourceCard in the Routing style in
 * each row: the source header and the five send knobs. The center shows the
 * FILTER CONFIGURATION tiles above the RING MOD sends. The bottom row shows
 * the FILTER 1 output, OUTPUTS (VCAS), and the FILTER 2 output. The
 * rectangles come from tokens::canvas. The lower workspace is a separate
 * component that AppShell places under the page.
 *
 * Each control is bound to its schema field. "Input N" is the output of
 * Filter N. A send of a powered-off source and an output of a powered-off
 * filter show the disabled state and send no event. The power switches stay
 * live. In the Serial configuration, Filter 1 feeds Filter 2, so the sends
 * of the sources and of the ring mod to Filter 2 show the disabled state and
 * send no event, as the Equator2 manual says. The page shows no control for
 * "Ring Mod Enabled", as in Equator2.
 * The preset keeps the stored bytes of that field.
 *
 * Each send, output, and power switch shows the catalog help of its schema
 * ID. A control that the page turns off also gets the reason in its help and
 * in its accessible description: Serial for a send to Filter 2, a
 * powered-off source for its sends, and a powered-off filter for its
 * outputs. Each reason gives the next action. A page that accepts no edits,
 * or a field of a locked preset, gets no page reason, because the owner
 * notices give the reason and the next action. The app gives the ROUTING page
 * topic through the shell page help.
 *
 * Each ControlEvent goes to the control callback. The page does not store a
 * committed value. The owner sends a new model. A content choice in a source
 * header goes to the content callback, and the page then shows the content
 * that the content lookup gives. Without a lookup, a Wavetable header shows
 * the wavetable with its stored name, and a Sampler or Granular header shows
 * its stored instrument. With structuralEdits, a Sampler or Granular header
 * lists the structure instruments, and an instrument with no sample set on
 * this computer cannot be chosen. The number badges are read-only. They
 * show the selected SYNTH source, and a click on a row selects nothing.
 *
 * The app owns the page. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state and calls no plugin. A disabled model sends
 * no event. Allocation can throw an exception. Other operations cannot fail.
 */
class RoutingPage final : public juce::Component
{
public:
    /** Receives a content choice of a source header. The callback must not delete the page. */
    using ContentCallback = std::function<void(const ContentEvent&)>;
    /** Returns the wavetable or instrument index that SYNTH shows for a source, 0 for Source 1, or -1. */
    using ContentLookup = std::function<int(int)>;

    /** Makes the panels at the fixture values. Source 1 is selected. */
    RoutingPage();
    /** Destruction cannot fail. */
    ~RoutingPage() override;

    /** Shows a model in each panel. */
    void setModel(RoutingPageModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const RoutingPageModel& model() const noexcept { return model_; }
    /** Sets the one callback for all preset edits. An empty callback drops each edit. */
    void setControlCallback(ControlEventCallback callback);
    /** Sets the callback for content choices. An empty callback drops each choice. */
    void setContentCallback(ContentCallback callback);
    /**
     * Sets the callback for the content browser requests of the source
     * headers: ContentRefresh, ContentImport, and ContentReveal. A
     * ContentEvent goes to the content callback. An empty callback drops each
     * request. The callback runs on the JUCE message thread and must not
     * delete the page.
     */
    void setContentBrowserCallback(std::function<void(const ContentBrowserAction&)> callback);
    /** Sets the content lookup. The page reads it for each update and when it is added to a parent. */
    void setContentLookup(ContentLookup lookup);
    /** Shows the selected SYNTH source on its badge: 0 is Source 1. No value, or an index outside 0 to 5, marks none. */
    void setSelectedSource(std::optional<int> source);
    /** Returns the source that the badges mark. */
    std::optional<int> selectedSource() const noexcept { return selected_; }

    /** Returns a source row: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    SourceCard& source(int index) noexcept { return *sources_[static_cast<std::size_t>(index)]; }
    /** Returns the left stack (0) or the right stack (1). The page owns it. */
    juce::Component& sourceStack(int side) noexcept { return stacks_[static_cast<std::size_t>(side)]; }
    /** Returns the center panel. The page owns it. */
    juce::Component& center() noexcept;
    /** Returns the FILTER CONFIGURATION area. The page owns it. */
    juce::Component& configuration() noexcept { return configuration_; }
    /** Returns a configuration tile: 0 is SERIAL. The index must be 0 to 3. The page owns it. */
    ConfigurationTile& tile(int index) noexcept { return *tiles_[static_cast<std::size_t>(index)]; }
    /** Returns the RING MOD sends. The page owns them. */
    juce::Component& ringMod() noexcept { return ringMod_; }
    /** Returns a RING MOD send cell: 0 is Filter 1. The index must be 0 to 4. The page owns it. */
    SendCell& ringModCell(int index) noexcept { return ringCells_[static_cast<std::size_t>(index)]; }
    /** Returns a bottom group: 0 is the FILTER 1 output, 1 is OUTPUTS (VCAS), 2 is the FILTER 2 output. The page owns it. */
    juce::Component& output(int group) noexcept;
    /** Returns a cell of a bottom group: 0 is FX 1, 1 is FX 2, 2 is Dry. The indexes must be 0 to 2. The page owns it. */
    SendCell& outputCell(int group, int index) noexcept;
    /** Returns the control of a schema ID outside the source rows, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;

    /** Places the panels at their canvas rectangles. JUCE calls it on the message thread. */
    void resized() override;
    /** Shows the current content of each source header. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    class Group;
    class Center;

    void updatePanels();
    void updateSources();
    void send(const ControlEvent& event);
    int contentIndex(int source) const;

    RoutingPageModel model_;
    ControlEventCallback callback_;
    ContentCallback contentCallback_;
    std::function<void(const ContentBrowserAction&)> browserCallback_;
    ContentLookup contentLookup_;
    std::optional<int> selected_ { 0 };

    std::array<std::unique_ptr<SourceCard>, 6> sources_;
    std::array<juce::Component, 2> stacks_;
    std::unique_ptr<Center> center_;
    juce::Component configuration_;
    std::array<std::unique_ptr<ConfigurationTile>, 4> tiles_;
    juce::Component ringMod_;
    std::array<SendCell, 5> ringCells_;
    std::array<std::unique_ptr<Group>, 3> outputs_;
    std::array<SendCell, 9> outputCells_;
    FieldControls powerFields_;
    FieldControls ringFields_;
    std::array<std::unique_ptr<FieldControls>, 3> outputFields_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingPage)
};
} // namespace solstice::ui
