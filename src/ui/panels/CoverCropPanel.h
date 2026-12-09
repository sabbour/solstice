#pragma once

#include "components/ActionButton.h"
#include "components/CropEditor.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace solstice::ui
{
/**
 * View model for CoverCropPanel. The image is a display copy of the decoded
 * source with the same aspect ratio. The source size and the crop use
 * decoded source pixels. An empty crop starts at the largest centred crop.
 * The previews show the pack name and the author on the host cards.
 * Plain data. Any thread can make or copy it. Copy can throw an allocation
 * exception.
 */
struct CoverCropModel
{
    juce::String id;             // automation ID of the panel. The controls add a suffix.
    juce::String packId;         // workspace ID of the pack. Each event carries it.
    juce::String sourceRevision; // asset revision of the source image. Each event carries it.
    juce::String sourceName;     // file name, for example "solstice-starter-cover.png"
    int sourceWidth { 0 };
    int sourceHeight { 0 };
    juce::Image image;
    CropRect crop;               // crop of the draft
    juce::String packName;       // name on the preview cards
    juce::String author;         // author on the Studio Player preview card
};

/** Kind of action in a CoverCropEvent. */
enum class CoverCropAction
{
    Apply, // save CoverCropEvent::crop to the draft and close the panel
    Cancel // close the panel and keep the crop of the draft
};

/** One action from CoverCropPanel. A Cancel event carries the crop of the model. */
struct CoverCropEvent
{
    CoverCropAction action { CoverCropAction::Cancel };
    juce::String packId;
    juce::String sourceRevision;
    CropRect crop;
};

/** Receives each CoverCropPanel event. */
using CoverCropCallback = std::function<void(const CoverCropEvent&)>;

/**
 * Crop Cover Art modal panel. It covers the whole AppShell with the scrim
 * and shows one card. The card has the CropEditor, the Zoom slider, the
 * source file name and size, a Studio Player card preview, an Equator2 tile
 * preview, Reset Crop, a keyboard hint, Cancel, and Apply Crop.
 *
 * The panel keeps a local candidate crop. Each handle, drag, key, zoom, and
 * Reset Crop changes only the candidate. The candidate stays inside the
 * source. Both previews show the candidate. The crop uses source pixels, so
 * it keeps its value when the panel size changes. Reset Crop selects the
 * largest centred crop. A Zoom drag changes the size around the centre
 * of the crop at the start of the drag. Escape during the drag restores
 * that crop.
 *
 * Apply Crop sends Apply with the candidate. Cancel, Close, and Escape send
 * Cancel with the model crop and set the candidate back to the model crop.
 * The panel does not remove itself. The owner calls AppShell::closeModal,
 * which gives the focus back to the opener. The panel is a keyboard focus
 * container. When AppShell shows it, the first handle gets the focus. Tab
 * then goes to the other handles, Zoom, Reset Crop, Cancel, Apply Crop, and
 * Close.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. The callback must not delete the
 * panel. A model with no image or no source size disables the crop controls
 * and Apply Crop. Each control has its catalog help. With no image, the help
 * of each crop control has a notice with the reason. It writes no disk
 * state. Allocation can throw an exception. Other operations cannot fail.
 */
class CoverCropPanel final : public juce::Component
{
public:
    /** Makes the controls with an empty model. */
    CoverCropPanel();
    /** Destruction cannot fail. */
    ~CoverCropPanel() override;

    /** Shows a model and sets the candidate to the model crop, limited to the source. */
    void setModel(CoverCropModel model);
    /** Returns the last model. */
    const CoverCropModel& model() const noexcept { return model_; }
    /** Returns the candidate crop. */
    const CropRect& candidate() const noexcept { return candidate_; }
    /** Sets the callback for Apply and Cancel. An empty callback drops each event. */
    void setEventCallback(CoverCropCallback callback);

    /** Sends Apply with the candidate. Apply Crop calls it. A disabled Apply Crop sends nothing. */
    void apply();
    /** Sets the candidate back to the model crop and sends Cancel. Cancel, Close, and Escape call it. */
    void cancel();
    /** Sets the candidate to the largest centred crop. Reset Crop calls it. */
    void resetCrop();

    /** Returns the crop editor. The panel owns it. */
    CropEditor& cropEditor() noexcept { return editor_; }
    /** Returns the Zoom slider. The panel owns it. */
    HorizontalSlider& zoomSlider() noexcept { return zoom_; }
    /** Returns the Studio Player card preview. The panel owns it. */
    CropPreview& studioPlayerPreview() noexcept { return studioPlayerPreview_; }
    /** Returns the Equator2 tile preview. The panel owns it. */
    CropPreview& equator2Preview() noexcept { return equator2Preview_; }
    /** Returns Reset Crop. The panel owns it. */
    ActionButton& resetButton() noexcept { return reset_; }
    /** Returns Cancel. The panel owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns Apply Crop. The panel owns it. */
    ActionButton& applyButton() noexcept { return apply_; }
    /** Returns the Close button. The panel owns it. */
    IconButton& closeButton() noexcept { return close_; }

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the panel height that shows the full card at a width. */
    int naturalHeight(int width) const;

    /** Draws the scrim, the card, and its text. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Cancel. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    bool hasSource() const noexcept;
    std::vector<HelpNotice> unavailableNotices() const;
    void applyZoom(const ControlEvent& event);
    void setCandidate(CropRect crop);
    void send(CoverCropAction action, const CropRect& crop);

    CoverCropModel model_;
    CropRect candidate_;
    std::optional<CropRect> zoomStart_; // candidate at the first Preview of a Zoom slider drag
    CoverCropCallback callback_;
    CropEditor editor_;
    HorizontalSlider zoom_;
    CropPreview studioPlayerPreview_ { "Studio Player preview", CoverCard::StudioPlayer };
    CropPreview equator2Preview_ { "Equator2 preview", CoverCard::Equator2 };
    ActionButton reset_ { "Reset Crop", ActionButton::Variant::Secondary };
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ActionButton apply_ { "Apply Crop" };
    IconButton close_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoverCropPanel)
};
} // namespace solstice::ui
