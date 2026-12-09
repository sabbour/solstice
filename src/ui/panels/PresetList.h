#pragma once

#include "components/ActionButton.h"
#include "components/ControlModel.h"
#include "components/ListRow.h"
#include "components/SearchField.h"
#include "components/SectionTile.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Searchable preset list of the active pack. It shows a search field, the
 * Select All, Clear, and Add From File buttons, and one row for each preset
 * that matches the search. Each row has a checkbox, the name, the UUID, and
 * an MPE or Standard selector. The checkbox puts the preset into the package.
 *
 * Tab moves from the search field to the buttons, then through each row and
 * its type selector. Up and Down move between rows. Space toggles the row
 * checkbox. Left and Right change the type.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model sends no event. It does not store the search
 * text, the check states, or the types. The owner sends a new model. It
 * cannot fail and writes no disk state. Allocation can throw an exception.
 */
class PresetList final : public SectionTile
{
public:
    /** Construction cannot fail. */
    PresetList();
    /** Destruction cannot fail. */
    ~PresetList() override;

    /**
     * Shows a model. The model ID is the component ID. Rows that the search
     * hides stay alive, so an event callback can send a new model safely.
     */
    void setModel(PresetListModel model);
    /** Returns the last model. */
    const PresetListModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(PresetListCallback callback);
    /** Returns the height for the current model. The height does not depend on the width. */
    int preferredHeight() const;

    /** Returns the indices into the model presets of the rows that show, in display order. */
    const std::vector<std::size_t>& visiblePresets() const noexcept { return visible_; }
    /** Returns the text that shows in place of the rows, or empty text if rows show. */
    juce::String emptyText() const;

    /** Sends Check with checked true for each visible unchecked preset. */
    void selectAllVisible();
    /** Sends Check with checked false for each visible checked preset. */
    void clearVisible();
    /** Sends AddFromFile if the model accepts input. */
    void requestAddFromFile();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class TypeCell;

    bool acceptsInput() const noexcept;
    std::vector<HelpNotice> inputNotices() const;
    juce::StringArray visibleIds(bool checked) const;
    void send(PresetListEvent event);
    void rowEvent(std::size_t row, const ItemEvent& event);
    void typeEvent(std::size_t row, const ControlEvent& event);
    void addRow();
    int rowsHeight() const;
    juce::Rectangle<int> emptyBounds() const;

    PresetListModel model_;
    PresetListCallback callback_;
    std::vector<std::size_t> visible_;
    SearchField search_;
    ActionButton selectAll_ { "Select All", ActionButton::Variant::Secondary };
    ActionButton clear_ { "Clear", ActionButton::Variant::Secondary };
    ActionButton addFromFile_ { "Add From File", ActionButton::Variant::Secondary };
    std::vector<std::unique_ptr<ListRow>> rows_;
    std::vector<std::unique_ptr<TypeCell>> types_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetList)
};
} // namespace solstice::ui
