#pragma once

#include "components/CurveGraph.h"
#include "components/SelectorMenu.h"
#include "panels/ContentBrowser.h"
#include "panels/ContentBrowserModel.h"
#include "panels/EditorPanelState.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a SourceCard. The owner makes a copy for each update and
 * sends it with setModel. The preview is a fixture shape in graph space. It
 * shows while the synth is idle. An empty preview draws a flat line.
 *
 * A Wavetable source lists the contents and shows the one at the content
 * index. A Sampler or Granular source lists the instruments in contents and
 * shows the one at the content index. A content index outside the list
 * selects no instrument and shows the content name. Each other source type
 * shows the content name. Plain data. Any thread can make or copy it.
 * Allocation can throw an exception.
 */
struct SourceCardModel
{
    ControlValues values;
    std::vector<GraphPoint> preview;
    juce::StringArray contents;
    int content { -1 };
    juce::String contentName;
    juce::StringArray modulated; // ROUTING: the schema IDs of the sends with a modulation connection
    juce::StringArray unavailable; // ROUTING: the schema IDs of the sends that show the disabled state and accept no edit
    bool selected { false };
    bool enabled { true };
    // true: the type selector offers the four source types and sends "Source N Type". The owner plans the change, and
    // the preset planner can block it.
    bool typeEditable { false };
    // true: the preset routes Pitch Bend or Glide (Glidetracking) to the pitch of this source.
    bool glide { false };
    // true: the Pitch Bend or Glide switch is usable and sends "Source N Pitch Bend" with 1 for on and 0 for off.
    bool glideEditable { false };
    // One flag for each entry of contents. false marks a stored instrument that has no local file. An empty vector
    // marks each entry available.
    std::vector<bool> contentAvailable;
    // false: the stored instrument of a Sampler or Granular source has no local file. The row uses it when contents
    // is empty, for example in a read-only preset. With a list, contentAvailable gives the state.
    bool storedContentAvailable { true };
    // The content browser rows: one entry for each entry of contents, in the same order. An empty vector gives each
    // entry the Factory origin and no category.
    std::vector<ContentItem> contentItems;
    // The user content folder of this content kind. The browser shows it on the USER filter and when no item is
    // current. Empty: the browser shows no path.
    juce::String userFolder;
};

/** One user action from a SourceCard. */
using SourceCardAction = std::variant<ControlEvent, SelectSource, ContentEvent, ContentRefresh, ContentImport, ContentReveal>;
/** Receives each action from a SourceCard. The callback must not delete the row. */
using SourceCardCallback = std::function<void(const SourceCardAction&)>;

/**
 * The compact row of one SYNTH source. Sources 1 to 3 read from left to
 * right. Sources 4 to 6 mirror the order. The header holds the power switch,
 * the source type, the content selector and its arrows, the number badge, M,
 * and S on one line, as in Equator2. A powered-off row is dimmed except for its
 * power switch, and its controls stay usable. The sound row holds Coarse, Fine, the
 * pitch icons, the source waveform, Pan, and Level. A Noise source shows the
 * noise type in place of the content and Width and Density in place of the
 * pitch controls. The EDITOR_UI.md source row table gives the order.
 *
 * The Routing style is the ROUTING row. It keeps the same header line.
 * The badge is read-only and shows the selected SYNTH source. A send group
 * replaces the sound row. It holds the Filter 1, Filter 2, FX 1, FX 2, and Dry
 * send knobs in five equal SendCell columns. A send of a powered-off source
 * shows the disabled state and sends no event. A send in the modulated list of
 * the model shows the modulation ring. A row click sends nothing.
 *
 * Each field control sends a ControlEvent with its schema ID. A click on the
 * content name opens the ContentBrowser over the window in place of a list.
 * A browser row and the arrows send a ContentEvent: the Wavetable kind for a
 * Wavetable source and the Instrument kind for a Sampler or Granular source.
 * The browser also sends ContentRefresh, ContentImport, and ContentReveal
 * through the row callback. Up and Down on the closed content name step
 * through the list.
 * An instrument that is not available shows the disabled state in the list,
 * an arrow goes past it, and the row sends no event for it. With
 * typeEditable, the type selector offers Wavetable, Sampler, Noise, and
 * Granular and sends "Source N Type". Without it, the type is read-only. In
 * the Synth style, a click on the badge sends a SelectSource with the Badge
 * click. A click on the row background, or any click in a powered-off row,
 * sends a SelectSource with the Row click. The
 * Pitch Bend or Glide switch shows glide. With glideEditable, it sends
 * "Source N Pitch Bend". Without it, the switch is disabled. A
 * disabled model sends no event. The row does not store a committed value.
 * The owner sends a new model.
 *
 * Help: the content selector and the content arrows give the
 * "synth.source-content" topic with the content name. A content arrow at the
 * end of the list gives a notice that names that end. The badge and the
 * waveform give the "Source N Type" topic. The Pitch Bend or Glide switch
 * gives the "synth.pitch-bend" topic. Without glideEditable, it also gives
 * an Unsupported notice. In a
 * powered-off row, these controls also give a notice with the click that
 * turns the source on. A stored instrument that is not available gives a
 * notice that its sample set is not on this computer. A read-only row with no
 * instrument list gives the same notice from storedContentAvailable. A source with no
 * content list gives a notice that Solstice cannot change its content.
 * The help of the field controls comes from FieldControls.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. A source number outside 1 to 6
 * gives a row with no field controls. It cannot fail and writes no disk
 * state.
 */
class SourceCard final : public juce::Component
{
public:
    /** The page that shows the row. */
    enum class Style
    {
        Synth,
        Routing
    };

    /** Number of send knobs in a Routing row. */
    static constexpr int sendCount { 5 };

    /** Makes the row of "Source N". Allocation can throw an exception. */
    explicit SourceCard(int source, Style style = Style::Synth);
    /** Destruction cannot fail. */
    ~SourceCard() override;

    /** Returns the catalog section name, for example "Source 1". It is also the component ID. */
    const juce::String& section() const noexcept { return section_; }
    /** Returns true for Sources 4 to 6, which mirror the order. */
    bool mirrored() const noexcept { return mirrored_; }
    /** Returns the style. */
    Style style() const noexcept { return style_; }
    /** Shows a model. Each control gets its value from the model, or the fixture value. */
    void setModel(SourceCardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SourceCardModel& model() const noexcept { return model_; }
    /** Returns the source kind of the last model. */
    SourceKind kind() const noexcept { return kind_; }
    /**
     * Shows a live output trace in the source waveform in place of the
     * preview. An empty trace, or a powered-off source, shows the preview.
     * The trace stays across setModel until the next call. A trace equal to
     * the last one does no UI work. Call it on the message thread.
     * Allocation can throw an exception.
     */
    void setLiveTrace(const std::vector<GraphPoint>& trace);
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SourceCardCallback callback);

    /** Returns the field control or its LabelClip for a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the header group. */
    juce::Component& header() noexcept { return header_; }
    /** Returns the sound control group. A Routing row does not show it. */
    juce::Component& sound() noexcept { return sound_; }
    /** Returns the send group. Only a Routing row shows it. */
    juce::Component& sends() noexcept { return sends_; }
    /** Returns a send cell: 0 is Filter 1, then Filter 2, FX 1, FX 2, and Dry. The index must be 0 to 4. */
    SendCell& sendCell(int index) noexcept { return cells_[static_cast<std::size_t>(index)]; }
    /** Returns the content selector. */
    ComboBox& content() noexcept { return *content_; }
    /**
     * Opens the content browser over the window, the same as a click on the
     * content name. The browser shows the filter of the loaded item. A row
     * with no content list, or a model that is not enabled, opens nothing.
     * An open browser follows each new model and closes when the row stops
     * listing content.
     */
    void openContentBrowser();
    /** Returns the open content browser, or nullptr. */
    ContentBrowser* contentBrowser() const noexcept;
    /** Returns the content arrow: false is Previous, true is Next. */
    GlyphButton& contentArrow(bool next) noexcept { return next ? next_ : previous_; }
    /** Returns the number badge. */
    GlyphButton& badge() noexcept { return badge_; }
    /** Returns the source waveform. */
    CurveGraph& waveform() noexcept { return waveform_; }
    /** Returns the Pitch Bend or Glide switch. */
    GlyphButton& pitchBend() noexcept { return pitchBend_; }
    /** Returns the help area over the source waveform. */
    HelpZone& waveformHelp() noexcept { return waveformHelp_; }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the row surface and the selection accent. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** Dims a powered-off row except for its power switch. JUCE calls it on the message thread. */
    void paintOverChildren(juce::Graphics&) override;
    /** Sends the click on the row background. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;

private:
    class RowClicks;

    bool contentAvailable(int content) const;
    bool listsContent() const;
    int shownContent() const;
    ContentBrowserModel browserModel() const;
    bool poweredOff() const;
    void rowClicked(const juce::MouseEvent& event);
    void send(const SourceCardAction& action);
    void sendContent(int content);
    int stepContent(int step) const;
    void updateKind();

    int index_;
    juce::String section_;
    bool mirrored_;
    Style style_;
    SourceCardModel model_;
    std::vector<GraphPoint> live_;
    SourceKind kind_ { SourceKind::Wavetable };
    SourceCardCallback callback_;

    juce::Component header_;
    juce::Component sound_;
    FieldControls fields_;
    juce::Component sends_;
    std::array<SendCell, sendCount> cells_;
    FieldControls sendFields_;
    std::unique_ptr<LabelClip> contentClip_;
    ComboBox* content_ { nullptr };
    GlyphButton previous_ { GlyphButton::Glyph::Previous, GlyphButton::Role::Button };
    GlyphButton next_ { GlyphButton::Glyph::Next, GlyphButton::Role::Button };
    GlyphButton badge_;
    GlyphButton pitchBend_ { GlyphButton::Glyph::PitchBend, GlyphButton::Role::Toggle };
    CurveGraph waveform_;
    HelpZone waveformHelp_ { waveform_ };
    std::unique_ptr<RowClicks> clicks_;
    ContentBrowser* browser_ { nullptr };
    // The popup stays after it closes, so a key in the browser can close it. The next open replaces it.
    std::unique_ptr<OverlayPopup> browserPopup_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceCard)
};

/** Returns the schema IDs that the row of a source can show. 1 is Source 1. Any thread can call it. */
juce::StringArray sourceRowFields(int source);
/** Returns the schema IDs of the five sends of a source in row order. 1 is Source 1. Any thread can call it. */
juce::StringArray sourceSendFields(int source);
} // namespace solstice::ui
