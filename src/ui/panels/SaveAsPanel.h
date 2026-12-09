#pragma once

#include "components/ActionButton.h"
#include "components/Chip.h"
#include "components/TextField.h"
#include "components/TextLine.h"
#include "components/Toggle.h"
#include "panels/SaveAsModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * The SAVE AS panel. AppShell::showModal puts the panel over the whole editor
 * canvas, so the panel origin is the canvas origin. The panel dims the top
 * bar and covers the canvas under it. It puts each part at the canvas
 * rectangles of tokens::canvas::saveAs.
 *
 * The tag column on the left has the TYPE, SOURCE, INSTRUMENT, ARTICULATION,
 * and TIMBRE groups. TYPE has the `MPE` and `Standard` chips and the
 * `AUTO DETECT` toggle. The other groups use the labels of preset_tags, the
 * same labels as the preset browser. The form on the right has the name, the
 * target path, the replacement warning, the description, and the `Cancel`
 * and save buttons. The save button reads `Save As` for a new name and
 * `Update` for an existing name. The replacement warning shows only for
 * `Update`. An error in the model shows under the warning.
 *
 * The panel shows the model that the app sends and does not change it. A
 * chip, a type chip, or a committed field sends EditSaveAs with all panel
 * values. The save button sends SubmitSaveAs with the field text and the
 * action that it shows. Cancel and Escape send CancelSaveAs. AUTO DETECT is
 * disabled because the app has no type detection for a save. The panel does
 * not remove itself and does no file work. The owner closes the modal and
 * writes the file.
 *
 * Each control carries its catalog help. AUTO DETECT gives the reason why it
 * is disabled. A model that cannot save gives its error to the help of the
 * name field and the save button. Reading the help sends no action.
 *
 * The panel is a keyboard focus container. The name field gets the focus
 * when the panel opens.
 *
 * The app owns the panel. Construct and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class SaveAsPanel final : public juce::Component
{
public:
    /** The header text over the tag column. */
    static constexpr const char* titleText { "SAVE AS" };
    /** The replacement warning for an existing name. */
    static constexpr const char* warningText { "A preset with this name exists. Update replaces it." };
    /** The upgrade notice for a supported older preset. */
    static constexpr const char* upgradeText { "Save a 2.0.11 copy. The original stays unchanged." };

    /** Makes the panel with an empty model. */
    SaveAsPanel();
    /** Destruction cannot fail. */
    ~SaveAsPanel() override;

    /** Shows a model. During an edit, a field keeps the typed text. */
    void setModel(SaveAsModel model);
    /** Returns the last model. */
    const SaveAsModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SaveAsActionCallback callback);

    /** Returns the request with the text in the two fields, also during an edit. */
    SaveAsRequest currentRequest() const;

    /** Returns the name field. The panel owns it. */
    TextField& nameField() noexcept;
    /** Returns the description field. The panel owns it. */
    TextField& descriptionField() noexcept;
    /** Returns the target path line. The panel owns it. */
    TextLine& targetLine() noexcept;
    /** Returns the warning or upgrade notice line. It is visible for Update or an upgrade. The panel owns it. */
    TextLine& warningLine() noexcept;
    /** Returns the error line. It is visible only when the model has an error. The panel owns it. */
    TextLine& errorLine() noexcept;
    /** Returns the Cancel button. The panel owns it. */
    ActionButton& cancelButton() noexcept;
    /** Returns the save button. Its text is `Save As` or `Update`. The panel owns it. */
    ActionButton& saveButton() noexcept;
    /** Returns the AUTO DETECT toggle. The panel owns it. */
    Toggle& autoDetect() noexcept;
    /** Returns the chip of a type. The panel owns it. */
    Chip& typeChip(SaveAsPresetType type) noexcept;
    /** Returns the first chip with a label in a tag group of preset_tags::groups, or null. The panel owns it. */
    Chip* tagChip(std::size_t group, const juce::String& label) noexcept;
    /** Returns a group area: 0 is TYPE, and 1 to 4 follow preset_tags::groups. The panel owns it. */
    juce::Component& group(std::size_t index) noexcept;
    /** Returns the tag column. The panel owns it. */
    juce::Component& tagColumn() noexcept;
    /** Returns the header over the tag column. The panel owns it. */
    juce::Component& header() noexcept;

    /** Draws the scrim over the top bar and the window under it. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends CancelSaveAs. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Returns the traverser that starts the focus on the name field. JUCE calls it on the message thread. */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
    struct Parts;

    void send(const SaveAsAction& action);
    void edit(SaveAsRequest request);
    void update();

    std::unique_ptr<Parts> parts_;
    SaveAsModel model_;
    SaveAsActionCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SaveAsPanel)
};
} // namespace solstice::ui
