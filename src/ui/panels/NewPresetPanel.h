#pragma once

#include "components/ActionButton.h"
#include "components/HelpModel.h"
#include "components/ListRow.h"
#include "components/TextLine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/** One template of the New preset chooser: its name and its type text, for example "Standard". */
struct PresetTemplateModel
{
    juce::String id;
    juce::String name;
    juce::String type;
};

/**
 * View model of the New preset chooser. The blank detail describes the blank
 * preset, for example "init MPE · MPE". A selected index of -1 selects the
 * blank preset. Another index selects that template. Unsaved shows the note
 * that Create asks before it replaces the edits. A value type. Any thread can
 * make and copy it. Copy can throw an allocation exception.
 */
struct NewPresetModel
{
    juce::String blankDetail { "init MPE" };
    std::vector<PresetTemplateModel> templates;
    int selected { -1 };
    bool unsaved { false };
};

/** One action from the New preset chooser. Select and Create carry the index of the model. Any thread can copy it. */
struct NewPresetAction
{
    enum class Kind
    {
        Select,
        Cancel,
        Create
    };

    Kind kind { Kind::Cancel };
    int index { -1 };
};

/**
 * The New preset chooser. It covers the whole canvas with the scrim and shows
 * one card of tokens::canvas::dialogWidth at the centre. The card shows the
 * Blank preset row, the TEMPLATES rows, the unsaved note while the preset has
 * edits, and Cancel and Create. AppShell::showModal shows the panel. The panel
 * is a keyboard focus container, so Tab stays in the card.
 *
 * A row click or Return sends Select. Create sends Create with the selected
 * index. Cancel and Escape send Cancel. The panel does not store the
 * selection and does not remove itself. The owner sends a new model, closes
 * the modal, and makes the preset.
 *
 * Help: the Blank preset row, each template row, Cancel, and Create have
 * the catalog help of new.blank, new.template, new.cancel, and new.create.
 * The panel itself is a help target with the dialog topic. Reading the help
 * sends no action.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class NewPresetPanel final : public juce::Component, public HelpTarget
{
public:
    /** Returns the dialog topic. Called on the JUCE message thread. It sends no action. */
    std::optional<HelpModel> helpModel() const override;
    /** Makes the panel with the default model. */
    NewPresetPanel();
    /** Destruction cannot fail. */
    ~NewPresetPanel() override;

    /** Shows a model. The panel copies it. */
    void setModel(NewPresetModel model);
    /** Returns the model that shows now. */
    const NewPresetModel& model() const noexcept { return model_; }
    /** Sets the callback for each action. An empty callback drops each action. */
    void setActionCallback(std::function<void(const NewPresetAction&)> callback);

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the visible controls of the card in reading order. The panel owns them. */
    std::vector<juce::Component*> controls();
    /** Returns the row of an index: -1 for the blank preset, or a template index. The panel owns it. */
    ListRow& row(int index) noexcept;
    /** Returns Cancel. The panel owns it. */
    juce::Button& cancelButton() noexcept { return cancel_; }
    /** Returns Create. The panel owns it. */
    juce::Button& createButton() noexcept { return create_; }

    /** Draws the scrim, the card, and the titles. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Cancel. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void send(NewPresetAction action);
    int cardHeight() const;

    NewPresetModel model_;
    ListRow blank_;
    std::vector<std::unique_ptr<ListRow>> templates_;
    TextLine note_ { tokens::type::caption };
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ActionButton create_ { "Create", ActionButton::Variant::Primary };
    std::function<void(const NewPresetAction&)> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NewPresetPanel)
};
} // namespace solstice::ui
