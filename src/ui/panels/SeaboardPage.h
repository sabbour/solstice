#pragma once

#include "components/ComboBox.h"
#include "components/IconButton.h"
#include "components/QuarterToneRow.h"
#include "components/SegmentedSelector.h"
#include "components/SeaboardSurface.h"
#include "panels/PresetBrowserModel.h"
#include "panels/TuningButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::ui
{
/**
 * View model of the SEABOARD page. The editor makes a copy for each update.
 * Plain data. Any thread can make or copy it. Allocation can throw an
 * exception.
 */
struct SeaboardPageModel
{
    bool pianoEnabled { true }; // false dims the surface, shows pianoStatus, and refuses new notes
    juce::String pianoStatus;
    std::vector<HelpNotice> pianoNotices; // the reasons why the surface plays no note, for its help
    bool reducedMotion { false };         // fixed marks replace the fading Strike bloom and Lift ripple
    bool quarterTones { false };          // shows the +50 cent strip under the body
    std::array<int, 12> keyCents {};      // the signed tuning label of each pitch class. All zero shows no label.
};

/**
 * One row of the preset selector: the row ID that a choice sends, the name
 * that the list shows, and the preset type when the library knows it. A
 * known type shows the type icon of the preset browser row. Plain data. Any
 * thread can make or copy it. Allocation can throw an exception.
 */
struct SeaboardPreset
{
    std::string id;
    juce::String name;
    std::optional<PresetKind> type;
};

/** Returns true if two rows have the same ID, name, and type. Any thread can call it. It cannot fail. */
inline bool operator==(const SeaboardPreset& a, const SeaboardPreset& b) noexcept
{
    return a.id == b.id && a.name == b.name && a.type == b.type;
}

/**
 * The preset selector of the SEABOARD page. rows holds the presets of the
 * < and > buttons of the top bar, in the same order. loadedId is the row of
 * the open preset. If no row has that ID, the box shows name and selects no
 * row. An empty list disables the selector. Plain data. Any thread can make
 * or copy it. Allocation can throw an exception.
 */
struct SeaboardPresetsModel
{
    std::vector<SeaboardPreset> rows;
    std::string loadedId;
    juce::String name { "init MPE" };
};

/**
 * The SEABOARD page: one Seaboard Block on the dark page, under the top bar.
 * The page holds the preset selector above the body, the playing surface,
 * and the Octave down and Octave up chevrons in the side bezels. It shows no
 * synth control or panel. The Keys selector changes the appearance between
 * Dark and Piano. A choice in the preset selector ends each
 * local gesture and then sends LoadPreset. The editor loads the preset, and
 * the page stays open.
 * The page keeps the first note and key appearance for its life. A chevron moves
 * the range by one octave and stops at each limit. The chevron help gives
 * the range, because the page shows no range text.
 *
 * Display. A child stage layer fills the page with the window color and
 * draws the body shadow and the body art of assets/seaboard/seaboard-block.svg.
 * The art has the keywaves, the ridges, and the light lines, with the
 * centres of the surface cells. The layer is buffered to an image, so it
 * draws again only when the size, scale, enabled state, or appearance changes.
 * Piano draws light natural cells over the art, with the same note bounds.
 * While the surface refuses input, the light lines use the caption ink. The
 * surface draws only the marks over the layer. All bounds come from
 * tokens::canvas::seaboard, relative to the page area.
 *
 * Quarter tones. A model with quarterTones true shows a QuarterToneRow under
 * the body at tokens::canvas::seaboard::quarterTones. Its 25 cells start at the
 * keywave centres, so each cell sits between a keywave and the next one and plays
 * that keywave 50 cents higher. The strip follows the range of the surface. The
 * body, the surface, and the ribbons keep their bounds. The strip has the next
 * focus stop after Octave up. A click on it keeps the focus on the surface, so a
 * held keywave continues.
 *
 * Tuning. The Tuning button sits at the right of the view switch. It shows
 * the tuning mode and asks its owner to open the tuning settings. The Tab
 * order is the switch, Tuning, Keys, and then the preset selector.
 *
 * The page sends each gesture to its callback, as the surface does. A page
 * that leaves its parent ends each local gesture, because a page change does
 * not always move the keyboard focus. Hardware notes stay in the feedback.
 *
 * Its owner owns it. Construct, update, and use it on the JUCE message
 * thread. It plays no audio, opens no MIDI device, cannot fail, and writes no
 * disk state. Destruction sends no action.
 */
class SeaboardPage final : public juce::Component
{
public:
    /** Builds the page at the default range. Construction cannot fail. */
    SeaboardPage();
    /** Destruction sends no action. */
    ~SeaboardPage() override;

    /** Shows a model. A model that refuses input ends each gesture first. */
    void setModel(SeaboardPageModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SeaboardPageModel& model() const noexcept { return model_; }
    /** Sets the one callback for all gesture actions. An empty callback drops each action. */
    void setPianoCallback(PianoGestureCallback callback);
    /** Shows the feedback notes on the surface. A list equal to the last list requests no repaint. */
    void setPianoFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Ends each local gesture with End. */
    void releaseNotes();
    /** Moves the range by a number of octaves. The range stops at each limit. The surface ends its notes first. */
    void stepOctave(int octaves);
    /** Shows the preset list and the open preset. A list equal to the last list keeps the selector items. */
    void setPresets(SeaboardPresetsModel model);
    /** Returns the last preset model. The reference is valid until the next setPresets. */
    const SeaboardPresetsModel& presets() const noexcept { return presets_; }
    /** Sets the callback for a preset choice. The open preset sends no action. An empty callback drops each action. */
    void setPresetCallback(std::function<void(const LoadPreset&)> callback);
    /**
     * Shows the Seaboard and Perform switch at the top left of the stage and sets its callback. The switch calls it
     * when the user selects Perform. An empty callback hides the switch.
     */
    void setPerformCallback(std::function<void()> callback);
    /** Returns the Seaboard and Perform switch. The page owns it. */
    SegmentedSelector& viewSwitch() noexcept { return viewSwitch_; }
    /**
     * Shows the Tuning button at the right of the switch and sets its callback. The button calls it for a click,
     * Return, or Space. An empty callback hides the button.
     */
    void setTuningCallback(std::function<void()> callback);
    /** Shows the tuning mode on the Tuning button. */
    void setTuningButton(TuningButtonModel model);
    /** Returns the Tuning button. The page owns it. */
    TuningButton& tuningButton() noexcept { return tuning_; }
    /** Changes the drawing without ending gestures. The message thread can call it. It cannot fail. */
    void setAppearance(SeaboardAppearance appearance);
    /** Returns the current appearance on the message thread. It cannot fail. */
    SeaboardAppearance appearance() const noexcept { return surface_.appearance(); }
    /** Returns the page-owned Keys selector on the message thread. It cannot fail. */
    SegmentedSelector& keysSelector() noexcept { return keys_; }

    /** Returns the first note of the range. */
    int firstNote() const noexcept { return surface_.firstNote(); }
    /** Returns the playing surface. The page owns it. */
    SeaboardSurface& surface() noexcept { return surface_; }
    /** Returns the Octave down chevron. The page owns it. */
    IconButton& octaveDown() noexcept { return octaveDown_; }
    /** Returns the +50 cent strip. The page owns it. */
    QuarterToneRow& quarterToneStrip() noexcept { return strip_; }
    /** Returns the Octave up chevron. The page owns it. */
    IconButton& octaveUp() noexcept { return octaveUp_; }
    /** Returns the preset selector. The page owns it. */
    ComboBox& presetSelector() noexcept { return presetSelector_; }
    /** Returns the stage layer under the controls. The page owns it. */
    juce::Component& stage() noexcept;
    /** Returns the count of times the stage layer drew the body art. A test can read it to check the cache. */
    int instrumentPaints() const noexcept;

    /** Places the layers and the controls. JUCE calls it on the message thread. */
    void resized() override;
    /** Ends each gesture when the page leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    class Stage;
    class SurfaceFrame;
    class PresetFrame;

    void update();
    void choosePreset(const ControlEvent& event);
    void showViewSwitch();
    void updateStrip();

    SeaboardPageModel model_;
    SeaboardPresetsModel presets_;
    std::function<void(const LoadPreset&)> presetCallback_;
    std::unique_ptr<Stage> stage_;
    std::unique_ptr<SurfaceFrame> frame_;
    std::unique_ptr<PresetFrame> presetFrame_;
    SeaboardSurface& surface_;
    ComboBox& presetSelector_;
    IconButton octaveDown_;
    IconButton octaveUp_;
    QuarterToneRow strip_;
    SegmentedSelector viewSwitch_;
    std::function<void()> performCallback_;
    TuningButton tuning_;
    SegmentedSelector keys_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SeaboardPage)
};
} // namespace solstice::ui
