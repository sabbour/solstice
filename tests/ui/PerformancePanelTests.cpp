#include <doctest/doctest.h>

#include "panels/PerformancePanel.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace
{
using namespace solstice::ui;

PerformancePanelModel basicModel()
{
    PerformancePanelModel model;
    model.patternLayers = PerformanceSettings {}.layers;
    model.playableScales[0] = true;
    model.playableScales[1] = true;
    return model;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down, bool dragged)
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

juce::KeyPress key(int code)
{
    return juce::KeyPress(code);
}

juce::String accessibleValue(juce::Component& component)
{
    const auto handler = component.createAccessibilityHandler();
    if (handler == nullptr || handler->getValueInterface() == nullptr)
        return {};
    return handler->getValueInterface()->getCurrentValueAsString();
}
} // namespace

TEST_CASE("PERFORM layer tabs follow the arrow keys and announce the layer, its Hits, and silence")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    panel.setModel(basicModel());
    std::vector<PerformancePanelAction> actions;
    panel.setActionCallback([&actions](const PerformancePanelAction& action) { actions.push_back(action); });

    CHECK(panel.selectedLayer() == 0);
    CHECK(panel.layerTab(0).model().selected);
    CHECK(performanceLayerAnnouncement(panel.model().settings, 0) == "Layer 1 Hits, 24");

    // Right moves to Layer 2 and selects it. Selecting a tab changes no setting.
    CHECK(panel.layerTab(0).keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(panel.selectedLayer() == 1);
    CHECK(panel.layerTab(1).model().selected);
    CHECK(accessibleValue(panel.ring()) == "Layer 2 Hits, 0, silent");
    CHECK(panel.hits().model().value == 0.0);
    CHECK(actions.empty());

    // End reaches Layer 3. The Hold names say which Hold they are.
    CHECK(panel.layerTab(1).keyPressed(key(juce::KeyPress::endKey)));
    CHECK(panel.selectedLayer() == 2);
    CHECK(panel.patternHold().getTitle() == "Pattern Hold");
    CHECK(panel.effectHold(1).getTitle() == "Reverb Hold");
    CHECK(panel.effectHold(1).model().value == 0.0);
}

TEST_CASE("PERFORM marks a changed pattern with a star and reads the Hits of the selected layer")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    panel.setModel(model);
    CHECK(panel.pattern().shownText() == "Basic Triplets");

    model.settings.layers[1].hits = 12;
    model.settings.layers[1].offset = 1;
    panel.setModel(model);
    CHECK(panel.pattern().shownText() == "Basic Triplets*");

    panel.selectLayer(1);
    CHECK(accessibleValue(panel.ring()) == "Layer 2 Hits, 12");
}

TEST_CASE("PERFORM edits each pattern route on its own layer and keeps playback out of the base")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.arpeggiator = true;
    panel.setModel(model);
    int edits = 0;
    panel.setActionCallback([&](const PerformancePanelAction& action)
    {
        REQUIRE(std::holds_alternative<PerformanceSettingsChange>(action));
        CHECK(std::get<PerformanceSettingsChange>(action).settings == panel.model().settings);
        ++edits;
    });
    REQUIRE(panel.routesView().keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK_FALSE(panel.ring().isVisible());
    auto* tile = panel.routesView().getParentComponent();
    const std::array<const char*, 4> names { "rate", "gate", "hits", "offset" };
    const std::array<int, 4> sources { 1, 5, 10, 12 };
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const auto id = "perform.route." + juce::String(names[i]);
        auto* source = dynamic_cast<ComboBox*>(tile->findChildWithID(id + ".source"));
        auto* amount = dynamic_cast<Stepper*>(tile->findChildWithID(id + ".amount"));
        auto* bypass = dynamic_cast<Toggle*>(tile->findChildWithID(id + ".bypass"));
        REQUIRE(source != nullptr);
        REQUIRE(amount != nullptr);
        REQUIRE(bypass != nullptr);
        CHECK(source->isVisible());
        CHECK_FALSE(amount->model().enabled);
        for (int n = 0; n < sources[i]; ++n)
            REQUIRE(source->keyPressed(key(juce::KeyPress::downKey)));
        REQUIRE(amount->keyPressed(key(juce::KeyPress::leftKey)));
        CHECK(source->model().note.contains("Unavailable"));
        REQUIRE(bypass->keyPressed(key(juce::KeyPress::spaceKey)));
        const auto& route = panel.model().settings.routes[0][i];
        CHECK(route.source == sources[i]);
        CHECK(route.amount == -1);
        CHECK(route.bypassed);
        panel.selectLayer(2);
        CHECK(source->shownText() == "None");
        panel.selectLayer(0);
        CHECK(bypass->isOn());
        REQUIRE(bypass->keyPressed(key(juce::KeyPress::spaceKey)));
        REQUIRE(source->keyPressed(key(juce::KeyPress::downKey)));
        CHECK(route.amount == -1);
        CHECK(route.source == sources[i] + 1);
        REQUIRE(source->keyPressed(key(juce::KeyPress::deleteKey)));
        CHECK(route.source == 0);
        CHECK(route.amount == 0);
        CHECK_FALSE(route.bypassed);
    }
    CHECK(panel.model().settings == model.settings);
    const auto before = edits;
    model.settings.routes[0][2] = { 12, -24 };
    panel.setModel(model);
    PerformancePlayback playback;
    playback.availableSources = 1U << 12;
    playback.steps[0] = 0;
    playback.effective[0].hits = 0;
    panel.setPlayback(playback);
    auto* source = dynamic_cast<ComboBox*>(tile->findChildWithID("perform.route.hits.source"));
    REQUIRE(source != nullptr);
    CHECK(source->model().note.contains("Active. Base 24. Now 0"));
    REQUIRE(panel.routesView().keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK(accessibleValue(panel.ring()) == "Layer 1 Hits, 0, silent");
    playback.effective[0].hits = 12;
    panel.setPlayback(playback);
    CHECK(accessibleValue(panel.ring()) == "Layer 1 Hits, 12");
    panel.setPlayback({});
    CHECK(accessibleValue(panel.ring()) == "Layer 1 Hits, 24");
    CHECK(panel.model().settings == model.settings);
    CHECK(edits == before);
}

TEST_CASE("PERFORM draws 16 positions for a Straight layer and 24 for a Triplet layer")
{
    PerformanceLayerSettings layer;
    layer.hits = 5;
    layer.feel = 0;
    REQUIRE(performanceRingLength(layer) == 16);
    std::vector<int> hits;
    for (int position = 0; position < performanceRingLength(layer); ++position)
        if (performanceIsHit(layer, position))
            hits.push_back(position);
    CHECK(hits == std::vector<int> { 0, 4, 7, 10, 13 });

    // Offset 16 on a 16-position ring is no rotation. Hits at or above the length play every position.
    layer.offset = 16;
    CHECK(performanceIsHit(layer, 0));
    layer.hits = 32;
    for (int position = 0; position < 16; ++position)
        CHECK(performanceIsHit(layer, position));

    layer.feel = 2;
    CHECK(performanceRingLength(layer) == 24);
    layer.feel = 1;
    CHECK(performanceRingLength(layer) == 16);
    layer.fineSubdivision = 7; // 1/12 beat
    CHECK(performanceRingLength(layer) == 24);
    layer.fineSubdivision = 6; // 1/16 beat
    CHECK(performanceRingLength(layer) == 16);
}

TEST_CASE("PERFORM collapses the Arpeggiator to its title row and keeps the pattern playing")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.arpeggiator = true;
    panel.setModel(model);
    std::vector<PerformancePanelAction> actions;
    panel.setActionCallback([&actions](const PerformancePanelAction& action) { actions.push_back(action); });

    REQUIRE(panel.layerTab(0).isVisible());
    panel.collapseButton().press();
    CHECK(panel.arpeggiatorCollapsed());
    CHECK_FALSE(panel.layerTab(0).getParentComponent()->isVisible());
    CHECK_FALSE(panel.hits().isVisible());
    CHECK(panel.collapseButton().isVisible());
    CHECK(panel.collapseButton().model().label == "Expand Arpeggiator");
    // The view state sends no setting, so the pattern keeps playing.
    CHECK(actions.empty());
    panel.collapseButton().press();
    CHECK(panel.layerTab(0).getParentComponent()->isVisible());
}

TEST_CASE("PERFORM shows one large pad in Single and four pads in Multi with the same assignments")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.effects = true;
    model.settings.pads[1].hold = true;
    model.settings.pads[1].x = 0.7f;
    panel.setModel(model);

    CHECK(panel.effectPad(0).isVisible());
    CHECK_FALSE(panel.singlePad().isVisible());
    CHECK(panel.effectsView().keyPressed(key(juce::KeyPress::leftKey)));
    CHECK(panel.effectsSingle());
    CHECK(panel.singlePad().isVisible());
    CHECK_FALSE(panel.effectPad(0).isVisible());
    CHECK(panel.singlePad().model().xLabel == "Cutoff");
    panel.effectArrow(1).press();
    CHECK(panel.selectedEffect() == 1);
    CHECK(panel.singlePad().model().xLabel == "Decay");
    CHECK(panel.singlePad().model().x == doctest::Approx(0.7));
    CHECK(panel.effectArrow(1).model().selected);
    // The large pad fills the height of its area.
    CHECK(panel.singlePad().padBounds().getHeight() > static_cast<float>(tokens::size::xyPad));
    CHECK(panel.effectHold(1).model().value == 1.0);
}

TEST_CASE("PERFORM macro faders send one gesture ID for each drag")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    panel.setModel(basicModel());
    std::vector<MacroAction> macros;
    panel.setActionCallback([&macros](const PerformancePanelAction& action)
    {
        if (const auto* macro = std::get_if<MacroAction>(&action))
            macros.push_back(*macro);
    });

    // X and Y share the pad. One drag sends Preview, then Commit, with one ID for each macro.
    auto& pad = panel.macroPad();
    const auto centre = pad.padBounds().getCentre();
    const auto corner = pad.padBounds().getTopRight();
    pad.mouseDown(mouseEvent(pad, centre, centre, false));
    pad.mouseDrag(mouseEvent(pad, corner, centre, true));
    pad.mouseUp(mouseEvent(pad, corner, centre, true));
    REQUIRE(macros.size() >= 4);
    CHECK(macros.front().macro == 3);
    CHECK(macros.front().gesture == ControlGesture::Preview);
    CHECK(macros.front().gestureId != 0);
    CHECK(macros.back().macro == 4);
    CHECK(macros.back().gesture == ControlGesture::Commit);
    for (const auto& macro : macros)
        CHECK(macro.gestureId == (macro.macro == 3 ? macros.front().gestureId : macros[1].gestureId));
    CHECK(macros.front().gestureId != macros[1].gestureId);

    // A live value from the engine shows on the fader.
    auto live = basicModel().live;
    live.values[0] = 0.25;
    panel.setLiveMacros(live);
    CHECK(panel.model().live.values[0] == doctest::Approx(0.25));
}

TEST_CASE("PERFORM ends a pad contact when a press releases without a move")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.effects = true;
    panel.setModel(model);
    std::vector<PerformanceSettings> sent;
    panel.setActionCallback([&sent](const PerformancePanelAction& action)
    {
        if (const auto* change = std::get_if<PerformanceSettingsChange>(&action))
            sent.push_back(change->settings);
    });

    // The press lands on the stored point, so the point does not move.
    auto& pad = panel.effectPad(0);
    const auto point = pad.pointForValue(0.0, 0.0);
    pad.mouseDown(mouseEvent(pad, point, point, false));
    REQUIRE_FALSE(sent.empty());
    CHECK(sent.back().pads[0].contact);
    pad.mouseUp(mouseEvent(pad, point, point, false));
    CHECK_FALSE(sent.back().pads[0].contact);
    CHECK_FALSE(panel.model().settings.pads[0].contact);
}

TEST_CASE("PERFORM changes each Smart Chord gesture independently and restores the switches without an edit")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setSize(tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.chords = true;
    model.settings.strum = -32;
    panel.setModel(model);
    std::vector<PerformancePanelAction> actions;
    panel.setActionCallback([&actions](const auto& action) { actions.push_back(action); });

    auto* tile = panel.shape(0).getParentComponent();
    REQUIRE(tile != nullptr);
    const auto check = [&](const char* id, bool PerformanceSettings::* field)
    {
        INFO(id);
        auto* gesture = dynamic_cast<Toggle*>(tile->findChildWithID(id));
        REQUIRE(gesture != nullptr);
        CHECK_FALSE(gesture->isOn());
        CHECK(gesture->keyPressed(key(juce::KeyPress::spaceKey)));
        REQUIRE(actions.size() == 1);
        auto expected = model.settings;
        expected.*field = true;
        CHECK(std::get<PerformanceSettingsChange>(actions.front()).settings == expected);
        CHECK(gesture->isOn());
        panel.setModel(model);
        CHECK_FALSE(gesture->isOn());
        CHECK(actions.size() == 1);
        actions.clear();
    };
    check("perform.chord.press", &PerformanceSettings::chordPress);
    check("perform.chord.glide", &PerformanceSettings::chordGlide);
    check("perform.chord.slide", &PerformanceSettings::chordSlide);
    check("perform.chord.strike", &PerformanceSettings::chordStrike);
    check("perform.chord.lift", &PerformanceSettings::chordLift);
}

TEST_CASE("PERFORM degree faders step through every chord shape in stored ID order")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    model.settings.chords = true;
    model.settings.shapes[2] = 0;
    panel.setModel(model);
    std::vector<int> sent;
    panel.setActionCallback([&sent](const PerformancePanelAction& action)
    {
        if (const auto* change = std::get_if<PerformanceSettingsChange>(&action))
            sent.push_back(change->settings.shapes[2]);
    });

    auto& fader = panel.shape(2);
    CHECK(fader.model().maximum == 8.0);
    const std::vector<juce::String> names { "Off", "5th", "Triad", "Sus4", "6th", "7th", "9th", "11th", "5+12" };
    CHECK(fader.model().valueText == names[0]);
    for (int shape = 1; shape <= 8; ++shape)
    {
        CHECK(fader.keyPressed(key(juce::KeyPress::upKey)));
        REQUIRE(sent.size() == static_cast<std::size_t>(shape));
        CHECK(sent.back() == shape);
        CHECK(fader.model().valueText == names[static_cast<std::size_t>(shape)]);
    }
    // The other degrees keep their shapes.
    fader.keyPressed(key(juce::KeyPress::upKey));
    CHECK(panel.model().settings.shapes[2] == 8);
    CHECK(panel.model().settings.shapes[1] == 1);
}

TEST_CASE("PERFORM keeps the generated-note marks when another value changes")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    panel.setModel(basicModel());
    PerformancePlayback playback;
    playback.generated.set(64);
    panel.setPlayback(playback);
    // A live macro report rebuilds the controls. The piano still marks the sounding note.
    auto live = basicModel().live;
    live.values[0] = 0.4;
    panel.setLiveMacros(live);
    panel.selectLayer(2);
    CHECK(panel.playback().generated.test(64));
    CHECK(panel.pianoHighlights() == std::vector<int> { 64 });
}

TEST_CASE("PERFORM keeps the full effect pad readout with Quarter tones on and the same layout with it off")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    // The page area of the fixed canvas. The 75% view scales the same layout.
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight);
    auto model = basicModel();
    model.settings.effects = true;
    panel.setModel(model);
    std::vector<juce::Rectangle<int>> off;
    for (int row = 0; row < 4; ++row)
        off.push_back(panel.effectPad(row).getBounds());
    const auto offPiano = panel.piano().getBounds();

    model.quarterTones = true;
    panel.setModel(model);
    REQUIRE(panel.piano().raisedRow().isVisible());
    for (int row = 0; row < 4; ++row)
    {
        CAPTURE(row);
        CHECK(panel.effectPad(row).padBounds().getWidth() >= static_cast<float>(XyPad::readoutWidth()));
    }

    model.quarterTones = false;
    panel.setModel(model);
    for (int row = 0; row < 4; ++row)
        CHECK(panel.effectPad(row).getBounds() == off[static_cast<std::size_t>(row)]);
    CHECK(panel.piano().getBounds() == offPiano);
}

TEST_CASE("PERFORM Arp start chooses Key press or DAW grid and is off in Free")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
    auto model = basicModel();
    panel.setModel(model);
    std::vector<PerformancePanelAction> actions;
    panel.setActionCallback([&actions](const PerformancePanelAction& action) { actions.push_back(action); });

    CHECK(panel.arpStart().model().label == "Arp start");
    CHECK(panel.arpStart().model().value == 0.0);
    CHECK(panel.arpStart().model().enabled);
    CHECK(panel.arpStart().isVisible());
    CHECK(panel.arpStart().keyPressed(key(juce::KeyPress::rightKey)));
    REQUIRE(actions.size() == 1);
    const auto* change = std::get_if<PerformanceSettingsChange>(&actions.front());
    REQUIRE(change != nullptr);
    CHECK(change->settings.gridStart);
    CHECK(change->settings.sync);

    model.settings.gridStart = true;
    model.settings.sync = false;
    panel.setModel(model);
    CHECK(panel.arpStart().model().value == 1.0);
    CHECK_FALSE(panel.arpStart().model().enabled);
    CHECK(panel.arpStart().model().note.isNotEmpty());
}

TEST_CASE("PERFORM steps the tapped tempo and derives Free BPM from the saved milliseconds")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    PerformancePanel panel;
    auto model = basicModel();
    model.tempoBpm = 106.75;
    model.settings.freeBeatMs = 731;
    panel.setModel(model);
    std::vector<PerformancePanelAction> actions;
    panel.setActionCallback([&actions](const PerformancePanelAction& action) { actions.push_back(action); });
    CHECK(panel.tempo().model().valueText == "106");
    CHECK(panel.tempo().keyPressed(key(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 1);
    REQUIRE(std::holds_alternative<PerformanceTempoChange>(actions.front()));
    CHECK(std::get<PerformanceTempoChange>(actions.front()).bpm == 107.75);

    model.settings.sync = false;
    model.clock = PerformanceClock::Daw;
    panel.setModel(model);
    CHECK(panel.tempo().model().readOnly);
    CHECK(panel.tempo().model().valueText == "82.08");
    CHECK_FALSE(panel.arpStart().isVisible());
    CHECK(panel.freeBeat().isVisible());
    CHECK(panel.freeBeat().model().value == 731);
    panel.tempo().keyPressed(key(juce::KeyPress::upKey));
    CHECK(panel.freeBeat().keyPressed(key(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 2);
    REQUIRE(std::holds_alternative<PerformanceSettingsChange>(actions.back()));
    CHECK(std::get<PerformanceSettingsChange>(actions.back()).settings.freeBeatMs == 732);
    CHECK(panel.tempo().model().valueText == "81.97");
}

TEST_CASE("PERFORM reaches each setting by keyboard and names it")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    std::vector<juce::String> reached;
    for (const bool sync : { true, false })
    {
        PerformancePanel panel;
        panel.setBounds(0, 0, tokens::canvas::width, tokens::canvas::height - tokens::size::topBarHeight);
        auto model = basicModel();
        model.settings.chords = true;
        model.settings.arpeggiator = true;
        model.settings.effects = true;
        model.settings.sync = sync;
        panel.setModel(model);

        std::vector<juce::Component*> controls;
        std::function<void(juce::Component&)> collect = [&](juce::Component& component)
        {
            for (auto* child : component.getChildren())
            {
                if (! child->isVisible())
                    continue;
                if (const auto handler = child->createAccessibilityHandler())
                {
                    const auto role = handler->getRole();
                    if (child->isEnabled()
                        && (role == juce::AccessibilityRole::slider || role == juce::AccessibilityRole::button
                            || role == juce::AccessibilityRole::toggleButton || role == juce::AccessibilityRole::radioButton
                            || role == juce::AccessibilityRole::comboBox))
                    {
                        // A control owns its parts, such as the pointer buttons of a Stepper.
                        controls.push_back(child);
                        continue;
                    }
                }
                collect(*child);
            }
        };
        collect(panel);
        REQUIRE(controls.size() > 30);

        // The Tab order holds every enabled control that takes a value, and each control has a spoken name.
        const auto reachable = juce::KeyboardFocusTraverser().getAllComponents(&panel);
        for (auto* control : controls)
        {
            INFO(control->getTitle());
            CHECK(control->getTitle().isNotEmpty());
            CHECK(control->getWantsKeyboardFocus());
            CHECK(std::find(reachable.begin(), reachable.end(), control) != reachable.end());
            reached.push_back(control->getTitle());
        }
    }
    for (const auto* title : { "BPM", "Free beat", "Arp start", "Pattern Hold", "Reverb Hold", "Swing", "Gate", "Strum",
                               "Press", "Glide", "Slide", "Strike", "Lift" })
    {
        INFO(title);
        CHECK(std::find(reached.begin(), reached.end(), juce::String(title)) != reached.end());
    }
}
