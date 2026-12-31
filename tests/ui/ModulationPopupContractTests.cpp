#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "GeneratedLayoutContract.h"
#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/SelectorMenu.h"
#include "components/TextLine.h"
#include "panels/ModulationPopup.h"
#include "schema/ControlCatalog.h"
#include "shell/AppShell.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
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

struct Entry
{
    std::string region;
    std::string side;
    std::string occurrence;
    std::string label;
    std::string type;
};

std::string text(const juce::String& value)
{
    return value.toStdString();
}

std::string typeOf(const juce::Component& component)
{
    const auto property = component.getProperties()["solstice.control"].toString();
    if (property.isNotEmpty())
        return text(property);
    if (dynamic_cast<const ui::IconButton*>(&component) != nullptr)
        return "Icon button";
    if (dynamic_cast<const ui::ActionButton*>(&component) != nullptr)
        return "Button";
    if (dynamic_cast<const ui::ComboBox*>(&component) != nullptr)
        return "Selector";
    if (dynamic_cast<const ui::HorizontalSlider*>(&component) != nullptr)
        return "Bipolar slider";
    return {};
}

std::string labelOf(const juce::Component& component)
{
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&component))
        return text(icon->model().label);
    if (auto* box = dynamic_cast<const ui::ComboBox*>(&component))
        return text(box->model().label);
    if (auto* slider = dynamic_cast<const ui::HorizontalSlider*>(&component))
        return text(slider->model().label);
    if (auto* button = dynamic_cast<const juce::Button*>(&component))
        return text(button->getButtonText());
    return text(component.getTitle());
}

// Reads the visible controls in tree order. Each region component names the region of the controls under it.
void collect(const juce::Component& component, Entry region, std::vector<Entry>& result)
{
    if (!component.isVisible())
        return;

    const auto& properties = component.getProperties();
    if (properties.contains("solstice.region"))
    {
        region.region = text(properties["solstice.region"].toString());
        region.side = text(properties["solstice.side"].toString());
        region.occurrence = text(properties["solstice.occurrence"].toString());
    }

    if (const auto type = typeOf(component); !type.empty())
    {
        result.push_back({ region.region, region.side, region.occurrence, labelOf(component), type });
        return;
    }

    for (const auto* child : component.getChildren())
        collect(*child, region, result);
}

const Rectangle& measured(std::string_view state, std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == state && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix
            && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(state) << " / " << std::string(panelPrefix));
    return *found;
}

juce::Rectangle<int> expected(std::string_view state, std::string_view panelPrefix, std::string_view occurrence)
{
    const auto& rectangle = measured(state, panelPrefix, occurrence);
    return { rectangle.x, rectangle.y, rectangle.width, rectangle.height };
}

// Checks an area of the pop-up, read through the canvas transform, against canvas px.
void checkArea(ui::AppShell& shell, const juce::Component& component, juce::Rectangle<int> local,
               juce::Rectangle<int> canvas)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = holder->getLocalArea(&component, local.toFloat());
    CAPTURE(text(canvas.toString()));
    CAPTURE(text(area.toString()));
    constexpr float tolerance { 2.0f };
    CHECK(std::abs(area.getX() - static_cast<float>(canvas.getX()) * scale) <= tolerance);
    CHECK(std::abs(area.getY() - static_cast<float>(canvas.getY()) * scale) <= tolerance);
    CHECK(std::abs(area.getRight() - static_cast<float>(canvas.getRight()) * scale) <= tolerance);
    CHECK(std::abs(area.getBottom() - static_cast<float>(canvas.getBottom()) * scale) <= tolerance);
}

void checkBounds(ui::AppShell& shell, const juce::Component& component, juce::Rectangle<int> canvas)
{
    checkArea(shell, component, component.getLocalBounds(), canvas);
}

ui::ModulationPopupModel oneConnection()
{
    ui::ModulationPopupModel model;
    model.target = "Source 1 Pan";
    model.rows.push_back({ "LFO 1", ui::ModulationSourceId { ui::ModulatorKind::Lfo, 0 }, 50.0 });
    return model;
}

// Shows the pop-up as the app does: a shell modal over an editor page on the fixed canvas.
struct Fixture
{
    explicit Fixture(double scale)
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH");
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        popup.setModel({ "Source 1 Pan" });
        shell.showModal(&popup, nullptr);
        REQUIRE(shell.modal() == &popup);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    ui::AppShell shell;
    juce::Component page;
    ui::ModulationPopup popup;
};
} // namespace

TEST_CASE("The modulation pop-up shows the card and rows at the measured bounds at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& popup = fixture.popup;
        CHECK(popup.titleText() == "Source 1 - Pan");

        const std::string_view empty { "Modulation pop-up" };
        const auto card = popup.cardBounds();
        checkArea(shell, popup, card, expected(empty, "Card, title row", "1"));
        checkArea(shell, popup, card.withHeight(28), expected(empty, "Card, title row", "2"));
        checkBounds(shell, popup.closeButton(), expected(empty, "Card, title row", "3"));
        checkArea(shell, popup, card.withTrimmedTop(30).withHeight(26), expected(empty, "Column header", "1"));
        checkBounds(shell, *popup.addSourceSelector().getParentComponent()->getParentComponent(),
                    expected(empty, "Column header", "2"));
        checkBounds(shell, *popup.addSourceSelector().getParentComponent(), expected(empty, "Column header", "3"));

        popup.setModel(oneConnection());
        const std::string_view one { "Modulation pop-up with one connection" };
        checkArea(shell, popup, popup.cardBounds(), expected(one, "Card", "1"));
        checkBounds(shell, *popup.amountSlider(0).getParentComponent()->getParentComponent(), expected(one, "Card", "2"));
        checkBounds(shell, *popup.amountSlider(0).getParentComponent(), expected(one, "Card", "3"));
        checkBounds(shell, popup.deleteButton(0), expected(one, "Card", "4"));
        checkBounds(shell, *popup.addSourceSelector().getParentComponent(), expected(one, "Card", "5"));
    }
}

TEST_CASE("The modulation pop-up controls match the layout contract with one connection")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    fixture.popup.setModel(oneConnection());

    std::vector<Entry> actual;
    collect(fixture.popup, {}, actual);

    std::vector<Entry> wanted;
    for (const auto& control : controls)
        if (control.page == "Modulation pop-up")
            wanted.push_back({ std::string(control.region), std::string(control.side), std::string(control.occurrence),
                               std::string(control.label), std::string(control.type) });

    REQUIRE(wanted.size() == 7);
    REQUIRE(actual.size() == wanted.size());
    for (std::size_t index = 0; index < wanted.size(); ++index)
    {
        CAPTURE(index);
        CHECK(actual[index].region == wanted[index].region);
        CHECK(actual[index].side == wanted[index].side);
        CHECK(actual[index].occurrence == wanted[index].occurrence);
        CHECK(actual[index].label == wanted[index].label);
        CHECK(actual[index].type == wanted[index].type);
    }
}

TEST_CASE("The modulation pop-up disables the structural controls and keeps the amount in the app state")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });

    auto model = oneConnection();
    model.structural = false;
    model.structuralReason = "Not yet.";
    model.structuralAction = "Wait.";
    popup.setModel(model);

    CHECK_FALSE(popup.sourceSelector(0).model().enabled);
    CHECK_FALSE(popup.addSourceSelector().model().enabled);
    CHECK_FALSE(popup.addButton().isEnabled());
    CHECK_FALSE(popup.deleteButton(0).isEnabled());
    CHECK(popup.amountSlider(0).isEnabled());
    CHECK(actions.empty());

    // Escape from a control in the card sends one Close request.
    CHECK(popup.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions.front().request == ui::ModulationPopupRequest::Close);

    model.readOnly = true;
    popup.setModel(model);
    CHECK(popup.amountSlider(0).model().readOnly);
}

namespace
{
// The topic that the shell gives for a pointer at the centre of a control. The shell hit test finds the component in
// the same way as a real mouse move, so a disabled button gives the pointer to its frame.
std::optional<ui::HelpModel> pointerTopic(ui::AppShell& shell, juce::Component& control)
{
    // A wrapper can clip the top of a control, so the probe uses the visible part only.
    auto visible = shell.getLocalArea(&control, control.getLocalBounds());
    for (auto* parent = control.getParentComponent(); parent != nullptr && parent != &shell;
         parent = parent->getParentComponent())
        visible = visible.getIntersection(shell.getLocalArea(parent, parent->getLocalBounds()));
    REQUIRE_FALSE(visible.isEmpty());
    auto* hit = shell.getComponentAt(visible.getCentre());
    REQUIRE(hit != nullptr);
    CHECK((hit == &control || control.isParentOf(hit) || hit == control.getParentComponent()));
    CHECK(hit->isEnabled());
    shell.setPointerTarget(nullptr);
    shell.setPointerTarget(hit);
    return shell.helpTopic();
}

const ui::HelpNotice* findNotice(const ui::HelpModel& help, ui::HelpNoticeKind kind)
{
    for (const auto& notice : help.notices)
        if (notice.kind == kind)
            return &notice;
    return nullptr;
}

// True if Tab can reach the control or a child of it inside the pop-up.
bool reachable(ui::ModulationPopup& popup, juce::Component& control)
{
    for (auto* item : popup.createKeyboardFocusTraverser()->getAllComponents(&popup))
        if (item == &control || control.isParentOf(item) || item->isParentOf(&control))
            return true;
    return false;
}

struct HelpCase
{
    juce::Component* control;
    juce::String id;
};

// Each visible control of the pop-up with one connection, in the order of the layout contract.
std::vector<HelpCase> helpCases(ui::ModulationPopup& popup)
{
    return { { &popup.closeButton(), "modulation.close" },
             { &popup.sourceSelector(0), "modulation.source.1" },
             { &popup.destinationText(0), "Source 1 Pan" },
             { &popup.amountSlider(0), "modulation.amount.1" },
             { &popup.deleteButton(0), "modulation.delete.1" },
             { &popup.addSourceSelector(), "modulation.source.new" },
             { &popup.addButton(), "modulation.add" } };
}

// The editing controls. The close icon and the destination text stay available in each state.
std::vector<juce::Component*> editingControls(ui::ModulationPopup& popup)
{
    return { &popup.sourceSelector(0), &popup.amountSlider(0), &popup.deleteButton(0), &popup.addSourceSelector(),
             &popup.addButton() };
}

void collectAll(juce::Component& component, std::vector<juce::Component*>& result)
{
    result.push_back(&component);
    for (auto* child : component.getChildren())
        collectAll(*child, result);
}
} // namespace

TEST_CASE("C-mod-popup: each visible pop-up control gives its own help with a summary and a detail at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& popup = fixture.popup;
        shell.setVisible(true);
        popup.setModel(oneConnection());

        std::vector<Entry> shown;
        collect(popup, {}, shown);
        const auto cases = helpCases(popup);
        REQUIRE(cases.size() == shown.size());

        std::set<juce::String> ids;
        for (const auto& item : cases)
        {
            CAPTURE(item.id.toStdString());
            const auto topic = pointerTopic(shell, *item.control);
            REQUIRE(topic.has_value());
            CHECK(topic->id == item.id);
            CHECK(topic->title.isNotEmpty());
            CHECK(topic->summary.isNotEmpty());
            CHECK(topic->detail.isNotEmpty());
            CHECK(topic->notices.empty() == (item.id != "modulation.add"));
            ids.insert(topic->id);
        }
        CHECK(ids.size() == cases.size());
        CHECK(ids.count("dialog.modulation") == 0);

        // The destination text gives the catalog entry of the target schema ID.
        const auto* spec = ui::findHelp("Source 1 Pan");
        REQUIRE(spec != nullptr);
        const auto destination = pointerTopic(shell, popup.destinationText(0));
        REQUIRE(destination.has_value());
        CHECK(destination->title == juce::String::fromUTF8(spec->title.data(), static_cast<int>(spec->title.size())));
        CHECK(destination->value == juce::String("Source 1 - Pan"));

        const auto amount = pointerTopic(shell, popup.amountSlider(0));
        REQUIRE(amount.has_value());
        CHECK(amount->value == juce::String("+50%"));
        CHECK(std::holds_alternative<ui::HelpEndpoints>(amount->domain));
        CHECK(std::holds_alternative<ui::HelpChoices>(pointerTopic(shell, popup.sourceSelector(0))->domain));

        // The card outside the controls gives the pop-up topic.
        shell.setPointerTarget(nullptr);
        shell.setPointerTarget(&popup);
        const auto modal = shell.helpTopic();
        REQUIRE(modal.has_value());
        CHECK(modal->id == "dialog.modulation");
        CHECK(modal->value == juce::String("Source 1 - Pan"));
        CHECK(modal->summary.isNotEmpty());
        CHECK(modal->detail.isNotEmpty());
    }
}

TEST_CASE("C-mod-popup: the SOURCE submenu gives the selector help and a chosen source arms ADD NEW CONNECTION")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& shell = fixture.shell;
    auto& popup = fixture.popup;
    shell.setVisible(true);
    popup.setModel(oneConnection());

    auto& selector = popup.addSourceSelector();
    CHECK(selector.shownText() == "Choose source");
    selector.showMenu();
    auto* menu = selector.openMenu();
    REQUIRE(menu != nullptr);
    REQUIRE(menu->helpModel().has_value());
    CHECK(menu->helpModel()->id == "modulation.source.new");
    const auto& categories = ui::modulationSourceCategories();
    const auto lfo = std::find_if(categories.begin(), categories.end(),
                                  [](const auto& category) { return category.name == "LFO"; });
    REQUIRE(lfo != categories.end());
    menu->choice(static_cast<int>(std::distance(categories.begin(), lfo))).onClick();
    auto* submenu = popup.instanceMenu();
    REQUIRE(submenu != nullptr);
    REQUIRE(submenu->helpModel().has_value());
    CHECK(submenu->helpModel()->id == "modulation.source.new");
    REQUIRE(submenu->choiceCount() > 1);
    CHECK(submenu->choice(1).getDescription().contains(submenu->helpModel()->summary));
    submenu->choice(1).onClick();
    REQUIRE(popup.pendingSource().has_value());

    // With a source, ADD NEW CONNECTION is a plain enabled button with its help and no notice.
    auto& add = popup.addButton();
    CHECK(add.isEnabled());
    CHECK_FALSE(add.getParentComponent()->getWantsKeyboardFocus());
    const auto topic = pointerTopic(shell, add);
    REQUIRE(topic.has_value());
    CHECK(topic->id == "modulation.add");
    CHECK(topic->notices.empty());
    CHECK(pointerTopic(shell, selector)->value.value_or(juce::String()).isNotEmpty());
}

TEST_CASE("C-mod-popup: the SOURCE menu keeps the recorded category list")
{
    const std::array<std::pair<const char*, std::size_t>, 12> expected { {
        { "Envelope", 5 }, { "Glide", 1 }, { "Keytracking", 1 }, { "LFO", 5 },
        { "Lift", 1 }, { "Macro", 5 }, { "Math", 4 }, { "Multi-mod", 2 },
        { "Press", 1 }, { "Random", 4 }, { "Slide", 1 }, { "Strike", 1 },
    } };
    const auto& categories = ui::modulationSourceCategories();
    REQUIRE(categories.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        CHECK(categories[index].name == expected[index].first);
        CHECK(categories[index].instances.size() == expected[index].second);
    }
    const auto keytracking = std::find_if(
        categories.begin(), categories.end(),
        [](const auto& category) { return category.name == "Keytracking"; });
    REQUIRE(keytracking != categories.end());
    REQUIRE(keytracking->instances.size() == 1);
    CHECK(ui::modulationSourceName(keytracking->instances.front()) == "Keytracking");
}

TEST_CASE("C-mod-popup: an unavailable control gives the reason of its state and the next action")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& shell = fixture.shell;
    auto& popup = fixture.popup;
    shell.setVisible(true);

    // ADD NEW CONNECTION waits for a source.
    auto model = oneConnection();
    popup.setModel(model);
    REQUIRE_FALSE(popup.addButton().isEnabled());
    const auto waiting = pointerTopic(shell, popup.addButton());
    REQUIRE(waiting.has_value());
    const auto* dependency = findNotice(*waiting, ui::HelpNoticeKind::DisabledDependency);
    REQUIRE(dependency != nullptr);
    CHECK(dependency->reason.isNotEmpty());
    CHECK(dependency->nextAction.isNotEmpty());

    // The app cannot change the connection list.
    model.structural = false;
    model.structuralReason = "The app cannot add, change, or delete a connection yet.";
    model.structuralAction = "Change the amount of a connection that the preset has.";
    popup.setModel(model);
    for (auto* control : { static_cast<juce::Component*>(&popup.sourceSelector(0)), static_cast<juce::Component*>(&popup.deleteButton(0)),
                           static_cast<juce::Component*>(&popup.addSourceSelector()), static_cast<juce::Component*>(&popup.addButton()) })
    {
        CAPTURE(control->getTitle().toStdString());
        const auto topic = pointerTopic(shell, *control);
        REQUIRE(topic.has_value());
        REQUIRE(topic->notices.size() == 1);
        CHECK(topic->notices.front().kind == ui::HelpNoticeKind::Unsupported);
        CHECK(topic->notices.front().reason == model.structuralReason);
        CHECK(topic->notices.front().nextAction == model.structuralAction);
        CHECK(reachable(popup, *control));
    }
    CHECK(popup.deleteButton(0).getTooltip().contains(model.structuralReason));
    CHECK(pointerTopic(shell, popup.amountSlider(0))->notices.empty());

    // A locked preset gives the owner reason first on each editing control and on the pop-up topic.
    const ui::HelpNotice locked { ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                                  "Use Save As to open an editable copy." };
    model.readOnly = true;
    model.notices = { locked };
    popup.setModel(model);
    CHECK(popup.amountSlider(0).model().readOnly);
    for (auto* control : editingControls(popup))
    {
        CAPTURE(control->getTitle().toStdString());
        const auto topic = pointerTopic(shell, *control);
        REQUIRE(topic.has_value());
        REQUIRE_FALSE(topic->notices.empty());
        CHECK(topic->notices.front().kind == locked.kind);
        CHECK(topic->notices.front().reason == locked.reason);
        CHECK(topic->notices.front().nextAction == locked.nextAction);
        CHECK(reachable(popup, *control));
    }
    REQUIRE(popup.helpModel().has_value());
    CHECK(popup.helpModel()->notices.front().reason == locked.reason);

    // A disabled button keeps a focusable frame that reads the notice and accepts no action.
    for (auto* button : { &popup.deleteButton(0), &popup.addButton() })
    {
        CAPTURE(button->getTitle().toStdString());
        auto* frame = button->getParentComponent();
        CHECK_FALSE(button->isEnabled());
        CHECK(frame->getWantsKeyboardFocus());
        const auto handler = frame->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getRole() == juce::AccessibilityRole::group);
        CHECK(handler->getDescription().contains(locked.reason));
        CHECK(handler->getDescription().contains(locked.nextAction));
        CHECK_FALSE(handler->getActions().contains(juce::AccessibilityActionType::press));
    }

    // The app turns the pop-up off, for example while the plugin is not ready.
    const ui::HelpNotice off { ui::HelpNoticeKind::DisabledDependency, "The VST3 plugin is not ready.",
                               "Wait for VST3 Ready." };
    model.readOnly = false;
    model.enabled = false;
    model.notices = { off };
    popup.setModel(model);
    CHECK_FALSE(popup.amountSlider(0).model().enabled);
    const auto amount = pointerTopic(shell, popup.amountSlider(0));
    REQUIRE(amount.has_value());
    REQUIRE_FALSE(amount->notices.empty());
    CHECK(amount->notices.front().reason == off.reason);
    CHECK(amount->notices.front().nextAction == off.nextAction);
    CHECK(reachable(popup, popup.amountSlider(0)));

    // An available button takes its own focus again.
    popup.setModel(oneConnection());
    CHECK(popup.deleteButton(0).isEnabled());
    CHECK_FALSE(popup.deleteButton(0).getParentComponent()->getWantsKeyboardFocus());
    CHECK(pointerTopic(shell, popup.deleteButton(0))->notices.empty());
}

TEST_CASE("C-mod-popup: reading the help and the accessible description of each control sends no request")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& shell = fixture.shell;
    auto& popup = fixture.popup;
    shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });

    auto structuralOff = oneConnection();
    structuralOff.structural = false;
    structuralOff.structuralReason = "Not yet.";
    auto locked = structuralOff;
    locked.readOnly = true;
    locked.notices = { { ui::HelpNoticeKind::PlayOnly, "The preset is play-only.", "Open a format 2.0.11 preset to edit." } };

    for (const auto& model : { oneConnection(), structuralOff, locked })
    {
        popup.setModel(model);
        std::vector<juce::Component*> components;
        collectAll(popup, components);
        for (auto* component : components)
        {
            if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component))
                static_cast<void>(target->helpModel());
            if (auto* handler = component->getAccessibilityHandler())
            {
                static_cast<void>(handler->getTitle());
                static_cast<void>(handler->getDescription());
            }
            shell.setPointerTarget(component);
            static_cast<void>(shell.helpTopic());
        }
        for (const auto& item : helpCases(popup))
        {
            CAPTURE(item.id.toStdString());
            const auto topic = pointerTopic(shell, *item.control);
            REQUIRE(topic.has_value());
            // The accessible description of each button and text carries the summary of its help.
            if (dynamic_cast<juce::Button*>(item.control) != nullptr || item.control == &popup.destinationText(0))
                CHECK(item.control->getDescription().contains(topic->summary));
        }
    }
    shell.setPointerTarget(nullptr);
    CHECK(actions.empty());
}

namespace
{
ui::ModulationPopupModel ampEnvelopeConnections()
{
    ui::ModulationPopupModel model;
    model.target = "workspace.envelope.0";
    model.source = ui::ModulationSourceId { ui::ModulatorKind::Envelope, 0 };
    model.destinations = { { "Filter 1", "Cutoff", "Filter 1 Cutoff" },
                           { "Filter 1", "Resonance", "Filter 1 Resonance" },
                           { "Output Routing", "Source 1", "Source 1 Output Gain" } };
    ui::ModulationPopupRow row;
    row.source = "Amp Envelope";
    row.id = model.source;
    row.amount = 40.0;
    row.destination = "Filter 1 Cutoff";
    row.destinationText = "Filter 1 - Cutoff";
    row.curve = { { 0.0, 0.0 }, { 0.5, 0.7 }, { 1.0, 1.0 } };
    model.rows.push_back(row);
    return model;
}

// True when the component and each parent up to the pop-up are visible. The test shell has no window.
bool shownIn(const juce::Component& popup, const juce::Component& component)
{
    for (const auto* item = &component; item != nullptr; item = item->getParentComponent())
    {
        if (!item->isVisible())
            return false;
        if (item == &popup)
            return true;
    }
    return false;
}

void chooseDestination(ui::ModulationPopup& popup, ui::ComboBox& selector, int group, int name)
{
    selector.showMenu();
    auto* menu = selector.openMenu();
    REQUIRE(menu != nullptr);
    menu->choice(group).onClick();
    auto* submenu = popup.instanceMenu();
    REQUIRE(submenu != nullptr);
    submenu->choice(name).onClick();
}
} // namespace

TEST_CASE("C-mod-popup: a source pop-up lists the connections from its source with the transfer function, destination, and amount")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.setModel(ampEnvelopeConnections());

    CHECK(popup.titleText() == "Amp Envelope");
    CHECK_FALSE(shownIn(popup, popup.sourceSelector(0)));
    CHECK(shownIn(popup, popup.destinationSelector(0)));
    CHECK(popup.destinationSelector(0).shownText() == "Filter 1 - Cutoff");
    CHECK(shownIn(popup, popup.editButton(0)));
    CHECK(shownIn(popup, popup.amountSlider(0)));
    CHECK_FALSE(shownIn(popup, popup.addSourceSelector()));
    CHECK(popup.addDestinationSelector().shownText() == "No Destination");
    CHECK_FALSE(popup.addButton().isEnabled());

    // A new destination: the group menu, then the control in the submenu.
    chooseDestination(popup, popup.destinationSelector(0), 0, 1);
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].request == ui::ModulationPopupRequest::Destination);
    CHECK(actions[0].row == 0);
    CHECK(actions[0].destination == "Filter 1 Resonance");

    // ADD NEW CONNECTION waits for a destination, then adds from the source with amount 50.
    chooseDestination(popup, popup.addDestinationSelector(), 1, 0);
    CHECK(popup.pendingDestination() == "Source 1 Output Gain");
    CHECK(popup.addDestinationSelector().shownText() == "Output Routing - Source 1");
    REQUIRE(popup.addButton().isEnabled());
    popup.addButton().onClick();
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].request == ui::ModulationPopupRequest::Add);
    CHECK(actions[1].destination == "Source 1 Output Gain");
    CHECK(actions[1].amount == doctest::Approx(ui::newConnectionAmount));
    CHECK(popup.pendingDestination().isEmpty());

    // DELETE removes the row.
    popup.deleteButton(0).onClick();
    REQUIRE(actions.size() == 3);
    CHECK(actions[2].request == ui::ModulationPopupRequest::Delete);
    CHECK(actions[2].row == 0);
}

TEST_CASE("C-mod-popup: Edit opens the transfer function of a row, and a node release sends the node position")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.setModel(ampEnvelopeConnections());
    const auto closedHeight = popup.cardBounds().getHeight();

    CHECK_FALSE(shownIn(popup, popup.curveEditor()));
    popup.editButton(0).onClick();
    REQUIRE(popup.editedCurve() == 0);
    auto& curve = popup.curveEditor();
    CHECK(shownIn(popup, curve));
    CHECK(popup.cardBounds().getHeight() > closedHeight);
    REQUIRE(curve.model().nodes.size() == 3);
    CHECK_FALSE(curve.model().nodes[0].movesX);
    CHECK(curve.model().nodes[1].movesX);
    CHECK(curve.model().nodes[1].minimum.x == doctest::Approx(0.0));
    CHECK(curve.model().nodes[1].maximum.x == doctest::Approx(1.0));

    curve.beginDrag(1);
    curve.dragTo({ 0.25, 0.9 });
    curve.endDrag();
    const auto commit = std::find_if(actions.begin(), actions.end(), [](const ui::ModulationPopupAction& action)
                                     { return action.gesture == ui::ControlGesture::Commit; });
    REQUIRE(commit != actions.end());
    CHECK(commit->request == ui::ModulationPopupRequest::Curve);
    CHECK(commit->row == 0);
    CHECK(commit->node == 1);
    CHECK(commit->position.x == doctest::Approx(0.25));
    CHECK(commit->position.y == doctest::Approx(0.9));

    // A second click on Edit closes the editor.
    popup.editButton(0).onClick();
    CHECK_FALSE(popup.editedCurve().has_value());
    CHECK_FALSE(shownIn(popup, popup.curveEditor()));
    CHECK(popup.cardBounds().getHeight() == closedHeight);
}

TEST_CASE("C-mod-popup: a read-only preset disables each edit in a source pop-up")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    auto model = ampEnvelopeConnections();
    model.readOnly = true;
    popup.setModel(model);

    CHECK_FALSE(popup.destinationSelector(0).model().enabled);
    CHECK(popup.amountSlider(0).model().readOnly);
    CHECK_FALSE(popup.deleteButton(0).isEnabled());
    CHECK_FALSE(popup.addDestinationSelector().model().enabled);
    CHECK_FALSE(popup.addButton().isEnabled());

    // Edit opens the curve for inspection. Only Copy curve stays available.
    REQUIRE(popup.editButton(0).isEnabled());
    popup.editButton(0).onClick();
    REQUIRE(popup.editedCurve() == 0);
    CHECK(popup.curveEditor().model().readOnly);
    CHECK_FALSE(popup.resetCurveButton().isEnabled());
    CHECK(popup.copyCurveButton().isEnabled());
}

TEST_CASE("C-mod-popup: Reset curve and Copy curve send their requests for the edited row")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.setModel(ampEnvelopeConnections());

    CHECK_FALSE(shownIn(popup, popup.resetCurveButton()));
    popup.editButton(0).onClick();
    REQUIRE(shownIn(popup, popup.resetCurveButton()));
    REQUIRE(shownIn(popup, popup.copyCurveButton()));
    CHECK_FALSE(popup.curveEditor().model().readOnly);
    CHECK(popup.resetCurveButton().isEnabled());
    popup.resetCurveButton().onClick();
    popup.copyCurveButton().onClick();
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].request == ui::ModulationPopupRequest::ResetCurve);
    CHECK(actions[0].row == 0);
    CHECK(actions[1].request == ui::ModulationPopupRequest::CopyCurve);
    CHECK(actions[1].row == 0);

    // Unknown curve bytes lock the curve. The reason shows in the help of Reset curve.
    auto locked = ampEnvelopeConnections();
    locked.rows[0].curveLocked = "The route curve contains unknown bytes.";
    popup.setModel(locked);
    CHECK_FALSE(popup.resetCurveButton().isEnabled());
    CHECK(popup.curveEditor().model().readOnly);
    CHECK(popup.copyCurveButton().isEnabled());
}

TEST_CASE("C-mod-popup: Export curve and Import curve send requests for the edited row")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.setModel(ampEnvelopeConnections());

    CHECK_FALSE(shownIn(popup, popup.exportCurveButton()));
    popup.editButton(0).onClick();
    actions.clear();
    for (auto* button : { &popup.exportCurveButton(), &popup.importCurveButton() })
    {
        const auto label = button->model().label.toStdString();
        CAPTURE(label);
        REQUIRE(shownIn(popup, *button));
        CHECK(button->isEnabled());
        CHECK(reachable(popup, *button));
        const auto topic = pointerTopic(fixture.shell, *button);
        REQUIRE(topic.has_value());
        CHECK(topic->title == button->model().label);
        button->press();
    }
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].request == ui::ModulationPopupRequest::ExportCurve);
    CHECK(actions[1].request == ui::ModulationPopupRequest::ImportCurve);
    CHECK(actions[0].row == 0);
    CHECK(actions[1].row == 0);
    auto locked = ampEnvelopeConnections();
    locked.rows[0].curveLocked = "The route curve contains unknown bytes.";
    popup.setModel(locked);
    CHECK(popup.exportCurveButton().isEnabled());
    CHECK_FALSE(popup.importCurveButton().isEnabled());
    const auto lockedHelp = pointerTopic(fixture.shell, popup.importCurveButton());
    REQUIRE(lockedHelp.has_value());
    CHECK(findNotice(*lockedHelp, ui::HelpNoticeKind::Unsupported) != nullptr);
}

TEST_CASE("C-mod-popup: the open transfer card follows one route identity and closes on missing or ambiguous rows")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    auto model = ampEnvelopeConnections();
    model.rows[0].storedSource = "Envelope 1:0";
    model.rows[0].storedDestination = "Filter 1:0";
    auto second = model.rows[0];
    second.destination = "Filter 1 Resonance";
    second.storedDestination = "Filter 1:1";
    auto third = model.rows[0];
    third.destination = "Filter 2 Cutoff";
    third.storedDestination = "Filter 2:0";
    model.rows = { model.rows[0], second, third };
    popup.setModel(model);
    popup.editButton(1).onClick();
    REQUIRE(popup.editedCurve() == 1);

    model.rows.erase(model.rows.begin());
    popup.setModel(model);
    REQUIRE(popup.editedCurve() == 0);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.importCurveButton().press();
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].row == 0);

    model.rows.push_back(model.rows[0]);
    popup.setModel(model);
    CHECK_FALSE(popup.editedCurve());
    popup.editButton(0).onClick();
    CHECK_FALSE(popup.editedCurve());
    model.rows.erase(model.rows.begin());
    popup.setModel(model);
    popup.editButton(0).onClick();
    REQUIRE(popup.editedCurve() == 0);
    model.rows.erase(model.rows.begin());
    popup.setModel(model);
    CHECK_FALSE(popup.editedCurve());
}

namespace
{
const juce::String blockedReason { "The app cannot add a connection to this setting." };

// Press 1 moves four Amp Envelope controls and Filter 1 Cutoff. The pop-up shows the rows of the model only.
ui::ModulationPopupModel pressConnections()
{
    ui::ModulationPopupModel model;
    model.target = "workspace.expression.dot.3";
    model.source = ui::ModulationSourceId { ui::ModulatorKind::Expression, 3, 0 };
    const std::array<std::pair<juce::String, juce::String>, 5> targets { {
        { "Amp Envelope", "Attack" },
        { "Amp Envelope", "Sustain" },
        { "Amp Envelope", "Release" },
        { "Amp Envelope", "Level" },
        { "Filter 1", "Cutoff" },
    } };
    for (std::size_t index = 0; index < targets.size(); ++index)
    {
        const auto& [group, name] = targets[index];
        model.destinations.push_back({ group, name, group + " " + name });
        ui::ModulationPopupRow row;
        row.source = "Press 1";
        row.id = model.source;
        row.amount = 10.0 * static_cast<double>(index + 1);
        row.destination = group + " " + name;
        row.destinationText = group + " - " + name;
        row.curve = { { 0.0, 0.0 }, { 1.0, 1.0 } };
        model.rows.push_back(std::move(row));
    }
    model.destinations.push_back({ "Filter 1", "Resonance", "Filter 1 Resonance", false, blockedReason });
    return model;
}

juce::Viewport& rowsViewport(ui::ModulationPopup& popup)
{
    auto* viewport = popup.deleteButton(0).findParentComponentOfClass<juce::Viewport>();
    REQUIRE(viewport != nullptr);
    REQUIRE(popup.isParentOf(viewport));
    return *viewport;
}

// The connection row that holds a control, in the coordinates of the scrolled rows.
juce::Rectangle<int> rowOf(ui::ModulationPopup& popup, int row)
{
    return popup.deleteButton(row).getParentComponent()->getParentComponent()->getBounds();
}

void dispatchPopupMessages()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

bool focusIsIn(juce::Component& control)
{
    auto* focused = test::focusedComponent();
    return focused != nullptr && (focused == &control || control.isParentOf(focused) || focused->isParentOf(&control));
}
} // namespace

TEST_CASE("C-mod-popup: a source pop-up with more rows than the card holds scrolls its rows in a bounded card")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    popup.setModel(pressConnections());
    namespace modulation = ui::tokens::canvas::modulation;

    CHECK(popup.titleText() == "Press 1");
    auto& rows = rowsViewport(popup);
    // With the transfer function editor closed, the five rows fit in the card.
    CHECK(rows.getViewHeight() == 5 * modulation::rowHeight);
    CHECK(popup.cardBounds().getHeight() <= modulation::maxCardHeight);

    // The open editor keeps the card at its maximum height, so the rows scroll.
    popup.editButton(0).onClick();
    REQUIRE(popup.editedCurve() == 0);
    CHECK(popup.cardBounds().getHeight() == modulation::maxCardHeight);
    CHECK(popup.getLocalBounds().contains(popup.cardBounds()));
    CHECK(rows.getViewHeight() == 4 * modulation::rowHeight);
    CHECK(rows.getViewedComponent()->getHeight() == 5 * modulation::rowHeight);
    CHECK(rows.isVerticalScrollBarShown());
    CHECK(rows.getViewArea().contains(rowOf(popup, 0)));
    CHECK_FALSE(rows.getViewArea().contains(rowOf(popup, 4)));
    // DELETE stays inside the card next to the scroll bar.
    CHECK(rowOf(popup, 4).getRight() <= rows.getViewWidth());
    CHECK(popup.deleteButton(4).getParentComponent()->getRight() <= rows.getViewWidth());

    // Edit on the last row opens its editor and scrolls the row into view.
    popup.editButton(4).onClick();
    REQUIRE(popup.editedCurve() == 4);
    CHECK(rows.getViewArea().contains(rowOf(popup, 4)));
}

TEST_CASE("C-mod-popup: a destination that the app cannot add shows its reason and cannot be chosen")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& popup = fixture.popup;
    fixture.shell.setVisible(true);
    std::vector<ui::ModulationPopupAction> actions;
    popup.setActionCallback([&actions](const ui::ModulationPopupAction& action) { actions.push_back(action); });
    popup.setModel(pressConnections());

    for (auto* selector : { &popup.destinationSelector(4), &popup.addDestinationSelector() })
    {
        selector->showMenu();
        auto* menu = selector->openMenu();
        REQUIRE(menu != nullptr);
        // The groups are Amp Envelope and Filter 1.
        REQUIRE(menu->choiceCount() == 2);
        menu->choice(1).onClick();
        auto* submenu = popup.instanceMenu();
        REQUIRE(submenu != nullptr);
        REQUIRE(submenu->choiceCount() == 2);
        CHECK(submenu->choice(0).isEnabled());
        auto& blocked = submenu->choice(1);
        CHECK(blocked.getButtonText() == "Resonance");
        CHECK_FALSE(blocked.isEnabled());
        CHECK(blocked.getTooltip() == blockedReason);
        CHECK(blocked.getDescription().startsWith(blockedReason));

        // A click that reaches the disabled choice sends no request and arms no destination.
        const auto before = actions.size();
        blocked.onClick();
        CHECK(actions.size() == before);
        CHECK(popup.pendingDestination().isEmpty());
        if (auto* open = popup.instanceMenu())
            open->choice(0).onClick();
        else
            FAIL("The submenu closed on a disabled choice.");
    }
    // The enabled choice still works: the row moves to Filter 1 Cutoff, and the add row arms it.
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].request == ui::ModulationPopupRequest::Destination);
    CHECK(actions[0].destination == "Filter 1 Cutoff");
    CHECK(popup.pendingDestination() == "Filter 1 Cutoff");
}

TEST_CASE("C-mod-popup: Tab reaches each row in the scrolled card, wraps at the ends, and Escape returns the focus")
{
    // Keyboard focus needs a desktop peer.
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI initialiser;

    // The pop-up outlives the shell, so a failed check cannot leave the shell with a deleted modal.
    ui::ModulationPopup popup;
    std::vector<ui::ModulationPopupAction> actions;
    ui::AppShell shell;
    juce::Component page;
    juce::TextButton opener("Press");
    opener.setWantsKeyboardFocus(true);
    page.addAndMakeVisible(opener);
    opener.setBounds(10, 10, 80, 24);
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setPage(&page, "SYNTH");
    shell.setSize(1461, 972);
    test::PointerHost host(shell, true);
    dispatchPopupMessages();
    test::focus(opener);
    dispatchPopupMessages();
    REQUIRE(opener.hasKeyboardFocus(false));

    popup.setActionCallback([&](const ui::ModulationPopupAction& action)
    {
        actions.push_back(action);
        if (action.request == ui::ModulationPopupRequest::Close)
            shell.closeModal();
    });
    popup.setModel(pressConnections());
    shell.showModal(&popup, &opener);
    popup.editButton(0).onClick();
    auto& rows = rowsViewport(popup);
    REQUIRE(rows.getViewHeight() < rows.getViewedComponent()->getHeight());

    const auto press = [&](const juce::KeyPress& key)
    {
        REQUIRE(host.pressKey(key));
        dispatchPopupMessages();
    };
    test::focus(popup.closeButton());
    dispatchPopupMessages();
    REQUIRE(focusIsIn(popup.closeButton()));

    // Tab goes down the rows. Each focused control of the last row scrolls into view.
    const auto tab = juce::KeyPress(juce::KeyPress::tabKey);
    auto reachedEdit = false;
    auto reachedDelete = false;
    for (int step = 0; step < 60 && !(reachedEdit && reachedDelete); ++step)
    {
        press(tab);
        if (focusIsIn(popup.editButton(4)) && !reachedEdit)
        {
            reachedEdit = true;
            CHECK(rows.getViewArea().contains(rowOf(popup, 4)));
        }
        if (focusIsIn(popup.deleteButton(4)))
        {
            reachedDelete = true;
            CHECK(rows.getViewArea().contains(rowOf(popup, 4)));
        }
    }
    CHECK(reachedEdit);
    CHECK(reachedDelete);

    // Tab from the last control of the card goes back to the close icon, and Shift+Tab goes back to the last control.
    auto wrapped = false;
    for (int step = 0; step < 20 && !wrapped; ++step)
    {
        press(tab);
        wrapped = focusIsIn(popup.closeButton());
    }
    CHECK(wrapped);
    REQUIRE(popup.isParentOf(test::focusedComponent()));
    press(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
    auto* last = test::focusedComponent();
    CHECK(popup.isParentOf(last));
    CHECK_FALSE(focusIsIn(popup.closeButton()));

    // Back at the first row, the rows scroll up again.
    test::focus(popup.destinationSelector(0));
    dispatchPopupMessages();
    CHECK(rows.getViewArea().contains(rowOf(popup, 0)));

    // Escape closes the pop-up and gives the focus back to the opener.
    press(juce::KeyPress(juce::KeyPress::escapeKey));
    REQUIRE_FALSE(actions.empty());
    CHECK(actions.back().request == ui::ModulationPopupRequest::Close);
    CHECK(shell.modal() == nullptr);
    CHECK(opener.hasKeyboardFocus(false));
    shell.setPage(nullptr, {});
}
