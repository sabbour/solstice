#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "panels/SynthPage.h"
#include "panels/UnsavedDialog.h"
#include "schema/ControlCatalog.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;

struct Entry
{
    std::string region;
    std::string side;
    std::string label;
    std::string type;
};

std::string text(const juce::String& value)
{
    return value.toStdString();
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
    }

    auto type = text(properties["solstice.control"].toString());
    std::string label;
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&component))
    {
        type = "Icon button";
        label = text(icon->model().label);
    }
    else if (auto* button = dynamic_cast<const juce::Button*>(&component))
        label = text(button->getButtonText());
    else
        label = text(component.getTitle());

    if (!type.empty())
    {
        result.push_back({ region.region, region.side, label, type });
        return;
    }

    for (const auto* child : component.getChildren())
        collect(*child, region, result);
}

const Rectangle& measured(std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == "Solstice unsaved dialog"
            && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(panelPrefix));
    return *found;
}

// Checks the live bounds of a component, read through the canvas transform, against canvas px.
void checkBounds(ui::AppShell& shell, const juce::Component& component, const Rectangle& canvas)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = holder->getLocalArea(&component, component.getLocalBounds().toFloat());
    CAPTURE(text(component.getComponentID() + " " + component.getTitle()));
    CAPTURE(text(area.toString()));
    constexpr float tolerance { 2.0f };
    CHECK(std::abs(area.getX() - static_cast<float>(canvas.x) * scale) <= tolerance);
    CHECK(std::abs(area.getY() - static_cast<float>(canvas.y) * scale) <= tolerance);
    CHECK(std::abs(area.getRight() - static_cast<float>(canvas.x + canvas.width) * scale) <= tolerance);
    CHECK(std::abs(area.getBottom() - static_cast<float>(canvas.y + canvas.height) * scale) <= tolerance);
}

juce::Component& region(juce::Component& root, const juce::String& name)
{
    std::vector<juce::Component*> stack { &root };
    while (!stack.empty())
    {
        auto* node = stack.back();
        stack.pop_back();
        if (node->getProperties()["solstice.region"].toString() == name)
            return *node;
        for (auto* child : node->getChildren())
            stack.push_back(child);
    }
    FAIL("no region " << text(name));
    return root;
}

// Shows the dialog over SYNTH the same way as the app, and records each choice.
struct Fixture
{
    explicit Fixture(double scale)
    {
        dialog.setChoiceCallback([this](ui::UnsavedChoice choice) { choices.push_back(choice); });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH");
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.showModal(&dialog, &shell.newButton());
        REQUIRE(shell.modal() == &dialog);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    ui::AppShell shell;
    ui::SynthPage synth;
    ui::UnsavedDialog dialog;
    std::vector<ui::UnsavedChoice> choices;
};
} // namespace

TEST_CASE("The unsaved dialog shows the card, title, message, and buttons at the measured bounds at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& dialog = fixture.dialog;

        checkBounds(shell, dialog.card(), measured("Card and body", "1"));
        checkBounds(shell, dialog.body(), measured("Card and body", "2"));
        checkBounds(shell, region(dialog, "Title"), measured("Title row, close icon, message", "1"));
        checkBounds(shell, dialog.closeButton(), measured("Title row, close icon, message", "2"));
        checkBounds(shell, dialog.message(), measured("Title row, close icon, message", "3"));
        checkBounds(shell, dialog.button(ui::UnsavedChoice::Save), measured("Save, Discard, Cancel", "1"));
        checkBounds(shell, dialog.button(ui::UnsavedChoice::Discard), measured("Save, Discard, Cancel", "2"));
        checkBounds(shell, dialog.button(ui::UnsavedChoice::Cancel), measured("Save, Discard, Cancel", "3"));
    }
}

TEST_CASE("The unsaved dialog controls match the layout contract and the message fits on one line")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);

    std::vector<Entry> actual;
    collect(fixture.dialog, {}, actual);
    std::vector<Entry> expected;
    for (const auto& control : controls)
        if (control.page == "Unsaved dialog")
            expected.push_back({ std::string(control.region), std::string(control.side), std::string(control.label),
                                 std::string(control.type) });

    REQUIRE(expected.size() == 5);
    REQUIRE(actual.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        CAPTURE(index);
        CHECK(actual[index].region == expected[index].region);
        CHECK(actual[index].side == expected[index].side);
        CHECK(actual[index].label == expected[index].label);
        CHECK(actual[index].type == expected[index].type);
    }

    CHECK(ui::textWidth(ui::UnsavedDialog::messageText, ui::tokens::type::controlLabel)
          <= static_cast<float>(fixture.dialog.message().getWidth()));
}

TEST_CASE("The unsaved dialog focuses Cancel, keeps Tab in the card, and sends one typed choice for each input")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& dialog = fixture.dialog;
    auto& choices = fixture.choices;

    CHECK(fixture.shell.focusedControl() == &dialog.button(ui::UnsavedChoice::Cancel));
    const auto order = dialog.createKeyboardFocusTraverser()->getAllComponents(&dialog);
    REQUIRE(order.size() == 4);
    CHECK(order[0] == &dialog.closeButton());
    CHECK(order[1] == &dialog.button(ui::UnsavedChoice::Save));
    CHECK(order[2] == &dialog.button(ui::UnsavedChoice::Discard));
    CHECK(order[3] == &dialog.button(ui::UnsavedChoice::Cancel));

    dialog.button(ui::UnsavedChoice::Save).onClick();
    dialog.button(ui::UnsavedChoice::Discard).onClick();
    dialog.button(ui::UnsavedChoice::Cancel).onClick();
    dialog.closeButton().press();
    CHECK(dialog.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(choices == std::vector<ui::UnsavedChoice> { ui::UnsavedChoice::Save, ui::UnsavedChoice::Discard,
                                                       ui::UnsavedChoice::Cancel, ui::UnsavedChoice::Cancel,
                                                       ui::UnsavedChoice::Cancel });

    // The panel does not close itself. The owner closes the modal after it applies the choice.
    CHECK(fixture.shell.modal() == &dialog);
    fixture.shell.closeModal();
    CHECK(fixture.shell.focusedControl() == &fixture.shell.newButton());
}

namespace
{
// The help topic that the shell gives for a pointer over the component.
std::optional<ui::HelpModel> pointerTopic(ui::AppShell& shell, juce::Component& component)
{
    shell.setPointerTarget(nullptr);
    shell.setPointerTarget(&component);
    return shell.helpTopic();
}

// Each visible control that a user can press or focus, below root.
void collectControls(juce::Component& root, std::vector<juce::Component*>& controls)
{
    for (auto* child : root.getChildren())
    {
        if (!child->isVisible())
            continue;
        if (child->getWantsKeyboardFocus() || dynamic_cast<juce::Button*>(child) != nullptr)
            controls.push_back(child);
        collectControls(*child, controls);
    }
}
} // namespace

TEST_CASE("C-unsaved: each dialog control gives its catalog topic and the card and message give the dialog topic")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& dialog = fixture.dialog;

        const std::array<std::pair<juce::Component*, const char*>, 6> expected { {
            { &dialog.closeButton(), "unsaved.close" },
            { &dialog.button(ui::UnsavedChoice::Save), "unsaved.save" },
            { &dialog.button(ui::UnsavedChoice::Discard), "unsaved.discard" },
            { &dialog.button(ui::UnsavedChoice::Cancel), "unsaved.cancel" },
            { &dialog.message(), "dialog.unsaved" },
            { &dialog.card(), "dialog.unsaved" },
        } };
        for (const auto& [component, id] : expected)
        {
            CAPTURE(id);
            REQUIRE(component->isVisible());
            const auto topic = pointerTopic(shell, *component);
            REQUIRE(topic.has_value());
            CHECK(topic->id == id);
            const auto* spec = ui::findHelp(id);
            REQUIRE(spec != nullptr);
            CHECK(topic->title == juce::String::fromUTF8(spec->title.data(), static_cast<int>(spec->title.size())));
            CHECK(topic->summary.isNotEmpty());
            CHECK(topic->detail.isNotEmpty());
            CHECK(topic->notices.empty());
        }

        // Each visible control has its own topic, not the dialog topic.
        std::vector<juce::Component*> controls;
        collectControls(dialog, controls);
        REQUIRE(controls.size() == 4);
        for (auto* control : controls)
        {
            CAPTURE(text(control->getComponentID()));
            const auto topic = pointerTopic(shell, *control);
            REQUIRE(topic.has_value());
            CHECK(topic->id != "dialog.unsaved");
            CHECK(ui::findHelp(topic->id.toStdString()) != nullptr);
        }

        // The controls under the scrim give no topic.
        CHECK_FALSE(pointerTopic(shell, shell.newButton()).has_value());
        shell.setPointerTarget(nullptr);
    }
}

TEST_CASE("C-unsaved: reading the help and the accessible description of each control sends no choice")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& shell = fixture.shell;
    auto& dialog = fixture.dialog;

    std::vector<juce::Component*> controls;
    collectControls(dialog, controls);
    REQUIRE(controls.size() == 4);
    for (auto* control : controls)
    {
        CAPTURE(text(control->getComponentID()));
        const auto* target = dynamic_cast<const ui::HelpTarget*>(control);
        REQUIRE(target != nullptr);
        const auto help = target->helpModel();
        REQUIRE(help.has_value());
        CHECK(ui::tooltipText(*help).isNotEmpty());
        CHECK(ui::helpText(*help).isNotEmpty());

        // A screen reader reads the help from the accessibility handler of the control.
        const auto handler = control->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getDescription() == ui::descriptionText(*help));
        CHECK(handler->getDescription().contains(help->summary));
        juce::ignoreUnused(handler->getTitle(), handler->getHelp());
        pointerTopic(shell, *control);
    }
    CHECK(dialog.helpModel()->id == "dialog.unsaved");
    shell.setPointerTarget(nullptr);
    CHECK(fixture.choices.empty());
    CHECK(shell.modal() == &dialog);
}
