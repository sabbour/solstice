#pragma once

#include "components/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * Cover crop shape. Studio Player and Equator2 draw each cover as a portrait
 * card, and the factory covers use 13:20. Static data. Any thread can read it.
 */
namespace cropShape
{
inline constexpr int width { 13 };
inline constexpr int height { 20 };
} // namespace cropShape

/**
 * 13:20 crop in decoded source pixel coordinates. x and y give the top-left
 * corner. The crop rules keep height equal to cropHeightFor(width). A plain
 * value type. Any thread can make or copy it. It cannot fail.
 */
struct CropRect
{
    int x { 0 };
    int y { 0 };
    int width { 0 };
    int height { 0 };
};

/** Returns true if both crops have the same position and size. Any thread can call it. It cannot fail. */
constexpr bool operator==(const CropRect& a, const CropRect& b) noexcept
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

/** Returns true if the crops differ. Any thread can call it. It cannot fail. */
constexpr bool operator!=(const CropRect& a, const CropRect& b) noexcept
{
    return !(a == b);
}

/** Returns the 13:20 height for a crop width, rounded down. Any thread can call it. It cannot fail. */
constexpr int cropHeightFor(int width) noexcept
{
    return static_cast<int>(static_cast<long long>(width) * cropShape::height / cropShape::width);
}

/** Returns the largest crop width whose height fits in a height. Any thread can call it. It cannot fail. */
constexpr int cropWidthFor(int height) noexcept
{
    return height < 0 ? 0 : static_cast<int>((static_cast<long long>(height + 1) * cropShape::width - 1) / cropShape::height);
}

/** One corner of a crop. Any thread can read it. It cannot fail. */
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

/** Zoom limits. 100 % is the largest crop that fits the source. 250 % is a crop of 40 % of that width. */
namespace cropZoom
{
inline constexpr int minimumPercent { 100 };
inline constexpr int maximumPercent { 250 };
/** Zoom change for one press of + or -. */
inline constexpr int stepPercent { 10 };
} // namespace cropZoom

/*
 * Pure crop rules. Each function takes the decoded source size in pixels and
 * returns a 13:20 crop that fits inside the source. A source with a width or
 * height of 0 or less gives an empty crop. Any thread can call them. They
 * cannot fail.
 */

/** Returns the largest crop that fits the source, centred. */
CropRect largestCentredCrop(int sourceWidth, int sourceHeight) noexcept;
/** Returns the smallest crop width that the maximum zoom allows. It is at least 1. */
int minimumCropWidth(int sourceWidth, int sourceHeight) noexcept;
/** Returns true if the crop is not empty, has the 13:20 height, and fits inside the source. */
bool cropFitsSource(const CropRect& crop, int sourceWidth, int sourceHeight) noexcept;
/**
 * Limits a crop to the source. The width goes into the zoom range, the height
 * follows the width, and the position moves the least distance that puts the
 * crop inside the source. An empty crop gives largestCentredCrop.
 */
CropRect limitCrop(CropRect crop, int sourceWidth, int sourceHeight) noexcept;
/** Returns the zoom of a crop in percent, rounded to an integer. */
int cropZoomPercent(const CropRect& crop, int sourceWidth, int sourceHeight) noexcept;
/** Sets the zoom in percent and keeps the centre of the crop where the source allows it. */
CropRect zoomCrop(const CropRect& crop, int percent, int sourceWidth, int sourceHeight) noexcept;
/** Moves the crop by a distance in source pixels and stops it at the source edges. */
CropRect moveCrop(const CropRect& crop, int dx, int dy, int sourceWidth, int sourceHeight) noexcept;
/**
 * Moves one corner to a source point and keeps the opposite corner fixed. The
 * axis that asks for the larger crop sets the size, so the crop keeps 13:20.
 */
CropRect dragCropCorner(const CropRect& crop,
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
    CropRect crop;
    bool enabled { true };
};

/** Receives each crop change from a CropEditor. The crop fits inside the source. */
using CropCallback = std::function<void(const CropRect&)>;

/**
 * Image well with a 13:20 crop frame and four native corner handles. The
 * part of the image outside the frame is dim. A grid divides the frame in
 * thirds.
 *
 * Input:
 * - A drag inside the frame moves it. A drag near a corner moves that corner
 *   and keeps the opposite corner fixed.
 * - Escape during a drag sends the crop from the start of the drag.
 * - The arrow keys move the frame by 1 % of the short source side. Shift
 *   moves it by 1 source pixel.
 * - + and - change the zoom by cropZoom::stepPercent and keep the centre.
 *   If the step rounds to the same size, the size changes by 1 source pixel.
 *
 * Each handle is a Tab stop in cropCorners order. The keys work from each
 * handle. Each change sends one callback with a crop inside the source. The
 * editor does not store the result. The owner sends a new model.
 *
 * The owner sets the help of the editor. The handles have no help of their
 * own, so AppShell shows the help of the editor for each handle.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model or a model with no source size sends no change.
 * The callback can send a new model. The callback must not delete the editor.
 * It cannot fail and writes no disk state.
 */
class CropEditor final : public juce::Component, public SettableHelpTarget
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
    /** Returns the crop frame in local coordinates. */
    juce::Rectangle<float> frameBounds() const;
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
    void send(const CropRect& crop);

    CropEditorModel model_;
    CropCallback callback_;
    std::array<std::unique_ptr<Handle>, 4> handles_;
    Drag drag_ { Drag::None };
    CropCorner dragCorner_ { CropCorner::TopLeft };
    CropRect dragStart_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CropEditor)
};

/** Host card that a CropPreview shows. Any thread can read it. It cannot fail. */
enum class CoverCard
{
    StudioPlayer, // Studio Player pack strip card. It shows the name and the author.
    Equator2      // Equator2 sound pack browser tile. It shows the name.
};

/**
 * Preview of one crop as a host draws it on its pack card. The card has the
 * host size and corner radius from the tokens. The host scales the crop to the
 * card width and cuts the same height from the top and the bottom. A black
 * gradient covers the card. The pack name is white and centred over the lower
 * part of the card. A name that does not fit on one line goes up to a second
 * line. The Studio Player card adds "by" and the author under the name.
 *
 * It takes no input. Its parent owns it. Construct, update, and use it on the
 * JUCE message thread. It cannot fail and writes no disk state.
 */
class CropPreview final : public juce::Component
{
public:
    /** Copies the title. The title is the accessible name. */
    CropPreview(juce::String title, CoverCard card);

    /** Returns the size of a host card in px. Any thread can call it. It cannot fail. */
    static juce::Point<int> cardSize(CoverCard card) noexcept;

    /**
     * Shows the crop part of an image with the pack name and the author. The
     * crop uses source pixels. The image can be smaller than the source.
     */
    void setPreview(juce::Image image, int sourceWidth, int sourceHeight, CropRect crop, juce::String packName,
                    juce::String author);
    /** Returns the crop that the preview shows. */
    const CropRect& crop() const noexcept { return crop_; }
    /** Returns the host card of the preview. */
    CoverCard card() const noexcept { return card_; }
    /** Returns the part of the image that the card shows, in image pixels. */
    juce::Rectangle<float> imageArea() const;
    /** Returns the name lines from top to bottom. There are one or two lines. */
    juce::StringArray nameLines() const;
    /** Returns the bounds of the card in local coordinates. */
    juce::Rectangle<float> cardBounds() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns an image handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    CoverCard card_;
    juce::Image image_;
    int sourceWidth_ { 0 };
    int sourceHeight_ { 0 };
    CropRect crop_;
    juce::String packName_;
    juce::String author_;
};
} // namespace solstice::ui