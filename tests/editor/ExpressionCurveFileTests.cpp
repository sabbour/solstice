#include "EditorController.h"
#include "EditorView.h"
#include "CurveFile.h"
#include "registrations/EditorRegistration.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
namespace editor = solstice::editor;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class ExpressionFileEngine final : public editor::EditorEngine
{
public:
    editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(std::function<void(const editor::EngineStatus&)>) override {}
    editor::CommitResult applyPreset(editor::DocumentCommit, std::vector<std::string> fields, bool) override
    {
        edits.push_back(std::move(fields));
        return {};
    }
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
    std::optional<std::uint64_t> documentRevision() const noexcept override { return liveRevision; }
    std::vector<std::vector<std::string>> edits;
    std::optional<std::uint64_t> liveRevision { 1 };
};

std::string read(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream output(path, std::ios::binary);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(output.good());
}

ui::IconButton& icon(editor::EditorView& view, const std::string& id)
{
    auto* button = dynamic_cast<ui::IconButton*>(view.workspace().findControl(id));
    REQUIRE(button != nullptr);
    return *button;
}

void square(editor::EditorView& view, int dimension, int instance)
{
    auto* button = dynamic_cast<juce::Button*>(view.workspace().findControl(
        "workspace.expression." + juce::String(dimension) + ".curve." + juce::String(instance + 1)));
    REQUIRE(button != nullptr);
    REQUIRE(button->isEnabled());
    button->onClick();
}

const preset::ExpressionCurve& curve(const preset::PresetDocument& document, const std::string& name)
{
    const auto& curves = document.expressionCurves();
    const auto found = std::find_if(curves.begin(), curves.end(),
        [&](const auto& item) { return item.name == name; });
    REQUIRE(found != curves.end());
    return *found;
}

std::string outside(const preset::PresetDocument& document, const std::string& name)
{
    const auto span = curve(document, name).span;
    return document.bytes()->substr(0, span.start) + "<selected/>" + document.bytes()->substr(span.end);
}

std::string fileText(const std::string& nodes, const std::string& category = "5D")
{
    return "<EQUATOR_CURVE_PRESET category='" + category + "' version='2.0.11'>" + nodes
        + "</EQUATOR_CURVE_PRESET>";
}

std::string markerPreset(const std::string& bytes)
{
    const auto close = bytes.find("</EQUATOR_PRESET>");
    REQUIRE(close != std::string::npos);
    auto result = bytes;
    result.insert(close, "<UNKNOWN_EXPRESSION_TEST keep=\"yes\"/>\r\n");
    return result;
}

struct TestCleanup
{
    editor::EditorController& controller;
    std::vector<std::filesystem::path> paths;

    std::filesystem::path path(const std::string& name)
    {
        const auto id = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        paths.push_back(std::filesystem::current_path() / ("expression-editor-" + id + "-" + name));
        return paths.back();
    }

    ~TestCleanup()
    {
        controller.detach();
        for (const auto& path : paths)
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    }
};
} // namespace

TEST_CASE("Expression curve file: selected slots, atomic save and stale chooser in both profiles")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto profile : { ui::ShellProfile::Desktop, ui::ShellProfile::Plugin })
    {
        CAPTURE(static_cast<int>(profile));
        ExpressionFileEngine engine;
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
        editor::EditorController controller(engine, platform);
        editor::EditorView view;
        TestCleanup cleanup { controller, {} };
        const auto presetPath = cleanup.path("preset.equatorpreset");
        write(presetPath, markerPreset(*controller.session().document()->bytes()));
        REQUIRE(controller.session().open(presetPath).ok);
        controller.wiring().documentReplaced();
        controller.attach(view);
        view.shell().setSize(1461, 972);
        controller.showPage(ui::EditorTab::Synth);
        controller.parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };
        auto& load = icon(view, "workspace.expression.load.0");
        auto& save = icon(view, "workspace.expression.save.0");
        CHECK(load.isEnabled());
        CHECK(save.isEnabled());
        auto model = view.workspace().model();
        model.structure.modulation.readOnly = true;
        view.workspace().setModel(model);
        CHECK(save.isEnabled());
        controller.refresh();

        const auto path = cleanup.path("curve.equatorcurve");
        const auto base = path.parent_path() / path.stem();
        const auto initial = *controller.session().document()->bytes();
        save.press();
        REQUIRE(chooser);
        CHECK(request == editor::FileRequest::SaveExpressionCurve);
        std::exchange(chooser, {})(base);
        CHECK(std::filesystem::exists(path));
        CHECK_FALSE(std::filesystem::exists(base));
        CHECK(*controller.session().document()->bytes() == initial);
        const auto empty = preset::parseCurveFile(read(path));
        REQUIRE(empty.valid());
        REQUIRE(empty.category);
        REQUIRE(empty.version);
        CHECK(empty.category->value == "5D");
        CHECK(empty.version->value == "2.0.11");
        CHECK(empty.nodes.empty());

        const std::string input = fileText(
            "<NODE x='0' y='0' coef='-0.375'/><NODE x='1' y='1'/>");
        write(path, input);
        load.press();
        REQUIRE(chooser);
        CHECK(request == editor::FileRequest::LoadExpressionCurve);
        std::exchange(chooser, {})(path);
        const auto& strike = curve(*controller.session().document(), "STRIKE0");
        REQUIRE(strike.points.size() == 2);
        REQUIRE(strike.points[0].coef);
        CHECK(strike.points[0].coef->value == "-0.375");
        CHECK(*controller.session().document()->bytes() != initial);
        CHECK(controller.session().document()->bytes()->find("<UNKNOWN_EXPRESSION_TEST") != std::string::npos);
        CHECK(std::any_of(engine.edits.begin(), engine.edits.end(), [](const auto& fields) {
            return std::find(fields.begin(), fields.end(), "STRIKE0.curve.replace") != fields.end();
        }));
        const auto afterStrike = *controller.session().document()->bytes();
        const auto revision = controller.session().revision();
        load.press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(path);
        CHECK(*controller.session().document()->bytes() == afterStrike);
        CHECK(controller.session().revision() == revision);

        save.press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(path);
        CHECK(read(path) == input);
        CHECK_FALSE(messages.empty());
        const auto destination = cleanup.path("race.equatorcurve");
        save.press();
        REQUIRE(chooser);
        write(destination, "created during chooser");
        std::exchange(chooser, {})(destination);
        CHECK(read(destination) == "created during chooser");
        const auto canceled = cleanup.path("canceled.equatorcurve");
        save.press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(std::nullopt);
        CHECK_FALSE(std::filesystem::exists(canceled));
        CHECK(*controller.session().document()->bytes() == afterStrike);

        auto& glideLoad = icon(view, "workspace.expression.load.1");
        CHECK(glideLoad.isEnabled());
        const auto glideOutside = outside(*controller.session().document(), "GLIDE0");
        glideLoad.press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(path);
        const auto& glide = curve(*controller.session().document(), "GLIDE0");
        REQUIRE(glide.points.size() == 3);
        CHECK(glide.points[0].x.value == "-1.0");
        REQUIRE(glide.points[0].coef);
        REQUIRE(glide.points[1].coef);
        CHECK(glide.points[0].coef->value == "-0.375");
        CHECK(glide.points[1].coef->value == "0.0");
        CHECK(outside(*controller.session().document(), "GLIDE0") == glideOutside);
        CHECK(curve(*controller.session().document(), "STRIKE0").points[0].coef->value == "-0.375");

        const auto beforeInvalid = *controller.session().document()->bytes();
        const auto invalid = cleanup.path("invalid.equatorcurve");
        for (const auto& text : { std::string("<WRONG/>"),
             fileText("<NODE x='0' y='0'/><NODE x='1' y='1'/>", "Transfer Curve"),
             fileText("<NODE x='0' y='0.25' coef='0.5'/><NODE x='1' y='1'/>") })
        {
            write(invalid, text);
            glideLoad.press();
            REQUIRE(chooser);
            std::exchange(chooser, {})(invalid);
            CHECK(*controller.session().document()->bytes() == beforeInvalid);
        }
        glideLoad.press();
        REQUIRE(chooser);
        std::exchange(chooser, {})(std::nullopt);
        CHECK(*controller.session().document()->bytes() == beforeInvalid);
        glideLoad.press();
        REQUIRE(chooser);
        REQUIRE(controller.wiring().control({ "Source 1 Level", ui::ControlGesture::Commit, 0.3 }).changed);
        controller.refresh();
        const auto stale = *controller.session().document()->bytes();
        messages.clear();
        write(invalid, input);
        std::exchange(chooser, {})(invalid);
        CHECK(*controller.session().document()->bytes() == stale);
        REQUIRE_FALSE(messages.empty());
        CHECK(messages.back() == "The selected curve changed. Select it again.");

        icon(view, "workspace.expression.save.0").press();
        REQUIRE(chooser);
        const auto staleSave = cleanup.path("stale.equatorcurve");
        REQUIRE(controller.wiring().control({ "Source 1 Level", ui::ControlGesture::Commit, 0.4 }).changed);
        controller.refresh();
        const auto staleSession = *controller.session().document()->bytes();
        messages.clear();
        std::exchange(chooser, {})(staleSave);
        CHECK_FALSE(std::filesystem::exists(staleSave));
        CHECK(*controller.session().document()->bytes() == staleSession);
        REQUIRE_FALSE(messages.empty());
        CHECK(messages.back() == "The selected curve changed. Select it again.");
        CHECK_FALSE(engine.edits.empty());

        icon(view, "workspace.expression.save.0").press();
        REQUIRE(chooser);
        const auto liveStale = cleanup.path("live-stale.equatorcurve");
        ++*engine.liveRevision;
        const auto beforeLive = *controller.session().document()->bytes();
        messages.clear();
        std::exchange(chooser, {})(liveStale);
        CHECK_FALSE(std::filesystem::exists(liveStale));
        CHECK(*controller.session().document()->bytes() == beforeLive);
        REQUIRE_FALSE(messages.empty());
        CHECK(messages.back() == "The selected curve changed. Select it again.");
    }
}

TEST_CASE("Expression curve file: captured lane and locked import stay separate")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto profile : { ui::ShellProfile::Desktop, ui::ShellProfile::Plugin })
    {
        CAPTURE(static_cast<int>(profile));
        ExpressionFileEngine engine;
        editor::EditorPlatform platform;
        platform.profile = profile;
        std::function<void(std::optional<std::filesystem::path>)> chooser;
        platform.chooseFile = [&](editor::FileRequest, std::function<void(std::optional<std::filesystem::path>)> done)
        { chooser = std::move(done); };
        std::vector<std::string> messages;
        editor::EditorController controller(engine, platform);
        editor::EditorView view;
        TestCleanup cleanup { controller, {} };
        controller.attach(view);
        view.shell().setSize(1461, 972);
        controller.showPage(ui::EditorTab::Synth);
        controller.parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };
        const auto path = cleanup.path("lane.equatorcurve");
        write(path, fileText("<NODE x='0' y='0.25'/><NODE x='1' y='0.75'/>"));
        square(view, 0, 1);
        icon(view, "workspace.expression.load.0").press();
        REQUIRE(chooser);
        square(view, 0, 2);
        std::exchange(chooser, {})(path);
        CHECK(curve(*controller.session().document(), "STRIKE1").points[0].y.value == "0.25");
        CHECK(curve(*controller.session().document(), "STRIKE2").points.empty());
        const auto action = ui::ExpressionCurveFileAction { ui::ExpressionCurveFileOperation::Load,
            "STRIKE2", controller.session().revision(), controller.session().documentGeneration() };
        CHECK(controller.wiring().selectedExpressionCurve(action));
        CHECK(curve(*controller.session().document(), "STRIKE1").points[1].y.value == "0.75");

        auto locked = *controller.session().document()->bytes();
        const auto version = locked.find("version=\"2.0.11\"");
        REQUIRE(version != std::string::npos);
        locked.replace(version, std::string("version=\"2.0.11\"").size(), "version=\"1.9.0\"");
        const auto parsed = preset::parse(std::move(locked));
        REQUIRE(parsed.document);
        REQUIRE(controller.session().restoreDocument(
            parsed.document, std::nullopt, editor::PresetSource::Draft, {}).ok);
        controller.documentReplaced();
        REQUIRE_FALSE(controller.session().editable());
        CHECK_FALSE(icon(view, "workspace.expression.load.0").isEnabled());
        CHECK_FALSE(icon(view, "workspace.expression.save.0").isEnabled());
        icon(view, "workspace.expression.save.0").press();
        CHECK_FALSE(chooser);
        const auto saveAction = ui::ExpressionCurveFileAction { ui::ExpressionCurveFileOperation::Save,
            "STRIKE2", controller.session().revision(), controller.session().documentGeneration() };
        controller.parts()->panelAction(saveAction);
        CHECK_FALSE(chooser);
        REQUIRE_FALSE(messages.empty());
        CHECK(messages.back() == "The selected curve cannot be saved.");
        const auto before = *controller.session().document()->bytes();
        const auto lockedAction = ui::ExpressionCurveFileAction { ui::ExpressionCurveFileOperation::Load,
            "STRIKE2", controller.session().revision(), controller.session().documentGeneration() };
        CHECK(controller.wiring().selectedExpressionCurve(lockedAction));
        const auto result = controller.wiring().importExpressionCurve(lockedAction, read(path));
        CHECK_FALSE(result.ok());
        CHECK(*controller.session().document()->bytes() == before);
    }
}
