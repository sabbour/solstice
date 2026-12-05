#include <doctest/doctest.h>

#include "components/Knob.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"

#include <vector>

namespace
{
using namespace solstice::ui;

const ControlSpec& firstOfKind(ControlKind kind)
{
    for (const auto& spec : controlCatalog())
        if (spec.kind == kind && spec.placement != ControlPlacement::Hidden)
            return spec;

    FAIL("The catalog has no visible control of this kind.");
    return controlCatalog().front();
}
} // namespace

TEST_CASE("The factory makes the primitive for each control kind with the schema ID")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto kind : { ControlKind::Knob, ControlKind::Toggle, ControlKind::Stepper })
    {
        const auto& spec = firstOfKind(kind);
        const auto id = juce::String(std::string(spec.schemaId));
        CAPTURE(id);

        auto model = makeControlModel(spec, spec.fixtureValue);
        model.id = "another.id";
        auto control = makeControl(spec, model, {});
        REQUIRE(control != nullptr);

        CHECK(control->getComponentID() == id);
        CHECK((dynamic_cast<Knob*>(control.get()) != nullptr) == (kind == ControlKind::Knob));
        CHECK((dynamic_cast<Toggle*>(control.get()) != nullptr) == (kind == ControlKind::Toggle));
        CHECK((dynamic_cast<Stepper*>(control.get()) != nullptr) == (kind == ControlKind::Stepper));
        CHECK(controlPreferredHeight(*control) > 0);
    }
}

TEST_CASE("The model helper maps a catalog spec")
{
    const auto* voices = findControl("Voice Count");
    REQUIRE(voices != nullptr);
    CHECK(voices->kind == ControlKind::Stepper);

    const auto model = makeControlModel(*voices, voices->fixtureValue);
    CHECK(model.id == "Voice Count");
    CHECK(model.label == juce::String(std::string(voices->label)));
    CHECK(model.value == 16.0);
    CHECK(model.defaultValue == 16.0);
    CHECK(model.minimum == voices->minimum);
    CHECK(model.maximum == voices->maximum);
    CHECK(model.valueText.isEmpty());
    CHECK_FALSE(model.readOnly);

    const auto* sustain = findControl("Amp Envelope Sustain");
    REQUIRE(sustain != nullptr);
    REQUIRE(sustain->kind == ControlKind::Knob);
    REQUIRE_FALSE(sustain->rangeKnown);
    CHECK(makeControlModel(*sustain, sustain->fixtureValue).valueText == "0.95");
    // A changed value has no raw fixture text.
    CHECK(makeControlModel(*sustain, 0.5).valueText.isEmpty());
}

TEST_CASE("A raw knob value with many decimals shows rounded and keeps the exact text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* level = findControl("Preset Level");
    REQUIRE(level != nullptr);
    REQUIRE(level->kind == ControlKind::Knob);
    REQUIRE_FALSE(level->rangeKnown);

    const auto model = makeControlModel(*level, level->fixtureValue);
    CHECK(model.valueText == "0.662");
    CHECK(model.exactText == "0.6615158319473267");

    const auto* detune = findControl("Source 1 Wavetable Detune");
    REQUIRE(detune != nullptr);
    CHECK(makeControlModel(*detune, detune->fixtureValue).valueText == "0.1");

    // A short raw text keeps its bytes, so "0.95" does not change.
    const auto* sustain = findControl("Amp Envelope Sustain");
    REQUIRE(sustain != nullptr);
    CHECK(makeControlModel(*sustain, sustain->fixtureValue).valueText == "0.95");

    auto knob = makeControl(*level, model, {});
    auto* client = dynamic_cast<juce::SettableTooltipClient*>(knob.get());
    REQUIRE(client != nullptr);
    CHECK(client->getTooltip().contains("0.6615158319473267"));
    auto* slider = dynamic_cast<juce::Slider*>(knob->getChildComponent(0));
    REQUIRE(slider != nullptr);
    CHECK(slider->getTextFromValue(slider->getValue()) == "0.6615158319473267");
}

TEST_CASE("A factory control sends events with the schema ID and keeps the ID on update")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* voices = findControl("Voice Count");
    REQUIRE(voices != nullptr);

    std::vector<ControlEvent> events;
    auto control = makeControl(*voices, makeControlModel(*voices, 16.0),
                               [&events](const ControlEvent& event) { events.push_back(event); });
    control->setSize(160, controlPreferredHeight(*control));

    CHECK(control->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Voice Count");
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].value == 17.0);

    auto next = makeControlModel(*voices, 17.0);
    next.id = "another.id";
    CHECK(setControlModel(*control, next));
    CHECK(control->getComponentID() == "Voice Count");
    REQUIRE(controlModel(*control) != nullptr);
    CHECK(controlModel(*control)->value == 17.0);

    juce::Component other;
    CHECK_FALSE(setControlModel(other, next));
    CHECK(controlModel(other) == nullptr);
    CHECK(controlPreferredHeight(other) == 0);
}
