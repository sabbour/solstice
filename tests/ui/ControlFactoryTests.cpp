#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "components/Knob.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"
#include "panels/SchemaControls.h"
#include "panels/SourceParts.h"
#include "panels/SourcePanel.h"
#include "schema/ControlValue.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

std::string initMpe()
{
    std::ifstream stream(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "test-data/equator2-2.0.11/init-mpe.equatorpreset",
                         std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

// Removes the PARAM line of one field, so the document does not have that field.
std::string withoutField(std::string bytes, const std::string& id)
{
    const auto found = bytes.find("<PARAM id=\"" + id + "\" value=");
    REQUIRE(found != std::string::npos);
    const auto start = bytes.rfind('\n', found) + 1;
    bytes.erase(start, bytes.find('\n', found) + 1 - start);
    return bytes;
}

struct Recorder
{
    std::vector<ControlEvent> events;

    ControlEventCallback callback()
    {
        return [this](const ControlEvent& event) { events.push_back(event); };
    }
};

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            int clicks = 1, bool dragged = false, juce::ModifierKeys modifiers = juce::ModifierKeys::leftButtonModifier)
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
             dragged };
}

juce::Slider& sliderOf(Knob& knob)
{
    auto* slider = dynamic_cast<juce::Slider*>(knob.getChildComponent(0));
    REQUIRE(slider != nullptr);
    return *slider;
}

juce::MouseWheelDetails wheelUp()
{
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.25f;
    return wheel;
}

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
        // A Stepper spec with choices gets a selector.
        const auto selector = kind == ControlKind::Stepper && !spec.choices.empty();
        CHECK((dynamic_cast<Stepper*>(control.get()) != nullptr) == (kind == ControlKind::Stepper && !selector));
        CHECK((dynamic_cast<ComboBox*>(control.get()) != nullptr) == selector);
        CHECK(controlPreferredHeight(*control) > 0);
    }
}

TEST_CASE("The model helper maps a catalog spec")
{
    const auto* voices = findControl("Voice Count");
    REQUIRE(voices != nullptr);
    CHECK(voices->kind == ControlKind::Stepper);

    // Voice Count has no confirmed facts, so it is read-only and shows its raw token.
    const auto model = makeControlModel(*voices, voices->fixtureValue);
    CHECK(model.id == "Voice Count");
    CHECK(model.label == juce::String(std::string(voices->label)));
    CHECK(model.value == 16.0);
    CHECK(model.defaultValue == 16.0);
    CHECK(model.minimum == voices->minimum);
    CHECK(model.maximum == voices->maximum);
    CHECK(model.valueText == "16.0");
    CHECK(model.readOnly);
    CHECK(model.enabled);

    const auto* sustain = findControl("Amp Envelope Sustain");
    REQUIRE(sustain != nullptr);
    REQUIRE(sustain->kind == ControlKind::Knob);
    REQUIRE(sustain->rangeKnown);
    CHECK(makeControlModel(*sustain, sustain->fixtureValue).valueText == "95%");
    CHECK(makeControlModel(*sustain, 0.5).valueText == "50%");
}

TEST_CASE("A raw knob value with many decimals shows rounded and keeps the exact text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* level = findControl("Source 3 Granular Grain Size");
    REQUIRE(level != nullptr);
    REQUIRE(level->kind == ControlKind::Knob);
    REQUIRE_FALSE(level->rangeKnown);

    const auto model = makeControlModel(*level, level->fixtureValue);
    CHECK(model.valueText == "0.497");
    CHECK(model.exactText == "0.4968553781509399");

    const auto* depth = findControl("Source 3 Granular Start Position Random Depth");
    REQUIRE(depth != nullptr);
    CHECK(makeControlModel(*depth, depth->fixtureValue).valueText == "0.1");

    // A short raw text keeps its bytes, so "0.95" does not change.
    const auto* sustain = findControl("Amp Envelope Sustain");
    REQUIRE(sustain != nullptr);
    CHECK(makeControlModel(*sustain, sustain->fixtureValue).valueText == "95%");

    auto knob = makeControl(*level, model, {});
    auto* client = dynamic_cast<juce::SettableTooltipClient*>(knob.get());
    REQUIRE(client != nullptr);
    CHECK(client->getTooltip().contains("0.4968553781509399"));
    auto* slider = dynamic_cast<juce::Slider*>(knob->getChildComponent(0));
    REQUIRE(slider != nullptr);
    CHECK(slider->getTextFromValue(slider->getValue()) == "0.4968553781509399");
}

TEST_CASE("The Unison model carries the Studio Player note")
{
    const auto* unison =
        findControl("Source 1 Wavetable Unison");
    REQUIRE(unison != nullptr);
    const auto model = makeControlModel(*unison, 1.0);
    CHECK(model.note
          == "ROLI Studio Player plays a maximum of 5 unison voices.");
}

TEST_CASE("A factory control sends events with the schema ID and keeps the ID on update")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* type = findControl("Filter 1 Type");
    REQUIRE(type != nullptr);
    REQUIRE(type->kind == ControlKind::Stepper);
    REQUIRE(type->editability == Editability::Editable);

    std::vector<ControlEvent> events;
    auto control = makeControl(*type, makeControlModel(*type, 0.0),
                               [&events](const ControlEvent& event) { events.push_back(event); });
    control->setSize(160, controlPreferredHeight(*control));

    CHECK(control->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Filter 1 Type");
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].value == 1.0);

    auto next = makeControlModel(*type, 1.0);
    next.id = "another.id";
    CHECK(setControlModel(*control, next));
    CHECK(control->getComponentID() == "Filter 1 Type");
    REQUIRE(controlModel(*control) != nullptr);
    CHECK(controlModel(*control)->value == 1.0);
    CHECK(controlModel(*control)->valueText == "LP24");

    juce::Component other;
    CHECK_FALSE(setControlModel(other, next));
    CHECK(controlModel(other) == nullptr);
    CHECK(controlPreferredHeight(other) == 0);
}

TEST_CASE("A document field gets the editable, read-only, or absent control state")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto parsed = solstice::preset::parse(withoutField(initMpe(), "Amp Envelope Attack"));
    REQUIRE(parsed.valid());
    const auto values = documentControlValues(*parsed.document);
    const auto& catalog = controlCatalog();
    CHECK(values.size() == catalog.size() + 8);

    std::set<std::string> catalogIds;
    for (const auto& spec : catalog)
    {
        CAPTURE(text(spec.schemaId));
        catalogIds.insert(std::string(spec.schemaId));
        CHECK(values.count(specText(spec.schemaId)) == 1);
    }

    std::set<std::string> projections;
    for (const auto& [id, field] : values)
    {
        (void) field;
        const auto idText = id.toStdString();
        if (catalogIds.find(idText) == catalogIds.end())
            projections.insert(idText);
    }
    const std::set<std::string> intended {
        "Source 3 Wavetable Position",
        "Source 3 Wavetable Symmetry",
        "Source 4 Wavetable Position",
        "Source 4 Wavetable Symmetry",
        "Source 5 Wavetable Position",
        "Source 5 Wavetable Symmetry",
        "Source 6 Wavetable Position",
        "Source 6 Wavetable Symmetry",
    };
    CHECK(projections == intended);
    for (const auto& id : intended)
    {
        const auto* spec = findSourceControl(id);
        REQUIRE(spec != nullptr);
        CHECK(spec->editability == Editability::ReadOnly);
        CHECK(storedSourceControl(*spec));
    }

    const auto* cutoff = findControl("Filter 1 Cutoff");
    const auto* level = findControl("Source 3 Granular Grain Size");
    const auto* attack = findControl("Amp Envelope Attack");
    REQUIRE(cutoff != nullptr);
    REQUIRE(level != nullptr);
    REQUIRE(attack != nullptr);
    REQUIRE(cutoff->editability == Editability::Editable);
    REQUIRE(level->editability == Editability::ReadOnly);

    Recorder recorder;
    SchemaControlGrid grid({ cutoff, level, attack }, recorder.callback());
    grid.setSize(600, grid.heightForWidth(600));
    const auto fullWidth = grid.preferredWidth();
    grid.setValues(values, true);

    // An editable field shows its display text and unit from ControlValue in the normal state.
    auto* editable = grid.control("Filter 1 Cutoff");
    REQUIRE(editable != nullptr);
    const auto& cutoffModel = *controlModel(*editable);
    CHECK(cutoffModel.value == doctest::Approx(0.591397849462366));
    CHECK(cutoffModel.valueText == text(formatDisplayValue(*cutoff, cutoffModel.value)));
    CHECK(cutoffModel.valueText.endsWith("Hz"));
    CHECK(cutoffModel.enabled);
    CHECK_FALSE(cutoffModel.readOnly);
    CHECK_FALSE(cutoffModel.invalid);
    CHECK(editable->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].id == "Filter 1 Cutoff");

    // A read-only field shows the exact raw token in the read-only state and sends no event.
    auto* readOnly = grid.control("Source 3 Granular Grain Size");
    REQUIRE(readOnly != nullptr);
    const auto& levelModel = *controlModel(*readOnly);
    CHECK(levelModel.readOnly);
    CHECK(levelModel.exactText == "0.4968553781509399");
    CHECK(levelModel.valueText == "0.497");
    readOnly->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(recorder.events.size() == 1);

    // An absent field gets no control and no substitute value. The grid closes the gap.
    CHECK_FALSE(values.at("Amp Envelope Attack").present);
    auto* absent = grid.control("Amp Envelope Attack");
    REQUIRE(absent != nullptr);
    CHECK_FALSE(absent->isVisible());
    CHECK(grid.preferredWidth() < fullWidth);
    grid.setSize(600, grid.heightForWidth(600));
    CHECK_FALSE(absent->getBounds().intersects(editable->getBounds()));
}

TEST_CASE("An Equator 1 source shows the type and power that the engine plays")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::string legacy =
        "<EQUATOR_PRESET version=\"1.9.0\" uuid=\"00000000000000000000000000000749\" tags=\"fixture\">\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"Sampler 1Enabled\" value=\"0\"/>\n"
        "  <PARAM id=\"Sampler 1Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"NoiseWaveform\" value=\"1\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = solstice::preset::parse(legacy);
    REQUIRE(parsed.document);
    REQUIRE(solstice::preset::playable(*parsed.document));

    const auto values = documentControlValues(*parsed.document);
    const SourceKind expected[] { SourceKind::Wavetable, SourceKind::Wavetable, SourceKind::Wavetable,
                                  SourceKind::Sampler, SourceKind::Sampler, SourceKind::Noise };
    for (int source = 1; source <= 6; ++source)
    {
        CAPTURE(source);
        CHECK(values.at("Source " + juce::String(source) + " Type").present);
        CHECK(sourceKind(values, source) == expected[source - 1]);
    }

    // The engine reads "<prefix>Enabled", and a missing field is off.
    const std::pair<int, bool> powered[] { { 1, true }, { 4, false }, { 6, false } };
    for (const auto& [source, on] : powered)
    {
        CAPTURE(source);
        const auto& power = values.at("Source " + juce::String(source) + " Enabled");
        CHECK(power.present);
        CHECK(power.raw == (on ? 1.0 : 0.0));
        SourcePanel panel(source);
        panel.setModel({ values, {}, {}, true });
        CHECK(panel.isPoweredOff() == !on);
    }

    // The engine ignores a type field in an Equator 1 file, so the display ignores it too.
    auto stored = legacy;
    stored.insert(stored.find("  <PARAM"), "  <PARAM id=\"Source 1 Type\" value=\"7\"/>\n"
                                           "  <PARAM id=\"Source 4 Enabled\" value=\"1\"/>\n");
    const auto storedParsed = solstice::preset::parse(stored);
    REQUIRE(storedParsed.document);
    const auto storedValues = documentControlValues(*storedParsed.document);
    CHECK(sourceKind(storedValues, 1) == SourceKind::Wavetable);
    CHECK(storedValues.at("Source 4 Enabled").raw == 0.0);

    // An Equator2 document gets no fixed type. A missing or unknown type stays unknown.
    const auto missing = solstice::preset::parse(withoutField(initMpe(), "Source 1 Type"));
    REQUIRE(missing.document);
    const auto missingValues = documentControlValues(*missing.document);
    CHECK_FALSE(missingValues.at("Source 1 Type").present);
    CHECK(sourceKind(missingValues, 1) == SourceKind::Unknown);

    // An Equator2 source with no power field shows on.
    const auto noPower = solstice::preset::parse(withoutField(initMpe(), "Source 1 Enabled"));
    REQUIRE(noPower.document);
    const auto noPowerValues = documentControlValues(*noPower.document);
    CHECK_FALSE(noPowerValues.at("Source 1 Enabled").present);
    SourcePanel modern(1);
    modern.setModel({ noPowerValues, {}, {}, true });
    CHECK_FALSE(modern.isPoweredOff());

    auto unknownBytes = initMpe();
    const std::string typeLine = "<PARAM id=\"Source 1 Type\" value=\"0.0\"/>";
    const auto at = unknownBytes.find(typeLine);
    REQUIRE(at != std::string::npos);
    unknownBytes.replace(at, typeLine.size(), "<PARAM id=\"Source 1 Type\" value=\"7.0\"/>");
    const auto unknown = solstice::preset::parse(unknownBytes);
    REQUIRE(unknown.document);
    CHECK(sourceKind(documentControlValues(*unknown.document), 1) == SourceKind::Unknown);
}

TEST_CASE("A read-only choice field shows its choice label in a selector that opens no menu")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto parsed = solstice::preset::parse(initMpe());
    REQUIRE(parsed.valid());

    const std::vector<std::pair<std::string_view, juce::String>> expected {
        { "Source 1 Type", "Wavetable" },
        { "Source 4 Type", "Sampler" },
        { "Source 6 Type", "Noise" },
        { "Effect 1 Type", "Empty" },
        { "Effect Routing Type", "Mixed" },
    };

    std::vector<const ControlSpec*> specs;
    for (const auto& [id, label] : expected)
    {
        const auto* spec = findControl(id);
        REQUIRE(spec != nullptr);
        REQUIRE(spec->kind == ControlKind::Stepper);
        REQUIRE(spec->editability == Editability::ReadOnly);
        specs.push_back(spec);
    }

    Recorder recorder;
    SchemaControlGrid grid(specs, recorder.callback());
    grid.setValues(documentControlValues(*parsed.document), true);
    grid.setSize(600, grid.heightForWidth(600));

    for (const auto& [id, label] : expected)
    {
        CAPTURE(text(id));
        auto* control = grid.control(text(id));
        REQUIRE(control != nullptr);
        const auto& model = *controlModel(*control);
        CHECK(model.readOnly);
        CHECK(model.valueText == label);
        CHECK(model.exactText == label);

        auto* selector = dynamic_cast<ComboBox*>(control);
        REQUIRE(selector != nullptr);
        CHECK(selector->shownText().equalsIgnoreCase(label));
        selector->showMenu();
        CHECK(selector->openMenu() == nullptr);
        for (const auto code : { juce::KeyPress::upKey, juce::KeyPress::downKey, juce::KeyPress::deleteKey })
            control->keyPressed(juce::KeyPress(code));
    }
    CHECK(recorder.events.empty());

    // A stored value that matches no choice shows the raw token.
    const auto* sourceType = findControl("Source 1 Type");
    FieldValue unknown { 7.0 };
    unknown.token = "7.0";
    CHECK(makeControlModel(*sourceType, unknown).valueText == "7.0");
    FieldValue word { 0.0 };
    word.token = "abc";
    CHECK(makeControlModel(*sourceType, word).valueText == "abc");

    // An editable choice field steps through its choices.
    const auto* filterType = findControl("Filter 1 Type");
    REQUIRE(filterType != nullptr);
    REQUIRE(filterType->editability == Editability::Editable);
    auto editable = makeControl(*filterType, makeControlModel(*filterType, 0.0), recorder.callback());
    editable->setSize(160, controlPreferredHeight(*editable));
    CHECK(editable->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].id == "Filter 1 Type");
    CHECK(recorder.events[0].value == 1.0);
}

TEST_CASE("A field whose dependency does not hold shows its raw token in the disabled state")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto parsed = solstice::preset::parse(initMpe());
    REQUIRE(parsed.valid());
    const auto* frequency = findControl("LFO 1 Frequency");
    REQUIRE(frequency != nullptr);
    REQUIRE(frequency->dependencies.empty());

    Recorder recorder;
    SchemaControlGrid grid({ frequency }, recorder.callback());
    grid.setSize(200, grid.heightForWidth(200));

    grid.setValues(documentControlValues(*parsed.document), true);
    auto* control = grid.control("LFO 1 Frequency");
    REQUIRE(control != nullptr);
    CHECK(controlModel(*control)->enabled);
    CHECK(controlModel(*control)->valueText == "4.00 Hz");

    // Sync on keeps the same Frequency field editable.
    const auto sync = solstice::preset::planParamValue(*parsed.document, "LFO 1 BPM Sync Enabled", "1.0");
    REQUIRE(sync.valid());
    const auto synced = solstice::preset::apply(*parsed.document, sync.plan);
    REQUIRE(synced.valid());
    grid.setValues(documentControlValues(*synced.document), true);
    CHECK(control->isVisible());
    CHECK(controlModel(*control)->enabled);
    CHECK(controlModel(*control)->valueText == "4.00 Hz");
    control->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    REQUIRE(recorder.events.size() == 1);
}

TEST_CASE("A rejected entry shows the invalid state with its error text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* cutoff = findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);

    FieldValue field { 0.5 };
    field.error = "Value is out of range.";
    const auto model = makeControlModel(*cutoff, field);
    CHECK(model.invalid);
    CHECK(model.errorText == "Value is out of range.");
    CHECK(model.enabled);

    CHECK_FALSE(makeControlModel(*cutoff, FieldValue { 0.5 }).invalid);
}

TEST_CASE("An editable knob previews a drag, commits on release, cancels, and resets")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* cutoff = findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    Recorder recorder;
    auto control = makeControl(*cutoff, makeControlModel(*cutoff, 0.4), recorder.callback());
    auto* knob = dynamic_cast<Knob*>(control.get());
    REQUIRE(knob != nullptr);
    knob->setSize(120, knob->preferredHeight());
    auto& slider = sliderOf(*knob);
    const auto centre = slider.getLocalBounds().getCentre().toFloat();

    // A click grabs the knob and keeps the value.
    slider.mouseDown(mouseEvent(slider, centre, centre));
    CHECK(recorder.events.empty());
    CHECK(knob->showsValue());

    // A vertical drag sends Preview. The value line shows the display text of the live value.
    slider.mouseDrag(mouseEvent(slider, centre.translated(0.0f, -11.0f), centre, 1, true));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].gesture == ControlGesture::Preview);
    CHECK(recorder.events[0].value == doctest::Approx(0.5));
    CHECK(slider.getTextFromValue(slider.getValue()) == text(formatDisplayValue(*cutoff, 0.5)));

    // A horizontal drag does not change the value.
    slider.mouseDrag(mouseEvent(slider, centre.translated(40.0f, -11.0f), centre, 1, true));
    CHECK(recorder.events.size() == 1);

    slider.mouseUp(mouseEvent(slider, centre.translated(40.0f, -11.0f), centre, 1, true));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].gesture == ControlGesture::Commit);
    CHECK(recorder.events[1].value == doctest::Approx(0.5));
    CHECK(recorder.events[1].id == "Filter 1 Cutoff");

    // Escape during a drag sends Cancel with the start value. The release sends no Commit.
    slider.mouseDown(mouseEvent(slider, centre, centre));
    slider.mouseDrag(mouseEvent(slider, centre.translated(0.0f, -22.0f), centre, 1, true));
    CHECK(knob->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    slider.mouseUp(mouseEvent(slider, centre.translated(0.0f, -22.0f), centre, 1, true));
    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[2].gesture == ControlGesture::Preview);
    CHECK(recorder.events[3].gesture == ControlGesture::Cancel);
    CHECK(recorder.events[3].value == doctest::Approx(0.4));
    CHECK_FALSE(knob->showsValue());

    // A double-click keeps the value. Alt+click resets the field to its default value.
    slider.mouseDown(mouseEvent(slider, centre, centre, 2));
    slider.mouseUp(mouseEvent(slider, centre, centre, 2));
    CHECK(recorder.events.size() == 4);
    const auto alt = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    slider.mouseDown(mouseEvent(slider, centre, centre, 1, false, alt));
    slider.mouseUp(mouseEvent(slider, centre, centre, 1, false, alt));
    REQUIRE(recorder.events.size() == 5);
    CHECK(recorder.events[4].gesture == ControlGesture::Reset);
    CHECK(recorder.events[4].value == doctest::Approx(cutoff->fixtureValue));
}

TEST_CASE("The arrow keys and the wheel step an editable knob and commit each step")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* cutoff = findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    Recorder recorder;
    auto control = makeControl(*cutoff, makeControlModel(*cutoff, 0.4), recorder.callback());
    auto* knob = dynamic_cast<Knob*>(control.get());
    REQUIRE(knob != nullptr);
    knob->setSize(120, knob->preferredHeight());

    CHECK(knob->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(knob->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].value == doctest::Approx(0.41));
    CHECK(recorder.events[1].gesture == ControlGesture::Commit);
    CHECK(recorder.events[1].value == doctest::Approx(0.399));

    // One wheel notch up commits 3.5% of the range. Shift gives the same notch.
    const auto centre = knob->getLocalBounds().getCentre().toFloat();
    knob->mouseWheelMove(mouseEvent(*knob, centre, centre), wheelUp());
    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[2].gesture == ControlGesture::Commit);
    CHECK(recorder.events[2].value == doctest::Approx(0.435));
    knob->mouseWheelMove(mouseEvent(*knob, centre, centre, 1, false, juce::ModifierKeys::shiftModifier), wheelUp());
    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[3].value == doctest::Approx(0.435));

    // The listener copy of a wheel event from the inner slider does not step a second time.
    auto& slider = sliderOf(*knob);
    knob->mouseWheelMove(mouseEvent(slider, centre, centre), wheelUp());
    CHECK(recorder.events.size() == 4);

    // A read-only field takes no step.
    const auto* level = findControl("Source 3 Granular Grain Size");
    REQUIRE(level != nullptr);
    auto readOnly = makeControl(*level, makeControlModel(*level, level->fixtureValue), recorder.callback());
    readOnly->setSize(120, controlPreferredHeight(*readOnly));
    readOnly->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    readOnly->mouseWheelMove(mouseEvent(*readOnly, centre, centre), wheelUp());
    CHECK(recorder.events.size() == 4);
}

TEST_CASE("A knob with a value grid sends only values on the grid")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    struct GridCase
    {
        const char* id;
        double offGrid;
        double nearest;
        double fineStepUp;
    };
    for (const auto& gridCase : { GridCase { "Fine Tune", 12.37, 12.0, 1.0 },
                                  GridCase { "Filter 1 Keytracking", 0.4537, 0.45, 0.01 } })
    {
        CAPTURE(gridCase.id);
        const auto* spec = findControl(gridCase.id);
        REQUIRE(spec != nullptr);
        REQUIRE(spec->kind == ControlKind::Knob);
        REQUIRE(spec->editability == Editability::Editable);
        REQUIRE(spec->step > 0.0);

        Recorder recorder;
        auto control = makeControl(*spec, makeControlModel(*spec, 0.0), recorder.callback());
        auto* knob = dynamic_cast<Knob*>(control.get());
        REQUIRE(knob != nullptr);
        knob->setSize(120, knob->preferredHeight());
        auto& slider = sliderOf(*knob);
        CHECK(slider.getInterval() == doctest::Approx(spec->step));

        // A drag or an accessibility client sets a value between two steps.
        slider.setValue(gridCase.offGrid, juce::sendNotificationSync);
        REQUIRE(recorder.events.size() == 1);
        CHECK(recorder.events[0].value == doctest::Approx(gridCase.nearest));

        // Shift gives the fine step, which is at least one grid step.
        CHECK(knob->keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
        REQUIRE(recorder.events.size() == 2);
        CHECK(recorder.events[1].value == doctest::Approx(gridCase.fineStepUp));
    }
}
TEST_CASE("A choice field resolves its label before the edit state and its selector sends stored values")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* filterType = findControl("Filter 1 Type");
    const auto* sourceType = findControl("Source 4 Type");
    const auto* octave = findControl("Octave Shift");
    const auto* wave = findControl("LFO 2 Wave Shape");
    REQUIRE(filterType != nullptr);
    REQUIRE(sourceType != nullptr);
    REQUIRE(octave != nullptr);
    REQUIRE(wave != nullptr);

    // The stored token 0.0 of an editable field shows its label.
    FieldValue zero { 0.0 };
    zero.token = "0.0";
    auto model = makeControlModel(*filterType, zero);
    CHECK(model.valueText == "LP12");
    CHECK_FALSE(model.readOnly);
    CHECK(model.enabled);

    // A read-only Sampler shows its label and stays read-only.
    FieldValue sampler { 1.0 };
    sampler.token = "1.0";
    model = makeControlModel(*sourceType, sampler);
    CHECK(model.valueText == "Sampler");
    CHECK(model.readOnly);

    // A blocked dependency shows the label in the disabled state.
    FieldValue blocked { 2.0 };
    blocked.dependenciesHold = false;
    model = makeControlModel(*filterType, blocked);
    CHECK(model.valueText == "BP");
    CHECK_FALSE(model.enabled);

    // An unknown index of an editable field shows the stored token. No choice is selected.
    FieldValue unknown { 15.0 };
    unknown.token = "15.0";
    Recorder recorder;
    auto control = makeControl(*filterType, makeControlModel(*filterType, unknown), recorder.callback());
    auto* selector = dynamic_cast<ComboBox*>(control.get());
    REQUIRE(selector != nullptr);
    CHECK(selector->shownText() == "15.0");
    CHECK(selector->selectedIndex() == -1);

    // The choices keep the field order and send the stored value.
    REQUIRE(selector->choices().size() == filterType->choices.size());
    for (std::size_t index = 0; index < filterType->choices.size(); ++index)
    {
        CHECK(selector->choices()[index].label == text(filterType->choices[index].label));
        CHECK(selector->choices()[index].value == text(filterType->choices[index].raw).getDoubleValue());
    }
    CHECK(selector->menuStyle() == SelectorMenuStyle::FilterGrid);
    CHECK(control->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].value == 14.0);

    // A token that is not a number shows the token and selects no choice, so the first choice is a change.
    FieldValue word { 0.0 };
    word.token = "abc";
    auto wordControl = makeControl(*filterType, makeControlModel(*filterType, word), recorder.callback());
    auto* wordSelector = dynamic_cast<ComboBox*>(wordControl.get());
    REQUIRE(wordSelector != nullptr);
    CHECK(wordSelector->shownText() == "abc");
    CHECK(wordSelector->selectedIndex() == -1);
    CHECK(wordControl->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].value == 0.0);
    recorder.events.pop_back();

    // A read-only selector sends no commit and no reset.
    auto readOnly = makeControl(*sourceType, makeControlModel(*sourceType, sampler), recorder.callback());
    auto* closed = dynamic_cast<ComboBox*>(readOnly.get());
    REQUIRE(closed != nullptr);
    CHECK(closed->shownText() == "SAMPLER");
    for (const auto code : { juce::KeyPress::downKey, juce::KeyPress::deleteKey, juce::KeyPress::returnKey })
        readOnly->keyPressed(juce::KeyPress(code));
    CHECK(closed->openMenu() == nullptr);
    CHECK(recorder.events.size() == 1);

    // An absent field shows no value.
    FieldValue absent;
    absent.present = false;
    CHECK_FALSE(makeControlModel(*filterType, absent).enabled);

    // The wave shape opens its waveform buttons. An integer without choices keeps its stepper.
    auto waves = makeControl(*wave, makeControlModel(*wave, wave->fixtureValue), {});
    REQUIRE(dynamic_cast<ComboBox*>(waves.get()) != nullptr);
    CHECK(dynamic_cast<ComboBox*>(waves.get())->menuStyle() == SelectorMenuStyle::Waveforms);
    CHECK(dynamic_cast<Stepper*>(makeControl(*octave, makeControlModel(*octave, 0.0), {}).get()) != nullptr);
}

TEST_CASE("The factory sets the context callback of a knob only")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* cutoff = findControl("Filter 1 Cutoff");
    const auto* voice = findControl("Voice Mode");
    REQUIRE(cutoff != nullptr);
    REQUIRE(voice != nullptr);
    std::vector<ControlContextRequest> requests;
    const auto callback = [&requests](const ControlContextRequest& request) { requests.push_back(request); };

    auto knob = makeControl(*cutoff, makeControlModel(*cutoff, 0.4), {});
    auto selector = makeControl(*voice, makeControlModel(*voice, 0.0), {});
    CHECK(setControlContextCallback(*knob, callback));
    CHECK_FALSE(setControlContextCallback(*selector, callback));

    CHECK(knob->keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].id == "Filter 1 Cutoff");
    CHECK(requests[0].source == ContextSource::Keyboard);
}
