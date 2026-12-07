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

juce::Point<int> cornerPoint(const CropRect& crop, CropCorner corner) noexcept
{
    return { isLeft(corner) ? crop.x : crop.x + crop.width, isTop(corner) ? crop.y : crop.y + crop.height };
}

int maximumCropWidth(int sourceWidth, int sourceHeight) noexcept
{
    return juce::jmin(sourceWidth, cropWidthFor(sourceHeight));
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
CropRect stepZoom(const CropRect& crop, int direction, int sourceWidth, int sourceHeight) noexcept
{
    const auto percent = cropZoomPercent(crop, sourceWidth, sourceHeight) + direction * cropZoom::stepPercent;
    const auto next = zoomCrop(crop, percent, sourceWidth, sourceHeight);
    if (next.width != crop.width)
        return next;

    // On a small source, the step rounds back to the same size. The key then changes the width by one pixel.
    const auto width = crop.width - direction;
    const auto height = cropHeightFor(width);
    return limitCrop({ (crop.x * 2 + crop.width - width) / 2, (crop.y * 2 + crop.height - height) / 2, width, height },
                     sourceWidth, sourceHeight);
}
} // namespace

CropRect largestCentredCrop(int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    const auto width = maximumCropWidth(sourceWidth, sourceHeight);
    const auto height = cropHeightFor(width);
    return { (sourceWidth - width) / 2, (sourceHeight - height) / 2, width, height };
}

int minimumCropWidth(int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return 1;

    // Round up, so the smallest crop never goes past the maximum zoom.
    const auto widest = static_cast<long long>(maximumCropWidth(sourceWidth, sourceHeight));
    const auto width = (widest * cropZoom::minimumPercent + cropZoom::maximumPercent - 1) / cropZoom::maximumPercent;
    return juce::jmax(1, static_cast<int>(width));
}

bool cropFitsSource(const CropRect& crop, int sourceWidth, int sourceHeight) noexcept
{
    return crop.width > 0 && crop.height == cropHeightFor(crop.width) && crop.x >= 0 && crop.y >= 0
        && crop.x + crop.width <= sourceWidth && crop.y + crop.height <= sourceHeight;
}

CropRect limitCrop(CropRect crop, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    if (crop.width <= 0)
        return largestCentredCrop(sourceWidth, sourceHeight);

    crop.width = juce::jlimit(minimumCropWidth(sourceWidth, sourceHeight), maximumCropWidth(sourceWidth, sourceHeight),
                              crop.width);
    crop.height = cropHeightFor(crop.width);
    crop.x = juce::jlimit(0, sourceWidth - crop.width, crop.x);
    crop.y = juce::jlimit(0, sourceHeight - crop.height, crop.y);
    return crop;
}

int cropZoomPercent(const CropRect& crop, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight) || crop.width <= 0)
        return cropZoom::minimumPercent;

    const auto percent = static_cast<double>(maximumCropWidth(sourceWidth, sourceHeight)) * cropZoom::minimumPercent
                       / crop.width;
    return juce::jlimit(cropZoom::minimumPercent, cropZoom::maximumPercent, juce::roundToInt(percent));
}

CropRect zoomCrop(const CropRect& crop, int percent, int sourceWidth, int sourceHeight) noexcept
{
    if (!validSource(sourceWidth, sourceHeight))
        return {};

    const auto current = limitCrop(crop, sourceWidth, sourceHeight);
    const auto limited = juce::jlimit(cropZoom::minimumPercent, cropZoom::maximumPercent, percent);
    const auto width = juce::roundToInt(static_cast<double>(maximumCropWidth(sourceWidth, sourceHeight))
                                        * cropZoom::minimumPercent / limited);
    const auto height = cropHeightFor(width);
    // The doubled centre keeps the half pixel of an odd size.
    const auto centreX = current.x * 2 + current.width;
    const auto centreY = current.y * 2 + current.height;
    return limitCrop({ (centreX - width) / 2, (centreY - height) / 2, width, height }, sourceWidth, sourceHeight);
}

CropRect moveCrop(const CropRect& crop, int dx, int dy, int sourceWidth, int sourceHeight) noexcept
{
    return limitCrop({ crop.x + dx, crop.y + dy, crop.width, crop.height }, sourceWidth, sourceHeight);
}

CropRect dragCropCorner(const CropRect& crop,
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
    const juce::Point<int> anchor { left ? current.x + current.width : current.x,
                                    top ? current.y + current.height : current.y };
    const auto reachX = left ? anchor.x - sourcePoint.x : sourcePoint.x - anchor.x;
    const auto reachY = top ? anchor.y - sourcePoint.y : sourcePoint.y - anchor.y;
    const auto room = juce::jmin(left ? anchor.x : sourceWidth - anchor.x,
                                 cropWidthFor(top ? anchor.y : sourceHeight - anchor.y));
    const auto width = juce::jlimit(minimumCropWidth(sourceWidth, sourceHeight), room,
                                    juce::jmax(reachX, cropWidthFor(reachY)));
    const auto height = cropHeightFor(width);
    return { left ? anchor.x - width : anchor.x, top ? anchor.y - height : anchor.y, width, height };
}

/** One corner handle. It is a Tab stop. The editor gets its mouse events and its keys. */
class CropEditor::Handle final : public juce::Component
{
public:
    explicit Handle(CropCorner corner)
    {
        setTitle(cornerName(corner));
        setDescription(juce::CharPointer_UTF8("Arrow keys move the frame. + and \xE2\x88\x92 change the zoom."));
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
    setTitle("Crop frame");
    setDescription(juce::CharPointer_UTF8("Drag the frame or its corners. Arrow keys move the frame. + and \xE2\x88\x92 change the zoom."));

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

juce::Rectangle<float> CropEditor::frameBounds() const
{
    const auto factor = scale();
    return { localPoint({ model_.crop.x, model_.crop.y }),
             localPoint({ model_.crop.x, model_.crop.y })
                 + juce::Point<float>(static_cast<float>(model_.crop.width) * factor,
                                      static_cast<float>(model_.crop.height) * factor) };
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
    // A corner takes the press first, so a small frame can still be resized.
    for (const auto candidate : cropCorners)
    {
        if (localPoint(cornerPoint(model_.crop, candidate)).getDistanceFrom(localPosition) <= tokens::size::graphNodeHitRadius)
        {
            corner = candidate;
            return Drag::Corner;
        }
    }

    return frameBounds().contains(localPosition) ? Drag::Move : Drag::None;
}

void CropEditor::send(const CropRect& crop)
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

    // The scrim dims the four bands around the frame, so the crop shows at full brightness.
    const auto frame = frameBounds();
    graphics.setColour(colour(tokens::colour::scrim));
    graphics.fillRect(image.withBottom(frame.getY()));
    graphics.fillRect(image.withTop(frame.getBottom()));
    graphics.fillRect(image.withTop(frame.getY()).withBottom(frame.getBottom()).withRight(frame.getX()));
    graphics.fillRect(image.withTop(frame.getY()).withBottom(frame.getBottom()).withLeft(frame.getRight()));

    graphics.setColour(colour(tokens::colour::caption));
    for (int line = 1; line <= 2; ++line)
    {
        const auto fraction = static_cast<float>(line) / 3.0f;
        graphics.fillRect(frame.withX(frame.getX() + frame.getWidth() * fraction).withWidth(tokens::size::hairline));
        graphics.fillRect(frame.withY(frame.getY() + frame.getHeight() * fraction).withHeight(tokens::size::hairline));
    }

    graphics.setColour(colour(tokens::colour::primaryInk));
    graphics.drawRect(frame, tokens::size::indicatorWidth);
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

    // The offset goes from the start crop. A press near the corner then keeps the frame in place.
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

namespace
{
/** Measured geometry of one host card. An author centre of 0 means that the card shows no author. */
struct CardStyle
{
    int width;
    int height;
    float radius;
    int nameCentre;
    int authorCentre;
};

constexpr CardStyle cardStyle(CoverCard card) noexcept
{
    if (card == CoverCard::Equator2)
        return { tokens::size::equator2TileWidth, tokens::size::equator2TileHeight, tokens::size::equator2TileRadius,
                 tokens::size::equator2NameCentre, 0 };

    return { tokens::size::studioPlayerCardWidth, tokens::size::studioPlayerCardHeight,
             tokens::size::studioPlayerCardRadius, tokens::size::studioPlayerNameCentre,
             tokens::size::studioPlayerAuthorCentre };
}

juce::Rectangle<int> textLine(juce::Rectangle<float> card, float centre, int lineHeight)
{
    return juce::Rectangle<float>(card.getX() + static_cast<float>(tokens::space::sm), centre - static_cast<float>(lineHeight) / 2.0f,
                                  card.getWidth() - static_cast<float>(tokens::space::sm * 2), static_cast<float>(lineHeight))
        .toNearestInt();
}
} // namespace

CropPreview::CropPreview(juce::String title, CoverCard card)
    : card_(card)
{
    setTitle(std::move(title));
    setInterceptsMouseClicks(false, false);
}

juce::Point<int> CropPreview::cardSize(CoverCard card) noexcept
{
    const auto style = cardStyle(card);
    return { style.width, style.height };
}

void CropPreview::setPreview(juce::Image image, int sourceWidth, int sourceHeight, CropRect crop, juce::String packName,
                             juce::String author)
{
    image_ = std::move(image);
    sourceWidth_ = sourceWidth;
    sourceHeight_ = sourceHeight;
    crop_ = limitCrop(crop, sourceWidth, sourceHeight);
    packName_ = std::move(packName);
    author_ = std::move(author);
    repaint();
}

juce::Rectangle<float> CropPreview::cardBounds() const
{
    const auto size = cardSize(card_).toFloat();
    return juce::Rectangle<float>(size.x, size.y).withCentre(getLocalBounds().toFloat().getCentre());
}

juce::Rectangle<float> CropPreview::imageArea() const
{
    if (!image_.isValid() || sourceWidth_ <= 0 || crop_.width <= 0 || crop_.height <= 0)
        return {};

    const auto card = cardSize(card_).toFloat();
    auto area = juce::Rectangle<float>(static_cast<float>(crop_.x), static_cast<float>(crop_.y),
                                       static_cast<float>(crop_.width), static_cast<float>(crop_.height));
    // The host fills the card with the crop and cuts the same amount from both ends of the long side.
    const auto shownHeight = area.getWidth() * card.y / card.x;
    if (shownHeight <= area.getHeight())
        area = area.withSizeKeepingCentre(area.getWidth(), shownHeight);
    else
        area = area.withSizeKeepingCentre(area.getHeight() * card.x / card.y, area.getHeight());

    return area * (static_cast<float>(image_.getWidth()) / static_cast<float>(sourceWidth_));
}

juce::StringArray CropPreview::nameLines() const
{
    const auto words = juce::StringArray::fromTokens(packName_.trim(), true);
    if (words.isEmpty())
        return {};

    const auto room = static_cast<float>(cardSize(card_).x - tokens::space::sm * 2);
    // The first line takes the words that fit, and at least one word. The rest goes on the last line.
    juce::String first = words[0];
    int next = 1;
    while (next < words.size() && textWidth(first + " " + words[next], tokens::type::coverName) <= room)
        first << " " << words[next++];

    juce::StringArray lines;
    lines.add(first);
    if (next < words.size())
        lines.add(words.joinIntoString(" ", next));
    return lines;
}

void CropPreview::paint(juce::Graphics& graphics)
{
    const auto style = cardStyle(card_);
    const auto card = cardBounds();

    juce::Graphics::ScopedSaveState state(graphics);
    juce::Path shape;
    shape.addRoundedRectangle(card, style.radius);
    graphics.reduceClipRegion(shape);
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRect(card);

    const auto source = imageArea();
    if (!source.isEmpty())
    {
        // A transform keeps the fraction of a source pixel. Integer source bounds would move a small preview.
        graphics.drawImageTransformed(image_,
                                      juce::AffineTransform::translation(-source.getX(), -source.getY())
                                          .scaled(card.getWidth() / source.getWidth(), card.getHeight() / source.getHeight())
                                          .translated(card.getX(), card.getY()));
    }

    graphics.setGradientFill(juce::ColourGradient(colour(tokens::colour::coverShadeTop), card.getX(), card.getY(),
                                                  colour(tokens::colour::coverShadeBottom), card.getX(), card.getBottom(),
                                                  false));
    graphics.fillRect(card);

    const auto lines = nameLines();
    const auto lineHeight = tokens::type::coverName.lineHeight;
    for (int index = 0; index < lines.size(); ++index)
    {
        const auto centre = card.getY() + static_cast<float>(style.nameCentre - (lines.size() - 1 - index) * lineHeight);
        drawText(graphics, lines[index], textLine(card, centre, lineHeight), tokens::type::coverName,
                 juce::Justification::centred);
    }

    if (style.authorCentre > 0 && author_.isNotEmpty())
        drawText(graphics, "by " + author_,
                 textLine(card, card.getY() + static_cast<float>(style.authorCentre), tokens::type::caption.lineHeight),
                 tokens::type::caption, juce::Justification::centred);
}

std::unique_ptr<juce::AccessibilityHandler> CropPreview::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
}
} // namespace solstice::ui