#pragma once

#include "components/SectionTile.h"
#include "components/XyPad.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * Description of one macro, for example "Filter Motion". The schema ID names
 * the macro control. Plain data. Any thread can make or copy it. It cannot
 * fail.
 */
struct MacroDescription
{
    juce::String schemaId;
    juce::String text;
};

/**
 * View model for a MacroPad. The owner makes a copy for each update and sends
 * it with setModel. The descriptions and the pad are fixture data. Issue #6
 * connects them to preset data. Plain data. Any thread can make or copy it.
 * It cannot fail.
 */
struct MacroPadModel
{
    ControlValues values;
    std::vector<MacroDescription> descriptions;
    XyPadModel pad;
    bool selected { false };
    bool enabled { true };
    bool advancedOpen { false };
};

/** One user action from a MacroPad. */
using MacroPadAction = std::variant<ControlEvent, XyEvent, AdvancedEvent, SelectEvent>;
/** Receives each action from a MacroPad. */
using MacroPadCallback = std::function<void(const MacroPadAction&)>;

/**
 * Tile for the "Macros" catalog section. It makes one value control for each
 * visible spec of the section through SchemaControlGrid: one grid for the
 * macro knobs and one for the Randomise knobs. A description list names each
 * macro that has a description. An X/Y pad follows the lists. The items wrap
 * to a new line in a narrow tile. The AdvancedArea holds the Advanced specs,
 * if the section has them. A Hidden spec has no control.
 *
 * Each control sends a ControlEvent with its schema ID. The pad sends an
 * XyEvent with the pad ID of the model. The advanced button sends an
 * AdvancedEvent. A click on the tile background sends a SelectEvent. The ID
 * of an AdvancedEvent or a SelectEvent is "Macros". A disabled model disables
 * the pad and sends no event. The tile does not store a committed value. The
 * owner sends a new model.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. The callback must not delete the
 * tile. A description with an unknown schema ID does not show. It cannot fail
 * and writes no disk state.
 */
class MacroPad final : public SectionTile
{
public:
    /** Makes the controls of the section "Macros". Allocation can throw an exception. */
    MacroPad();
    /** Destruction cannot fail. */
    ~MacroPad() override;

    /** Shows a model. Each control gets its value from the model, or the fixture value. */
    void setModel(MacroPadModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const MacroPadModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(MacroPadCallback callback);
    /** Returns the generated control with a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the X/Y pad. */
    XyPad& pad() noexcept { return pad_; }
    /** Returns the descriptions that show, as "label: text" lines in control order. */
    juce::StringArray shownDescriptions() const;
    /** Returns the tile height for a width and the current model. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the group captions. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Sends a SelectEvent for a click on the background. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;

private:
    class Descriptions;

    int layout(juce::Rectangle<int> content, bool apply) const;
    void send(MacroPadAction action);

    const juce::String section_ { "Macros" };
    MacroPadModel model_;
    MacroPadCallback callback_;
    XyPad pad_;
    std::unique_ptr<SchemaControlGrid> header_;
    std::vector<std::unique_ptr<SchemaControlGrid>> grids_;
    std::unique_ptr<Descriptions> descriptions_;
    std::unique_ptr<AdvancedArea> advanced_;
    mutable std::vector<FlowItem> body_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroPad)
};
} // namespace solstice::ui
