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

TEST_CASE("A double-click or Delete resets a knob to the default value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Knob knob;
    Recorder recorder;
    knob.setModel(knobModel());
    knob.setEventCallback(recorder.callback());
    knob.setSize(80, knob.preferredHeight());
    auto& slider = inner<juce::Slider>(knob);
    const auto centre = slider.getLocalBounds().getCentre().toFloat();

    slider.mouseDown(mouseEvent(slider, centre, centre, 2));
    knob.mouseDoubleClick(mouseEvent(slider, centre, centre, 2));
    slider.mouseUp(mouseEvent(slider, centre, centre, 2));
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
