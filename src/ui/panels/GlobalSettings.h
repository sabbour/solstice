#pragma once

#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * View model for GlobalSettings. The owner makes a copy for each update.
 * Plain data. Any thread can make or copy it. It cannot fail.
 */
struct GlobalSettingsModel
{
    ControlValues values; // a missing ID shows the fixture value
    bool enabled { true };
};

/**
 * Composite for the "Global" catalog section. It puts the generated controls
 * into groups: tuning, level, voice, routing, effects, slide, portamento,
 * tempo and sync, and engine. A group without controls does not show. The
 * GLOBAL modal panel uses this composite as its content.
 *
 * The composite generates one control for each visible spec through
 * ControlFactory. Advanced specs go into the advanced area. Hidden specs
 * never appear. A control sends Control with its schema ID.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It does not store the committed values. The owner sends a new
 * model. A disabled model sends no Control action. Allocation can throw an
 * exception. Other operations cannot fail. It writes no disk state.
 */
class GlobalSettings final : public juce::Component
{
public:
    /** Makes the groups and the controls at the fixture values. */
    GlobalSettings();
    /** Destroys the tiles and the controls. */
    ~GlobalSettings() override;

    /** Shows a model in each control. */
    void setModel(GlobalSettingsModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const GlobalSettingsModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SchemaPanelCallback callback);

    /** Returns the visible specs of the section, in catalog order. */
    const std::vector<const ControlSpec*>& specs() const noexcept { return specs_; }
    /** Returns the titles of the groups that show, in display order. */
    juce::StringArray groupTitles() const;
    /** Returns the title of the group that holds a schema ID, or empty text. Advanced controls give "Advanced". */
    juce::String groupOf(const juce::String& schemaId) const;
    /** Returns the control for a schema ID, or nullptr if the composite does not have it. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the advanced area. */
    AdvancedArea& advanced() noexcept { return *advanced_; }
    /** Opens or closes the advanced area. It sends no action. */
    void setAdvancedOpen(bool open);

    /** Returns the height for a width. */
    int heightForWidth(int width) const;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    std::vector<PanelTile*> tiles() const;

    std::vector<const ControlSpec*> specs_;
    GlobalSettingsModel model_;
    SchemaPanelCallback callback_;

    std::vector<std::unique_ptr<PanelTile>> groupTiles_;
    std::vector<SchemaControlGrid*> grids_;
    std::unique_ptr<AdvancedArea> advanced_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlobalSettings)
};
} // namespace solstice::ui
