#pragma once

#include "components/ActionButton.h"
#include "components/SectionTile.h"
#include "components/TextField.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <string_view>
#include <vector>

namespace solstice::ui
{
/**
 * Details of the active pack: the Name, Pack ID, Version, Author, and
 * Description fields, the COVER ART well with Select Image and Crop, and
 * Save Pack. The well shows the model image. The composite opens no image
 * file and no crop dialog. Crop is enabled when the pack has cover art. Save
 * Pack is enabled when the model canSave flag is set.
 *
 * A committed field edit sends one event with the workspace ID, the
 * committed text, and the draft revision. The Description text keeps its line
 * breaks. A model for another pack first commits each open field edit with
 * the old workspace ID. Save Pack first commits each open field edit, then
 * sends the draft revision of the model that the owner sent back. Tab moves
 * through the fields in display order, then to Select Image, Crop, and Save
 * Pack.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model or a model with no pack sends no event. It does
 * not store the text or the image. The owner sends a new model. It cannot
 * fail and writes no disk state. Allocation can throw an exception.
 */
class PackDetails final : public SectionTile
{
public:
    /** Construction cannot fail. */
    PackDetails();
    /** Destruction cannot fail. */
    ~PackDetails() override;

    /** Shows a model. The model ID is the component ID. */
    void setModel(PackDetailsModel model);
    /** Returns the last model. */
    const PackDetailsModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(PackDetailsCallback callback);
    /** Returns the height for the current model. The height does not depend on the width. */
    int preferredHeight() const;

    /** Sends SelectImage if the model accepts input. */
    void requestSelectImage();
    /** Sends Crop if the model accepts input and has cover art. */
    void requestCrop();
    /**
     * Commits each open field edit, then sends SavePack with the draft
     * revision if the model accepts input and canSave is set.
     */
    void savePack();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class CoverWell;

    bool acceptsInput() const noexcept;
    void send(PackDetailsAction action, const juce::String& text = {});
    void commitDirtyFields();
    void bind(TextField& field, PackDetailsAction action);
    std::vector<HelpNotice> inputNotices() const;
    TextModel fieldModel(const char* suffix, const char* label, const juce::String& text, const juce::String& error,
                         std::string_view help) const;
    int fieldsHeight() const;
    juce::Rectangle<int> coverTitleBounds() const;

    PackDetailsModel model_;
    PackDetailsCallback callback_;
    TextField name_;
    TextField manifestId_;
    TextField version_;
    TextField author_;
    TextField description_ { TextField::Style::Multiline };
    std::unique_ptr<CoverWell> well_;
    ActionButton selectImage_ { "Select Image", ActionButton::Variant::Secondary };
    ActionButton crop_ { "Crop", ActionButton::Variant::Secondary };
    ActionButton save_ { "Save Pack", ActionButton::Variant::Secondary };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PackDetails)
};
} // namespace solstice::ui
