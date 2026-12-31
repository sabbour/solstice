#pragma once

#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/PianoKeyboard.h"
#include "components/SectionTile.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/TabButton.h"
#include "components/Toggle.h"
#include "components/VerticalSlider.h"
#include "components/XyPad.h"
#include "panels/MacroPad.h"
#include "panels/TuningButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <bitset>
#include <vector>
#include <functional>
#include <variant>

namespace solstice::ui
{
inline constexpr int performanceLayerCount { 3 };
inline constexpr int performancePadCount { 4 };
inline constexpr int performanceShapeCount { 12 };
/** The beat divisions of Strum and of a fine layer rate, in the order of synth::performanceDivisions. */
inline constexpr int performanceDivisionCount { 17 };
/** The plain layer rates. Rate 8 is an eighth note. */
inline constexpr std::array<int, 8> performanceRates { 1, 2, 4, 8, 16, 32, 64, 128 };

/** One Arpeggiator layer as the panel shows it. Choice fields use the synth enum order. Any thread can copy it. */
struct PerformanceLayerSettings
{
    int hits { 0 };              // 0 to 32. Zero silences the layer. Hits at or above the ring length play every position.
    int offset { 0 };            // 0 to 32. The ring uses the offset modulo its length.
    int rate { 16 };             // one of performanceRates when fineSubdivision is -1
    int fineSubdivision { -1 };  // -1, or a division index that replaces the rate
    int feel { 0 };              // Straight, Dotted, Triplet
    int octaves { 1 };           // 1 to 4
    int order { 1 };             // Stable ArpOrder ID.
    int gate { 50 };             // 1 to 100 percent
};

/** One owned route in the synth source order. Any thread can copy or compare it without failure. */
struct PerformanceRouteSettings
{
    int source { 0 };
    int amount { 0 };
    bool bypassed { false };

    bool operator==(const PerformanceRouteSettings& other) const noexcept
    {
        return source == other.source && amount == other.amount && bypassed == other.bypassed;
    }
};

/** One Audio Effects row. Any thread can copy it. */
struct PerformancePadSettings
{
    bool assigned { true }; // false: the row has no effect
    float x { 0.0f };
    float y { 0.0f };
    bool hold { false };
    bool contact { false }; // true while a pointer holds the pad
};

/**
 * The complete performance settings that the PERFORM view edits. They mirror synth::PerformanceConfig, so the
 * editor converts them without loss. Any thread can copy them.
 */
struct PerformanceSettings
{
    bool chords { false };
    int root { 9 };  // pitch class, 0 is C
    int scale { 1 }; // index into performanceScaleNames
    std::array<int, performanceShapeCount> shapes { 1, 1, 1, 1, 1, 1, 1 }; // Stable ChordShape IDs.
    bool bass { true };
    bool invert { false };
    int strum { 0 };        // -100 to 100 percent
    int subdivision { 12 }; // division index, 12 is 1/2 beat
    bool chordPress {}, chordGlide {}, chordSlide {}, chordStrike {}, chordLift {};

    bool arpeggiator { false };
    int patternId { 0 };
    std::array<PerformanceLayerSettings, performanceLayerCount> layers { { { 24, 0, 8, -1, 2, 1, 0, 50 }, {}, {} } };
    std::array<std::array<PerformanceRouteSettings, 4>, performanceLayerCount> routes {};
    int swing { 0 };
    bool hold { false };
    bool sync { true };
    int freeBeatMs { 500 };
    bool gridStart { false }; // Arp start: false is Key press, true is DAW grid

    bool effects { false };
    std::array<PerformancePadSettings, performancePadCount> pads {};
};

bool operator==(const PerformanceLayerSettings& a, const PerformanceLayerSettings& b) noexcept;
bool operator==(const PerformancePadSettings& a, const PerformancePadSettings& b) noexcept;
bool operator==(const PerformanceSettings& a, const PerformanceSettings& b) noexcept;

/** The 19 reference scale names in selector order. Static data. Any thread can read it. */
const std::array<const char*, 19>& performanceScaleNames();
/** The text of one beat division, for example "1/2 beat". Any thread can call it. It cannot fail. */
juce::String performanceDivisionText(int index);
/**
 * The number of ring positions of one layer: 24 when the layer interval is a triplet interval, and 16 for all other
 * intervals. It uses the same rule as synth::performanceRingLength. Any thread can call it. It cannot fail.
 */
int performanceRingLength(const PerformanceLayerSettings& layer);
/**
 * Returns true when the layer plays at a ring position. The hits spread over the ring as evenly as possible, and the
 * offset rotates the pattern. Any thread can call it. It cannot fail.
 */
bool performanceIsHit(const PerformanceLayerSettings& layer, int position);
/** The family, preset, and axis names of each Audio Effects row. Static data. Any thread can read it. */
struct PerformancePadNames
{
    const char* family;
    const char* preset;
    const char* x;
    const char* y;
};
const std::array<PerformancePadNames, performancePadCount>& performancePadNames();

/** The source of the Sync tempo. The desktop reference engine has no editable clock. */
enum class PerformanceClock { Standalone, Daw, Unavailable };

/** Everything that the PERFORM view shows. The owner builds it on the message thread. */
struct PerformancePanelModel
{
    PerformanceSettings settings;
    /** The layers of the selected pattern. A layer that differs marks the pattern name with `*`. */
    std::array<PerformanceLayerSettings, performanceLayerCount> patternLayers {};
    juce::String patternName { "Basic Triplets" };
    /** Scale indices that the engine plays. Other scales show disabled with a reason. */
    std::array<bool, 19> playableScales {};
    LiveMacros live;
    /** The stored macro names of the preset that the macros play. A macro without a name shows its default label. */
    std::vector<MacroDescription> macroDescriptions;
    bool pianoEnabled { true };
    juce::String pianoStatus;
    bool quarterTones { false }; // the piano shows its +50 cent row
    std::array<int, 12> keyCents {}; // the signed tuning label of each pitch class. All zero shows no label.
    PerformanceClock clock { PerformanceClock::Standalone };
    double tempoBpm { 120.0 };
};

/** A desktop clock edit. The owner returns the accepted tempo in the next model. */
struct PerformanceTempoChange
{
    double bpm;
};

/** A complete new setting. The owner sends it to the engine and then sends the accepted model back. */
struct PerformanceSettingsChange
{
    PerformanceSettings settings;
};

/** The Seaboard and Perform switch asks for the SEABOARD instrument. */
struct ShowSeaboard
{
};

/**
 * What the engine plays now. The owner copies it from engine feedback on the message thread. A step is -1 while a
 * layer plays nothing. Generated notes are the pitches that the note tools sound now. Held notes are the keys that
 * the player holds. Any thread can copy it.
 */
struct PerformancePlayback
{
    std::array<int, performanceLayerCount> steps { -1, -1, -1 };
    std::bitset<128> generated;
    std::vector<int> held;
    std::array<PerformanceLayerSettings, performanceLayerCount> effective {}; // Valid at steps >= 0.
    unsigned availableSources {}; // Bit index is the source ID.
};

bool operator==(const PerformancePlayback& a, const PerformancePlayback& b) noexcept;

using PerformancePanelAction = std::variant<PerformanceSettingsChange, PerformanceTempoChange, MacroAction, ShowSeaboard>;
using PerformancePanelCallback = std::function<void(const PerformancePanelAction&)>;

/** Returns the text that a screen reader reads for one layer, for example "Layer 2 Hits, 0, silent". */
juce::String performanceLayerAnnouncement(const PerformanceSettings& settings, int layer);

/**
 * The PERFORM view: MACROS, Key, Scale, Clock, BPM, Free beat, Arp start, SMART CHORDS, the Multi-Layer ARPEGGIATOR with its three-layer ring,
 * AUDIO EFFECTS in Single or Multi, and the piano.
 *
 * The panel is service-free. It shows a PerformancePanelModel and sends a PerformancePanelAction for each user edit.
 * It owns the view state that changes no performance value: the selected layer, the collapsed Arpeggiator, the
 * Single or Multi view, and the selected effect row. The owner keeps the panel alive while AppShell shows it.
 * Construct, use, and destroy it on the JUCE message thread. Allocation can throw an exception.
 */
class PerformancePanel final : public juce::Component
{
public:
    PerformancePanel();
    ~PerformancePanel() override;

    /** Shows a model. A drag in progress keeps its pad position until it ends. */
    void setModel(PerformancePanelModel model);
    const PerformancePanelModel& model() const noexcept { return model_; }
    /** Sets the one callback for all edits. An empty callback drops each edit. */
    void setActionCallback(PerformancePanelCallback callback);
    /** Sets the callback of the piano. */
    void setPianoCallback(PianoGestureCallback callback);
    /** Shows live macro values. It does nothing while the user drags a macro. */
    void setLiveMacros(const LiveMacros& live);
    /** Shows the notes that sound. */
    void setPianoFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Shows the engine playback: the step of each layer, the generated notes, and the held degrees. */
    void setPlayback(const PerformancePlayback& playback);
    const PerformancePlayback& playback() const noexcept { return playback_; }

    /** The view state. Each setter changes no performance value. */
    void selectLayer(int layer);
    int selectedLayer() const noexcept { return selectedLayer_; }
    void setArpeggiatorCollapsed(bool collapsed);
    bool arpeggiatorCollapsed() const noexcept { return collapsed_; }
    void setEffectsSingle(bool single);
    bool effectsSingle() const noexcept { return single_; }
    void selectEffect(int row);
    int selectedEffect() const noexcept { return selectedEffect_; }

    /** Controls for tests and for focus. The panel owns them. */
    SegmentedSelector& viewSwitch() noexcept;
    TuningButton& tuningButton() noexcept;
    /** Returns the piano at the bottom of the view. The panel owns it. */
    PianoKeyboard& piano() noexcept;
    TabButton& layerTab(int layer) noexcept;
    Toggle& routesView() noexcept;
    Knob& hits() noexcept;
    ComboBox& pattern() noexcept;
    Toggle& patternHold() noexcept;
    IconButton& collapseButton() noexcept;
    SegmentedSelector& effectsView() noexcept;
    SegmentedSelector& arpStart() noexcept;
    Stepper& tempo() noexcept;
    Stepper& freeBeat() noexcept;
    XyPad& effectPad(int row) noexcept;
    XyPad& singlePad() noexcept;
    XyPad& macroPad() noexcept;
    IconButton& effectArrow(int row) noexcept;
    Toggle& effectHold(int row) noexcept;
    Toggle& power(int module) noexcept; // 0 Smart Chords, 1 Arpeggiator, 2 Audio Effects
    VerticalSlider& shape(int degree) noexcept;
    juce::Component& ring() noexcept;
    /** Returns the notes that the piano marks now. */
    std::vector<int> pianoHighlights() const;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

private:
    class Parts;

    void send(PerformanceSettings settings);
    void update();
    void updatePlayback();

    PerformancePanelModel model_;
    PerformancePanelCallback callback_;
    int selectedLayer_ { 0 };
    bool collapsed_ { false };
    bool routesShown_ { false };
    bool single_ { false };
    int selectedEffect_ { 0 };
    PerformancePlayback playback_;
    std::unique_ptr<Parts> parts_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PerformancePanel)
};
} // namespace solstice::ui
