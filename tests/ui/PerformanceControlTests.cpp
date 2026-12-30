#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "components/PianoKeyboard.h"
#include "components/RoutingGraph.h"
#include "components/SeaboardSurface.h"
#include "components/XyPad.h"
#include "panels/SeaboardPage.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            bool dragged = false)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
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
             1,
             dragged };
}

void click(juce::Component& component, juce::Point<float> position)
{
    component.mouseDown(mouseEvent(component, position, position));
    component.mouseUp(mouseEvent(component, position, position));
}

juce::KeyPress key(int code, juce::ModifierKeys modifiers = {}, juce::juce_wchar character = 0)
{
    return { code, modifiers, character };
}

juce::MouseEvent timedEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            juce::int64 time, bool dragged)
{
    const auto at = juce::Time(time);
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             at,
             down,
             at,
             1,
             dragged };
}

juce::MouseEvent sourceEvent(juce::Component& component, const juce::MouseInputSource& source,
                             juce::Point<float> position, juce::int64 time, float pressure, bool down)
{
    const auto when = juce::Time(time);
    return { source,
             position,
             down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
             pressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             when,
             position,
             when,
             1,
             false };
}

int countPhase(const std::vector<PianoGestureAction>& actions, PianoGesturePhase phase)
{
    return static_cast<int>(std::count_if(actions.begin(), actions.end(),
                                          [phase](const PianoGestureAction& action) { return action.phase == phase; }));
}

RoutingGraphModel routingModel()
{
    RoutingGraphModel model;
    model.id = "routing";
    model.label = "Routing";
    model.sources = { "Env 1", "LFO 1", "Press" };
    model.destinations = { "Osc 1", "Osc 2" };
    model.cells.resize(6);
    model.cells[1] = { 0.45, true, MpeDimension::None };
    model.cells[5] = { 0.8, true, MpeDimension::Press };
    return model;
}

XyPadModel xyModel()
{
    XyPadModel model;
    model.id = "xy";
    model.label = "Macro pad";
    model.xLabel = "Macro 1";
    model.yLabel = "Macro 2";
    model.x = 0.5;
    model.y = 0.5;
    return model;
}
} // namespace

TEST_CASE("A click on a routing cell toggles it and keeps its amount")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    graph.setModel(routingModel());
    graph.setEventCallback([&events](const RoutingEvent& event) { events.push_back(event); });
    graph.setSize(graph.preferredWidth(), graph.preferredHeight());

    click(graph, graph.cellBounds({ 0, 1 }).getCentre());
    click(graph, graph.cellBounds({ 1, 1 }).getCentre());

    REQUIRE(events.size() == 2);
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].id == "routing");
    CHECK(events[0].source == 0);
    CHECK(events[0].destination == 1);
    CHECK_FALSE(events[0].active);
    CHECK(events[0].amount == doctest::Approx(0.45));
    CHECK(events[1].active);
    CHECK(graph.selectedCell() == RoutingIndex { 1, 1 });
    CHECK(graph.cellAt({ 0.0f, 0.0f }) == RoutingIndex {});

    auto disabled = routingModel();
    disabled.enabled = false;
    graph.setModel(disabled);
    click(graph, graph.cellBounds({ 0, 0 }).getCentre());
    CHECK(events.size() == 2);
}

TEST_CASE("Routing keys move the selected cell, toggle it, and change its amount")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    graph.setModel(routingModel());
    graph.setEventCallback([&events](const RoutingEvent& event) { events.push_back(event); });

    CHECK(graph.selectedCell() == RoutingIndex { 0, 0 });
    CHECK(graph.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(graph.selectedCell() == RoutingIndex { 0, 1 });
    CHECK(graph.announcement() == "Env 1 to Osc 2, 0.45");

    // The selection stops at the grid edge.
    CHECK(graph.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(graph.selectedCell() == RoutingIndex { 0, 1 });

    CHECK(graph.keyPressed(key(juce::KeyPress::downKey)));
    CHECK(graph.selectedCell() == RoutingIndex { 1, 1 });
    CHECK(graph.announcement() == "LFO 1 to Osc 2, off");
    CHECK(events.empty());

    CHECK(graph.keyPressed(key(juce::KeyPress::spaceKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].source == 1);
    CHECK(events[0].destination == 1);
    CHECK(events[0].active);

    CHECK(graph.keyPressed(key(juce::KeyPress::downKey)));
    CHECK(graph.keyPressed(key('=', {}, '+')));
    CHECK(graph.keyPressed(key('-', {}, '-')));
    REQUIRE(events.size() == 3);
    CHECK(events[1].amount == doctest::Approx(0.85));
    CHECK(events[1].active);
    CHECK(events[2].amount == doctest::Approx(0.75));

    auto readOnly = routingModel();
    readOnly.readOnly = true;
    graph.setModel(readOnly);
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(graph.selectedCell() == RoutingIndex { 1, 1 });
    CHECK(graph.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(events.size() == 3);
}

TEST_CASE("A routing drag previews the amount, commits on release, and Escape cancels it")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    graph.setModel(routingModel());
    graph.setEventCallback([&events](const RoutingEvent& event) { events.push_back(event); });

    const auto start = graph.cellBounds({ 1, 0 }).getCentre();
    const auto up = start.translated(0.0f, -static_cast<float>(solstice::ui::tokens::size::verticalSliderLength) / 2.0f);
    graph.mouseDown(mouseEvent(graph, start, start));
    graph.mouseDrag(mouseEvent(graph, up, start, true));
    graph.mouseUp(mouseEvent(graph, up, start, true));

    REQUIRE(events.size() == 2);
    CHECK(events[0].gesture == ControlGesture::Preview);
    CHECK(events[0].amount == doctest::Approx(0.5));
    CHECK(events[1].gesture == ControlGesture::Commit);
    CHECK(events[1].active);
    CHECK(events[1].amount == doctest::Approx(0.5));

    events.clear();
    graph.mouseDown(mouseEvent(graph, start, start));
    graph.mouseDrag(mouseEvent(graph, up, start, true));
    CHECK(graph.keyPressed(key(juce::KeyPress::escapeKey)));
    graph.mouseUp(mouseEvent(graph, up, start, true));

    REQUIRE(events.size() == 2);
    CHECK(events[1].gesture == ControlGesture::Cancel);
    CHECK_FALSE(events[1].active);
    CHECK(events[1].amount == doctest::Approx(0.0));
}

TEST_CASE("A routing drag commits and cancels from the start state when the owner follows the previews")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    graph.setModel(routingModel());
    graph.setEventCallback([&](const RoutingEvent& event)
    {
        events.push_back(event);
        auto next = graph.model();
        auto& cell = next.cells[static_cast<std::size_t>(event.source * next.destinations.size() + event.destination)];
        cell.active = event.active;
        cell.amount = event.amount;
        graph.setModel(next);
    });

    const auto start = graph.cellBounds({ 1, 0 }).getCentre();
    const auto up = start.translated(0.0f, -static_cast<float>(solstice::ui::tokens::size::verticalSliderLength) / 2.0f);
    graph.mouseDown(mouseEvent(graph, start, start));
    graph.mouseDrag(mouseEvent(graph, up, start, true));
    graph.mouseUp(mouseEvent(graph, up, start, true));

    REQUIRE(events.size() == 2);
    CHECK(events[1].gesture == ControlGesture::Commit);
    CHECK(events[1].amount == doctest::Approx(0.5));

    graph.mouseDown(mouseEvent(graph, start, start));
    graph.mouseDrag(mouseEvent(graph, start.translated(0.0f, -24.0f), start, true));
    CHECK(graph.keyPressed(key(juce::KeyPress::escapeKey)));

    REQUIRE(events.size() == 4);
    CHECK(events[3].gesture == ControlGesture::Cancel);
    CHECK(events[3].active);
    CHECK(events[3].amount == doctest::Approx(0.5));
}

TEST_CASE("A routing cell without a route takes the selection and sends no event")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    auto model = routingModel();
    model.cells[2].available = false;
    graph.setModel(model);
    graph.setEventCallback([&events](const RoutingEvent& event) { events.push_back(event); });
    graph.setSize(graph.preferredWidth(), graph.preferredHeight());

    const auto centre = graph.cellBounds({ 1, 0 }).getCentre();
    click(graph, centre);
    graph.mouseDown(mouseEvent(graph, centre, centre));
    graph.mouseDrag(mouseEvent(graph, centre.translated(0.0f, -24.0f), centre, true));
    graph.mouseUp(mouseEvent(graph, centre.translated(0.0f, -24.0f), centre, true));
    CHECK(graph.selectedCell() == RoutingIndex { 1, 0 });
    CHECK(graph.announcement() == "LFO 1 to Osc 1, no route");

    CHECK(graph.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(graph.keyPressed(key('=', {}, '+')));
    CHECK(events.empty());
}

TEST_CASE("A read-only routing cell takes the selection and refuses the mouse and the keys")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingGraph graph;
    std::vector<RoutingEvent> events;
    auto model = routingModel();
    model.cells[1].readOnly = true;
    graph.setModel(model);
    graph.setEventCallback([&events](const RoutingEvent& event) { events.push_back(event); });
    graph.setSize(graph.preferredWidth(), graph.preferredHeight());

    // A click and a drag on the read-only cell send nothing.
    const auto centre = graph.cellBounds({ 0, 1 }).getCentre();
    click(graph, centre);
    graph.mouseDown(mouseEvent(graph, centre, centre));
    graph.mouseDrag(mouseEvent(graph, centre.translated(0.0f, -24.0f), centre, true));
    graph.mouseUp(mouseEvent(graph, centre.translated(0.0f, -24.0f), centre, true));
    CHECK(graph.selectedCell() == RoutingIndex { 0, 1 });
    CHECK(graph.announcement() == "Env 1 to Osc 2, 0.45, read-only");

    // The edit keys are used and send nothing.
    CHECK(graph.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(graph.keyPressed(key('=', {}, '+')));
    CHECK(events.empty());

    // The editable cell in the same grid still sends its Commit.
    click(graph, graph.cellBounds({ 0, 0 }).getCentre());
    REQUIRE(events.size() == 1);
    CHECK(events[0].source == 0);
    CHECK(events[0].destination == 0);
}

TEST_CASE("XY arrow keys move the point and commit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    XyPad pad;
    std::vector<XyEvent> events;
    pad.setModel(xyModel());
    pad.setEventCallback([&events](const XyEvent& event) { events.push_back(event); });

    CHECK(pad.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(pad.keyPressed(key(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier)));
    CHECK(pad.keyPressed(key(juce::KeyPress::downKey)));

    REQUIRE(events.size() == 3);
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].id == "xy");
    CHECK(events[0].x == doctest::Approx(0.55));
    CHECK(events[0].y == doctest::Approx(0.5));
    CHECK(events[1].x == doctest::Approx(0.5));
    CHECK(events[1].y == doctest::Approx(0.51));
    CHECK(events[2].y == doctest::Approx(0.45));

    auto corner = xyModel();
    corner.x = 1.0;
    pad.setModel(corner);
    CHECK(pad.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(events.size() == 3);
    CHECK(pad.announcement() == "Macro 1 1.00, Macro 2 0.50");
}

TEST_CASE("Escape during an XY drag sends cancel with the start values")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    XyPad pad;
    std::vector<XyEvent> events;
    pad.setModel(xyModel());
    pad.setEventCallback([&events](const XyEvent& event) { events.push_back(event); });
    pad.setSize(pad.preferredWidth(), pad.preferredHeight());

    const auto start = pad.pointForValue(0.25, 0.75);
    const auto end = pad.pointForValue(1.0, 0.0);
    pad.mouseDown(mouseEvent(pad, start, start));
    // A drag past the well keeps the point on the edge.
    pad.mouseDrag(mouseEvent(pad, end.translated(40.0f, 40.0f), start, true));
    CHECK(pad.keyPressed(key(juce::KeyPress::escapeKey)));
    pad.mouseUp(mouseEvent(pad, end, start, true));

    REQUIRE(events.size() == 3);
    CHECK(events[0].gesture == ControlGesture::Preview);
    CHECK(events[0].x == doctest::Approx(0.25));
    CHECK(events[0].y == doctest::Approx(0.75));
    CHECK(events[1].gesture == ControlGesture::Preview);
    CHECK(events[1].x == doctest::Approx(1.0));
    CHECK(events[1].y == doctest::Approx(0.0));
    CHECK(events[2].gesture == ControlGesture::Cancel);
    CHECK(events[2].x == doctest::Approx(0.5));
    CHECK(events[2].y == doctest::Approx(0.5));

    events.clear();
    pad.mouseDown(mouseEvent(pad, start, start));
    pad.mouseUp(mouseEvent(pad, start, start));
    REQUIRE(events.size() == 2);
    CHECK(events[1].gesture == ControlGesture::Commit);
    CHECK(events[1].x == doctest::Approx(0.25));
}

TEST_CASE("The piano covers C-2 to C8 with 71 white keys")
{
    CHECK(pianoLowestNote == 0);
    CHECK(pianoHighestNote == 120);
    CHECK(PianoKeyboard::noteName(0) == "C-2");
    CHECK(PianoKeyboard::noteName(60) == "C3");
    CHECK(PianoKeyboard::noteName(61) == "C#3");
    CHECK(PianoKeyboard::noteName(120) == "C8");

    auto white = 0;
    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        white += PianoKeyboard::isBlackKey(note) ? 0 : 1;

    CHECK(white == PianoKeyboard::whiteKeyCount);
}

TEST_CASE("Piano hit tests put black keys on top and split white keys at their edges")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    constexpr float white { 10.0f };
    keyboard.setSize(static_cast<int>(white) * PianoKeyboard::whiteKeyCount, keyboard.preferredHeight());

    const auto keys = keyboard.keyBounds(0);
    const auto low = keys.getBottom() - 1.0f;
    const auto high = keys.getY() + 1.0f;

    CHECK(keyboard.keyBounds(0).getX() == doctest::Approx(0.0f));
    CHECK(keyboard.keyBounds(120).getRight() == doctest::Approx(static_cast<float>(keyboard.getWidth())));
    CHECK(keyboard.keyBounds(121).isEmpty());
    CHECK(keyboard.keyBounds(-1).isEmpty());

    // Below the black keys the C to D edge decides.
    CHECK(keyboard.noteAt({ white - 0.01f, low }) == 0);
    CHECK(keyboard.noteAt({ white, low }) == 2);
    // At the top the same point is on C#, which covers both white keys.
    CHECK(keyboard.noteAt({ white, high }) == 1);
    CHECK(keyboard.noteAt({ keyboard.keyBounds(1).getX() - 0.01f, high }) == 0);
    // E to F has no black key between them.
    CHECK(keyboard.noteAt({ white * 3.0f, high }) == 5);
    CHECK(keyboard.noteAt({ white * 3.0f - 0.01f, high }) == 4);

    CHECK(keyboard.noteAt({ 0.0f, low }) == 0);
    CHECK(keyboard.noteAt({ static_cast<float>(keyboard.getWidth()) - 0.01f, low }) == 120);
    CHECK(keyboard.noteAt({ static_cast<float>(keyboard.getWidth()), low }) == -1);
    CHECK(keyboard.noteAt({ 5.0f, 0.0f }) == -1);
}


TEST_CASE("A mouse gesture keeps its key, bends across keys, and uses the mouse defaults")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    PianoKeyboardModel model;
    model.id = "piano";
    model.bendRange = 12.0;
    keyboard.setModel(model);
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    // Each white key is 10 px wide.
    keyboard.setSize(710, keyboard.preferredHeight());

    constexpr juce::int64 start { 1000000 };
    auto clock = 0.0;
    keyboard.setRampClock([&clock] { return clock; });
    const auto e3 = keyboard.keyBounds(64).getCentre();
    const auto g3 = keyboard.keyBounds(67).getCentre();
    keyboard.mouseDown(timedEvent(keyboard, e3, e3, start, false));

    REQUIRE(actions.size() == 1);
    CHECK(actions[0].phase == PianoGesturePhase::Start);
    CHECK(actions[0].id == "piano");
    CHECK(actions[0].pointer == pianoPointerId(juce::Desktop::getInstance().getMainMouseSource()));
    CHECK(actions[0].note == 64);
    CHECK(actions[0].strike == 100);
    CHECK(actions[0].press == 0);
    CHECK(actions[0].glide == doctest::Approx(0.0));
    CHECK(actions[0].slide == 64);

    // Two white keys to the right after 100 ms: the note bends two semitones, and Press is 40% of its ramp.
    clock = 100.0;
    keyboard.mouseDrag(timedEvent(keyboard, g3, e3, start + 100, true));
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].phase == PianoGesturePhase::Update);
    CHECK(actions[1].note == 64);
    CHECK(actions[1].glide == doctest::Approx(2.0));
    CHECK(actions[1].press == 51);
    CHECK(actions[1].slide == 64);

    // Above the keys and far to the right, each value clamps and the note stays.
    clock = 300.0;
    keyboard.mouseDrag(timedEvent(keyboard, { 700.0f, -50.0f }, e3, start + 300, true));
    CHECK(actions.back().note == 64);
    CHECK(actions.back().glide == doctest::Approx(12.0));
    CHECK(actions.back().slide == 127);
    CHECK(actions.back().press == 127);
    CHECK(keyboard.isNoteDown(64));
    CHECK_FALSE(keyboard.isNoteDown(67));

    // The pointer moves 0.32 key widths in the last 80 ms: 4 key widths each second give Lift 127.
    keyboard.mouseDrag(timedEvent(keyboard, g3, e3, start + 400, true));
    keyboard.mouseUp(timedEvent(keyboard, g3.translated(3.2f, 0.0f), e3, start + 500, true));
    CHECK(actions.back().phase == PianoGesturePhase::End);
    CHECK(actions.back().note == 64);
    CHECK(actions.back().lift == 127);
    CHECK(countPhase(actions, PianoGesturePhase::Start) == 1);
    CHECK(keyboard.gestureCount() == 0);

    // A slow release: 0.08 key widths in 80 ms is 1 key width each second.
    actions.clear();
    keyboard.mouseDown(timedEvent(keyboard, e3, e3, start + 1000, false));
    keyboard.mouseDrag(timedEvent(keyboard, e3, e3, start + 1100, true));
    keyboard.mouseUp(timedEvent(keyboard, e3.translated(0.8f, 0.0f), e3, start + 1180, true));
    CHECK(actions.back().phase == PianoGesturePhase::End);
    CHECK(actions.back().lift == 32);
}

TEST_CASE("Space plays the selected key with the Space defaults")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());
    keyboard.setSpaceKeyState([] { return false; });

    CHECK(keyboard.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(keyboard.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(keyboard.selectedNote() == 73);
    keyboard.setSelectedNote(78);
    CHECK(keyboard.announcement() == "F#4, note 78");

    // Key repeat sends a second Space press. It starts no second gesture.
    CHECK(keyboard.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(keyboard.keyPressed(key(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].phase == PianoGesturePhase::Start);
    CHECK(actions[0].pointer == pianoSpacePointer);
    CHECK(actions[0].note == 78);
    CHECK(actions[0].strike == 100);
    CHECK(actions[0].press == 0);
    CHECK(actions[0].glide == doctest::Approx(0.0));
    CHECK(actions[0].slide == 64);
    CHECK(keyboard.isNoteDown(78));

    keyboard.keyStateChanged(false);
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].phase == PianoGesturePhase::End);
    CHECK(actions[1].pointer == pianoSpacePointer);
    CHECK(actions[1].note == 78);
    CHECK(actions[1].lift == 64);
    CHECK_FALSE(keyboard.isNoteDown(78));

    // An arrow key ends the Space gesture before it moves the selection.
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    keyboard.keyPressed(key(juce::KeyPress::rightKey));
    REQUIRE(actions.size() == 4);
    CHECK(actions[3].phase == PianoGesturePhase::End);
    CHECK(actions[3].note == 78);
    CHECK(keyboard.selectedNote() == 79);
}

TEST_CASE("Space ends its gesture only when the key state reports Space up")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());
    auto spaceDown = true;
    auto queries = 0;
    keyboard.setSpaceKeyState([&spaceDown, &queries] {
        ++queries;
        return spaceDown;
    });

    // With no Space gesture, a key change does not read the Space state.
    keyboard.keyStateChanged(false);
    CHECK(queries == 0);
    CHECK(actions.empty());

    CHECK(keyboard.keyPressed(key(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].phase == PianoGesturePhase::Start);

    // A different key goes up while Space stays down.
    keyboard.keyStateChanged(false);
    CHECK(queries == 1);
    CHECK(actions.size() == 1);
    CHECK(keyboard.isNoteDown(60));

    spaceDown = false;
    keyboard.keyStateChanged(false);
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].phase == PianoGesturePhase::End);
    CHECK(actions[1].pointer == pianoSpacePointer);
    CHECK(actions[1].note == 60);
    CHECK_FALSE(keyboard.isNoteDown(60));

    keyboard.keyStateChanged(false);
    CHECK(queries == 2);
}

TEST_CASE("Two pointers play two notes at the same time")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto time = juce::Time::currentTimeMillis();
    const auto touches = solstice::test::touchSources(2);
    REQUIRE(touches.size() == 2);

    PianoKeyboard keyboard;
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());

    const auto touchEvent = [&keyboard](const juce::MouseInputSource& source, juce::Point<float> position,
                                        juce::int64 at, float pressure, bool down)
    { return sourceEvent(keyboard, source, position, at, pressure, down); };

    const auto e3 = keyboard.keyBounds(64).getCentre();
    const auto g3 = keyboard.keyBounds(67).getCentre();
    keyboard.mouseDown(touchEvent(touches[0], e3, time, juce::MouseInputSource::defaultPressure, true));
    keyboard.mouseDown(touchEvent(touches[1], g3, time + 10, 0.6f, true));

    REQUIRE(actions.size() == 2);
    CHECK(actions[0].phase == PianoGesturePhase::Start);
    CHECK(actions[0].note == 64);
    CHECK(actions[0].strike == 100);
    CHECK(actions[1].phase == PianoGesturePhase::Start);
    CHECK(actions[1].note == 67);
    // The second touch gives pressure, so it sets Strike and Press.
    CHECK(actions[1].strike == 76);
    CHECK(actions[1].press == 76);
    CHECK(actions[0].pointer != actions[1].pointer);
    CHECK(keyboard.gestureCount() == 2);

    keyboard.mouseUp(touchEvent(touches[0], e3, time + 20, juce::MouseInputSource::defaultPressure, false));
    REQUIRE(actions.size() == 3);
    CHECK(actions[2].phase == PianoGesturePhase::End);
    CHECK(actions[2].pointer == actions[0].pointer);
    CHECK(actions[2].note == 64);
    CHECK(keyboard.isNoteDown(67));
    CHECK_FALSE(keyboard.isNoteDown(64));

    keyboard.mouseUp(touchEvent(touches[1], g3, time + 30, juce::MouseInputSource::defaultPressure, false));
    REQUIRE(actions.size() == 4);
    CHECK(actions[3].phase == PianoGesturePhase::End);
    CHECK(actions[3].note == 67);
    CHECK(keyboard.gestureCount() == 0);
}

TEST_CASE("Focus loss, a hidden keyboard, and a disabled model end each gesture")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    PianoKeyboardModel model;
    model.id = "piano";
    keyboard.setModel(model);
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());
    keyboard.setVisible(true);

    const auto e3 = keyboard.keyBounds(64).getCentre();
    keyboard.mouseDown(timedEvent(keyboard, e3, e3, juce::Time::currentTimeMillis(), false));
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    REQUIRE(keyboard.gestureCount() == 2);

    keyboard.focusLost(juce::Component::focusChangedDirectly);
    CHECK(keyboard.gestureCount() == 0);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 2);

    actions.clear();
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    keyboard.setVisible(false);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 1);
    keyboard.setVisible(true);

    actions.clear();
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    model.enabled = false;
    keyboard.setModel(model);
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    keyboard.mouseDown(timedEvent(keyboard, e3, e3, juce::Time::currentTimeMillis(), false));
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].phase == PianoGesturePhase::End);
    CHECK(keyboard.gestureCount() == 0);
}

TEST_CASE("Two notes on one pitch from two inputs show two sets of marks")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    keyboard.setSize(1420, keyboard.preferredHeight());
    keyboard.setSelectedNote(60);

    // Full Press fills each lane from the bottom. Slide 127 puts the diamond at the top.
    keyboard.setFeedback({ { 60, PianoInput::Local, 2, 100, 127, 0.0, 127, false, 0, 0 },
                           { 60, PianoInput::External, 3, 64, 127, 0.0, 127, false, 0, 0 } });

    const auto local = keyboard.feedbackBounds(0);
    const auto external = keyboard.feedbackBounds(1);
    REQUIRE_FALSE(local.isEmpty());
    REQUIRE_FALSE(external.isEmpty());
    CHECK_FALSE(local.intersects(external));
    CHECK(keyboard.keyBounds(60).contains(local));
    CHECK(keyboard.keyBounds(60).contains(external));

    const auto image = keyboard.createComponentSnapshot(keyboard.getLocalBounds(), true, 1.0f);
    const auto containsColour = [&image](const std::uint32_t expected)
    {
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                if (image.getPixelAt(x, y).getARGB() == expected)
                    return true;
        return false;
    };
    CHECK(containsColour(tokens::colour::strike));
    CHECK(containsColour(tokens::colour::press));
    CHECK(containsColour(tokens::colour::glide));
    CHECK(containsColour(tokens::colour::slide));
    for (const auto lane : { local, external })
    {
        const auto pixel = image.getPixelAt(juce::roundToInt(lane.getCentreX()), juce::roundToInt(lane.getBottom()) - 3);
        CHECK(pixel.getARGB() == tokens::colour::press);
    }

    const auto text = keyboard.announcement();
    CHECK(text.contains("Piano channel 2: strike 100, press 127, glide 0.0 semitones, slide 127"));
    CHECK(text.contains("MIDI channel 3: strike 64"));

    // A released note shows Lift until its display time is over.
    keyboard.setFeedback({ { 62, PianoInput::External, 4, 64, 0, 0.0, 64, true, 90, pianoLiftDisplayMs - 1 },
                           { 64, PianoInput::Local, 5, 64, 0, 0.0, 64, true, 90, pianoLiftDisplayMs } });
    CHECK_FALSE(keyboard.feedbackBounds(0).isEmpty());
    CHECK(keyboard.feedbackBounds(1).isEmpty());
    CHECK(keyboard.feedbackBounds(2).isEmpty());
    const auto releasedImage =
        keyboard.createComponentSnapshot(keyboard.getLocalBounds(), true, 1.0f);
    const auto containsLift = [&releasedImage]
    {
        for (int y = 0; y < releasedImage.getHeight(); ++y)
            for (int x = 0; x < releasedImage.getWidth(); ++x)
                if (releasedImage.getPixelAt(x, y).getARGB()
                    == tokens::colour::lift)
                    return true;
        return false;
    };
    CHECK(containsLift());
}

TEST_CASE("The mouse and the first finger play separate gestures")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto touches = solstice::test::touchSources(1);
    REQUIRE(touches.size() == 1);
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    // JUCE gives index 0 to both sources.
    REQUIRE(mouse.getIndex() == touches[0].getIndex());
    CHECK(pianoPointerId(mouse) != pianoPointerId(touches[0]));

    PianoKeyboard keyboard;
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());

    const auto pressure = juce::MouseInputSource::defaultPressure;
    const auto time = juce::Time::currentTimeMillis();
    const auto e3 = keyboard.keyBounds(64).getCentre();
    const auto g3 = keyboard.keyBounds(67).getCentre();
    keyboard.mouseDown(sourceEvent(keyboard, mouse, e3, time, pressure, true));
    keyboard.mouseDown(sourceEvent(keyboard, touches[0], g3, time + 10, pressure, true));

    REQUIRE(actions.size() == 2);
    CHECK(actions[0].phase == PianoGesturePhase::Start);
    CHECK(actions[0].note == 64);
    CHECK(actions[1].phase == PianoGesturePhase::Start);
    CHECK(actions[1].note == 67);
    CHECK(actions[0].pointer != actions[1].pointer);
    CHECK(keyboard.gestureCount() == 2);

    // The finger ends only its own gesture.
    keyboard.mouseUp(sourceEvent(keyboard, touches[0], g3, time + 20, pressure, false));
    REQUIRE(actions.size() == 3);
    CHECK(actions[2].phase == PianoGesturePhase::End);
    CHECK(actions[2].note == 67);
    CHECK(keyboard.isNoteDown(64));
    CHECK_FALSE(keyboard.isNoteDown(67));

    keyboard.mouseUp(sourceEvent(keyboard, mouse, e3, time + 30, pressure, false));
    REQUIRE(actions.size() == 4);
    CHECK(actions[3].phase == PianoGesturePhase::End);
    CHECK(actions[3].note == 64);
    CHECK(keyboard.gestureCount() == 0);
}

TEST_CASE("Press without pressure input rises on one clock to 127 and never goes down")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    std::vector<PianoGestureAction> actions;
    keyboard.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    keyboard.setSize(710, keyboard.preferredHeight());

    auto clock = 5000.0;
    keyboard.setRampClock([&clock] { return clock; });

    // The event times come from a different clock far in the past. The ramp must not read them.
    constexpr juce::int64 eventTime { 10 };
    const auto e3 = keyboard.keyBounds(64).getCentre();
    keyboard.mouseDown(timedEvent(keyboard, e3, e3, eventTime, false));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].press == 0);

    auto drift = 0.0f;
    const auto drag = [&]
    {
        drift += 0.5f;
        keyboard.mouseDrag(timedEvent(keyboard, e3.translated(drift, 0.0f), e3, eventTime, true));
    };

    clock += 50.0;
    keyboard.advancePressRamp();
    CHECK(actions.back().press == 25);
    clock += 50.0;
    drag();
    CHECK(actions.back().press == 51);
    // A clock step back does not lower Press.
    clock -= 30.0;
    drag();
    CHECK(actions.back().press == 51);
    clock += 130.0;
    keyboard.advancePressRamp();
    CHECK(actions.back().press == 102);
    clock += 100.0;
    drag();
    CHECK(actions.back().press == 127);
    keyboard.advancePressRamp();
    clock += 500.0;
    drag();
    CHECK(actions.back().press == 127);

    auto last = 0;
    for (const auto& action : actions)
    {
        CHECK(action.press >= last);
        last = action.press;
    }
}

namespace
{
// A 25-cell surface with 40 px cells and the page height. The field is between the two ribbons.
struct Seaboard
{
    Seaboard()
    {
        surface.setGestureCallback([this](const PianoGestureAction& action) { actions.push_back(action); });
        surface.setRampClock([this] { return clock; });
        MpePianoModel model;
        model.keyboard.id = "seaboard";
        model.keyboard.label = "Seaboard Block";
        model.keyboard.bendRange = 48.0;
        surface.setModel(model);
        surface.setSize(seaboardNoteCount * 40, tokens::canvas::seaboard::surface.height);
        surface.setVisible(true);
    }

    juce::Point<float> at(int note, int slide) const
    {
        const auto field = surface.fieldBounds();
        return { surface.cellBounds(note).getCentreX(),
                 field.getBottom() - field.getHeight() * static_cast<float>(slide) / 127.0f };
    }

    SeaboardSurface surface;
    std::vector<PianoGestureAction> actions;
    double clock { 0.0 };
};
} // namespace

TEST_CASE("The Seaboard Block has 25 equal cells from C2 and the higher note wins at a boundary")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    CHECK(surface.firstNote() == 48);
    CHECK(surface.lastNote() == 72);
    CHECK(surface.cellBounds(48).getWidth() == doctest::Approx(40.0f));
    CHECK(surface.noteAt({ 39.9f, 40.0f }) == 48);
    CHECK(surface.noteAt({ 40.0f, 40.0f }) == 49);
    // The ribbons use the same pitch cells as the keywaves.
    CHECK(surface.noteAt({ 60.0f, surface.upperRibbon().getCentreY() }) == 49);
    CHECK(surface.noteAt({ 60.0f, surface.lowerRibbon().getCentreY() }) == 49);
    CHECK(surface.noteAt({ -1.0f, 40.0f }) == -1);
    CHECK(surface.cellBounds(47).isEmpty());
    CHECK(surface.cellBounds(73).isEmpty());
}

TEST_CASE("A Seaboard drag bends across ridges and ribbons without a new note and ends once outside the surface")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    const auto time = juce::Time::currentTimeMillis();
    const auto start = board.at(60, 32);
    surface.mouseDown(timedEvent(surface, start, start, time, false));
    REQUIRE(board.actions.size() == 1);
    CHECK(board.actions[0].phase == PianoGesturePhase::Start);
    CHECK(board.actions[0].note == 60);
    CHECK(board.actions[0].strike == 100);
    CHECK(board.actions[0].glide == 0.0);
    CHECK(board.actions[0].slide == 32);

    // Two cells to the right, through C#3 and into the upper ribbon.
    const auto ribbon = juce::Point<float>(start.x + 80.0f, surface.upperRibbon().getCentreY());
    surface.mouseDrag(timedEvent(surface, ribbon, start, time + 20, true));
    CHECK(board.actions.back().phase == PianoGesturePhase::Update);
    CHECK(board.actions.back().note == 60);
    CHECK(board.actions.back().glide == doctest::Approx(2.0));
    CHECK(board.actions.back().slide == 127);

    // Back to the left, into the lower ribbon.
    const auto lower = juce::Point<float>(start.x - 40.0f, surface.lowerRibbon().getCentreY());
    surface.mouseDrag(timedEvent(surface, lower, start, time + 40, true));
    CHECK(board.actions.back().glide == doctest::Approx(-1.0));
    CHECK(board.actions.back().slide == 0);

    // Outside the surface, the gesture stays at the nearest edge.
    surface.mouseDrag(timedEvent(surface, { 5000.0f, -50.0f }, start, time + 60, true));
    const auto edge = (static_cast<float>(surface.getWidth()) - start.x) / 40.0f;
    CHECK(board.actions.back().glide == doctest::Approx(edge));
    CHECK(board.actions.back().slide == 127);
    surface.mouseUp(timedEvent(surface, { 5000.0f, -50.0f }, start, time + 80, true));
    CHECK(countPhase(board.actions, PianoGesturePhase::Start) == 1);
    CHECK(countPhase(board.actions, PianoGesturePhase::End) == 1);
    CHECK(board.actions.back().note == 60);
    CHECK(surface.gestureCount() == 0);

    // A release without a matching start does nothing.
    surface.mouseUp(timedEvent(surface, start, start, time + 100, false));
    CHECK(countPhase(board.actions, PianoGesturePhase::End) == 1);
}

TEST_CASE("Seaboard Press uses pressure, then contact area, then the ramp, and a cancel ends with Lift 0")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const auto time = juce::Time::currentTimeMillis();
    const auto point = board.at(64, 64);

    // Pressure sets Strike and Press.
    surface.mouseDown(sourceEvent(surface, mouse, point, time, 0.5f, true));
    CHECK(board.actions.back().strike == 64);
    CHECK(board.actions.back().press == 64);
    surface.mouseDrag(sourceEvent(surface, mouse, point, time + 10, 0.25f, true));
    CHECK(board.actions.back().press == 32);
    surface.mouseUp(sourceEvent(surface, mouse, point, time + 20, 0.25f, false));

    // Without pressure, the contact area sets Press. A missing sample keeps the last value.
    std::optional<float> area = 0.5f;
    surface.setContactArea([&area](int) { return area; });
    surface.mouseDown(sourceEvent(surface, mouse, point, time + 30, 0.0f, true));
    CHECK(board.actions.back().strike == 100);
    CHECK(board.actions.back().press == 64);
    area = 1.5f;
    surface.mouseDrag(sourceEvent(surface, mouse, point, time + 40, 0.0f, true));
    CHECK(board.actions.back().press == 127);
    area.reset();
    const auto count = board.actions.size();
    surface.mouseDrag(sourceEvent(surface, mouse, point, time + 50, 0.0f, true));
    CHECK(board.actions.size() == count);
    board.clock = 1000.0;
    surface.advancePressRamp();
    CHECK(board.actions.size() == count);

    // A cancel ends the note with Lift 0. A later release does nothing.
    surface.cancelPointer(pianoPointerId(mouse));
    CHECK(board.actions.back().phase == PianoGesturePhase::End);
    CHECK(board.actions.back().lift == 0);
    surface.mouseUp(sourceEvent(surface, mouse, point, time + 60, 0.0f, false));
    CHECK(countPhase(board.actions, PianoGesturePhase::End) == 2);

    // Without either measurement, Press ramps over 250 ms of the clock.
    surface.setContactArea({});
    board.clock = 0.0;
    surface.mouseDown(sourceEvent(surface, mouse, point, time + 70, 0.0f, true));
    CHECK(board.actions.back().press == 0);
    board.clock = 125.0;
    surface.advancePressRamp();
    CHECK(board.actions.back().press == 64);
    board.clock = 250.0;
    surface.advancePressRamp();
    CHECK(board.actions.back().press == 127);
    surface.mouseUp(sourceEvent(surface, mouse, point, time + 80, 0.0f, false));
}

TEST_CASE("A Seaboard octave change, Escape, focus loss, a hidden surface, and a disabled model end each local note once")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    const auto time = juce::Time::currentTimeMillis();
    const auto start = [&]
    {
        const auto point = board.at(60, 64);
        surface.mouseDown(timedEvent(surface, point, point, time, false));
        surface.keyPressed(key(juce::KeyPress::spaceKey));
        REQUIRE(surface.gestureCount() == 2);
    };
    const auto ends = [&] { return countPhase(board.actions, PianoGesturePhase::End); };

    start();
    auto model = surface.model();
    model.firstNote = 60;
    surface.setModel(model);
    CHECK(surface.gestureCount() == 0);
    CHECK(ends() == 2);
    CHECK(surface.firstNote() == 60);
    CHECK(surface.lastNote() == 84);

    start();
    CHECK(surface.keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(ends() == 4);

    start();
    surface.focusLost(juce::Component::focusChangedDirectly);
    CHECK(ends() == 6);

    start();
    surface.setVisible(false);
    CHECK(ends() == 8);
    surface.setVisible(true);

    start();
    model.keyboard.enabled = false;
    surface.setModel(model);
    CHECK(ends() == 10);
    CHECK(surface.gestureCount() == 0);

    // A disabled surface starts nothing.
    const auto point = board.at(64, 64);
    surface.mouseDown(timedEvent(surface, point, point, time, false));
    surface.keyPressed(key(juce::KeyPress::spaceKey));
    CHECK(surface.gestureCount() == 0);
}

TEST_CASE("Seaboard keys select notes in the visible range and Space plays once with the Space defaults")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    CHECK(surface.selectedNote() == 60);
    surface.keyPressed(key(juce::KeyPress::rightKey));
    CHECK(surface.selectedNote() == 61);
    // An octave step outside the range keeps the selection, so the range never moves.
    surface.keyPressed(key(juce::KeyPress::upKey));
    CHECK(surface.selectedNote() == 61);
    surface.keyPressed(key(juce::KeyPress::downKey));
    CHECK(surface.selectedNote() == 49);
    surface.keyPressed(key(juce::KeyPress::downKey));
    CHECK(surface.selectedNote() == 49);
    CHECK(surface.firstNote() == 48);

    bool spaceDown = true;
    surface.setSpaceKeyState([&spaceDown] { return spaceDown; });
    surface.keyPressed(key(juce::KeyPress::spaceKey));
    surface.keyPressed(key(juce::KeyPress::spaceKey));
    REQUIRE(board.actions.size() == 1);
    CHECK(board.actions[0].note == 49);
    CHECK(board.actions[0].strike == 100);
    CHECK(board.actions[0].slide == 64);
    CHECK(board.actions[0].glide == 0.0);
    spaceDown = false;
    surface.keyStateChanged(false);
    REQUIRE(board.actions.size() == 2);
    CHECK(board.actions[1].phase == PianoGesturePhase::End);
    CHECK(board.actions[1].lift == 64);
    CHECK(surface.announcement().contains("C2 to C4"));
}

TEST_CASE("Seaboard feedback places each mark at its pitch and Slide, and equal feedback requests no repaint")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    PianoNoteFeedback bent;
    bent.note = 60;
    bent.voice = 2;
    bent.strike = 100;
    bent.press = 90;
    bent.glide = 2.0;
    bent.slide = 127;
    bent.attack = true;
    PianoNoteFeedback external = bent;
    external.input = PianoInput::External;
    external.glide = 0.0;
    external.slide = 0;
    PianoNoteFeedback outside = bent;
    outside.note = 90;
    outside.glide = 0.0;

    surface.setFeedback({ bent, external, outside });
    const auto repaints = surface.feedbackRepaints();
    const auto field = surface.fieldBounds();
    const auto local = surface.feedbackPosition(0);
    const auto midi = surface.feedbackPosition(1);
    REQUIRE(local.has_value());
    REQUIRE(midi.has_value());
    // Two notes on one pitch use two lanes on both sides of the cell centre.
    const auto centre = surface.cellBounds(60).getCentreX();
    CHECK(local->x == doctest::Approx(centre + 80.0f - tokens::size::seaboardLightDiameter * 0.5f));
    CHECK(midi->x == doctest::Approx(centre + tokens::size::seaboardLightDiameter * 0.5f));
    CHECK(local->y == doctest::Approx(field.getY()));
    CHECK(midi->y == doctest::Approx(field.getBottom()));
    // A note above the range points to the right edge.
    REQUIRE(surface.feedbackPosition(2).has_value());
    CHECK(surface.feedbackPosition(2)->x == doctest::Approx(static_cast<float>(surface.getWidth())));

    for (int tick = 0; tick < 30; ++tick)
        surface.setFeedback({ bent, external, outside });
    CHECK(surface.feedbackRepaints() == repaints);

    // A release stays at its last position until the Lift time ends.
    bent.released = true;
    bent.lift = 80;
    bent.releaseAgeMs = pianoLiftDisplayMs - 1;
    surface.setFeedback({ bent });
    CHECK(surface.feedbackRepaints() == repaints + 1);
    CHECK(surface.feedbackPosition(0).has_value());
    bent.releaseAgeMs = pianoLiftDisplayMs;
    surface.setFeedback({ bent });
    CHECK_FALSE(surface.feedbackPosition(0).has_value());
}

TEST_CASE("Two touches and the mouse play independent Seaboard notes")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto time = juce::Time::currentTimeMillis();
    const auto touches = solstice::test::touchSources(2);
    REQUIRE(touches.size() == 2);
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    Seaboard board;
    auto& surface = board.surface;

    // The first finger and the mouse both have JUCE index 0. The source type keeps them apart.
    surface.mouseDown(sourceEvent(surface, touches[0], board.at(60, 64), time, 0.5f, true));
    surface.mouseDown(sourceEvent(surface, touches[1], board.at(60, 64), time + 5, 0.7f, true));
    surface.mouseDown(sourceEvent(surface, mouse, board.at(67, 64), time + 10, 0.0f, true));
    // A duplicate down for a live source starts nothing.
    surface.mouseDown(sourceEvent(surface, touches[0], board.at(64, 64), time + 12, 0.5f, true));
    REQUIRE(board.actions.size() == 3);
    CHECK(surface.gestureCount() == 3);
    CHECK(board.actions[0].pointer != board.actions[2].pointer);
    CHECK(board.actions[0].pointer != board.actions[1].pointer);

    // One finger bends two keywaves. The other keeps its pitch and changes its pressure.
    const auto bentStart = board.actions.size();
    surface.mouseDrag(sourceEvent(surface, touches[0], board.at(62, 64), time + 20, 0.5f, true));
    surface.mouseDrag(sourceEvent(surface, touches[1], board.at(60, 64), time + 25, 0.9f, true));
    REQUIRE(board.actions.size() == bentStart + 2);
    CHECK(board.actions[bentStart].pointer == board.actions[0].pointer);
    CHECK(board.actions[bentStart].glide == doctest::Approx(2.0));
    CHECK(board.actions[bentStart + 1].pointer == board.actions[1].pointer);
    CHECK(board.actions[bentStart + 1].glide == 0.0);
    CHECK(board.actions[bentStart + 1].press == 114);

    surface.cancelPointer(board.actions[0].pointer);
    CHECK(surface.gestureCount() == 2);
    CHECK(board.actions.back().lift == 0);
    surface.mouseUp(sourceEvent(surface, touches[1], board.at(60, 64), time + 40, 0.9f, false));
    surface.mouseUp(sourceEvent(surface, mouse, board.at(67, 64), time + 50, 0.0f, false));
    CHECK(countPhase(board.actions, PianoGesturePhase::End) == 3);
    CHECK(surface.gestureCount() == 0);
}

TEST_CASE("The Seaboard surface shows its keyboard cue only for keyboard use and never takes the shell focus ring")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    // A second focusable control before the surface gives Tab a place to start.
    juce::Component holder;
    juce::Component other;
    holder.setSize(surface.getWidth(), surface.getHeight());
    holder.addAndMakeVisible(surface);
    other.setWantsKeyboardFocus(true);
    other.setBounds(0, 0, 1, 1);
    other.setExplicitFocusOrder(1);
    surface.setExplicitFocusOrder(2);
    holder.addAndMakeVisible(other);
    solstice::test::PointerHost host(holder, true);
    const auto dotAt = [&surface]
    {
        return juce::Point<int>(juce::roundToInt(surface.cellBounds(surface.selectedNote()).getCentreX()),
                                juce::roundToInt(surface.lowerRibbon().getCentreY()));
    };
    // The ring on the selected keywave is inside the cell, on its left edge.
    const auto ringAt = [&surface]
    {
        const auto cell = surface.cellBounds(surface.selectedNote());
        return juce::Point<int>(juce::roundToInt(cell.getX()) + 1, juce::roundToInt(cell.getCentreY()));
    };
    const auto shows = [&surface](juce::Point<int> point)
    {
        const auto image = surface.createComponentSnapshot(surface.getLocalBounds(), true, 1.0f);
        return image.getPixelAt(point.x, point.y).getARGB() == tokens::colour::focus;
    };

    // The surface draws its own cue, so the shell draws no ring around the whole instrument.
    CHECK(static_cast<bool>(surface.getProperties()[property::ownFocusCue]));
    CHECK_FALSE(shows(dotAt()));

    // The page gives the surface the focus when it opens. A touch or mouse player sees no keyboard position.
    solstice::test::focus(surface);
    REQUIRE(surface.hasKeyboardFocus(false));
    CHECK_FALSE(surface.showsFocusCue());
    CHECK_FALSE(shows(dotAt()));
    CHECK_FALSE(shows(ringAt()));

    // The first surface key shows the ring and the dot on the selected keywave.
    REQUIRE(host.pressKey(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(surface.showsFocusCue());
    CHECK(shows(dotAt()));
    CHECK(shows(ringAt()));

    // A click on a keywave hides the cue again, while the surface keeps the focus.
    const auto point = board.at(surface.firstNote() + 3, 64);
    REQUIRE(host.send(surface, point, true));
    REQUIRE(host.send(surface, point, false));
    CHECK(surface.hasKeyboardFocus(false));
    CHECK_FALSE(surface.showsFocusCue());
    CHECK_FALSE(shows(dotAt()));
    CHECK_FALSE(shows(ringAt()));

    // Tab into the surface shows the cue at once.
    solstice::test::focus(other);
    REQUIRE_FALSE(surface.hasKeyboardFocus(false));
    other.moveKeyboardFocusToSibling(true);
    REQUIRE(surface.hasKeyboardFocus(false));
    CHECK(surface.showsFocusCue());
    CHECK(shows(ringAt()));

    solstice::test::focus(other);
    CHECK_FALSE(surface.showsFocusCue());
    CHECK_FALSE(shows(dotAt()));
}

namespace
{
// The surface marks over black, so a test can read each hue without the transparent background.
juce::Image renderMarks(SeaboardSurface& surface)
{
    juce::Image image(juce::Image::RGB, surface.getWidth(), surface.getHeight(), true);
    juce::Graphics graphics(image);
    graphics.fillAll(juce::Colours::black);
    surface.paintEntireComponent(graphics, false);
    return image;
}
} // namespace

TEST_CASE("The Press circle grows with pressure")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    PianoNoteFeedback note;
    note.note = 60;
    note.voice = 2;
    note.slide = 64;

    note.press = 20;
    surface.setFeedback({ note });
    const auto light = *surface.feedbackPosition(0);
    // A point inside the largest circle, outside the Slide glow and the circle of a light touch.
    const auto probe = juce::Point<int>(juce::roundToInt(light.x + tokens::size::seaboardPressDiameter * 0.42f),
                                        juce::roundToInt(light.y));
    const auto light20 = renderMarks(surface).getPixelAt(probe.x, probe.y);
    note.press = 127;
    surface.setFeedback({ note });
    const auto full = renderMarks(surface).getPixelAt(probe.x, probe.y);
    CHECK(light20.getBlue() == 0);
    CHECK(full.getBlue() > 0);
}

TEST_CASE("A Strike bloom and a Lift ripple fade out on their own, and reduced motion shows fixed marks")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Seaboard board;
    auto& surface = board.surface;
    double now = 1000.0;
    surface.setDisplayClock([&now] { return now; });
    PianoNoteFeedback note;
    note.note = 60;
    note.voice = 2;
    note.strike = 120;
    note.press = 90;
    note.slide = 64;
    note.attack = true;

    // The bloom opens at the touch and fades out while the note holds.
    surface.setFeedback({ note });
    CHECK(surface.fadingMarks() == 1);
    const auto light = *surface.feedbackPosition(0);
    const auto bloom = juce::Point<int>(juce::roundToInt(light.x), juce::roundToInt(light.y - 10.0f));
    const auto opened = renderMarks(surface).getPixelAt(bloom.x, bloom.y).getRed();
    note.attack = false;
    surface.setFeedback({ note });
    CHECK(surface.fadingMarks() == 1);
    now += tokens::size::seaboardStrikeFadeMs * 0.5;
    surface.advanceFades();
    const auto halfway = renderMarks(surface).getPixelAt(bloom.x, bloom.y).getRed();
    now += tokens::size::seaboardStrikeFadeMs * 0.5;
    surface.advanceFades();
    CHECK(surface.fadingMarks() == 0);
    const auto gone = renderMarks(surface).getPixelAt(bloom.x, bloom.y).getRed();
    CHECK(opened > halfway);
    CHECK(halfway > gone);

    // The ripple starts at the release and keeps fading after the feedback list drops the note.
    note.released = true;
    note.lift = 100;
    surface.setFeedback({ note });
    CHECK(surface.fadingMarks() == 1);
    surface.setFeedback({});
    now += tokens::size::seaboardLiftFadeMs * 0.3;
    surface.advanceFades();
    CHECK(surface.fadingMarks() == 1);
    const auto rippled = renderMarks(surface);
    auto lit = false;
    for (int x = juce::roundToInt(light.x); x < rippled.getWidth() && !lit; ++x)
        lit = rippled.getPixelAt(x, juce::roundToInt(light.y)).getBlue() > 0;
    CHECK(lit);
    now += tokens::size::seaboardLiftFadeMs;
    surface.advanceFades();
    CHECK(surface.fadingMarks() == 0);

    // Reduced motion shows the fixed Strike bar and starts no fade.
    auto model = surface.model();
    model.reducedMotion = true;
    surface.setModel(model);
    note = {};
    note.note = 64;
    note.strike = 120;
    note.attack = true;
    surface.setFeedback({ note });
    CHECK(surface.fadingMarks() == 0);
}

TEST_CASE("The SEABOARD page draws the body art once, with a light line on the centre of each sharp cell")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    auto& surface = page.surface();
    const auto origin = surface.getParentComponent()->getPosition().toFloat();
    const auto field = surface.fieldBounds();
    const auto lineAt = [&](int note)
    {
        return juce::Point<int>(juce::roundToInt(origin.x + surface.cellBounds(note).getCentreX()),
                                juce::roundToInt(origin.y + field.getY() + field.getHeight() * 0.3f));
    };

    const auto first = page.createComponentSnapshot(page.getLocalBounds(), true, 1.0f);
    CHECK(page.instrumentPaints() == 1);
    // The art and the hit cells share their centres, so each sharp keywave carries a light line and no natural one does.
    for (auto note = surface.firstNote(); note <= surface.lastNote(); ++note)
    {
        const auto at = lineAt(note);
        CHECK((first.getPixelAt(at.x, at.y).getARGB() == tokens::colour::secondaryInk) == PianoKeyboard::isBlackKey(note));
    }
    // The page behind the body has the window color.
    CHECK(first.getPixelAt(4, 4).getARGB() == tokens::colour::window);

    // A feedback change draws only the marks. The body art stays in its cached image.
    PianoNoteFeedback note;
    note.note = 60;
    note.voice = 2;
    note.strike = 100;
    note.press = 127;
    note.slide = 64;
    page.setPianoFeedback({ note });
    const auto second = page.createComponentSnapshot(page.getLocalBounds(), true, 1.0f);
    CHECK(page.instrumentPaints() == 1);
    const auto light = origin + *surface.feedbackPosition(0);
    const auto glow = juce::Point<int>(juce::roundToInt(light.x + tokens::size::seaboardLightDiameter * 0.75f),
                                       juce::roundToInt(light.y));
    CHECK(second.getPixelAt(glow.x, glow.y).getGreen() > first.getPixelAt(glow.x, glow.y).getGreen());

    // A surface that refuses input dims its light lines.
    SeaboardPageModel model;
    model.pianoEnabled = false;
    page.setModel(model);
    const auto dimmed = page.createComponentSnapshot(page.getLocalBounds(), true, 1.0f);
    CHECK(page.instrumentPaints() == 2);
    const auto sharp = lineAt(49);
    CHECK(dimmed.getPixelAt(sharp.x, sharp.y).getARGB() == tokens::colour::caption);
}

namespace
{
juce::Rectangle<int> pageBounds(const tokens::canvas::Bounds& bounds)
{
    const auto& stage = tokens::canvas::seaboard::stage;
    return { bounds.x - stage.x, bounds.y - stage.y, bounds.width, bounds.height };
}
} // namespace

TEST_CASE("Seaboard Keys supports keyboard choice and survives view changes in both minimum-size profiles")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto profile : { ShellProfile::Desktop, ShellProfile::Plugin })
    {
        SeaboardPage page;
        juce::Component other;
        AppShell shell;
        shell.setProfile(profile);
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSelectedTab(EditorTab::Seaboard);
        shell.setSize(juce::roundToInt(tokens::canvas::width * tokens::canvas::minimumScale),
                      juce::roundToInt(tokens::canvas::height * tokens::canvas::minimumScale));
        shell.setPage(&page, "SEABOARD");
        page.setPerformCallback([&] { shell.setPage(&other, "PERFORM"); });
        page.tuningButton().setActionCallback([](const AudioMidiAction&) {});
        auto& keys = page.keysSelector();
        CHECK(page.appearance() == SeaboardAppearance::Dark);
        const auto traverser = page.createKeyboardFocusTraverser();
        REQUIRE(traverser != nullptr);
        const auto focusable = traverser->getAllComponents(&page);
        const auto entry = std::find_if(focusable.begin(), focusable.end(), [&](auto* item) { return keys.isParentOf(item); });
        REQUIRE(entry != focusable.end());
        CHECK_FALSE((*entry)->getMouseClickGrabsKeyboardFocus());
        auto handler = (*entry)->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getTitle() == "Keys");
        REQUIRE(handler->getValueInterface() != nullptr);
        CHECK(handler->getValueInterface()->getCurrentValueAsString() == "Dark");
        CHECK(keys.keyPressed(key(juce::KeyPress::rightKey)));
        CHECK(page.appearance() == SeaboardAppearance::Contrast);
        CHECK(handler->getValueInterface()->getCurrentValueAsString() == "Contrast");
        CHECK(keys.getBounds() == pageBounds(tokens::canvas::seaboard::keys));
        CHECK(shell.getLocalBounds().contains(shell.getLocalArea(&keys, keys.getLocalBounds())));
        CHECK_FALSE(keys.getBounds().intersects(page.surface().getParentComponent()->getBounds()));

        CHECK(page.viewSwitch().keyPressed(key(juce::KeyPress::rightKey)));
        REQUIRE(shell.page() == &other);
        shell.setPage(&page, "SEABOARD");
        page.setModel({});
        page.setPresets({ {}, {}, "New preset" });
        page.stepOctave(1);
        CHECK(page.appearance() == SeaboardAppearance::Contrast);
        CHECK(keys.model().value == 1.0);
        CHECK(keys.keyPressed(key(juce::KeyPress::leftKey)));
        CHECK(page.appearance() == SeaboardAppearance::Dark);
        shell.setPage(nullptr, {});
    }
}

TEST_CASE("Seaboard Contrast keeps the curved shoulders, ribbons and held gestures")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    SeaboardPage page;
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    auto& surface = page.surface();
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&](const auto& action) { actions.push_back(action); });
    const auto start = surface.cellBounds(60).getCentre();
    surface.mouseDown(timedEvent(surface, start, start, 1000, false));
    const auto before = page.createComponentSnapshot(page.getLocalBounds());
    const auto paints = page.instrumentPaints();
    auto* strip = page.keysSelector().getChildComponent(0);
    REQUIRE(strip != nullptr);
    const auto option = strip->getLocalBounds().toFloat().removeFromRight(strip->getWidth() * 0.5f).getCentre();
    strip->mouseDown(timedEvent(*strip, option, option, 1001, false));
    REQUIRE(actions.size() == 1);
    CHECK(surface.isNoteDown(60));
    const auto contrast = page.createComponentSnapshot(page.getLocalBounds());
    CHECK(page.instrumentPaints() == paints + 1);
    const auto origin = surface.getParentComponent()->getPosition();
    const auto field = surface.fieldBounds().toNearestInt().translated(origin.x, origin.y);
    const auto shoulder = field.getCentreY();
    for (int note = surface.firstNote(); note <= surface.lastNote(); ++note)
    {
        CAPTURE(note);
        const auto centre = surface.cellBounds(note).getCentre();
        CHECK(surface.noteAt(centre) == note);
        const auto x = origin.x + juce::roundToInt(centre.x);
        const auto lower = shoulder + field.getHeight() / 4;
        const auto upper = shoulder - field.getHeight() / 4;
        for (const auto ribbon : { surface.upperRibbon(), surface.lowerRibbon() })
        {
            const auto y = origin.y + juce::roundToInt(ribbon.getCentreY());
            CHECK(contrast.getPixelAt(x, y) == before.getPixelAt(x, y));
        }
        if (PianoKeyboard::isBlackKey(note))
        {
            CHECK(contrast.getPixelAt(x, upper) == before.getPixelAt(x, upper));
            // The shadow runs left of the ridge, bends under its shoulder and ends below the light line.
            for (const auto& image : { before, contrast })
            {
                const auto shade = [&](int dx, int y) { return image.getPixelAt(x + dx, y).getRed(); };
                CHECK(shade(-38, upper) < shade(-12, upper));
                CHECK(shade(-20, shoulder + 10) < shade(14, shoulder + 10));
                CHECK(shade(0, lower) < shade(-38, lower));
            }
        }
        else
        {
            const auto crest = contrast.getPixelAt(x, lower).getRed();
            CHECK(crest > before.getPixelAt(x, lower).getRed() + 20);
            const auto fade = contrast.getPixelAt(x, field.getBottom() - 8).getRed();
            CHECK(fade < crest);
            CHECK(fade > contrast.getPixelAt(x, field.getBottom() + 16).getRed());
        }
    }
    const auto next = start.translated(surface.cellBounds(60).getWidth() * 2.0f, 0.0f);
    surface.mouseDrag(timedEvent(surface, next, start, 1100, true));
    REQUIRE(actions.size() >= 2);
    CHECK(actions.back().note == 60);
    CHECK(actions.back().glide == doctest::Approx(2.0));
    surface.mouseUp(timedEvent(surface, next, start, 1200, true));
    CHECK(countPhase(actions, PianoGesturePhase::Start) == 1);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 1);

    PianoNoteFeedback feedback;
    feedback.note = 60;
    feedback.press = 80;
    page.setPianoFeedback({ feedback });
    page.createComponentSnapshot(page.getLocalBounds());
    CHECK(page.instrumentPaints() == paints + 1);
}

TEST_CASE("Seaboard Contrast keeps tuning labels and pressure rings visible across the keywaves")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    SeaboardPage page;
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    page.setAppearance(SeaboardAppearance::Contrast);
    const auto plain = page.createComponentSnapshot(page.getLocalBounds());
    auto model = page.model();
    model.keyCents = { -50, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    page.setModel(model);
    const auto labelled = page.createComponentSnapshot(page.getLocalBounds());
    auto& surface = page.surface();
    const auto origin = surface.getParentComponent()->getPosition();
    const auto top = juce::roundToInt(surface.fieldBounds().getY() + tokens::size::trackWidth) + tokens::space::xs;
    for (int note : { 60, 61 })
    {
        const auto label = surface.cellBounds(note).withY(static_cast<float>(top))
                               .withHeight(static_cast<float>(tokens::type::caption.lineHeight))
                               .getSmallestIntegerContainer().translated(origin.x, origin.y);
        auto visible = 0;
        for (int y = label.getY(); y < label.getBottom(); ++y)
            for (int x = label.getX(); x < label.getRight(); ++x)
            {
                const auto a = plain.getPixelAt(x, y).getBrightness();
                const auto b = labelled.getPixelAt(x, y).getBrightness();
                if (b > a + 0.3f)
                    ++visible;
            }
        CHECK(visible > 20);
    }

    PianoNoteFeedback feedback;
    feedback.note = 60;
    feedback.slide = 40;
    for (const auto glide : { 0.0, 1.0 })
    {
        feedback.glide = glide;
        feedback.press = 20;
        page.setPianoFeedback({ feedback });
        const auto low = page.createComponentSnapshot(page.getLocalBounds());
        const auto centre = origin.toFloat() + *surface.feedbackPosition(0);
        feedback.press = 127;
        page.setPianoFeedback({ feedback });
        const auto high = page.createComponentSnapshot(page.getLocalBounds());
        const auto radius = tokens::size::seaboardPressDiameter * 0.5f;
        auto bright = 0;
        for (int i = 0; i < 24; ++i)
        {
            const auto at = centre.getPointOnCircumference(radius, juce::MathConstants<float>::twoPi * i / 24.0f).toInt();
            if (high.getPixelAt(at.x, at.y).getBlue() > low.getPixelAt(at.x, at.y).getBlue() + 40)
                ++bright;
        }
        CHECK(bright >= 16);
    }
}

TEST_CASE("The SEABOARD page puts the chevrons in the bezels and moves the range by octaves to each limit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);

    CHECK(page.surface().getParentComponent()->getBounds() == pageBounds(tokens::canvas::seaboard::surface));
    CHECK(page.octaveDown().getBounds() == pageBounds(tokens::canvas::seaboard::octaveDown));
    CHECK(page.octaveUp().getBounds() == pageBounds(tokens::canvas::seaboard::octaveUp));
    const auto body = pageBounds(tokens::canvas::seaboard::body);
    for (auto* chevron : { &page.octaveDown(), &page.octaveUp() })
    {
        // Each chevron sits on the body, outside the playing surface, so it never takes a touch from a note.
        CHECK(body.contains(chevron->getBounds()));
        CHECK_FALSE(chevron->getBounds().intersects(page.surface().getParentComponent()->getBounds()));
    }

    // The chevrons have the names of the layout contract, and their help gives the range.
    CHECK(page.octaveDown().getTitle() == "Octave down");
    CHECK(page.octaveUp().getTitle() == "Octave up");
    REQUIRE(page.octaveDown().helpModel().has_value());
    CHECK(page.octaveDown().helpModel()->value == juce::String("C2 - C4"));
    CHECK(page.surface().getTitle() == "Seaboard Block");

    // A held note ends once before the range moves.
    CHECK(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 1);
    page.octaveUp().press();
    CHECK(page.firstNote() == 60);
    REQUIRE(actions.size() == 2);
    CHECK(actions.back().phase == PianoGesturePhase::End);
    REQUIRE(page.octaveUp().helpModel().has_value());
    CHECK(page.octaveUp().helpModel()->value == juce::String("C3 - C5"));

    // The range stops at C-2 and at C8, and the chevron at each limit is disabled.
    page.stepOctave(-10);
    CHECK(page.firstNote() == seaboardLowestFirstNote);
    CHECK_FALSE(page.octaveDown().model().enabled);
    CHECK(page.octaveUp().model().enabled);
    page.stepOctave(20);
    CHECK(page.firstNote() == seaboardHighestFirstNote);
    CHECK_FALSE(page.octaveUp().model().enabled);
    CHECK(actions.size() == 2);
}

TEST_CASE("A click or Return on a SEABOARD chevron moves the played notes by 12 semitones and keeps hardware notes")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    solstice::test::PointerHost host(page, true);
    auto& surface = page.surface();
    const auto key = surface.cellBounds(surface.firstNote() + 4).getCentre();
    const auto play = [&]
    {
        actions.clear();
        REQUIRE(host.send(surface, key, true));
        REQUIRE(host.send(surface, key, false));
        REQUIRE_FALSE(actions.empty());
        CHECK(actions.front().phase == PianoGesturePhase::Start);
        return actions.front().note;
    };
    const auto clickChevron = [&](IconButton& chevron)
    {
        const auto centre = chevron.getLocalBounds().getCentre().toFloat();
        // The pointer reaches the chevron through the page, so no layer above it takes the click.
        CHECK(page.getComponentAt(page.getLocalPoint(&chevron, centre).roundToInt()) == &chevron);
        REQUIRE(host.send(chevron, centre, true));
        REQUIRE(host.send(chevron, centre, false));
    };

    const auto low = play();
    CHECK(low == 52);

    // A hardware note stays in the feedback through each octave change.
    PianoNoteFeedback external;
    external.note = 64;
    external.input = PianoInput::External;
    external.press = 90;
    page.setPianoFeedback({ external });

    clickChevron(page.octaveUp());
    CHECK(page.firstNote() == 60);
    CHECK(play() == low + 12);
    clickChevron(page.octaveDown());
    clickChevron(page.octaveDown());
    CHECK(page.firstNote() == 36);
    CHECK(play() == low - 12);
    REQUIRE(surface.feedback().size() == 1);
    CHECK(surface.feedback().front() == external);

    // Tab goes from the surface to Octave up, and Return on it moves the range once.
    solstice::test::focus(surface);
    surface.moveKeyboardFocusToSibling(true);
    REQUIRE(solstice::test::focusedComponent() == &page.octaveUp());
    REQUIRE(host.pressKey(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(page.firstNote() == 48);

    // A held local note ends once when a chevron moves the range.
    actions.clear();
    CHECK(surface.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    clickChevron(page.octaveUp());
    CHECK(page.firstNote() == 60);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 1);
    CHECK(surface.gestureCount() == 0);
    CHECK(surface.feedback().front() == external);

    // At the top limit the chevron is disabled and a click changes nothing.
    page.stepOctave(10);
    CHECK(page.firstNote() == seaboardHighestFirstNote);
    clickChevron(page.octaveUp());
    CHECK(page.firstNote() == seaboardHighestFirstNote);
}

TEST_CASE("The SEABOARD page dims an unavailable surface and ends its notes once when it leaves its parent")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component parent;
    SeaboardPage page;
    parent.addAndMakeVisible(page);
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);

    CHECK(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    parent.removeChildComponent(&page);
    REQUIRE(actions.size() == 2);
    CHECK(actions.back().phase == PianoGesturePhase::End);
    CHECK(page.surface().gestureCount() == 0);

    // While the engine loads, the surface refuses notes and its help gives the reason.
    SeaboardPageModel model;
    model.pianoEnabled = false;
    model.pianoStatus = "Waiting for VST3...";
    model.pianoNotices.push_back({ HelpNoticeKind::DisabledDependency, "Waiting for VST3...", "Wait for VST3 Ready." });
    page.setModel(model);
    CHECK_FALSE(page.surface().isEnabled());
    CHECK(page.surface().model().keyboard.statusCaption == "Waiting for VST3...");
    CHECK(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(actions.size() == 2);
    CHECK(page.surface().getDescription().contains("Waiting for VST3..."));
}

TEST_CASE("The SEABOARD preset selector shows the open preset and ends the local notes before a load")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    std::vector<PianoGestureAction> actions;
    std::vector<std::string> loads;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setPresetCallback([&loads](const LoadPreset& action) { loads.push_back(action.id); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);

    // Only the box shows. It is centred over the body and does not touch it.
    auto& selector = page.presetSelector();
    const auto box = selector.getParentComponent()->getBounds();
    const auto body = pageBounds(tokens::canvas::seaboard::body);
    CHECK(box == pageBounds(tokens::canvas::seaboard::presets));
    CHECK(box.getCentreX() == body.getCentreX());
    CHECK(box.getBottom() < body.getY());
    CHECK(selector.getTitle() == "Preset");
    REQUIRE(selector.helpModel().has_value());
    CHECK(selector.helpModel()->title == "Preset");

    // Without a list, the box shows the open preset and takes no choice.
    CHECK(selector.shownText() == "init MPE");
    CHECK_FALSE(selector.model().enabled);

    SeaboardPresetsModel presets;
    presets.rows = { { "a", "Glass Keys", PresetKind::Mpe }, { "b", "Warm Pad", PresetKind::Standard }, { "c", "Bright Lead" } };
    presets.loadedId = "b";
    page.setPresets(presets);
    CHECK(selector.model().enabled);
    CHECK(selector.choices().size() == 3);
    CHECK(selector.selectedIndex() == 1);
    CHECK(selector.shownText() == "Warm Pad");
    // The rows carry the type icons of the preset browser. A row with no known type has no icon.
    REQUIRE(selector.choices()[0].marker.has_value());
    CHECK(selector.choices()[0].marker->icon == presetKindMarker(PresetKind::Mpe).icon);
    CHECK(selector.choices()[0].marker->colour == presetKindMarker(PresetKind::Mpe).colour);
    REQUIRE(selector.choices()[1].marker.has_value());
    CHECK(selector.choices()[1].marker->icon == Icon::StandardKeys);
    CHECK_FALSE(selector.choices()[2].marker.has_value());
    // The closed box keeps room for the icon of the open preset before its name.
    juce::Component* closed = nullptr;
    for (auto* child : selector.getChildren())
        if (dynamic_cast<juce::ComboBox*>(child) != nullptr)
            closed = child;
    REQUIRE(closed != nullptr);
    CHECK(static_cast<bool>(closed->getProperties()[property::leadingIcon]));

    // A preset that is not in the list shows its name and selects no row.
    presets.loadedId.clear();
    presets.name = "New Sound";
    page.setPresets(presets);
    CHECK(selector.selectedIndex() == -1);
    CHECK(selector.shownText() == "New Sound");
    CHECK_FALSE(static_cast<bool>(closed->getProperties()[property::leadingIcon]));

    // A choice ends the held note once and then asks for the load. The box shows the open preset until the editor
    // sends the new one.
    presets.loadedId = "b";
    page.setPresets(presets);
    CHECK(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(selector.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 2);
    CHECK(actions.back().phase == PianoGesturePhase::End);
    CHECK(loads == std::vector<std::string> { "c" });
    CHECK(selector.selectedIndex() == 1);

    // The menu opens under the box with the width of the box. A choice in the menu asks for its load.
    selector.showMenu();
    auto* menu = selector.openMenu();
    REQUIRE(menu != nullptr);
    CHECK(menu->getBounds()
          == box.withY(box.getBottom()).withHeight(3 * tokens::editor::menuRowHeight + 2 * tokens::space::xs));
    CHECK(menu->selectedIndex() == 1);
    // A screen reader names the type of each row, as on a preset browser row.
    CHECK(menu->choice(0).getDescription().startsWith("MPE preset"));
    CHECK(menu->choice(1).getDescription().startsWith("Standard preset"));
    CHECK(menu->choice(2).getDescription() == closed->getDescription());
    CHECK(static_cast<juce::Component&>(menu->choice(0)).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(selector.openMenu() == nullptr);
    CHECK(loads == std::vector<std::string> { "c", "a" });
}

TEST_CASE("Maqam labels show on the existing piano keys and Seaboard keywaves without new targets")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::array<int, 12> cRast { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 };
    CHECK(PianoKeyboard::centsLabel(-50) == juce::String(juce::CharPointer_UTF8("\xe2\x88\x92" "50\xc2\xa2")));
    CHECK(PianoKeyboard::centsSpoken(-50) == "minus 50 cents");
    CHECK(PianoKeyboard::keyCentsOf(cRast, 64) == -50);
    CHECK(PianoKeyboard::keyCentsOf(cRast, 59) == -50);
    CHECK(PianoKeyboard::keyCentsOf(cRast, 61) == 0);

    PianoKeyboard piano;
    std::vector<PianoGestureAction> actions;
    piano.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    PianoKeyboardModel model;
    model.id = "piano";
    model.label = "Piano";
    piano.setModel(model);
    piano.setSize(1420, piano.preferredHeight());
    piano.setVisible(true);
    const auto offHeight = piano.preferredHeight();
    const auto offKey = piano.keyBounds(64);
    const auto offPixels = piano.createComponentSnapshot(piano.getLocalBounds());

    // The label line sits above the keys. The keys keep their size, and the line is not a target.
    model.keyCents = cRast;
    piano.setModel(model);
    piano.setSize(1420, piano.preferredHeight());
    const auto line = tokens::type::caption.lineHeight;
    CHECK(piano.preferredHeight() == offHeight + line);
    CHECK(piano.keyBounds(64) == offKey.translated(0.0f, static_cast<float>(line)));
    CHECK_FALSE(piano.raisedRow().isVisible());
    CHECK(piano.getNumChildComponents() == 1);
    const juce::Point<float> label { piano.keyBounds(64).getCentreX(), piano.keyBounds(64).getY() - line * 0.5f };
    CHECK(piano.noteAt(label) == -1);
    piano.mouseDown(mouseEvent(piano, label, label));
    CHECK(actions.empty());

    // The key says its offset. A key outside the profile keeps its usual name.
    piano.setSelectedNote(64);
    CHECK(piano.announcement() == "E3, minus 50 cents, note 64");
    piano.setSelectedNote(61);
    CHECK(piano.announcement() == "C#3, note 61");
    piano.setSelectedNote(59);
    CHECK(piano.announcement() == "B2, minus 50 cents, note 59");

    // All zero gives the same size and pixels as before.
    model.keyCents = {};
    piano.setModel(model);
    piano.setSize(1420, piano.preferredHeight());
    piano.setSelectedNote(60);
    CHECK(piano.preferredHeight() == offHeight);
    CHECK(piano.keyBounds(64) == offKey);
    const auto again = piano.createComponentSnapshot(piano.getLocalBounds());
    juce::Image::BitmapData before(offPixels, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData after(again, juce::Image::BitmapData::readOnly);
    auto same = offPixels.getBounds() == again.getBounds();
    for (int y = 0; same && y < offPixels.getHeight(); ++y)
        for (int x = 0; same && x < offPixels.getWidth(); ++x)
            same = before.getPixelColour(x, y) == after.getPixelColour(x, y);
    CHECK(same);

    // The Seaboard keywaves keep their cells and say the offset of the selected keywave.
    SeaboardSurface surface;
    surface.setSize(1200, 588);
    MpePianoModel seaboard;
    seaboard.keyboard.label = "Seaboard Block";
    surface.setModel(seaboard);
    const auto cell = surface.cellBounds(64);
    seaboard.keyboard.keyCents = cRast;
    surface.setModel(seaboard);
    CHECK(surface.cellBounds(64) == cell);
    CHECK(surface.getNumChildComponents() == 0);
    surface.setSelectedNote(64);
    CHECK(surface.announcement().contains("E3, minus 50 cents, note 64"));
    surface.setSelectedNote(65);
    CHECK(surface.announcement().contains("F3, note 65"));
}

TEST_CASE("The piano +50 cent row keeps the keys and plays a raised note beside its ordinary key")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard piano;
    std::vector<PianoGestureAction> actions;
    piano.setGestureCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    bool spaceDown = true;
    piano.raisedRow().setSpaceKeyState([&spaceDown] { return spaceDown; });
    PianoKeyboardModel model;
    model.id = "piano";
    model.label = "Piano";
    piano.setModel(model);
    piano.setSize(1420, piano.preferredHeight());
    piano.setVisible(true);
    const auto offHeight = piano.preferredHeight();
    const auto offKey = piano.keyBounds(60);
    const auto offPixels = piano.createComponentSnapshot(piano.getLocalBounds());
    CHECK_FALSE(piano.raisedRow().isVisible());

    model.quarterTones = true;
    piano.setModel(model);
    piano.setSize(1420, piano.preferredHeight());
    auto& row = piano.raisedRow();
    const auto rowHeight = tokens::type::status.lineHeight + tokens::size::quarterToneRowHeight + tokens::space::xs;
    REQUIRE(row.isVisible());
    CHECK(piano.preferredHeight() == offHeight + rowHeight);
    // The keys keep their size and move down under the row.
    CHECK(piano.keyBounds(60) == offKey.translated(0.0f, static_cast<float>(rowHeight)));
    CHECK(row.getBottom() < juce::roundToInt(piano.keyBounds(60).getY()));
    // The C3 cell sits between the C3 and C#3 keys.
    CHECK(row.cellBounds(60).getX() == doctest::Approx(piano.keyBounds(60).getCentreX()));
    CHECK(row.cellBounds(60).getRight() == doctest::Approx(piano.keyBounds(61).getCentreX()));
    // The label covers no target.
    REQUIRE_FALSE(row.model().captionBounds.isEmpty());
    for (const auto& cell : row.model().cells)
        CHECK_FALSE(cell.bounds.intersects(row.model().captionBounds));
    CHECK(row.getTitle() == "Piano +50 cents");
    CHECK(row.getWantsKeyboardFocus());
    CHECK_FALSE(row.getMouseClickGrabsKeyboardFocus());

    // The ordinary key and its raised neighbour play together and end alone.
    const auto point = piano.keyBounds(60).getCentre().withY(piano.keyBounds(60).getBottom() - 4.0f);
    piano.mouseDown(mouseEvent(piano, point, point));
    row.setSelectedNote(60);
    CHECK(row.keyPressed(key(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].note == 60);
    CHECK_FALSE(actions[0].quarterTone);
    CHECK(actions[1].note == 60);
    CHECK(actions[1].quarterTone);
    CHECK(actions[1].id == "piano.quarterTones");
    CHECK(actions[0].pointer != actions[1].pointer);
    piano.mouseUp(mouseEvent(piano, point, point));
    REQUIRE(actions.size() == 3);
    CHECK(actions[2].phase == PianoGesturePhase::End);
    CHECK_FALSE(actions[2].quarterTone);
    CHECK(row.gestureCount() == 1);

    // Each feedback note shows only on its own row.
    PianoNoteFeedback ordinary;
    ordinary.note = 60;
    ordinary.voice = 2;
    auto raised = ordinary;
    raised.voice = 3;
    raised.quarterTone = true;
    piano.setFeedback({ ordinary, raised });
    CHECK(piano.feedbackBounds(0).getWidth() == doctest::Approx(piano.keyBounds(60).getWidth() - tokens::size::hairline));
    CHECK(piano.feedbackBounds(1).isEmpty());
    CHECK(row.feedback().size() == 2);

    // The row keys move as on the keys. Space up ends the raised note.
    spaceDown = false;
    row.keyStateChanged(false);
    REQUIRE(actions.size() == 4);
    CHECK(actions[3].phase == PianoGesturePhase::End);
    CHECK(actions[3].quarterTone);
    CHECK(row.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(row.selectedNote() == 72);
    CHECK(row.keyPressed(key(juce::KeyPress::leftKey)));
    CHECK(row.selectedNote() == 71);

    // Quarter tones off hides the row, ends its held note, and gives the same pixels as before.
    spaceDown = true;
    CHECK(row.keyPressed(key(juce::KeyPress::spaceKey)));
    model.quarterTones = false;
    piano.setFeedback({});
    piano.setModel(model);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 3);
    CHECK(row.gestureCount() == 0);
    CHECK_FALSE(row.isVisible());
    piano.setSize(1420, piano.preferredHeight());
    CHECK(piano.preferredHeight() == offHeight);
    CHECK(piano.keyBounds(60) == offKey);
    const auto again = piano.createComponentSnapshot(piano.getLocalBounds());
    REQUIRE(again.getBounds() == offPixels.getBounds());
    bool same = true;
    for (int y = 0; y < again.getHeight() && same; ++y)
        for (int x = 0; x < again.getWidth() && same; ++x)
            same = again.getPixelAt(x, y) == offPixels.getPixelAt(x, y);
    CHECK(same);
}

TEST_CASE("The SEABOARD +50 cent strip sits under the body, follows the range, and ends its notes")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    auto& strip = page.quarterToneStrip();
    auto& surface = page.surface();
    const auto surfaceBounds = surface.getParentComponent()->getBounds();
    CHECK_FALSE(strip.isVisible());

    SeaboardPageModel model;
    model.quarterTones = true;
    page.setModel(model);
    REQUIRE(strip.isVisible());
    CHECK(strip.getBounds() == pageBounds(tokens::canvas::seaboard::quarterTones));
    // The body, the surface, and the ribbons keep their place. The strip takes no space from them.
    CHECK(surface.getParentComponent()->getBounds() == surfaceBounds);
    CHECK_FALSE(strip.getBounds().intersects(pageBounds(tokens::canvas::seaboard::body)));
    REQUIRE(strip.model().cells.size() == static_cast<std::size_t>(seaboardNoteCount));
    CHECK(strip.model().cells.front().note == surface.firstNote());
    const auto centre = page.getLocalPoint(&surface, surface.cellBounds(60).getCentre()).x;
    CHECK(page.getLocalPoint(&strip, strip.cellBounds(60).getPosition()).x == doctest::Approx(centre));
    CHECK(strip.cellBounds(60).getWidth() == doctest::Approx(surface.cellBounds(60).getWidth()));
    REQUIRE_FALSE(strip.model().captionBounds.isEmpty());
    for (const auto& item : strip.model().cells)
        CHECK_FALSE(item.bounds.intersects(strip.model().captionBounds));

    // A keywave and the strip cell above its pitch play together. A click on the strip keeps the surface focus.
    CHECK(surface.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    const auto cell = strip.cellBounds(60).getCentre();
    strip.mouseDown(mouseEvent(strip, cell, cell));
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].note == 60);
    CHECK_FALSE(actions[0].quarterTone);
    CHECK(actions[1].note == 60);
    CHECK(actions[1].quarterTone);
    CHECK(actions[1].id == "seaboard.quarterTones");
    strip.mouseUp(mouseEvent(strip, cell, cell));
    CHECK(surface.gestureCount() == 1);
    CHECK(strip.gestureCount() == 0);

    // An octave change ends each local note once, and the strip follows the new range.
    strip.mouseDown(mouseEvent(strip, cell, cell));
    actions.clear();
    page.stepOctave(1);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 2);
    CHECK(strip.model().cells.front().note == 60);
    CHECK(strip.gestureCount() == 0);

    // The strip shows only raised feedback. The surface shows only ordinary feedback.
    PianoNoteFeedback raised;
    raised.note = 64;
    raised.quarterTone = true;
    page.setPianoFeedback({ raised });
    CHECK_FALSE(surface.feedbackPosition(0).has_value());

    // Quarter tones off hides the strip and ends its held note.
    strip.mouseDown(mouseEvent(strip, cell, cell));
    actions.clear();
    model.quarterTones = false;
    page.setModel(model);
    CHECK_FALSE(strip.isVisible());
    CHECK(countPhase(actions, PianoGesturePhase::End) == 1);
    CHECK(strip.gestureCount() == 0);
    CHECK(surface.getParentComponent()->getBounds() == surfaceBounds);
}

TEST_CASE("Two touches play a keywave and its +50 cent cell together, and Tab reaches each +50 cent row")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SeaboardPage page;
    std::vector<PianoGestureAction> actions;
    page.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    page.setSize(tokens::canvas::seaboard::stage.width, tokens::canvas::seaboard::stage.height);
    SeaboardPageModel model;
    model.quarterTones = true;
    page.setModel(model);
    solstice::test::PointerHost host(page, true);
    auto& surface = page.surface();
    auto& strip = page.quarterToneStrip();
    const auto touch = [&](juce::Component& target, juce::Point<float> point, bool down, int index)
    {
        REQUIRE(host.touch(target, point, down, index));
    };
    const auto keywave = surface.cellBounds(60).getCentre();
    const auto cell = strip.cellBounds(60).getCentre();

    touch(surface, keywave, true, 0);
    REQUIRE(solstice::test::focusedComponent() == &surface);
    touch(strip, cell, true, 1);
    REQUIRE(actions.size() == 2);
    CHECK_FALSE(actions[0].quarterTone);
    CHECK(actions[1].quarterTone);
    CHECK(actions[0].note == actions[1].note);
    CHECK(actions[0].pointer != actions[1].pointer);
    // The strip does not take the focus, so the held keywave continues.
    CHECK(solstice::test::focusedComponent() == &surface);
    CHECK(surface.gestureCount() == 1);
    CHECK(strip.gestureCount() == 1);

    touch(surface, keywave, false, 0);
    CHECK(surface.gestureCount() == 0);
    CHECK(strip.gestureCount() == 1);
    touch(strip, cell, false, 1);
    CHECK(strip.gestureCount() == 0);
    CHECK(countPhase(actions, PianoGesturePhase::End) == 2);

    // Tab moves from Octave up to the strip, and Space plays the selected raised note.
    solstice::test::focus(page.octaveUp());
    page.octaveUp().moveKeyboardFocusToSibling(true);
    REQUIRE(solstice::test::focusedComponent() == &strip);
    actions.clear();
    REQUIRE(host.pressKey(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].quarterTone);
    page.releaseNotes();

    // On the piano, Tab moves from the keys to their +50 cent row.
    PianoKeyboard piano;
    PianoKeyboardModel pianoModel;
    pianoModel.quarterTones = true;
    piano.setModel(pianoModel);
    piano.setSize(1420, piano.preferredHeight());
    solstice::test::PointerHost pianoHost(piano, true);
    solstice::test::focus(piano);
    REQUIRE(solstice::test::focusedComponent() == &piano);
    piano.moveKeyboardFocusToSibling(true);
    CHECK(solstice::test::focusedComponent() == &piano.raisedRow());
}
