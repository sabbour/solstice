#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "editor/RoutingFixture.h"
#include "editor/SynthFixture.h"
#include "panels/ControlFactory.h"
#include "panels/LowerWorkspace.h"
#include "panels/RoutingPage.h"
#include "panels/SchemaControls.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;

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
                          std::string_view state = "All")
{
    std::vector<Row> result;
    for (const auto& control : controls)
        if (control.page == "ROUTING" && control.region == region && control.side == side
            && control.occurrence == occurrence && (control.state == "All" || control.state == state))
            result.push_back({ std::string(control.label), std::string(control.type) });
    return result;
}

std::string text(const juce::String& value)
{
    return value.toStdString();
}

// Reads the visible controls of one production container in child order. The child order is the layout order.
void read(const juce::Component& component, std::vector<Row>& rows)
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
            const auto type = glyph->role() == Role::ReadOnlyBadge ? "Read-only badge"
                            : glyph->role() == Role::Badge         ? "Selectable badge"
                            : glyph->role() == Role::Button        ? "Icon button"
                            : glyph->glyph() == Glyph::Text        ? "Toggle"
                                                                   : "Icon toggle";
            rows.push_back({ text(glyph->model().label), type });
        }
        else if (const auto* box = dynamic_cast<const ui::ComboBox*>(child))
            rows.push_back({ text(box->model().label), "Selector" });
        else if (const auto* tile = dynamic_cast<const ui::ConfigurationTile*>(child))
            rows.push_back({ text(tile->name()), "Diagram tile" });
        else
            read(*child, rows);
    }
}

void checkRegion(const juce::Component& container, const std::vector<Row>& expectedRows)
{
    REQUIRE_FALSE(expectedRows.empty());
    CHECK(container.isVisible());
    std::vector<Row> actualRows;
    read(container, actualRows);
    CHECK_MESSAGE(actualRows == expectedRows,
                  "expected " << describe(expectedRows) << "\nactual   " << describe(actualRows));
}

// Fixture: the production ROUTING page in an AppShell canvas at one scale, at the values of mock 02. Like the app, the
// fixture commits each value edit and sends a new model.
struct RoutingCanvas
{
    explicit RoutingCanvas(double scale = 1.0)
    {
        gallery::editor::applyRoutingFixture(routing);
        routing.setControlCallback([this](const ui::ControlEvent& event)
        {
            edits.push_back(event);
            if (event.gesture != ui::ControlGesture::Commit)
                return;
            auto model = routing.model();
            model.values[event.id] = event.value;
            routing.setModel(std::move(model));
        });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.setPage(&routing, "ROUTING", &workspace);
    }

    ~RoutingCanvas()
    {
        shell.setPage(nullptr, {});
    }

    void set(const juce::String& id, double value)
    {
        auto model = routing.model();
        model.values[id] = value;
        routing.setModel(std::move(model));
    }

    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::RoutingPage routing;
    ui::LowerWorkspace workspace;
    ui::AppShell shell;
    std::vector<ui::ControlEvent> edits;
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

const Rectangle& measured(std::string_view panel, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == "Routing" && rectangle.panel == panel && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(panel) << " / " << std::string(occurrence));
    return *found;
}

void checkBounds(ui::AppShell& shell, juce::Component& component, const Rectangle& expectedBounds)
{
    CAPTURE(std::string(expectedBounds.panel));
    CAPTURE(std::string(expectedBounds.occurrence));
    CHECK(expectedBounds.evidence == "Bounds");
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto live = canvasBounds(shell, component);
    CHECK(std::abs(live.getX() - static_cast<float>(expectedBounds.x)) <= 2.0f);
    CHECK(std::abs(live.getY() - static_cast<float>(expectedBounds.y)) <= 2.0f);
    CHECK(std::abs(live.getRight() - static_cast<float>(expectedBounds.x + expectedBounds.width)) <= 2.0f);
    CHECK(std::abs(live.getBottom() - static_cast<float>(expectedBounds.y + expectedBounds.height)) <= 2.0f);
}

ui::Knob& sendKnob(ui::SendCell& cell)
{
    auto* knob = cell.knob();
    REQUIRE(knob != nullptr);
    return *knob;
}

void dispatchPostedMessages();

// The nearest help above a component, in the same order as the shell finds it.
std::optional<ui::HelpModel> nearestHelp(juce::Component& component)
{
    for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item))
            if (auto model = target->helpModel())
                return model;
    return std::nullopt;
}

// A control resolves to the catalog entry of its schema ID, not to the page topic.
void checkCatalogHelp(const ui::HelpModel& help, const juce::String& id)
{
    CAPTURE(text(id));
    CHECK(help.id == id);
    const auto* topic = ui::findHelp(id.toStdString());
    REQUIRE(topic != nullptr);
    CHECK(help.title == juce::String::fromUTF8(topic->title.data(), static_cast<int>(topic->title.size())));
    CHECK(help.summary.isNotEmpty());
    CHECK(help.detail.isNotEmpty());
}

const ui::HelpNotice* findNotice(const ui::HelpModel& help, const juce::String& reason)
{
    for (const auto& notice : help.notices)
        if (notice.reason.contains(reason))
            return &notice;
    return nullptr;
}

void collect(juce::Component& component, std::vector<juce::Component*>& components)
{
    components.push_back(&component);
    for (auto* child : component.getChildren())
        collect(*child, components);
}

// The knob takes the pointer and the keyboard focus on its inner slider.
juce::Component& focusTarget(ui::Knob& knob)
{
    for (auto* child : knob.getChildren())
        if (dynamic_cast<juce::Slider*>(child) != nullptr)
            return *child;
    return knob;
}

bool showing(const juce::Component& component, const juce::Component& root)
{
    for (auto* item = &component; item != nullptr && item != &root; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}
} // namespace

TEST_CASE("The ROUTING rows, center, and output row match the layout contract at both canvas scales")
{
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        RoutingCanvas canvas(scale);
        auto& routing = canvas.routing;
        // Mock 02: two Wavetable sources, a Granular source, two Sampler sources, and a Noise source.
        CHECK(routing.source(5).kind() == ui::SourceKind::Noise);
        CHECK(routing.source(3).kind() == ui::SourceKind::Sampler);
        for (int index = 0; index < 6; ++index)
        {
            CAPTURE(index);
            auto& row = routing.source(index);
            CHECK(row.style() == ui::SourceCard::Style::Routing);
            const auto side = index < 3 ? "Left" : "Right";
            const auto occurrence = std::to_string(index + 1);
            const auto state = row.kind() == ui::SourceKind::Noise ? "Noise" : "Pitched";
            checkRegion(row.header(), expected("Source/Header", side, occurrence, state));
            checkRegion(row.sends(), expected("Source/Sends", side, occurrence));
            CHECK_FALSE(row.sound().isVisible());
        }

        checkRegion(routing.configuration(), expected("Filter configuration", "Center", noSide));
        checkRegion(routing.ringMod(), expected("Ring mod", "Center", noSide));
        checkRegion(routing.output(0), expected("Filter 1 output", "Left", noSide));
        checkRegion(routing.output(1), expected("Outputs (VCAs)", "Center", noSide));
        checkRegion(routing.output(2), expected("Filter 2 output", "Right", noSide));
    }
}

TEST_CASE("The ROUTING panels and send cells match the measured bounds at both canvas scales")
{
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        RoutingCanvas canvas(scale);
        auto& routing = canvas.routing;
        auto& shell = canvas.shell;

        checkBounds(shell, routing, measured("Top panel", "1"));
        checkBounds(shell, routing.sourceStack(0), measured("Left stack, right stack", "1"));
        checkBounds(shell, routing.sourceStack(1), measured("Left stack, right stack", "2"));
        for (int index = 0; index < 6; ++index)
            checkBounds(shell, routing.source(index), measured("Source rows", std::to_string(index + 1)));

        auto& source = routing.source(0);
        checkBounds(shell, source.sends(), measured("Send group of Source 1", "1"));
        const auto cells = "Source 1 send cells Filter 1, FX 1, FX 2, Dry";
        checkBounds(shell, source.sendCell(0), measured(cells, "1"));
        checkBounds(shell, source.sendCell(2), measured(cells, "2"));
        checkBounds(shell, source.sendCell(3), measured(cells, "3"));
        checkBounds(shell, source.sendCell(4), measured(cells, "4"));

        checkBounds(shell, routing.center(), measured("Center", "1"));
        const auto tiles = "Filter configuration area and tiles";
        checkBounds(shell, routing.configuration(), measured(tiles, "1"));
        for (int index = 0; index < 4; ++index)
            checkBounds(shell, routing.tile(index), measured(tiles, std::to_string(index + 2)));
        const auto ring = "Ring Mod sends and their five cells";
        checkBounds(shell, routing.ringMod(), measured(ring, "1"));
        for (int index = 0; index < 5; ++index)
            checkBounds(shell, routing.ringModCell(index), measured(ring, std::to_string(index + 2)));

        const auto filter = "Filter 1 output and its three cells";
        checkBounds(shell, routing.output(0), measured(filter, "1"));
        const auto outputs = "OUTPUTS (VCAS) and its three cells";
        checkBounds(shell, routing.output(1), measured(outputs, "1"));
        for (int index = 0; index < 3; ++index)
        {
            checkBounds(shell, routing.outputCell(0, index), measured(filter, std::to_string(index + 2)));
            checkBounds(shell, routing.outputCell(1, index), measured(outputs, std::to_string(index + 2)));
        }
        checkBounds(shell, routing.output(2), measured("Filter 2 output", "1"));

        // The three bottom groups fill the measured bottom row from edge to edge.
        const auto& row = measured("Bottom row", "1");
        CHECK(std::abs(canvasBounds(shell, routing.output(0)).getX() - static_cast<float>(row.x)) <= 2.0f);
        CHECK(std::abs(canvasBounds(shell, routing.output(2)).getRight() - static_cast<float>(row.x + row.width)) <= 2.0f);
    }
}

TEST_CASE("Each ROUTING send is bound to its own field in reference order and shows its gain in dB")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    for (int index = 0; index < 6; ++index)
    {
        CAPTURE(index);
        const auto fields = ui::sourceSendFields(index + 1);
        for (int send = 0; send < ui::SourceCard::sendCount; ++send)
            CHECK(sendKnob(routing.source(index).sendCell(send)).model().id == fields[send]);
    }
    // SourceCard::control finds the send controls of a ROUTING row.
    CHECK(routing.source(0).control("Source 1 to Filter 1 Mixer Gain") != nullptr);
    CHECK(routing.source(0).control("Source 1 to Dry Mixer Gain") != nullptr);

    const std::vector<std::string> ring { "Ring Mod to Filter 1 Mixer Gain", "Ring Mod to Filter 2 Mixer Gain",
                                          "Ring Mod to FX 1 Mixer Gain", "Ring Mod to FX 2 Mixer Gain",
                                          "Ring Mod to Dry Mixer Gain" };
    for (int index = 0; index < 5; ++index)
        CHECK(text(sendKnob(routing.ringModCell(index)).model().id) == ring[static_cast<std::size_t>(index)]);

    // "Input N" is the output of Filter N. OUTPUTS (VCAS) sets the summed signal before the effects or dry output.
    const std::vector<std::vector<std::string>> outputs {
        { "Input 1 to FX 1 Mixer Gain", "Input 1 to FX 2 Mixer Gain", "Input 1 to Dry Mixer Gain" },
        { "Output to FX 1 Mixer Gain", "Output to FX 2 Mixer Gain", "Output to Dry Mixer Gain" },
        { "Input 2 to FX 1 Mixer Gain", "Input 2 to FX 2 Mixer Gain", "Input 2 to Dry Mixer Gain" } };
    for (int group = 0; group < 3; ++group)
        for (int index = 0; index < 3; ++index)
            CHECK(text(sendKnob(routing.outputCell(group, index)).model().id)
                  == outputs[static_cast<std::size_t>(group)][static_cast<std::size_t>(index)]);
    REQUIRE(routing.control("Filter 1 Enabled") != nullptr);
    REQUIRE(routing.control("Filter 2 Enabled") != nullptr);
    // Equator2 shows no control for the stored Ring Mod Enabled field.
    CHECK(routing.control("Ring Mod Enabled") == nullptr);
    CHECK(ui::findControl("Ring Mod Enabled")->placement == ui::ControlPlacement::Hidden);

    // The gain scale of FIELD_VALUES.md: 1.0 is 0 dB, and 0.0 is silence.
    canvas.set("Source 1 to Filter 1 Mixer Gain", 1.0);
    canvas.set("Source 1 to Dry Mixer Gain", 0.0);
    auto& source = routing.source(0);
    CHECK(sendKnob(source.sendCell(0)).model().valueText == "0.0 dB");
    CHECK(sendKnob(source.sendCell(4)).model().valueText == "-INF dB");

    // An arrow key commits a new gain for that send alone.
    REQUIRE(sendKnob(source.sendCell(2)).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(canvas.edits.size() == 1);
    CHECK(canvas.edits[0].id == "Source 1 to FX 1 Mixer Gain");
    CHECK(canvas.edits[0].gesture == ui::ControlGesture::Commit);
    CHECK(canvas.edits[0].value > 0.0);
    CHECK(sendKnob(source.sendCell(2)).model().value == doctest::Approx(canvas.edits[0].value));
    CHECK(sendKnob(source.sendCell(2)).model().valueText.endsWith(" dB"));
}

TEST_CASE("A filter configuration tile commits its selected topology")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    CHECK(routing.tile(0).name() == "SERIAL");
    CHECK(routing.tile(1).name() == "PARALLEL");
    CHECK(routing.tile(2).name() == "SUMMED");
    CHECK(routing.tile(3).name() == "MIXED");

    canvas.set("Filter Routing Type", 0.0);
    CHECK(routing.tile(0).selected());
    CHECK(routing.tile(0).getToggleState());
    CHECK_FALSE(routing.tile(1).selected());

    canvas.set("Filter Routing Type", 2.0);
    CHECK(routing.tile(2).selected());
    CHECK_FALSE(routing.tile(0).selected());

    for (int index = 0; index < 4; ++index)
    {
        CAPTURE(index);
        auto& tile = routing.tile(index);
        CHECK(tile.getWantsKeyboardFocus());
        CHECK(tile.model().enabled);
        CHECK_FALSE(tile.model().readOnly);
        CHECK_FALSE(tile.model().invalid);
        CHECK_FALSE(tile.model().busy);
        tile.triggerClick();
        dispatchPostedMessages();
        REQUIRE(canvas.edits.size() == static_cast<std::size_t>(index + 1));
        CHECK(canvas.edits.back().id == "Filter Routing Type");
        CHECK(canvas.edits.back().gesture == ui::ControlGesture::Commit);
        CHECK(canvas.edits.back().value == doctest::Approx(index));
        CHECK(tile.selected());
    }

    CHECK(static_cast<juce::Component&>(routing.tile(2))
              .keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    dispatchPostedMessages();
    REQUIRE(canvas.edits.size() == 5);
    CHECK(canvas.edits.back().value == 2.0);
    CHECK(routing.tile(2).selected());
}

TEST_CASE("In Serial, the sends to Filter 2 show the disabled state and send no event")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    auto& source = routing.source(0);
    // A mid value lets an arrow key move each Filter 2 send, so a missing event shows the block.
    canvas.set("Source 1 to Filter 2 Mixer Gain", 0.5);
    canvas.set("Ring Mod to Filter 2 Mixer Gain", 0.5);
    // Filter 2 is on, so only Serial can dim its outputs.
    canvas.set("Filter 2 Enabled", 1.0);
    canvas.set("Filter Routing Type", 0.0);

    // The Equator2 manual: in Serial, Filter 1 feeds Filter 2, and all sends to Filter 2 are disabled.
    const auto check = [&](bool serial)
    {
        CHECK(sendKnob(source.sendCell(1)).model().enabled != serial);
        CHECK(sendKnob(routing.ringModCell(1)).model().enabled != serial);
        // Filter 2 gets no input in Serial, so its FILTER 2 outputs are dimmed too. FILTER 1 and VCAS stay live.
        for (int index = 0; index < 3; ++index)
        {
            CAPTURE(index);
            CHECK(sendKnob(routing.outputCell(2, index)).model().enabled != serial);
            CHECK(sendKnob(routing.outputCell(0, index)).model().enabled);
            CHECK(sendKnob(routing.outputCell(1, index)).model().enabled);
        }
        for (const auto send : { 0, 2, 3, 4 })
        {
            CAPTURE(send);
            CHECK(sendKnob(source.sendCell(send)).model().enabled);
            CHECK(sendKnob(routing.ringModCell(send)).model().enabled);
        }
    };
    check(true);
    sendKnob(source.sendCell(1)).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    sendKnob(routing.ringModCell(1)).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    sendKnob(routing.outputCell(2, 0)).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(canvas.edits.empty());

    // A new model at another value keeps the state, because the page reads it from the model.
    canvas.set("Source 1 to Dry Mixer Gain", 0.5);
    check(true);

    for (const auto configuration : { 1.0, 2.0, 3.0 })
    {
        CAPTURE(configuration);
        canvas.set("Filter Routing Type", configuration);
        check(false);
    }
    REQUIRE(sendKnob(source.sendCell(1)).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(sendKnob(routing.ringModCell(1)).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(canvas.edits.size() == 2);
    CHECK(canvas.edits[0].id == "Source 1 to Filter 2 Mixer Gain");
    CHECK(canvas.edits[1].id == "Ring Mod to Filter 2 Mixer Gain");
}

TEST_CASE("Filter sends draw a bright arc, and FX and dry sends draw a grey arc")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    const auto bright = [](ui::SendCell& cell)
    {
        return static_cast<bool>(cell.getProperties()[ui::property::brightArc]);
    };
    for (int send = 0; send < 5; ++send)
    {
        CAPTURE(send);
        const auto filter = send < 2;
        const auto role = filter ? ui::SendCell::Role::FilterSend : ui::SendCell::Role::OutputSend;
        for (int source = 0; source < 6; ++source)
        {
            CHECK(routing.source(source).sendCell(send).role() == role);
            CHECK(bright(routing.source(source).sendCell(send)) == filter);
        }
        CHECK(routing.ringModCell(send).role() == role);
        CHECK(bright(routing.ringModCell(send)) == filter);
    }
    for (int group = 0; group < 3; ++group)
        for (int index = 0; index < 3; ++index)
        {
            CHECK(routing.outputCell(group, index).role() == ui::SendCell::Role::OutputSend);
            CHECK_FALSE(bright(routing.outputCell(group, index)));
        }

    // At the same gain, the dial of a filter send has more bright pixels than the dial of an FX send.
    canvas.set("Source 1 to Filter 1 Mixer Gain", 1.0);
    canvas.set("Source 1 to FX 1 Mixer Gain", 1.0);
    const auto brightPixels = [](ui::SendCell& cell)
    {
        const auto& knob = sendKnob(cell);
        const auto diameter = static_cast<int>(ui::tokens::size::compactKnobDiameter);
        const auto dial = juce::Rectangle<int>(diameter, diameter)
                              .withCentre({ knob.getBounds().getCentreX(), knob.getY() + diameter / 2 });
        const auto image = cell.createComponentSnapshot(dial, true, 1.0f);
        const auto ink = ui::colour(ui::tokens::colour::primaryInk);
        auto count = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto pixel = image.getPixelAt(x, y);
                count += std::abs(pixel.getRed() - ink.getRed()) < 12 && std::abs(pixel.getGreen() - ink.getGreen()) < 12
                         && std::abs(pixel.getBlue() - ink.getBlue()) < 12;
            }
        return count;
    };
    auto& source = routing.source(0);
    CHECK(brightPixels(source.sendCell(0)) > brightPixels(source.sendCell(2)) + 20);
}

TEST_CASE("Sends of a powered-off source or filter show the off state, and a modulated send shows its ring")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    // Parallel keeps the Filter 2 sends live, so this test sees only the power states.
    canvas.set("Filter Routing Type", 1.0);

    // Source 1 plays. Source 2 is off, so its sends show the disabled state and send no event.
    for (int send = 0; send < ui::SourceCard::sendCount; ++send)
    {
        CHECK(sendKnob(routing.source(0).sendCell(send)).model().enabled);
        CHECK_FALSE(sendKnob(routing.source(1).sendCell(send)).model().enabled);
    }
    sendKnob(routing.source(1).sendCell(0)).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(canvas.edits.empty());

    // The power switch stays live. Its commit turns the sends on.
    auto* power = dynamic_cast<ui::Toggle*>(routing.source(1).control("Source 2 Enabled"));
    REQUIRE(power != nullptr);
    CHECK(power->model().enabled);
    REQUIRE(power->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(canvas.edits.size() == 1);
    CHECK(canvas.edits[0].id == "Source 2 Enabled");
    CHECK(sendKnob(routing.source(1).sendCell(0)).model().enabled);

    // Filter 2 is off, so its outputs are off. Filter 1 and OUTPUTS (VCAS) stay on.
    for (int index = 0; index < 3; ++index)
    {
        CHECK(sendKnob(routing.outputCell(0, index)).model().enabled);
        CHECK(sendKnob(routing.outputCell(1, index)).model().enabled);
        CHECK_FALSE(sendKnob(routing.outputCell(2, index)).model().enabled);
    }
    auto* filterPower = dynamic_cast<ui::Toggle*>(routing.control("Filter 2 Enabled"));
    REQUIRE(filterPower != nullptr);
    CHECK(filterPower->model().enabled);
    canvas.set("Filter 2 Enabled", 1.0);
    CHECK(sendKnob(routing.outputCell(2, 0)).model().enabled);

    // The fixture connects a modulation source to the Filter 1 output to FX 1. Only that send shows the ring.
    CHECK(routing.outputCell(0, 0).modulated());
    CHECK_FALSE(routing.outputCell(0, 1).modulated());
    CHECK_FALSE(routing.outputCell(1, 0).modulated());
    for (int index = 0; index < 5; ++index)
        CHECK_FALSE(routing.ringModCell(index).modulated());

    // A connection to a source send marks that send in its row.
    auto model = routing.model();
    model.structure.modulation.destinations.add("Source 4 to Dry Mixer Gain");
    ui::ModulationConnectionModel connection;
    connection.id = "Source 4 Dry";
    connection.destination = model.structure.modulation.destinations.size() - 1;
    model.structure.modulation.connections.push_back(connection);
    routing.setModel(model);
    CHECK(routing.source(3).sendCell(4).modulated());
    CHECK_FALSE(routing.source(3).sendCell(3).modulated());
}

TEST_CASE("CP14: a ROUTING send edit keeps the selected SYNTH source and the lower workspace")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    ui::LowerWorkspace workspace;
    ui::AppShell shell;
    ui::EditorPanelState panel;
    std::vector<ui::ControlEvent> edits;
    gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
    gallery::editor::applyRoutingFixture(routing);

    // Like the app registrations: one set of values, one shared selection, and SYNTH owns the content choice.
    auto values = synth.model().values;
    const auto commit = [&](const ui::ControlEvent& event)
    {
        edits.push_back(event);
        if (event.gesture != ui::ControlGesture::Commit)
            return;
        values[event.id] = event.value;
        auto synthModel = synth.model();
        synthModel.values = values;
        synth.setModel(std::move(synthModel));
        auto routingModel = routing.model();
        routingModel.values = values;
        routing.setModel(std::move(routingModel));
    };
    const auto select = [&](const ui::EditorPanelAction& action)
    {
        const auto result = ui::applyPanelAction(panel, action);
        synth.setSelectedSource(panel.source);
        routing.setSelectedSource(panel.source);
        if (const auto* edit = std::get_if<ui::SynthPageAction>(&result.request))
            if (const auto* event = std::get_if<ui::ControlEvent>(edit))
                commit(*event);
    };
    synth.setActionCallback([&](const ui::SynthPageAction& action)
    {
        if (const auto* event = std::get_if<ui::ControlEvent>(&action))
            commit(*event);
    });
    synth.setPanelCallback(select);
    routing.setControlCallback(commit);
    routing.setContentLookup([&synth](int source) { return synth.contentIndex(source); });
    routing.setContentCallback([&synth](const ui::ContentEvent& event) { synth.chooseContent(event.source, event.content); });
    commit({ "Filter 1 Enabled", ui::ControlGesture::Commit, 1.0 });
    edits.clear();

    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1461, 972);
    shell.setPage(&synth, "SYNTH", &workspace);

    // Select Source 2 on SYNTH. It is off, so the click also turns it on.
    synth.source(1).badge().onClick();
    REQUIRE(panel.source == 1);
    REQUIRE(synth.expanded(1).isVisible());
    REQUIRE(edits.size() == 1);
    CHECK(edits[0].id == "Source 2 Enabled");

    // ROUTING replaces the top panel. The lower workspace stays, and the Source 2 badge shows the selection.
    select(ui::SelectPage { ui::EditorTab::Routing });
    shell.setPage(&routing, "ROUTING", &workspace);
    CHECK(workspace.getParentComponent() == &shell.canvas());
    CHECK(routing.selectedSource() == 1);
    CHECK(routing.source(1).badge().isOn());
    CHECK_FALSE(routing.source(0).badge().isOn());
    CHECK(routing.source(1).badge().role() == ui::GlyphButton::Role::ReadOnlyBadge);

    // Edit the Source 2 send to FX 1.
    auto* send = routing.source(1).sendCell(2).knob();
    REQUIRE(send != nullptr);
    REQUIRE(send->model().enabled);
    REQUIRE(send->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(edits.size() == 2);
    CHECK(edits[1].id == "Source 2 to FX 1 Mixer Gain");
    const auto sent = edits[1].value;
    CHECK(send->model().value == doctest::Approx(sent));

    // A ROUTING content choice goes to SYNTH, and both pages show it.
    const auto before = synth.contentIndex(0);
    REQUIRE(before >= 0);
    CHECK(routing.source(0).content().model().value == doctest::Approx(before));
    REQUIRE(routing.source(0).content().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(synth.contentIndex(0) == before + 1);
    CHECK(routing.source(0).content().model().value == doctest::Approx(before + 1));
    CHECK(edits.size() == 2);

    // Return to SYNTH: Source 2 is still selected, the analyzer stays closed, and the send keeps its value.
    select(ui::SelectPage { ui::EditorTab::Synth });
    shell.setPage(&synth, "SYNTH", &workspace);
    CHECK(panel.source == 1);
    CHECK(synth.selectedSource() == 1);
    CHECK(synth.expanded(1).isVisible());
    CHECK_FALSE(synth.analyzer().isVisible());
    CHECK(synth.source(1).model().selected);
    CHECK(static_cast<double>(synth.model().values.at("Source 2 to FX 1 Mixer Gain")) == doctest::Approx(sent));
    CHECK(synth.source(0).content().model().value == doctest::Approx(before + 1));
    CHECK(workspace.getParentComponent() == &shell.canvas());
    CHECK(edits.size() == 2);
}

TEST_CASE("A read-only Sampler or Granular row on SYNTH and ROUTING says that its sample set is missing")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
    gallery::editor::applyRoutingFixture(routing);

    const auto missing = [](ui::SourceCard& row)
    {
        const auto& help = row.content().model().help;
        return help.has_value()
            && std::any_of(help->notices.begin(), help->notices.end(), [](const ui::HelpNotice& notice)
                           {
                               return notice.kind == ui::HelpNoticeKind::DisabledDependency
                                   && notice.reason.contains("Lost Strings is not on this computer");
                           });
    };
    // Source 3 stores an instrument with no sample set. The pages have no structural edits, so they list no instruments.
    const auto lose = [](ui::SynthStructure& structure)
    {
        REQUIRE_FALSE(structure.structuralEdits);
        structure.instrumentSlots = { { "Lost Strings", false } };
        structure.sourceInstrument = { -1, -1, 0, -1, -1, -1 };
        structure.sourceContent.resize(6);
        structure.sourceContent[2] = "Lost Strings";
    };

    auto& synthRow = synth.source(2);
    auto& routingRow = routing.source(2);
    REQUIRE(synthRow.kind() == ui::SourceKind::Granular);
    REQUIRE(routingRow.kind() == ui::SourceKind::Granular);
    CHECK_FALSE(missing(synthRow));
    CHECK_FALSE(missing(routingRow));

    auto synthModel = synth.model();
    lose(synthModel.structure);
    synth.setModel(std::move(synthModel));
    auto routingModel = routing.model();
    lose(routingModel.structure);
    routing.setModel(std::move(routingModel));
    for (auto* row : { &synthRow, &routingRow })
    {
        CHECK(row->content().model().readOnly);
        CHECK(row->content().shownText() == "Lost Strings");
        CHECK(missing(*row));
    }
}

TEST_CASE("C-routing: each visible ROUTING control resolves to its catalog entry with a summary and a detail")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    std::vector<juce::Component*> components;
    collect(routing, components);

    std::set<std::string> resolved;
    for (auto* component : components)
    {
        if (!showing(*component, routing))
            continue;
        juce::String id;
        if (const auto* tile = dynamic_cast<const ui::ConfigurationTile*>(component))
            id = tile->model().id;
        else if (const auto* model = ui::controlModel(*component))
            id = model->id;
        else
            continue;
        CAPTURE(text(id));
        // The content selector of a source header has no schema field. SourceCard gives its help with C-synth.
        if (ui::findHelp(id.toStdString()) == nullptr && id.endsWith(" Content"))
            continue;
        const auto help = nearestHelp(*component);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, id);
        // The inner focus target gives the same topic, so the pointer and the keyboard give the same help.
        for (auto* child : component->getChildren())
            if (const auto inner = nearestHelp(*child))
                CHECK(inner->id == help->id);
        resolved.insert(text(id));
    }

    std::vector<std::string> expectedIds { "Filter Routing Type", "Filter 1 Enabled", "Filter 2 Enabled" };
    for (int source = 1; source <= 6; ++source)
    {
        for (const auto& send : ui::sourceSendFields(source))
            expectedIds.push_back(text(send));
        expectedIds.push_back("Source " + std::to_string(source) + " Enabled");
        expectedIds.push_back("Source " + std::to_string(source) + " Type");
    }
    for (const auto* destination : { "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" })
        expectedIds.push_back(std::string("Ring Mod to ") + destination + " Mixer Gain");
    for (const auto* input : { "Input 1", "Output", "Input 2" })
        for (const auto* destination : { "FX 1", "FX 2", "Dry" })
            expectedIds.push_back(std::string(input) + " to " + destination + " Mixer Gain");
    for (const auto& id : expectedIds)
    {
        CAPTURE(id);
        CHECK(resolved.count(id) == 1);
    }

    // Each tile gives the same field topic, the stored choice, and its own diagram name.
    canvas.set("Filter Routing Type", 1.0);
    for (int index = 0; index < 4; ++index)
    {
        auto& tile = routing.tile(index);
        CAPTURE(text(tile.name()));
        const auto help = tile.helpModel();
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, "Filter Routing Type");
        REQUIRE(help->value.has_value());
        CHECK(*help->value == "Parallel");
        CHECK(help->detail.contains("This tile shows the " + tile.name() + " configuration."));
        CHECK(help->detail.contains(index == 1 ? "It is the stored configuration." : "The stored configuration is Parallel."));
        CHECK(std::holds_alternative<ui::HelpChoices>(help->domain));
    }
}

TEST_CASE("C-routing: a ROUTING control that is off gives the reason and the next action")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    // Mock 02: Source 1 plays, Sources 2 to 6 are off, Filter 1 is on, and Filter 2 is off.
    canvas.set("Filter Routing Type", 0.0);

    const auto check = [](ui::Knob& knob, const juce::String& reason, const juce::String& nextAction)
    {
        CAPTURE(text(knob.model().id));
        CHECK_FALSE(knob.model().enabled);
        const auto help = knob.helpModel();
        REQUIRE(help.has_value());
        const auto* notice = findNotice(*help, reason);
        REQUIRE(notice != nullptr);
        CHECK(notice->kind == ui::HelpNoticeKind::DisabledDependency);
        CHECK(notice->nextAction == nextAction);
        // The accessible description gives the same reason on the focus target.
        auto description = knob.getDescription();
        for (auto* child : knob.getChildren())
            description << "\n" << child->getDescription();
        CHECK(description.contains(reason));
        CHECK(description.contains(nextAction));
    };

    const juce::String serial { "In the Serial configuration, Filter 1 feeds Filter 2, so the sends to Filter 2 are off." };
    const juce::String serialAction { "Use the send to Filter 1. Filter 1 then feeds Filter 2." };
    check(sendKnob(routing.source(0).sendCell(1)), serial, serialAction);
    check(sendKnob(routing.ringModCell(1)), serial, serialAction);
    check(sendKnob(routing.source(1).sendCell(0)), "Source 2 is off, so its sends pass no signal.",
          "Turn on the Power switch in the Source 2 row.");
    // A send can have two reasons. Each one shows.
    check(sendKnob(routing.source(1).sendCell(1)), serial, serialAction);
    check(sendKnob(routing.source(1).sendCell(1)), "Source 2 is off", "Turn on the Power switch in the Source 2 row.");
    for (int index = 0; index < 3; ++index)
        check(sendKnob(routing.outputCell(2, index)), "Filter 2 is off, so its outputs pass no signal.", "Turn on Filter 2 power.");

    // A live control has no page reason.
    for (auto* knob : { &sendKnob(routing.source(0).sendCell(0)), &sendKnob(routing.ringModCell(0)),
                        &sendKnob(routing.outputCell(0, 0)), &sendKnob(routing.outputCell(1, 0)) })
    {
        CAPTURE(text(knob->model().id));
        CHECK(knob->model().enabled);
        REQUIRE(knob->helpModel().has_value());
        CHECK(knob->helpModel()->notices.empty());
    }

    // When the state changes, the help keeps its ID and the reason goes away.
    canvas.set("Filter Routing Type", 1.0);
    canvas.set("Source 2 Enabled", 1.0);
    canvas.set("Filter 2 Enabled", 1.0);
    for (auto* knob : { &sendKnob(routing.source(0).sendCell(1)), &sendKnob(routing.ringModCell(1)),
                        &sendKnob(routing.source(1).sendCell(0)), &sendKnob(routing.outputCell(2, 0)) })
    {
        CAPTURE(text(knob->model().id));
        CHECK(knob->model().enabled);
        const auto help = knob->helpModel();
        REQUIRE(help.has_value());
        CHECK(help->id == knob->model().id);
        CHECK(help->notices.empty());
    }

    const auto help = routing.tile(0).helpModel();
    REQUIRE(help.has_value());
    CHECK(help->notices.empty());
    CHECK(routing.tile(0).getDescription().contains(help->summary));
    CHECK(canvas.edits.empty());
}

TEST_CASE("C-routing: the shell shows ROUTING control help and F1 pins the ROUTING page topic")
{
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        RoutingCanvas canvas(scale);
        auto& shell = canvas.shell;
        auto& routing = canvas.routing;
        // Like the app registration: the ROUTING page gives the page.routing topic.
        shell.setPageHelp([](const juce::String& pageName, const juce::Component* modal) -> std::optional<ui::HelpModel> {
            if (modal == nullptr && pageName == "ROUTING")
                if (const auto* topic = ui::findHelp("page.routing"))
                    return ui::helpModel(*topic);
            return std::nullopt;
        });

        shell.setPointerTarget(&routing.tile(2));
        REQUIRE(shell.helpTopic().has_value());
        checkCatalogHelp(*shell.helpTopic(), "Filter Routing Type");
        CHECK(shell.helpView().isVisible());
        REQUIRE(shell.showPendingTooltip());
        CHECK(shell.tooltip().text() == ui::tooltipText(*shell.helpTopic()));

        auto& knob = sendKnob(routing.outputCell(2, 1));
        shell.setPointerTarget(&focusTarget(knob));
        REQUIRE(shell.helpTopic().has_value());
        checkCatalogHelp(*shell.helpTopic(), "Input 2 to FX 2 Mixer Gain");
        CHECK(findNotice(*shell.helpTopic(), "Filter 2 is off") != nullptr);

        // F1 with no target pins the page topic. It does not stand in for a control topic.
        shell.setPointerTarget(nullptr);
        CHECK_FALSE(shell.helpView().isVisible());
        shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "page.routing");
        CHECK(shell.helpTopic()->summary.isNotEmpty());
        CHECK(shell.helpTopic()->detail.isNotEmpty());
        CHECK(shell.helpView().isVisible());
        CHECK(shell.helpView().getBounds() == ui::canvasRectangle(ui::tokens::canvas::info));
        shell.helpView().keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
        CHECK(canvas.edits.empty());
    }
}

TEST_CASE("C-routing: reading the help and the accessible description of ROUTING sends no action")
{
    RoutingCanvas canvas;
    auto& routing = canvas.routing;
    auto contents = 0;
    routing.setContentCallback([&contents](const ui::ContentEvent&) { ++contents; });

    std::vector<juce::Component*> components;
    collect(routing, components);
    auto helps = 0;
    auto handlers = 0;
    for (auto* component : components)
    {
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component))
            if (const auto help = target->helpModel())
            {
                (void) ui::tooltipText(*help);
                (void) ui::helpText(*help);
                ++helps;
            }
        const auto handler = component->createAccessibilityHandler();
        if (handler == nullptr)
            continue;
        ++handlers;
        (void) handler->getTitle();
        (void) handler->getDescription();
        (void) handler->getHelp();
        if (auto* value = handler->getValueInterface())
            (void) value->getCurrentValueAsString();
    }
    CHECK(helps >= 50);
    CHECK(handlers > 0);
    CHECK(canvas.edits.empty());
    CHECK(contents == 0);
}

namespace
{
// JUCE sends focus callbacks as posted messages. The test runs no message loop, so it dispatches them here.
void dispatchPostedMessages()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

// Locks each catalog field that the page shows, as a factory original does. The owner notice gives the reason.
ui::RoutingPageModel lockedModel(ui::RoutingPageModel model)
{
    for (const auto& spec : ui::controlCatalog())
    {
        auto field = ui::fieldValue(model.values, spec);
        field.presetLocked = true;
        field.notices.push_back({ ui::HelpNoticeKind::PlayOnly, "The preset is play-only.", "Save a copy to edit it." });
        model.values[juce::String(std::string(spec.schemaId))] = std::move(field);
    }
    return model;
}
} // namespace

TEST_CASE("C-routing: a locked preset or a page with no edits keeps tile help and gives no page reason")
{
    for (const auto locked : { false, true })
    {
        CAPTURE(locked);
        RoutingCanvas canvas;
        auto& shell = canvas.shell;
        auto& routing = canvas.routing;
        // Mock 02 in Serial: without a lock, these controls get page reasons.
        canvas.set("Filter Routing Type", 0.0);
        auto model = routing.model();
        if (locked)
            model = lockedModel(std::move(model));
        else
            model.enabled = false;
        routing.setModel(std::move(model));

        for (int index = 0; index < 4; ++index)
        {
            CAPTURE(index);
            auto& tile = routing.tile(index);
            CHECK(tile.isEnabled());
            CHECK(tile.getWantsKeyboardFocus());
            CHECK_FALSE(tile.model().enabled);
            tile.triggerClick();
            dispatchPostedMessages();
            shell.setPointerTarget(&tile);
            REQUIRE(shell.helpTopic().has_value());
            checkCatalogHelp(*shell.helpTopic(), "Filter Routing Type");
        }
        CHECK(canvas.edits.empty());

        // Without edits, the Serial, source-off, and filter-off next actions cannot help.
        for (auto* knob : { &sendKnob(routing.source(0).sendCell(1)), &sendKnob(routing.ringModCell(1)),
                            &sendKnob(routing.source(1).sendCell(0)), &sendKnob(routing.outputCell(2, 0)) })
        {
            CAPTURE(text(knob->model().id));
            CHECK_FALSE(knob->model().enabled);
            const auto help = knob->helpModel();
            REQUIRE(help.has_value());
            CHECK(help->id == knob->model().id);
            for (const auto& notice : help->notices)
                CHECK(notice.kind != ui::HelpNoticeKind::DisabledDependency);
            CHECK((findNotice(*help, "The preset is play-only.") != nullptr) == locked);
        }

        // A real pointer move and a real keyboard focus reach the tile.
        if (!solstice::test::desktopTestsEnabled())
            continue;
        shell.setPointerTarget(nullptr);
        auto& tile = routing.tile(3);
        {
            solstice::test::PointerHost host(shell);
            REQUIRE(host.send(tile, tile.getLocalBounds().getCentre().toFloat(), false));
            REQUIRE(shell.helpTopic().has_value());
            checkCatalogHelp(*shell.helpTopic(), "Filter Routing Type");
            shell.setPointerTarget(nullptr);
        }

        // The screen reader focus needs a native window.
        solstice::test::DesktopTestWindow window(shell);
        dispatchPostedMessages();
        auto* handler = tile.getAccessibilityHandler();
        REQUIRE(handler != nullptr);
        handler->grabFocus();
        dispatchPostedMessages();
        CHECK(tile.hasKeyboardFocus(false));
        REQUIRE(shell.helpTopic().has_value());
        checkCatalogHelp(*shell.helpTopic(), "Filter Routing Type");
        CHECK(shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "Filter Routing Type");
        CHECK(canvas.edits.empty());
    }
}