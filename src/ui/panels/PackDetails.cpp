#include "panels/PackDetails.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
/** Display well for the cover art. It draws the model image or a caption. It takes no input. */
class PackDetails::CoverWell final : public juce::Component
{
public:
    CoverWell()
    {
        setInterceptsMouseClicks(false, false);
        setTitle("Cover art");
    }

    void setImage(juce::Image image, const juce::String& packName)
    {
        image_ = std::move(image);
        setDescription(image_.isValid() ? "Cover art of " + packName : juce::String("No cover art"));
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(area, tokens::size::insetRadius);
        drawInsetFrame(graphics, area);

        if (!image_.isValid())
        {
            drawText(graphics, "No cover art", getLocalBounds(), tokens::type::caption, juce::Justification::centred);
            return;
        }

        // The image keeps its aspect ratio inside the well, so a crop that is not square shows no distortion.
        graphics.drawImage(image_, area.reduced(static_cast<float>(tokens::space::xs)), juce::RectanglePlacement::centred);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
    }

private:
    juce::Image image_;
};

PackDetails::PackDetails()
    : SectionTile("Pack details"), well_(std::make_unique<CoverWell>())
{
    name_.setEventCallback([this](const TextEvent& event)
    {
        if (event.gesture == TextGesture::Commit)
            send(PackDetailsAction::Rename, event.text);
    });
    selectImage_.onClick = [this] { requestSelectImage(); };
    crop_.onClick = [this] { requestCrop(); };

    addAndMakeVisible(name_);
    addAndMakeVisible(*well_);
    addAndMakeVisible(selectImage_);
    addAndMakeVisible(crop_);
    setModel({});
}

PackDetails::~PackDetails()
{
    selectImage_.onClick = nullptr;
    crop_.onClick = nullptr;
}

bool PackDetails::acceptsInput() const noexcept
{
    return model_.enabled && model_.packId.isNotEmpty();
}

void PackDetails::setModel(PackDetailsModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);

    TextModel name;
    name.id = model_.id + ".name";
    name.label = "Name";
    name.text = model_.name;
    // With no active pack, the placeholder tells the user why the field is disabled.
    name.placeholder = model_.packId.isEmpty() ? "No pack selected" : "Enter a pack name";
    name.detail = "The pack folder and the manifest use this name.";
    name.enabled = acceptsInput();
    name.invalid = model_.nameError.isNotEmpty();
    name.errorText = model_.nameError;
    name_.setModel(name);

    well_->setImage(model_.coverArt, model_.name);
    selectImage_.setComponentID(model_.id + ".selectImage");
    crop_.setComponentID(model_.id + ".crop");
    selectImage_.setEnabled(acceptsInput());
    // Crop needs an image. Select Image stays enabled, so the user can add the first image.
    crop_.setEnabled(acceptsInput() && model_.coverArt.isValid());
    resized();
    repaint();
}

void PackDetails::setEventCallback(PackDetailsCallback callback)
{
    callback_ = std::move(callback);
}

void PackDetails::send(PackDetailsAction action, const juce::String& text)
{
    if (acceptsInput() && callback_)
        callback_({ action, model_.packId, text });
}

void PackDetails::requestSelectImage()
{
    send(PackDetailsAction::SelectImage);
}

void PackDetails::requestCrop()
{
    if (model_.coverArt.isValid())
        send(PackDetailsAction::Crop);
}

int PackDetails::preferredHeight() const
{
    return heightForContent(name_.preferredHeight() + tokens::space::md + tokens::type::controlLabel.lineHeight
                            + tokens::space::xs + tokens::size::coverArt);
}

juce::Rectangle<int> PackDetails::coverLabelBounds() const
{
    return contentBounds()
        .withTrimmedTop(name_.preferredHeight() + tokens::space::md)
        .withHeight(tokens::type::controlLabel.lineHeight);
}

void PackDetails::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    drawText(graphics, "Cover art", coverLabelBounds(), tokens::type::controlLabel,
             colour(acceptsInput() ? tokens::colour::secondaryInk : tokens::colour::disabledInk));

    // The caption goes under the buttons, at the right of the well.
    const auto caption = juce::Rectangle<int>(selectImage_.getX(),
                                              crop_.getBottom() + tokens::space::sm,
                                              juce::jmax(0, getWidth() - tokens::space::tilePaddingX - selectImage_.getX()),
                                              tokens::type::caption.lineHeight);
    drawText(graphics, model_.coverArtDetail, caption, tokens::type::caption);
}

void PackDetails::resized()
{
    auto content = contentBounds();
    name_.setBounds(content.removeFromTop(name_.preferredHeight()));

    auto cover = content.withTrimmedTop(tokens::space::md + tokens::type::controlLabel.lineHeight + tokens::space::xs)
                     .withHeight(tokens::size::coverArt);
    well_->setBounds(cover.removeFromLeft(tokens::size::coverArt));
    cover.removeFromLeft(tokens::space::md);

    // Both buttons get the width of the wider label, so they align as one column.
    const auto width = juce::jmin(cover.getWidth(),
                                  juce::jmax(selectImage_.preferredWidth(tokens::space::md), crop_.preferredWidth(tokens::space::md)));
    auto column = cover.withWidth(width);
    selectImage_.setBounds(column.removeFromTop(tokens::size::controlHeight));
    column.removeFromTop(tokens::space::sm);
    crop_.setBounds(column.removeFromTop(tokens::size::controlHeight));
}
} // namespace solstice::ui
