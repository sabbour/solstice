#include <doctest/doctest.h>

#include "panels/ControlFactory.h"
#include "panels/EffectChain.h"
#include "panels/GlobalSettings.h"
#include "panels/RoutingMatrix.h"

#include <map>
#include <set>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

// Each value primitive in the tree, by component ID. A primitive is a component with a ControlModel.
void collectControls(juce::Component& component, std::map<juce::String, std::vector<juce::Component*>>& found)
{
    if (controlModel(component) != nullptr)
        found[component.getComponentID()].push_back(&component);

    for (auto* child : component.getChildren())
        collectControls(*child, found);
}

std::set<juce::String> visibleIds(const std::vector<std::string_view>& sections)
{
    std::set<juce::String> ids;
    for (const auto section : sections)
        for (const auto* spec : controlsInSection(section))
            if (spec->placement != ControlPlacement::Hidden)
                ids.insert(text(spec->schemaId));
    return ids;
}

// The composite must make exactly one control for each visible spec of its sections, and nothing else.
void checkCoverage(juce::Component& composite, const std::vector<std::string_view>& sections)
{
    std::map<juce::String, std::vector<juce::Component*>> found;
    collectControls(composite, found);
    const auto expected = visibleIds(sections);

    REQUIRE_FALSE(expected.empty());
    CHECK(found.size() == expected.size());

    for (const auto& id : expected)
    {
        CAPTURE(id);
        REQUIRE(found.count(id) == 1);
        CHECK(found[id].size() == 1);
        CHECK(controlModel(*found[id].front())->id == id);
    }

    for (const auto& [id, controls] : found)
    {
        CAPTURE(id);
        const auto* spec = findControl(id.toStdString());
        REQUIRE(spec != nullptr);
        CHECK(spec->placement != ControlPlacement::Hidden);
        CHECK(std::find(sections.begin(), sections.end(), spec->section) != sections.end());
    }
}

// A control shows if it and each ancestor up to the composite are visible.
bool shows(const juce::Component* control, const juce::Component& composite)
{
    for (auto* component = control; component != nullptr && component != &composite;
         component = component->getParentComponent())
        if (!component->isVisible())
            return false;
    return control != nullptr;
}

RoutingIndex findCell(RoutingMatrix& matrix, const juce::String& source, const juce::String& destination)
{
    const auto& model = matrix.graph().model();
    return { model.sources.indexOf(source), model.destinations.indexOf(destination) };
}
} // namespace

TEST_CASE("Each composite makes one control for each visible spec of its sections")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    RoutingMatrix routing;
    checkCoverage(routing, { "Routing" });
    CHECK(routing.specs().size() == visibleIds({ "Routing" }).size());

    GlobalSettings global;
    checkCoverage(global, { "Global" });

    EffectChain effects;
    std::vector<std::string_view> effectSections;
    for (int number = 1; number <= 12; ++number)
        for (const auto& spec : controlCatalog())
            if (text(spec.section) == "Effect " + juce::String(number))
            {
                effectSections.push_back(spec.section);
                break;
            }
    REQUIRE(effectSections.size() == 12);
    CHECK(effects.slotCount() == 12);
    checkCoverage(effects, effectSections);
}

TEST_CASE("The composites put Advanced specs in the advanced area and keep it closed at the start")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    GlobalSettings global;
    global.setSize(976, global.heightForWidth(976));

    auto advancedCount = 0;
    for (const auto* spec : global.specs())
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);
        const auto advanced = spec->placement == ControlPlacement::Advanced;
        CHECK((global.groupOf(id) == "Advanced") == advanced);
        CHECK(shows(global.control(id), global) == !advanced);
        advancedCount += advanced ? 1 : 0;
    }
    REQUIRE(advancedCount > 0);

    std::vector<SchemaPanelAction> actions;
    global.setActionCallback([&actions](const SchemaPanelAction& action) { actions.push_back(action); });
    const auto closedHeight = global.heightForWidth(976);
    global.advanced().disclosure().onClick();

    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == SchemaPanelAction::Kind::ShowAdvanced);
    CHECK(actions[0].advancedOpen);
    CHECK(global.heightForWidth(976) > closedHeight);
    CHECK(shows(global.control("Flip Flop 1"), global));

    CHECK(global.groupOf("Voice Count") == "Voice");
    CHECK(global.groupOf("Fine Tune") == "Tuning");
    CHECK(global.groupOf("Effect Routing Type") == "Routing");
    CHECK(global.groupOf("Portamento Sync") == "Portamento");
}

TEST_CASE("A read-only composite control shows its raw token and sends no ControlEvent")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    GlobalSettings global;
    std::vector<SchemaPanelAction> actions;
    global.setActionCallback([&actions](const SchemaPanelAction& action) { actions.push_back(action); });

    // Voice Count has no confirmed facts, so the generated control is read-only.
    auto* voices = global.control("Voice Count");
    REQUIRE(voices != nullptr);
    CHECK(voices->getComponentID() == "Voice Count");
    REQUIRE(controlModel(*voices) != nullptr);
    CHECK(controlModel(*voices)->readOnly);
    CHECK(controlModel(*voices)->valueText == "16.0");
    voices->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(actions.empty());
}

TEST_CASE("Routing cells show the fixture gains and take no edit for a read-only gain field")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    RoutingMatrix matrix;
    std::vector<SchemaPanelAction> actions;
    matrix.setActionCallback([&actions](const SchemaPanelAction& action) { actions.push_back(action); });
    auto& graph = matrix.graph();
    const auto& model = graph.model();

    CHECK(model.sources == juce::StringArray { "Input 1", "Input 2", "Output", "Ring Mod" });
    CHECK(model.destinations.contains("Filter 1"));

    // Each cell with a route maps to the gain field named by its row and column.
    auto routes = 0;
    for (int source = 0; source < model.sources.size(); ++source)
        for (int destination = 0; destination < model.destinations.size(); ++destination)
        {
            const auto id = matrix.cellSchemaId({ source, destination });
            const auto cell = model.cell(source, destination);
            CHECK(cell.available == id.isNotEmpty());
            if (id.isEmpty())
                continue;

            ++routes;
            CHECK(id == model.sources[source] + " to " + model.destinations[destination] + " Mixer Gain");
            const auto* spec = findControl(id.toStdString());
            REQUIRE(spec != nullptr);
            CHECK(cell.active == (spec->fixtureValue > spec->minimum));
            // No Mixer Gain field has confirmed facts, so each route is read-only.
            CHECK(spec->editability == Editability::ReadOnly);
            CHECK(cell.readOnly);
        }
    CHECK(routes == 14);

    // A read-only route takes the edit keys and sends no event.
    const auto ringToFilter = findCell(matrix, "Ring Mod", "Filter 2");
    REQUIRE(model.cell(ringToFilter.source, ringToFilter.destination).active);
    graph.setSelectedCell(ringToFilter);
    CHECK(graph.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(graph.keyPressed(juce::KeyPress('+', {}, '+')));
    CHECK(graph.announcement().endsWith("read-only"));

    const auto inputToFx2 = findCell(matrix, "Input 1", "FX 2");
    graph.setSelectedCell(inputToFx2);
    CHECK(graph.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));

    // A cell without a route sends nothing.
    graph.setSelectedCell(findCell(matrix, "Input 1", "Filter 1"));
    CHECK(graph.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(actions.empty());

    // A gain field that the preset does not have shows no route.
    RoutingMatrixModel absent;
    FieldValue missing;
    missing.present = false;
    absent.values["Ring Mod to Filter 2 Mixer Gain"] = missing;
    matrix.setModel(absent);
    CHECK_FALSE(graph.model().cell(ringToFilter.source, ringToFilter.destination).available);

    // A new model value shows in the cell and in the knob.
    RoutingMatrixModel next;
    next.values["Input 1 to FX 2 Mixer Gain"] = 0.5;
    matrix.setModel(next);
    const auto cell = graph.model().cell(inputToFx2.source, inputToFx2.destination);
    CHECK(cell.active);
    CHECK(cell.amount == doctest::Approx(0.5));
    REQUIRE(matrix.control("Input 1 to FX 2 Mixer Gain") != nullptr);
    CHECK(controlModel(*matrix.control("Input 1 to FX 2 Mixer Gain"))->value == 0.5);
}

TEST_CASE("Slot selection switches the effect inspector and slots show their state")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EffectChain chain;
    chain.setSize(976, chain.heightForWidth(976));
    std::vector<SchemaPanelAction> actions;
    chain.setActionCallback([&actions](const SchemaPanelAction& action) { actions.push_back(action); });

    CHECK(chain.selectedSlot() == 0);
    CHECK(shows(chain.control("Effect 1 Type"), chain));
    CHECK(shows(chain.control("Effect 1 Enabled"), chain));
    CHECK_FALSE(shows(chain.control("Effect 3 Type"), chain));

    auto* third = chain.slotButton(2);
    REQUIRE(third != nullptr);
    third->onClick();
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == SchemaPanelAction::Kind::SelectSlot);
    CHECK(actions[0].slot == 2);
    CHECK(chain.selectedSlot() == 2);
    CHECK(shows(chain.control("Effect 3 Type"), chain));
    CHECK(shows(chain.control("Effect 3 Enabled"), chain));
    CHECK_FALSE(shows(chain.control("Effect 1 Type"), chain));

    // The arrow keys in the slot grid move the selection.
    CHECK(third->getParentComponent()->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(chain.selectedSlot() == 3);
    CHECK(actions.size() == 2);

    for (int slot = 0; slot < chain.slotCount(); ++slot)
    {
        CHECK(chain.slotState(slot) == EffectSlotState::Empty);
        CHECK_FALSE(chain.isSlotModified(slot));
    }

    EffectChainModel model;
    model.values = { { "Effect 1 Enabled", 1.0 }, { "Effect 2 Type", 4.0 } };
    chain.setModel(model);
    CHECK(chain.slotState(0) == EffectSlotState::On);
    CHECK(chain.slotState(1) == EffectSlotState::Bypassed);
    CHECK(chain.slotState(2) == EffectSlotState::Empty);
    CHECK(chain.isSlotModified(0));
    CHECK(chain.isSlotModified(1));
    CHECK_FALSE(chain.isSlotModified(2));
    CHECK(chain.slotButton(1)->getTitle() == "Effect 2, Type 4, Bypassed, modified");
}
