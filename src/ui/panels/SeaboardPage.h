#pragma once

#include "components/IconButton.h"
#include "components/SeaboardSurface.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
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
    bool reducedMotion { false };         // fixed marks replace the Strike flash and the Lift fade
};

/**
 * The SEABOARD page: one Seaboard Block on a light stage, under the top bar.
 * The page holds the playing surface and the Octave down and Octave up
 * chevrons in the side bezels. It shows no other control, text, or panel.
 * The page keeps the first note of the range for its life. A chevron moves
 * the range by one octave and stops at each limit. The chevron help gives
 * the range, because the page shows no range text.
 *
 * Display. A child stage layer draws the stage, the body shadow, and the
 * body. It is buffered to an image, so it draws again only when the size or
 * the scale changes. The surface draws the keywaves and the marks over it.
 * All bounds come from tokens::canvas::seaboard, relative to the stage.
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

    /** Returns the first note of the range. */
    int firstNote() const noexcept { return surface_.firstNote(); }
    /** Returns the playing surface. The page owns it. */
    SeaboardSurface& surface() noexcept { return surface_; }
    /** Returns the Octave down chevron. The page owns it. */
    IconButton& octaveDown() noexcept { return octaveDown_; }
    /** Returns the Octave up chevron. The page owns it. */
    IconButton& octaveUp() noexcept { return octaveUp_; }
    /** Returns the stage layer under the controls. The page owns it. */
    juce::Component& stage() noexcept;

    /** Places the layers and the controls. JUCE calls it on the message thread. */
    void resized() override;
    /** Ends each gesture when the page leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    class Stage;
    class SurfaceFrame;

    void update();

    SeaboardPageModel model_;
    std::unique_ptr<Stage> stage_;
    std::unique_ptr<SurfaceFrame> frame_;
    SeaboardSurface& surface_;
    IconButton octaveDown_;
    IconButton octaveUp_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SeaboardPage)
};
} // namespace solstice::ui
