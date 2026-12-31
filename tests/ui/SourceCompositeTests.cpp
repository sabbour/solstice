#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "components/SegmentedSelector.h"
#include "panels/ControlFactory.h"
#include "panels/FilterCard.h"
#include "panels/MacroPad.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/SourcePanel.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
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

void checkInactivePanel(const juce::Image& on, const juce::Image& off, juce::Rectangle<int> power = {})
{
    const juce::Colour panel(tokens::colour::panel);
    const auto captionBrightness = juce::Colour(tokens::colour::caption).getBrightness();
    int surface = 0, darker = 0, ink = 0, dimmedInk = 0;
    for (int y = 0; y < on.getHeight(); ++y)
        for (int x = 0; x < on.getWidth(); ++x)
        {
            if (power.contains(x, y))
                continue;
            const auto active = on.getPixelAt(x, y);
            const auto inactive = off.getPixelAt(x, y);
            if (active == panel)
            {
                ++surface;
                darker += inactive.getBrightness() < active.getBrightness() * 0.65f;
            }
            if (active.getBrightness() >= captionBrightness)
            {
                ++ink;
                const auto ratio = inactive.getBrightness() / active.getBrightness();
                dimmedInk += ratio > 0.55f && ratio < 0.65f;
            }
        }
    REQUIRE(surface > 0);
    REQUIRE(ink > 0);
    CHECK(darker > surface * 0.75);
    CHECK(dimmedInk > ink * 0.75);
}

// A value control of the source composites: a generated primitive, a selector, or a glyph button.
bool isControl(const juce::Component& component)
{
    return controlModel(component) != nullptr || dynamic_cast<const ComboBox*>(&component) != nullptr
        || dynamic_cast<const SegmentedSelector*>(&component) != nullptr
        || dynamic_cast<const GlyphButton*>(&component) != nullptr;
}

void collectControls(juce::Component& component, std::vector<juce::Component*>& result)
{
    for (auto* child : component.getChildren())
    {
        if (isControl(*child))
            result.push_back(child);
        else
            collectControls(*child, result);
    }
}

std::vector<juce::Component*> controlsOf(juce::Component& component)
{
    std::vector<juce::Component*> result;
    collectControls(component, result);
    return result;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position,
                            std::optional<juce::Point<float>> down = {}, bool dragged = false)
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
             down.value_or(position),
             now,
             1,
             dragged };
}

// Returns true if the control and each parent up to the root are visible.
bool shows(const juce::Component& control, const juce::Component& root)
{
    for (auto* item = &control; item != nullptr && item != &root; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

// Returns the catalog IDs of the controls, with the count of each ID. Other controls, such as the content arrows, have
// no catalog ID.
std::map<juce::String, int> catalogIds(std::initializer_list<juce::Component*> composites)
{
    std::map<juce::String, int> ids;
    for (auto* composite : composites)
        for (auto* control : controlsOf(*composite))
            if (findControl(control->getComponentID().toStdString()) != nullptr)
                ++ids[control->getComponentID()];
    return ids;
}

// Checks that the composites have one control for each visible spec of the section and no control for a hidden spec.
// The repeated suffixes are fields that both the source row and the expanded source show. The elsewhere suffixes are
// fields that another page owns, so these composites show no control for them.
void checkCoverage(std::initializer_list<juce::Component*> composites, const std::string& section,
                   const juce::StringArray& repeated = {}, const juce::StringArray& elsewhere = {})
{
    CAPTURE(section);
    auto ids = catalogIds(composites);
    for (const auto* spec : controlsInSection(section))
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);
        const auto count = ids[id];
        ids.erase(id);
        const auto suffix = id.fromFirstOccurrenceOf(juce::String(section) + " ", false, false);
        // The expanded Sampler and Granular sources show their stored fields, though the catalog hides them.
        if (spec->placement == ControlPlacement::Hidden
            && (id.startsWith(juce::String(section) + " Sampler ") || id.startsWith(juce::String(section) + " Granular ")))
            CHECK(count == 1);
        else if (spec->placement == ControlPlacement::Hidden || elsewhere.contains(suffix))
            CHECK(count == 0);
        else if (repeated.contains(suffix))
            CHECK((count == 1 || count == 2));
        else
            CHECK(count == 1);
    }
    // A control of another section does not belong in these composites.
    for (const auto& [id, count] : ids)
    {
        CAPTURE(id);
        CHECK(count == 0);
    }
}

void checkCoverage(juce::Component& composite, const std::string& section, bool)
{
    checkCoverage({ &composite }, section);
}

} // namespace

TEST_CASE("Each filter card and the macro pad make one control for each visible spec")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int filter = 1; filter <= 2; ++filter)
    {
        FilterCard card(FilterCard::Style::Shared, filter);
        card.setSize(tokens::canvas::filter1.width, tokens::canvas::filter1.height);
        checkCoverage(card, "Filter " + std::to_string(filter), false);
    }

    // The macro pad has five live knobs. The saved Macro N fields move to its advanced area.
    MacroPad pad;
    pad.setSize(600, pad.heightForWidth(600));
    auto documentControls = 0;
    for (const auto* spec : controlsInSection("Macros"))
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);
        auto* control = pad.control(id);
        REQUIRE(control != nullptr);
        ++documentControls;
        CHECK(shows(*control, pad) == !id.startsWith("Macro "));
    }
    CHECK(static_cast<int>(controlsOf(pad).size()) == documentControls + liveMacroCount);
    CHECK(pad.control("Macro 1")->getTitle() == "Saved Macro 1");
    CHECK(pad.control("Macro 4")->getTitle() == "Saved Macro X");
}

TEST_CASE("A filter card draws the response from its Cutoff value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    FilterCard card(FilterCard::Style::Shared, 1);
    std::vector<ControlEvent> actions;
    card.setActionCallback([&actions](const ControlEvent& event) { actions.push_back(event); });
    card.setSize(tokens::canvas::filter1.width, tokens::canvas::filter1.height);

    // The response falls after the cutoff, so a higher cutoff keeps a higher level at the same point.
    const auto levelAt = [&card](double x)
    {
        for (const auto& point : card.response().model().trace)
            if (point.x >= x)
                return point.y;
        return 0.0;
    };
    FilterCardModel low;
    low.values["Filter 1 Cutoff"] = 0.3;
    card.setModel(low);
    const auto lowLevel = levelAt(0.6);
    FilterCardModel high;
    high.values["Filter 1 Cutoff"] = 0.9;
    card.setModel(high);
    CHECK(levelAt(0.6) > lowLevel);
    CHECK_FALSE(card.response().getWantsKeyboardFocus());

    auto* cutoff = card.control("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    CHECK(cutoff->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].id == "Filter 1 Cutoff");
}

TEST_CASE("A filter that is off is dimmed, and it still sends edits")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SolsticeLookAndFeel look;
    for (const auto style : { FilterCard::Style::Source, FilterCard::Style::Shared })
        for (const int number : { 1, 2 })
        {
            const auto prefix = style == FilterCard::Style::Source ? "Source " + juce::String(number) + " Filter "
                                                                   : "Filter " + juce::String(number) + " ";
            CAPTURE(prefix);
            FilterCard card(style, number);
            card.setLookAndFeel(&look);
            std::vector<ControlEvent> actions;
            card.setActionCallback([&actions](const ControlEvent& event) { actions.push_back(event); });
            if (style == FilterCard::Style::Source)
                card.setSize(tokens::canvas::synthCenter.width, 200);
            else
                card.setSize(tokens::canvas::filter1.width, tokens::canvas::filter1.height);

            const auto render = [&card, &prefix](double enabled, float scale)
            {
                FilterCardModel model;
                model.values[prefix + "Enabled"] = enabled;
                card.setModel(model);
                return card.createComponentSnapshot(card.getLocalBounds(), true, scale);
            };
            for (const auto scale : { 1.0f, 0.75f })
            {
                CAPTURE(scale);
                const auto on = render(1.0, scale);
                checkInactivePanel(on, render(0.0, scale));
            }

            auto* cutoff = card.control(prefix + "Cutoff");
            REQUIRE(cutoff != nullptr);
            CHECK(cutoff->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
            REQUIRE(actions.size() == 1);
            CHECK(actions[0].id == prefix + "Cutoff");
        }
}

TEST_CASE("Each source row and its expanded panel make one control for each visible spec of the source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int source = 1; source <= 6; ++source)
    {
        SourceCard row(source);
        SourcePanel panel(source);
        row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);
        panel.setSize(tokens::canvas::synthCenter.width, tokens::canvas::synthCenter.height);
        CHECK(row.section() == "Source " + juce::String(source));
        // The row and the expanded Noise or read-only group both show the type and the noise fields, as EDITOR_UI.md
        // gives them. The previous and next arrows of the source filter both set its tone position.
        checkCoverage({ &row, &panel }, "Source " + std::to_string(source),
                      { "Type", "Noise Type", "Noise Width", "Noise Density", "Filter Tone Post Mode Enabled" },
                      // The ROUTING page owns the source sends.
                      { "to Filter 1 Mixer Gain", "to Filter 2 Mixer Gain", "to FX 1 Mixer Gain", "to FX 2 Mixer Gain",
                        "to Dry Mixer Gain" });
    }
}

TEST_CASE("A source row sends control events, content steps, and source clicks")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard row(1);
    std::vector<SourceCardAction> actions;
    row.setActionCallback([&actions](const SourceCardAction& action) { actions.push_back(action); });
    SourceCardModel model;
    model.values = { { "Source 1 Type", 0.0 }, { "Source 1 Enabled", 1.0 } };
    model.contents = { "Basic Saw", "Digital", "Formant" };
    model.content = 1;
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    auto* level = row.control("Source 1 Level");
    REQUIRE(level != nullptr);
    CHECK(level->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Source 1 Level");

    // The arrows step through the content list. The row sends the new index and keeps its own model.
    row.contentArrow(true).clicked();
    REQUIRE(actions.size() == 2);
    CHECK(std::get<ContentEvent>(actions[1]).source == 0);
    CHECK(std::get<ContentEvent>(actions[1]).content == 2);
    CHECK(row.content().model().value == doctest::Approx(1.0));

    // The badge and the row background select the source.
    REQUIRE(row.badge().onClick);
    row.badge().onClick();
    REQUIRE(actions.size() == 3);
    CHECK(std::get<SelectSource>(actions[2]).click == SourceClick::Badge);
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    REQUIRE(actions.size() == 4);
    CHECK(std::get<SelectSource>(actions[3]).click == SourceClick::Row);
    CHECK_FALSE(std::get<SelectSource>(actions[3]).poweredOff);

    // A powered-off row tells the owner to turn the source on.
    model.values["Source 1 Enabled"] = 0.0;
    row.setModel(model);
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    REQUIRE(actions.size() == 5);
    CHECK(std::get<SelectSource>(actions[4]).poweredOff);

    // A disabled row sends nothing.
    model.enabled = false;
    row.setModel(model);
    row.contentArrow(false).clicked();
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    CHECK(actions.size() == 5);
}

TEST_CASE("A source row has one header line and keeps its power switch bright when off")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SolsticeLookAndFeel look;
    SourceCard row(1);
    row.setLookAndFeel(&look);
    SourceCardModel model;
    model.values = { { "Source 1 Type", 0.0 }, { "Source 1 Enabled", 1.0 } };
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    // As in Equator2, the power switch and the type selector share the header line.
    CHECK(row.header().getHeight() == tokens::editor::compactControlHeight);
    auto* power = row.control("Source 1 Enabled");
    auto* type = row.control("Source 1 Type");
    REQUIRE(power != nullptr);
    REQUIRE(type != nullptr);
    CHECK(power->getBounds().getCentreY() == type->getBounds().getCentreY());
    CHECK(power->getRight() <= type->getX());

    const auto switchArea = row.getLocalArea(power, power->getLocalBounds()).toFloat();
    for (const auto scale : { 1.0f, 0.75f })
    {
        CAPTURE(scale);
        model.values["Source 1 Enabled"] = 1.0;
        row.setModel(model);
        const auto on = row.createComponentSnapshot(row.getLocalBounds(), true, scale);
        model.values["Source 1 Enabled"] = 0.0;
        row.setModel(model);
        const auto off = row.createComponentSnapshot(row.getLocalBounds(), true, scale);
        const auto track = switchArea * scale;
        checkInactivePanel(on, off, track.getSmallestIntegerContainer());

        // The switch stays outside the veil. Its thumb moves from right to left.
        const auto inset = track.getHeight() * 0.5f;
        const auto y = juce::roundToInt(track.getCentreY());
        CHECK(on.getPixelAt(juce::roundToInt(track.getRight() - inset), y).getARGB() == tokens::colour::primaryInk);
        CHECK(off.getPixelAt(juce::roundToInt(track.getX() + inset), y).getARGB() == tokens::colour::caption);
    }
}

TEST_CASE("Turning off the expanded source dims its settings but does not dim its off filter twice")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SolsticeLookAndFeel look;
    SourcePanel panel(1);
    panel.setLookAndFeel(&look);
    panel.setSize(tokens::canvas::synthCenter.width, tokens::canvas::synthCenter.height);
    SourcePanelModel model;
    model.values = { { "Source 1 Type", 0.0 }, { "Source 1 Enabled", 1.0 }, { "Source 1 Filter Enabled", 0.0 } };
    panel.setModel(model);
    const auto settings = panel.fmGroup().getBounds();
    auto* power = panel.filter().control("Source 1 Filter Enabled");
    REQUIRE(power != nullptr);
    const auto thumb = panel.getLocalPoint(power, juce::Point<int>(tokens::size::switchHeight / 2, power->getHeight() / 2));
    const auto on = panel.createComponentSnapshot(panel.getLocalBounds());
    model.values["Source 1 Enabled"] = 0.0;
    panel.setModel(model);
    const auto off = panel.createComponentSnapshot(panel.getLocalBounds());
    checkInactivePanel(on.getClippedImage(settings), off.getClippedImage(settings));
    CHECK(off.getPixelAt(thumb.x, thumb.y).getARGB() == tokens::colour::caption);
    CHECK(on.getPixelAt(thumb.x, thumb.y) == off.getPixelAt(thumb.x, thumb.y));

    model.values["Source 1 Filter Enabled"] = 1.0;
    panel.setModel(model);
    const auto activeThumb = panel.getLocalPoint(power, juce::Point<int>(power->getWidth() - tokens::size::switchHeight / 2,
                                                                        power->getHeight() / 2));
    const auto parentOff = panel.createComponentSnapshot(panel.getLocalBounds());
    model.values["Source 1 Enabled"] = 1.0;
    panel.setModel(model);
    const auto parentOn = panel.createComponentSnapshot(panel.getLocalBounds());
    CHECK(parentOff.getPixelAt(activeThumb.x, activeThumb.y) == parentOn.getPixelAt(activeThumb.x, activeThumb.y));
}

TEST_CASE("A Noise source row has no content arrows and no pitch controls")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard row(6);
    SourceCardModel model;
    model.values = { { "Source 6 Type", 2.0 } };
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    CHECK(row.kind() == SourceKind::Noise);
    CHECK(row.mirrored());
    CHECK_FALSE(row.contentArrow(false).isVisible());
    CHECK_FALSE(row.contentArrow(true).isVisible());
    CHECK_FALSE(row.content().getParentComponent()->isVisible());
    for (const auto* id : { "Source 6 Coarse", "Source 6 Fine", "Source 6 Pitch Keytracking Enabled" })
    {
        CAPTURE(id);
        REQUIRE(row.control(id) != nullptr);
        CHECK_FALSE(row.control(id)->isVisible());
    }
    for (const auto* id : { "Source 6 Noise Type", "Source 6 Noise Width", "Source 6 Noise Density" })
    {
        CAPTURE(id);
        REQUIRE(row.control(id) != nullptr);
        CHECK(row.control(id)->isVisible());
    }

    // The mirrored row reads Level, Pan, the waveform, Width, and Density from left to right.
    CHECK(row.control("Source 6 Level")->getX() < row.control("Source 6 Pan")->getX());
    CHECK(row.control("Source 6 Pan")->getX() < row.waveform().getX());
    CHECK(row.waveform().getRight() <= row.control("Source 6 Noise Width")->getX());
}

TEST_CASE("The macro pad shows descriptions and forwards document control events")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MacroPad pad;
    std::vector<MacroPadAction> actions;
    pad.setActionCallback([&actions](const MacroPadAction& action) { actions.push_back(action); });

    MacroPadModel model;
    model.descriptions = { { "Macro 1", "Filter Motion" }, { "Unknown", "Ignored" } };
    model.pad.id = "Macros XY";
    pad.setModel(model);
    pad.setSize(600, pad.heightForWidth(600));
    CHECK(pad.shownDescriptions() == juce::StringArray { "Macro 1: Filter Motion" });

    // The VST3 proof covers the Randomise fields, so a key step to the next choice sends one document control event.
    auto* randomise = pad.control("Randomise 1");
    REQUIRE(randomise != nullptr);
    REQUIRE(controlModel(*randomise) != nullptr);
    CHECK_FALSE(controlModel(*randomise)->readOnly);
    randomise->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Randomise 1");
    actions.clear();

    pad.advanced().disclosure().onClick();
    REQUIRE(actions.size() == 1);
    CHECK(std::get<AdvancedEvent>(actions[0]).id == "Macros");

    model.enabled = false;
    pad.setModel(model);
    CHECK_FALSE(pad.pad().model().enabled);
    CHECK_FALSE(pad.liveKnob(0).model().enabled);
}

TEST_CASE("A macro gesture sends live macro actions and no document action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MacroPad pad;
    std::vector<MacroPadAction> actions;
    pad.setActionCallback([&actions](const MacroPadAction& action) { actions.push_back(action); });

    MacroPadModel model;
    model.pad.id = "Macros XY";
    model.live.values = { 0.2, 0.0, 0.0, 0.3, 0.6 };
    pad.setModel(model);
    pad.setSize(600, pad.heightForWidth(600));

    const auto live = [&actions]
    {
        std::vector<MacroAction> result;
        for (const auto& action : actions)
        {
            CHECK_FALSE(std::holds_alternative<ControlEvent>(action));
            if (const auto* macro = std::get_if<MacroAction>(&action))
                result.push_back(*macro);
        }
        return result;
    };

    auto& first = pad.liveKnob(0);
    CHECK(first.getComponentID() == "Synth Macro 1");
    CHECK(first.model().label == "Macro 1");
    CHECK(first.model().valueText == "20%");

    // A knob drag sends a live Preview and a live Commit for Macro 1.
    auto* slider = dynamic_cast<juce::Slider*>(first.getChildComponent(0));
    REQUIRE(slider != nullptr);
    const auto centre = slider->getLocalBounds().getCentre().toFloat();
    slider->mouseDown(mouseEvent(*slider, centre));
    slider->mouseDrag(mouseEvent(*slider, centre.translated(0.0f, -11.0f), centre, true));
    slider->mouseUp(mouseEvent(*slider, centre.translated(0.0f, -11.0f), centre, true));
    auto sent = live();
    REQUIRE(sent.size() == 2);
    CHECK(sent[0].macro == 0);
    CHECK(sent[0].gesture == ControlGesture::Preview);
    CHECK(sent[0].gestureId != 0);
    CHECK(sent[0].value == doctest::Approx(0.3));
    CHECK(sent[1].gesture == ControlGesture::Commit);
    CHECK(sent[1].gestureId == sent[0].gestureId);
    CHECK(sent[1].value == doctest::Approx(0.3));

    // A pad step sends Macro X and Macro Y. The X and Y knobs follow the pad.
    actions.clear();
    CHECK(pad.pad().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    sent = live();
    REQUIRE(sent.size() == 2);
    CHECK(sent[0].macro == 3);
    CHECK(sent[0].gestureId == 0);
    CHECK(sent[0].value == doctest::Approx(0.35));
    CHECK(sent[1].macro == 4);
    CHECK(sent[1].value == doctest::Approx(0.6));
    CHECK(pad.liveKnob(3).model().value == doctest::Approx(0.35));

    // A Macro Y key step moves the pad.
    actions.clear();
    CHECK(pad.liveKnob(4).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    sent = live();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].macro == 4);
    CHECK(pad.pad().model().y == doctest::Approx(0.61));

    // Without the host, the live controls are disabled and send nothing.
    actions.clear();
    model.live.available = false;
    pad.setModel(model);
    CHECK_FALSE(pad.liveKnob(0).model().enabled);
    CHECK_FALSE(pad.pad().model().enabled);
    pad.liveKnob(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    pad.pad().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    CHECK(actions.empty());
    // The document controls stay available.
    REQUIRE(pad.control("Randomise 1") != nullptr);
    CHECK(pad.control("Randomise 1")->isEnabled());
}
TEST_CASE("Piano keytracking forwards curve node events and piano gestures")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    for (int index = 1; index <= 4; ++index)
        model.curves.push_back({ "Curve " + juce::String(index), "Curve " + juce::String(index), { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    // Four curves use one row at the editor width.
    REQUIRE(tile.graph(3) != nullptr);
    CHECK(tile.graph(4) == nullptr);
    CHECK(tile.graph(0)->getY() == tile.graph(3)->getY());
    CHECK(tile.keyboard().getY() > tile.graph(0)->getBottom());

    auto* graph = tile.graph(2);
    graph->selectNode(1);
    CHECK(graph->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    const auto* node = std::get_if<NodeEvent>(&actions[0]);
    REQUIRE(node != nullptr);
    CHECK(node->id == "Curve 3");
    CHECK(node->node == 1);

    CHECK(tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 2);
    const auto* note = std::get_if<PianoGestureAction>(&actions[1]);
    REQUIRE(note != nullptr);
    CHECK(note->id == "Keytracking Piano");
    CHECK(note->phase == PianoGesturePhase::Start);

    // A disable ends the gesture. The owner must get the End.
    auto disabled = model;
    disabled.enabled = false;
    tile.setModel(disabled);
    REQUIRE(actions.size() == 3);
    const auto* release = std::get_if<PianoGestureAction>(&actions[2]);
    REQUIRE(release != nullptr);
    CHECK(release->phase == PianoGesturePhase::End);
    tile.setModel(model);

    // A narrow tile puts the four curves in two rows.
    tile.setSize(600, tile.heightForWidth(600));
    CHECK(tile.graph(2)->getY() > tile.graph(0)->getY());
}

TEST_CASE("A read-only preset blocks curve edits and still plays the keytracking piano")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    model.curves.push_back({ "Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    model.readOnly = true;
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    auto* graph = tile.graph(0);
    REQUIRE(graph != nullptr);
    CHECK(graph->model().readOnly);
    graph->selectNode(1);
    graph->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(actions.empty());

    CHECK(tile.keyboard().model().enabled);
    tile.keyboard().setSpaceKeyState([] { return false; });
    tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    tile.keyboard().keyStateChanged(false);
    REQUIRE(actions.size() == 2);
    const auto* start = std::get_if<PianoGestureAction>(&actions[0]);
    const auto* end = std::get_if<PianoGestureAction>(&actions[1]);
    REQUIRE(start != nullptr);
    REQUIRE(end != nullptr);
    CHECK(start->phase == PianoGesturePhase::Start);
    CHECK(end->phase == PianoGesturePhase::End);
}

TEST_CASE("Piano keytracking dims only the piano and shows its status when VST3 is not ready")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    model.curves.push_back({ "Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    model.pianoEnabled = false;
    model.pianoStatus = "Waiting for VST3...";
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    REQUIRE(tile.graph(0) != nullptr);
    CHECK(tile.graph(0)->model().enabled);
    CHECK_FALSE(tile.keyboard().model().enabled);
    CHECK(tile.keyboard().model().statusCaption == "Waiting for VST3...");
    CHECK(tile.keyboard().getTooltip() == "Waiting for VST3...");
    CHECK(tile.keyboard().announcement().contains("Waiting for VST3..."));
    tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    CHECK(tile.keyboard().gestureCount() == 0);
    CHECK(actions.empty());

    model.pianoEnabled = true;
    model.pianoStatus.clear();
    tile.setModel(model);
    CHECK(tile.keyboard().model().enabled);
    CHECK(tile.keyboard().model().statusCaption.isEmpty());
}

TEST_CASE("SourceCard offers the four source types when the owner accepts a type change")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard card(1);

    auto typeBox = [&card]() -> ComboBox*
    {
        auto* clip = dynamic_cast<LabelClip*>(card.control("Source 1 Type"));
        return clip != nullptr ? dynamic_cast<ComboBox*>(&clip->control()) : nullptr;
    };
    const auto unsupported = [](const ControlModel& model)
    {
        return model.help.has_value()
            && std::any_of(model.help->notices.begin(), model.help->notices.end(),
                           [](const HelpNotice& notice) { return notice.kind == HelpNoticeKind::Unsupported; });
    };

    for (const double storedType : { 0.0, 1.0, 2.0, 3.0 })
    {
        CAPTURE(storedType);
        SourceCardModel model;
        model.values = { { "Source 1 Type", storedType }, { "Source 1 Enabled", 1.0 } };
        model.typeEditable = true;
        card.setModel(model);
        REQUIRE(typeBox() != nullptr);
        CHECK_FALSE(typeBox()->model().readOnly);
        CHECK_FALSE(unsupported(typeBox()->model()));
        REQUIRE(typeBox()->choices().size() == 4);
        const std::array<const char*, 4> labels { "Wavetable", "Sampler", "Noise", "Granular" };
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            CHECK(typeBox()->choices()[index].label == labels[index]);
            CHECK(typeBox()->choices()[index].value == doctest::Approx(static_cast<double>(index)));
            CHECK(typeBox()->choices()[index].enabled);
        }

        // Without the owner, the type stays read-only.
        model.typeEditable = false;
        card.setModel(model);
        REQUIRE(typeBox() != nullptr);
        CHECK(typeBox()->model().readOnly);
        CHECK(typeBox()->choices().size() == 4);
    }
}

TEST_CASE("A Sampler or Granular row lists the instruments and sends no event for one that is not available")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard row(1);
    std::vector<SourceCardAction> actions;
    row.setActionCallback([&actions](const SourceCardAction& action) { actions.push_back(action); });
    SourceCardModel model;
    model.values = { { "Source 1 Type", 3.0 }, { "Source 1 Enabled", 1.0 } };
    model.contents = { "Grand Piano", "Lost Strings", "Glass Bell" };
    model.contentAvailable = { true, false, true };
    model.content = 0;
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    REQUIRE(row.content().choices().size() == 3);
    CHECK_FALSE(row.content().model().readOnly);
    CHECK(row.content().choices()[0].enabled);
    CHECK_FALSE(row.content().choices()[1].enabled);
    CHECK(row.content().choices()[2].enabled);

    // The next arrow goes past the instrument that is not available and sends the Instrument kind.
    row.contentArrow(true).clicked();
    REQUIRE(actions.size() == 1);
    const auto next = std::get<ContentEvent>(actions[0]);
    CHECK(next.source == 0);
    CHECK(next.content == 2);
    CHECK(next.kind == ContentKind::Instrument);

    // A key step on the selector also goes past it.
    CHECK(row.content().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 2);
    CHECK(std::get<ContentEvent>(actions[1]).content == 2);

    // A Sampler source that stores the missing instrument shows it with a notice, and its arrows go to the available
    // instruments.
    model.values["Source 1 Type"] = 1.0;
    model.content = 1;
    row.setModel(model);
    CHECK(row.content().model().value == doctest::Approx(1.0));
    CHECK(row.content().shownText() == "Lost Strings");
    const auto& help = row.content().model().help;
    REQUIRE(help.has_value());
    CHECK(std::any_of(help->notices.begin(), help->notices.end(),
                      [](const HelpNotice& notice)
                      {
                          return notice.kind == HelpNoticeKind::DisabledDependency
                              && notice.reason.contains("not on this computer");
                      }));
    row.contentArrow(false).clicked();
    REQUIRE(actions.size() == 3);
    CHECK(std::get<ContentEvent>(actions[2]).content == 0);
    CHECK(std::get<ContentEvent>(actions[2]).kind == ContentKind::Instrument);

    // A Wavetable source still sends the Wavetable kind.
    model.values["Source 1 Type"] = 0.0;
    model.contentAvailable.clear();
    model.content = 0;
    row.setModel(model);
    row.contentArrow(true).clicked();
    REQUIRE(actions.size() == 4);
    CHECK(std::get<ContentEvent>(actions[3]).content == 1);
    CHECK(std::get<ContentEvent>(actions[3]).kind == ContentKind::Wavetable);
}

TEST_CASE("A Sampler or Granular panel edits the per-source fields, and a powered-off panel still sends edits")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourcePanel panel(1);
    std::vector<ControlEvent> events;
    panel.setActionCallback([&events](const ControlEvent& event) { events.push_back(event); });
    panel.setSize(tokens::canvas::synthCenter.width, tokens::canvas::synthCenter.height);

    // Source 1 has no Granular fields in the catalog. The panel uses the per-source copies.
    SourcePanelModel model;
    model.values = { { "Source 1 Type", 3.0 }, { "Source 1 Enabled", 1.0 } };
    FieldValue missing;
    missing.present = false;
    model.values["Source 1 Granular Scan Rate"] = missing;
    model.contentName = "Grand Piano";
    panel.setModel(model);
    CHECK(panel.sampleGroup().isVisible());
    CHECK_FALSE(panel.readOnlyGroup().isVisible());
    CHECK_FALSE(panel.isPoweredOff());

    auto* rate = panel.control("Source 1 Granular Rate");
    REQUIRE(rate != nullptr);
    CHECK(shows(*rate, panel));
    REQUIRE(controlModel(*rate) != nullptr);
    CHECK_FALSE(controlModel(*rate)->readOnly);
    CHECK(rate->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Source 1 Granular Rate");

    // MODE has the Note and Index choices, so it is editable. A field that the preset does not have stays hidden.
    auto* note = panel.control("Source 1 Granular Note or Index");
    REQUIRE(note != nullptr);
    auto* mode = dynamic_cast<SegmentedSelector*>(&dynamic_cast<LabelClip*>(note)->control());
    REQUIRE(mode != nullptr);
    CHECK_FALSE(mode->model().readOnly);
    auto* scan = panel.control("Source 1 Granular Scan Rate");
    REQUIRE(scan != nullptr);
    CHECK_FALSE(scan->isVisible());

    // A Sampler source shows its two fields and no Granular field.
    model.values["Source 1 Type"] = 1.0;
    panel.setModel(model);
    auto* offset = panel.control("Source 1 Sampler Start Offset");
    REQUIRE(offset != nullptr);
    CHECK(shows(*offset, panel));
    CHECK_FALSE(shows(*panel.control("Source 1 Granular Rate"), panel));

    // A powered-off source draws dimmed, but its controls keep the stored value and still send an edit.
    model.values["Source 1 Enabled"] = 0.0;
    model.values["Source 1 Sampler Start Offset"] = 0.25;
    panel.setModel(model);
    CHECK(panel.isPoweredOff());
    REQUIRE(controlModel(*offset) != nullptr);
    CHECK(controlModel(*offset)->enabled);
    CHECK(controlModel(*offset)->value == doctest::Approx(0.25));
    CHECK_FALSE(panel.sampleDisplay().model().enabled);
    CHECK(offset->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(events.size() == 2);
    CHECK(events[1].id == "Source 1 Sampler Start Offset");

    // As in Equator2, Start Offset and the +12DB BOOST switch sit under the full-width display.
    model.values["Source 1 Enabled"] = 1.0;
    model.values["Source 1 Sampler Normalisation Gain"] = 0.0;
    panel.setModel(model);
    auto* boost = panel.control("Source 1 Sampler Normalisation Gain");
    REQUIRE(boost != nullptr);
    CHECK(shows(*boost, panel));
    const auto display = panel.getLocalArea(&panel.sampleDisplay(), panel.sampleDisplay().getLocalBounds());
    CHECK(display.getWidth() > panel.getWidth() / 2);
    for (auto* control : { offset, boost })
        CHECK(panel.getLocalArea(control, control->getLocalBounds()).getY() >= display.getBottom());
    CHECK(boost->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(events.size() == 3);
    CHECK(events[2].id == "Source 1 Sampler Normalisation Gain");
    CHECK(events[2].value == 1.0);
}

TEST_CASE("A Granular panel has the Equator2 columns, units, grain window, and grain shape")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourcePanel panel(2);
    std::vector<ControlEvent> events;
    panel.setActionCallback([&events](const ControlEvent& event) { events.push_back(event); });
    panel.setSize(tokens::canvas::synthCenter.width, tokens::canvas::synthCenter.height);

    SourcePanelModel model;
    model.values = { { "Source 2 Type", 3.0 },
                     { "Source 2 Enabled", 1.0 },
                     { "Source 2 Granular Sampler Index", 0.5 },
                     { "Source 2 Granular Note or Index", 0.0 },
                     { "Source 2 Granular Grain Direction", 0.25 },
                     { "Source 2 Granular Scan Rate", 0.75 },
                     { "Source 2 Granular Position", 0.3 },
                     { "Source 2 Granular Start Position Random Depth", 0.1 },
                     { "Source 2 Granular Rate", 15.0 / 99.0 },
                     { "Source 2 Granular BPM Sync Enabled", 0.0 },
                     { "Source 2 Granular Grain Size", 7.9 / 15.9 },
                     { "Source 2 Granular Grain Shape", 0.5 },
                     { "Source 2 Granular Grain Tilt", 0.0 },
                     { "Source 2 Granular Stereo Width", 1.0 },
                     { "Source 2 Granular Update Grain Pitch", 0.0 },
                     { "Source 2 Granular Pitch Random Depth", 1.0 / 240.0 } };
    model.contentName = "Nylon Guitar";
    panel.setModel(model);
    REQUIRE(panel.granularGroup().isVisible());

    const auto bounds = [&panel](const char* suffix)
    {
        auto* control = panel.control(juce::String("Source 2 Granular ") + suffix);
        REQUIRE(control != nullptr);
        CHECK(shows(*control, panel));
        return panel.getLocalArea(control->getParentComponent(), control->getBounds());
    };
    const auto column = [](tokens::canvas::Bounds area)
    {
        return juce::Rectangle<int>(area.x, area.y, area.width, area.height)
            - juce::Point<int>(tokens::canvas::synthCenter.x, tokens::canvas::synthCenter.y);
    };
    // Each control sits in its Equator2 column, from top to bottom.
    const std::pair<tokens::canvas::Bounds, std::vector<std::vector<const char*>>> columns[] {
        { tokens::canvas::granularLeft, { { "Sampler Index" }, { "Note or Index" }, { "Grain Direction" } } },
        { tokens::canvas::granularMiddle,
          { { "Scan Rate", "Position", "Start Position Random Depth" },
            { "Rate", "BPM Sync Enabled", "Grain Size" },
            { "Grain Shape", "Grain Tilt" } } },
        { tokens::canvas::granularRight, { { "Stereo Width" }, { "Update Grain Pitch" }, { "Pitch Random Depth" } } },
    };
    for (const auto& [area, rows] : columns)
    {
        const auto box = column(area);
        auto previous = box.getY() - 1;
        for (const auto& row : rows)
        {
            auto left = box.getX() - 1;
            for (const auto* suffix : row)
            {
                CAPTURE(suffix);
                const auto control = bounds(suffix);
                CHECK(box.contains(control.getCentre()));
                CHECK(control.getCentreY() > previous);
                CHECK(control.getCentreX() > left);
                left = control.getCentreX();
            }
            previous = bounds(row.front()).getCentreY();
        }
    }
    // The display is above the columns and the grain shape preview is between Shape and Tilt.
    const auto display = panel.getLocalArea(&panel.sampleDisplay(), panel.sampleDisplay().getLocalBounds());
    CHECK(display.getBottom() <= column(tokens::canvas::granularLeft).getY());
    const auto preview = panel.getLocalArea(&panel.grainShape(), panel.grainShape().getLocalBounds());
    CHECK(preview.getX() > bounds("Grain Shape").getCentreX());
    CHECK(preview.getRight() < bounds("Grain Tilt").getCentreX());
    CHECK(panel.contentLine().getText() == "Nylon Guitar");
    CHECK(display.contains(panel.getLocalArea(&panel.contentLine(), panel.contentLine().getLocalBounds())));

    // The values use the Equator2 units.
    const auto value = [&panel](const char* suffix)
    {
        const auto* model = controlModel(*panel.control(juce::String("Source 2 Granular ") + suffix));
        REQUIRE(model != nullptr);
        CHECK_FALSE(model->readOnly);
        return model->valueText;
    };
    CHECK(value("Rate") == "16.00 Hz");
    CHECK(value("Grain Size") == "x8.00");
    CHECK(value("Scan Rate") == "+1.00");
    CHECK(value("Grain Direction") == "75:25");
    CHECK(value("Pitch Random Depth") == "0.10 st");
    CHECK(value("Position") == "30%");

    // The grain window covers Position minus Rnd. Pos. to Position plus Rnd. Pos.
    CHECK(panel.grainWindow().getStart() == doctest::Approx(0.2));
    CHECK(panel.grainWindow().getEnd() == doctest::Approx(0.4));

    // Tilt 0 puts the grain peak at the start, and Shape 0.5 gives a straight fall.
    const auto peak = [&panel]
    {
        const auto& trace = panel.grainShape().model().trace;
        REQUIRE_FALSE(trace.empty());
        return std::max_element(trace.begin(), trace.end(), [](auto a, auto b) { return a.y < b.y; })->x;
    };
    CHECK(peak() == doctest::Approx(0.0));
    const auto& straight = panel.grainShape().model().trace;
    const auto middle = std::find_if(straight.begin(), straight.end(), [](auto point) { return point.x >= 0.5; });
    REQUIRE(middle != straight.end());
    CHECK(middle->y == doctest::Approx(1.0 - middle->x));

    // The preview uses the engine window: Shape 0 is close to a rectangle and Shape 1 is a narrow spike.
    const auto middleOfFall = [&panel]
    {
        const auto& trace = panel.grainShape().model().trace;
        const auto point = std::find_if(trace.begin(), trace.end(), [](auto p) { return p.x >= 0.5; });
        REQUIRE(point != trace.end());
        REQUIRE(point->x == doctest::Approx(0.5));
        return point->y;
    };
    model.values["Source 2 Granular Grain Shape"] = 0.0;
    panel.setModel(model);
    CHECK(middleOfFall() == doctest::Approx(0.5 / (0.5 + 0.5 * 0.05)).epsilon(1.0e-5));
    model.values["Source 2 Granular Grain Shape"] = 1.0;
    panel.setModel(model);
    CHECK(middleOfFall() == doctest::Approx(0.5 / (0.5 + 0.5 * 20.0)).epsilon(1.0e-5));
    model.values["Source 2 Granular Grain Shape"] = 0.5;

    // With SYNC on, Rate shows its beat division. Rate 1 gives 1/32 beat and Rate 0 gives 4 beats.
    model.values["Source 2 Granular BPM Sync Enabled"] = 1.0;
    model.values["Source 2 Granular Rate"] = 1.0;
    model.values["Source 2 Granular Grain Tilt"] = 1.0;
    panel.setModel(model);
    CHECK(value("Rate") == "1/32 beats");
    CHECK(peak() == doctest::Approx(1.0));
    model.values["Source 2 Granular Rate"] = 0.0;
    panel.setModel(model);
    CHECK(value("Rate") == "4 beats");

    // MODE sends Index, and the SYNC and UPDATE PITCH switches send their fields.
    auto* mode = dynamic_cast<SegmentedSelector*>(
        &dynamic_cast<LabelClip*>(panel.control("Source 2 Granular Note or Index"))->control());
    REQUIRE(mode != nullptr);
    CHECK(mode->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Source 2 Granular Note or Index");
    CHECK(events[0].value == 1.0);
    for (const auto* suffix : { "Update Grain Pitch", "BPM Sync Enabled" })
    {
        CAPTURE(suffix);
        auto* toggle = panel.control(juce::String("Source 2 Granular ") + suffix);
        REQUIRE(toggle != nullptr);
        CHECK(toggle->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
        CHECK(events.back().id == juce::String("Source 2 Granular ") + suffix);
    }
}