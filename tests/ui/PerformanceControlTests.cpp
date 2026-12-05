#include <doctest/doctest.h>

#include "components/PianoKeyboard.h"
#include "components/RoutingGraph.h"
#include "components/XyPad.h"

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

TEST_CASE("Piano keys send note on and note off for the mouse and Space")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeyboard keyboard;
    std::vector<NoteEvent> events;
    PianoKeyboardModel model;
    model.id = "piano";
    keyboard.setModel(model);
    keyboard.setEventCallback([&events](const NoteEvent& event) { events.push_back(event); });
    keyboard.setSize(710, keyboard.preferredHeight());

    const auto e3 = keyboard.keyBounds(64).getCentre();
    const auto f3 = keyboard.keyBounds(65).getCentre();
    keyboard.mouseDown(mouseEvent(keyboard, e3, e3));
    keyboard.mouseDrag(mouseEvent(keyboard, f3, e3, true));
    keyboard.mouseUp(mouseEvent(keyboard, f3, e3, true));

    REQUIRE(events.size() == 4);
    CHECK(events[0].action == NoteAction::NoteOn);
    CHECK(events[0].note == 64);
    CHECK(events[0].id == "piano");
    CHECK(events[1].action == NoteAction::NoteOff);
    CHECK(events[1].note == 64);
    CHECK(events[2].action == NoteAction::NoteOn);
    CHECK(events[2].note == 65);
    CHECK(events[3].action == NoteAction::NoteOff);
    CHECK(keyboard.selectedNote() == 65);

    events.clear();
    CHECK(keyboard.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(keyboard.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(keyboard.selectedNote() == 78);
    CHECK(keyboard.announcement() == "F#4, note 78");
    CHECK(keyboard.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(keyboard.keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(keyboard.isNoteDown(78));
    keyboard.keyStateChanged(false);

    REQUIRE(events.size() == 2);
    CHECK(events[0].action == NoteAction::NoteOn);
    CHECK(events[0].note == 78);
    CHECK(events[1].action == NoteAction::NoteOff);
    CHECK_FALSE(keyboard.isNoteDown(78));

    // A key that is down when the model refuses input gets its NoteOff.
    events.clear();
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));
    model.enabled = false;
    keyboard.setModel(model);
    keyboard.keyPressed(key(juce::KeyPress::spaceKey));

    REQUIRE(events.size() == 2);
    CHECK(events[1].action == NoteAction::NoteOff);
    CHECK(events[1].note == 78);
}
