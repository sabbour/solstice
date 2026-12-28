#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "editor/PanelStateFixture.h"

#include <algorithm>
#include <memory>

namespace
{
using namespace solstice;
using gallery::editor::PanelStateFixture;

constexpr std::array<double, 2> scales { 1.0, 0.75 };

std::unique_ptr<PanelStateFixture> makeFixture(double scale)
{
    auto fixture = std::make_unique<PanelStateFixture>();
    fixture->shell().setFixedCanvas(true);
    fixture->setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
    REQUIRE(fixture->shell().canvasScale() == doctest::Approx(scale));
    return fixture;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            juce::ModifierKeys mods)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             mods,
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
             false };
}

// Maps the target centre to the canvas and back through the canvas transform, as a pointer on the scaled canvas does.
juce::Point<float> centreThroughCanvas(PanelStateFixture& fixture, juce::Component& target)
{
    auto& canvas = fixture.shell().canvas();
    REQUIRE_MESSAGE(canvas.isParentOf(&target), target.getTitle().toStdString() << " is not on the canvas");
    const auto onCanvas = canvas.getLocalPoint(&target, target.getLocalBounds().getCentre().toFloat());
    return target.getLocalPoint(&canvas, onCanvas);
}

void click(PanelStateFixture& fixture, juce::Component& target,
           juce::ModifierKeys mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier))
{
    const auto point = centreThroughCanvas(fixture, target);
    target.mouseDown(mouseEvent(target, point, point, mods));
    target.mouseUp(mouseEvent(target, point, point, mods));
}

// Drags up by a distance in canvas px. The target gets the drag in its own coordinates.
void dragUp(PanelStateFixture& fixture, juce::Component& target, float canvasPx)
{
    const auto start = centreThroughCanvas(fixture, target);
    const auto end = start.translated(0.0f, -canvasPx);
    const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    target.mouseDown(mouseEvent(target, start, start, left));
    target.mouseDrag(mouseEvent(target, end, start, left));
    target.mouseUp(mouseEvent(target, end, start, left));
}

void clickTab(PanelStateFixture& fixture, ui::EditorTab tab)
{
    click(fixture, fixture.shell().tabButton(tab));
    REQUIRE(fixture.state().page == tab);
}

// Chooses a category in a SOURCE selector of the pop-up and then an instance in its submenu.
void chooseSource(ui::ModulationPopup& popup, ui::ComboBox& selector, const juce::String& category,
                  const juce::String& instance)
{
    selector.showMenu();
    auto* menu = selector.openMenu();
    REQUIRE(menu != nullptr);
    const auto& categories = ui::modulationSourceCategories();
    const auto found = std::find_if(categories.begin(), categories.end(),
                                    [&category](const auto& entry) { return entry.name == category; });
    REQUIRE(found != categories.end());
    menu->choice(static_cast<int>(std::distance(categories.begin(), found))).onClick();
    auto* submenu = popup.instanceMenu();
    REQUIRE(submenu != nullptr);
    for (int index = 0; index < submenu->choiceCount(); ++index)
    {
        if (submenu->choice(index).getTitle() == instance)
        {
            submenu->choice(index).onClick();
            return;
        }
    }
    FAIL("The submenu has no " << instance.toStdString());
}

bool isPrimary(const juce::Component& button)
{
    return button.getProperties()["solstice.variant"].toString() == "primary";
}

} // namespace

TEST_CASE("CP01 a source row click shows the source and a second badge click shows the analyzer")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);

        click(*fixture, fixture->sourceRow(2));
        CHECK(fixture->state().source == 2);
        CHECK(fixture->centerText() == "SOURCE 3");
        CHECK(isPrimary(fixture->sourceBadge(2)));
        CHECK_FALSE(isPrimary(fixture->sourceBadge(0)));

        // A second click on the row keeps the selection. A second click on the badge clears it.
        const auto selected = fixture->state();
        click(*fixture, fixture->sourceRow(2));
        CHECK(fixture->state() == selected);
        click(*fixture, fixture->sourceBadge(2));
        CHECK_FALSE(fixture->state().source.has_value());
        CHECK(fixture->centerText() == "ANALYZER");
        CHECK(fixture->presetWrites() == 0);

        // A click inside a powered-off row selects it and turns it on through one preset edit.
        REQUIRE(fixture->value("Source 5 Enabled") == 0.0);
        click(*fixture, fixture->sourceRow(4));
        CHECK(fixture->state().source == 4);
        CHECK(fixture->value("Source 5 Enabled") == 1.0);
        CHECK(fixture->presetWrites() == 1);
        CHECK(fixture->sourceRow(4).getButtonText() == "SOURCE 5");

        // A click inside the row of the selected source turns it on again after the user turns it off.
        fixture->send(ui::EditPreset { ui::ControlEvent { "Source 5 Enabled", ui::ControlGesture::Commit, 0.0 } });
        REQUIRE(fixture->presetWrites() == 2);
        click(*fixture, fixture->sourceBadge(4));
        CHECK(fixture->state().source == 4);
        CHECK(fixture->value("Source 5 Enabled") == 1.0);
        CHECK(fixture->presetWrites() == 3);
    }
}

TEST_CASE("CP02 the analyzer toggles the source mark and a source selection closes it")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        const auto workspaceBefore = fixture->workspace().getBounds();

        click(*fixture, fixture->sourceRow(2));
        CHECK(fixture->state().source == 2);
        click(*fixture, fixture->analyzerButton());
        CHECK_FALSE(fixture->state().source.has_value());
        CHECK(fixture->centerText() == "ANALYZER");
        for (int source = 0; source < ui::editorSourceCount; ++source)
            CHECK_FALSE(isPrimary(fixture->sourceBadge(source)));

        click(*fixture, fixture->analyzerButton());
        CHECK(fixture->state().source == 2);
        CHECK(fixture->centerText() == "SOURCE 3");
        CHECK(isPrimary(fixture->sourceBadge(2)));

        click(*fixture, fixture->sourceBadge(2));
        CHECK_FALSE(fixture->state().source.has_value());
        click(*fixture, fixture->analyzerButton());
        CHECK(fixture->state().source == 2);
        click(*fixture, fixture->analyzerButton());
        CHECK_FALSE(fixture->state().source.has_value());

        click(*fixture, fixture->sourceBadge(1));
        CHECK(fixture->state().source == 1);
        CHECK(fixture->centerText() == "SOURCE 2");
        click(*fixture, fixture->analyzerButton());
        click(*fixture, fixture->analyzerButton());
        CHECK(fixture->state().source == 1);
        CHECK(fixture->workspace().getBounds() == workspaceBefore);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("The analyzer toggle defaults to Source 1 and remembers each selected source")
{
    ui::EditorPanelState state;
    state.source.reset();
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK(state.source == 0);
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK_FALSE(state.source.has_value());

    state.source = 2;
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK(state.source == 2);

    CHECK(ui::applyPanelAction(state, ui::SelectSource { 4, ui::SourceClick::Row }).stateChanged);
    CHECK(state.lastSource == 4);
    CHECK_FALSE(ui::applyPanelAction(state, ui::SelectSource { 4, ui::SourceClick::Row }).stateChanged);
    CHECK(ui::applyPanelAction(state, ui::SelectSource { 4, ui::SourceClick::Badge }).stateChanged);
    CHECK_FALSE(state.source.has_value());
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK(state.source == 4);

    CHECK(ui::applyPanelAction(state, ui::SelectSource { 3, ui::SourceClick::Badge }).stateChanged);
    CHECK(state.lastSource == 3);
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK_FALSE(ui::applyPanelAction(state, ui::SelectSource { 6, ui::SourceClick::Row }).stateChanged);
    CHECK(ui::applyPanelAction(state, ui::ShowAnalyzer {}).stateChanged);
    CHECK(state.source == 3);
}

TEST_CASE("CP03 a filter type edit writes the preset and keeps the expanded source")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        click(*fixture, fixture->sourceRow(0));
        const auto before = fixture->state();

        click(*fixture, fixture->filterTypeButton());
        CHECK(fixture->value("Filter 1 Type") == 1.0);
        CHECK(fixture->filterTypeButton().getButtonText() == "FILTER 1 TYPE 1");
        CHECK(fixture->presetWrites() == 1);
        CHECK(fixture->state() == before);
        CHECK(fixture->centerText() == "SOURCE 1");
    }
}

TEST_CASE("CP04 and CP05 a modulator tab shows its values and keeps the other groups")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        const auto source = fixture->state().source;

        click(*fixture, fixture->envelopeTab(1));
        CHECK(fixture->state().envelope == 1);
        CHECK(fixture->envelopeText() == "ENVELOPE VALUES ENV 2");
        CHECK(fixture->state().lfo == 0);
        CHECK(isPrimary(fixture->envelopeTab(1)));

        click(*fixture, fixture->lfoTab(1));
        CHECK(fixture->state().lfo == 1);
        CHECK(fixture->lfoText() == "LFO VALUES LFO 2");
        click(*fixture, fixture->lfoTab(5));
        CHECK(fixture->lfoText() == "MULTI-MOD VALUES MULTI-MOD 1");

        CHECK(fixture->state().envelope == 1);
        CHECK(fixture->state().source == source);
        CHECK(fixture->state().page == ui::EditorTab::Synth);
        CHECK(fixture->presetWrites() == 0);
        CHECK(fixture->hostCalls() == 0);
    }
}

TEST_CASE("CP06 an active source highlights its destinations and a macro dot makes no active source")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& level = fixture->destination(0);
        auto& pan = fixture->destination(1);
        const auto levelValue = fixture->value("Source 1 Level");
        const auto panValue = fixture->value("Source 1 Pan");

        // The fixture has one ENV 2 connection to Source 1 Pan.
        click(*fixture, fixture->envelopeTab(1));
        REQUIRE(fixture->state().activeSource.has_value());
        CHECK(*fixture->state().activeSource == ui::ModulationSourceId { ui::ModulatorKind::Envelope, 1 });
        CHECK(pan.isHighlighted());
        CHECK_FALSE(level.isHighlighted());
        CHECK(fixture->lowerRowsText().contains("ACTIVE SOURCE ENV 2"));

        // A second click clears the active source and keeps the tab.
        click(*fixture, fixture->envelopeTab(1));
        CHECK_FALSE(fixture->state().activeSource.has_value());
        CHECK(fixture->state().envelope == 1);
        CHECK_FALSE(pan.isHighlighted());

        const auto before = fixture->state();
        click(*fixture, fixture->macroDot());
        CHECK(fixture->state() == before);

        CHECK(fixture->value("Source 1 Level") == levelValue);
        CHECK(fixture->value("Source 1 Pan") == panValue);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP07 a wavetable choice updates the content name and keeps the selected source")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        click(*fixture, fixture->sourceRow(0));
        REQUIRE(fixture->contentText() == "Basic Shapes");

        click(*fixture, fixture->nextWavetableButton());
        CHECK(fixture->contentText() == "Formant Vox");
        CHECK(fixture->state().source == 0);
        CHECK(fixture->centerText() == "SOURCE 1");
        CHECK(fixture->presetWrites() == 1);
    }
}

TEST_CASE("CP08 an expansion replaces the lower rows and collapse restores the selected tabs")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        click(*fixture, fixture->envelopeTab(2));
        click(*fixture, fixture->lfoTab(3));
        click(*fixture, fixture->curveTab(4));
        const auto tabs = fixture->state();
        const auto workspaceBounds = fixture->workspace().getBounds();

        click(*fixture, fixture->expandButton(ui::WorkspaceExpansion::Envelopes));
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::Envelopes);
        CHECK(fixture->lowerRowsText().startsWith("LOWER ROWS ENVELOPES"));
        click(*fixture, fixture->expandButton(ui::WorkspaceExpansion::Lfos));
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::Lfos);

        click(*fixture, fixture->expandButton(ui::WorkspaceExpansion::Lfos));
        CHECK(fixture->state().expansion == ui::WorkspaceExpansion::None);
        CHECK(fixture->lowerRowsText().startsWith("LOWER ROWS TABS"));
        CHECK(fixture->state() == tabs);
        CHECK(fixture->workspace().getBounds() == workspaceBounds);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP09 pointer and focus help replace the readout until the control loses both")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);
    auto& level = fixture->destination(0);
    const auto readout = juce::String("VOICE MODE  PRESET SLIDE MODE");
    REQUIRE(fixture->helpText() == readout);

    const auto centre = level.getLocalBounds().getCentre().toFloat();
    const auto none = juce::ModifierKeys();
    level.mouseEnter(mouseEvent(level, centre, centre, none));
    CHECK(fixture->helpText() == "HELP Source 1 Level");
    level.mouseExit(mouseEvent(level, centre, centre, none));
    CHECK(fixture->helpText() == readout);

    fixture->setFocusedControl(&level);
    REQUIRE(fixture->state().focus == ui::FocusTarget { ui::FocusArea::Page, "Source 1 Level" });
    CHECK(fixture->helpText() == "HELP Source 1 Level");

    // The pointer wins over the focus while it is on a control.
    auto& pan = fixture->destination(1);
    pan.mouseEnter(mouseEvent(pan, centre, centre, none));
    CHECK(fixture->helpText() == "HELP Source 1 Pan");
    pan.mouseExit(mouseEvent(pan, centre, centre, none));
    CHECK(fixture->helpText() == "HELP Source 1 Level");

    fixture->setFocusedControl(nullptr);
    CHECK_FALSE(fixture->state().focus.has_value());
    CHECK(fixture->helpText() == readout);
    CHECK(fixture->presetWrites() == 0);
}

TEST_CASE("CP10 a ring drag with an active source sets the amount in the shared connection list")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& level = fixture->destination(0);
        const auto connections = fixture->connections();

        // Without an active source the ring drag adds no connection.
        dragUp(*fixture, level, 20.0f);
        CHECK(fixture->connections() == connections);
        CHECK(fixture->presetWrites() == 0);

        click(*fixture, fixture->lfoTab(0));
        REQUIRE(fixture->state().activeSource.has_value());
        dragUp(*fixture, level, 20.0f);
        const auto expected = ui::ModulationLink { { ui::ModulatorKind::Lfo, 0 }, "Source 1 Level", 18.0 };
        CHECK(std::count(fixture->connections().begin(), fixture->connections().end(), expected) == 1);
        CHECK(level.ring() == doctest::Approx(18.0));
        CHECK(level.isHighlighted());
        CHECK(fixture->matrixText().contains("LFO 1 > Source 1 Level 18"));
        CHECK(fixture->value("Source 1 Level") == 0.8);
        CHECK(fixture->presetWrites() == 1);

        // The pop-up of the knob reads the same connection list.
        click(*fixture, level, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
        const auto& rows = fixture->modulationPopup().model().rows;
        CHECK(std::count_if(rows.begin(), rows.end(), [](const ui::ModulationPopupRow& row)
                            { return row.source == "LFO 1" && row.amount == doctest::Approx(18.0); }) == 1);
    }
}

TEST_CASE("CP11 the modulation pop-up edits the connections that the matrix and the ring show")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& pan = fixture->destination(1);
        click(*fixture, fixture->sourceRow(1));
        const auto source = fixture->state().source;
        auto& popup = fixture->modulationPopup();

        // Shift+F10 opens the same pop-up as a right-click, and Escape closes it.
        CHECK(pan.keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
        CHECK(fixture->state().overlay == ui::EditorOverlay::Modulation);
        CHECK(fixture->shell().modal() == &popup);
        CHECK(popup.titleText() == "Source 1 - Pan");
        CHECK(popup.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(fixture->state().overlay == ui::EditorOverlay::None);
        CHECK(fixture->shell().modal() == nullptr);

        click(*fixture, pan, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
        CHECK(fixture->state().overlay == ui::EditorOverlay::Modulation);
        CHECK(fixture->state().modulationTarget == "Source 1 Pan");
        CHECK(fixture->shell().modal() == &popup);
        REQUIRE(popup.model().rows.size() == 1);
        CHECK(popup.model().rows[0].source == "Envelope 2");

        // ADD NEW CONNECTION stays disabled until the add row has a source.
        CHECK_FALSE(popup.addButton().isEnabled());
        chooseSource(popup, popup.addSourceSelector(), "LFO", "LFO 1");
        REQUIRE(popup.addButton().isEnabled());
        click(*fixture, popup.addButton());
        CHECK(pan.ring() == doctest::Approx(75.0));
        CHECK(fixture->matrixText().contains("LFO 1 > Source 1 Pan 50"));
        REQUIRE(popup.model().rows.size() == 2);
        CHECK(popup.model().rows[1].source == "LFO 1");
        CHECK_FALSE(popup.addButton().isEnabled());

        // An arrow key on the amount slider commits a new amount for the LFO 1 row.
        const auto ring = pan.ring();
        CHECK(popup.amountSlider(1).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
        const auto amount = popup.model().rows[1].amount;
        CHECK(amount > 50.0);
        CHECK(fixture->matrixText().contains("LFO 1 > Source 1 Pan " + juce::String(juce::roundToInt(amount))));
        CHECK(pan.ring() > ring);
        CHECK(fixture->presetWrites() == 2);

        click(*fixture, popup.deleteButton(0));
        CHECK_FALSE(fixture->matrixText().contains("ENV 2 > Source 1 Pan"));
        REQUIRE(popup.model().rows.size() == 1);
        CHECK(popup.model().rows[0].source == "LFO 1");
        CHECK(fixture->presetWrites() == 3);

        click(*fixture, popup.closeButton());
        CHECK(fixture->state().overlay == ui::EditorOverlay::None);
        CHECK(fixture->shell().modal() == nullptr);
        CHECK(fixture->state().focus == ui::FocusTarget { ui::FocusArea::Page, "Source 1 Pan" });
        CHECK(fixture->state().source == source);
    }
}

TEST_CASE("CP11 DELETE moves the keyboard focus to the next source selector")
{
    // Keyboard focus needs a desktop peer.
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);
    solstice::test::DesktopTestWindow window(*fixture);
    auto& pan = fixture->destination(1);
    click(*fixture, fixture->sourceRow(1));
    click(*fixture, pan, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
    auto& popup = fixture->modulationPopup();
    chooseSource(popup, popup.addSourceSelector(), "LFO", "LFO 1");
    click(*fixture, popup.addButton());
    REQUIRE(popup.model().rows.size() == 2);

    click(*fixture, popup.deleteButton(0));
    REQUIRE(popup.model().rows.size() == 1);
    CHECK(popup.sourceSelector(0).hasKeyboardFocus(true));

    // After the last row goes, the focus moves to the source selector of the add row.
    click(*fixture, popup.deleteButton(0));
    CHECK(popup.model().rows.empty());
    CHECK(popup.addSourceSelector().hasKeyboardFocus(true));
}

TEST_CASE("CP12 the X/Y pad keeps both macros in step and sends live values without a preset write")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& pad = fixture->macroPad();
        const auto before = fixture->state();
        const auto start = pad.pointForValue(0.5, 0.5);
        const auto end = pad.pointForValue(0.2, 0.9);
        const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);

        pad.mouseDown(mouseEvent(pad, start, start, left));
        pad.mouseDrag(mouseEvent(pad, end, start, left));
        pad.mouseUp(mouseEvent(pad, end, start, left));

        CHECK(fixture->macros()[0] == doctest::Approx(0.2).epsilon(0.02));
        CHECK(fixture->macros()[1] == doctest::Approx(0.9).epsilon(0.02));
        CHECK(fixture->macroText() == "MACRO X 20%  MACRO Y 90%");
        CHECK(fixture->hostCalls() > 0);
        CHECK(fixture->hostCalls() % 2 == 0);
        CHECK(fixture->presetWrites() == 0);
        CHECK(fixture->state() == before);
    }
}

TEST_CASE("CP13 a keytracking curve edit writes the preset and a piano note goes to the host")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        const auto before = fixture->state();

        click(*fixture, fixture->curveEditButton());
        CHECK(fixture->presetWrites() == 1);
        CHECK(fixture->hostCalls() == 0);

        click(*fixture, fixture->piano());
        CHECK(fixture->hostCalls() == 2);
        CHECK(fixture->presetWrites() == 1);
        CHECK(fixture->state() == before);
    }
}

TEST_CASE("CP14 ROUTING keeps the SYNTH source selection and a send edit keeps it too")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        auto& workspace = fixture->workspace();
        click(*fixture, fixture->sourceRow(1));
        const auto workspaceBounds = workspace.getBounds();

        clickTab(*fixture, ui::EditorTab::Routing);
        CHECK(fixture->routingPage().getParentComponent() == &fixture->shell().canvas());
        CHECK(fixture->synthPage().getParentComponent() == nullptr);
        CHECK(workspace.getBounds() == workspaceBounds);
        CHECK(fixture->routingText().contains("SYNTH SELECTION SOURCE 2"));

        click(*fixture, fixture->sendButton());
        CHECK(fixture->presetWrites() == 1);

        clickTab(*fixture, ui::EditorTab::Synth);
        CHECK(fixture->state().source == 1);
        CHECK(fixture->centerText() == "SOURCE 2");
    }
}

TEST_CASE("CP15 EFFECTS and back keeps the shared selections and gives a valid focus")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);

    click(*fixture, fixture->analyzerButton());
    click(*fixture, fixture->envelopeTab(1));
    click(*fixture, fixture->lfoTab(2));
    click(*fixture, fixture->curveTab(3));
    click(*fixture, fixture->mathTab(ui::MathTab::Random));
    click(*fixture, fixture->expandButton(ui::WorkspaceExpansion::Expression));
    const auto shared = fixture->state();

    clickTab(*fixture, ui::EditorTab::Effects);
    clickTab(*fixture, ui::EditorTab::Synth);
    CHECK(fixture->state() == shared);
    CHECK(fixture->centerText() == "ANALYZER");

    // A focused page control leaves with its page. The focus goes to the tab of the new page.
    auto& level = fixture->destination(0);
    fixture->setFocusedControl(&level);
    REQUIRE(fixture->state().focus == ui::FocusTarget { ui::FocusArea::Page, "Source 1 Level" });
    clickTab(*fixture, ui::EditorTab::Effects);
    CHECK(fixture->state().focus == ui::FocusTarget { ui::FocusArea::TopBar, "tab.effects" });

    // A focused control in the shared workspace keeps the focus.
    auto& tab = fixture->envelopeTab(0);
    fixture->setFocusedControl(&tab);
    REQUIRE(fixture->state().focus == ui::FocusTarget { ui::FocusArea::Workspace, "AMP ENV" });
    clickTab(*fixture, ui::EditorTab::Synth);
    CHECK(fixture->state().focus == ui::FocusTarget { ui::FocusArea::Workspace, "AMP ENV" });
    CHECK(fixture->presetWrites() == 0);
    CHECK(fixture->hostCalls() == 0);
}

TEST_CASE("CP16 an effect slot selection shows its inspector without a preset edit")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        auto fixture = makeFixture(scale);
        clickTab(*fixture, ui::EditorTab::Effects);
        const auto workspaceBounds = fixture->workspace().getBounds();

        click(*fixture, fixture->effectSlot(3));
        CHECK(fixture->state().effectSlot == 3);
        CHECK(fixture->inspectorText() == "INSPECTOR SLOT 4");
        for (int slot = 0; slot < ui::editorEffectSlotCount; ++slot)
            CHECK(isPrimary(fixture->effectSlot(slot)) == (slot == 3));
        CHECK(fixture->workspace().getParentComponent() == &fixture->shell().canvas());
        CHECK(fixture->workspace().getBounds() == workspaceBounds);
        CHECK(fixture->presetWrites() == 0);
    }
}

TEST_CASE("CP17 GLOBAL keeps the editor state and gives the focus back to GLOBAL on close")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);
    click(*fixture, fixture->sourceRow(2));
    click(*fixture, fixture->lfoTab(4));
    const auto underlying = fixture->state();
    auto& global = fixture->shell().globalButton();

    for (const auto outside : { false, true })
    {
        CAPTURE(outside);
        click(*fixture, global);
        CHECK(fixture->state().overlay == ui::EditorOverlay::Global);
        CHECK(fixture->shell().modal() == &fixture->globalPanel());

        if (outside)
        {
            auto& panel = fixture->globalPanel();
            const auto corner = juce::Point<float>(1.0f, 1.0f);
            panel.mouseDown(mouseEvent(panel, corner, corner,
                                       juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        }
        else
        {
            click(*fixture, fixture->globalCloseButton());
        }
        CHECK(fixture->shell().modal() == nullptr);
        CHECK(fixture->state().focus == ui::FocusTarget { ui::FocusArea::TopBar, "GLOBAL" });
        CHECK(fixture->state().source == underlying.source);
        CHECK(fixture->state().lfo == underlying.lfo);
        CHECK(fixture->state().activeSource == underlying.activeSource);
    }
    CHECK(fixture->presetWrites() == 0);
}

TEST_CASE("Selection and focus alone make no preset write and no host call")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);
    const std::vector<ui::EditorPanelAction> actions {
        ui::SelectSource { 3, ui::SourceClick::Row, false },
        ui::SelectSource { 3, ui::SourceClick::Badge, false },
        ui::ShowAnalyzer {},
        ui::SelectModulator { { ui::ModulatorKind::Envelope, 4 } },
        ui::SelectModulator { { ui::ModulatorKind::Lfo, 6 } },
        ui::SelectModulator { { ui::ModulatorKind::Lfo, 6 } },
        ui::SelectModulator { { ui::ModulatorKind::Expression, 0 } },
        ui::SelectCurve { 2 },
        ui::SelectMathTab { ui::MathTab::Random },
        ui::ToggleExpansion { ui::WorkspaceExpansion::Expression },
        ui::SelectEffectSlot { 11 },
        ui::SelectPage { ui::EditorTab::Routing },
        ui::SelectPage { ui::EditorTab::Effects },
        ui::FocusControl { ui::FocusTarget { ui::FocusArea::Workspace, "LFO 1" } },
        ui::PointControl { "Source 1 Level", true },
        ui::PointControl { "Source 1 Level", false },
        ui::ToggleGlobal {},
        ui::CloseOverlay {},
        ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Level" } },
        ui::CloseOverlay {},
        ui::RingDrag { "Source 1 Level", 40.0, ui::ControlGesture::Commit },
        // Values outside the ranges change nothing.
        ui::SelectSource { 6, ui::SourceClick::Row, true },
        ui::SelectEffectSlot { 12 },
        ui::SelectCurve { -1 },
    };

    for (const auto& action : actions)
        fixture->send(action);

    CHECK(fixture->presetWrites() == 0);
    CHECK(fixture->hostCalls() == 0);
    CHECK(fixture->state().page == ui::EditorTab::Effects);
    CHECK(fixture->state().effectSlot == 11);
    CHECK(fixture->state().curve == 2);
    CHECK(fixture->state().envelope == 4);
    CHECK(fixture->state().lfo == 6);
    CHECK_FALSE(fixture->state().activeSource.has_value());
}

TEST_CASE("Random, Flip Flop, and Keytracking selection follows typed source and curve actions")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    auto fixture = makeFixture(1.0);

    for (const auto& source : {
             ui::ModulationSourceId { ui::ModulatorKind::Random, 0 },
             ui::ModulationSourceId { ui::ModulatorKind::Random, 3 },
             ui::ModulationSourceId { ui::ModulatorKind::FlipFlop, 0 },
             ui::ModulationSourceId { ui::ModulatorKind::Keytracking, 2 },
         })
    {
        fixture->send(ui::SelectModulator { source });
        REQUIRE(fixture->state().activeSource.has_value());
        CHECK(*fixture->state().activeSource == source);
        fixture->send(ui::SelectModulator { source });
        CHECK_FALSE(fixture->state().activeSource.has_value());
    }

    fixture->send(ui::SelectModulator { { ui::ModulatorKind::Keytracking, 0 } });
    fixture->send(ui::SelectKeytrackingCurve { 3 });
    CHECK(fixture->state().activeSource
          == std::optional<ui::ModulationSourceId> { { ui::ModulatorKind::Keytracking, 3 } });
    fixture->send(ui::SelectKeytrackingCurve { 3 });
    fixture->send(ui::SelectKeytrackingCurve { -1 });
    CHECK(fixture->state().activeSource
          == std::optional<ui::ModulationSourceId> { { ui::ModulatorKind::Keytracking, 3 } });
    fixture->send(ui::SelectModulator { { ui::ModulatorKind::Random, 4 } });
    fixture->send(ui::SelectModulator { { ui::ModulatorKind::FlipFlop, 1 } });
    CHECK(fixture->state().activeSource
          == std::optional<ui::ModulationSourceId> { { ui::ModulatorKind::Keytracking, 3 } });
    CHECK(fixture->presetWrites() == 0);
    CHECK(fixture->hostCalls() == 0);
}
