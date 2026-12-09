#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/ScrollPanel.h"
#include "components/StatusBadge.h"
#include "components/TextLine.h"
#include "panels/FilterCard.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a SourcePanel. The owner makes a copy for each update. The
 * display is a fixture shape in graph space: the wavetable of a Wavetable
 * source, or the signal of another source. It shows no audio. The content
 * name shows in a Sampler or Granular source. Plain data. Any thread can make
 * or copy it. Allocation can throw an exception.
 */
struct SourcePanelModel
{
    ControlValues values;
    std::vector<GraphPoint> display;
    juce::String contentName;
    bool enabled { true };
};

/**
 * The expanded source in the SYNTH center. It fills tokens::canvas::synthCenter.
 * The "Source N Type" value selects the state:
 *
 * - Wavetable: the Wavetable group with the display, WT Pos, MORPH, Detune,
 *   Unison, Symmetry, and Spread, then the FM and RING MOD groups, then the
 *   local filter.
 * - Noise: the noise display, the noise type, Width, and Density, then the
 *   local filter.
 * - Sampler, Granular, or an unknown type: the type and the content in the
 *   read-only state, a READ-ONLY badge, and the reason. A Sampler source also
 *   shows its stored Start Offset and Normalisation as read-only controls
 *   beside the display.
 *
 * The local filter shows in every state.
 *
 * Help: each display and each read-only part gives the catalog help of the
 * field that it shows. The Wavetable display gives the WT Pos topic, and the
 * noise display gives the noise type topic, or the source type topic for a
 * source with no noise type field. In the read-only state, the display, the
 * READ-ONLY badge, and the reason give the source type topic with an
 * Unsupported notice, and the stored content gives the
 * "synth.source-content" topic with the same notice. The notice has the
 * reason and the type change that makes the source editable. The MORE button
 * gives the "synth.source-more" topic. The help of the field controls comes
 * from FieldControls.
 *
 * The source fields that have no place in the row, in these groups, or in the
 * ROUTING sends are in a MORE area. The MORE button at the top
 * right opens the area over the groups. The open state is view state. Each
 * field control sends a ControlEvent with its schema ID. A disabled model
 * sends no event. The panel does not store a committed value. The owner
 * sends a new model.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback must not delete the panel. A source number outside 1
 * to 6 gives a panel with no field controls. It cannot fail and writes no
 * disk state.
 */
class SourcePanel final : public juce::Component
{
public:
    /** Makes the expanded panel of "Source N". Allocation can throw an exception. */
    explicit SourcePanel(int source);
    /** Destruction cannot fail. */
    ~SourcePanel() override;

    /** Returns the catalog section name, for example "Source 1". */
    const juce::String& section() const noexcept { return section_; }
    /** Shows a model. */
    void setModel(SourcePanelModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SourcePanelModel& model() const noexcept { return model_; }
    /** Returns the source kind of the last model. */
    SourceKind kind() const noexcept { return kind_; }
    /** Sets the one callback for all control events. An empty callback drops each event. */
    void setActionCallback(ControlEventCallback callback);

    /** Returns the field control or its LabelClip for a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the Wavetable group. */
    juce::Component& wavetableGroup() noexcept { return wavetable_; }
    /** Returns the display of the Wavetable group. */
    CurveGraph& wavetableDisplay() noexcept { return wavetableDisplay_; }
    /** Returns the FM group. */
    juce::Component& fmGroup() noexcept { return fm_; }
    /** Returns the RING MOD group. */
    juce::Component& ringModGroup() noexcept { return ringMod_; }
    /** Returns the Noise group. */
    juce::Component& noiseGroup() noexcept { return noise_; }
    /** Returns the read-only group. */
    juce::Component& readOnlyGroup() noexcept { return readOnly_; }
    /** Returns the local filter. */
    FilterCard& filter() noexcept { return filter_; }
    /** Returns the MORE button. */
    ActionButton& moreButton() noexcept { return moreButton_; }
    /** Returns the help frame of the MORE button. */
    HelpFrame& moreHelp() noexcept { return moreHelp_; }
    /** Returns the display of the Noise group. */
    CurveGraph& noiseDisplay() noexcept { return noiseDisplay_; }
    /** Returns the stored content selector of the read-only state. */
    ComboBox& storedContent() noexcept { return *content_; }
    /**
     * Returns a help area: 0 is the Wavetable display, 1 the noise display, 2
     * the read-only display, 3 the READ-ONLY badge, and 4 the reason. The
     * index must be 0 to 4.
     */
    HelpZone& helpZone(int index) noexcept { return *helpZones_[static_cast<std::size_t>(index)]; }
    /** Returns the grid of the MORE area. */
    SchemaControlGrid& moreGrid() noexcept { return *moreGrid_; }
    /** Returns true if the MORE area shows. */
    bool isMoreOpen() const noexcept { return moreOpen_; }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the group surfaces and titles. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;

private:
    class MoreArea;

    void send(const ControlEvent& event);
    void updateKind();
    void setMoreOpen(bool open);

    juce::String section_;
    SourcePanelModel model_;
    SourceKind kind_ { SourceKind::Wavetable };
    ControlEventCallback callback_;
    bool moreOpen_ { false };

    juce::Component wavetable_;
    juce::Component fm_;
    juce::Component ringMod_;
    juce::Component noise_;
    juce::Component readOnly_;
    FieldControls fields_;
    CurveGraph wavetableDisplay_;
    CurveGraph noiseDisplay_;
    CurveGraph readOnlyDisplay_;
    ComboBox* content_ { nullptr };
    std::unique_ptr<LabelClip> contentClip_;
    StatusBadge readOnlyBadge_;
    TextLine reason_ { tokens::type::detail };
    HelpZone wavetableHelp_ { wavetableDisplay_ };
    HelpZone noiseHelp_ { noiseDisplay_ };
    HelpZone readOnlyHelp_ { readOnlyDisplay_ };
    HelpZone badgeHelp_ { readOnlyBadge_ };
    HelpZone reasonHelp_ { reason_ };
    std::array<HelpZone*, 5> helpZones_ { &wavetableHelp_, &noiseHelp_, &readOnlyHelp_, &badgeHelp_, &reasonHelp_ };
    std::unique_ptr<SchemaControlGrid> storedControls_;
    FilterCard filter_;
    ActionButton moreButton_ { "MORE", ActionButton::Variant::Secondary };
    HelpFrame moreHelp_ { moreButton_ };
    std::unique_ptr<SchemaControlGrid> moreGrid_;
    std::unique_ptr<MoreArea> moreArea_;
    std::unique_ptr<ScrollPanel> moreView_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourcePanel)
};
} // namespace solstice::ui
