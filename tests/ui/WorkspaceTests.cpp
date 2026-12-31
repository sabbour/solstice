#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "GeneratedLayoutContract.h"
#include "editor/WorkspaceFixture.h"

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/HelpModel.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/LfoGraph.h"
#include "components/PianoKeyboard.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/TextLine.h"
#include "components/Toggle.h"
#include "components/Tooltip.h"
#include "components/VerticalSlider.h"
#include "components/XyPad.h"
#include "schema/ControlCatalog.h"
#include "shell/HelpView.h"
#include "theme/Tokens.h"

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
} // namespace

TEST_CASE("Note Configuration edits both input modes and keeps their separate ranges")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& workspace = fixture->workspace();
    workspace.setNoteCallback([&](const auto& input)
    {
        auto model = workspace.model();
        model.input = input;
        workspace.setModel(model);
    });
    click(*fixture, "workspace.expression.notes");
    const auto row = [&](int index) -> ui::ComboBox&
    {
        return dynamic_cast<ui::ComboBox&>(control(*fixture, "workspace.notes." + juce::String(index)));
    };
    row(0).keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    row(1).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    row(2).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    row(3).keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE(workspace.model().input.upperZone);
    CHECK(workspace.model().input.memberChannels == 14);
    CHECK(workspace.model().input.notes.memberBend == 36);
    CHECK(workspace.model().input.notes.globalBend == 24);
    click(*fixture, "workspace.notes.standard");
    REQUIRE_FALSE(workspace.model().input.enabled);
    CHECK(row(0).shownText().equalsIgnoreCase("All"));
    CHECK_FALSE(shown(row(2)));
    row(0).keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    row(1).keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(workspace.model().input.notes.standardChannel == 1);
    CHECK(workspace.model().input.notes.standardBend == 3);
    click(*fixture, "workspace.notes.mpe");
    CHECK(row(0).shownText() == "16");
    CHECK(row(2).shownText() == "36");
}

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

TEST_CASE("Each Multi-mod graph shows its stored shape and moves existing nodes in normal and expanded views")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();
    const std::array<std::vector<ui::GraphPoint>, 2> shapes {
        std::vector<ui::GraphPoint> { { 0.0, 0.2 }, { 0.5, 0.9 }, { 1.0, 0.1 } },
        std::vector<ui::GraphPoint> { { 0.0, 1.0 }, { 0.3, 1.0 }, { 0.3, 0.0 }, { 1.0, 0.4 } }
    };
    model.structure.multiModShapes = shapes;
    model.structure.multiModNodes = shapes;
    model.structure.structuralEdits = true;
    fixture->workspace().setModel(model);

    for (const auto expanded : { false, true })
    {
        if (expanded)
            click(*fixture, "workspace.lfos.expand");
        for (int index = 0; index < 2; ++index)
        {
            CAPTURE(expanded);
            CAPTURE(index);
            click(*fixture, expanded ? "workspace.lfos.multimod." + juce::String(index)
                                     : "workspace.lfo." + juce::String(index + 5));
            auto& graph = dynamic_cast<ui::CurveGraph&>(
                control(*fixture, "workspace.multimod.graph." + juce::String(index)));
            const auto& points = shapes[static_cast<std::size_t>(index)];
            for (const auto* action : { "load", "save" })
            {
                auto& button = control(*fixture, "workspace.multimod." + juce::String(action) + "." + juce::String(index));
                CHECK(shown(button));
                CHECK(button.isEnabled());
                CHECK_FALSE(canvasBounds(*fixture, button).intersects(canvasBounds(*fixture, graph)));
            }
            CHECK(shown(graph));
            CHECK(graph.model().trace == points);
            CHECK_FALSE(graph.model().editsNodes);
            CHECK_FALSE(graph.model().bends);
            REQUIRE(graph.model().nodes.size() == 3 + points.size());
            CHECK(graph.model().nodes[4].position == points[1]);

            const auto start = graph.toLocal(points[1]);
            const auto end = graph.toLocal({ 0.75, 0.25 });
            const auto before = fixture->edits().size();
            graph.mouseDown(mouseEvent(graph, start, start));
            graph.mouseDrag(mouseEvent(graph, end, start));
            graph.mouseUp(mouseEvent(graph, end, start));
            REQUIRE(fixture->edits().size() > before);
            const auto* event = std::get_if<ui::NodeEvent>(&fixture->edits().back());
            REQUIRE(event != nullptr);
            CHECK(event->id == "Multi-mod " + juce::String(index + 1));
            CHECK(event->gesture == ui::ControlGesture::Commit);
            CHECK(event->node == 1);
            CHECK(event->position.x == doctest::Approx(index == 0 ? 0.75 : 0.3));
            CHECK(event->position.y == doctest::Approx(0.25));
        }
    }
    auto& graph = dynamic_cast<ui::CurveGraph&>(control(*fixture, "workspace.multimod.graph.1"));
    const auto writes = fixture->presetWrites();
    graph.beginDrag(4);
    graph.dragTo({ 0.2, 0.5 });
    ++model.structure.documentGeneration;
    fixture->workspace().setModel(model);
    graph.endDrag();
    CHECK(fixture->presetWrites() == writes);

    model.structure.structuralEdits = false;
    fixture->workspace().setModel(model);
    CHECK_FALSE(control(*fixture, "workspace.multimod.load.1").isEnabled());
    CHECK(control(*fixture, "workspace.multimod.save.1").isEnabled());
    const auto before = fixture->edits().size();
    graph.beginDrag(4);
    graph.dragTo({ 0.2, 0.5 });
    graph.endDrag();
    CHECK(fixture->edits().size() == before);
}

TEST_CASE("The shipped LowerWorkspace maps each known LFO shape to two deterministic cycles")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();

    const std::array<std::tuple<double, juce::String, ui::LfoShape>, 5> shapes {
        std::tuple<double, juce::String, ui::LfoShape> { 0.0, "Square", ui::LfoShape::Square },
        std::tuple<double, juce::String, ui::LfoShape> { 1.0, "Rising Sawtooth", ui::LfoShape::RampUp },
        std::tuple<double, juce::String, ui::LfoShape> { 2.0, "Falling Sawtooth", ui::LfoShape::RampDown },
        std::tuple<double, juce::String, ui::LfoShape> { 3.0, "Sine", ui::LfoShape::Sine },
        std::tuple<double, juce::String, ui::LfoShape> { 4.0, "Triangle", ui::LfoShape::Triangle },
    };

    for (const auto& [raw, label, shape] : shapes)
    {
        CAPTURE(label);
        model.values["LFO 1 Wave Shape"] = ui::FieldValue(raw);
        fixture->workspace().setModel(model);

        auto* graph = dynamic_cast<ui::CurveGraph*>(
            &control(*fixture, "workspace.lfo.waveform.0"));
        REQUIRE(graph != nullptr);

        ui::LfoModel expected;
        expected.shape = shape;
        const auto curve = ui::lfoCurve(expected);
        CHECK(graph->model().trace == curve.trace);
        CHECK(graph->model().nodes.empty());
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

TEST_CASE("Random, Flip Flop, and Keytracking dots select and clear the active ring source")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    click(*fixture, "workspace.random");
    const std::array<std::pair<const char*, ui::ModulationSourceId>, 5> sources { {
        { "workspace.random.dot.0", { ui::ModulatorKind::Random, 0 } },
        { "workspace.random.dot.1", { ui::ModulatorKind::Random, 1 } },
        { "workspace.random.dot.2", { ui::ModulatorKind::Random, 2 } },
        { "workspace.random.dot.3", { ui::ModulatorKind::Random, 3 } },
        { "workspace.random.dot.4", { ui::ModulatorKind::FlipFlop, 0 } },
    } };
    for (const auto& [id, source] : sources)
    {
        CAPTURE(id);
        click(*fixture, id);
        REQUIRE(fixture->state().activeSource.has_value());
        CHECK(*fixture->state().activeSource == source);
        CHECK(isActive(control(*fixture, id)));
        click(*fixture, id);
        CHECK_FALSE(fixture->state().activeSource.has_value());
        CHECK_FALSE(isActive(control(*fixture, id)));
    }

    click(*fixture, "workspace.keytracking.curve.2");
    click(*fixture, "workspace.keytracking.dot");
    REQUIRE(fixture->state().activeSource.has_value());
    CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 1 });
    click(*fixture, "workspace.keytracking.curve.3");
    REQUIRE(fixture->state().activeSource.has_value());
    CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 2 });
    click(*fixture, "workspace.keytracking.dot");
    CHECK_FALSE(fixture->state().activeSource.has_value());
    CHECK(fixture->presetWrites() == 0);
    CHECK(fixture->edits().empty());
}

TEST_CASE("A sparse Keytracking projection keeps its stored source identity and a missing curve clears it")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();
    model.structure.keytracking = { { "keytracking.3", "Curve 3",
                                      { { 0.0, 0.0 }, { 1.0, 1.0 } }, 2 } };
    fixture->workspace().setModel(model);
    auto view = fixture->workspace().view();
    view.keytrackingCurve = 0;
    fixture->workspace().setView(view);
    click(*fixture, "workspace.keytracking.dot");
    REQUIRE(fixture->state().activeSource.has_value());
    CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 2 });

    model.structure.keytracking.clear();
    fixture->workspace().setModel(std::move(model));
    CHECK_FALSE(fixture->state().activeSource.has_value());
    CHECK_FALSE(control(*fixture, "workspace.keytracking.dot").isEnabled());
    CHECK(fixture->presetWrites() == 0);
}

TEST_CASE("The Keytracking dot of a sparse projection selects the stored curve of the shown square")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();
    const auto line = std::vector<ui::GraphPoint> { { 0.0, 0.0 }, { 1.0, 1.0 } };
    model.structure.keytracking = { { "keytracking.1", "Curve 1", line, 0 }, { "keytracking.3", "Curve 3", line, 2 } };
    fixture->workspace().setModel(model);
    auto& graph = dynamic_cast<ui::CurveGraph&>(control(*fixture, "workspace.keytracking.graph"));
    CHECK_FALSE(control(*fixture, "workspace.keytracking.curve.2").isEnabled());

    // Square 3 shows stored curve 3, and its dot selects Keytracking 3, not the second projected curve.
    click(*fixture, "workspace.keytracking.curve.3");
    CHECK(graph.model().id == "keytracking.3");
    click(*fixture, "workspace.keytracking.dot");
    REQUIRE(fixture->state().activeSource.has_value());
    CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 2 });

    // A view on the absent square 2 shows curve 1, and the active source follows it.
    auto view = fixture->workspace().view();
    view.keytrackingCurve = 1;
    fixture->workspace().setView(view);
    CHECK(graph.model().id == "keytracking.1");
    REQUIRE(fixture->state().activeSource.has_value());
    CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 0 });

    click(*fixture, "workspace.keytracking.dot");
    CHECK_FALSE(fixture->state().activeSource.has_value());
    CHECK(fixture->presetWrites() == 0);
    CHECK(fixture->edits().empty());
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
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    solstice::test::PointerHost host(*fixture);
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

    REQUIRE(host.send(*slider, start, true));
    REQUIRE(host.send(*slider, end, true));
    const auto first = lastPreview();

    // The host goes away before the release. The release sends no event with the old ID.
    auto live = fixture->workspace().model().liveMacros;
    live.available = false;
    fixture->workspace().setLiveMacros(live);
    const auto sent = fixture->macroActions().size();
    REQUIRE(host.send(*slider, end, false));
    CHECK(fixture->macroActions().size() == sent);

    // After the host comes back, the next drag is a new gesture.
    live.available = true;
    fixture->workspace().setLiveMacros(live);
    REQUIRE(host.send(*slider, start, true));
    REQUIRE(host.send(*slider, end, true));
    const auto second = lastPreview();
    CHECK(second != first);
    REQUIRE(host.send(*slider, end, false));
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

TEST_CASE("An Expression square shows its stored instance, and a structural edit moves only the inner points")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& workspace = fixture->workspace();

    // STRIKE stores Curve 1 to Curve 3. Curve 4 has no stored curve.
    auto model = workspace.model();
    model.structure.structuralEdits = true;
    model.structure.modulation.readOnly = false;
    model.structure.modulation.curves.clear();
    for (int instance = 0; instance < 3; ++instance)
        model.structure.modulation.curves.push_back(
            { "expression.STRIKE" + juce::String(instance), ui::MpeDimension::Strike,
              { { 0.0, 0.0 }, { 0.5, 0.2 + 0.1 * instance }, { 1.0, 1.0 } }, instance });
    workspace.setModel(model);

    auto* graph = dynamic_cast<ui::CurveGraph*>(&control(*fixture, "workspace.expression.graph.0"));
    REQUIRE(graph != nullptr);
    CHECK(graph->model().id == "expression.STRIKE0");

    click(*fixture, "workspace.expression.0.curve.3");
    CHECK(workspace.view().expressionCurve[0] == 2);
    CHECK(isSelected(control(*fixture, "workspace.expression.0.curve.3")));
    CHECK(graph->model().id == "expression.STRIKE2");
    CHECK_FALSE(control(*fixture, "workspace.expression.0.curve.4").isEnabled());
    CHECK(fixture->edits().empty());

    // The two end points keep their place. An inner point moves, and a graph edit sends the ID of the shown curve.
    REQUIRE(graph->model().nodes.size() == 3);
    CHECK(graph->model().editsNodes);
    CHECK_FALSE(graph->nodeAcceptsInput(0));
    CHECK_FALSE(graph->nodeAcceptsInput(2));
    REQUIRE(graph->nodeAcceptsInput(1));
    graph->selectNode(1);
    CHECK(graph->moveSelected(0.0, -0.1));
    REQUIRE(fixture->edits().size() == 1);
    const auto* move = std::get_if<ui::NodeEvent>(&fixture->edits().back());
    REQUIRE(move != nullptr);
    CHECK(move->id == "expression.STRIKE2");
    CHECK(move->node == 1);
    CHECK(move->change == ui::NodeChange::Move);

    graph->selectNode(1);
    CHECK(graph->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    REQUIRE(fixture->edits().size() == 2);
    const auto* remove = std::get_if<ui::NodeEvent>(&fixture->edits().back());
    REQUIRE(remove != nullptr);
    CHECK(remove->id == "expression.STRIKE2");
    CHECK(remove->change == ui::NodeChange::Remove);

    // A double click away from each point adds a point to the shown curve.
    const auto area = graph->getLocalBounds().toFloat();
    const juce::Point<float> empty { area.getX() + area.getWidth() * 0.3F, area.getY() + area.getHeight() * 0.3F };
    graph->mouseDoubleClick(mouseEvent(*graph, empty, empty, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
    REQUIRE(fixture->edits().size() == 3);
    const auto* add = std::get_if<ui::NodeEvent>(&fixture->edits().back());
    REQUIRE(add != nullptr);
    CHECK(add->id == "expression.STRIKE2");
    CHECK(add->node == -1);
    CHECK(add->change == ui::NodeChange::Add);
    CHECK(add->position.x > 0.0);
    CHECK(add->position.x < 0.5);
    CHECK(add->position.y > 0.5);

    // A read-only preset blocks each curve edit.
    model.structure.modulation.readOnly = true;
    workspace.setModel(model);
    CHECK_FALSE(graph->model().editsNodes);
    graph->selectNode(1);
    CHECK_FALSE(graph->nodeAcceptsInput(1));
    graph->moveSelected(0.0, -0.1);
    graph->mouseDoubleClick(mouseEvent(*graph, empty, empty, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
    CHECK(fixture->edits().size() == 3);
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

TEST_CASE("An empty matrix offers Macro 1 and Filter 1 Cutoff and sends their original indices")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0, "page-mod-matrix");
    auto& workspace = fixture->workspace();
    auto model = workspace.model();
    model.structure.structureEditable = true;
    auto& routes = model.structure.modulation;
    routes.readOnly = false;
    routes.connections.clear();
    routes.sources = juce::StringArray { "LFO 1", "Macro 1" };
    routes.destinations = juce::StringArray { "Amp Envelope Level", "Source 1 Pan", "Filter 1 Cutoff" };
    workspace.setModel(model);
    auto& source = dynamic_cast<ui::ComboBox&>(control(*fixture, "route.add.source"));
    auto& destination = dynamic_cast<ui::ComboBox&>(control(*fixture, "route.add.destination"));
    auto& add = dynamic_cast<juce::Button&>(control(*fixture, "route.add"));
    REQUIRE(shown(source));
    CHECK(source.shownText() == "Choose source");
    CHECK(destination.shownText() == "Choose destination");
    destination.showMenu();
    REQUIRE(destination.openMenu() != nullptr);
    destination.openMenu()->choice(0).onClick();
    CHECK(destination.shownText() == "Filter 1 Cutoff");
    CHECK_FALSE(add.isEnabled());
    source.showMenu();
    REQUIRE(source.openMenu() != nullptr);
    source.openMenu()->choice(0).onClick();
    CHECK(source.shownText() == "Macro 1");
    REQUIRE(add.isEnabled());
    CHECK(fixture->edits().empty());
    add.onClick();
    REQUIRE(fixture->edits().size() == 1);
    const auto* event = std::get_if<ui::ControlEvent>(&fixture->edits().front());
    REQUIRE(event != nullptr);
    CHECK(event->id == "route.add.1.2");
    CHECK_FALSE(add.isEnabled());
    ui::ModulationConnectionModel route;
    route.id = "route.0";
    route.source = 1;
    route.destination = 2;
    route.weight = 0.5;
    routes.connections.push_back(route);
    workspace.setModel(model);
    auto& group = control(*fixture, "route.0.group");
    CHECK(group.getTitle() == "Macro 1");
    CHECK(group.getBounds() == group.getParentComponent()->getLocalBounds());
    auto& amount = dynamic_cast<ui::HorizontalSlider&>(control(*fixture, "route.0.weight"));
    REQUIRE(amount.helpModel().has_value());
    CHECK(amount.helpModel()->value == juce::String("+50%"));
}

TEST_CASE("The Random polarity boxes show UNI or BI, select the stored choice, and commit only a change")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0, "mod-random");
    const juce::StringArray labels { "UNI", "BI" };

    auto& flipFlop = dynamic_cast<ui::ComboBox&>(control(*fixture, "workspace.random.flipflop"));
    CHECK(labels.contains(flipFlop.shownText()));
    REQUIRE(flipFlop.selectedIndex() >= 0);
    CHECK(flipFlop.choices()[static_cast<std::size_t>(flipFlop.selectedIndex())].value == flipFlop.model().value);

    const juce::String id = "Randomise 1";
    auto& box = dynamic_cast<ui::ComboBox&>(control(*fixture, id));
    CHECK(labels.contains(box.shownText()));
    const auto stored = box.selectedIndex();
    REQUIRE(stored >= 0);
    CHECK(box.choices()[static_cast<std::size_t>(stored)].value == box.model().value);
    CHECK(box.shownText() == box.choices()[static_cast<std::size_t>(stored)].label);

    box.showMenu();
    REQUIRE(box.openMenu() != nullptr);
    CHECK(box.openMenu()->selectedIndex() == stored);
    box.openMenu()->choice(stored).onClick();
    CHECK(fixture->edits().empty());
    CHECK(fixture->presetWrites() == 0);

    const auto other = 1 - stored;
    box.showMenu();
    REQUIRE(box.openMenu() != nullptr);
    box.openMenu()->choice(other).onClick();
    REQUIRE(fixture->edits().size() == 1);
    const auto* event = std::get_if<ui::ControlEvent>(&fixture->edits().front());
    REQUIRE(event != nullptr);
    CHECK(event->id == id);
    CHECK(event->gesture == ui::ControlGesture::Commit);
    CHECK(event->value == box.choices()[static_cast<std::size_t>(other)].value);
    CHECK(box.selectedIndex() == other);
    CHECK(box.shownText() == box.choices()[static_cast<std::size_t>(other)].label);
    CHECK(labels.contains(box.shownText()));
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
    bool openRoute { false };
};

int occurrenceNumber(const std::string& occurrence)
{
    return occurrence.empty() || !std::isdigit(static_cast<unsigned char>(occurrence.front())) ? 0 : std::stoi(occurrence);
}

std::vector<Entry> expected(
    const ContractCase& fixture, int connections, int groups)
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
        if (occurrences.front() == "Each group")
        {
            occurrences.clear();
            for (int index = 1; index <= groups; ++index)
                occurrences.push_back(std::to_string(index));
        }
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
        { "page-mod-matrix",
          { "Normal", "Dials", "Matrix", "Math", "Normal envelope", "Normal LFO", "Mode readout" },
          { { "Matrix", "Modulation/Transfer function" } } },
        { "page-mod-matrix",
          { "Normal", "Dials", "Matrix", "Math", "Normal envelope", "Normal LFO", "Mode readout" },
          {}, false, false, false, true },
        { "macros-faders", replace(normal, "Dials", "Faders") },
        { "mod-panels-standard", replace(normal, "MPE", "Standard") },
        { "mod-note-settings", normal, {}, false, false, true },
        { "mod-panels-expanded", { "Expanded expression", "Expression", "MPE", "Mode readout" } },
        { "mod-random", replace(normal, "Math", "Random") },
        { "envelope-expanded", replace(firstRow, {}, "Expanded envelopes"), secondRowTabs, true },
        { "lfo-expanded", replace(firstRow, {}, "Expanded LFO"), secondRowTabs, false, true },
        { "multi-mod", replace(normal, "Normal LFO", "Normal Multi-mod") },
        { "multi-mod-expanded", replace(firstRow, {}, "Expanded Multi-mod"), secondRowTabs, false, true },
    };
    return cases;
}
} // namespace

TEST_CASE("The live lower workspace matches the layout contract in each workspace state")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    const auto& cases = contractCases();
    for (std::size_t index = 0; index < cases.size(); ++index)
    {
        const auto& contractCase = cases[index];
        CAPTURE(contractCase.fixture);
        CAPTURE(index);
        auto fixture = makeFixture(1.0, contractCase.fixture);
        if (contractCase.openRoute)
        {
            auto view = fixture->workspace().view();
            view.matrixCurve = 0;
            fixture->workspace().setView(view);
        }

        std::vector<Entry> actual;
        collect(fixture->workspace(), {}, actual);
        const auto& connections =
            fixture->workspace().model().structure.modulation.connections;
        std::set<int> sources;
        for (const auto& connection : connections)
            sources.insert(connection.source);
        const auto want = group(expected(
            contractCase, static_cast<int>(connections.size()),
            static_cast<int>(sources.size())));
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

namespace
{
// The nearest help above a component, in the same order as the shell finds it.
std::optional<ui::HelpModel> workspaceHelpAt(juce::Component& component)
{
    for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item))
            if (auto model = target->helpModel())
                return model;
    return std::nullopt;
}

// The catalog ID of the help of a workspace control. A schema control uses its schema ID.
juce::String expectedHelp(juce::Component& component)
{
    if (dynamic_cast<ui::XyPad*>(&component) != nullptr)
        return "workspace.macros.pad";
    if (dynamic_cast<ui::PianoKeyboard*>(&component) != nullptr)
        return "workspace.keytracking.piano";
    const auto id = component.getComponentID();
    static const std::array<const char*, ui::liveMacroCount> macros { "1", "2", "3", "x", "y" };
    for (int macro = 0; macro < ui::liveMacroCount; ++macro)
        if (id == ui::liveMacroId(macro))
            return juce::String("workspace.macro.") + macros[static_cast<std::size_t>(macro)];
    static const std::array<std::pair<const char*, const char*>, 15> prefixes { {
        { "workspace.expression.load.", "workspace.expression.load" },
        { "workspace.expression.save.", "workspace.expression.save" },
        { "workspace.expression.dot.", "workspace.expression.dot" },
        { "workspace.expression.graph.", "workspace.expression.graph" },
        { "workspace.envelope.dot.", "workspace.envelope.dot" },
        { "workspace.envelope.graph.", "workspace.envelope.graph" },
        { "workspace.lfo.dot.", "workspace.lfo.dot" },
        { "workspace.lfo.waveform.", "workspace.lfo.waveform" },
        { "workspace.multimod.graph.", "workspace.multimod.graph" },
        { "workspace.multimod.load.", "workspace.multimod.load" },
        { "workspace.multimod.save.", "workspace.multimod.save" },
        { "workspace.random.dot.", "workspace.random.dot" },
        { "workspace.keytracking.curve.", "workspace.keytracking.square" },
        { "workspace.lfos.multimod.", "workspace.multimod.tab" },
        { "workspace.math.", "workspace.math.tab" },
    } };
    for (const auto& [prefix, help] : prefixes)
        if (id.startsWith(prefix))
            return help;
    if (id.startsWith("workspace.envelope.") && id.getTrailingIntValue() < ui::editorEnvelopeCount)
        return "workspace.envelope.tab";
    if (id.startsWith("workspace.lfo."))
        return id.getTrailingIntValue() < 5 ? "workspace.lfo.tab" : "workspace.multimod.tab";
    if (id.startsWith("workspace.expression.") && id.contains(".curve."))
        return "workspace.expression.square";
    static const std::array<const char*, 4> notes { "workspace.notes.global-channel", "workspace.notes.channel-count",
                                                    "workspace.notes.note-bend", "workspace.notes.global-bend" };
    for (int row = 0; row < 4; ++row)
        if (id == "workspace.notes." + juce::String(row))
            return notes[static_cast<std::size_t>(row)];
    if (id == "workspace.random.flipflop")
        return "Flip Flop 1";
    if (id.startsWith("workspace.matrix.curve."))
        return "workspace.matrix.curve";
    static const std::array<std::pair<const char*, const char*>, 7> matrix { {
        { ".group", "workspace.matrix.source" },
        { ".source", "workspace.matrix.source" },
        { ".destination", "workspace.matrix.destination" },
        { ".weight", "workspace.matrix.amount" },
        { ".curve", "workspace.matrix.curve" },
        { ".edit", "workspace.matrix.curve" },
        { ".delete", "workspace.matrix.delete" },
    } };
    if (!id.startsWith("workspace."))
        for (const auto& [suffix, help] : matrix)
            if (id.endsWith(suffix))
                return help;
    return id;
}

// The workspace controls that show now: each component with an ID, the pad, the piano, and each action button.
std::vector<juce::Component*> shownControls(WorkspaceFixture& fixture)
{
    std::vector<juce::Component*> result;
    std::function<void(juce::Component&)> search = [&](juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            if (!shown(*child))
                continue;
            const auto isControl = child->getComponentID().isNotEmpty() || dynamic_cast<ui::XyPad*>(child) != nullptr
                                || dynamic_cast<ui::PianoKeyboard*>(child) != nullptr
                                || dynamic_cast<ui::ActionButton*>(child) != nullptr;
            if (isControl)
            {
                result.push_back(child);
                continue;
            }
            search(*child);
        }
    };
    search(fixture.workspace());
    return result;
}

juce::String helpLabel(juce::Component& component)
{
    if (dynamic_cast<ui::ActionButton*>(&component) != nullptr
        && component.getComponentID() == "route.add")
        return "workspace.matrix.add";
    return expectedHelp(component);
}

void checkWorkspaceHelp(juce::Component& component)
{
    const auto expected = helpLabel(component);
    CAPTURE(component.getComponentID().toStdString());
    CAPTURE(expected.toStdString());
    const auto help = workspaceHelpAt(component);
    REQUIRE(help.has_value());
    CHECK(help->id == expected);
    const auto* topic = ui::findHelp(expected.toStdString());
    REQUIRE(topic != nullptr);
    CHECK(help->title == juce::String::fromUTF8(topic->title.data(), static_cast<int>(topic->title.size())));
    CHECK(help->summary.isNotEmpty());
    CHECK(help->detail.isNotEmpty());
    for (const auto& notice : help->notices)
    {
        CHECK(notice.reason.isNotEmpty());
        CHECK(notice.nextAction.isNotEmpty());
    }
    // A workspace control that takes no input says why and what to do.
    if (!component.isEnabled() && expected.startsWith("workspace."))
        CHECK_FALSE(help->notices.empty());

    // A value primitive puts the description on its keyboard focus target, a child of the primitive.
    const auto handler = component.createAccessibilityHandler();
    REQUIRE(handler != nullptr);
    auto description = handler->getDescription();
    std::function<void(juce::Component&)> add = [&](juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            description << "\n" << child->getDescription();
            add(*child);
        }
    };
    add(component);
    CHECK(description.contains(help->summary));
    for (const auto& notice : help->notices)
        CHECK(description.contains(notice.reason));
}
} // namespace

TEST_CASE("C-workspace each visible lower workspace control resolves to its catalog help, and a read sends no action")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto& state : gallery::editor::workspaceStates())
    {
        CAPTURE(state.name);
        auto fixture = makeFixture(1.0, state.name);
        const auto before = fixture->workspace().view();
        const auto panel = fixture->state();
        const auto controls = shownControls(*fixture);
        CHECK(controls.size() > 20);
        for (auto* component : controls)
            checkWorkspaceHelp(*component);

        CHECK(fixture->edits().empty());
        CHECK(fixture->macroActions().empty());
        CHECK(fixture->notes().empty());
        CHECK(fixture->presetWrites() == 0);
        CHECK(fixture->workspace().view() == before);
        CHECK(fixture->state().expansion == panel.expansion);
        CHECK(fixture->state().envelope == panel.envelope);
        CHECK(fixture->state().lfo == panel.lfo);
        CHECK(fixture->state().curve == panel.curve);
    }
}

TEST_CASE("Keytracking mode edit uses the shown square and protects read-only and unknown tokens")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& workspace = fixture->workspace();
    auto& box = dynamic_cast<ui::ComboBox&>(control(*fixture, "workspace.keytracking.mode"));
    auto& graph = dynamic_cast<ui::CurveGraph&>(control(*fixture, "workspace.keytracking.graph"));
    const auto square = [&](int curve) -> juce::Button&
    { return dynamic_cast<juce::Button&>(control(*fixture, "workspace.keytracking.curve." + juce::String(curve))); };
    const auto line = std::vector<ui::GraphPoint> { { 0.0, 0.0 }, { 1.0, 1.0 } };

    // A preset can store curves 1 and 3 only. Square 3 shows curve 3, and square 2 takes no input.
    auto model = workspace.model();
    model.structure.keytracking = {
        { "keytracking.1", "Curve 1", line, 0, ui::KeytrackingMode::Scale, "1" },
        { "keytracking.3", "Curve 3", line, 2, ui::KeytrackingMode::Unknown, "7" },
    };
    workspace.setModel(model);
    CHECK(box.shownText() == "Scale");
    CHECK(box.model().readOnly);
    box.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(square(1).isEnabled());
    CHECK_FALSE(square(2).isEnabled());
    CHECK(square(3).isEnabled());
    CHECK_FALSE(square(4).isEnabled());

    // An unknown token shows as itself. It does not show as Add.
    model.structure.structuralEdits = true;
    workspace.setModel(model);
    square(3).onClick();
    CHECK(graph.model().id == "keytracking.3");
    CHECK(box.selectedIndex() < 0);
    CHECK(box.shownText() == "Mode 7");
    CHECK(box.model().readOnly);
    box.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    const auto help = workspaceHelpAt(box);
    REQUIRE(help.has_value());
    REQUIRE(help->notices.size() == 1);
    CHECK(help->notices.front().reason.contains("7"));

    // A view that selects an absent square shows the nearest stored curve below it.
    auto view = workspace.view();
    view.keytrackingCurve = 1;
    workspace.setView(view);
    CHECK(graph.model().id == "keytracking.1");
    CHECK(box.shownText() == "Scale");

    // A preset with no keytracking curve shows no mode.
    model.structure.keytracking.clear();
    workspace.setModel(model);
    CHECK_FALSE(box.model().enabled);
    CHECK(box.shownText() == "None");
    CHECK(fixture->edits().empty());
    CHECK(fixture->presetWrites() == 0);

    model.structure.keytracking = { { "keytracking.3", "Curve 3", line, 2, ui::KeytrackingMode::Scale, "1" } };
    workspace.setModel(model);
    REQUIRE_FALSE(box.model().readOnly);
    box.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE(fixture->edits().size() == 1);
    const auto* edit = std::get_if<ui::SetKeytrackingMode>(&fixture->edits().front());
    REQUIRE(edit != nullptr);
    CHECK(edit->curve == 3);
    CHECK(edit->mode == ui::KeytrackingMode::LimitMax);
}

TEST_CASE("C-workspace unavailable workspace controls give the reason and the next action")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    const auto notices = [&](const juce::String& id)
    {
        const auto help = workspaceHelpAt(control(*fixture, id));
        REQUIRE(help.has_value());
        return help->notices;
    };

    CHECK(notices("workspace.notes.0").empty());
    CHECK(notices("workspace.expression.0.curve.1").empty());
    CHECK(notices("workspace.keytracking.dot").empty());
    for (const auto* id : { "workspace.expression.0.curve.2", "workspace.expression.load.0", "workspace.expression.save.0",
                            "workspace.keytracking.mode" })
    {
        CAPTURE(id);
        const auto found = notices(id);
        REQUIRE(found.size() == 1);
        CHECK(found.front().kind == ui::HelpNoticeKind::Unsupported);
    }

    // Without the audition engine, each macro, the pad, and reset name the wait for VST3 Ready.
    auto model = fixture->workspace().model();
    model.liveMacros.available = false;
    fixture->workspace().setModel(model);
    std::vector<juce::Component*> live { &control(*fixture, "workspace.macros.reset"), &fixture->workspace().macroPad() };
    for (int macro = 0; macro < ui::liveMacroCount; ++macro)
        live.push_back(&visibleMacro(*fixture, macro));
    for (auto* component : live)
    {
        CAPTURE(expectedHelp(*component).toStdString());
        const auto help = workspaceHelpAt(*component);
        REQUIRE(help.has_value());
        REQUIRE(help->notices.size() == 1);
        CHECK(help->notices.front().kind == ui::HelpNoticeKind::LivePerformance);
        CHECK(help->notices.front().nextAction.contains("VST3 Ready"));
        checkWorkspaceHelp(*component);
    }
    CHECK(fixture->macroActions().empty());

    model.liveMacros.available = true;
    fixture->workspace().setModel(model);
    CHECK(workspaceHelpAt(fixture->workspace().macroPad())->notices.empty());
}

TEST_CASE("LFO Sync shows Hz off and beat divisions on, and edits the same stored Frequency field")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();
    ui::FieldValue frequencyValue(0.3823529183864594);
    frequencyValue.dependenciesHold = true;
    model.values["LFO 1 Frequency"] = frequencyValue;
    model.values["LFO 1 BPM Sync Enabled"] = ui::FieldValue(0.0);
    fixture->setValues(model.values);
    CHECK(fixture->edits().empty());
    CHECK(fixture->presetWrites() == 0);

    auto* frequency = dynamic_cast<ui::Knob*>(
        &control(*fixture, "LFO 1 Frequency"));
    REQUIRE(frequency != nullptr);
    CHECK(frequency->model().enabled);
    CHECK(frequency->model().valueText.endsWith(" Hz"));

    model.values["LFO 1 Frequency"] = frequencyValue;
    model.values["LFO 1 BPM Sync Enabled"] = ui::FieldValue(1.0);
    fixture->setValues(model.values);

    CHECK(frequency->model().enabled);
    CHECK(frequency->model().valueText == "1/16 beat");
    CHECK(frequency->model().step == doctest::Approx(1.0 / 16.0));
    CHECK(fixture->edits().empty());
    CHECK(fixture->presetWrites() == 0);

    REQUIRE(frequency->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(fixture->edits().size() == 1);
    const auto* event = std::get_if<ui::ControlEvent>(&fixture->edits().front());
    REQUIRE(event != nullptr);
    CHECK(event->id == "LFO 1 Frequency");
    CHECK(event->gesture == ui::ControlGesture::Commit);
    CHECK(event->value == doctest::Approx(7.0 / 16.0));
    CHECK(fixture->presetWrites() == 1);
    CHECK(frequency->model().value == doctest::Approx(7.0 / 16.0));
    CHECK(frequency->model().valueText == "1/12 beat");

    frequencyValue.dependenciesHold = true;
    model.values["LFO 1 Frequency"] = frequencyValue;
    model.values["LFO 1 BPM Sync Enabled"] = ui::FieldValue(0.0);
    fixture->setValues(model.values);
    CHECK(frequency->model().enabled);
    CHECK(frequency->model().valueText.endsWith(" Hz"));
    CHECK(frequency->model().step == doctest::Approx(0.0));
}

TEST_CASE("Synced envelope times show musical divisions and stay editable")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto model = fixture->workspace().model();
    model.values["Amp Envelope Attack"] = ui::FieldValue(0.5);
    model.values["Amp Envelope Release"] = ui::FieldValue(0.4);
    model.values["Amp Envelope BPM Sync Enabled"] = ui::FieldValue(1.0);
    fixture->workspace().setModel(model);

    auto* attack = dynamic_cast<ui::Knob*>(
        &control(*fixture, "Amp Envelope Attack"));
    REQUIRE(attack != nullptr);
    CHECK(attack->isEnabled());
    CHECK(attack->model().valueText == "2/3 beats");
    CHECK(attack->model().format(0.6) == "4/3 beats");
    auto* release = dynamic_cast<ui::Knob*>(
        &control(*fixture, "Amp Envelope Release"));
    REQUIRE(release != nullptr);
    CHECK(release->model().valueText.endsWith(" s"));

    model.values["Amp Envelope BPM Sync Enabled"] = ui::FieldValue(0.0);
    fixture->workspace().setModel(model);
    CHECK(attack->model().valueText.endsWith(" s"));
}

TEST_CASE("The envelope mode sets the knobs and the graph stages of each envelope")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto* state : { "workspace", "envelope-expanded" })
    {
        CAPTURE(state);
        auto fixture = makeFixture(1.0, state);
        const auto expanded = juce::String(state) == "envelope-expanded";
        for (const auto* section : { "Amp Envelope", "Envelope 5" })
        {
            CAPTURE(section);
            const auto id = [section](const char* field) { return juce::String(section) + " " + field; };
            if (!expanded && juce::String(section) == "Envelope 5")
                click(*fixture, "workspace.envelope.4");

            for (int mode = 0; mode < 4; ++mode)
            {
                CAPTURE(mode);
                auto model = fixture->workspace().model();
                model.values[id("Repeat Type")] = ui::FieldValue(static_cast<double>(mode));
                fixture->workspace().setModel(model);

                // As in Equator2, every mode shows A, D, S, R, and Level. Only ADS-PR adds PO and Width.
                const auto pluck = mode == 3;
                for (const auto* field : { "Attack", "Decay", "Sustain", "Release", "Level" })
                    CHECK(shown(control(*fixture, id(field))));
                CHECK(shown(control(*fixture, id("Pluck Off Level"))) == pluck);
                CHECK(shown(control(*fixture, id("Pluck Off Width"))) == pluck);
                auto* po = dynamic_cast<ui::Knob*>(&control(*fixture, id("Pluck Off Level")));
                REQUIRE(po != nullptr);
                CHECK(po->model().label == "PO");

                auto* graph = dynamic_cast<ui::EnvelopeGraph*>(fixture->workspace().findControl(
                    "workspace.envelope.graph." + juce::String(juce::String(section) == "Amp Envelope" ? 0 : 4)));
                REQUIRE(graph != nullptr);
                CHECK(graph->model().mode == ui::envelopeMode(mode));
                const auto& nodes = graph->graph().model().nodes;
                CHECK(nodes[static_cast<std::size_t>(ui::EnvelopeNode::Sustain)].hidden == (mode == 1 || mode == 2));
                CHECK(nodes[static_cast<std::size_t>(ui::EnvelopeNode::Pluck)].hidden == !pluck);

                if (expanded || !pluck)
                    continue;

                // ADS-PR puts PO and Width under D and S, and Level keeps its place at the right.
                const auto decay = canvasBounds(*fixture, control(*fixture, id("Decay")));
                const auto sustain = canvasBounds(*fixture, control(*fixture, id("Sustain")));
                const auto level = canvasBounds(*fixture, control(*fixture, id("Level")));
                const auto pluckLevel = canvasBounds(*fixture, *po);
                const auto width = canvasBounds(*fixture, control(*fixture, id("Pluck Off Width")));
                CHECK(pluckLevel.getX() == decay.getX());
                CHECK(width.getX() == sustain.getX());
                CHECK(pluckLevel.getY() > decay.getBottom());
                CHECK(level.getX() > canvasBounds(*fixture, control(*fixture, id("Release"))).getRight());
                CHECK(level.getCentreY() > decay.getCentreY());
                CHECK(level.getCentreY() < pluckLevel.getCentreY());
                CHECK(width.getBottom() <= canvasBounds(*fixture, fixture->workspace().panel(ui::WorkspacePanel::Envelopes))
                                               .getBottom());
            }
        }
    }
}

TEST_CASE("Each macro shows the name that the preset stores, and a macro without a name keeps its default label")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0, "workspace");
    auto model = fixture->workspace().model();
    model.structure.macroDescriptions = { { "Macro 1", "Rhythm Mod" }, { "Macro 5", "Cutoff Down for Y" } };
    fixture->workspace().setModel(model);

    const auto label = [&fixture](int macro)
    {
        auto* knob = dynamic_cast<ui::Knob*>(&visibleMacro(*fixture, macro));
        REQUIRE(knob != nullptr);
        return knob->model().label;
    };
    CHECK(label(0) == "Rhythm Mod");
    CHECK(label(1) == ui::liveMacroLabel(1));
    CHECK(label(4) == "Cutoff Down for Y");

    // As in Equator2, each dial cap shows the macro number or axis, also when the preset names the macro.
    const std::array<const char*, 5> caps { "1", "2", "3", "X", "Y" };
    for (int macro = 0; macro < 5; ++macro)
    {
        CAPTURE(macro);
        auto* knob = dynamic_cast<ui::Knob*>(&visibleMacro(*fixture, macro));
        REQUIRE(knob != nullptr);
        CHECK(knob->model().capText == caps[static_cast<std::size_t>(macro)]);
    }
}

TEST_CASE("C-workspace the pointer on the piano shows the piano gesture topic and keeps the Info readout")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    const auto voice = fixture->workspace().voiceModeText();
    const auto slide = fixture->workspace().slideModeText();
    auto& shell = fixture->shell();

    shell.setPointerTarget(&fixture->workspace().piano());
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "workspace.keytracking.piano");
    CHECK(fixture->notes().empty());

    // The curve over the piano has its own topic.
    shell.setPointerTarget(&control(*fixture, "workspace.keytracking.graph"));
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "workspace.keytracking.graph");

    shell.setPointerTarget(nullptr);
    CHECK(fixture->workspace().voiceModeText() == voice);
    CHECK(fixture->workspace().slideModeText() == slide);
    CHECK(fixture->edits().empty());
}
TEST_CASE("C-workspace the tooltip on the pad, a curve graph, and the piano shows the catalog help")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& shell = fixture->shell();
    std::vector<juce::Component*> primitives { &fixture->workspace().macroPad(),
                                               &control(*fixture, "workspace.keytracking.graph"),
                                               &fixture->workspace().piano() };
    for (auto* primitive : primitives)
    {
        CAPTURE(expectedHelp(*primitive).toStdString());
        const auto help = workspaceHelpAt(*primitive);
        REQUIRE(help.has_value());
        // The primitive has its own getTooltip text. The help model above it comes first.
        auto* client = dynamic_cast<juce::TooltipClient*>(primitive);
        REQUIRE(client != nullptr);
        CHECK(client->getTooltip() != ui::tooltipText(*help));
        shell.setPointerTarget(primitive);
        REQUIRE(shell.showPendingTooltip());
        CHECK(shell.tooltip().text() == ui::tooltipText(*help));
        shell.setPointerTarget(nullptr);
    }
    CHECK(fixture->edits().empty());
}

TEST_CASE("Lower workspace dims the piano and shows status caption until VST3 is ready")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture();
    auto& workspace = fixture->workspace();
    auto model = workspace.model();

    model.pianoEnabled = false;
    model.pianoStatus = "VST3 unavailable";
    workspace.setModel(model);

    auto& piano = workspace.piano();
    CHECK_FALSE(piano.model().enabled);
    CHECK(piano.model().statusCaption == "VST3 unavailable");
    CHECK(piano.getTooltip() == "VST3 unavailable");
    piano.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    CHECK(piano.gestureCount() == 0);
    CHECK(fixture->notes().empty());

    const auto help = workspaceHelpAt(piano);
    REQUIRE(help.has_value());
    REQUIRE_FALSE(help->notices.empty());
    CHECK(help->notices.back().reason == "VST3 unavailable");

    model.pianoEnabled = true;
    model.pianoStatus.clear();
    workspace.setModel(model);
    CHECK(piano.model().enabled);
    CHECK(piano.model().statusCaption.isEmpty());
}

TEST_CASE("The Info panel scrolls long help with a notice, so no line clips at the bottom border")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto help = ui::catalogHelp(std::string_view("workspace.expression.graph"), std::nullopt,
                                { { ui::HelpNoticeKind::Unsupported, "This preset is read-only, so its curve points cannot change.",
                                    "Use SAVE AS to make an editable copy, then edit the curve points." } });
    REQUIRE(help.has_value());

    ui::HelpView view;
    view.setPlace(ui::HelpPlace::InfoPanel);
    const auto& info = ui::tokens::canvas::info;
    view.setBounds(0, 0, info.width, info.height);
    view.setModel(help);

    // The text area stays inside the frame padding, so a cut line never touches the border.
    CHECK(view.visibleHeight() == info.height - ui::tokens::space::sm * 2);
    REQUIRE(view.contentHeight() > view.visibleHeight());
    CHECK(view.showsScrollBar());

    for (int step = 0; step < 32; ++step)
        view.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(view.scrollPosition() + view.visibleHeight() == view.contentHeight());

    // Short help fits and shows no scroll bar.
    view.setModel(ui::HelpModel { "short", "Title", "One line.", {}, std::nullopt, {}, {} });
    CHECK(view.contentHeight() <= view.visibleHeight());
    CHECK_FALSE(view.showsScrollBar());
}
