#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * Square crop in decoded source pixel coordinates. x and y give the top-left
 * corner. A plain value type. Any thread can make or copy it. It cannot fail.
 */
struct CropSquare
{
    int x { 0 };
    int y { 0 };
    int size { 0 };
};

/** Returns true if both squares have the same position and size. Any thread can call it. It cannot fail. */
constexpr bool operator==(const CropSquare& a, const CropSquare& b) noexcept
{
    return a.x == b.x && a.y == b.y && a.size == b.size;
}

/** Returns true if the squares differ. Any thread can call it. It cannot fail. */
constexpr bool operator!=(const CropSquare& a, const CropSquare& b) noexcept
{
    return !(a == b);
}

/** One corner of a crop square. Any thread can read it. It cannot fail. */
enum class CropCorner
{
    TopLeft,
    TopRight,
    BottomRight,
    BottomLeft
};

/** All corners in Tab order. Static data. Any thread can read it. */
inline constexpr std::array<CropCorner, 4> cropCorners { CropCorner::TopLeft, CropCorner::TopRight,
                                                         CropCorner::BottomRight, CropCorner::BottomLeft };

/** Zoom limits. 100 % is the largest square that fits the source. 250 % is a square of 40 % of the short side. */
namespace cropZoom
{
inline constexpr int minimumPercent { 100 };
inline constexpr int maximumPercent { 250 };
/** Zoom change for one press of + or -. */
inline constexpr int stepPercent { 10 };
} // namespace cropZoom

/*
 * Pure crop rules. Each function takes the decoded source size in pixels and
 * returns a square that fits inside the source. A source with a width or
 * height of 0 or less gives an empty square. Any thread can call them. They
 * cannot fail.
 */

/** Returns the largest square that fits the source, centred. */
CropSquare largestCentredCrop(int sourceWidth, int sourceHeight) noexcept;
/** Returns the smallest square size that the maximum zoom allows. It is at least 1. */
int minimumCropSize(int sourceWidth, int sourceHeight) noexcept;
/** Returns true if the square is not empty and fits inside the source. */
bool cropFitsSource(const CropSquare& crop, int sourceWidth, int sourceHeight) noexcept;
/**
 * Limits a square to the source. The size goes into the zoom range and the
 * position moves the least distance that puts the square inside the source.
 * An empty square gives largestCentredCrop.
 */
CropSquare limitCrop(CropSquare crop, int sourceWidth, int sourceHeight) noexcept;
/** Returns the zoom of a square in percent, rounded to an integer. */
int cropZoomPercent(const CropSquare& crop, int sourceWidth, int sourceHeight) noexcept;
/** Sets the zoom in percent and keeps the centre of the square where the source allows it. */
CropSquare zoomCrop(const CropSquare& crop, int percent, int sourceWidth, int sourceHeight) noexcept;
/** Moves the square by a distance in source pixels and stops it at the source edges. */
CropSquare moveCrop(const CropSquare& crop, int dx, int dy, int sourceWidth, int sourceHeight) noexcept;
/**
 * Moves one corner to a source point and keeps the opposite corner fixed. The
 * larger of the two axis distances sets the size, so the crop stays square.
 */
CropSquare dragCropCorner(const CropSquare& crop,
                          CropCorner corner,
                          juce::Point<int> sourcePoint,
                          int sourceWidth,
                          int sourceHeight) noexcept;

/**
 * View model for a CropEditor. The image is a display copy of the decoded
 * source with the same aspect ratio. It can be smaller than the source. The
 * crop uses source pixels. The owner makes a copy for each update. Plain
 * data. Any thread can make or copy it. Copy can throw an allocation
 * exception.
 */
struct CropEditorModel
{
    juce::String id; // automation ID
    juce::Image image;
    int sourceWidth { 0 };
    int sourceHeight { 0 };
    CropSquare crop;
    bool enabled { true };
};

/** Receives each crop change from a CropEditor. The square fits inside the source. */
using CropCallback = std::function<void(const CropSquare&)>;

/**
 * Image well with a square crop frame and four native corner handles. The
 * part of the image outside the square is dim. A grid divides the square in
 * thirds.
 *
 * Input:
 * - A drag inside the square moves it. A drag near a corner moves that corner
 *   and keeps the opposite corner fixed.
 * - Escape during a drag sends the crop from the start of the drag.
 * - The arrow keys move the square by 1 % of the short source side. Shift
 *   moves it by 1 source pixel.
 * - + and - change the zoom by cropZoom::stepPercent and keep the centre.
 *   If the step rounds to the same size, the size changes by 1 source pixel.
 *
 * Each handle is a Tab stop in cropCorners order. The keys work from each
 * handle. Each change sends one callback with a square inside the source. The
 * editor does not store the result. The owner sends a new model.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model or a model with no source size sends no change.
 * The callback can send a new model. The callback must not delete the editor.
 * It cannot fail and writes no disk state.
 */
class CropEditor final : public juce::Component
{
public:
    /** Makes the four handles. Construction cannot fail. */
    CropEditor();
    /** Destruction cannot fail. */
    ~CropEditor() override;

    /** Shows a model. The editor limits the crop to the source before it shows it. An active drag continues. */
    void setModel(CropEditorModel model);
    /** Returns the last model with the limited crop. */
    const CropEditorModel& model() const noexcept { return model_; }
    /** Sets the one callback for crop changes. An empty callback drops each change. */
    void setCropCallback(CropCallback callback);

    /** Returns the handle component of a corner. The editor owns it. */
    juce::Component& handle(CropCorner corner) noexcept;
    /** Returns the image area in local coordinates. It keeps the source aspect ratio. */
    juce::Rectangle<float> imageBounds() const;
    /** Returns the crop square in local coordinates. */
    juce::Rectangle<float> squareBounds() const;
    /** Returns the local point of a source point. */
    juce::Point<float> localPoint(juce::Point<int> sourcePoint) const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Sets the resize or move cursor. JUCE calls it on the message thread. */
    void mouseMove(const juce::MouseEvent&) override;
    /** Starts a corner drag or a move drag. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Sends the changed crop. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Ends the drag. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow, +, -, and Escape keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Handle;
    enum class Drag
    {
        None,
        Move,
        Corner
    };

    bool acceptsInput() const noexcept;
    float scale() const;
    juce::Point<int> sourcePoint(juce::Point<float> localPosition) const;
    Drag dragAt(juce::Point<float> localPosition, CropCorner& corner) const;
    void send(const CropSquare& crop);

    CropEditorModel model_;
    CropCallback callback_;
    std::array<std::unique_ptr<Handle>, 4> handles_;
    Drag drag_ { Drag::None };
    CropCorner dragCorner_ { CropCorner::TopLeft };
    CropSquare dragStart_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CropEditor)
};

/**
 * Square preview of one crop. It draws the crop part of the image at its own
 * size. It takes no input. Its parent owns it. Construct, update, and use it
 * on the JUCE message thread. It cannot fail and writes no disk state.
 */
class CropPreview final : public juce::Component
{
public:
    /** Copies the title. The title is the accessible name. */
    explicit CropPreview(juce::String title);

    /** Shows the crop part of an image. The crop uses source pixels. The image can be smaller than the source. */
    void setPreview(juce::Image image, int sourceWidth, int sourceHeight, CropSquare crop);
    /** Returns the crop that the preview shows. */
    const CropSquare& crop() const noexcept { return crop_; }
    /** Returns the part of the image that the preview draws, in image pixels. */
    juce::Rectangle<float> imageArea() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns an image handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Image image_;
    int sourceWidth_ { 0 };
    int sourceHeight_ { 0 };
    CropSquare crop_;
};
} // namespace solstice::ui
