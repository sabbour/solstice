#include <doctest/doctest.h>

#include "components/Checkbox.h"
#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/Knob.h"
#include "components/NumberEditor.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "components/Tooltip.h"
#include "components/VerticalSlider.h"
#include "theme/SolsticeTheme.h"

#include <vector>

namespace
{
using namespace solstice::ui;

ControlModel knobModel()
{
    ControlModel model;
    model.id = "Filter 1 Cutoff";
    model.label = "Cutoff";
    model.value = 0.4;
    model.minimum = 0.0;
    model.maximum = 1.0;
    model.defaultValue = 0.5;
    return model;
}

struct Recorder
{
    std::vector<ControlEvent> events;

    ControlEventCallback callback()
    {
        return [this](const ControlEvent& event) { events.push_back(event); };
    }

    std::vector<ControlGesture> gestures() const
    {
        std::vector<ControlGesture> result;
        for (const auto& event : events)
            result.push_back(event.gesture);
        return result;
    }
};

juce::Component* firstFocusable(juce::Component& component)
{
    if (component.getWantsKeyboardFocus())
        return &component;

    for (auto* child : component.getChildren())
        if (auto* match = firstFocusable(*child))
            return match;

    return nullptr;
}

template <typename Inner>
Inner& inner(juce::Component& primitive)
{
    auto* match = dynamic_cast<Inner*>(firstFocusable(primitive));
    REQUIRE(match != nullptr);
    return *match;
}

juce::MouseEvent mouseEvent(juce::Component& component,
                            juce::Point<float> position,
                            juce::Point<float> downPosition,
                            int clicks = 1,
                            bool dragged = false,
                            juce::ModifierKeys modifiers = juce::ModifierKeys::leftButtonModifier)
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
             downPosition,
             now,
             clicks,
             dragged };
}

// The knob drags up by 11 px per tenth of the range: 110 px cover the full range.
void dragUp(juce::Slider& slider, std::initializer_list<float> offsets, bool release = true)
{
    const auto start = slider.getLocalBounds().getCentre().toFloat();
    slider.mouseDown(mouseEvent(slider, start, start));

    for (const auto offset : offsets)
        slider.mouseDrag(mouseEvent(slider, start.translated(0.0f, -offset), start, 1, true));

    if (release)
        slider.mouseUp(mouseEvent(slider, start.translated(0.0f, -*std::prev(offsets.end())), start, 1, true));
}

juce::KeyPress key(int code, juce::ModifierKeys modifiers = {})
{
    return { code, modifiers, 0 };
}

int pixelsNear(juce::Image image, juce::Colour expected)
{
    auto count = 0;
    for (auto y = 0; y < image.getHeight(); ++y)
        for (auto x = 0; x < image.getWidth(); ++x)
        {
            const auto pixel = image.getPixelAt(x, y);
            count += std::abs(pixel.getRed() - expected.getRed()) < 12
                     && std::abs(pixel.getGreen() - expected.getGreen()) < 12
                     && std::abs(pixel.getBlue() - expected.getBlue()) < 12;
        }
    return count;
}
} // namespace

TEST_CASE("A knob drag sends previews and one commit on release")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);

    dragUp(slider, { 11.0f, 22.0f });

    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.gestures()
          == std::vector { ControlGesture::Preview, ControlGesture::Preview, ControlGesture::Commit });
    CHECK(recorder.events[0].value == doctest::Approx(0.5));
    CHECK(recorder.events[1].value == doctest::Approx(0.6));
    CHECK(recorder.events[2].value == doctest::Approx(0.6));
    CHECK(recorder.events[2].id == "Filter 1 Cutoff");
    CHECK(knob.model().value == doctest::Approx(0.4));
    CHECK(slider.getValue() == doctest::Approx(0.4));
}

TEST_CASE("Escape during a knob drag sends cancel and restores the start value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);

    dragUp(slider, { 11.0f }, false);
    CHECK(knob.keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(slider.getValue() == doctest::Approx(0.4));

    const auto start = slider.getLocalBounds().getCentre().toFloat();
    slider.mouseDrag(mouseEvent(slider, start.translated(0.0f, -50.0f), start, 1, true));
    CHECK(slider.getValue() == doctest::Approx(0.4));
    slider.mouseUp(mouseEvent(slider, start.translated(0.0f, -50.0f), start, 1, true));

    CHECK(recorder.gestures() == std::vector { ControlGesture::Preview, ControlGesture::Cancel });
    CHECK(recorder.events.back().value == doctest::Approx(0.4));
}

TEST_CASE("A cancelled drag restores the start value when the owner follows the previews")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback([&](const ControlEvent& event)
    {
        recorder.events.push_back(event);
        if (event.gesture == ControlGesture::Preview)
        {
            auto next = knob.model();
            next.value = event.value;
            knob.setModel(next);
        }
    });
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);

    dragUp(slider, { 11.0f }, false);
    CHECK(knob.keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(slider.getValue() == doctest::Approx(0.4));
    CHECK(recorder.events.back().gesture == ControlGesture::Cancel);
    CHECK(recorder.events.back().value == doctest::Approx(0.4));
}

TEST_CASE("A number editor sends no event if the model refuses input during an edit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto model = knobModel();
    model.minimum = 20.0;
    model.maximum = 300.0;
    model.value = 120.0;
    Recorder recorder;
    NumberEditor editor;
    editor.setModel(model);
    editor.setEventCallback(recorder.callback());

    editor.beginEdit();
    model.busy = true;
    model.value = 128.0;
    editor.setModel(model);
    editor.finishEdit("140");

    CHECK(recorder.events.empty());
    CHECK_FALSE(editor.isEditing());
}

TEST_CASE("Alt+click or Delete resets a knob, and a click alone or a double-click keeps the value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    const auto centre = slider.getLocalBounds().getCentre().toFloat();
    const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);

    // EDITOR_UI.md: a click grabs the knob. A double-click, Ctrl+click, and Shift+click also keep the value.
    for (const auto modifiers : { left, left.withFlags(juce::ModifierKeys::ctrlModifier),
                                  left.withFlags(juce::ModifierKeys::shiftModifier) })
    {
        for (const auto clicks : { 1, 2 })
        {
            slider.mouseDown(mouseEvent(slider, centre, centre, clicks, false, modifiers));
            slider.mouseUp(mouseEvent(slider, centre, centre, clicks, false, modifiers));
        }
    }
    CHECK(recorder.events.empty());
    CHECK(slider.getValue() == doctest::Approx(0.4));

    // Alt+click sends Reset. A drag after the Alt press keeps the default and sends no other event.
    const auto alt = left.withFlags(juce::ModifierKeys::altModifier);
    slider.mouseDown(mouseEvent(slider, centre, centre, 1, false, alt));
    slider.mouseDrag(mouseEvent(slider, centre.translated(0.0f, -30.0f), centre, 1, true, alt));
    slider.mouseUp(mouseEvent(slider, centre.translated(0.0f, -30.0f), centre, 1, true, alt));
    CHECK(knob.keyPressed(key(juce::KeyPress::deleteKey)));

    CHECK(recorder.gestures() == std::vector { ControlGesture::Reset, ControlGesture::Reset });
    CHECK(recorder.events[0].value == doctest::Approx(0.5));
    CHECK(recorder.events[1].value == doctest::Approx(0.5));
}

TEST_CASE("Arrow keys step a knob and send commit, and Shift gives a fine step")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback([&](const ControlEvent& event)
    {
        recorder.events.push_back(event);
        auto next = knob.model();
        next.value = event.value;
        knob.setModel(next);
    });

    CHECK(knob.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(knob.keyPressed(key(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier)));
    CHECK(knob.keyPressed(key(juce::KeyPress::downKey)));

    CHECK(recorder.gestures()
          == std::vector { ControlGesture::Commit, ControlGesture::Commit, ControlGesture::Commit });
    CHECK(recorder.events[0].value == doctest::Approx(0.41));
    CHECK(recorder.events[1].value == doctest::Approx(0.411));
    CHECK(recorder.events[2].value == doctest::Approx(0.401));
    CHECK(inner<juce::Slider>(knob).getValue() == doctest::Approx(0.401));
}

TEST_CASE("Disabled, read-only, and busy value primitives send no events")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto flag : { 0, 1, 2 })
    {
        CAPTURE(flag);
        auto model = knobModel();
        model.enabled = flag != 0;
        model.readOnly = flag == 1;
        model.busy = flag == 2;

        Recorder recorder;
        Knob knob;
        knob.setModel(model);
        knob.setEventCallback(recorder.callback());
        knob.setSize(80, knob.preferredHeight());
        auto& slider = dynamic_cast<juce::Slider&>(*knob.getChildComponent(0));
        dragUp(slider, { 11.0f });
        knob.keyPressed(key(juce::KeyPress::upKey));
        knob.keyPressed(key(juce::KeyPress::deleteKey));

        Toggle toggle;
        model.id = "Effect 1 Enabled";
        toggle.setModel(model);
        toggle.setEventCallback(recorder.callback());
        toggle.keyPressed(key(juce::KeyPress::spaceKey));
        dynamic_cast<juce::Button&>(*toggle.getChildComponent(0)).onClick();

        Stepper stepper;
        model.maximum = 4.0;
        stepper.setModel(model);
        stepper.setEventCallback(recorder.callback());
        stepper.keyPressed(key(juce::KeyPress::upKey));

        NumberEditor editor;
        editor.setModel(model);
        editor.setEventCallback(recorder.callback());
        editor.beginEdit();
        CHECK_FALSE(editor.isEditing());
        editor.keyPressed(key(juce::KeyPress::downKey));

        CHECK(recorder.events.empty());
        CHECK(slider.getValue() == doctest::Approx(0.4));
    }
}

TEST_CASE("Value primitives use the model ID, the label as accessible title, and a value tooltip")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto model = knobModel();
    model.unit = "Hz";

    Knob knob;
    knob.setModel(model);
    CHECK(knob.getComponentID() == "Filter 1 Cutoff");
    CHECK(knob.getTitle() == "Cutoff");
    CHECK(inner<juce::Slider>(knob).getTitle() == "Cutoff");
    CHECK(knob.getTooltip() == "Cutoff: 0.4 Hz");
    CHECK(inner<juce::Slider>(knob).getTooltip() == "Cutoff: 0.4 Hz");

    model.valueText = "1.2 kHz";
    model.unit.clear();
    model.note = "The host plays fewer voices.";
    model.invalid = true;
    model.errorText = "Value is out of range.";
    HorizontalSlider slider;
    slider.setModel(model);
    CHECK(slider.getTooltip()
          == "Cutoff: 1.2 kHz\nThe host plays fewer voices.\nValue is out of range.");
    CHECK(inner<juce::Slider>(slider).getDescription()
          == "The host plays fewer voices.\nValue is out of range.");

    model = knobModel();
    model.id = "Filter 1 Type";
    model.label = "Type";
    model.maximum = 3.0;
    model.value = 1.0;
    SegmentedSelector selector;
    selector.setOptions({ "A", "B", "C", "D" });
    selector.setModel(model);
    CHECK(selector.getComponentID() == "Filter 1 Type");
    CHECK(firstFocusable(selector)->getTitle() == "Type");
    CHECK(selector.getTooltip() == "Type: B");

    ComboBox box;
    box.setOptions({ "Low", "Medium", "High", "Ultra" });
    box.setModel(model);
    CHECK(inner<juce::ComboBox>(box).getTitle() == "Type");
    CHECK(box.getTooltip() == "Type: Medium");
}

TEST_CASE("A read-only modulation lane contrasts with the read-only value fill")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    SolsticeLookAndFeel look;
    const auto render = [&look](double maximum)
    {
        auto model = knobModel();
        model.readOnly = true;
        model.modulation = ModulationVisual { 0.0, maximum, MpeDimension::None, std::nullopt };
        Knob knob;
        knob.setLookAndFeel(&look);
        knob.setModel(model);
        knob.setSize(80, knob.preferredHeight());
        return knob.createComponentSnapshot(knob.getLocalBounds(), true, 1.0F);
    };

    const auto withoutLane = pixelsNear(render(0.0), colour(tokens::colour::secondaryInk));
    const auto withLane = pixelsNear(render(0.75), colour(tokens::colour::secondaryInk));
    CHECK(withLane > withoutLane + 20);
}

TEST_CASE("A modulation span exposes its limited endpoints to accessibility")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto model = knobModel();
    model.format = [](const double value) { return juce::String(value * 100.0, 0) + "%"; };
    model.modulation = ModulationVisual { -0.2, 0.3, MpeDimension::None, std::nullopt };
    Knob knob;
    knob.setModel(model);

    CHECK(inner<juce::Slider>(knob).getDescription() == "Modulation range: 20% to 70%.");
}

TEST_CASE("Discrete primitives step with the arrow keys and reset with Delete")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto model = knobModel();
    model.minimum = 1.0;
    model.maximum = 16.0;
    model.value = 8.0;
    model.defaultValue = 4.0;
    Recorder recorder;

    Stepper stepper;
    stepper.setModel(model);
    stepper.setEventCallback(recorder.callback());
    CHECK(stepper.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(stepper.keyPressed(key(juce::KeyPress::deleteKey)));

    SegmentedSelector selector;
    selector.setModel(model);
    selector.setEventCallback(recorder.callback());
    CHECK(selector.keyPressed(key(juce::KeyPress::leftKey)));

    ComboBox box;
    box.setModel(model);
    box.setEventCallback(recorder.callback());
    CHECK(box.keyPressed(key(juce::KeyPress::downKey)));

    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.gestures()
          == std::vector { ControlGesture::Commit, ControlGesture::Reset, ControlGesture::Commit, ControlGesture::Commit });
    CHECK(recorder.events[0].value == 9.0);
    CHECK(recorder.events[1].value == 4.0);
    CHECK(recorder.events[2].value == 7.0);
    CHECK(recorder.events[3].value == 9.0);
}

TEST_CASE("A toggle click commits the other end of the range")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto model = knobModel();
    model.value = 1.0;
    Recorder recorder;

    Checkbox checkbox;
    checkbox.setModel(model);
    checkbox.setEventCallback(recorder.callback());
    CHECK(checkbox.isOn());
    dynamic_cast<juce::Button&>(*checkbox.getChildComponent(0)).onClick();
    CHECK(checkbox.keyPressed(key(juce::KeyPress::spaceKey)));

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].value == 0.0);
    CHECK(recorder.events[1].value == 0.0);
}

TEST_CASE("A number editor commits typed text and cancels with Escape")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto model = knobModel();
    model.minimum = 20.0;
    model.maximum = 300.0;
    model.value = 120.0;
    model.unit = "BPM";
    Recorder recorder;

    NumberEditor editor;
    editor.setModel(model);
    editor.setEventCallback(recorder.callback());
    editor.setSize(120, editor.preferredHeight());

    editor.beginEdit();
    REQUIRE(editor.isEditing());
    editor.finishEdit("140 BPM");
    CHECK_FALSE(editor.isEditing());

    editor.beginEdit();
    editor.cancelEdit();
    editor.beginEdit();
    editor.finishEdit("fast");
    editor.beginEdit();
    editor.finishEdit("900");
    CHECK(editor.keyPressed(key(juce::KeyPress::upKey)));

    CHECK(recorder.gestures()
          == std::vector { ControlGesture::Commit, ControlGesture::Cancel, ControlGesture::Cancel,
                           ControlGesture::Commit, ControlGesture::Commit });
    CHECK(recorder.events[0].value == 140.0);
    CHECK(recorder.events[1].value == 120.0);
    CHECK(recorder.events[3].value == 300.0);
    CHECK(recorder.events[4].value == 121.0);
}

namespace
{
juce::MouseWheelDetails wheelNotch(float deltaY)
{
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = deltaY;
    return wheel;
}

ControlModel voiceModel(double value)
{
    ControlModel model;
    model.id = "Voice Mode";
    model.label = "Voice";
    model.value = value;
    model.maximum = 2.0;
    model.step = 1.0;
    return model;
}

std::vector<SelectorChoice> voiceChoices()
{
    return { { "Poly", 0.0 }, { "Mono Retrigger", 1.0 }, { "Mono Legato", 2.0 } };
}

juce::Component* childNamed(juce::Component& parent, const juce::String& name)
{
    for (auto* child : parent.getChildren())
        if (child->getName() == name)
            return child;
    return nullptr;
}
} // namespace

TEST_CASE("A knob wheel notch moves 3.5% of the range with or without Shift or Ctrl")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    const auto centre = knob.getLocalBounds().getCentre().toFloat();
    const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);

    knob.mouseWheelMove(mouseEvent(knob, centre, centre), wheelNotch(0.25f));
    knob.mouseWheelMove(mouseEvent(knob, centre, centre, 1, false, left.withFlags(juce::ModifierKeys::shiftModifier)),
                        wheelNotch(0.25f));
    knob.mouseWheelMove(mouseEvent(knob, centre, centre, 1, false, left.withFlags(juce::ModifierKeys::ctrlModifier)),
                        wheelNotch(-0.25f));

    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].value == doctest::Approx(0.435));
    CHECK(recorder.events[1].value == doctest::Approx(0.435));
    CHECK(recorder.events[2].value == doctest::Approx(0.365));

    // A stepped knob moves at least one step for each notch.
    auto stepped = knobModel();
    stepped.maximum = 10.0;
    stepped.value = 4.0;
    stepped.step = 1.0;
    knob.setModel(stepped);
    knob.mouseWheelMove(mouseEvent(knob, centre, centre), wheelNotch(0.25f));
    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[3].value == doctest::Approx(5.0));
}

TEST_CASE("A knob Ctrl+drag changes the value by the drag speed for fine steps")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    const auto start = slider.getLocalBounds().getCentre().toFloat();
    const auto ctrl = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);

    // A slow 5 px Ctrl+drag moves much less than the 4.5% of a plain 5 px drag.
    slider.mouseDown(mouseEvent(slider, start, start, 1, false, ctrl));
    for (auto offset = 1; offset <= 5; ++offset)
        slider.mouseDrag(mouseEvent(slider, start.translated(0.0f, -static_cast<float>(offset)), start, 1, true, ctrl));
    slider.mouseUp(mouseEvent(slider, start.translated(0.0f, -5.0f), start, 1, true, ctrl));
    const auto fine = slider.getValue() - 0.4;
    CHECK(fine >= 0.0);
    CHECK(fine < 0.005);

    knob.setModel(knobModel());
    recorder.events.clear();
    dragUp(slider, { 5.0f });
    REQUIRE_FALSE(recorder.events.empty());
    CHECK(recorder.events.back().value == doctest::Approx(0.4 + 5.0 / 110.0).epsilon(0.01));
}

TEST_CASE("A knob shows its value text on hover and during a drag")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    knob.setModel(knobModel());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    CHECK_FALSE(knob.showsValue());

    knob.getProperties().set(property::visualState, "hover");
    CHECK(knob.showsValue());
    knob.getProperties().remove(property::visualState);
    CHECK_FALSE(knob.showsValue());

    dragUp(slider, { 11.0f }, false);
    CHECK(knob.showsValue());
    CHECK(slider.getTextFromValue(slider.getValue()) == "0.5");
    const auto start = slider.getLocalBounds().getCentre().toFloat();
    slider.mouseUp(mouseEvent(slider, start.translated(0.0f, -11.0f), start, 1, true));
    CHECK_FALSE(knob.showsValue());
}

TEST_CASE("A right-click or Shift+F10 on a knob sends a typed context request and keeps the value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    std::vector<ControlContextRequest> requests;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    const auto centre = slider.getLocalBounds().getCentre().toFloat();
    const auto right = juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier);
    const auto shiftF10 = juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0);

    // Without a callback the knob is not a modulation target. A right-drag still changes nothing.
    CHECK_FALSE(knob.keyPressed(shiftF10));
    slider.mouseDown(mouseEvent(slider, centre, centre, 1, false, right));
    slider.mouseDrag(mouseEvent(slider, centre.translated(0.0f, -30.0f), centre, 1, true, right));
    slider.mouseUp(mouseEvent(slider, centre.translated(0.0f, -30.0f), centre, 1, true, right));
    CHECK(recorder.events.empty());

    knob.setContextCallback([&requests](const ControlContextRequest& request) { requests.push_back(request); });
    CHECK(slider.getTooltip().contains("Shift+F10"));
    auto assigned = knobModel();
    assigned.modulation = ModulationVisual {};
    knob.setModel(assigned);
    CHECK(slider.getTooltip().contains("Modulation connected"));
    knob.setModel(knobModel());
    CHECK_FALSE(slider.getTooltip().contains("Modulation connected"));
    slider.mouseDown(mouseEvent(slider, centre, centre, 1, false, right));
    slider.mouseUp(mouseEvent(slider, centre, centre, 1, false, right));
    CHECK(knob.keyPressed(shiftF10));

    REQUIRE(requests.size() == 2);
    CHECK(requests[0].id == "Filter 1 Cutoff");
    CHECK(requests[0].source == ContextSource::Pointer);
    CHECK(requests[1].source == ContextSource::Keyboard);
    CHECK(recorder.events.empty());
    CHECK(slider.getValue() == doctest::Approx(0.4));

    // A read-only knob sends no request.
    auto readOnly = knobModel();
    readOnly.readOnly = true;
    knob.setModel(readOnly);
    knob.keyPressed(shiftF10);
    CHECK(requests.size() == 2);
}

TEST_CASE("A drag on the outer ring of a knob with an active source sends the connection amount and keeps the value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    std::vector<KnobRingEvent> rings;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    const auto centre = slider.getLocalBounds().getCentre().toFloat();
    // A point in the outer ring band, straight above the centre.
    const auto ring = centre.translated(0.0f, -(static_cast<float>(slider.getWidth()) * 0.5f - 1.0f));
    const auto drag = [&slider, &ring](float travel)
    {
        slider.mouseDown(mouseEvent(slider, ring, ring, 1, false));
        slider.mouseDrag(mouseEvent(slider, ring.translated(0.0f, -travel), ring, 1, true));
        slider.mouseUp(mouseEvent(slider, ring.translated(0.0f, -travel), ring, 1, true));
    };
    const auto record = [&rings](const KnobRingEvent& event) { rings.push_back(event); };

    // Without an active source the ring acts as the dial.
    knob.setRing(std::nullopt, record);
    drag(20.0f);
    CHECK(rings.empty());
    CHECK_FALSE(recorder.events.empty());
    recorder.events.clear();
    knob.setModel(knobModel());

    // With an active source, 20 px up adds 18 to the amount. The value stays.
    knob.setRing(0.0, record);
    drag(20.0f);
    REQUIRE(rings.size() == 2);
    CHECK(rings[0].gesture == ControlGesture::Preview);
    CHECK(rings[1].gesture == ControlGesture::Commit);
    CHECK(rings[1].id == "Filter 1 Cutoff");
    CHECK(rings[1].amount == doctest::Approx(18.0));
    CHECK(recorder.events.empty());
    CHECK(slider.getValue() == doctest::Approx(0.4));

    // An existing amount changes from its value, and the amount stops at 100.
    rings.clear();
    knob.setRing(90.0, record);
    drag(40.0f);
    REQUIRE_FALSE(rings.empty());
    CHECK(rings.back().amount == doctest::Approx(100.0));

    // A drag in the centre of the dial still changes the value.
    rings.clear();
    slider.mouseDown(mouseEvent(slider, centre, centre, 1, false));
    slider.mouseDrag(mouseEvent(slider, centre.translated(0.0f, -11.0f), centre, 1, true));
    slider.mouseUp(mouseEvent(slider, centre.translated(0.0f, -11.0f), centre, 1, true));
    CHECK(rings.empty());
    CHECK_FALSE(recorder.events.empty());

    // A read-only knob sends no ring event.
    auto readOnly = knobModel();
    readOnly.readOnly = true;
    knob.setModel(readOnly);
    drag(20.0f);
    CHECK(rings.empty());
}

TEST_CASE("A selector shows known and unknown choice text and steps to the ends without a menu")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ComboBox box;
    Recorder recorder;
    box.setChoices(voiceChoices());
    box.setModel(voiceModel(0.0));
    box.setEventCallback(recorder.callback());
    CHECK(box.shownText() == "Poly");
    CHECK(box.selectedIndex() == 0);

    // Up at the first choice sends nothing. Down at the last choice sends nothing.
    CHECK(box.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(box.keyPressed(key(juce::KeyPress::downKey)));
    box.setModel(voiceModel(2.0));
    CHECK(box.shownText() == "Mono Legato");
    CHECK(box.keyPressed(key(juce::KeyPress::downKey)));
    CHECK(box.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(box.openMenu() == nullptr);

    // A value with no choice shows the stored token and selects no default. Down goes to the first choice.
    auto unknown = voiceModel(7.0);
    unknown.valueText = "7.0";
    box.setModel(unknown);
    CHECK(box.shownText() == "7.0");
    CHECK(box.selectedIndex() == -1);
    CHECK(box.keyPressed(key(juce::KeyPress::downKey)));

    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.gestures() == std::vector { ControlGesture::Commit, ControlGesture::Commit, ControlGesture::Commit });
    CHECK(recorder.events[0].value == 1.0);
    CHECK(recorder.events[1].value == 1.0);
    CHECK(recorder.events[2].value == 0.0);

    // An upper case selector keeps the choice labels in its menu.
    box.setUppercaseText(true);
    box.setModel(voiceModel(1.0));
    CHECK(box.shownText() == "MONO RETRIGGER");
    CHECK(box.choices()[1].label == "Mono Retrigger");
}

TEST_CASE("A selector menu lists the choices in order and one click sends the stored value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component holder;
    holder.setSize(400, 400);
    ComboBox box;
    Recorder recorder;
    holder.addAndMakeVisible(box);
    box.setChoices({ { "Low", 10.0 }, { "Medium", 20.0 }, { "High", 30.0 } });
    auto model = voiceModel(20.0);
    model.minimum = 10.0;
    model.maximum = 30.0;
    box.setModel(model);
    box.setEventCallback(recorder.callback());
    box.setBounds(10, 10, 160, box.preferredHeight());

    box.showMenu();
    auto* menu = box.openMenu();
    REQUIRE(menu != nullptr);
    CHECK(menu->getParentComponent() == &holder);
    CHECK(menu->getY() >= box.getBottom() - tokens::size::controlHeight);
    REQUIRE(menu->choiceCount() == 3);
    CHECK(menu->choice(0).getTitle() == "Low");
    CHECK(menu->choice(1).getTitle() == "Medium");
    CHECK(menu->choice(2).getTitle() == "High");
    CHECK(menu->choice(1).getToggleState());
    CHECK_FALSE(menu->choice(0).getToggleState());

    // The current choice closes the menu with no event.
    menu->choice(1).onClick();
    CHECK(box.openMenu() == nullptr);
    CHECK(childNamed(holder, "menu") == nullptr);

    // Return opens the menu, and Escape closes it with no event.
    CHECK(box.keyPressed(key(juce::KeyPress::returnKey)));
    REQUIRE(box.openMenu() != nullptr);
    CHECK(box.openMenu()->keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(box.openMenu() == nullptr);

    // Space opens the menu. A click outside it closes the menu and reaches nothing else.
    CHECK(box.keyPressed(key(juce::KeyPress::spaceKey)));
    auto* layer = childNamed(holder, "menu layer");
    REQUIRE(layer != nullptr);
    const auto outside = juce::Point<float>(300.0f, 300.0f);
    layer->mouseDown(mouseEvent(*layer, outside, outside));
    CHECK(box.openMenu() == nullptr);
    CHECK(recorder.events.empty());

    // A click on another choice sends Commit with its stored value, not its index.
    box.showMenu();
    REQUIRE(box.openMenu() != nullptr);
    box.openMenu()->choice(2).onClick();
    // Return on a focused choice chooses it.
    box.showMenu();
    REQUIRE(box.openMenu() != nullptr);
    CHECK(static_cast<juce::Component&>(box.openMenu()->choice(0)).keyPressed(key(juce::KeyPress::returnKey)));

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].value == 30.0);
    CHECK(recorder.events[1].value == 10.0);
    CHECK(box.openMenu() == nullptr);
}

TEST_CASE("A long selector menu scrolls and a focus move shows the focused choice")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component holder;
    holder.setSize(400, 1600);
    ComboBox box;
    holder.addAndMakeVisible(box);
    std::vector<SelectorChoice> choices;
    for (auto index = 0; index < 60; ++index)
        choices.push_back({ "Instrument " + juce::String(index), static_cast<double>(index), index != 58 });
    box.setChoices(choices);
    auto model = voiceModel(45.0);
    model.minimum = 0.0;
    model.maximum = 59.0;
    box.setModel(model);
    box.setBounds(10, 10, 160, box.preferredHeight());

    const auto shown = [](ChoiceMenu& menu, int index)
    {
        auto& choice = static_cast<juce::Component&>(menu.choice(index));
        return menu.getLocalBounds().contains(menu.getLocalArea(&choice, choice.getLocalBounds()));
    };

    // The menu stops at the maximum height, and the selected choice shows when the menu opens.
    box.showMenu();
    auto* menu = box.openMenu();
    REQUIRE(menu != nullptr);
    CHECK(menu->getHeight() == tokens::editor::menuMaxHeight);
    CHECK(shown(*menu, 45));
    CHECK_FALSE(shown(*menu, 0));
    CHECK_FALSE(shown(*menu, 59));

    // Down skips the disabled choice and shows the last choice. Up shows the first choice.
    CHECK(static_cast<juce::Component&>(menu->choice(57)).keyPressed(key(juce::KeyPress::downKey)));
    CHECK(shown(*menu, 59));
    CHECK_FALSE(shown(*menu, 30));
    CHECK(static_cast<juce::Component&>(menu->choice(1)).keyPressed(key(juce::KeyPress::upKey)));
    CHECK(shown(*menu, 0));
    CHECK_FALSE(shown(*menu, 59));
}

TEST_CASE("A read-only, disabled, or busy selector shows its choice and sends no commit or reset")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto flag : { 0, 1, 2 })
    {
        CAPTURE(flag);
        juce::Component holder;
        holder.setSize(400, 400);
        ComboBox box;
        Recorder recorder;
        holder.addAndMakeVisible(box);
        box.setBounds(10, 10, 160, box.preferredHeight());
        box.setChoices(voiceChoices());
        auto model = voiceModel(1.0);
        model.readOnly = flag == 0;
        model.enabled = flag != 1;
        model.busy = flag == 2;
        box.setModel(model);
        box.setEventCallback(recorder.callback());

        CHECK(box.shownText() == "Mono Retrigger");
        box.showMenu();
        CHECK(box.openMenu() == nullptr);
        for (const auto code : { juce::KeyPress::returnKey, juce::KeyPress::spaceKey, juce::KeyPress::upKey,
                                 juce::KeyPress::downKey, juce::KeyPress::deleteKey })
            box.keyPressed(key(code));
        CHECK(box.openMenu() == nullptr);
        CHECK(recorder.events.empty());
    }
}
