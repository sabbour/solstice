#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "components/PianoKeyboard.h"
#include "components/RoutingGraph.h"
#include "components/XyPad.h"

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
