#pragma once

#include "components/CurveGraph.h"
#include "components/SectionTile.h"
#include "panels/GeneratedControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a SourceCard. The owner makes a copy for each update and
 * sends it with setModel. The preview is a fixture shape in graph space. It
 * shows no audio. An empty preview draws a flat line. Plain data. Any thread
 * can make or copy it. It cannot fail.
 */
struct SourceCardModel
{
    ControlValues values;
    std::vector<GraphPoint> preview;
    bool selected { false };
    bool enabled { true };
    bool compact { false };
    bool advancedOpen { false };
};

/** One user action from a SourceCard. */
using SourceCardAction = std::variant<ControlEvent, AdvancedEvent, SelectEvent>;
/** Receives each action from a SourceCard. */
using SourceCardCallback = std::function<void(const SourceCardAction&)>;

/**
 * Card for one "Source N" catalog section. It makes one value control for
 * each visible spec of the section through ControlFactory. The header row
 * holds the type and the switches of the source. The body holds a static
 * waveform preview and the knob groups. The advanced area holds the Advanced
 * specs. It opens with the advanced button. A Hidden spec has no control.
 *
 * Each control sends a ControlEvent with its schema ID. The advanced button
 * sends an AdvancedEvent. A click on the card background sends a SelectEvent.
 * The ID of each event from the card is the section name. A disabled model
 * sends no event. The card does not store a committed value. The owner sends
 * a new model.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. The callback must not delete the
 * card. A source number outside 1 to 6 gives a card with no controls. It
 * cannot fail and writes no disk state.
 */
class SourceCard final : public SectionTile
{
public:
    /** Makes the controls of the section "Source N". Allocation can throw an exception. */
    explicit SourceCard(int source);
    /** Destruction cannot fail. */
    ~SourceCard() override;

    /** Returns the catalog section name, for example "Source 1". It is also the component ID. */
    const juce::String& section() const noexcept { return section_; }
    /** Shows a model. Each control gets its value from the model, or the fixture value. */
    void setModel(SourceCardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SourceCardModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SourceCardCallback callback);
    /** Returns the generated control with a schema ID, or nullptr. */
    juce::Component* control(const juce::String& schemaId) const { return controls_.find(schemaId); }
    /** Returns the card height for a width and the current model. */
    int heightForWidth(int width);

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Sends a SelectEvent for a click on the background. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;

private:
    class Preview;

    int layout(juce::Rectangle<int> content, bool apply);
    void send(SourceCardAction action);

    juce::String section_;
    SourceCardModel model_;
    SourceCardCallback callback_;
    GeneratedControls controls_;
    std::unique_ptr<Preview> preview_;
    std::vector<FlowGroup> header_;
    std::vector<FlowGroup> body_;
    std::vector<FlowGroup> advanced_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceCard)
};
} // namespace solstice::ui
