#pragma once

#include "components/ActionButton.h"
#include "components/SectionTile.h"
#include "components/ValueControl.h"
#include "panels/ControlFactory.h"
#include "schema/ControlCatalog.h"

#include "Preset.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <vector>

/**
 * Shared parts of the schema composites: the value map, the generated control
 * grid, the advanced area, the group tile, and the tile row layout.
 * EffectChain and GlobalSettings use them.
 */
namespace solstice::ui
{
/**
 * Current field values by schema ID. A missing ID shows the fixture value of
 * its spec, as the fixture views need. A document view gets an entry for each
 * catalog field from documentControlValues. Plain data. Any thread can make
 * or copy it. Allocation can throw an exception.
 */
using ControlValues = std::map<juce::String, FieldValue>;

/** Returns the raw value of a spec in the map, or its fixture value. Any thread can call it. It cannot fail. */
double controlValue(const ControlValues& values, const ControlSpec& spec);

/**
 * Returns the field of a spec in the map, or a present field at the fixture
 * value. Any thread can call it. Allocation can throw an exception.
 */
FieldValue fieldValue(const ControlValues& values, const ControlSpec& spec);

/**
 * Projects a preset document into field values. Each catalog field gets an
 * entry. Each source with a Sampler, Noise, or Granular type also gets an
 * entry for each field of sourceTypeControls for that type. Each field gets the
 * state of its dependencies. A field in the document gets its raw value and
 * its exact token. A field that the document does not have gets
 * present = false, no token, and the fixture value as its raw value. The
 * owner sets settable when an edit can add the field. The function reads the
 * document on the caller thread and does not retain it. Allocation can throw
 * an exception.
 */
ControlValues documentControlValues(const solstice::preset::PresetDocument& document);

/** Converts a catalog string to a JUCE string. Any thread can call it. Allocation can throw an exception. */
juce::String specText(std::string_view text);

/**
 * Returns the specs of a section with the placement Primary or Advanced, in
 * catalog order. A Hidden spec and an out-of-scope spec never appear. The pointers stay in the static
 * catalog. Any thread can call it. An unknown section gives an empty vector.
 * Allocation can throw an exception.
 */
std::vector<const ControlSpec*> visibleControls(std::string_view section);

/**
 * Returns the catalog sections whose name is the prefix and a number, in
 * catalog order. For example, "Effect " gives "Effect 1" to "Effect 12". The
 * views point into the static catalog. Any thread can call it. Allocation can
 * throw an exception.
 */
std::vector<std::string_view> numberedSections(std::string_view prefix);

/** Visible label of a generated control. An empty function uses the spec label. */
using ControlLabel = std::function<juce::String(const ControlSpec&)>;

/**
 * One user action from a schema composite. Control forwards a ControlEvent
 * with the schema ID. SelectSlot gives the new slot index. ShowAdvanced gives
 * the new open state of the advanced area. The owner must lay out the
 * composite again after ShowAdvanced, because its height changes. Plain data.
 * The composite sends it on the JUCE message thread. The receiver can keep it.
 */
struct SchemaPanelAction
{
    enum class Kind
    {
        Control,
        SelectSlot,
        ShowAdvanced
    };

    Kind kind { Kind::Control };
    ControlEvent control;
    int slot { -1 };
    bool advancedOpen { false };
};

/** Receives each action from a schema composite. The callback must not delete the composite. */
using SchemaPanelCallback = std::function<void(const SchemaPanelAction&)>;

/**
 * Grid of generated value controls. It makes one Knob, Toggle, or Stepper
 * through ControlFactory for each spec. Each control has its schema ID as the
 * component ID. The grid puts toggles in the first rows, then steppers, then
 * knobs. A control with a value that differs from its fixture value gets a
 * modified dot. makeControlModel sets the state of each control from its
 * field. The grid hides the control of a field that is not present and lays
 * out the other controls without a gap.
 *
 * Its parent owns it. The grid owns its controls. Construct, update, and use
 * it on the JUCE message thread. Each control event goes to the callback. A
 * disabled grid sends no event. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class SchemaControlGrid final : public juce::Component
{
public:
    /**
     * Makes the controls at their fixture values. The owner selects the specs:
     * visibleControls gives the generic list, and an owner can list a Hidden
     * spec that it shows on purpose, such as a stored Sampler field.
     */
    SchemaControlGrid(std::vector<const ControlSpec*> specs, ControlEventCallback callback, ControlLabel label = {});
    /** Destroys the controls. */
    ~SchemaControlGrid() override;

    /**
     * Sends a new model to each control and lays out the grid again. A
     * disabled grid shows disabled controls. The height can change, so the
     * owner measures the grid again.
     */
    void setValues(const ControlValues& values, bool enabled);
    /** Returns the specs in the grid, in catalog order. */
    const std::vector<const ControlSpec*>& specs() const noexcept { return specs_; }
    /** Returns the control for a schema ID, or nullptr if the grid does not have it. The control of an absent field is not visible. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns true if one control or more has a value that differs from its fixture value. */
    bool isModified() const;

    /** Returns the width that shows each control kind in one row. Returns 0 for a grid with no visible control. */
    int preferredWidth() const;
    /** Returns the height for a width. Returns 0 for a grid with no visible control. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for layout. */
    void resized() override;
    /** Draws the modified dots. JUCE calls it on the message thread. */
    void paintOverChildren(juce::Graphics&) override;

private:
    struct Entry
    {
        const ControlSpec* spec;
        juce::String label;
        std::unique_ptr<juce::Component> control;
        double value;
    };

    int layout(int width, bool apply) const;
    int cellWidth(const Entry& entry) const;

    std::vector<const ControlSpec*> specs_;
    std::vector<Entry> entries_;
    std::map<juce::String, juce::Component*> byId_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SchemaControlGrid)
};

/**
 * Area for the Advanced placement controls. A disclosure button shows or
 * hides the grid. The area is closed at the start. If the list has no specs,
 * the area has no height and no button.
 *
 * Its parent owns it. Construct and use it on the JUCE message thread. The
 * button calls the toggle callback with the new open state. Allocation can
 * throw an exception. Other operations cannot fail.
 */
class AdvancedArea final : public juce::Component
{
public:
    /** Makes the grid of the Advanced specs. */
    AdvancedArea(std::vector<const ControlSpec*> specs,
                 ControlEventCallback callback,
                 std::function<void(bool open)> toggled,
                 ControlLabel label = {});

    /** Shows or hides the grid. It does not call the toggle callback. */
    void setOpen(bool open);
    /** Returns true if the grid shows. */
    bool isOpen() const noexcept { return open_; }
    /** Returns true if the area has no specs. */
    bool isEmpty() const noexcept { return grid_.specs().empty(); }
    /** Returns the grid. */
    SchemaControlGrid& grid() noexcept { return grid_; }
    /** Returns the disclosure button. */
    juce::Button& disclosure() noexcept { return button_; }

    /** Returns the height for a width. Returns 0 for an empty area. */
    int heightForWidth(int width) const;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    void updateButton();

    SchemaControlGrid grid_;
    ActionButton button_;
    std::function<void(bool)> toggled_;
    bool open_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AdvancedArea)
};

/**
 * Section tile around one body component. The functions give the preferred
 * body width and the body height for a width. The tile owns the body.
 *
 * Its parent owns it. Construct and use it on the JUCE message thread.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class PanelTile final : public SectionTile
{
public:
    /** Takes ownership of the body. */
    PanelTile(juce::String title,
              std::unique_ptr<juce::Component> body,
              std::function<int()> preferredWidth,
              std::function<int(int)> heightForWidth);

    /** Returns the body. */
    juce::Component& body() const noexcept { return *body_; }
    /** Returns the tile width that shows the body at its preferred width. */
    int preferredWidth() const;
    /** Returns the tile height for a tile width. */
    int heightForWidth(int width) const;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    std::unique_ptr<juce::Component> body_;
    std::function<int()> preferredWidth_;
    std::function<int(int)> heightForWidth_;
};

/**
 * Puts the visible tiles in rows inside an area and returns the total height.
 * A row takes tiles in order while their preferred widths fit. The tiles of a
 * row share the extra width. If apply is false, it only measures. Call it on
 * the JUCE message thread. It cannot fail.
 */
int layoutTileRows(const std::vector<PanelTile*>& tiles, juce::Rectangle<int> area, bool apply);
} // namespace solstice::ui
