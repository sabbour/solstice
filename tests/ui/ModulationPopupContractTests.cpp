#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/TextLine.h"
#include "panels/ModulationPopup.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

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
        checkBounds(shell, *popup.deleteButton(0).getParentComponent(), expected(one, "Card", "2"));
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
    popup.setModel(model);

    CHECK_FALSE(popup.sourceSelector(0).model().enabled);
    CHECK_FALSE(popup.addSourceSelector().model().enabled);
    CHECK_FALSE(popup.addButton().isEnabled());
    CHECK_FALSE(popup.deleteButton(0).isEnabled());
    CHECK(popup.deleteButton(0).getTooltip() == "Not yet.");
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
