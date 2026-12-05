#pragma once

#include "components/SegmentedSelector.h"
#include "panels/EditorModel.h"

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace solstice::ui
{
/**
 * Section tile for a group of catalog sections with the same layout, for
 * example "Envelope 2" to "Envelope 5". Each section is one instance. A
 * segmented selector shows one instance at a time.
 *
 * Each instance splits its visible specs with splitSpecs. Primary toggles and
 * steppers go into a header grid. Primary knobs go into a body grid. Advanced
 * specs go into an AdvancedArea. Hidden specs never appear. layoutComposite
 * places the parts. A graph can be beside the body grid or under it. The
 * grids of the other instances stay in the tree but are not visible. The
 * tallest instance sets the tile height, so a selection change keeps the
 * size. The advanced areas of all instances open and close together. The
 * tile shows the modified marker if a value differs from its fixture value.
 *
 * The editor sends a ControlEvent for each control event. It sends a
 * SelectEvent with the section name after the user selects an instance. It
 * sends an AdvancedEvent with the tile title after the disclosure button
 * changes the open state. The owner must lay out the editor again after an
 * AdvancedEvent, because its height changes.
 *
 * The parent owns the editor. The editor owns its grids, areas, selector, and
 * graph. Construct, update, and use it on the JUCE message thread. It writes
 * no disk state. A disabled model sends no ControlEvent. The constructor can
 * throw an exception on allocation. No other function fails.
 */
class InstanceEditor final : public SectionTile
{
public:
    /** Makes the grids of each section. An unknown section gets an instance with no controls. */
    InstanceEditor(juce::String title, std::vector<std::string_view> sections);
    /** Destruction cannot fail. */
    ~InstanceEditor() override;

    /** Shows a model in each grid and updates the modified marker. */
    void setModel(PanelModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PanelModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(EditorActionCallback callback);
    /** Sets the function that runs after the selected instance changes, before the SelectEvent. */
    void setSelectionCallback(std::function<void()> callback);

    /** Shows an instance. An index outside the sections does nothing. It sends no action. */
    void selectInstance(int index);
    /** Returns the index of the shown instance. */
    int selectedInstance() const noexcept { return selected_; }
    /** Returns the sections in instance order. */
    const std::vector<std::string_view>& sections() const noexcept { return sections_; }

    /** Returns the visible spec with a label in an instance, or nullptr. */
    const ControlSpec* findSpec(int instance, std::string_view label) const;
    /** Returns the control for a schema ID in any instance, or nullptr. The editor owns it. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the advanced area of an instance. The index must be a valid instance. The editor owns it. */
    AdvancedArea& advanced(int instance) const { return *instances_[static_cast<std::size_t>(instance)].advanced; }
    /** Returns the instance selector. The editor owns it. */
    SegmentedSelector& selector() noexcept { return selector_; }

    /** Opens or closes the advanced area of each instance. It sends no action. */
    void setAdvancedOpen(bool open);
    /** Returns true if the advanced areas show their grids. */
    bool isAdvancedOpen() const noexcept { return advancedOpen_; }

    /**
     * Takes ownership of a graph. The height function gives the graph height.
     * The graph is beside the body grid if the content is wide enough.
     * Otherwise it is under the grid at the full width.
     */
    void setGraph(std::unique_ptr<juce::Component> graph, std::function<int()> height);

    /** Returns true if a control value in any instance differs from its fixture value. */
    bool hasModifiedValue() const;
    /** Returns the tile height for a width. The tallest instance sets it. */
    int heightForWidth(int width) const;

    /** Draws the tile and the dividers of the shown instance. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    struct Instance
    {
        std::vector<const ControlSpec*> specs;
        std::unique_ptr<SchemaControlGrid> header;
        std::unique_ptr<SchemaControlGrid> body;
        std::unique_ptr<AdvancedArea> advanced;
    };

    std::vector<FlowItem> bodyItems(int index, int contentWidth) const;
    int layoutInstance(int index, int width, bool apply);
    int measureInstance(int index, int width) const;
    void send(EditorAction action);
    void syncSelector();
    void syncVisibility();

    std::vector<std::string_view> sections_;
    std::vector<Instance> instances_;
    SegmentedSelector selector_;
    std::unique_ptr<juce::Component> graph_;
    std::function<int()> graphHeight_;
    std::vector<FlowItem> shownItems_;
    PanelModel model_;
    EditorActionCallback callback_;
    std::function<void()> selectionCallback_;
    int selected_ { 0 };
    bool advancedOpen_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstanceEditor)
};
} // namespace solstice::ui
