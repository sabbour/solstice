#include "EditorController.h"
#include "EditorView.h"
#include "CurveFile.h"
#include "registrations/EditorRegistration.h"
#include "panels/ModulationPopup.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
namespace editor = solstice::editor;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class Engine final : public editor::EditorEngine
{
public:
    editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(std::function<void(const editor::EngineStatus&)>) override {}
    editor::CommitResult applyPreset(editor::DocumentCommit, std::vector<std::string>, bool) override { return {}; }
    void retry() override {}
    ui::LiveMacros liveMacros() const override { return {}; }
    editor::CommitResult setPerformance(editor::PerformanceControl, double, editor::GestureEdge) override { return {}; }
    editor::CommitResult pianoGesture(const ui::PianoGestureAction&) override { return {}; }
    void resetNotes() override {}
    editor::EngineFeedback feedback() const override { return {}; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    editor::MpeLayout mpe() const override { return {}; }
    editor::CommitResult setMpe(const editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override { return 1; }
};

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream stream(path, std::ios::binary);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(stream.good());
}

std::string diagnosticText(const editor::PresetSessionResult& result)
{
    std::string text = result.error;
    for (const auto& diagnostic : result.diagnostics)
        text += " [" + diagnostic.code + " at " + std::to_string(diagnostic.offset) + ": " + diagnostic.message + "]";
    return text;
}

juce::Component* find(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = find(*child, id))
            return found;
    return nullptr;
}

void press(juce::Component& root, const juce::String& id)
{
    auto* button = dynamic_cast<juce::Button*>(find(root, id));
    REQUIRE(button != nullptr);
    REQUIRE(button->isEnabled());
    REQUIRE(button->onClick);
    button->onClick();
}

std::size_t route(const editor::EditorController& controller, const std::string& source, const std::string& destination)
{
    const auto& routes = controller.session().document()->connections();
    for (std::size_t index = 0; index < routes.size(); ++index)
        if (routes[index].source == source && routes[index].destination == destination)
            return index;
    FAIL("The route is missing.");
    return 0;
}

void selectMatrix(editor::EditorController& controller, editor::EditorView& view, std::size_t index)
{
    controller.parts()->panelAction(ui::CloseOverlay {});
    auto selection = view.workspace().view();
    selection.modulation = ui::ModulationView::Matrix;
    view.workspace().setView(selection);
    press(view.workspace(), "route." + juce::String(static_cast<int>(index)) + ".edit");
    const auto selectionDiagnostic = "Matrix Edit did not select route " + std::to_string(index);
    REQUIRE_MESSAGE(view.workspace().view().matrixCurve == static_cast<int>(index), selectionDiagnostic);
}

ui::IconButton& matrixButton(editor::EditorView& view, const juce::String& id)
{
    auto* button = dynamic_cast<ui::IconButton*>(find(view.workspace(), id));
    REQUIRE(button != nullptr);
    REQUIRE(button->isVisible());
    REQUIRE(button->isEnabled());
    return *button;
}

ui::ModulationPopup& currentPopup(editor::EditorView& view)
{
    auto* popup = dynamic_cast<ui::ModulationPopup*>(view.shell().modal());
    REQUIRE(popup != nullptr);
    return *popup;
}

ui::ModulationPopup& selectPopup(editor::EditorController& controller, editor::EditorView& view,
                                 const std::string& source, const std::string& destination, bool fromSource)
{
    controller.parts()->panelAction(ui::CloseOverlay {});
    if (fromSource)
        controller.parts()->panelAction(ui::OpenModulation { { ui::FocusArea::Workspace, "workspace.expression.dot.0" },
            ui::ModulationSourceId { ui::ModulatorKind::Expression, 0, 0 } });
    else
        controller.parts()->panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Amp Envelope Level" } });
    auto& popup = currentPopup(view);
    const auto index = route(controller, source, destination);
    const auto& stored = controller.session().document()->connections();
    int shown = 0;
    for (std::size_t item = 0; item < index; ++item)
        if (fromSource ? stored[item].source == source : stored[item].destination == destination)
            ++shown;
    REQUIRE(shown < static_cast<int>(popup.model().rows.size()));
    if (popup.editedCurve() != shown)
        popup.editButton(shown).onClick();
    REQUIRE(popup.editedCurve() == shown);
    REQUIRE(popup.curveEditor().isVisible());
    REQUIRE(popup.importCurveButton().isVisible());
    REQUIRE(popup.importCurveButton().isEnabled());
    return currentPopup(view);
}

std::string routeBytes(const editor::EditorController& controller, std::size_t index)
{
    const auto& document = *controller.session().document();
    const auto span = document.connections()[index].span;
    return document.bytes()->substr(span.start, span.end - span.start);
}

std::string outsideRoute(const editor::EditorController& controller, std::size_t index)
{
    const auto& document = *controller.session().document();
    const auto span = document.connections()[index].span;
    return document.bytes()->substr(0, span.start) + "<selected-route/>" + document.bytes()->substr(span.end);
}
} // namespace

TEST_CASE("Transfer curve file: selected routes in the matrix and both pop-ups")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto profile : { ui::ShellProfile::Desktop, ui::ShellProfile::Plugin })
    {
        CAPTURE(static_cast<int>(profile));
        Engine engine;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::FileRequest request {};
        std::function<void(std::optional<std::filesystem::path>)> chooser;
        platform.chooseFile = [&](editor::FileRequest value, std::function<void(std::optional<std::filesystem::path>)> done)
        {
            request = value;
            chooser = std::move(done);
        };
        std::vector<std::string> messages;
        editor::EditorView view;
        editor::EditorController controller(engine, platform);
        const auto root = std::filesystem::current_path();
        const auto id = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        const auto presetPath = root / ("transfer-route-" + id + ".equatorpreset");
        const std::string marker = "<UNKNOWN_ROUTE_TEST keep=\"yes\"/>";
        auto presetBytes = *controller.session().document()->bytes();
        const auto close = presetBytes.find("</EQUATOR_PRESET>");
        REQUIRE(close != std::string::npos);
        presetBytes.insert(close, marker + "\n");
        write(presetPath, presetBytes);
        CHECK(read(presetPath) == presetBytes);
        const auto opened = controller.session().open(presetPath);
        REQUIRE_MESSAGE(opened.ok, diagnosticText(opened));
        controller.wiring().documentReplaced();
        controller.attach(view);
        view.shell().setSize(1461, 972);
        controller.showPage(ui::EditorTab::Synth);
        auto& parts = *controller.parts();
        parts.showMessage = [&](const std::string& message) { messages.push_back(message); };
        const auto source = "Strike 1:0";
        const auto destination = "Amp Envelope:4";
        const auto target = route(controller, source, destination);
        const auto other = route(controller, "Glidetracking:0", "Source 1:1");
        const auto original = *controller.session().document()->bytes();
        const auto originalWeight = controller.session().document()->connections()[target].weight.value;
        const auto otherWeight = controller.session().document()->connections()[other].weight.value;
        const auto originalOutside = outsideRoute(controller, target);
        const auto path = root / ("transfer-curve-" + id + ".equatorcurve");
        std::filesystem::remove(path);
        const std::string input = "<EQUATOR_CURVE_PRESET category=\"Transfer Curve\" uuid=\"synthetic\" version=\"2.0.11\">"
            "<NODE x=\"0\" y=\"0.25\" coef=\"0.5\"/><NODE x=\"0.5\" y=\"0.75\" coef=\"-0.5\"/>"
            "<NODE x=\"1\" y=\"1\" coef=\"0.25\"/></EQUATOR_CURVE_PRESET>";
        write(path, input);
        const auto import = [&](ui::IconButton& button)
        {
            REQUIRE_FALSE(chooser);
            messages.clear();
            REQUIRE(button.isVisible());
            REQUIRE(button.isEnabled());
            button.press();
            const auto chooserDiagnostic = "No import chooser for " + button.model().id.toStdString() + ": "
                + (messages.empty() ? "no editor message" : messages.back());
            REQUIRE_MESSAGE(chooser, chooserDiagnostic);
            CHECK(request == editor::FileRequest::ImportRouteCurve);
            std::exchange(chooser, {})(path);
        };
        selectMatrix(controller, view, target);
        import(matrixButton(view, "workspace.matrix.curve.import"));
        REQUIRE(controller.session().document()->connections()[target].nodes.size() == 3);
        CHECK(controller.session().document()->connections()[target].source == source);
        CHECK(controller.session().document()->connections()[target].destination == destination);
        CHECK(controller.session().document()->connections()[target].weight.value == originalWeight);
        const auto changed = *controller.session().document()->bytes();
        CHECK(changed != original);
        CHECK(outsideRoute(controller, target) == originalOutside);
        CHECK(changed.find(marker) != std::string::npos);
        REQUIRE(controller.session().document()->connections()[target].nodes[1].coef);
        REQUIRE(controller.session().document()->connections()[target].nodes[2].coef);
        CHECK(controller.session().document()->connections()[target].nodes[1].coef->value == "-0.5");
        CHECK(controller.session().document()->connections()[target].nodes[2].coef->value == "0.25");

        selectPopup(controller, view, source, destination, true);
        const auto base = path.parent_path() / path.stem();
        messages.clear();
        currentPopup(view).exportCurveButton().press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(base);
        CHECK(read(path) == input);
        CHECK_FALSE(std::filesystem::exists(base));
        CHECK_FALSE(messages.empty());
        std::filesystem::remove(path);
        messages.clear();
        currentPopup(view).exportCurveButton().press();
        REQUIRE(chooser);
        write(path, "created while the chooser was open");
        std::exchange(chooser, {})(base);
        CHECK(read(path) == "created while the chooser was open");
        CHECK_FALSE(std::filesystem::exists(base));
        CHECK_FALSE(messages.empty());
        messages.clear();
        std::filesystem::remove(path);
        currentPopup(view).exportCurveButton().press();
        REQUIRE(chooser);
        CHECK(request == editor::FileRequest::ExportRouteCurve);
        std::exchange(chooser, {})(path);
        CHECK(messages.empty());
        const auto exported = read(path);
        const auto file = preset::parseCurveFile(exported);
        REQUIRE(file.valid());
        REQUIRE(file.category);
        CHECK(file.category->value == "Transfer Curve");
        CHECK(exported.find("version=\"2.0.11\"") != std::string::npos);
        CHECK(exported.find("uuid=\"") != std::string::npos);
        REQUIRE(file.nodes.size() == 3);
        REQUIRE(file.nodes[0].coef);
        REQUIRE(file.nodes[1].coef);
        CHECK(file.nodes[0].coef->value == "0.5");
        CHECK(file.nodes[1].coef->value == "-0.5");
        CHECK(exported.find("source=") == std::string::npos);
        CHECK(exported.find("dest=") == std::string::npos);
        CHECK(exported.find("weight=") == std::string::npos);
        CHECK(*controller.session().document()->bytes() == changed);

        selectMatrix(controller, view, other);
        const auto otherOutside = outsideRoute(controller, other);
        const auto sourceRoute = routeBytes(controller, target);
        matrixButton(view, "workspace.matrix.curve.export").press();
        REQUIRE(chooser);
        CHECK(request == editor::FileRequest::ExportRouteCurve);
        std::exchange(chooser, {})(std::nullopt);
        import(matrixButton(view, "workspace.matrix.curve.import"));
        CHECK(routeBytes(controller, target) == sourceRoute);
        CHECK(outsideRoute(controller, other) == otherOutside);
        CHECK(controller.session().document()->connections()[other].weight.value == otherWeight);
        REQUIRE(controller.session().document()->connections()[other].nodes.size() == 3);
        CHECK(controller.session().document()->connections()[other].nodes[1].y.value == "0.75");

        selectPopup(controller, view, source, destination, true);
        import(currentPopup(view).importCurveButton());
        const auto crossRoute = *controller.session().document()->bytes();
        currentPopup(view).importCurveButton().press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(std::nullopt);
        CHECK(*controller.session().document()->bytes() == crossRoute);
        currentPopup(view).exportCurveButton().press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(std::nullopt);
        CHECK(read(path) == exported);
        write(path, "<WRONG/>");
        messages.clear();
        currentPopup(view).importCurveButton().press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(path);
        CHECK(*controller.session().document()->bytes() == crossRoute);
        CHECK_FALSE(messages.empty());

        selectPopup(controller, view, source, destination, false);
        messages.clear();
        currentPopup(view).importCurveButton().press();
        REQUIRE(chooser);
        write(path, input);
        controller.wiring().connectionWeight(target, controller.session().revision(), 0.6);
        const auto stale = *controller.session().document()->bytes();
        messages.clear();
        std::exchange(chooser, {})(path);
        CHECK(*controller.session().document()->bytes() == stale);
        REQUIRE_FALSE(messages.empty());
        CHECK(messages.back() == "The selected route changed. Select it again.");
        selectPopup(controller, view, source, destination, false);
        import(currentPopup(view).importCurveButton());
        CHECK(controller.session().document()->connections()[target].weight.value != originalWeight);
        const auto targetBytes = routeBytes(controller, target);
        const auto all = *controller.session().document()->bytes();
        CHECK(all.find(targetBytes) != std::string::npos);
        CHECK(all.find(marker) != std::string::npos);
        controller.detach();
        std::filesystem::remove(path);
        std::filesystem::remove(presetPath);
    }
}

TEST_CASE("Transfer curve file: same-line nodes export once and import validates the actual point count")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Engine engine;
    editor::EditorPlatform platform;
    std::function<void(std::optional<std::filesystem::path>)> chooser;
    platform.chooseFile = [&](editor::FileRequest, std::function<void(std::optional<std::filesystem::path>)> done)
    {
        chooser = std::move(done);
    };
    std::vector<std::string> messages;
    editor::EditorView view;
    editor::EditorController controller(engine, platform);
    const auto root = std::filesystem::current_path();
    const auto id = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto presetPath = root / ("transfer-same-line-" + id + ".equatorpreset");
    const auto filePath = root / ("transfer-same-line-" + id + ".equatorcurve");
    const auto importPath = root / ("transfer-same-line-import-" + id + ".equatorcurve");
    auto bytes = *controller.session().document()->bytes();
    const auto target = route(controller, "Strike 1:0", "Amp Envelope:4");
    const auto& nodes = controller.session().document()->connections()[target].nodes;
    const auto start = nodes.front().span.start;
    const auto end = nodes.back().span.end;
    const auto newline = bytes.find('\n', start);
    const auto lineEnd = newline != std::string::npos && newline > 0 && bytes[newline - 1] == '\r' ? "\r\n" : "\n";
    const std::string joined = "        <NODE x=\"0\" y=\"0\" coef=\"0.5\"/>"
        "<NODE x=\"0.5\" y=\"0.75\" coef=\"-0.5\"/><NODE x=\"1\" y=\"1\"/>" + std::string(lineEnd);
    bytes.replace(start, end - start, joined);
    write(presetPath, bytes);
    const auto opened = controller.session().open(presetPath);
    REQUIRE_MESSAGE(opened.ok, diagnosticText(opened));
    controller.wiring().documentReplaced();
    controller.attach(view);
    view.shell().setSize(1461, 972);
    controller.showPage(ui::EditorTab::Synth);
    controller.parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };

    selectMatrix(controller, view, target);
    CHECK(matrixButton(view, "workspace.matrix.curve.import").isEnabled());
    selectPopup(controller, view, "Strike 1:0", "Amp Envelope:4", true);
    CHECK(currentPopup(view).importCurveButton().isEnabled());
    currentPopup(view).exportCurveButton().press();
    REQUIRE(chooser);
    std::exchange(chooser, {})(filePath);
    const auto file = preset::parseCurveFile(read(filePath));
    REQUIRE(file.valid());
    REQUIRE(file.nodes.size() == 3);
    CHECK(file.nodes[0].x.value == "0");
    CHECK(file.nodes[1].x.value == "0.5");
    CHECK(file.nodes[2].x.value == "1");
    REQUIRE(file.nodes[0].coef);
    CHECK(file.nodes[0].coef->value == "0.5");
    CHECK_FALSE(file.nodes[2].coef);

    const auto outside = outsideRoute(controller, target);
    const auto originalWeight = controller.session().document()->connections()[target].weight.value;
    write(importPath, "<EQUATOR_CURVE_PRESET><NODE x=\"0\" y=\"0.25\" coef=\"0.5\"/>"
        "<NODE x=\"0.5\" y=\"0.75\" coef=\"-0.5\"/><NODE x=\"1\" y=\"1\"/></EQUATOR_CURVE_PRESET>");
    currentPopup(view).importCurveButton().press();
    REQUIRE(chooser);
    std::exchange(chooser, {})(importPath);
    CHECK(controller.session().document()->connections()[target].nodes[0].y.value == "0.25");
    CHECK(controller.session().document()->connections()[target].weight.value == originalWeight);
    CHECK(outsideRoute(controller, target) == outside);
    const auto changed = *controller.session().document()->bytes();

    write(importPath, "<EQUATOR_CURVE_PRESET><NODE x=\"0\" y=\"0\"/><NODE x=\"1\" y=\"1\"/></EQUATOR_CURVE_PRESET>");
    messages.clear();
    currentPopup(view).importCurveButton().press();
    REQUIRE(chooser);
    std::exchange(chooser, {})(importPath);
    CHECK(*controller.session().document()->bytes() == changed);
    CHECK_FALSE(messages.empty());
    controller.detach();
    std::filesystem::remove(presetPath);
    std::filesystem::remove(filePath);
    std::filesystem::remove(importPath);
}
