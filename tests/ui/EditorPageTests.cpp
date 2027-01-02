#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/Knob.h"
#include "components/PianoKeyboard.h"
#include "components/SegmentedSelector.h"
#include "components/TextField.h"
#include "components/TextLine.h"
#include "panels/ControlFactory.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/InstallPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/RoutingPage.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

// Returns the model of a value control: a generated primitive, a selector, or a glyph button.
const ControlModel* modelOf(const juce::Component& control)
{
    if (const auto* model = controlModel(control))
        return model;
    if (const auto* box = dynamic_cast<const ComboBox*>(&control))
        return &box->model();
    if (const auto* segments = dynamic_cast<const SegmentedSelector*>(&control))
        return &segments->model();
    if (const auto* glyph = dynamic_cast<const GlyphButton*>(&control))
        return &glyph->model();
    return nullptr;
}

// Each component in the tree, by component ID. A graph or a group that shows fields in place of value controls lists
// their IDs in its "solstice.fields" property.
void collect(juce::Component& component, std::map<juce::String, std::vector<juce::Component*>>& found)
{
    if (component.getComponentID().isNotEmpty())
        found[component.getComponentID()].push_back(&component);
    for (const auto& field : juce::StringArray::fromLines(component.getProperties()["solstice.fields"].toString()))
        if (field.isNotEmpty())
            found[field].push_back(&component);

    for (auto* child : component.getChildren())
        collect(*child, found);
}

const std::array<juce::String, 7> withoutPlace { "FMEnabled", "Pressure Mapping Coef", "Strike Mapping Coef",
                                                 "Pitch Bend Mapping Coef", "Filter Routing Type",
                                                 "Modulation Legacy Mode", "Effect Routing Feedback" };
} // namespace

TEST_CASE("Each visible catalog spec appears as exactly one control on one editor page")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SynthPage synth;
    RoutingPage routing;
    EffectsPage effects;
    LowerWorkspace workspace;
    GlobalPanel global;

    std::map<juce::String, std::vector<juce::Component*>> found;
    for (juce::Component* page : std::initializer_list<juce::Component*> { &synth, &routing, &effects, &workspace, &global })
        collect(*page, found);

    auto visible = 0;
    for (const auto& spec : controlCatalog())
    {
        const auto id = text(spec.schemaId);
        CAPTURE(id);
        const auto entry = found.find(id);

        // EDITOR_UI.md: these Global fields have no place in the Equator2 pages or the GLOBAL card.
        if (std::find(withoutPlace.begin(), withoutPlace.end(), id) != withoutPlace.end())
        {
            CHECK(entry == found.end());
            continue;
        }

        // The expanded Sampler and Granular sources show their stored fields, though the catalog hides them.
        const auto storedSample = id.matchesWildcard("Source ? Sampler *", false)
                               || id.matchesWildcard("Source ? Granular *", false);
        if (spec.placement == ControlPlacement::Hidden && !storedSample)
        {
            CHECK(entry == found.end());
            continue;
        }

        ++visible;
        REQUIRE(entry != found.end());
        // The SYNTH source row and the expanded source both show the type and the noise fields, as EDITOR_UI.md gives
        // them. The previous and next arrows of a source filter both set its tone position. The ROUTING source header
        // repeats the power, type, noise type, M, and S fields of the SYNTH row, and the ROUTING filter outputs repeat
        // the filter power. Every other field has one control.
        auto header = false;
        for (int number = 1; number <= 6; ++number)
            for (const auto* suffix : { " Enabled", " Type", " Noise Type", " Mute", " Solo" })
                header = header || id == "Source " + juce::String(number) + suffix;
        const auto repeated = (id.startsWith("Source ")
                               && (id.endsWith(" Type") || id.contains(" Noise ")) && !id.contains(" Filter "))
                           || (id.startsWith("Source ") && id.endsWith(" Filter Tone Post Mode Enabled"));
        const auto filterPower = id == "Filter 1 Enabled" || id == "Filter 2 Enabled";
        const auto count = 1u + (repeated ? 1u : 0u) + (header || filterPower ? 1u : 0u);
        REQUIRE(entry->second.size() == count);
        for (auto* control : entry->second)
        {
            // A field that a graph or a group shows has no value control of its own.
            if (control->getComponentID() != id)
                continue;
            const auto* model = modelOf(*control);
            REQUIRE(model != nullptr);
            CHECK(model->id == id);
        }
    }

    CHECK(visible > 0);
}

TEST_CASE("GLOBAL opens as a modal, Escape closes it, and the focus returns to the opener")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    EffectsPage effects;
    GlobalPanel global;

    // The app wiring: GLOBAL opens the panel, and a close request closes it.
    shell.setGlobalCallback([&] { shell.showModal(&global, &shell.globalButton()); });
    global.setCloseCallback([&] { shell.closeModal(); });
    shell.setNavigationVisible(true);
    shell.setPage(&effects, "EFFECTS");
    shell.setBounds(0, 0, 1024, 700);

    shell.globalButton().onClick();
    REQUIRE(shell.modal() == &global);
    CHECK(global.getBounds() == shell.getLocalBounds());
    auto* defaultFocus = global.createKeyboardFocusTraverser()->getDefaultComponent(&global);
    REQUIRE(defaultFocus != nullptr);
    CHECK(global.isParentOf(defaultFocus));
    CHECK(shell.focusedControl() == defaultFocus);

    // Tab stays in the card, because the panel is a focus container.
    const auto traverser = defaultFocus->createKeyboardFocusTraverser();
    for (auto* component : traverser->getAllComponents(&global))
        CHECK(global.isParentOf(component));

    // A control without a drag gives Escape to the panel.
    CHECK(global.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(shell.modal() == nullptr);
    CHECK(global.getParentComponent() == nullptr);
    CHECK(shell.focusedControl() == &shell.globalButton());

    // The Close button also sends the close request.
    shell.globalButton().onClick();
    REQUIRE(shell.modal() == &global);
    global.closeButton().press();
    CHECK(shell.modal() == nullptr);

}

TEST_CASE("The lower workspace follows the editor pages and leaving them ends each piano gesture")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    SynthPage synth;
    RoutingPage routing;
    InstallPage install;
    LowerWorkspace workspace;
    std::vector<PianoGestureAction> actions;
    workspace.setPianoCallback([&actions](const PianoGestureAction& action) { actions.push_back(action); });
    shell.setFixedCanvas(true);
    shell.setPage(&synth, "SYNTH", &workspace);
    shell.setBounds(0, 0, 1461, 972);

    workspace.piano().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].phase == PianoGesturePhase::Start);

    // The same workspace stays under ROUTING, so the held note stays on.
    shell.setPage(&routing, "ROUTING", &workspace);
    CHECK(workspace.getParentComponent() == &shell.canvas());
    CHECK(actions.size() == 1);

    shell.setPage(&install, "INSTALL");
    CHECK(workspace.getParentComponent() == nullptr);
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].phase == PianoGesturePhase::End);
    CHECK(actions[1].note == actions[0].note);
}

TEST_CASE("The lower workspace keeps the 5D and keytracking curves read-only and the piano playable")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LowerWorkspace synth;
    synth.setSize(tokens::canvas::workspace.width, tokens::canvas::workspace.height);
    std::vector<SynthPageAction> actions;
    synth.setActionCallback([&actions](const SynthPageAction& action) { actions.push_back(action); });

    // The 2.0.11 schema has no edit evidence for the MODMATRIX, 5D curve, or keytracking blocks.
    auto* strike = dynamic_cast<CurveGraph*>(synth.findControl("workspace.expression.graph.0"));
    REQUIRE(strike != nullptr);
    CHECK(strike->model().readOnly);
    strike->selectNode(1);
    strike->moveSelected(0.0, 0.1);
    strike->beginDrag(1);
    CHECK(strike->draggedNode() == -1);

    auto* curve = dynamic_cast<CurveGraph*>(synth.findControl("workspace.keytracking.graph"));
    REQUIRE(curve != nullptr);
    CHECK(curve->model().readOnly);
    curve->selectNode(0);
    curve->moveSelected(0.0, 0.1);
    CHECK(actions.empty());

    // A curve edit is separate from the piano. The piano still plays.
    CHECK(synth.piano().model().enabled);
}

TEST_CASE("A filter card draws no response for a missing Cutoff field")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    FilterCard card(FilterCard::Style::Shared, 1);
    CHECK_FALSE(card.response().model().trace.empty());
    FilterCardModel model;
    FieldValue missing;
    missing.present = false;
    model.values["Filter 1 Cutoff"] = missing;
    card.setModel(model);
    CHECK(card.response().model().trace.empty());
}

namespace
{
// Records each repaint request that reaches the parent of a page. JUCE sends a child repaint to its parent.
struct RepaintRecorder final : juce::CachedComponentImage
{
    std::vector<juce::Rectangle<int>> areas;

    void paint(juce::Graphics&) override {}
    bool invalidateAll() override
    {
        areas.push_back({ 0, 0, 1 << 20, 1 << 20 });
        return false;
    }
    bool invalidate(const juce::Rectangle<int>& area) override
    {
        areas.push_back(area);
        return false;
    }
    void releaseResources() override {}
};
} // namespace

TEST_CASE("A live feedback tick without a change requests no repaint in the lower workspace")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component parent;
    LowerWorkspace page;
    auto* recorder = new RepaintRecorder();
    parent.setCachedComponentImage(recorder);
    parent.setBounds(0, 0, tokens::canvas::workspace.width, tokens::canvas::workspace.height);
    parent.addAndMakeVisible(page);
    page.setBounds(parent.getLocalBounds());
    parent.setVisible(true);

    LiveMacros live;
    live.values = { 0.1, 0.2, 0.3, 0.4, 0.5 };
    PianoNoteFeedback note;
    note.strike = 90;
    page.setLiveMacros(live);
    page.setPianoFeedback({ note });
    recorder->areas.clear();

    // The app sends the same values on each tick while nothing plays.
    page.setLiveMacros(live);
    page.setPianoFeedback({ note });
    CHECK(recorder->areas.empty());

    // A changed live macro repaints only the MACROS panel. It does not rebuild the rest of the page.
    live.values[0] = 0.7;
    page.setLiveMacros(live);
    auto* knob = dynamic_cast<Knob*>(page.findControl(liveMacroId(0)));
    REQUIRE(knob != nullptr);
    CHECK(knob->model().value == doctest::Approx(0.7));
    REQUIRE_FALSE(recorder->areas.empty());
    auto& macros = page.panel(WorkspacePanel::Macros);
    const auto pad = parent.getLocalArea(&macros, macros.getLocalBounds());
    for (const auto& area : recorder->areas)
        CHECK(pad.contains(area));

    // A changed piano note repaints only the piano.
    recorder->areas.clear();
    note.press = 64;
    page.setPianoFeedback({ note });
    REQUIRE_FALSE(recorder->areas.empty());
    auto& piano = page.piano();
    const auto keys = parent.getLocalArea(&piano, piano.getLocalBounds());
    for (const auto& area : recorder->areas)
        CHECK(keys.contains(area));

    parent.setCachedComponentImage(nullptr);
}

TEST_CASE("Pages lay out in one column below the narrow breakpoint and scroll when they are taller than the window")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallPage page;
    page.setModel(makeInstallPageModel(soundpackWorkspaceFixture()));

    page.setSize(tokens::size::workflowNarrowWidth, 4000);
    CHECK(page.library().getY() == page.details().getY());
    CHECK(page.presets().getY() > page.library().getBottom());
    CHECK(page.presets().getX() == page.library().getX());

    page.setSize(tokens::size::workflowNarrowWidth - 1, 4000);
    CHECK(page.details().getY() > page.library().getBottom());
    CHECK(page.details().getX() == page.library().getX());

    // A short page shows a vertical scroll bar. A page under the minimum width keeps the content at that width.
    page.setSize(tokens::size::workflowMinWidth / 2, 300);
    CHECK(page.content().getWidth() == tokens::size::workflowMinWidth);
    CHECK(page.content().getHeight() > 300);
    CHECK(page.viewport().canScrollVertically());
}

TEST_CASE("The wide INSTALL page shows Install Selected and the presets in the editor canvas with no scroll")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallPage page;
    page.setModel(makeInstallPageModel(soundpackWorkspaceFixture()));

    // The app shows INSTALL in the canvas under the top bar and over the Help strip.
    page.setSize(tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight - tokens::canvas::info.height);
    CHECK_FALSE(page.viewport().canScrollVertically());
    CHECK_FALSE(page.showsScrollCue());
    CHECK(page.presets().getX() == page.library().getX());
    CHECK(page.presets().getY() > page.library().getBottom());
    CHECK(page.details().getY() == page.library().getY());
    CHECK(page.target().getY() == page.library().getY());
    CHECK(page.target().getX() > page.details().getRight());
    CHECK(page.presets().getBottom() == page.target().getBottom());

    // One step under the wide breakpoint keeps the 2 x 2 grid.
    page.setSize(tokens::size::workflowWideWidth - 1, 4000);
    CHECK(page.presets().getY() > page.details().getBottom());
}

TEST_CASE("A workflow page shows a bottom fade while more content is below the visible area")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallPage page;
    page.setModel(makeInstallPageModel(soundpackWorkspaceFixture()));

    page.setSize(1024, 400);
    REQUIRE(page.viewport().canScrollVertically());
    CHECK(page.showsScrollCue());

    page.viewport().setViewPosition(0, page.content().getHeight());
    CHECK_FALSE(page.showsScrollCue());

    page.viewport().setViewPosition(0, 0);
    CHECK(page.showsScrollCue());

    page.setSize(1024, page.naturalHeight(1024));
    CHECK_FALSE(page.showsScrollCue());
}

namespace
{
struct ContractRow
{
    juce::String control;
    juce::String type;

    bool operator==(const ContractRow& other) const { return control == other.control && type == other.type; }
};

std::ostream& operator<<(std::ostream& stream, const std::vector<ContractRow>& rows)
{
    for (const auto& row : rows)
        stream << "[" << row.control << " | " << row.type << "] ";

    return stream;
}

std::map<juce::String, std::vector<ContractRow>> installContract()
{
    const auto fixture = juce::File(juce::CharPointer_UTF8(SOLSTICE_SOURCE_DIR))
                             .getChildFile("tests/ui/install-layout.json");
    REQUIRE(fixture.existsAsFile());
    const auto data = juce::JSON::parse(fixture.loadFileAsString());
    REQUIRE(data.isObject());
    const auto controlsValue = data["controls"];
    const auto* controls = controlsValue.getArray();
    REQUIRE(controls != nullptr);
    REQUIRE_FALSE(controls->isEmpty());
    std::map<juce::String, std::vector<ContractRow>> groups;
    for (const auto& entry : *controls)
    {
        REQUIRE(entry.isObject());
        REQUIRE(entry["group"].isString());
        REQUIRE(entry["control"].isString());
        REQUIRE(entry["type"].isString());
        const auto group = entry["group"].toString();
        const ContractRow row { entry["control"].toString(), entry["type"].toString() };
        REQUIRE(group.isNotEmpty());
        REQUIRE(row.control.isNotEmpty());
        REQUIRE(row.type.isNotEmpty());
        REQUIRE(std::find(groups[group].begin(), groups[group].end(), row) == groups[group].end());
        groups[group].push_back(row);
    }

    return groups;
}

void collectControls(juce::Component& component, juce::Component& root, std::vector<juce::Component*>& found)
{
    for (auto* child : component.getChildren())
    {
        if (!child->isVisible())
            continue;

        // The component is not on the desktop, so the test makes the handler to read the role.
        const auto handler = child->createAccessibilityHandler();
        const auto image = handler != nullptr && handler->getRole() == juce::AccessibilityRole::image;

        // A field or a selector is one control. Its inner editor and clear button are parts of it.
        if (dynamic_cast<TextField*>(child) != nullptr || dynamic_cast<ComboBox*>(child) != nullptr
            || dynamic_cast<juce::Button*>(child) != nullptr || image)
            found.push_back(child);
        else
            collectControls(*child, root, found);
    }
}

// Lists the controls of a composite in reading order: top to bottom, then left to right.
std::vector<ContractRow> liveControls(juce::Component& composite)
{
    std::vector<juce::Component*> found;
    collectControls(composite, composite, found);
    std::stable_sort(found.begin(), found.end(), [&composite](juce::Component* a, juce::Component* b)
    {
        const auto pa = composite.getLocalPoint(a, juce::Point<int>());
        const auto pb = composite.getLocalPoint(b, juce::Point<int>());
        return pa.y != pb.y ? pa.y < pb.y : pa.x < pb.x;
    });

    std::vector<ContractRow> rows;
    for (auto* component : found)
    {
        if (auto* field = dynamic_cast<TextField*>(component))
        {
            const auto type = field->style() == TextField::Style::Multiline ? "Multiline text field"
                            : field->model().readOnly                      ? "Read-only text"
                                                                           : "Text field";
            rows.push_back({ field->model().label, type });
        }
        else if (auto* selector = dynamic_cast<ComboBox*>(component))
        {
            rows.push_back({ selector->model().label, "Selector" });
        }
        else if (auto* button = dynamic_cast<juce::Button*>(component))
        {
            // Install Selected shows the count of checked packs, for example "Install Selected (2)".
            auto text = button->getButtonText();
            if (text.endsWithChar(')') && text.contains(" ("))
                text = text.upToLastOccurrenceOf(" (", false, false);
            rows.push_back({ text, "Button" });
        }
        else
        {
            // A preview has a group title, and a group title shows in uppercase.
            rows.push_back({ component->getTitle().toUpperCase(), "Preview" });
        }
    }

    return rows;
}
} // namespace

TEST_CASE("The INSTALL controls match the fixture labels, order, and types")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto contract = installContract();
    REQUIRE(contract.count("PACK DETAILS") == 1);
    REQUIRE(contract.count("INSTALL") == 1);

    InstallPage page;
    page.setModel(makeInstallPageModel(soundpackWorkspaceFixture()));

    for (const auto width : { 1024, tokens::size::workflowMinWidth })
    {
        CAPTURE(width);
        page.setSize(width, page.naturalHeight(width));
        CHECK(liveControls(page.details()) == contract.at("PACK DETAILS"));
        CHECK(liveControls(page.target()) == contract.at("INSTALL"));
    }
}

TEST_CASE("The active pack and the batch selection are separate on INSTALL")
{
    auto workspace = soundpackWorkspaceFixture();
    // Glass Motion is not checked. Its selection makes it the active pack and leaves the batch as it is.
    workspace.activePackId = "glass";
    const auto model = makeInstallPageModel(workspace);

    CHECK(model.library.activePackId == "glass");
    CHECK(model.details.packId == "glass");
    CHECK(model.details.name == "Glass Motion");
    CHECK(model.presets.packId == "glass");
    REQUIRE_FALSE(model.target.preview.empty());
    CHECK(model.target.preview.front().name == "Glass Motion\\");
    CHECK(model.target.selectedPackIds == juce::StringArray { "starter", "night" });

    // A check changes the batch and leaves the active pack as it is.
    workspace.packs[0].item.checked = true;
    workspace.packs[1].item.checked = false;
    const auto checked = makeInstallPageModel(workspace);
    CHECK(checked.details.packId == "glass");
    CHECK(checked.target.selectedPackIds == juce::StringArray { "glass", "night" });
}

TEST_CASE("A right-click or Shift+F10 on a modulation source tab opens the connections of that source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LowerWorkspace workspace;
    workspace.setSize(1461, 400);
    std::vector<EditorPanelAction> actions;
    workspace.setPanelCallback([&actions](const EditorPanelAction& action) { actions.push_back(action); });
    std::map<juce::String, std::vector<juce::Component*>> found;
    collect(workspace, found);

    const auto right = juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    const auto rightClick = [&](juce::Component& tab)
    {
        const auto point = tab.getLocalBounds().getCentre().toFloat();
        const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), point, right, 0.0f, 0.0f,
                                       0.0f, 0.0f, 0.0f, &tab, &tab, now, point, now, 1, false };
        tab.mouseDown(event);
        tab.mouseUp(event);
    };
    const auto opened = [&actions](const juce::String& id, ModulationSourceId source)
    {
        REQUIRE_FALSE(actions.empty());
        const auto* open = std::get_if<OpenModulation>(&actions.back());
        REQUIRE(open != nullptr);
        CHECK(open->target == FocusTarget { FocusArea::Workspace, id });
        REQUIRE(open->source.has_value());
        CHECK(*open->source == source);
    };

    const std::vector<std::pair<juce::String, ModulationSourceId>> tabs {
        { "workspace.envelope.0", { ModulatorKind::Envelope, 0 } },
        { "workspace.envelope.3", { ModulatorKind::Envelope, 3 } },
        { "workspace.lfo.1", { ModulatorKind::Lfo, 1 } },
        { "workspace.lfo.5", { ModulatorKind::Lfo, 5 } },
        { "workspace.math.2", { ModulatorKind::Math, 2 } },
    };
    for (const auto& [id, source] : tabs)
    {
        CAPTURE(id);
        REQUIRE(found.count(id) == 1);
        auto& tab = *found[id].front();
        actions.clear();
        rightClick(tab);
        REQUIRE(actions.size() == 1);
        opened(id, source);
        actions.clear();
        CHECK(tab.keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
        REQUIRE(actions.size() == 1);
        opened(id, source);
    }

    // RANDOM has no source pop-up.
    actions.clear();
    rightClick(*found["workspace.random"].front());
    CHECK(std::none_of(actions.begin(), actions.end(), [](const EditorPanelAction& action)
                       { return std::holds_alternative<OpenModulation>(action); }));
}

TEST_CASE("A right-click or Shift+F10 on an MPE gesture opens the connections of its shown curve")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LowerWorkspace workspace;
    workspace.setSize(1461, 400);
    std::vector<EditorPanelAction> actions;
    workspace.setPanelCallback([&actions](const EditorPanelAction& action) { actions.push_back(action); });

    // PRESS stores only Curve 2, so its connections are the connections of the second Press lane.
    LowerWorkspaceModel model;
    model.structure.modulation.curves.push_back(
        { "expression.PRESS1", MpeDimension::Press, { { 0.0, 0.0 }, { 1.0, 1.0 } }, 1 });
    workspace.setModel(model);
    auto view = workspace.view();
    view.expressionCurve[3] = 1;
    workspace.setView(view);

    std::map<juce::String, std::vector<juce::Component*>> found;
    collect(workspace, found);
    const auto right = juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    const auto rightClick = [&](juce::Component& target, juce::Point<float> point)
    {
        const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), point, right, 0.0f, 0.0f,
                                       0.0f, 0.0f, 0.0f, &target, &target, now, point, now, 1, false };
        target.mouseDown(event);
        target.mouseUp(event);
    };
    const auto opens = [&actions](const juce::String& id, int gesture, int lane)
    {
        REQUIRE(actions.size() == 1);
        const auto* open = std::get_if<OpenModulation>(&actions.back());
        REQUIRE(open != nullptr);
        CHECK(open->target == FocusTarget { FocusArea::Workspace, id });
        REQUIRE(open->source.has_value());
        CHECK(*open->source == ModulationSourceId { ModulatorKind::Expression, gesture, lane });
    };

    for (int gesture = 0; gesture < 5; ++gesture)
    {
        CAPTURE(gesture);
        const auto id = "workspace.expression.dot." + juce::String(gesture);
        REQUIRE(found.count(id) == 1);
        auto& dot = *found[id].front();
        const auto lane = gesture == 3 ? 1 : 0;

        actions.clear();
        rightClick(dot, dot.getLocalBounds().getCentre().toFloat());
        opens(id, gesture, lane);

        actions.clear();
        CHECK(dot.keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
        opens(id, gesture, lane);

        // The gesture name takes no click, so its curve panel gets the right-click.
        auto& region = *dot.getParentComponent();
        const auto title = std::find_if(region.getChildren().begin(), region.getChildren().end(), [](auto* child)
                                        { return child->isVisible() && dynamic_cast<TextLine*>(child) != nullptr; });
        REQUIRE(title != region.getChildren().end());
        actions.clear();
        rightClick(region, (*title)->getBounds().getCentre().toFloat());
        opens(id, gesture, lane);
    }

    // The Standard MIDI inputs have no connections.
    view.bank = ExpressionBank::Standard;
    workspace.setView(view);
    actions.clear();
    auto& dot = *found["workspace.expression.dot.3"].front();
    rightClick(dot, dot.getLocalBounds().getCentre().toFloat());
    CHECK_FALSE(dot.keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
    CHECK(std::none_of(actions.begin(), actions.end(), [](const EditorPanelAction& action)
                       { return std::holds_alternative<OpenModulation>(action); }));
}
