#pragma once

#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/SectionTile.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Library of Soundpack definitions. It shows the New, Duplicate, Delete, and
 * Import buttons, the count of checked packs, and one row for each pack. Each
 * row has a batch checkbox, the name, the preset counts, and the status. The
 * row of the active pack has the selected look.
 *
 * Tab moves through the buttons, then to the rows. Up and Down move between
 * rows. Return or a click makes a pack active. Space toggles the checkbox.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model sends no event. Duplicate and Delete send the
 * active pack ID and are disabled while canChangeActivePack is false. It does
 * not store the active pack or the check states. The owner sends a new model.
 * It cannot fail and writes no disk state. Allocation can throw an exception.
 */
class SoundpackLibrary final : public SectionTile
{
public:
    /** Construction cannot fail. */
    SoundpackLibrary();

    /**
     * Shows a model. The model ID is the component ID. Surplus rows hide and
     * stay alive, so an event callback can send a new model safely.
     */
    void setModel(SoundpackLibraryModel model);
    /** Returns the last model. */
    const SoundpackLibraryModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(LibraryCallback callback);
    /** Returns the height for the current model. The height does not depend on the width. */
    int preferredHeight() const;
    /** Returns the text that shows in place of the rows, or empty text if rows show. */
    juce::String emptyText() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    void send(LibraryAction action, const juce::String& packId, bool checked = false);
    void rowEvent(std::size_t row, const ItemEvent& event);
    int rowsHeight() const;
    juce::Rectangle<int> toolbarBounds() const;

    SoundpackLibraryModel model_;
    LibraryCallback callback_;
    IconButton new_;
    IconButton duplicate_;
    IconButton delete_;
    IconButton import_;
    std::vector<std::unique_ptr<ListRow>> rows_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundpackLibrary)
};
} // namespace solstice::ui
