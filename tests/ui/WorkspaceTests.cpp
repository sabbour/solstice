#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "editor/WorkspaceFixture.h"

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/PianoKeyboard.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/TextLine.h"
#include "components/Toggle.h"
#include "components/VerticalSlider.h"
#include "components/XyPad.h"
#include "schema/ControlCatalog.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace
{
using namespace solstice;
using gallery::editor::WorkspaceFixture;
namespace contract = solstice::layout_contract;

constexpr std::array<double, 2> scales { 1.0, 0.75 };

std::unique_ptr<WorkspaceFixture> makeFixture(double scale = 1.0, const char* state = "workspace")
{
    auto fixture = std::make_unique<WorkspaceFixture>();
    fixture->setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
    REQUIRE(fixture->shell().canvasScale() == doctest::Approx(scale));
    const auto& states = gallery::editor::workspaceStates();
    const auto found = std::find_if(states.begin(), states.end(),
                                    [state](const auto& entry) { return std::string(entry.name) == state; });
    REQUIRE(found != states.end());
    found->apply(*fixture);
    return fixture;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            juce::ModifierKeys modifiers = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                            int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             modifiers,
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             down,
             now,
             clicks,
             false };
}

// Maps a point of the target to the canvas and back through the canvas transform, as a pointer on the scaled canvas does.
juce::Point<float> throughCanvas(WorkspaceFixture& fixture, juce::Component& target, juce::Point<float> point)
{
    auto& canvas = fixture.shell().canvas();
    REQUIRE_MESSAGE(canvas.isParentOf(&target), target.getComponentID().toStdString() << " is not on the canvas");
    return target.getLocalPoint(&canvas, canvas.getLocalPoint(&target, point));
}

// The test puts no window on the desktop, so juce::Component::isShowing is always false. A component shows when it and
// each parent under the fixture are visible.
bool shown(const juce::Component& component)
{
    for (auto* item = &component; item->getParentComponent() != nullptr; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

juce::Component& control(WorkspaceFixture& fixture, const juce::String& id)
{
    auto* found = fixture.workspace().findControl(id);
    REQUIRE_MESSAGE(found != nullptr, id.toStdString());
    return *found;
}

void click(WorkspaceFixture& fixture, const juce::String& id)
{
    auto& target = control(fixture, id);
    REQUIRE_MESSAGE(shown(target), id.toStdString() << " is not visible");
    const auto point = throughCanvas(fixture, target, target.getLocalBounds().getCentre().toFloat());
    target.mouseDown(mouseEvent(target, point, point));
    target.mouseUp(mouseEvent(target, point, point));
}

// The bounds of a component in canvas px, read through the canvas transform.
juce::Rectangle<int> canvasBounds(WorkspaceFixture& fixture, juce::Component& component)
{
    auto& canvas = fixture.shell().canvas();
    const auto scale = static_cast<float>(fixture.shell().canvasScale());
    const auto area = canvas.getParentComponent()->getLocalArea(&component, component.getLocalBounds().toFloat());
    return (area / scale).getSmallestIntegerContainer();
}

bool isActive(juce::Component& component)
{
    return static_cast<bool>(component.getProperties()["solstice.active"]);
}

bool isSelected(juce::Component& component)
{
    auto* button = dynamic_cast<juce::Button*>(&component);
    REQUIRE(button != nullptr);
    return button->getToggleState();
}

double modelValue(juce::Component& component)
{
    if (auto* knob = dynamic_cast<ui::Knob*>(&component))
        return knob->model().value;
    if (auto* fader = dynamic_cast<ui::VerticalSlider*>(&component))
        return fader->model().value;
    FAIL("not a value control");
    return 0.0;
}

// The dial and the fader of a live macro share one ID. The visible one shows the value.
juce::Component& visibleMacro(WorkspaceFixture& fixture, int macro)
{
    juce::Component* result = nullptr;
    std::function<void(juce::Component&)> search = [&](juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            if (child->getComponentID() == ui::liveMacroId(macro) && child->isVisible())
                result = child;
            search(*child);
        }
    };
    search(fixture.workspace());
    REQUIRE(result != nullptr);
    return *result;
}

// A desktop peer without a native window. A native hit test depends on the other windows on the screen.
// This peer contains each point in its bounds. A pointer event then goes through JUCE to the mouse listeners.
class TestPeer final : public juce::ComponentPeer
{
public:
    TestPeer(juce::Component& component, int styleFlags) : juce::ComponentPeer(component, styleFlags) {}

    void* getNativeHandle() const override { return nullptr; }
    void setVisible(bool) override {}
    void setTitle(const juce::String&) override {}
    void setBounds(const juce::Rectangle<int>& bounds, bool) override { bounds_ = bounds; }
    juce::Rectangle<int> getBounds() const override { return bounds_; }
    juce::Point<float> localToGlobal(juce::Point<float> point) override { return point + bounds_.getPosition().toFloat(); }
    juce::Point<float> globalToLocal(juce::Point<float> point) override { return point - bounds_.getPosition().toFloat(); }
    void setMinimised(bool) override {}
    bool isMinimised() const override { return false; }
    bool isShowing() const override { return true; }
    void setFullScreen(bool) override {}
    bool isFullScreen() const override { return false; }
    void setIcon(const juce::Image&) override {}
    bool contains(juce::Point<int> point, bool) const override { return bounds_.withZeroOrigin().contains(point); }
    OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }
    juce::BorderSize<int> getFrameSize() const override { return {}; }
    bool setAlwaysOnTop(bool) override { return false; }
    void toFront(bool) override {}
    void toBehind(juce::ComponentPeer*) override {}
    bool isFocused() const override { return false; }
    void grabFocus() override {}
    void repaint(const juce::Rectangle<int>&) override {}
    void performAnyPendingRepaintsNow() override {}
    void setAlpha(float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return {}; }

private:
    void textInputRequired(juce::Point<int>, juce::TextInputTarget&) override {}

    juce::Rectangle<int> bounds_;
};

// Holds the fixture on a TestPeer and sends left-button events to points of the fixture.
class PointerHost final : public juce::Component
{
public:
    explicit PointerHost(WorkspaceFixture& fixture) : fixture_(fixture)
    {
        setBounds(fixture.getLocalBounds());
        addAndMakeVisible(fixture);
        setVisible(true);
        addToDesktop(0);
    }

    ~PointerHost() override
    {
        removeFromDesktop();
        removeChildComponent(&fixture_);
    }

    juce::ComponentPeer* createNewPeer(int styleFlags, void*) override { return new TestPeer(*this, styleFlags); }

    void send(juce::Component& target, juce::Point<float> point, bool down)
    {
        REQUIRE(getPeer() != nullptr);
        // A second press 1 s after the first one is not a double-click.
        time_ += 1000;
        getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, getLocalPoint(&target, point),
                                    down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
                                    juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                    time_);
    }

private:
    WorkspaceFixture& fixture_;
    juce::int64 time_ { juce::Time::currentTimeMillis() };
};
} // namespace

TEST_CASE("CP04 an envelope tab shows that envelope in the same rectangles and keeps the rest of the workspace")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        const auto decay = canvasBounds(*fixture, control(*fixture, "Amp Envelope Decay"));
        const auto lfos = canvasBounds(*fixture, fixture->workspace().panel(ui::WorkspacePanel::Lfos));

        click(*fixture, "workspace.envelope.1");
        CHECK(fixture->state().envelope == 1);
        CHECK(isSelected(control(*fixture, "workspace.envelope.1")));
        CHECK_FALSE(isSelected(control(*fixture, "workspace.envelope.0")));
        CHECK(shown(control(*fixture, "Envelope 2 Decay")));
        CHECK_FALSE(shown(control(*fixture, "Amp Envelope Decay")));
        CHECK(canvasBounds(*fixture, control(*fixture, "Envelope 2 Decay")) == decay);
        CHECK(canvasBounds(*fixture, fixture->workspace().panel(ui::WorkspacePanel::Lfos)) == lfos);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP05 an LFO tab shows that LFO and a Multi-mod tab shows its own controls and graph in the same group")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        const auto fade = canvasBounds(*fixture, control(*fixture, "LFO 1 Fade"));
        const auto envelopes = canvasBounds(*fixture, fixture->workspace().panel(ui::WorkspacePanel::Envelopes));

        click(*fixture, "workspace.lfo.1");
        CHECK(fixture->state().lfo == 1);
        CHECK(shown(control(*fixture, "LFO 2 Fade")));
        CHECK(canvasBounds(*fixture, control(*fixture, "LFO 2 Fade")) == fade);

        click(*fixture, "workspace.lfo.5");
        CHECK(fixture->state().lfo == 5);
        CHECK(shown(control(*fixture, "Multi-mod 1 Mode")));
        CHECK(shown(control(*fixture, "workspace.multimod.graph.0")));
        CHECK_FALSE(shown(control(*fixture, "LFO 2 Fade")));
        CHECK(canvasBounds(*fixture, control(*fixture, "workspace.multimod.graph.0")).getRight() <= 1457);
        CHECK(canvasBounds(*fixture, fixture->workspace().panel(ui::WorkspacePanel::Envelopes)) == envelopes);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP06 the active source tab is marked and highlights its known destination without a value change")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto* level = fixture->destination("Source 1 Level");
        auto* pan = fixture->destination("Source 1 Pan");
        REQUIRE(level != nullptr);
        REQUIRE(pan != nullptr);

        // The fixture connects LFO 2 to Source 1 Level.
        click(*fixture, "workspace.lfo.1");
        REQUIRE(fixture->state().activeSource.has_value());
        CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Lfo, 1 });
        CHECK(isActive(control(*fixture, "workspace.lfo.1")));
        CHECK_FALSE(isActive(control(*fixture, "workspace.lfo.0")));
        CHECK(level->isHighlighted());
        CHECK_FALSE(pan->isHighlighted());
        CHECK(level->ring() == doctest::Approx(40.0));

        // An expression dot keeps the active source.
        click(*fixture, "workspace.expression.dot.2");
        CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Lfo, 1 });

        // A second click on the active tab clears the source and keeps the tab.
        click(*fixture, "workspace.lfo.1");
        CHECK_FALSE(fixture->state().activeSource.has_value());
        CHECK(fixture->state().lfo == 1);
        CHECK_FALSE(isActive(control(*fixture, "workspace.lfo.1")));
        CHECK_FALSE(level->isHighlighted());
        CHECK(fixture->presetWrites() == 0);
        CHECK(fixture->edits().empty());
    }
}

TEST_CASE("CP08 an expanded view replaces its rows, collapse restores the tabs, and the footer stays in place")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& workspace = fixture->workspace();
        const auto info = canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Info));
        const auto keytracking = canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Keytracking));
        const auto footerInPlace = [&]
        {
            CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Info)) == info);
            CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Keytracking)) == keytracking);
            CHECK(shown(workspace.piano()));
        };
        click(*fixture, "workspace.envelope.1");

        click(*fixture, "workspace.envelopes.expand");
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::Envelopes);
        CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Envelopes)) == juce::Rectangle<int>(4, 695, 1453, 192));
        for (const auto* id : { "Amp Envelope Attack", "Envelope 3 Attack", "Envelope 5 Attack" })
            CHECK(shown(control(*fixture, id)));
        CHECK_FALSE(workspace.panel(ui::WorkspacePanel::Lfos).isVisible());
        CHECK(shown(workspace.panel(ui::WorkspacePanel::Macros)));
        footerInPlace();
        click(*fixture, "workspace.envelopes.collapse");
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::None);
        CHECK(isSelected(control(*fixture, "workspace.envelope.1")));
        CHECK(shown(control(*fixture, "Envelope 2 Attack")));
        CHECK_FALSE(shown(control(*fixture, "Envelope 3 Attack")));

        click(*fixture, "workspace.lfos.expand");
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::Lfos);
        for (const auto* id : { "LFO 1 Fade", "LFO 5 Fade" })
            CHECK(shown(control(*fixture, id)));
        // The expanded LFOs show their controls without the waveforms.
        CHECK(workspace.findControl("workspace.lfo.waveform.0") == nullptr);
        footerInPlace();
        click(*fixture, "workspace.lfos.collapse");

        click(*fixture, "workspace.expression.expand");
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::Expression);
        CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::ModulationBody))
              == juce::Rectangle<int>(4, 508, 1449, 379));
        CHECK_FALSE(workspace.panel(ui::WorkspacePanel::Macros).isVisible());
        CHECK_FALSE(workspace.panel(ui::WorkspacePanel::Envelopes).isVisible());
        footerInPlace();
        click(*fixture, "workspace.expression.collapse");
        CHECK(shown(workspace.panel(ui::WorkspacePanel::Macros)));
        CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::ModulationBody))
              == juce::Rectangle<int>(357, 508, 745, 183));
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP12 the X/Y pad, the macro dials, and the faders show the same live values and edit no preset byte")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& pad = fixture->workspace().macroPad();

        // A click in the pad moves the handle to the point. Macro X and Macro Y follow it.
        const auto area = pad.padBounds();
        const auto local = juce::Point<float>(area.getX() + area.getWidth() * 0.25f, area.getY() + area.getHeight() * 0.25f);
        const auto point = throughCanvas(*fixture, pad, local);
        pad.mouseDown(mouseEvent(pad, point, point));
        pad.mouseUp(mouseEvent(pad, point, point));
        REQUIRE_FALSE(fixture->macroActions().empty());
        CHECK(modelValue(visibleMacro(*fixture, 3)) == doctest::Approx(pad.model().x));
        CHECK(modelValue(visibleMacro(*fixture, 4)) == doctest::Approx(pad.model().y));
        CHECK(pad.model().x == doctest::Approx(0.25).epsilon(0.1));
        CHECK(pad.model().y == doctest::Approx(0.75).epsilon(0.1));

        // The fader layout keeps the same values. A fader step moves the pad axis.
        click(*fixture, "workspace.macros.layout");
        CHECK(fixture->workspace().view().macros == ui::MacroLayout::Faders);
        auto& faderX = visibleMacro(*fixture, 3);
        REQUIRE(dynamic_cast<ui::VerticalSlider*>(&faderX) != nullptr);
        CHECK(modelValue(faderX) == doctest::Approx(pad.model().x));
        const auto before = pad.model().x;
        faderX.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
        CHECK(pad.model().x > before);
        CHECK(modelValue(faderX) == doctest::Approx(pad.model().x));
        CHECK(fixture->macroActions().back().macro == 3);

        // The layout and the live values stay when the user changes the page.
        fixture->send(ui::SelectPage { ui::EditorTab::Routing });
        CHECK(fixture->workspace().view().macros == ui::MacroLayout::Faders);
        CHECK(modelValue(visibleMacro(*fixture, 3)) == doctest::Approx(pad.model().x));
        CHECK(fixture->presetWrites() == 0);
        CHECK(fixture->edits().empty());
    }
}

TEST_CASE("A macro fader uses the Equator2 fader gestures at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale, "macros-faders");
        auto* fader = dynamic_cast<ui::VerticalSlider*>(&visibleMacro(*fixture, 0));
        REQUIRE(fader != nullptr);
        auto* slider = dynamic_cast<juce::Slider*>(fader->getChildComponent(0));
        REQUIRE(slider != nullptr);
        REQUIRE(modelValue(*fader) == doctest::Approx(0.0));
        const auto track = slider->getLocalBounds().toFloat();

        // The fader coordinates are canvas px at each scale. A drag up of a quarter of the travel adds a quarter of
        // the range, from the top or the bottom of the track.
        const auto quarter = static_cast<float>(ui::tokens::size::faderDragTravel) / 4.0f;
        for (const auto start : { track.getRelativePoint(0.5f, 0.95f), track.getRelativePoint(0.5f, 0.05f) })
        {
            const auto before = modelValue(*fader);
            const auto end = start.translated(0.0f, -quarter);
            slider->mouseDown(mouseEvent(*slider, start, start));
            slider->mouseDrag(mouseEvent(*slider, end, start));
            slider->mouseUp(mouseEvent(*slider, end, start));
            CHECK(modelValue(*fader) == doctest::Approx(before + 0.25).epsilon(0.01));
        }

        // A click, a double-click, and an Alt+click keep the value.
        const auto value = modelValue(*fader);
        const auto bottom = track.getRelativePoint(0.5f, 0.95f);
        for (const auto modifiers : { left, left.withFlags(juce::ModifierKeys::altModifier) })
        {
            slider->mouseDown(mouseEvent(*slider, bottom, bottom, modifiers));
            slider->mouseUp(mouseEvent(*slider, bottom, bottom, modifiers));
            CHECK(modelValue(*fader) == doctest::Approx(value));
        }
        fader->mouseDoubleClick(mouseEvent(*fader, bottom, bottom, left, 2));
        CHECK(modelValue(*fader) == doctest::Approx(value));

        // One wheel notch moves 3.5% of the range, with or without Ctrl.
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = 0.1f;
        fader->mouseWheelMove(mouseEvent(*fader, bottom, bottom, {}), wheel);
        CHECK(modelValue(*fader) == doctest::Approx(value + 0.035));
        wheel.deltaY = -0.1f;
        fader->mouseWheelMove(mouseEvent(*fader, bottom, bottom, juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)), wheel);
        CHECK(modelValue(*fader) == doctest::Approx(value));

        // The dial of the same macro shows the fader value. The fader edits no preset byte.
        click(*fixture, "workspace.macros.layout");
        CHECK(modelValue(visibleMacro(*fixture, 0)) == doctest::Approx(value));
        CHECK(fixture->macroActions().back().macro == 0);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("A macro drag that ends while live macros are unavailable gives the next drag a new gesture ID")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    PointerHost host(*fixture);
    auto& dial = visibleMacro(*fixture, 0);
    REQUIRE(dynamic_cast<ui::Knob*>(&dial) != nullptr);
    auto* slider = dynamic_cast<juce::Slider*>(dial.getChildComponent(0));
    REQUIRE(slider != nullptr);
    const auto start = slider->getLocalBounds().getCentre().toFloat();
    const auto end = start.translated(0.0f, modelValue(dial) < 0.5 ? -22.0f : 22.0f);
    const auto lastPreview = [&fixture]
    {
        const auto& actions = fixture->macroActions();
        REQUIRE_FALSE(actions.empty());
        CHECK(actions.back().macro == 0);
        CHECK(actions.back().gesture == ui::ControlGesture::Preview);
        CHECK(actions.back().gestureId != 0);
        return actions.back().gestureId;
    };

    host.send(*slider, start, true);
    host.send(*slider, end, true);
    const auto first = lastPreview();

    // The host goes away before the release. The release sends no event with the old ID.
    auto live = fixture->workspace().model().liveMacros;
    live.available = false;
    fixture->workspace().setLiveMacros(live);
    const auto sent = fixture->macroActions().size();
    host.send(*slider, end, false);
    CHECK(fixture->macroActions().size() == sent);

    // After the host comes back, the next drag is a new gesture.
    live.available = true;
    fixture->workspace().setLiveMacros(live);
    host.send(*slider, start, true);
    host.send(*slider, end, true);
    const auto second = lastPreview();
    CHECK(second != first);
    host.send(*slider, end, false);
    CHECK(fixture->macroActions().back().gesture == ui::ControlGesture::Commit);
    CHECK(fixture->macroActions().back().gestureId == second);
}

TEST_CASE("CP13 the Keytracking curve and the piano share one note axis and keep their own actions")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& workspace = fixture->workspace();
        auto* curve = dynamic_cast<ui::CurveGraph*>(&control(*fixture, "workspace.keytracking.graph"));
        REQUIRE(curve != nullptr);
        auto& piano = workspace.piano();
        auto& canvas = fixture->shell().canvas();
        const auto keyCentre = [&](int note)
        { return canvas.getLocalPoint(&piano, piano.keyBounds(note).getCentre()).x; };
        const auto plot = curve->plotBounds();
        const auto onCanvas = [&](juce::Point<float> point) { return canvas.getLocalPoint(curve, point).x; };

        // C-2 and C8 are at the ends of the curve plot. Each curve point is over the key of its note.
        const auto tolerance = 1.0f;
        CHECK(std::abs(onCanvas(plot.getTopLeft()) - keyCentre(ui::pianoLowestNote)) <= tolerance);
        CHECK(std::abs(onCanvas(plot.getTopRight()) - keyCentre(ui::pianoHighestNote)) <= tolerance);
        const auto points = workspace.model().structure.keytracking.front().points;
        REQUIRE(points.size() == curve->model().nodes.size());
        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const auto note = juce::roundToInt(points[index].x * ui::pianoHighestNote);
            const auto key = canvas.getLocalArea(&piano, piano.keyBounds(note));
            CAPTURE(note);
            CHECK(std::abs(onCanvas(curve->toLocal(curve->model().nodes[index].position)) - key.getCentreX())
                  <= key.getWidth() * 0.5f + tolerance);
        }

        // A piano key plays a note and edits no curve.
        piano.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        REQUIRE(fixture->notes().size() == 1);
        CHECK(fixture->notes().front().phase == ui::PianoGesturePhase::Start);
        CHECK(fixture->edits().empty());
        workspace.releaseNotes();

        // With structure edits available, a curve point move is a preset edit in note space.
        auto model = workspace.model();
        model.structure.structureEditable = true;
        workspace.setModel(model);
        curve->selectNode(1);
        const auto start = points[1];
        curve->moveSelected(0.0, -0.1);
        REQUIRE(fixture->edits().size() == 1);
        const auto* node = std::get_if<ui::NodeEvent>(&fixture->edits().front());
        REQUIRE(node != nullptr);
        CHECK(node->id == workspace.model().structure.keytracking.front().id);
        CHECK(node->position.x == doctest::Approx(start.x).epsilon(0.001));
        CHECK(node->position.y < start.y);
        CHECK(fixture->notes().size() == 2);
    }
}

TEST_CASE("CP15 a page change keeps the workspace selections, choices, and place")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        click(*fixture, "workspace.envelope.2");
        click(*fixture, "workspace.lfo.6");
        fixture->send(ui::SelectCurve { 3 });
        click(*fixture, "workspace.random");
        click(*fixture, "workspace.modulation.matrix");
        click(*fixture, "workspace.macros.layout");
        const auto state = fixture->state();
        const auto view = fixture->workspace().view();
        const auto bounds = canvasBounds(*fixture, fixture->workspace());

        for (const auto tab : { ui::EditorTab::Effects, ui::EditorTab::Routing, ui::EditorTab::Synth })
        {
            CAPTURE(static_cast<int>(tab));
            fixture->send(ui::SelectPage { tab });
            CHECK(fixture->shell().workspace() == &fixture->workspace());
            CHECK(fixture->state().envelope == state.envelope);
            CHECK(fixture->state().lfo == state.lfo);
            CHECK(fixture->state().curve == state.curve);
            CHECK(fixture->state().math == state.math);
            CHECK(fixture->state().activeSource == state.activeSource);
            CHECK(fixture->workspace().view() == view);
            CHECK(canvasBounds(*fixture, fixture->workspace()) == bounds);
            CHECK(shown(control(*fixture, "Multi-mod 2 Mode")));
            CHECK(shown(control(*fixture, "Envelope 3 Attack")));
        }
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP09 the Info panel shows the voice and slide modes of the preset at its measured place")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& workspace = fixture->workspace();
        const auto& info = ui::tokens::canvas::info;
        CHECK(canvasBounds(*fixture, workspace.panel(ui::WorkspacePanel::Info))
              == juce::Rectangle<int>(info.x, info.y, info.width, info.height));
        CHECK(workspace.voiceModeText() == "Poly");
        CHECK(workspace.slideModeText() == "Relative");
    }

    auto fixture = makeFixture();
    auto& workspace = fixture->workspace();
    auto model = workspace.model();
    model.values["Voice Mode"] = ui::FieldValue(2.0);
    model.values["Slide Absolute To Relative Mode Enabled"] = ui::FieldValue(0.0);
    workspace.setModel(model);
    CHECK(workspace.voiceModeText() == "Mono Legato");
    CHECK(workspace.slideModeText() == "Absolute");

    // A preset without the field shows no substitute value.
    ui::FieldValue missing;
    missing.present = false;
    model.values["Voice Mode"] = missing;
    workspace.setModel(model);
    CHECK(workspace.voiceModeText().isEmpty());
    CHECK(shown(workspace.panel(ui::WorkspacePanel::Info)));
}

TEST_CASE("Opening the browser releases the notes that the workspace piano holds")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& piano = fixture->workspace().piano();
    piano.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    REQUIRE(fixture->notes().size() == 1);
    REQUIRE(piano.gestureCount() == 1);

    fixture->showBrowser();
    CHECK(fixture->shell().workspace() == nullptr);
    REQUIRE(fixture->notes().size() == 2);
    CHECK(fixture->notes().back().phase == ui::PianoGesturePhase::End);
    CHECK(fixture->notes().back().note == fixture->notes().front().note);
    CHECK(piano.gestureCount() == 0);
}

namespace
{
// One control of the contract: its group key, its occurrence, its label, and its type.
struct Entry
{
    std::string page;
    std::string region;
    std::string side;
    std::string occurrence;
    std::string label;
    std::string type;
    int row { 0 };
};

using Groups = std::map<std::tuple<std::string, std::string, std::string>, std::vector<Entry>>;

std::string text(const juce::String& value)
{
    return value.toStdString();
}

std::string labelOf(const juce::Component& component)
{
    if (auto* knob = dynamic_cast<const ui::Knob*>(&component))
        return text(knob->model().label);
    if (auto* fader = dynamic_cast<const ui::VerticalSlider*>(&component))
        return text(fader->model().label);
    if (auto* box = dynamic_cast<const ui::ComboBox*>(&component))
        return text(box->model().label);
    if (auto* stepper = dynamic_cast<const ui::Stepper*>(&component))
        return text(stepper->model().label);
    if (auto* toggle = dynamic_cast<const ui::Toggle*>(&component))
        return text(toggle->model().label);
    if (auto* slider = dynamic_cast<const ui::HorizontalSlider*>(&component))
        return text(slider->model().label);
    if (auto* pad = dynamic_cast<const ui::XyPad*>(&component))
        return text(pad->model().label);
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&component))
        return text(icon->model().label);
    if (auto* piano = dynamic_cast<const ui::PianoKeyboard*>(&component))
        return text(piano->model().label);
    if (auto* line = dynamic_cast<const ui::TextLine*>(&component))
        return text(line->getText());
    if (auto* button = dynamic_cast<const juce::Button*>(&component))
        return text(button->getButtonText());
    return text(component.getTitle());
}

// The contract type of a control, from its class or from the property of a class that has more than one use.
std::string typeOf(const juce::Component& component)
{
    const auto property = component.getProperties()["solstice.control"].toString();
    if (property.isNotEmpty())
        return text(property);
    if (dynamic_cast<const ui::Knob*>(&component) != nullptr)
        return "Knob";
    if (dynamic_cast<const ui::VerticalSlider*>(&component) != nullptr)
        return "Vertical fader";
    if (dynamic_cast<const ui::XyPad*>(&component) != nullptr)
        return "X/Y pad";
    if (dynamic_cast<const ui::IconButton*>(&component) != nullptr)
        return "Icon button";
    if (dynamic_cast<const ui::ActionButton*>(&component) != nullptr)
        return "Button";
    if (dynamic_cast<const ui::ComboBox*>(&component) != nullptr || dynamic_cast<const ui::Stepper*>(&component) != nullptr)
        return "Selector";
    if (dynamic_cast<const ui::Toggle*>(&component) != nullptr)
        return "Toggle";
    if (dynamic_cast<const ui::HorizontalSlider*>(&component) != nullptr)
        return "Bipolar slider";
    if (dynamic_cast<const ui::TextLine*>(&component) != nullptr)
        return "Read-only text";
    if (dynamic_cast<const ui::PianoKeyboard*>(&component) != nullptr)
        return "Piano";
    return {};
}

// Reads the visible controls in tree order. Each region box names the region of the controls under it.
void collect(const juce::Component& component, Entry region, std::vector<Entry>& result)
{
    if (!component.isVisible())
        return;

    const auto& properties = component.getProperties();
    if (properties.contains("solstice.region"))
    {
        region.page = text(properties["solstice.page"].toString());
        region.region = text(properties["solstice.region"].toString());
        region.side = text(properties["solstice.side"].toString());
        region.occurrence = text(properties["solstice.occurrence"].toString());
    }

    // A segmented choice shows one segment button for each choice.
    if (auto* segments = dynamic_cast<const ui::SegmentedSelector*>(&component))
    {
        const auto* spec = ui::findControl(segments->model().id.toStdString());
        REQUIRE(spec != nullptr);
        for (const auto& choice : spec->choices)
        {
            auto entry = region;
            entry.label = choice.label == "Unipolar" ? "UNI" : choice.label == "Bipolar" ? "BI" : std::string(choice.label);
            entry.type = "Segment button";
            result.push_back(entry);
        }
        return;
    }

    const auto type = typeOf(component);
    if (!type.empty() && !region.region.empty())
    {
        auto entry = region;
        entry.label = labelOf(component);
        entry.type = type;
        result.push_back(entry);
        // A graph with named handles lists each shown handle after the graph.
        if (auto* graph = dynamic_cast<const ui::CurveGraph*>(&component); graph != nullptr && properties["solstice.handles"])
            for (const auto& node : graph->model().nodes)
                if (!node.hidden)
                    result.push_back({ region.page, region.region, region.side, region.occurrence, text(node.label), "Graph handle" });
        return;
    }

    for (auto* child : component.getChildren())
        collect(*child, region, result);
}

Groups group(const std::vector<Entry>& entries)
{
    Groups result;
    for (const auto& entry : entries)
        result[{ entry.page, entry.region, entry.side }].push_back(entry);
    return result;
}

/**
 * The states of one contract fixture. The excluded rows name a state and a
 * region, for example the Normal envelope tabs that an expanded envelope row
 * replaces.
 */
struct ContractCase
{
    const char* fixture;
    std::set<std::string> states;
    std::set<std::pair<std::string, std::string>> excluded {};
    bool envelopesExpanded { false };
    bool lfosExpanded { false };
    bool notes { false };
};

int occurrenceNumber(const std::string& occurrence)
{
    return occurrence.empty() || !std::isdigit(static_cast<unsigned char>(occurrence.front())) ? 0 : std::stoi(occurrence);
}

std::vector<Entry> expected(const ContractCase& fixture, int connections)
{
    std::vector<Entry> result;
    for (const auto& control : contract::controls)
    {
        const std::string page(control.page);
        const std::string state(control.state);
        const std::string region(control.region);
        if (page != "Lower workspace" && !(fixture.notes && page == "Note configuration"))
            continue;
        if (state != "All" && fixture.states.count(state) == 0)
            continue;
        if (state == "Control help" || fixture.excluded.count({ state, region }) != 0)
            continue;

        // The contract names the side and the occurrences of an instance group by its state.
        std::string side(control.side);
        if (side == "Envelope side")
            side = fixture.envelopesExpanded ? "Full" : "Left";
        else if (side == "LFO side")
            side = fixture.lfosExpanded ? "Full" : "Right";
        std::vector<std::string> occurrences { std::string(control.occurrence) };
        const auto expandedInstances = (occurrences.front() == "Envelope instances" && fixture.envelopesExpanded)
                                    || (occurrences.front() == "LFO instances" && fixture.lfosExpanded);
        if (occurrences.front() == "Envelope instances" || occurrences.front() == "LFO instances")
            occurrences = { text(juce::String::fromUTF8("\xe2\x80\x94")) };
        if (expandedInstances)
            occurrences = { "1", "2", "3", "4", "5" };
        if (occurrences.front() == "Each connection")
        {
            occurrences.clear();
            for (int index = 1; index <= connections; ++index)
                occurrences.push_back(std::to_string(index));
        }
        for (const auto& occurrence : occurrences)
            result.push_back({ page, region, side, occurrence, std::string(control.label), std::string(control.type), control.row });
    }

    // In a group, the test reads all controls of one occurrence before it moves to the next occurrence.
    std::stable_sort(result.begin(), result.end(), [](const Entry& left, const Entry& right)
    {
        return std::make_tuple(left.page, left.region, left.side, occurrenceNumber(left.occurrence), left.row)
             < std::make_tuple(right.page, right.region, right.side, occurrenceNumber(right.occurrence), right.row);
    });
    return result;
}

std::string describe(const std::vector<Entry>& entries)
{
    std::string result;
    for (const auto& entry : entries)
        result += "\n  " + entry.occurrence + " " + entry.label + " (" + entry.type + ")";
    return result;
}

const std::vector<ContractCase>& contractCases()
{
    static const std::set<std::string> normal { "Normal", "Dials", "Expression", "Normal expression", "MPE", "Math",
                                                "Normal envelope", "Normal LFO", "Mode readout" };
    const auto replace = [](std::set<std::string> states, const std::string& from, const std::string& to)
    {
        states.erase(from);
        if (!to.empty())
            states.insert(to);
        return states;
    };
    static const std::set<std::pair<std::string, std::string>> secondRowTabs { { "Normal", "Envelopes/Tabs" },
                                                                                { "Normal", "LFO and Multi-mod/Tabs" } };
    // An expanded envelope or LFO row keeps the first row and replaces the second row.
    const auto firstRow = replace(replace(normal, "Normal envelope", {}), "Normal LFO", {});
    static const std::vector<ContractCase> cases {
        { "workspace", normal },
        { "page-mod-matrix", { "Normal", "Dials", "Matrix", "Math", "Normal envelope", "Normal LFO", "Mode readout" } },
        { "macros-faders", replace(normal, "Dials", "Faders") },
        { "mod-panels-standard", replace(normal, "MPE", "Standard") },
        { "mod-note-settings", normal, {}, false, false, true },
        { "mod-panels-expanded", { "Expanded expression", "Expression", "MPE", "Mode readout" } },
        { "mod-random", replace(normal, "Math", "Random") },
        { "envelope-expanded", replace(firstRow, {}, "Expanded envelopes"), secondRowTabs, true },
        { "lfo-expanded", replace(firstRow, {}, "Expanded LFO"), secondRowTabs, false, true },
        { "multi-mod", replace(normal, "Normal LFO", "Normal Multi-mod") },
    };
    return cases;
}
} // namespace

TEST_CASE("The live lower workspace matches the layout contract in each workspace state")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto cases = contractCases();
    // An expanded Multi-mod uses the expanded LFO tabs and the Multi-mod controls.
    auto expandedMultiMod = cases[8];
    expandedMultiMod.fixture = "multi-mod";
    expandedMultiMod.states.erase("Expanded LFO");
    expandedMultiMod.states.insert("Expanded Multi-mod");
    cases.push_back(expandedMultiMod);

    for (std::size_t index = 0; index < cases.size(); ++index)
    {
        const auto& contractCase = cases[index];
        CAPTURE(contractCase.fixture);
        CAPTURE(index);
        auto fixture = makeFixture(1.0, contractCase.fixture);
        if (index + 1 == cases.size())
            fixture->send(ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos });

        std::vector<Entry> actual;
        collect(fixture->workspace(), {}, actual);
        const auto connections = static_cast<int>(fixture->workspace().model().structure.modulation.connections.size());
        const auto want = group(expected(contractCase, connections));
        const auto got = group(actual);

        for (const auto& [key, entries] : want)
        {
            CAPTURE(std::get<0>(key));
            CAPTURE(std::get<1>(key));
            CAPTURE(std::get<2>(key));
            const auto found = got.find(key);
            REQUIRE_MESSAGE(found != got.end(), "missing region");
            std::vector<std::tuple<std::string, std::string, std::string>> left;
            std::vector<std::tuple<std::string, std::string, std::string>> right;
            for (const auto& entry : entries)
                left.emplace_back(entry.occurrence, entry.label, entry.type);
            for (const auto& entry : found->second)
                right.emplace_back(entry.occurrence, entry.label, entry.type);
            CHECK_MESSAGE(left == right, "expected:" << describe(entries) << "\nactual:" << describe(found->second));
        }
        for (const auto& [key, entries] : got)
        {
            CAPTURE(std::get<1>(key));
            CHECK_MESSAGE(want.count(key) == 1, "extra region:" << describe(entries));
        }
    }
}

namespace
{
const contract::Rectangle& measured(std::string_view state, std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(contract::rectangles.begin(), contract::rectangles.end(), [&](const auto& rectangle)
    {
        return rectangle.state == state && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix
            && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != contract::rectangles.end(), std::string(state) << " / " << std::string(panelPrefix));
    return *found;
}

void checkBounds(WorkspaceFixture& fixture, std::string_view state, std::string_view panel, std::string_view occurrence,
                 juce::Component& component)
{
    CAPTURE(std::string(state));
    CAPTURE(std::string(panel));
    CAPTURE(std::string(occurrence));
    const auto& expected = measured(state, panel, occurrence);
    auto& canvas = fixture.shell().canvas();
    REQUIRE(canvas.isParentOf(&component));
    const auto actual = canvas.getLocalArea(&component, component.getLocalBounds());
    CHECK(std::abs(actual.getX() - expected.x) <= 2);
    CHECK(std::abs(actual.getY() - expected.y) <= 2);
    CHECK(std::abs(actual.getRight() - (expected.x + expected.width)) <= 2);
    CHECK(std::abs(actual.getBottom() - (expected.y + expected.height)) <= 2);
}
} // namespace

TEST_CASE("The workspace states keep the measured Equator2 rectangles")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& workspace = fixture->workspace();
        checkBounds(*fixture, "MPE with dials", "Macros, header", "1", workspace.panel(ui::WorkspacePanel::Macros));
        checkBounds(*fixture, "Math 1", "Math and Random panel", "2", *control(*fixture, "workspace.math.0").getParentComponent());
        checkBounds(*fixture, "AMP ENV, LFO 1", "Envelope graph", "1", control(*fixture, "workspace.envelope.graph.0"));
        checkBounds(*fixture, "AMP ENV, LFO 1", "Envelope graph", "2", control(*fixture, "workspace.lfo.waveform.0"));
        for (int curve = 0; curve < ui::editorCurveCount; ++curve)
        {
            auto& region = *control(*fixture, "workspace.expression.graph." + juce::String(curve)).getParentComponent();
            checkBounds(*fixture, "MPE with dials", "Strike, Glide", std::to_string(curve + 1), region);
        }
        checkBounds(*fixture, "Note configuration", "Card and close icon", "1",
                    workspace.panel(ui::WorkspacePanel::NoteConfiguration));

        fixture = makeFixture(scale, "macros-faders");
        checkBounds(*fixture, "Faders", "X/Y pad", "1", fixture->workspace().macroPad());

        fixture = makeFixture(scale, "mod-panels-expanded");
        checkBounds(*fixture, "Expanded expression", "Panel over both lower rows", "1",
                    fixture->workspace().panel(ui::WorkspacePanel::ModulationBody));

        fixture = makeFixture(scale, "envelope-expanded");
        checkBounds(*fixture, "Expanded envelopes", "Row over the second lower row", "1",
                    fixture->workspace().panel(ui::WorkspacePanel::Envelopes));
        for (int envelope = 0; envelope < ui::editorEnvelopeCount; ++envelope)
            checkBounds(*fixture, "Expanded envelopes or LFOs", "Five panels", std::to_string(envelope + 1),
                        *control(*fixture, "workspace.envelope.dot." + juce::String(envelope)).getParentComponent());

        fixture = makeFixture(scale, "lfo-expanded");
        checkBounds(*fixture, "Expanded LFOs", "LFOS 1-5", "1", control(*fixture, "workspace.lfos.all"));
        checkBounds(*fixture, "Expanded LFOs", "LFOS 1-5", "2", control(*fixture, "workspace.lfos.multimod.0"));
        checkBounds(*fixture, "Expanded LFOs", "LFOS 1-5", "3", control(*fixture, "workspace.lfos.multimod.1"));
        checkBounds(*fixture, "Expanded LFOs", "LFOS 1-5", "4", control(*fixture, "workspace.lfos.collapse"));
        for (int lfo = 0; lfo < 5; ++lfo)
            checkBounds(*fixture, "Expanded envelopes or LFOs", "Five panels", std::to_string(lfo + 1),
                        *control(*fixture, "workspace.lfo.dot." + juce::String(lfo)).getParentComponent());

        fixture = makeFixture(scale, "multi-mod");
        checkBounds(*fixture, "Multi-mod 1", "Graph area", "1",
                    *control(*fixture, "workspace.multimod.graph.0").getParentComponent());
    }
}
