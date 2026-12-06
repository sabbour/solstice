#include "components/CropEditor.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
bool validSource(int sourceWidth, int sourceHeight) noexcept
{
    return sourceWidth > 0 && sourceHeight > 0;
}

int shortSide(int sourceWidth, int sourceHeight) noexcept
{
    return juce::jmin(sourceWidth, sourceHeight);
}

bool isLeft(CropCorner corner) noexcept
{
    return corner == CropCorner::TopLeft || corner == CropCorner::BottomLeft;
}

bool isTop(CropCorner corner) noexcept
{
    return corner == CropCorner::TopLeft || corner == CropCorner::TopRight;
}

juce::Point<int> cornerPoint(const CropSquare& crop, CropCorner corner) noexcept
{
    return { isLeft(corner) ? crop.x : crop.x + crop.size, isTop(corner) ? crop.y : crop.y + crop.size };
}

juce::String cornerName(CropCorner corner)
{
    switch (corner)
    {
        case CropCorner::TopLeft:
            return "Top left corner";
        case CropCorner::TopRight:
            return "Top right corner";
        case CropCorner::BottomRight:
            return "Bottom right corner";
        case CropCorner::BottomLeft:
            return "Bottom left corner";
    }

    return {};
}

juce::String cornerId(CropCorner corner)
{
    switch (corner)
    {
        case CropCorner::TopLeft:
            return "topLeft";
        case CropCorner::TopRight:
            return "topRight";
        case CropCorner::BottomRight:
            return "bottomRight";
        case CropCorner::BottomLeft:
            return "bottomLeft";
    }

    return {};
}

juce::MouseCursor cornerCursor(CropCorner corner)
{
    switch (corner)
    {
        case CropCorner::TopLeft:
            return juce::MouseCursor::TopLeftCornerResizeCursor;
        case CropCorner::TopRight:
            return juce::MouseCursor::TopRightCornerResizeCursor;
        case CropCorner::BottomRight:
            return juce::MouseCursor::BottomRightCornerResizeCursor;
        case CropCorner::BottomLeft:
            return juce::MouseCursor::BottomLeftCornerResizeCursor;
    }

    return juce::MouseCursor::NormalCursor;
}

bool isZoomIn(const juce::KeyPress& key)
{
    // "=" is the unshifted "+" key on a US layout.
    const auto text = key.getTextCharacter();
    return text == '+' || text == '=' || key.isKeyCode(juce::KeyPress::numberPadAdd);
}

bool isZoomOut(const juce::KeyPress& key)
{
    const auto text = key.getTextCharacter();
    return text == '-' || text == '_' || key.isKeyCode(juce::KeyPress::numberPadSubtract);
}

// Direction 1 zooms in and -1 zooms out by one key step.
CropSquare stepZoom(const CropSquare& crop, int direction, int sourceWidth, int sourceHeight) noexcept
{
    const auto percent = cropZoomPercent(crop, sourceWidth, sourceHeight) + direction * cropZoom::stepPercent;
    const auto next = zoomCrop(crop, percent, sourceWidth, sourceHeight);
    if (next.size != crop.size)
        return next;

    // On a small source, the step rounds back to the same size. The key then changes the size by one pixel.
    const auto size = crop.size - direction;
    return limitCrop({ (crop.x * 2 + crop.size - size) / 2, (crop.y * 2 + crop.size - size) / 2, size }, sourceWidth,
                     sourceHeight);
}
} // namespace

CropSquare largestCentredCrop(int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    const auto size = shortSide(sourceWidth, sourceHeight);
    return { (sourceWidth - size) / 2, (sourceHeight - size) / 2, size };
}

int minimumCropSize(int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return 1;

    // Round up, so the smallest square never goes past the maximum zoom.
    const auto side = static_cast<long long>(shortSide(sourceWidth, sourceHeight));
    const auto size = (side * cropZoom::minimumPercent + cropZoom::maximumPercent - 1) / cropZoom::maximumPercent;
    return juce::jmax(1, static_cast<int>(size));
}

bool cropFitsSource(const CropSquare& crop, int sourceWidth, int sourceHeight) noexcept
{
    return crop.size > 0 && crop.x >= 0 && crop.y >= 0 && crop.x + crop.size <= sourceWidth
        && crop.y + crop.size <= sourceHeight;
}

CropSquare limitCrop(CropSquare crop, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    if (crop.size <= 0)
        return largestCentredCrop(sourceWidth, sourceHeight);

    crop.size = juce::jlimit(minimumCropSize(sourceWidth, sourceHeight), shortSide(sourceWidth, sourceHeight), crop.size);
    crop.x = juce::jlimit(0, sourceWidth - crop.size, crop.x);
    crop.y = juce::jlimit(0, sourceHeight - crop.size, crop.y);
    return crop;
}

int cropZoomPercent(const CropSquare& crop, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight) || crop.size <= 0)
        return cropZoom::minimumPercent;

    const auto percent = static_cast<double>(shortSide(sourceWidth, sourceHeight)) * cropZoom::minimumPercent / crop.size;
    return juce::jlimit(cropZoom::minimumPercent, cropZoom::maximumPercent, juce::roundToInt(percent));
}

CropSquare zoomCrop(const CropSquare& crop, int percent, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    const auto current = limitCrop(crop, sourceWidth, sourceHeight);
    const auto limited = juce::jlimit(cropZoom::minimumPercent, cropZoom::maximumPercent, percent);
    const auto size = juce::roundToInt(static_cast<double>(shortSide(sourceWidth, sourceHeight)) * cropZoom::minimumPercent
                                       / limited);
    // The doubled centre keeps the half pixel of an odd size.
    const auto centreX = current.x * 2 + current.size;
    const auto centreY = current.y * 2 + current.size;
    return limitCrop({ (centreX - size) / 2, (centreY - size) / 2, size }, sourceWidth, sourceHeight);
}

CropSquare moveCrop(const CropSquare& crop, int dx, int dy, int sourceWidth, int sourceHeight) noexcept
{
    return limitCrop({ crop.x + dx, crop.y + dy, crop.size }, sourceWidth, sourceHeight);
}

CropSquare dragCropCorner(const CropSquare& crop,
                          CropCorner corner,
                          juce::Point<int> sourcePoint,
                          int sourceWidth,
                          int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    const auto current = limitCrop(crop, sourceWidth, sourceHeight);
    // The anchor is the corner opposite the dragged corner.
    const auto left = isLeft(corner);
    const auto top = isTop(corner);
    const juce::Point<int> anchor { left ? current.x + current.size : current.x,
                                    top ? current.y + current.size : current.y };
    const auto reachX = left ? anchor.x - sourcePoint.x : sourcePoint.x - anchor.x;
    const auto reachY = top ? anchor.y - sourcePoint.y : sourcePoint.y - anchor.y;
    const auto room = juce::jmin(left ? anchor.x : sourceWidth - anchor.x, top ? anchor.y : sourceHeight - anchor.y);
    const auto size = juce::jlimit(minimumCropSize(sourceWidth, sourceHeight), room, juce::jmax(reachX, reachY));
    return { left ? anchor.x - size : anchor.x, top ? anchor.y - size : anchor.y, size };
}

/** One corner handle. It is a Tab stop. The editor gets its mouse events and its keys. */
class CropEditor::Handle final : public juce::Component
{
public:
    explicit Handle(CropCorner corner)
    {
        setTitle(cornerName(corner));
        setDescription(juce::CharPointer_UTF8("Arrow keys move the square. + and \xE2\x88\x92 change the zoom."));
        setWantsKeyboardFocus(true);
        setInterceptsMouseClicks(false, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        graphics.setColour(colour(tokens::colour::primaryInk));
        graphics.fillRect(area);
        graphics.setColour(colour(tokens::colour::chrome));
        graphics.drawRect(area, tokens::size::hairline);
    }
};

CropEditor::CropEditor()
{
    setTitle("Crop square");
    setDescription(juce::CharPointer_UTF8("Drag the square or its corners. Arrow keys move the square. + and \xE2\x88\x92 change the zoom."));

    for (const auto corner : cropCorners)
    {
        auto& handle = handles_[static_cast<std::size_t>(corner)];
        handle = std::make_unique<Handle>(corner);
        addAndMakeVisible(*handle);
    }

    setModel({});
}

CropEditor::~CropEditor() = default;

void CropEditor::setModel(CropEditorModel model)
{
    model_ = std::move(model);
    model_.crop = limitCrop(model_.crop, model_.sourceWidth, model_.sourceHeight);
    setComponentID(model_.id);

    for (const auto corner : cropCorners)
    {
        auto& handle = *handles_[static_cast<std::size_t>(corner)];
        handle.setComponentID(model_.id + "." + cornerId(corner));
        handle.setWantsKeyboardFocus(acceptsInput());
        handle.setVisible(acceptsInput());
    }

    resized();
    repaint();
}

void CropEditor::setCropCallback(CropCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component& CropEditor::handle(CropCorner corner) noexcept
{
    return *handles_[static_cast<std::size_t>(corner)];
}

bool CropEditor::acceptsInput() const noexcept
{
    return model_.enabled && model_.image.isValid() && validSource(model_.sourceWidth, model_.sourceHeight);
}

juce::Rectangle<float> CropEditor::imageBounds() const
{
    if (!validSource(model_.sourceWidth, model_.sourceHeight))
        return {};

    const juce::Rectangle<float> source { static_cast<float>(model_.sourceWidth), static_cast<float>(model_.sourceHeight) };
    return juce::RectanglePlacement(juce::RectanglePlacement::centred)
        .appliedTo(source, getLocalBounds().toFloat().reduced(static_cast<float>(tokens::space::sm)));
}

float CropEditor::scale() const
{
    return model_.sourceWidth > 0 ? imageBounds().getWidth() / static_cast<float>(model_.sourceWidth) : 0.0f;
}

juce::Point<float> CropEditor::localPoint(juce::Point<int> sourcePoint) const
{
    return imageBounds().getPosition() + sourcePoint.toFloat() * scale();
}

juce::Rectangle<float> CropEditor::squareBounds() const
{
    const auto size = static_cast<float>(model_.crop.size) * scale();
    return { localPoint({ model_.crop.x, model_.crop.y }), localPoint({ model_.crop.x, model_.crop.y }) + juce::Point<float>(size, size) };
}

juce::Point<int> CropEditor::sourcePoint(juce::Point<float> localPosition) const
{
    const auto factor = scale();
    if (factor <= 0.0f)
        return {};

    return ((localPosition - imageBounds().getPosition()) / factor).roundToInt();
}

CropEditor::Drag CropEditor::dragAt(juce::Point<float> localPosition, CropCorner& corner) const
{
    // A corner takes the press first, so a small square can still be resized.
    for (const auto candidate : cropCorners)
    {
        if (localPoint(cornerPoint(model_.crop, candidate)).getDistanceFrom(localPosition) <= tokens::size::graphNodeHitRadius)
        {
            corner = candidate;
            return Drag::Corner;
        }
    }

    return squareBounds().contains(localPosition) ? Drag::Move : Drag::None;
}

void CropEditor::send(const CropSquare& crop)
{
    if (crop != model_.crop && callback_)
        callback_(crop);
}

void CropEditor::paint(juce::Graphics& graphics)
{
    const auto well = getLocalBounds().toFloat();
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(well, tokens::size::insetRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(well.reduced(tokens::size::hairline * 0.5f), tokens::size::insetRadius, tokens::size::hairline);

    if (!model_.image.isValid() || !validSource(model_.sourceWidth, model_.sourceHeight))
    {
        drawText(graphics, "No cover art", getLocalBounds(), tokens::type::caption, juce::Justification::centred);
        return;
    }

    const auto image = imageBounds();
    graphics.drawImage(model_.image, image, juce::RectanglePlacement::stretchToFit);

    // The scrim dims the four bands around the square, so the crop shows at full brightness.
    const auto square = squareBounds();
    graphics.setColour(colour(tokens::colour::scrim));
    graphics.fillRect(image.withBottom(square.getY()));
    graphics.fillRect(image.withTop(square.getBottom()));
    graphics.fillRect(image.withTop(square.getY()).withBottom(square.getBottom()).withRight(square.getX()));
    graphics.fillRect(image.withTop(square.getY()).withBottom(square.getBottom()).withLeft(square.getRight()));

    graphics.setColour(colour(tokens::colour::caption));
    for (int line = 1; line <= 2; ++line)
    {
        const auto offset = square.getWidth() * static_cast<float>(line) / 3.0f;
        graphics.fillRect(square.withX(square.getX() + offset).withWidth(tokens::size::hairline));
        graphics.fillRect(square.withY(square.getY() + offset).withHeight(tokens::size::hairline));
    }

    graphics.setColour(colour(tokens::colour::primaryInk));
    graphics.drawRect(square, tokens::size::indicatorWidth);
}

void CropEditor::resized()
{
    const auto size = tokens::size::graphNodeDiameter;

    for (const auto corner : cropCorners)
    {
        const auto centre = localPoint(cornerPoint(model_.crop, corner));
        handle(corner).setBounds(juce::Rectangle<float>(size, size).withCentre(centre).toNearestInt());
    }
}

void CropEditor::mouseMove(const juce::MouseEvent& event)
{
    if (!acceptsInput())
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    auto corner = CropCorner::TopLeft;
    const auto drag = dragAt(event.position, corner);
    setMouseCursor(drag == Drag::Corner ? cornerCursor(corner)
                   : drag == Drag::Move ? juce::MouseCursor(juce::MouseCursor::DraggingHandCursor)
                                        : juce::MouseCursor(juce::MouseCursor::NormalCursor));
}

void CropEditor::mouseDown(const juce::MouseEvent& event)
{
    drag_ = acceptsInput() ? dragAt(event.position, dragCorner_) : Drag::None;
    dragStart_ = model_.crop;
}

void CropEditor::mouseDrag(const juce::MouseEvent& event)
{
    if (drag_ == Drag::None || !acceptsInput())
        return;

    // The offset goes from the start crop. A press near the corner then keeps the square in place.
    const auto offset = (event.getOffsetFromDragStart().toFloat() / scale()).roundToInt();

    if (drag_ == Drag::Move)
        send(moveCrop(dragStart_, offset.x, offset.y, model_.sourceWidth, model_.sourceHeight));
    else
        send(dragCropCorner(dragStart_, dragCorner_, cornerPoint(dragStart_, dragCorner_) + offset, model_.sourceWidth,
                            model_.sourceHeight));
}

void CropEditor::mouseUp(const juce::MouseEvent&)
{
    drag_ = Drag::None;
}

bool CropEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        // Escape without a drag goes to the parent, so the modal can close.
        if (drag_ == Drag::None)
            return false;

        drag_ = Drag::None;
        send(dragStart_);
        return true;
    }

    if (!acceptsInput())
        return false;

    const auto width = model_.sourceWidth;
    const auto height = model_.sourceHeight;
    const auto step = key.getModifiers().isShiftDown() ? 1 : juce::jmax(1, shortSide(width, height) / 100);

    if (key.isKeyCode(juce::KeyPress::leftKey))
        send(moveCrop(model_.crop, -step, 0, width, height));
    else if (key.isKeyCode(juce::KeyPress::rightKey))
        send(moveCrop(model_.crop, step, 0, width, height));
    else if (key.isKeyCode(juce::KeyPress::upKey))
        send(moveCrop(model_.crop, 0, -step, width, height));
    else if (key.isKeyCode(juce::KeyPress::downKey))
        send(moveCrop(model_.crop, 0, step, width, height));
    else if (isZoomIn(key))
        send(stepZoom(model_.crop, 1, width, height));
    else if (isZoomOut(key))
        send(stepZoom(model_.crop, -1, width, height));
    else
        return false;

    return true;
}

CropPreview::CropPreview(juce::String title)
{
    setTitle(std::move(title));
    setInterceptsMouseClicks(false, false);
}

void CropPreview::setPreview(juce::Image image, int sourceWidth, int sourceHeight, CropSquare crop)
{
    image_ = std::move(image);
    sourceWidth_ = sourceWidth;
    sourceHeight_ = sourceHeight;
    crop_ = limitCrop(crop, sourceWidth, sourceHeight);
    repaint();
}

juce::Rectangle<float> CropPreview::imageArea() const
{
    if (!image_.isValid() || sourceWidth_ <= 0)
        return {};

    const auto factor = static_cast<float>(image_.getWidth()) / static_cast<float>(sourceWidth_);
    return juce::Rectangle<float>(static_cast<float>(crop_.x), static_cast<float>(crop_.y), static_cast<float>(crop_.size),
                                  static_cast<float>(crop_.size))
        * factor;
}

void CropPreview::paint(juce::Graphics& graphics)
{
    const auto area = getLocalBounds().toFloat();
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRect(area);

    const auto source = imageArea();
    if (!source.isEmpty())
    {
        // A transform keeps the fraction of a source pixel. Integer source bounds would move a small preview.
        juce::Graphics::ScopedSaveState state(graphics);
        graphics.reduceClipRegion(getLocalBounds());
        graphics.drawImageTransformed(image_,
                                      juce::AffineTransform::translation(-source.getX(), -source.getY())
                                          .scaled(area.getWidth() / source.getWidth(), area.getHeight() / source.getHeight()));
    }

    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRect(area, tokens::size::hairline);
}

std::unique_ptr<juce::AccessibilityHandler> CropPreview::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
}
} // namespace solstice::ui
