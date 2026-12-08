#pragma once

#include "GallerySection.h"

#include "components/ActionButton.h"
#include "components/PianoKeyboard.h"
#include "components/TextLine.h"
#include "components/XyPad.h"
#include "panels/EditorPanelState.h"
#include "panels/ModulationPopup.h"
#include "shell/AppShell.h"

#include <array>
#include <map>
#include <memory>
#include <vector>

namespace solstice::gallery::editor
{
/**
 * A destination knob of the fixture. A drag on it sends RingDrag. A context
 * click sends OpenModulation. The pointer sends PointControl. It shows its
 * value, its connection ring, and the highlight of the active source. The
 * fixture owns it.
 */
class DestinationFixture final : public juce::Component
{
public:
    /** Copies the schema ID. The fixture keeps the callback alive. */
    DestinationFixture(juce::String id, ui::EditorPanelCallback send);

    /** Shows the value, the sum of the connection amounts, and the highlight. */
    void setShown(double value, double ring, bool highlighted);
    /** Returns the schema ID. */
    const juce::String& id() const noexcept { return id_; }
    /** Returns the sum of the connection amounts that the ring shows. */
    double ring() const noexcept { return ring_; }
    /** Returns true if the knob shows the highlight of the active source. */
    bool isHighlighted() const noexcept { return highlighted_; }

    /** JUCE calls these methods on the message thread. */
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    /** Shift+F10 opens the modulation pop-up, as a right-click does. */
    bool keyPressed(const juce::KeyPress&) override;

private:
    juce::String id_;
    ui::EditorPanelCallback send_;
    double value_ { 0.0 };
    double ring_ { 0.0 };
    bool highlighted_ { false };
};

/**
 * Fixture panels for the shared editor selection of Slice N. An AppShell
 * shows SYNTH, ROUTING, and EFFECTS fixture pages above one shared lower
 * workspace fixture. Each control sends a typed action to one
 * EditorPanelState. The fixture applies each request to its own values: a
 * preset edit changes a value, a connection edit changes the connection
 * list, and a macro move or a note counts as a host call. Nothing writes a
 * file or calls a plugin. A desktop focus listener sends FocusControl for the
 * control that gets the keyboard focus.
 *
 * The modulation pop-up is the production ModulationPopup. The fixture turns
 * its requests into connection edits. The page slices replace the fixture
 * pages with the production views. The
 * cross-panel tests drive CP01 to CP17 through these controls.
 *
 * Construct and use it on the JUCE message thread. It cannot fail.
 */
class PanelStateFixture final : public GallerySection, private juce::FocusChangeListener
{
public:
    PanelStateFixture();
    ~PanelStateFixture() override;

    /** Applies one action as the app does and updates every fixture view. */
    void send(const ui::EditorPanelAction& action);
    /** Sends the same focus input that the desktop listener sends. */
    void setFocusedControl(juce::Component* focused);

    /** Returns the shared state. */
    const ui::EditorPanelState& state() const noexcept { return state_; }
    /** Returns the connection list that the matrix, the rings, and the pop-up read. */
    const std::vector<ui::ModulationLink>& connections() const noexcept { return connections_; }
    /** Returns the stored value of a fixture field. A field that the fixture does not have returns 0. */
    double value(const juce::String& id) const;
    /** Returns the number of preset edits that changed a value or a connection. */
    int presetWrites() const noexcept { return presetWrites_; }
    /** Returns the number of live macro moves and note gestures that went to the host. */
    int hostCalls() const noexcept { return hostCalls_; }
    /** Returns the live macro values X and Y. */
    std::array<double, 2> macros() const noexcept { return macros_; }

    /** Returns the fixture shell. */
    ui::AppShell& shell() noexcept { return shell_; }
    /** Returns the fixture pages and panels. */
    juce::Component& synthPage() noexcept;
    juce::Component& routingPage() noexcept;
    juce::Component& effectsPage() noexcept;
    juce::Component& workspace() noexcept;
    juce::Component& globalPanel() noexcept;
    ui::ModulationPopup& modulationPopup() noexcept;

    /** Returns the controls of the SYNTH fixture page. */
    ui::ActionButton& sourceBadge(int source);
    ui::ActionButton& sourceRow(int source);
    ui::ActionButton& analyzerButton();
    ui::ActionButton& filterTypeButton();
    ui::ActionButton& nextWavetableButton();
    DestinationFixture& destination(int index);
    /** Returns the text of the SYNTH center: "SOURCE N" or "ANALYZER". */
    juce::String centerText() const;
    /** Returns the content name of the selected source row. */
    juce::String contentText() const;

    /** Returns the controls and the text of the ROUTING fixture page. */
    ui::ActionButton& sendButton();
    juce::String routingText() const;

    /** Returns the controls and the inspector text of the EFFECTS fixture page. */
    ui::ActionButton& effectSlot(int slot);
    juce::String inspectorText() const;

    /** Returns the controls and the text of the lower workspace fixture. */
    ui::ActionButton& envelopeTab(int index);
    ui::ActionButton& lfoTab(int index);
    ui::ActionButton& curveTab(int index);
    ui::ActionButton& mathTab(ui::MathTab tab);
    ui::ActionButton& macroDot();
    ui::ActionButton& expandButton(ui::WorkspaceExpansion panel);
    ui::ActionButton& curveEditButton();
    ui::XyPad& macroPad();
    ui::PianoKeyboard& piano();
    juce::String envelopeText() const;
    juce::String lfoText() const;
    juce::String lowerRowsText() const;
    juce::String helpText() const;
    juce::String matrixText() const;
    juce::String macroText() const;

    /** Returns the close button of the GLOBAL fixture overlay. */
    ui::ActionButton& globalCloseButton();

    /** GallerySection overrides. JUCE calls them on the message thread. */
    int heightForWidth(int width) override;
    void resized() override;

private:
    class SynthPage;
    class RoutingPage;
    class EffectsPage;
    class Workspace;
    class Overlay;

    void globalFocusChanged(juce::Component* focused) override;
    void apply(const ui::EditorRequest& request);
    void showPage();
    void showOverlay(ui::EditorOverlay before);
    void update();
    void apply(const ui::ModulationPopupAction& action);
    juce::Component* pageFor(ui::EditorTab tab) noexcept;
    DestinationFixture* destinationFor(const juce::String& id) noexcept;

    ui::EditorPanelState state_;
    std::vector<ui::ModulationLink> connections_;
    std::map<juce::String, double> values_;
    std::array<double, 2> macros_ { 0.5, 0.5 };
    int presetWrites_ { 0 };
    int hostCalls_ { 0 };

    ui::AppShell shell_;
    std::unique_ptr<SynthPage> synth_;
    std::unique_ptr<RoutingPage> routing_;
    std::unique_ptr<EffectsPage> effects_;
    std::unique_ptr<Workspace> workspace_;
    std::unique_ptr<Overlay> global_;
    ui::ModulationPopup popup_;
    juce::Component install_;
};
} // namespace solstice::gallery::editor
