#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/SegmentedSelector.h"
#include "components/StatusBadge.h"
#include "components/TabButton.h"
#include "components/TextLine.h"
#include "editor/SynthFixture.h"
#include "panels/ControlFactory.h"
#include "panels/LowerWorkspace.h"
#include "panels/SourceParts.h"
#include "panels/SynthPage.h"
#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;
using gallery::editor::SynthState;

constexpr std::string_view noSide { "\xE2\x80\x94" };

struct Row
{
    std::string label;
    std::string type;

    bool operator==(const Row& other) const { return label == other.label && type == other.type; }
};

std::string describe(const std::vector<Row>& rows)
{
    std::ostringstream stream;
    for (const auto& row : rows)
        stream << "[" << row.label << " | " << row.type << "] ";
    return stream.str();
}

std::vector<Row> expected(std::string_view region, std::string_view side, std::string_view occurrence,
                          std::initializer_list<std::string_view> states)
{
    std::vector<Row> result;
    for (const auto& control : controls)
    {
        const auto stateMatches = control.state == "All"
                               || std::find(states.begin(), states.end(), control.state) != states.end();
        if (control.page == "SYNTH" && control.region == region && control.side == side
            && control.occurrence == occurrence && stateMatches)
            result.push_back({ std::string(control.label), std::string(control.type) });
    }
    return result;
}

std::string text(const juce::String& value)
{
    return value.toStdString();
}

// Reads the visible controls of one production container in child order. The child order is the layout order.
void read(const juce::Component& component, std::vector<Row>& rows, bool readOnlyRegion)
{
    for (auto* child : component.getChildren())
    {
        if (!child->isVisible())
            continue;

        if (const auto* knob = dynamic_cast<const ui::Knob*>(child))
            rows.push_back({ text(knob->model().label), "Knob" });
        else if (const auto* toggle = dynamic_cast<const ui::Toggle*>(child))
            rows.push_back({ text(toggle->model().label), "Toggle" });
        else if (const auto* glyph = dynamic_cast<const ui::GlyphButton*>(child))
        {
            using Glyph = ui::GlyphButton::Glyph;
            using Role = ui::GlyphButton::Role;
            const auto type = glyph->role() == Role::Badge  ? "Selectable badge"
                            : glyph->role() == Role::Button ? "Icon button"
                            : glyph->glyph() == Glyph::Text ? "Toggle"
                                                            : "Icon toggle";
            rows.push_back({ text(glyph->model().label), type });
        }
        else if (const auto* box = dynamic_cast<const ui::ComboBox*>(child))
            rows.push_back({ text(box->model().label),
                             readOnlyRegion && box->model().readOnly ? "Read-only selector" : "Selector" });
        else if (const auto* segments = dynamic_cast<const ui::SegmentedSelector*>(child))
        {
            // Each segment is one control. Its label is the stored choice in uppercase.
            if (const auto* spec = ui::findControl(segments->model().id.toStdString()))
                for (const auto& choice : spec->choices)
                    rows.push_back({ text(ui::specText(choice.label).toUpperCase()), "Segment button" });
        }
        else if (const auto* graph = dynamic_cast<const ui::CurveGraph*>(child))
            rows.push_back({ text(graph->model().label), "Read-only graph" });
        else if (const auto* tab = dynamic_cast<const ui::TabButton*>(child))
            rows.push_back({ text(tab->model().label), "Tab" });
        else if (const auto* badge = dynamic_cast<const ui::StatusBadge*>(child))
            rows.push_back({ text(badge->text()), "Status badge" });
        else if (dynamic_cast<const ui::TextLine*>(child) != nullptr)
            rows.push_back({ text(child->getName()), "Read-only text" });
        else
            read(*child, rows, readOnlyRegion);
    }
}

std::vector<Row> actual(const juce::Component& container, bool readOnlyRegion = false)
{
    std::vector<Row> rows;
    read(container, rows, readOnlyRegion);
    return rows;
}

void checkRegion(const juce::Component& container, const std::vector<Row>& expectedRows, bool readOnlyRegion = false)
{
    REQUIRE_FALSE(expectedRows.empty());
    CHECK(container.isVisible());
    const auto actualRows = actual(container, readOnlyRegion);
    CHECK_MESSAGE(actualRows == expectedRows,
                  "expected " << describe(expectedRows) << "\nactual   " << describe(actualRows));
}

// Fixture: the production SYNTH page in an AppShell canvas at one scale. The shared state follows the page actions,
// as the app registration does. Like the app, the fixture commits each value edit and sends a new model.
struct SynthCanvas
{
    explicit SynthCanvas(double scale = 1.0, SynthState state = SynthState::ExpandedWavetable)
    {
        gallery::editor::applySynthFixture(synth, state);
        panel.source = synth.selectedSource();
        synth.setActionCallback([this](const ui::SynthPageAction& action) { commit(action); });
        synth.setPanelCallback([this](const ui::EditorPanelAction& action)
        {
            const auto result = ui::applyPanelAction(panel, action);
            synth.setSelectedSource(panel.source);
            if (const auto* edit = std::get_if<ui::SynthPageAction>(&result.request))
                commit(*edit);
        });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.setPage(&synth, "SYNTH", &workspace);
    }

    void commit(const ui::SynthPageAction& action)
    {
        edits.push_back(action);
        const auto* event = std::get_if<ui::ControlEvent>(&action);
        if (event == nullptr || event->gesture != ui::ControlGesture::Commit)
            return;

        auto model = synth.model();
        model.values[event->id] = event->value;
        synth.setModel(std::move(model));
    }

    ~SynthCanvas()
    {
        shell.setPage(nullptr, {});
    }

    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::SynthPage synth;
    ui::LowerWorkspace workspace;
    ui::AppShell shell;
    ui::EditorPanelState panel;
    std::vector<ui::SynthPageAction> edits;
};

// The live bounds of a panel in canvas px, read through the canvas transform.
juce::Rectangle<float> canvasBounds(ui::AppShell& shell, juce::Component& panel)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = holder->getLocalArea(&panel, panel.getLocalBounds().toFloat());
    return { area.getX() / scale, area.getY() / scale, area.getWidth() / scale, area.getHeight() / scale };
}

const Rectangle& measured(std::string_view state, std::string_view panel, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == state && rectangle.panel == panel && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(state) << " / " << std::string(panel));
    return *found;
}

void checkBounds(ui::AppShell& shell, juce::Component& component, const Rectangle& expectedBounds)
{
    CAPTURE(std::string(expectedBounds.panel));
    CAPTURE(std::string(expectedBounds.occurrence));
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto live = canvasBounds(shell, component);
    CHECK(std::abs(live.getX() - static_cast<float>(expectedBounds.x)) <= 2.0f);
    CHECK(std::abs(live.getY() - static_cast<float>(expectedBounds.y)) <= 2.0f);
    CHECK(std::abs(live.getRight() - static_cast<float>(expectedBounds.x + expectedBounds.width)) <= 2.0f);
    CHECK(std::abs(live.getBottom() - static_cast<float>(expectedBounds.y + expectedBounds.height)) <= 2.0f);
}

void checkSources(ui::SynthPage& synth)
{
    for (int index = 0; index < 6; ++index)
    {
        CAPTURE(index);
        auto& row = synth.source(index);
        const auto side = index < 3 ? "Left" : "Right";
        const auto occurrence = std::to_string(index + 1);
        const auto state = row.kind() == ui::SourceKind::Noise ? "Noise" : "Pitched";
        checkRegion(row.header(), expected("Source/Header", side, occurrence, { state }));
        checkRegion(row.sound(), expected("Source/Sound", side, occurrence, { state }));
    }
}

void checkFilters(ui::SynthPage& synth)
{
    checkRegion(synth.filter(0), expected("Shared filter", "left", "1", {}));
    checkRegion(synth.filter(1), expected("Shared filter", "right", "2", {}));
}

juce::MouseEvent click(juce::Component& component)
{
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> corner { 2.0f, 2.0f };
    return { juce::Desktop::getInstance().getMainMouseSource(), corner, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &component,
             &component, now, corner, now, 1, false };
}
} // namespace

TEST_CASE("The SYNTH source rows and filter strips match the layout contract at both canvas scales")
{
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        SynthCanvas canvas(scale);
        // The fixture has two Wavetable sources, a Granular source, two Sampler sources, and a Noise source.
        CHECK(canvas.synth.source(5).kind() == ui::SourceKind::Noise);
        CHECK(canvas.synth.source(3).kind() == ui::SourceKind::Sampler);
        checkSources(canvas.synth);
        checkFilters(canvas.synth);
    }
}

TEST_CASE("Each SYNTH center state matches the layout contract")
{
    SUBCASE("expanded Wavetable source")
    {
        SynthCanvas canvas(1.0, SynthState::ExpandedWavetable);
        auto& panel = canvas.synth.expanded(0);
        const std::initializer_list<std::string_view> state { "Expanded wavetable" };
        checkRegion(panel.wavetableGroup(), expected("Expanded source/Wavetable", "Center", noSide, state));
        checkRegion(panel.fmGroup(), expected("Expanded source/FM", "Center", noSide, state));
        checkRegion(panel.ringModGroup(), expected("Expanded source/Ring mod", "Center", noSide, state));
        checkRegion(panel.filter(), expected("Expanded source/Filter", "Center", noSide, state));
        CHECK_FALSE(canvas.synth.analyzer().isVisible());
    }

    SUBCASE("expanded Noise source")
    {
        SynthCanvas canvas(1.0, SynthState::ExpandedNoise);
        auto& panel = canvas.synth.expanded(5);
        const std::initializer_list<std::string_view> state { "Expanded Noise" };
        checkRegion(panel.noiseGroup(), expected("Expanded source/Noise", "Center", noSide, state));
        checkRegion(panel.filter(), expected("Expanded source/Filter", "Center", noSide, state));
        CHECK_FALSE(panel.wavetableGroup().isVisible());
        CHECK_FALSE(panel.fmGroup().isVisible());
    }

    SUBCASE("expanded Sampler source")
    {
        SynthCanvas canvas(1.0, SynthState::ExpandedSampler);
        auto& panel = canvas.synth.expanded(3);
        const std::initializer_list<std::string_view> state { "Expanded Sampler" };
        checkRegion(panel.sampleGroup(), expected("Expanded source/Sample", "Center", noSide, state));
        checkRegion(panel.filter(), expected("Expanded source/Filter", "Center", noSide, state));
        // The stored Sampler fields show beside the display as editable controls.
        for (const auto& [id, label] : { std::pair { "Source 4 Sampler Start Offset", "Start Offset" },
                                         std::pair { "Source 4 Sampler Normalisation Gain", "+12dB boost" } })
        {
            CAPTURE(id);
            auto* control = panel.control(id);
            REQUIRE(control != nullptr);
            CHECK(control->isVisible());
            CHECK(control->getParentComponent()->isVisible());
            CHECK_FALSE(control->getBounds().isEmpty());
            const auto* model = ui::controlModel(*control);
            REQUIRE(model != nullptr);
            CHECK_FALSE(model->readOnly);
            CHECK(model->label == label);
        }
        CHECK_FALSE(panel.readOnlyGroup().isVisible());
        CHECK_FALSE(panel.wavetableGroup().isVisible());
        CHECK_FALSE(panel.noiseGroup().isVisible());
    }

    SUBCASE("expanded Granular source")
    {
        SynthCanvas canvas(1.0, SynthState::ExpandedGranular);
        auto& panel = canvas.synth.expanded(2);
        REQUIRE(panel.kind() == ui::SourceKind::Granular);
        const std::initializer_list<std::string_view> state { "Expanded Granular" };
        checkRegion(panel.sampleGroup(), expected("Expanded source/Granular", "Center", noSide, state));
        checkRegion(panel.filter(), expected("Expanded source/Filter", "Center", noSide, { "Expanded Sampler" }));
        CHECK_FALSE(panel.readOnlyGroup().isVisible());
        CHECK_FALSE(panel.wavetableGroup().isVisible());
    }

    SUBCASE("expanded read-only source")
    {
        // Solstice does not know the stored type 7, so the source shows the read-only group.
        SynthCanvas canvas(1.0, SynthState::ExpandedSampler);
        auto model = canvas.synth.model();
        model.values["Source 4 Type"] = 7.0;
        canvas.synth.setModel(std::move(model));
        auto& panel = canvas.synth.expanded(3);
        REQUIRE(panel.kind() == ui::SourceKind::Unknown);
        checkRegion(panel.readOnlyGroup(),
                    expected("Expanded source/Read-only", "Center", noSide, { "Expanded read-only source" }), true);
        checkRegion(panel.filter(), expected("Expanded source/Filter", "Center", noSide, { "Expanded read-only source" }));
        CHECK_FALSE(panel.sampleGroup().isVisible());
        CHECK_FALSE(panel.wavetableGroup().isVisible());
        CHECK_FALSE(panel.noiseGroup().isVisible());
    }
    SUBCASE("analyzer")
    {
        SynthCanvas canvas(1.0, SynthState::Analyzer);
        checkRegion(canvas.synth.analyzer(), expected("Analyzer", "Center", noSide, { "Analyzer" }));
        for (int index = 0; index < 6; ++index)
            CHECK_FALSE(canvas.synth.expanded(index).isVisible());
        checkSources(canvas.synth);
        checkFilters(canvas.synth);
    }
}

TEST_CASE("The SYNTH rows, the expanded Wavetable groups, the analyzer, and Filter 2 match the measured bounds")
{
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        SynthCanvas canvas(scale);
        auto& synth = canvas.synth;
        auto& shell = canvas.shell;
        for (int index = 0; index < 6; ++index)
        {
            const auto panel = index < 3 ? "Source 1, Source 2, Source 3" : "Source 4, Source 5, Source 6";
            checkBounds(shell, synth.source(index), measured("Analyzer", panel, std::to_string(index % 3 + 1)));
        }

        auto& expanded = synth.expanded(0);
        checkBounds(shell, expanded, measured("Source 1 expanded", "Center", "1"));
        checkBounds(shell, expanded.wavetableGroup(), measured("Wavetable expanded", "Wavetable group and its display", "1"));
        checkBounds(shell, expanded.wavetableDisplay(), measured("Wavetable expanded", "Wavetable group and its display", "2"));
        const auto groups = "FM group, Ring Mod group, local Filter";
        checkBounds(shell, expanded.fmGroup(), measured("Wavetable expanded", groups, "1"));
        checkBounds(shell, expanded.ringModGroup(), measured("Wavetable expanded", groups, "2"));
        checkBounds(shell, expanded.filter(), measured("Wavetable expanded", groups, "3"));

        // The Wavetable dials sit at one pitch. Each knob shows its full caption, and the captions do not overlap.
        const auto group = canvasBounds(shell, expanded.wavetableGroup());
        auto right = canvasBounds(shell, expanded.wavetableDisplay()).getRight();
        std::optional<float> previous;
        std::optional<float> pitch;
        for (const auto& [suffix, caption] : { std::pair { "Wavetable Position", "WT Pos" },
                                               std::pair { "Wavetable Morph", "MORPH" },
                                               std::pair { "Wavetable Detune", "Detune" },
                                               std::pair { "Wavetable Unison", "Unison" },
                                               std::pair { "Wavetable Symmetry", "Symmetry" },
                                               std::pair { "Wavetable Stereo Spread", "Spread" } })
        {
            CAPTURE(caption);
            auto* control = expanded.control(juce::String("Source 1 ") + suffix);
            REQUIRE(control != nullptr);
            const auto live = canvasBounds(shell, *control);
            const auto width = ui::textWidth(caption, ui::tokens::type::caption);
            if (std::string_view(caption) != "MORPH")
                CHECK(live.getWidth() >= width);
            const auto centre = live.getCentreX();
            CHECK(centre - width / 2.0f >= right - 1.0f);
            right = centre + width / 2.0f;
            CHECK(right <= group.getRight() + 1.0f);
            if (previous)
            {
                if (!pitch)
                    pitch = centre - *previous;
                CHECK(centre - *previous == doctest::Approx(*pitch).epsilon(0.05));
            }
            previous = centre;
        }

        auto& filter = synth.filter(1);
        const auto well = "Filter 2 response well and type label";
        checkBounds(shell, const_cast<ui::CurveGraph&>(filter.response()), measured("Analyzer", well, "1"));
        REQUIRE(filter.control("Filter 2 Type") != nullptr);
        checkBounds(shell, *filter.control("Filter 2 Type"), measured("Analyzer", well, "2"));
        const std::array<const char*, 4> knobs { "Filter 2 Cutoff", "Filter 2 Resonance", "Filter 2 Drive",
                                                 "Filter 2 Keytracking" };
        for (std::size_t index = 0; index < knobs.size(); ++index)
        {
            REQUIRE(filter.control(knobs[index]) != nullptr);
            checkBounds(shell, *filter.control(knobs[index]),
                        measured("Analyzer", "Filter 2 Cut, Res, Drive, Key with labels", std::to_string(index + 1)));
        }
        checkBounds(shell, filter.tone(), measured("Analyzer", "Filter 2 tone strip and its power", "1"));

        // The analyzer takes the same center rectangle. The rows and strips stay in place.
        const auto rowBefore = synth.source(2).getScreenBounds();
        const auto filterBefore = synth.filter(0).getScreenBounds();
        synth.setSelectedSource(std::nullopt);
        checkBounds(shell, synth.analyzer(), measured("Analyzer", "Center", "1"));
        const auto analyzer = "Analyzer tabs, WAVEFORM tab, SPECTRUM ANALYZER tab, graph well";
        checkBounds(shell, synth.analyzerTab(0), measured("Analyzer", analyzer, "2"));
        checkBounds(shell, synth.analyzerTab(1), measured("Analyzer", analyzer, "3"));
        checkBounds(shell, synth.analyzerGraph(0), measured("Analyzer", analyzer, "4"));
        checkBounds(shell, synth.analyzerGraph(1), measured("Analyzer", analyzer, "4"));
        CHECK(synth.source(2).getScreenBounds() == rowBefore);
        CHECK(synth.filter(0).getScreenBounds() == filterBefore);
    }
}

TEST_CASE("CP01: a source click selects the source, and a second badge click shows the analyzer")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    REQUIRE(synth.selectedSource() == 0);
    CHECK(synth.source(0).model().selected);

    // Source 3 is a Granular source. It is off in the fixture. Its badge shows its panel in the center, marks its row,
    // and turns it on.
    synth.source(2).badge().onClick();
    REQUIRE(synth.selectedSource() == 2);
    CHECK(canvas.panel.source == 2);
    CHECK(synth.expanded(2).isVisible());
    CHECK(synth.expanded(2).kind() == ui::SourceKind::Granular);
    CHECK(synth.expanded(2).sampleGroup().isVisible());
    CHECK_FALSE(synth.expanded(0).isVisible());
    CHECK_FALSE(synth.analyzer().isVisible());
    CHECK(synth.source(2).model().selected);
    CHECK(synth.source(2).badge().isOn());
    CHECK_FALSE(synth.source(0).model().selected);
    CHECK(synth.expanded(2).getBounds() == synth.center().getLocalBounds());
    REQUIRE(canvas.edits.size() == 1);
    CHECK(std::get<ui::ControlEvent>(canvas.edits[0]).id == "Source 3 Enabled");

    // A second click on the same badge clears the selection and shows the analyzer.
    synth.source(2).badge().onClick();
    CHECK_FALSE(synth.selectedSource().has_value());
    CHECK(synth.analyzer().isVisible());
    for (int index = 0; index < 6; ++index)
        CHECK_FALSE(synth.source(index).model().selected);
    CHECK(canvas.edits.size() == 1);

    // A click in a powered-off row selects it and asks for the power edit.
    synth.source(1).mouseDown(click(synth.source(1)));
    CHECK(synth.selectedSource() == 1);
    REQUIRE(canvas.edits.size() == 2);
    const auto* power = std::get_if<ui::ControlEvent>(&canvas.edits[1]);
    REQUIRE(power != nullptr);
    CHECK(power->id == "Source 2 Enabled");
    CHECK(power->value == doctest::Approx(1.0));

    // A click on the background of a row that is on selects it with no edit.
    synth.source(0).mouseDown(click(synth.source(0)));
    CHECK(synth.selectedSource() == 0);
    CHECK(canvas.edits.size() == 2);
}

TEST_CASE("CP02: the analyzer replaces the expanded source, and a source selection closes it")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    const auto center = synth.center().getBounds();

    REQUIRE(ui::applyPanelAction(canvas.panel, ui::ShowAnalyzer {}).stateChanged);
    synth.setSelectedSource(canvas.panel.source);
    CHECK(synth.analyzer().isVisible());
    CHECK(synth.analyzer().getBounds() == synth.center().getLocalBounds());
    CHECK(synth.center().getBounds() == center);
    CHECK_FALSE(synth.source(0).model().selected);
    CHECK(synth.analyzerGraph(0).model().label == "Waveform");
    CHECK(synth.analyzerGraph(1).model().label == "Spectrum");
    CHECK_FALSE(synth.analyzerGraph(0).model().trace.empty());

    // Without an output snapshot the graphs show no trace.
    auto model = synth.model();
    model.analyzer = {};
    synth.setModel(model);
    CHECK(synth.analyzerGraph(1).model().trace.empty());

    synth.source(4).badge().onClick();
    CHECK(synth.selectedSource() == 4);
    CHECK_FALSE(synth.analyzer().isVisible());
    CHECK(synth.expanded(4).isVisible());
}

TEST_CASE("The analyzer tabs show one graph at a time, and the tab choice stays after a source visit")
{
    SynthCanvas canvas(1.0, SynthState::Analyzer);
    auto& synth = canvas.synth;
    REQUIRE(synth.analyzer().isVisible());
    CHECK(synth.analyzerView() == 0);
    CHECK(synth.analyzerTab(0).model().selected);
    CHECK_FALSE(synth.analyzerTab(1).model().selected);
    CHECK(synth.analyzerGraph(0).isVisible());
    CHECK_FALSE(synth.analyzerGraph(1).isVisible());

    synth.analyzerTab(1).select();
    CHECK(synth.analyzerView() == 1);
    CHECK(synth.analyzerTab(1).model().selected);
    CHECK_FALSE(synth.analyzerTab(0).model().selected);
    CHECK_FALSE(synth.analyzerGraph(0).isVisible());
    CHECK(synth.analyzerGraph(1).isVisible());
    CHECK(synth.analyzerGraph(1).getBounds() == synth.analyzerGraph(0).getBounds());
    CHECK(canvas.edits.empty());

    synth.source(0).badge().onClick();
    synth.source(0).badge().onClick();
    REQUIRE(synth.analyzer().isVisible());
    CHECK(synth.analyzerView() == 1);

    // The Left key moves to WAVEFORM.
    synth.analyzerTab(1).keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    CHECK(synth.analyzerView() == 0);
}

TEST_CASE("While the synth plays, the analyzer follows the live output and each powered-on source shows its own trace")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    // Only Source 1 plays in the fixture. Source 2 is a wavetable source too.
    auto model = synth.model();
    model.values["Source 2 Enabled"] = 1.0;
    synth.setModel(model);
    REQUIRE(synth.selectedSource() == 0);
    const auto preview = synth.source(0).waveform().model().trace;
    const auto display = synth.expanded(0).wavetableDisplay().model().trace;
    const auto secondPreview = synth.source(1).waveform().model().trace;
    const auto offPreview = synth.source(2).waveform().model().trace;
    const auto quietPreview = synth.source(4).waveform().model().trace;

    ui::AnalyzerSnapshot live;
    live.waveform = { { 0.0, 0.5 }, { 0.25, 0.9 }, { 0.5, 0.5 }, { 0.75, 0.1 }, { 1.0, 0.5 } };
    live.spectrum = { { 0.0, 0.2 }, { 1.0, 0.6 } };
    synth.setLiveOutput(live);
    // The mixed output does not replace a source graph.
    CHECK(synth.source(0).waveform().model().trace == preview);

    // A sine in Source 1 and a saw in Source 2 show their own shapes.
    const std::vector<ui::GraphPoint> sine { { 0.0, 0.5 }, { 0.25, 0.9 }, { 0.5, 0.5 }, { 0.75, 0.1 }, { 1.0, 0.5 } };
    const std::vector<ui::GraphPoint> saw { { 0.0, 0.1 }, { 0.5, 0.9 }, { 0.5, 0.1 }, { 1.0, 0.9 } };
    std::array<std::vector<ui::GraphPoint>, 6> traces;
    traces[0] = sine;
    traces[1] = saw;
    traces[2] = saw;
    synth.setLiveSources(traces);
    CHECK(synth.source(0).waveform().model().trace == sine);
    CHECK(synth.expanded(0).wavetableDisplay().model().trace == sine);
    CHECK(synth.source(1).waveform().model().trace == saw);
    CHECK(synth.source(2).waveform().model().trace == offPreview);
    // A source without a trace keeps its static shape.
    CHECK(synth.source(4).waveform().model().trace == quietPreview);

    // A new model keeps the live traces until the next feedback tick.
    synth.setModel(synth.model());
    CHECK(synth.source(0).waveform().model().trace == sine);
    CHECK(synth.source(1).waveform().model().trace == saw);

    // The analyzer shows the live waveform and spectrum.
    synth.source(0).badge().onClick();
    REQUIRE(synth.analyzer().isVisible());
    CHECK(synth.analyzerGraph(0).model().trace == live.waveform);
    CHECK(synth.analyzerGraph(1).model().trace == live.spectrum);

    // Idle output restores the static shapes.
    synth.setLiveOutput({});
    synth.setLiveSources({});
    CHECK(synth.source(0).waveform().model().trace == preview);
    CHECK(synth.expanded(0).wavetableDisplay().model().trace == display);
    CHECK(synth.source(1).waveform().model().trace == secondPreview);
    CHECK(synth.analyzerGraph(0).model().trace == synth.model().analyzer.waveform);
}

TEST_CASE("A powered-on Sampler and Granular source show their own live traces in the row and the expanded panel")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    // The fixture powers on only Source 1, so a Sampler or Granular row keeps its preview until its source is on.
    auto model = synth.model();
    model.values["Source 3 Enabled"] = 1.0;
    model.values["Source 4 Enabled"] = 1.0;
    synth.setModel(model);
    REQUIRE(synth.source(2).kind() == ui::SourceKind::Granular);
    REQUIRE(synth.source(3).kind() == ui::SourceKind::Sampler);
    const auto granularPreview = synth.source(2).waveform().model().trace;
    const auto samplerPreview = synth.source(3).waveform().model().trace;

    const std::vector<ui::GraphPoint> grains { { 0.0, 0.5 }, { 0.2, 0.8 }, { 0.4, 0.3 }, { 1.0, 0.5 } };
    const std::vector<ui::GraphPoint> sample { { 0.0, 0.1 }, { 0.5, 0.9 }, { 1.0, 0.1 } };
    std::array<std::vector<ui::GraphPoint>, 6> traces;
    traces[2] = grains;
    traces[3] = sample;
    synth.setLiveSources(traces);
    CHECK(synth.source(2).waveform().model().trace == grains);
    CHECK(synth.source(3).waveform().model().trace == sample);
    for (const auto source : { 2, 3 })
    {
        CAPTURE(source);
        synth.setSelectedSource(source);
        CHECK(synth.expanded(source).sampleDisplay().model().trace == traces[static_cast<std::size_t>(source)]);
    }

    synth.setLiveSources({});
    CHECK(synth.source(2).waveform().model().trace == granularPreview);
    CHECK(synth.source(3).waveform().model().trace == samplerPreview);
}

TEST_CASE("CP03: a filter type change updates its response and keeps the expanded source in the center")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    auto& filter = synth.filter(0);
    const auto lowPass = filter.response().model().trace;
    REQUIRE_FALSE(lowPass.empty());

    // The type selector sends the stored choice. The owner commits it and sends a new model.
    auto* type = dynamic_cast<ui::LabelClip*>(filter.control("Filter 1 Type"));
    REQUIRE(type != nullptr);

    // The type selector opens its tile panel at the measured rectangle. Filter 2 uses the same offset.
    const auto& card = measured("Filter type panel", "Card, body, close icon", "1");
    CHECK(filter.typePanelBounds() == juce::Rectangle<int>(card.x, card.y, card.width, card.height));
    CHECK(juce::Rectangle<int>(0, 0, 1461, 972).contains(synth.filter(1).typePanelBounds()));
    CHECK(synth.expanded(0).filter().typePanelBounds().isEmpty());

    // The tile panel opens at the measured card for Filter 1 and at the derived card for Filter 2, at each scale.
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        SynthCanvas scaled(scale);
        const std::array<std::pair<int, juce::Rectangle<int>>, 2> panels {
            { { 1, { card.x, card.y, card.width, card.height } }, { 2, { 860, 371, 412, 470 } } }
        };
        for (const auto& [number, expectedPanel] : panels)
        {
            CAPTURE(number);
            auto& strip = scaled.synth.filter(number - 1);
            CHECK(strip.typePanelBounds() == expectedPanel);
            auto* clip = dynamic_cast<ui::LabelClip*>(strip.control("Filter " + juce::String(number) + " Type"));
            REQUIRE(clip != nullptr);
            auto* box = dynamic_cast<ui::ComboBox*>(&clip->control());
            REQUIRE(box != nullptr);
            box->showMenu();
            auto* menu = box->openMenu();
            REQUIRE(menu != nullptr);
            CHECK(menu->style() == ui::SelectorMenuStyle::FilterGrid);
            const auto live = canvasBounds(scaled.shell, *menu);
            CHECK(std::abs(live.getX() - static_cast<float>(expectedPanel.getX())) <= 2.0f);
            CHECK(std::abs(live.getY() - static_cast<float>(expectedPanel.getY())) <= 2.0f);
            CHECK(std::abs(live.getRight() - static_cast<float>(expectedPanel.getRight())) <= 2.0f);
            CHECK(std::abs(live.getBottom() - static_cast<float>(expectedPanel.getBottom())) <= 2.0f);

            // EDITOR_UI.md measures the Filter 1 tiles. Filter 2 moves them by the offset between the two strips.
            namespace canvas = ui::tokens::canvas;
            const auto shift = number == 1 ? juce::Point<int>()
                                           : ui::canvasRectangle(canvas::filter2).getPosition()
                                                 - ui::canvasRectangle(canvas::filter1).getPosition();
            constexpr std::array<int, 3> tileX { 159, 277, 397 };
            constexpr std::array<int, 5> tileY { 421, 500, 579, 658, 737 };
            REQUIRE(menu->choiceCount() == static_cast<int>(tileX.size() * tileY.size()));
            for (int index = 0; index < menu->choiceCount(); ++index)
            {
                CAPTURE(index);
                const juce::Rectangle<float> expectedTile {
                    static_cast<float>(tileX[static_cast<size_t>(index % 3)] + shift.x),
                    static_cast<float>(tileY[static_cast<size_t>(index / 3)] + shift.y),
                    static_cast<float>(canvas::filterTypeTile.width), static_cast<float>(canvas::filterTypeTile.height)
                };
                const auto tile = canvasBounds(scaled.shell, menu->choice(index));
                CHECK(std::abs(tile.getX() - expectedTile.getX()) <= 2.0f);
                CHECK(std::abs(tile.getY() - expectedTile.getY()) <= 2.0f);
                CHECK(std::abs(tile.getRight() - expectedTile.getRight()) <= 2.0f);
                CHECK(std::abs(tile.getBottom() - expectedTile.getBottom()) <= 2.0f);
            }
        }
    }

    CHECK(type->control().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(canvas.edits.size() == 1);
    CHECK(std::get<ui::ControlEvent>(canvas.edits[0]).id == "Filter 1 Type");

    auto model = synth.model();
    model.values["Filter 1 Type"] = 4.0; // HP12
    synth.setModel(model);
    const auto highPass = filter.response().model().trace;
    REQUIRE(highPass.size() == lowPass.size());
    CHECK(highPass.front().y < lowPass.front().y);
    for (const auto* id : { "Filter 1 Cutoff", "Filter 1 Resonance", "Filter 1 Drive", "Filter 1 Keytracking" })
        CHECK(filter.control(id)->isVisible());

    // SATURATION shows Drive, Level, and Bias in place of the cutoff knobs.
    model.values["Filter 1 Type"] = 13.0;
    synth.setModel(model);
    CHECK_FALSE(filter.control("Filter 1 Cutoff")->isVisible());
    CHECK_FALSE(filter.control("Filter 1 Keytracking")->isVisible());
    for (const auto* id : { "Filter 1 Drive", "Filter 1 Waveshaper Level", "Filter 1 Waveshaper Bias" })
        CHECK(filter.control(id)->isVisible());

    CHECK(synth.selectedSource() == 0);
    CHECK(synth.expanded(0).isVisible());
    CHECK(synth.expanded(0).filter().isVisible());
}

TEST_CASE("CP07: a wavetable choice updates the content name, the row preview, and the expanded source")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    auto& row = synth.source(0);
    const auto& slots = synth.model().structure.wavetableSlots;
    const auto before = synth.contentIndex(0);
    REQUIRE(before >= 0);
    REQUIRE(before + 1 < static_cast<int>(slots.size()));
    CHECK(row.content().model().value == doctest::Approx(before));

    // Down in the content selector loads the next wavetable at once.
    CHECK(row.content().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    const auto after = synth.contentIndex(0);
    CHECK(after == before + 1);
    CHECK(row.content().model().value == doctest::Approx(after));
    const auto& preview = slots[static_cast<std::size_t>(after)].preview;
    CHECK(row.waveform().model().trace.size() == preview.size());
    CHECK(row.waveform().model().trace.front().y == doctest::Approx(preview.front().y));
    CHECK(synth.expanded(0).wavetableDisplay().model().trace.back().y == doctest::Approx(preview.back().y));

    // The next arrow steps on. The choice is view state, so the page sends no preset edit.
    row.contentArrow(true).clicked();
    CHECK(synth.contentIndex(0) == after + 1);
    CHECK(canvas.edits.empty());

    // A Granular source shows its stored content name and cannot step.
    auto& granular = synth.source(2);
    CHECK(granular.content().model().readOnly);
    CHECK_FALSE(granular.contentArrow(true).model().enabled);
    CHECK(synth.contentIndex(2) == -1);
}

TEST_CASE("CP07: with structural edits, the wavetable choice and the source type go to the owner")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    auto model = synth.model();
    model.structure.structuralEdits = true;
    synth.setModel(model);
    std::vector<ui::ContentEvent> chosen;
    synth.setContentCallback([&chosen](const ui::ContentEvent& event) { chosen.push_back(event); });

    // The page sends the choice and keeps the stored wavetable until the owner sends a new model.
    const auto before = synth.contentIndex(0);
    REQUIRE(synth.source(0).content().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(chosen.size() == 1);
    CHECK(chosen.front().source == 0);
    CHECK(chosen.front().content == before + 1);
    CHECK(synth.contentIndex(0) == before);

    // The source type selector takes input and has no Unsupported notice.
    auto* clip = dynamic_cast<ui::LabelClip*>(synth.source(0).control("Source 1 Type"));
    REQUIRE(clip != nullptr);
    auto* type = dynamic_cast<ui::ComboBox*>(&clip->control());
    REQUIRE(type != nullptr);
    CHECK_FALSE(type->model().readOnly);
    if (type->model().help.has_value())
        for (const auto& notice : type->model().help->notices)
            CHECK(notice.kind != ui::HelpNoticeKind::Unsupported);

    // The Pitch Bend or Glide switch shows the stored connection and sends a commit with the new state.
    model = synth.model();
    model.structure.sourceGlide = { true, false };
    synth.setModel(model);
    auto& bend = synth.source(0).pitchBend();
    REQUIRE(bend.model().enabled);
    CHECK(bend.isOn());
    CHECK_FALSE(synth.source(1).pitchBend().isOn());
    CHECK_FALSE(bend.getDescription().contains("cannot change"));
    canvas.edits.clear();
    bend.clicked();
    REQUIRE(canvas.edits.size() == 1);
    const auto* sent = std::get_if<ui::ControlEvent>(&canvas.edits.front());
    REQUIRE(sent != nullptr);
    CHECK(sent->id == "Source 1 Pitch Bend");
    CHECK(sent->gesture == ui::ControlGesture::Commit);
    CHECK(sent->value == 0.0);
}

TEST_CASE("A Noise source has no pitch controls and no content arrows in its row or in the center")
{
    SynthCanvas canvas(1.0, SynthState::ExpandedNoise);
    auto& synth = canvas.synth;
    auto& row = synth.source(5);
    REQUIRE(row.kind() == ui::SourceKind::Noise);
    CHECK(synth.selectedSource() == 5);
    CHECK_FALSE(row.contentArrow(false).isVisible());
    CHECK_FALSE(row.contentArrow(true).isVisible());
    for (const auto* id : { "Source 6 Coarse", "Source 6 Fine", "Source 6 Pitch Keytracking Enabled" })
    {
        CAPTURE(id);
        CHECK_FALSE(row.control(id)->isVisible());
    }

    const auto center = actual(synth.center());
    const auto has = [&center](std::string_view label)
    {
        return std::any_of(center.begin(), center.end(), [label](const Row& row) { return row.label == label; });
    };
    CHECK(has("Noise type"));
    CHECK_FALSE(has("Coarse"));
    CHECK_FALSE(has("Previous content"));
    CHECK_FALSE(has("WT Pos"));
}

namespace
{
// True when the component and each parent up to the shell are visible.
bool visibleIn(const juce::Component& component, const juce::Component& shell)
{
    for (auto* item = &component; item != nullptr && item != &shell; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

// Collects the visible structural help parts of the SYNTH page.
void collectHelpParts(juce::Component& component, const juce::Component& shell, std::vector<juce::Component*>& parts)
{
    for (auto* child : component.getChildren())
    {
        if (!visibleIn(*child, shell))
            continue;
        if (dynamic_cast<ui::GlyphButton*>(child) != nullptr || dynamic_cast<ui::ComboBox*>(child) != nullptr
            || dynamic_cast<ui::HelpZone*>(child) != nullptr || dynamic_cast<ui::HelpFrame*>(child) != nullptr)
            parts.push_back(child);
        collectHelpParts(*child, shell, parts);
    }
}

// Reads the help of a part through AppShell, as the pointer and F1 do.
ui::HelpModel helpAt(SynthCanvas& canvas, juce::Component& part)
{
    canvas.shell.setPointerTarget(&part);
    const auto help = canvas.shell.helpTopic();
    REQUIRE(help.has_value());
    return *help;
}

bool hasNotice(const ui::HelpModel& help, ui::HelpNoticeKind kind)
{
    return std::any_of(help.notices.begin(), help.notices.end(), [kind](const ui::HelpNotice& notice)
    {
        return notice.kind == kind && notice.reason.isNotEmpty() && notice.nextAction.isNotEmpty();
    });
}
} // namespace

TEST_CASE("HELP-SYNTH: each visible SYNTH structural control gives its catalog help and sends no action")
{
    for (const auto state :
         { SynthState::ExpandedWavetable, SynthState::ExpandedNoise, SynthState::ExpandedSampler, SynthState::Analyzer })
    {
        CAPTURE(static_cast<int>(state));
        SynthCanvas canvas(1.0, state);
        std::vector<juce::Component*> parts;
        collectHelpParts(canvas.synth, canvas.shell, parts);
        REQUIRE(parts.size() >= 12);

        for (auto* part : parts)
        {
            CAPTURE(part->getName().toStdString());
            const auto* target = dynamic_cast<const ui::HelpTarget*>(part);
            REQUIRE(target != nullptr);
            const auto own = target->helpModel();
            REQUIRE(own.has_value());
            const auto help = helpAt(canvas, *part);
            CHECK(help.id == own->id);
            const auto* topic = ui::findHelp(help.id.toStdString());
            REQUIRE(topic != nullptr);
            CHECK(help.id == juce::String(std::string(topic->id)));
            CHECK(help.summary.isNotEmpty());
            CHECK(help.detail.isNotEmpty());
            // A help area puts its text on the component that it covers.
            const juce::Component* described = part;
            if (const auto* zone = dynamic_cast<const ui::HelpZone*>(part))
                described = &zone->display();
            else if (dynamic_cast<const ui::HelpFrame*>(part) != nullptr)
                described = part->getChildComponent(0);
            // A selector writes its help into the description of its own focus target. ControlFactory tests cover it.
            if (dynamic_cast<ui::ComboBox*>(part) == nullptr)
                CHECK(described->getDescription() == ui::helpText(help));
        }
        CHECK(canvas.edits.empty());
    }
}

TEST_CASE("HELP-SYNTH: source and filter parts give the topic of the field that they show")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;

    const auto content = helpAt(canvas, synth.source(0).contentArrow(true));
    CHECK(content.id == "synth.source-content");
    CHECK(content.title.isNotEmpty());
    CHECK(content.value == synth.source(0).content().model().help->value);
    CHECK(helpAt(canvas, synth.source(0).content()).id == "synth.source-content");
    CHECK(helpAt(canvas, synth.source(0).waveformHelp()).id
          == juce::String(std::string(ui::findHelp("Source 1 Type")->id)));
    CHECK(helpAt(canvas, synth.expanded(0).helpZone(0)).id
          == juce::String(std::string(ui::findHelp("Source 1 Wavetable Position")->id)));
    CHECK(helpAt(canvas, synth.filter(0).responseHelp()).id
          == juce::String(std::string(ui::findHelp("Filter 1 Type")->id)));
    CHECK(helpAt(canvas, synth.expanded(0).filter().toneArrow(true)).id
          == juce::String(std::string(ui::findHelp("Source 1 Filter Tone Post Mode Enabled")->id)));
    CHECK(helpAt(canvas, synth.expanded(0).moreHelp()).id == "synth.source-more");

    // The fixture is not editable, so the switch has its own topic, and the tooltip says why it cannot change.
    const auto bend = helpAt(canvas, synth.source(0).pitchBend());
    CHECK(bend.id == "synth.pitch-bend");
    REQUIRE(bend.notices.size() == 1);
    CHECK(bend.notices[0].kind == ui::HelpNoticeKind::Unsupported);
    CHECK(bend.notices[0].reason.isNotEmpty());
    CHECK(ui::tooltipText(bend).contains("cannot change"));

    // Source 2 is off in the fixture. Its row says why and how to turn it on.
    CHECK(hasNotice(helpAt(canvas, synth.source(1).badge()), ui::HelpNoticeKind::DisabledDependency));
    CHECK_FALSE(hasNotice(helpAt(canvas, synth.source(0).badge()), ui::HelpNoticeKind::DisabledDependency));
    CHECK(canvas.edits.empty());
}

TEST_CASE("HELP-SYNTH: a source of an unknown type gives the reason and the next action")
{
    SynthCanvas canvas(1.0, SynthState::ExpandedSampler);
    auto model = canvas.synth.model();
    model.values["Source 4 Type"] = 7.0;
    canvas.synth.setModel(std::move(model));
    auto& panel = canvas.synth.expanded(canvas.synth.selectedSource().value());
    REQUIRE(panel.readOnlyGroup().isVisible());

    for (int index = 2; index < 6; ++index)
    {
        CAPTURE(index);
        juce::Component& part = index < 5 ? static_cast<juce::Component&>(panel.helpZone(index)) : panel.storedContent();
        REQUIRE(visibleIn(part, canvas.shell));
        const auto help = helpAt(canvas, part);
        const auto topic = index < 5 ? std::string(ui::findHelp((panel.section() + " Type").toStdString())->id)
                                     : std::string("synth.source-content");
        CHECK(help.id == juce::String(topic));
        CHECK(hasNotice(help, ui::HelpNoticeKind::Unsupported));
        CHECK(help.notices[0].reason.contains("does not know"));
        CHECK(help.notices[0].nextAction.contains("Wavetable, Sampler, Noise, or Granular"));
    }
    CHECK(canvas.edits.empty());
}

TEST_CASE("HELP-SYNTH: the sample display gives the content topic, and a powered-off source says how to turn it on")
{
    SynthCanvas canvas(1.0, SynthState::ExpandedSampler);
    auto& synth = canvas.synth;
    auto& sampler = synth.expanded(3);
    REQUIRE(sampler.sampleGroup().isVisible());
    const auto help = helpAt(canvas, sampler.helpZone(5));
    CHECK(help.id == "synth.source-content");
    CHECK_FALSE(hasNotice(help, ui::HelpNoticeKind::DisabledDependency));

    // Source 3 is a Granular source that is off in the fixture. Its panel draws dimmed and gives the power notice.
    auto& granular = synth.expanded(2);
    REQUIRE(granular.isPoweredOff());
    CHECK_FALSE(granular.sampleDisplay().model().enabled);
    const auto off = granular.helpZone(5).helpModel();
    REQUIRE(off.has_value());
    CHECK(hasNotice(*off, ui::HelpNoticeKind::DisabledDependency));
    CHECK(canvas.edits.empty());
}
TEST_CASE("HELP-SYNTH: a click on the row waveform still selects the row once")
{
    SynthCanvas canvas;
    auto& zone = canvas.synth.source(4).waveformHelp();
    REQUIRE(zone.getBounds() == canvas.synth.source(4).waveform().getBounds());
    // The row listener on the sound area forwards nested clicks with the zone as the origin.
    REQUIRE(zone.getParentComponent() == &canvas.synth.source(4).sound());
    canvas.synth.source(4).mouseDown(click(zone));
    CHECK(canvas.synth.selectedSource() == 4);
}

TEST_CASE("HELP-SYNTH: an unavailable glyph button keeps its keyboard help and accepts no edit")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    auto& row = synth.source(0);
    while (synth.contentIndex(0) > 0)
        row.contentArrow(false).clicked();
    REQUIRE(synth.contentIndex(0) == 0);

    for (auto* button : { &row.contentArrow(false), &row.pitchBend() })
    {
        CAPTURE(button->getComponentID().toStdString());
        REQUIRE_FALSE(button->model().enabled);
        CHECK(button->isEnabled());
        CHECK(button->getWantsKeyboardFocus());
        const auto help = helpAt(canvas, *button);
        CHECK(button->getDescription() == ui::helpText(help));
        CHECK(std::any_of(help.notices.begin(), help.notices.end(),
                          [](const ui::HelpNotice& notice) { return notice.reason.isNotEmpty(); }));

        // A screen reader reads the title and the help. The handler offers no action.
        const auto handler = button->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getTitle() == button->model().label);
        CHECK(handler->getDescription() == ui::helpText(help));
        for (const auto action : { juce::AccessibilityActionType::press, juce::AccessibilityActionType::toggle })
            CHECK_FALSE(handler->getActions().contains(action));

        // The keys and the mouse change nothing.
        for (const auto key : { juce::KeyPress::returnKey, juce::KeyPress::spaceKey })
            CHECK_FALSE(button->keyPressed(juce::KeyPress(key)));
        button->mouseDown(click(*button));
        button->mouseUp(click(*button));
    }
    CHECK(synth.contentIndex(0) == 0);
    CHECK(canvas.edits.empty());

    // The first wavetable says why Previous does nothing.
    const auto first = helpAt(canvas, row.contentArrow(false));
    CHECK(hasNotice(first, ui::HelpNoticeKind::DisabledDependency));

    // An available arrow gives the normal button handler back.
    REQUIRE(row.contentArrow(true).model().enabled);
    CHECK(row.contentArrow(true).createAccessibilityHandler()->getActions().contains(
        juce::AccessibilityActionType::press));
}

TEST_CASE("HELP-SYNTH: the tone arrows keep the preset lock notice and add the filter state")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    auto model = synth.model();
    const juce::String tone { "Source 1 Filter Tone Post Mode Enabled" };
    const juce::String power { "Source 1 Filter Enabled" };
    REQUIRE(ui::findControl(tone.toStdString()) != nullptr);
    REQUIRE(ui::findControl(power.toStdString()) != nullptr);
    auto field = model.values[tone];
    field.presetLocked = true;
    field.notices.push_back({ ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                              "Use Save As to edit a copy." });
    model.values[tone] = field;
    model.values[power] = ui::FieldValue { ui::findControl(power.toStdString())->minimum };
    synth.setModel(std::move(model));

    for (const auto next : { false, true })
    {
        CAPTURE(next);
        auto& arrow = synth.expanded(0).filter().toneArrow(next);
        const auto help = helpAt(canvas, arrow);
        CHECK(help.id == tone);
        REQUIRE(help.notices.size() >= 2);
        CHECK(help.notices.front().kind == ui::HelpNoticeKind::PlayOnly);
        CHECK(hasNotice(help, ui::HelpNoticeKind::DisabledDependency));
        CHECK(std::any_of(help.notices.begin(), help.notices.end(), [](const ui::HelpNotice& notice)
                          { return notice.reason.contains("filter is off"); }));
        CHECK_FALSE(arrow.model().enabled);
    }
    CHECK(canvas.edits.empty());
}

TEST_CASE("HELP-SYNTH: 01-synth Filter 1 Cutoff help gives the value and the range of the mock")
{
    SynthCanvas canvas;
    auto& synth = canvas.synth;
    const auto* cutoff = ui::findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    std::optional<double> raw;
    for (int step = 0; step <= 10000 && !raw.has_value(); ++step)
    {
        const auto value = cutoff->minimum + (cutoff->maximum - cutoff->minimum) * step / 10000.0;
        if (ui::formatDisplayValue(*cutoff, value) == "1.0 kHz")
            raw = value;
    }
    REQUIRE(raw.has_value());
    auto model = synth.model();
    model.values["Filter 1 Cutoff"] = *raw;
    synth.setModel(std::move(model));

    auto* knob = synth.filter(0).control("Filter 1 Cutoff");
    REQUIRE(knob != nullptr);
    const auto help = helpAt(canvas, *knob);
    CHECK(help.id == juce::String(std::string(ui::findHelp("Filter 1 Cutoff")->id)));
    CHECK(help.value == juce::String("1.0 kHz"));
    const auto* range = std::get_if<ui::HelpEndpoints>(&help.domain);
    REQUIRE(range != nullptr);
    CHECK(range->minimum == "20 Hz");
    CHECK(range->maximum == "15.0 kHz");
}