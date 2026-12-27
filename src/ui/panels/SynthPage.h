#pragma once

#include "components/CurveGraph.h"
#include "components/TabButton.h"
#include "panels/EditorPanelState.h"
#include "panels/FilterCard.h"
#include "panels/SourceCard.h"
#include "panels/SourcePanel.h"
#include "panels/SynthStructure.h"

#include <array>
#include <memory>
#include <optional>

namespace solstice::ui
{
/**
 * One snapshot of the output for the SYNTH analyzer. The waveform is the
 * signal over time in graph space. The spectrum is the level over frequency
 * in graph space: X spans 20 Hz to 20 kHz on a log axis, and Y spans -72 dB
 * to 0 dB. An empty list shows that no output is available. Plain data. Any
 * thread can make or copy it. Allocation can throw an exception.
 */
struct AnalyzerSnapshot
{
    std::vector<GraphPoint> waveform;
    std::vector<GraphPoint> spectrum;
};

/** Returns true if both lists of two snapshots are equal. Any thread can call it. It cannot fail. */
inline bool operator==(const AnalyzerSnapshot& a, const AnalyzerSnapshot& b) noexcept
{
    return a.waveform == b.waveform && a.spectrum == b.spectrum;
}

/** Returns true if two snapshots are not equal. Any thread can call it. It cannot fail. */
inline bool operator!=(const AnalyzerSnapshot& a, const AnalyzerSnapshot& b) noexcept
{
    return !(a == b);
}

/**
 * View model for SynthPage. The owner makes a copy for each update. Plain
 * data. Any thread can make or copy it. Allocation can throw an exception.
 */
struct SynthPageModel
{
    ControlValues values; // a missing ID shows the fixture value
    SynthStructure structure;
    bool enabled { true };
    AnalyzerSnapshot analyzer;
};

/**
 * SYNTH page. It fills the top panel of the fixed editor canvas. Sources 1 to
 * 3 are in the left stack and Sources 4 to 6 in the right stack, one compact
 * SourceCard in each source row. The center shows the SourcePanel of the
 * selected source. With no selected source, the center shows the analyzer:
 * the WAVEFORM and SPECTRUM ANALYZER tabs over one graph well. The selected
 * tab shows its graph of the last AnalyzerSnapshot. The tab choice is view
 * state of the page and starts at WAVEFORM. The two
 * shared FilterCards are in the filter strips under the stacks. The
 * rectangles come from tokens::canvas. The lower workspace is a separate
 * component that AppShell places under the page.
 *
 * A source row click goes to the panel callback as a SelectSource action.
 * The owner applies it to the shared EditorPanelState and sends the new
 * selection with setSelectedSource. Without a panel callback, the page applies
 * the action to its own selection with applyPanelAction and sends the power
 * edit of a powered-off row to the edit callback.
 *
 * The content selector of a Wavetable source chooses a wavetable from the
 * structure list. With structuralEdits and a content callback, the page sends
 * the choice to the owner, which stores it in the preset. Otherwise the choice
 * is view state of the page. The row, its waveform, and the expanded source
 * show the chosen wavetable. With structuralEdits, the content selector of a
 * Sampler or Granular source lists the structure instruments and sends the
 * Instrument kind. An instrument with no sample set on this computer cannot be
 * chosen. Without structuralEdits, the row shows the stored instrument name.
 * With structuralEdits, the source type selector offers the four source types
 * and sends "Source N Type".
 *
 * Each structural control of the page gives catalog help: the composites
 * give the topics of the fields that they show or their own UI topics, and
 * the analyzer graphs give the SYNTH page topic. The page itself is not a
 * help target, so a point with no control gives the page topic of AppShell.
 *
 * The page sends each preset edit to the edit callback. It does not store an
 * edit. The owner sends a new model. The app owns the page. Construct,
 * update, and use it on the JUCE message thread. It writes no disk state and
 * calls no plugin. A disabled model sends no edit and no panel action.
 * Allocation can throw an exception. Other operations cannot fail.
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
    /**
     * Shows the live output of the engine in the analyzer. The app timer calls
     * it on the message thread. An empty waveform means idle: the analyzer
     * shows model().analyzer. While the waveform is not empty, the analyzer
     * shows the live waveform and spectrum. The source graphs use
     * setLiveSources. A value equal to the last one returns at once and does
     * no UI work. It changes only graph traces and sends no accessibility
     * event. It cannot fail. Allocation can throw an exception.
     */
    void setLiveOutput(AnalyzerSnapshot live);
    /** Returns the last live output. An empty waveform means idle. */
    const AnalyzerSnapshot& liveOutput() const noexcept { return live_; }
    /**
     * Shows the live trace of each source: index 0 is Source 1. The row and
     * the expanded panel of each source show its own trace in place of the
     * preview. An empty trace shows the static shape, and a powered-off
     * source keeps its preview. Each trace is a trigger-aligned window in
     * graph space, with Y from 0 to 1. The app timer calls it on the message
     * thread. A value equal to the last one returns at once and does no UI
     * work. It cannot fail. Allocation can throw an exception.
     */
    void setLiveSources(std::array<std::vector<GraphPoint>, 6> traces);
    /** Returns the last source traces. */
    const std::array<std::vector<GraphPoint>, 6>& liveSources() const noexcept { return sourceTraces_; }
    /** Sets the one callback for all preset edits. An empty callback drops each edit. */
    void setActionCallback(SynthPageCallback callback);
    /** Sets the callback for source selections. An empty callback makes the page keep its own selection. */
    void setPanelCallback(EditorPanelCallback callback);
    /**
     * Sets the callback for content choices of a structural model. With a
     * callback and structuralEdits, chooseContent sends the choice to it and
     * keeps no local choice. An empty callback keeps a wavetable choice in the
     * page and drops an instrument choice.
     */
    void setContentCallback(std::function<void(const ContentEvent&)> callback);
    /**
     * Sets the callback for the content browser requests of the source rows:
     * ContentRefresh, ContentImport, and ContentReveal. A ContentEvent goes to
     * chooseContent. An empty callback drops each request. The callback runs
     * on the JUCE message thread and must not delete the page.
     */
    void setContentBrowserCallback(std::function<void(const ContentBrowserAction&)> callback);

    /** Shows a source in the center: 0 is Source 1. No value, or an index outside 0 to 5, shows the analyzer. */
    void setSelectedSource(std::optional<int> source);
    /** Returns the selected source, or no value while the analyzer shows. */
    std::optional<int> selectedSource() const noexcept { return selected_; }
    /**
     * Returns the content index of a source: the wavetable index of a
     * Wavetable source or the stored instrument index of a Sampler or Granular
     * source in the structure lists. Each other source, or no match, gives -1.
     */
    int contentIndex(int source) const;
    /**
     * Chooses the content of a source, as its content selector does: 0 is
     * Source 1, and the content is an index in the structure list of the
     * source type. ROUTING sends the choice of its source header here, so both
     * pages show the same content. With structuralEdits and a content
     * callback, it sends a ContentEvent of the Wavetable kind, or of the
     * Instrument kind for a Sampler or Granular source. Otherwise it shows a
     * wavetable choice and drops an instrument choice. It sends no preset edit.
     */
    void chooseContent(int source, int content);

    /** Returns a source row: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    SourceCard& source(int index) noexcept { return *sources_[static_cast<std::size_t>(index)]; }
    /** Returns the expanded panel of a source: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    SourcePanel& expanded(int index) noexcept { return *panels_[static_cast<std::size_t>(index)]; }
    /** Returns the left stack (0) or the right stack (1). The page owns it. */
    juce::Component& sourceStack(int side) noexcept { return stacks_[static_cast<std::size_t>(side)]; }
    /** Returns the center panel. The page owns it. */
    juce::Component& center() noexcept { return center_; }
    /** Returns the analyzer in the center. The page owns it. */
    juce::Component& analyzer() noexcept;
    /** Returns the WAVEFORM graph (0) or the SPECTRUM graph (1) of the analyzer. The page owns it. */
    CurveGraph& analyzerGraph(int index) noexcept;
    /** Returns the WAVEFORM tab (0) or the SPECTRUM ANALYZER tab (1) of the analyzer. The page owns it. */
    TabButton& analyzerTab(int index) noexcept;
    /** Returns the analyzer tab that shows: 0 is WAVEFORM and 1 is SPECTRUM ANALYZER. */
    int analyzerView() const noexcept;
    /** Returns the help area over the WAVEFORM graph (0) or the SPECTRUM graph (1). The page owns it. */
    HelpZone& analyzerHelp(int index) noexcept;
    /** Returns the strip of Filter 1 (0) or Filter 2 (1). The page owns it. */
    FilterCard& filter(int index) noexcept { return *filters_[static_cast<std::size_t>(index)]; }

    /** Places the panels at their canvas rectangles. JUCE calls it on the message thread. */
    void resized() override;

private:
    class Analyzer;

    void updateComposites();
    bool playing() const noexcept;
    const AnalyzerSnapshot& shownAnalyzer() const noexcept;
    const std::vector<GraphPoint>& liveTrace(std::size_t source) const noexcept;
    void send(const SynthPageAction& action);
    void sendPanel(const EditorPanelAction& action);

    SynthPageModel model_;
    AnalyzerSnapshot live_;
    std::array<std::vector<GraphPoint>, 6> sourceTraces_;
    SynthPageCallback callback_;
    EditorPanelCallback panelCallback_;
    std::function<void(const ContentEvent&)> contentCallback_;
    std::function<void(const ContentBrowserAction&)> browserCallback_;
    std::optional<int> selected_ { 0 };
    int lastSource_ { 0 };
    std::array<std::optional<int>, 6> chosenContent_ {};

    std::array<std::unique_ptr<SourceCard>, 6> sources_;
    std::array<std::unique_ptr<SourcePanel>, 6> panels_;
    std::unique_ptr<Analyzer> analyzer_;
    std::array<std::unique_ptr<FilterCard>, 2> filters_;

    std::array<juce::Component, 2> stacks_;
    juce::Component center_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthPage)
};
} // namespace solstice::ui
