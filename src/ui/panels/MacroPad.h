#pragma once

#include "components/Knob.h"
#include "components/SectionTile.h"
#include "components/XyPad.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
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

/** Count of live macros: Macro 1, Macro 2, Macro 3, Macro X, and Macro Y. */
inline constexpr int liveMacroCount { 5 };

/**
 * Returns the automation ID of a live macro: "Synth Macro 1" to "Synth
 * Macro 5". This is also the name of its VST3 parameter. Macro X is index 3
 * and Macro Y is index 4. Any thread can call it. Allocation can throw an
 * exception.
 */
juce::String liveMacroId(int macro);

/** Returns the label of a live macro: "Macro 1", "Macro 2", "Macro 3", "Macro X", or "Macro Y". */
juce::String liveMacroLabel(int macro);

/**
 * Returns the name that descriptions stores for a live macro, for example
 * "Rhythm Mod". A macro without a name, or with an empty name, gets its
 * default label from liveMacroLabel. Any thread can call it. Allocation can
 * throw an exception.
 */
juce::String liveMacroLabel(int macro, const std::vector<MacroDescription>& descriptions);

/**
 * Live values of the five macros, 0 to 1. The app reads them from the plugin.
 * They are performance state, not preset data. If available is false, the
 * host cannot take live values, and the live controls show the disabled
 * state. Plain data. Any thread can make or copy it. It cannot fail.
 */
struct LiveMacros
{
    std::array<double, liveMacroCount> values {};
    bool available { true };
};

/** Returns true when the values and the availability are equal. It cannot fail. */
inline bool operator==(const LiveMacros& a, const LiveMacros& b) noexcept
{
    return a.values == b.values && a.available == b.available;
}

/** Returns true when the values or the availability are different. It cannot fail. */
inline bool operator!=(const LiveMacros& a, const LiveMacros& b) noexcept
{
    return !(a == b);
}

/**
 * One live macro gesture. The macro is 0 to 4, as liveMacroId gives. The
 * value is 0 to 1. Preview comes during a drag. Commit comes on release or
 * from a key or wheel step. Cancel gives the value at the start of the
 * gesture. Reset gives 0. A live action never edits the preset document.
 * gestureId stays fixed during one drag. A zero ID marks a key or wheel
 * action. The tile sends it on the JUCE message thread. The action is a copy.
 * The receiver can keep it.
 */
struct MacroAction
{
    int macro { 0 };
    ControlGesture gesture { ControlGesture::Commit };
    double value { 0.0 };
    std::uint64_t gestureId { 0 }; // one drag ID. Zero marks a single wheel or key commit.
};

/** Receives each live macro action. The callback must not delete the sender. */
using MacroActionCallback = std::function<void(const MacroAction&)>;

/**
 * View model for a MacroPad. The owner makes a copy for each update and sends
 * it with setModel. The values hold the document fields: Randomise and the
 * saved Macro N values. The live macros set the five knobs and the X/Y pad.
 * The pad model gives the pad ID and labels. The live X and Y values replace
 * its x and y. Plain data. Any thread can make or copy it. Allocation can
 * throw an exception.
 */
struct MacroPadModel
{
    ControlValues values;
    std::vector<MacroDescription> descriptions;
    XyPadModel pad;
    LiveMacros live;
    bool selected { false };
    bool enabled { true };
    bool advancedOpen { false };
};

/** One user action from a MacroPad. ControlEvent is a document edit. MacroAction is live performance. */
using MacroPadAction = std::variant<ControlEvent, MacroAction, AdvancedEvent, SelectEvent>;
/** Receives each action from a MacroPad. */
using MacroPadCallback = std::function<void(const MacroPadAction&)>;

/**
 * Tile for the "Macros" catalog section. It shows the live knobs Macro 1,
 * Macro 2, Macro 3, Macro X, and Macro Y, then the X/Y pad, the Randomise
 * knobs, and the description list. The Macro X knob and the pad X axis show
 * the same value. The Macro Y knob and the pad Y axis show the same value.
 * The items wrap to a new line in a narrow tile. The AdvancedArea holds the
 * saved Macro N fields as "Saved Macro 1" to "Saved Macro Y" and the Advanced
 * specs of the section. A Hidden spec has no control.
 *
 * A live knob or the pad sends MacroAction. A pad gesture sends one action
 * for X, then one for Y. The tile shows the value of each live action at
 * once, so the knobs and the pad stay together until the owner sends a new
 * model. A document control sends a ControlEvent with its schema ID. The
 * advanced button sends an AdvancedEvent. A click on the tile background
 * sends a SelectEvent. The ID of an AdvancedEvent or a SelectEvent is
 * "Macros". A disabled model sends no event. If the live macros are not
 * available, the live controls are disabled and the document controls stay
 * available.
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

    /** Shows a model. Each document control gets its value from the model, or the fixture value. */
    void setModel(MacroPadModel model);
    /**
     * Shows new live macro values. It updates only the five live knobs and the
     * pad, and keeps the document controls and the layout. If the values and
     * the shown knob values are equal to the new values, it does nothing and
     * requests no repaint.
     */
    void setLive(const LiveMacros& live);
    /** Returns the last model. The reference is valid until the next setModel. */
    const MacroPadModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(MacroPadCallback callback);
    /** Returns the generated document control with a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns a live knob. The macro is 0 to 4. The tile owns it. */
    Knob& liveKnob(int macro) noexcept;
    /** Returns the X/Y pad. */
    XyPad& pad() noexcept { return pad_; }
    /** Returns the advanced area. The tile owns it. */
    AdvancedArea& advanced() noexcept { return *advanced_; }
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
    class LiveKnobs;

    int layout(juce::Rectangle<int> content, bool apply) const;
    void send(MacroPadAction action);
    void sendLive(int macro, ControlGesture gesture, double value);
    void showLive();

    const juce::String section_ { "Macros" };
    MacroPadModel model_;
    MacroPadCallback callback_;
    std::array<double, liveMacroCount> shown_ {};
    std::array<std::uint64_t, liveMacroCount> liveGestureIds_ {};
    std::uint64_t nextLiveGestureId_ { 1 };
    XyPad pad_;
    std::unique_ptr<LiveKnobs> live_;
    std::unique_ptr<SchemaControlGrid> header_;
    std::vector<std::unique_ptr<SchemaControlGrid>> grids_;
    std::unique_ptr<Descriptions> descriptions_;
    std::unique_ptr<AdvancedArea> advanced_;
    mutable std::vector<FlowItem> body_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroPad)
};
} // namespace solstice::ui
