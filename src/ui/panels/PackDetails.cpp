#include "panels/PackDetails.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
constexpr int fieldGap { tokens::space::xs };
constexpr int groupTitleHeight { tokens::type::sectionTitle.lineHeight + tokens::space::sm };
} // namespace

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
    bind(name_, PackDetailsAction::Rename);
    bind(manifestId_, PackDetailsAction::SetManifestId);
    bind(version_, PackDetailsAction::SetVersion);
    bind(author_, PackDetailsAction::SetAuthor);
    bind(description_, PackDetailsAction::SetDescription);
    selectImage_.onClick = [this] { requestSelectImage(); };
    crop_.onClick = [this] { requestCrop(); };
    save_.onClick = [this] { savePack(); };

    addAndMakeVisible(*well_);
    addAndMakeVisible(selectImage_);
    addAndMakeVisible(crop_);
    addAndMakeVisible(save_);
    setModel({});
}

PackDetails::~PackDetails()
{
    selectImage_.onClick = nullptr;
    crop_.onClick = nullptr;
    save_.onClick = nullptr;
}

void PackDetails::bind(TextField& field, PackDetailsAction action)
{
    field.setEventCallback([this, action](const TextEvent& event)
    {
        if (event.gesture == TextGesture::Commit)
            send(action, event.text);
    });
    addAndMakeVisible(field);
}

bool PackDetails::acceptsInput() const noexcept
{
    return model_.enabled && model_.packId.isNotEmpty();
}

std::vector<HelpNotice> PackDetails::inputNotices() const
{
    if (!model_.enabled)
        return { installRunningNotice() };
    if (model_.packId.isEmpty())
        return { { HelpNoticeKind::DisabledDependency, "No pack is active.", "Click a pack in the library." } };
    return {};
}

TextModel PackDetails::fieldModel(const char* suffix, const char* label, const juce::String& text,
                                  const juce::String& error, std::string_view help) const
{
    TextModel field;
    field.id = model_.id + "." + suffix;
    field.label = label;
    field.text = text;
    field.enabled = acceptsInput();
    field.invalid = error.isNotEmpty();
    field.errorText = error;
    auto notices = inputNotices();
    if (error.isNotEmpty())
        notices.push_back({ HelpNoticeKind::InvalidInput, error, {} });
    field.help = catalogHelp(help, std::nullopt, std::move(notices));
    return field;
}

void PackDetails::setModel(PackDetailsModel model)
{
    // A list row takes no focus, so a pack switch can leave a field in an edit. The edit belongs to the old
    // pack. Commit it with the old workspace ID before the fields show the new pack.
    if (model.packId != model_.packId)
        commitDirtyFields();

    model_ = std::move(model);
    setComponentID(model_.id);

    auto name = fieldModel("name", "Name", model_.name, model_.nameError, "install.details.name");
    // With no active pack, the placeholder tells the user why the field is disabled.
    name.placeholder = model_.packId.isEmpty() ? "No pack selected" : "Enter a pack name";
    name.detail = "The pack folder and the manifest use this name.";
    name_.setModel(name);

    auto manifestId = fieldModel("manifestId", "Pack ID", model_.manifestId, model_.manifestIdError,
                                 "install.details.pack-id");
    manifestId.placeholder = model_.packId.isEmpty() ? juce::String() : "com.example.pack";
    manifestId.detail = "ROLI Studio Player uses this ID to identify the pack.";
    manifestId_.setModel(manifestId);

    auto version = fieldModel("version", "Version", model_.version, model_.versionError, "install.details.version");
    version.placeholder = model_.packId.isEmpty() ? juce::String() : "1.0.0";
    version_.setModel(version);

    author_.setModel(fieldModel("author", "Author", model_.author, {}, "install.details.author"));
    description_.setModel(fieldModel("description", "Description", model_.description, {}, "install.details.description"));

    well_->setImage(model_.coverArt, model_.name);
    selectImage_.setComponentID(model_.id + ".selectImage");
    crop_.setComponentID(model_.id + ".crop");
    save_.setComponentID(model_.id + ".save");
    selectImage_.setEnabled(acceptsInput());
    // Crop needs an image. Select Image stays enabled, so the user can add the first image.
    crop_.setEnabled(acceptsInput() && model_.coverArt.isValid());
    save_.setEnabled(acceptsInput() && model_.canSave);

    attachHelp(selectImage_, catalogHelp("install.details.select-image", std::nullopt, inputNotices()));
    auto cropNotices = inputNotices();
    if (cropNotices.empty() && !model_.coverArt.isValid())
        cropNotices.push_back({ HelpNoticeKind::DisabledDependency, "The pack has no cover art.",
                                "Use Select Image to add an image." });
    attachHelp(crop_, catalogHelp("install.details.crop", std::nullopt, std::move(cropNotices)));
    auto saveNotices = inputNotices();
    if (saveNotices.empty() && !model_.canSave)
        saveNotices.push_back({ HelpNoticeKind::DisabledDependency, "The pack has no unsaved changes.", {} });
    attachHelp(save_, catalogHelp("install.details.save", std::nullopt, std::move(saveNotices)));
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
        callback_({ action, model_.packId, text, model_.draftRevision });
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

void PackDetails::savePack()
{
    // Save Pack takes no focus from a mouse click, so a field can still hold an edit. The owner gets the edit
    // first and can send a model with a new revision. Save Pack then names that revision.
    commitDirtyFields();

    if (model_.canSave)
        send(PackDetailsAction::SavePack);
}

void PackDetails::commitDirtyFields()
{
    // The callback of a commit can send a new model. That model synchronizes each field that has no edit.
    for (auto* field : { &name_, &manifestId_, &version_, &author_, &description_ })
        if (field->isDirty())
            field->commitEdit();
}

int PackDetails::fieldsHeight() const
{
    return name_.preferredHeight() + fieldGap + manifestId_.preferredHeight() + fieldGap + version_.preferredHeight()
         + fieldGap + author_.preferredHeight() + fieldGap + description_.preferredHeight();
}

int PackDetails::preferredHeight() const
{
    return heightForContent(fieldsHeight() + tokens::space::md + groupTitleHeight + tokens::size::coverArt
                            + tokens::space::lg + tokens::size::controlHeight);
}

juce::Rectangle<int> PackDetails::coverTitleBounds() const
{
    return contentBounds()
        .withTrimmedTop(fieldsHeight() + tokens::space::md)
        .withHeight(tokens::type::sectionTitle.lineHeight);
}

void PackDetails::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    // COVER ART is a group title, like VALIDATION in the install target.
    drawText(graphics, "COVER ART", coverTitleBounds(), tokens::type::sectionTitle,
             colour(acceptsInput() ? tokens::colour::primaryInk : tokens::colour::disabledInk));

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

    for (auto* field : { &name_, &manifestId_, &version_, &author_, &description_ })
    {
        if (field != &name_)
            content.removeFromTop(fieldGap);

        field->setBounds(content.removeFromTop(field->preferredHeight()));
    }

    content.removeFromTop(tokens::space::md + groupTitleHeight);
    auto cover = content.removeFromTop(tokens::size::coverArt);
    well_->setBounds(cover.removeFromLeft(tokens::size::coverArt));
    cover.removeFromLeft(tokens::space::md);

    // Both buttons get the width of the wider label, so they align as one column.
    const auto width = juce::jmin(cover.getWidth(),
                                  juce::jmax(selectImage_.preferredWidth(tokens::space::md), crop_.preferredWidth(tokens::space::md)));
    auto column = cover.withWidth(width);
    selectImage_.setBounds(column.removeFromTop(tokens::size::controlHeight));
    column.removeFromTop(tokens::space::sm);
    crop_.setBounds(column.removeFromTop(tokens::size::controlHeight));

    content.removeFromTop(tokens::space::lg);
    save_.setBounds(content.removeFromTop(tokens::size::controlHeight));
}
} // namespace solstice::ui
