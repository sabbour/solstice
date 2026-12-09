#include "panels/CoverCropPanel.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
// The preview column holds the two host card previews side by side and Reset Crop.
constexpr int columnWidth { tokens::size::studioPlayerCardWidth + tokens::space::md + tokens::size::equator2TileWidth };
constexpr int previewHeight { juce::jmax(tokens::size::studioPlayerCardHeight, tokens::size::equator2TileHeight) };
// A 3:2 source fills the well at the scale of mock 41.
constexpr int naturalWellWidth { tokens::size::coverArt * 5 / 2 };
constexpr int wellHeight { tokens::size::coverArt * 2 };
constexpr int naturalCardWidth { tokens::space::tilePaddingX * 2 + naturalWellWidth + tokens::space::lg + columnWidth };
constexpr int headerHeight { tokens::space::md + tokens::type::pageTitle.lineHeight + tokens::space::xs
                             + tokens::type::pageSubtitle.lineHeight + tokens::space::lg };
constexpr int footerHeight { tokens::space::md + tokens::size::controlHeight + tokens::space::md };
constexpr int minimumCardTop { tokens::size::topBarHeight + tokens::space::gutter };

const juce::String keyboardHint { juce::CharPointer_UTF8("Arrow keys move the frame. + and \xE2\x88\x92 change the zoom.") };

int cardWidth(int panelWidth)
{
    return juce::jmax(0, juce::jmin(naturalCardWidth, panelWidth - tokens::space::pageMinMargin * 2));
}

// The Zoom value cannot be invalid. The source line then uses the empty error line of the slider.
int sourceLineTop(const juce::Component& slider)
{
    return slider.getBottom() - tokens::type::detail.lineHeight + tokens::space::xs;
}

int bodyHeight(int sliderHeight)
{
    return wellHeight + tokens::space::md + sliderHeight + tokens::space::xs;
}

int cardHeight(int sliderHeight)
{
    return headerHeight + bodyHeight(sliderHeight) + tokens::space::md + footerHeight;
}

juce::String sourceText(const CoverCropModel& model)
{
    if (model.sourceName.isEmpty())
        return "No image";

    return model.sourceName + juce::String(juce::CharPointer_UTF8(" \xC2\xB7 ")) + juce::String(model.sourceWidth)
         + juce::String(juce::CharPointer_UTF8(" \xC3\x97 ")) + juce::String(model.sourceHeight);
}
} // namespace

CoverCropPanel::CoverCropPanel()
{
    setTitle("Crop Cover Art");
    // The panel is a focus container, so Tab and Shift+Tab stay in the card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    IconButtonModel close;
    close.label = "Close";
    close.icon = Icon::Close;
    close.compact = true;
    close_.setModel(close);
    close_.setEventCallback([this](const ItemEvent&) { cancel(); });

    editor_.setCropCallback([this](const CropRect& crop) { setCandidate(crop); });
    zoom_.setEventCallback([this](const ControlEvent& event) { applyZoom(event); });
    reset_.onClick = [this] { resetCrop(); };
    cancel_.onClick = [this] { cancel(); };
    apply_.onClick = [this] { apply(); };

    // The handles come first, so the first handle gets the focus when the panel opens. Close is the last Tab stop.
    auto order = 1;
    for (juce::Component* child : std::initializer_list<juce::Component*> { &editor_, &zoom_, &reset_, &cancel_, &apply_, &close_ })
    {
        child->setExplicitFocusOrder(order++);
        addAndMakeVisible(*child);
    }

    for (const auto corner : cropCorners)
        editor_.handle(corner).setExplicitFocusOrder(static_cast<int>(corner) + 1);

    addAndMakeVisible(studioPlayerPreview_);
    addAndMakeVisible(equator2Preview_);
    setModel({});
}

CoverCropPanel::~CoverCropPanel()
{
    reset_.onClick = nullptr;
    cancel_.onClick = nullptr;
    apply_.onClick = nullptr;
}

bool CoverCropPanel::hasSource() const noexcept
{
    return model_.image.isValid() && model_.sourceWidth > 0 && model_.sourceHeight > 0;
}

std::vector<HelpNotice> CoverCropPanel::unavailableNotices() const
{
    if (hasSource())
        return {};
    return { { HelpNoticeKind::DisabledDependency, "The pack has no cover art.", "Use Select Image to add an image." } };
}

void CoverCropPanel::setModel(CoverCropModel model)
{
    model_ = std::move(model);
    model_.crop = limitCrop(model_.crop, model_.sourceWidth, model_.sourceHeight);
    zoomStart_.reset();
    setComponentID(model_.id);
    close_.setComponentID(model_.id + ".close");
    reset_.setComponentID(model_.id + ".reset");
    cancel_.setComponentID(model_.id + ".cancel");
    apply_.setComponentID(model_.id + ".apply");
    reset_.setEnabled(hasSource());
    apply_.setEnabled(hasSource());
    attachHelp(close_, catalogHelp("crop.close"));
    attachHelp(cancel_, catalogHelp("crop.cancel"));
    attachHelp(reset_, catalogHelp("crop.reset", std::nullopt, unavailableNotices()));
    attachHelp(apply_, catalogHelp("crop.apply", std::nullopt, unavailableNotices()));
    editor_.setHelpModel(catalogHelp("crop.frame", std::nullopt, unavailableNotices()));
    setCandidate(model_.crop);
}

void CoverCropPanel::setEventCallback(CoverCropCallback callback)
{
    callback_ = std::move(callback);
}

void CoverCropPanel::setCandidate(CropRect crop)
{
    candidate_ = limitCrop(crop, model_.sourceWidth, model_.sourceHeight);

    CropEditorModel editor;
    editor.id = model_.id + ".crop";
    editor.image = model_.image;
    editor.sourceWidth = model_.sourceWidth;
    editor.sourceHeight = model_.sourceHeight;
    editor.crop = candidate_;
    editor.enabled = hasSource();
    editor_.setModel(editor);

    const auto percent = cropZoomPercent(candidate_, model_.sourceWidth, model_.sourceHeight);
    ControlModel zoom;
    zoom.id = model_.id + ".zoom";
    zoom.label = "Zoom";
    zoom.value = percent;
    zoom.minimum = cropZoom::minimumPercent;
    zoom.maximum = cropZoom::maximumPercent;
    zoom.defaultValue = cropZoom::minimumPercent;
    zoom.valueText = juce::String(percent);
    zoom.format = [](double value) { return juce::String(juce::roundToInt(value)); };
    zoom.unit = "%";
    zoom.enabled = hasSource();
    zoom.help = catalogHelp("crop.zoom", std::nullopt, unavailableNotices());
    zoom_.setModel(zoom);

    for (auto* preview : { &studioPlayerPreview_, &equator2Preview_ })
        preview->setPreview(model_.image, model_.sourceWidth, model_.sourceHeight, candidate_, model_.packName,
                            model_.author);
}

void CoverCropPanel::applyZoom(const ControlEvent& event)
{
    // Each step of a slider drag zooms the crop from the start of the drag. The centre then cannot move during the drag.
    if (event.gesture == ControlGesture::Preview && !zoomStart_.has_value())
        zoomStart_ = candidate_;

    const auto start = zoomStart_.value_or(candidate_);
    if (event.gesture != ControlGesture::Preview)
        zoomStart_.reset();

    // Cancel restores the exact crop from the start of the drag.
    if (event.gesture == ControlGesture::Cancel)
        setCandidate(start);
    else
        setCandidate(zoomCrop(start, juce::roundToInt(event.value), model_.sourceWidth, model_.sourceHeight));
}

void CoverCropPanel::send(CoverCropAction action, const CropRect& crop)
{
    if (callback_)
        callback_({ action, model_.packId, model_.sourceRevision, crop });
}

void CoverCropPanel::apply()
{
    if (hasSource())
        send(CoverCropAction::Apply, candidate_);
}

void CoverCropPanel::cancel()
{
    setCandidate(model_.crop);
    send(CoverCropAction::Cancel, model_.crop);
}

void CoverCropPanel::resetCrop()
{
    if (hasSource())
        setCandidate(largestCentredCrop(model_.sourceWidth, model_.sourceHeight));
}

juce::Rectangle<int> CoverCropPanel::cardBounds() const
{
    const auto width = cardWidth(getWidth());
    const auto height = cardHeight(zoom_.preferredHeight());
    // The card sits at the centre of the window. A short window puts it under the top bar.
    const auto top = juce::jmax(minimumCardTop, (getHeight() - height) / 2);
    return { (getWidth() - width) / 2, top, width, height };
}

int CoverCropPanel::naturalHeight(int) const
{
    return minimumCardTop + cardHeight(zoom_.preferredHeight()) + tokens::space::gutter;
}

void CoverCropPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));

    const auto card = cardBounds();
    drawTileFrame(graphics, card.toFloat());

    auto header = card.reduced(tokens::space::tilePaddingX, 0).withTrimmedTop(tokens::space::md);
    header.removeFromRight(close_.preferredSize() + tokens::space::sm);
    drawText(graphics, getTitle(), header.removeFromTop(tokens::type::pageTitle.lineHeight), tokens::type::pageTitle);
    header.removeFromTop(tokens::space::xs);
    drawText(graphics,
             "Drag the frame or its corners to choose the part of the image that the pack shows.",
             header.removeFromTop(tokens::type::pageSubtitle.lineHeight),
             tokens::type::pageSubtitle);

    const auto column = studioPlayerPreview_.getBounds().withWidth(columnWidth);
    drawText(graphics, "PREVIEW",
             column.withY(editor_.getY()).withHeight(tokens::type::sectionTitle.lineHeight), tokens::type::sectionTitle);
    // Both labels share one line under the taller card.
    const auto labelTop = studioPlayerPreview_.getY() + previewHeight + tokens::space::xs;
    for (const auto& [preview, label] : { std::pair<const CropPreview*, const char*> { &studioPlayerPreview_, "Studio Player" },
                                          std::pair<const CropPreview*, const char*> { &equator2Preview_, "Equator2" } })
        drawText(graphics, label,
                 preview->getBounds().withY(labelTop).withHeight(tokens::type::controlLabel.lineHeight),
                 tokens::type::controlLabel);

    auto source = editor_.getBounds().withY(sourceLineTop(zoom_)).withHeight(tokens::type::detail.lineHeight);
    const juce::String sourceLabel { "Source" };
    drawText(graphics, sourceLabel,
             source.removeFromLeft(static_cast<int>(std::ceil(textWidth(sourceLabel, tokens::type::caption)))),
             tokens::type::caption);
    source.removeFromLeft(tokens::space::sm);
    drawText(graphics, sourceText(model_), source, tokens::type::detail);

    const auto divider = cancel_.getY() - tokens::space::md;
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(card.withY(divider).withHeight(static_cast<int>(tokens::size::hairline)));

    const auto hint = juce::Rectangle<int>(card.getX() + tokens::space::tilePaddingX, cancel_.getY(),
                                           juce::jmax(0, cancel_.getX() - tokens::space::sm - card.getX() - tokens::space::tilePaddingX),
                                           cancel_.getHeight());
    drawText(graphics, keyboardHint, hint, tokens::type::detail);
}

void CoverCropPanel::resized()
{
    const auto card = cardBounds();
    const auto inner = card.reduced(tokens::space::tilePaddingX, 0);

    const auto closeSize = close_.preferredSize();
    close_.setBounds(card.getRight() - tokens::space::md - closeSize, card.getY() + tokens::space::md, closeSize, closeSize);

    const auto top = card.getY() + headerHeight;
    const auto well = juce::Rectangle<int>(inner.getX(), top, juce::jmax(0, inner.getWidth() - tokens::space::lg - columnWidth),
                                           wellHeight);
    editor_.setBounds(well);

    auto column = juce::Rectangle<int>(well.getRight() + tokens::space::lg, top, columnWidth, wellHeight);
    column.removeFromTop(tokens::type::sectionTitle.lineHeight + tokens::space::md);
    auto previews = column.removeFromTop(previewHeight);
    const auto studioPlayer = CropPreview::cardSize(CoverCard::StudioPlayer);
    const auto equator2 = CropPreview::cardSize(CoverCard::Equator2);
    studioPlayerPreview_.setBounds(previews.removeFromLeft(studioPlayer.x).withHeight(studioPlayer.y));
    previews.removeFromLeft(tokens::space::md);
    equator2Preview_.setBounds(previews.removeFromLeft(equator2.x).withHeight(equator2.y));

    const auto sliderHeight = zoom_.preferredHeight();
    zoom_.setBounds(well.getX(), well.getBottom() + tokens::space::md, well.getWidth(), sliderHeight);
    // Reset Crop is centred on the label and track of the slider, not on its empty error line.
    const auto sliderCentre = zoom_.getY() + (sliderHeight - tokens::type::detail.lineHeight) / 2;
    reset_.setBounds(column.getX(), sliderCentre - tokens::size::controlHeight / 2, columnWidth, tokens::size::controlHeight);

    const auto buttonWidth = juce::jmax(cancel_.preferredWidth(tokens::space::lg), apply_.preferredWidth(tokens::space::lg));
    const auto buttonTop = card.getBottom() - tokens::space::md - tokens::size::controlHeight;
    apply_.setBounds(inner.getRight() - buttonWidth, buttonTop, buttonWidth, tokens::size::controlHeight);
    cancel_.setBounds(apply_.getX() - tokens::space::sm - buttonWidth, buttonTop, buttonWidth, tokens::size::controlHeight);
}

bool CoverCropPanel::keyPressed(const juce::KeyPress& key)
{
    // Escape from a control without a drag comes here.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        cancel();
        return true;
    }

    return false;
}
} // namespace solstice::ui
