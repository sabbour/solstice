#include "PresetWiring.h"

#include "LiveAudio.h"
#include "LiveCurveMarkers.h"
#include "PresetHistory.h"
#include "RuntimePreset.h"
#include "StructureProjection.h"
#include "WavetableCatalog.h"
#include "panels/ModulationPopup.h"
#include "panels/SchemaControls.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace editor = solstice::editor;
namespace host = solstice::host;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "preset-wiring-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

std::string parameter(
    const preset::PresetDocument& document,
    const std::string& id)
{
    const auto found = std::find_if(
        document.parameters().begin(),
        document.parameters().end(),
        [&id](const preset::ParameterRecord& field)
        { return field.id == id; });
    REQUIRE(found != document.parameters().end());
    return found->value.value;
}

class TestEditorEngine final : public editor::EditorEngine
{
public:
    TestEditorEngine(
        int& reloads,
        int& macroCalls,
        std::uint64_t& generation,
        std::vector<host::PresetReadbackField>& lastFields,
        bool& preserveLive)
        : reloads_(reloads),
          macroCalls_(macroCalls),
          generation_(generation),
          fields_(lastFields),
          preserveLive_(preserveLive)
    {
    }

    editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(
        std::function<void(const editor::EngineStatus&)>) override {}
    editor::CommitResult applyPreset(
        editor::DocumentCommit commit,
        std::vector<std::string> changedFields,
        const bool keepLiveValues) override
    {
        ++reloads_;
        fields_ = app::presetReadbackFields(
            *commit.document, changedFields);
        preserveLive_ = keepLiveValues;
        return {};
    }
    void retry() override {}
    ui::LiveMacros liveMacros() const override { return {}; }
    editor::CommitResult setPerformance(
        const editor::PerformanceControl,
        const double value,
        const editor::GestureEdge) override
    {
        ++macroCalls_;
        return {
            value >= 0.0 && value <= 1.0,
            value >= 0.0 && value <= 1.0
                ? std::string {}
                : "The live macro value is invalid."
        };
    }
    editor::CommitResult pianoGesture(
        const ui::PianoGestureAction&) override { return {}; }
    void resetNotes() override {}
    editor::EngineFeedback feedback() const override { return {}; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    editor::MpeLayout mpe() const override { return {}; }
    editor::CommitResult setMpe(
        const editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override
    {
        return generation_;
    }

private:
    int& reloads_;
    int& macroCalls_;
    std::uint64_t& generation_;
    std::vector<host::PresetReadbackField>& fields_;
    bool& preserveLive_;
};

std::unique_ptr<editor::EditorEngine> testHost(
    int& reloads,
    int& macroCalls,
    std::uint64_t& generation,
    std::vector<host::PresetReadbackField>& lastFields,
    bool& preserveLive)
{
    return std::make_unique<TestEditorEngine>(
        reloads, macroCalls, generation, lastFields, preserveLive);
}

// A native synth engine that keeps each document the editor sends.
class NativeEditorEngine final : public editor::EditorEngine
{
public:
    explicit NativeEditorEngine(std::vector<std::shared_ptr<const preset::PresetDocument>>& sent)
        : sent_(sent)
    {
    }

    bool native { true };

    editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(std::function<void(const editor::EngineStatus&)>) override {}
    editor::CommitResult applyPreset(editor::DocumentCommit commit, std::vector<std::string>, bool) override
    {
        sent_.push_back(commit.document);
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
    bool nativeAudio() const override { return native; }
    bool livePreview() const override { return native; }

private:
    std::vector<std::shared_ptr<const preset::PresetDocument>>& sent_;
};

} // namespace

TEST_CASE("native previews reach the engine at once and a cancel sends the stored bytes again")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    const auto before = *session.document()->bytes();
    const auto stored = parameter(*session.document(), "Source 1 Level");

    for (const auto value : { 0.25, 0.5, 0.75 })
        CHECK(wiring.control({ "Source 1 Level", ui::ControlGesture::Preview, value }).ok());
    REQUIRE(sent.size() == 3);
    CHECK(parameter(*sent.back(), "Source 1 Level") != stored);
    CHECK(parameter(*sent.front(), "Source 1 Level") != parameter(*sent.back(), "Source 1 Level"));
    CHECK(*session.document()->bytes() == before);
    CHECK_FALSE(session.unsaved());

    CHECK(wiring.control({ "Source 1 Level", ui::ControlGesture::Cancel, 0.75 }).ok());
    REQUIRE(sent.size() == 4);
    CHECK(*sent.back()->bytes() == before);

    // A drag that ends on the stored value stores nothing, but the engine gets the stored bytes again.
    CHECK(wiring.control({ "Source 1 Level", ui::ControlGesture::Preview, 0.75 }).ok());
    CHECK_FALSE(wiring.control({ "Source 1 Level", ui::ControlGesture::Commit, std::stod(stored) }).changed);
    REQUIRE(sent.size() == 6);
    CHECK(*sent.back()->bytes() == before);

    CHECK(wiring.control({ "Source 1 Level", ui::ControlGesture::Preview, 0.75 }).ok());
    REQUIRE(wiring.control({ "Source 1 Level", ui::ControlGesture::Commit, 0.75 }).changed);
    REQUIRE(sent.size() == 8);
    CHECK(*sent.back()->bytes() == *session.document()->bytes());
}

TEST_CASE("each field that the native synth cannot play is disabled with a reason")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    auto engine = std::make_unique<NativeEditorEngine>(sent);
    auto& native = *engine;
    native.native = false;
    app::PresetWiring wiring(session, editor, std::move(engine));
    for (const auto& [id, field] : editor.values)
        CHECK_MESSAGE(! field.presetLocked, id.toStdString());

    native.native = true;
    REQUIRE(wiring.syncAudioEngine());
    CHECK_FALSE(wiring.syncAudioEngine());
    const auto heard = solstice::synth::runtimePresetParameterIds(*session.document());
    std::size_t enabled = 0;
    std::size_t disabled = 0;
    for (const auto& [id, field] : editor.values)
    {
        if (! field.present)
            continue;
        const bool reaches = std::binary_search(heard.begin(), heard.end(), id.toStdString());
        // An active control must change the native sound. A disabled one must say why.
        CHECK_MESSAGE(field.presetLocked != reaches, id.toStdString());
        if (reaches)
        {
            ++enabled;
            continue;
        }
        ++disabled;
        const auto unsupported = std::any_of(field.notices.begin(), field.notices.end(),
            [](const ui::HelpNotice& notice) { return notice.kind == ui::HelpNoticeKind::Unsupported; });
        CHECK_MESSAGE(unsupported, id.toStdString());
    }
    for (const auto* id : { "Source 1 Level", "Source 1 Type", "Effect 1 Type" })
    {
        const auto found = editor.values.find(id);
        REQUIRE_MESSAGE(found != editor.values.end(), id);
        CHECK_MESSAGE(! found->second.presetLocked, id);
    }
    CHECK(enabled > 0);
    CHECK(disabled > 0);
    const auto locked = [&](const char* id)
    {
        const auto found = editor.values.find(id);
        REQUIRE_MESSAGE(found != editor.values.end(), id);
        return found->second.presetLocked;
    };
    // A modulator lane without a route still has a native implementation, so a new route can use it.
    const std::array<const char*, 5> lanes {
        "Math 1 Mode", "Math 4 Lag Amount", "LFO 1 Frequency", "LFO 1 BPM Sync Enabled", "LFO 5 Wave Shape" };
    for (const auto* id : lanes)
        CHECK_MESSAGE(! locked(id), id);
    // The native engine plays the global mono controls.
    CHECK_FALSE(locked("Voice Mode"));
    CHECK_FALSE(locked("Portamento Duration"));
    CHECK_FALSE(locked("Portamento Sync"));
    CHECK_FALSE(locked("Effect Modulation Mode"));

    // A route changes compiler reads but not parameter names. The same fields stay editable with and without it.
    REQUIRE(wiring.setConnection("Math 1:0", "Source 1:0", 1.0).changed);
    CHECK(solstice::synth::runtimePresetParameterIds(*session.document()) == heard);
    for (const auto* id : lanes)
        CHECK_MESSAGE(! locked(id), id);
    CHECK_FALSE(locked("Voice Mode"));
    CHECK_FALSE(locked("Portamento Duration"));
    CHECK_FALSE(locked("Portamento Sync"));
    CHECK_FALSE(locked("Effect Modulation Mode"));
    const auto route = wiring.findConnection("Math 1:0", "Source 1:0");
    REQUIRE(route);
    REQUIRE(wiring.removeConnection(*route, wiring.documentGeneration()).changed);
    CHECK(! locked("Math 1 Mode"));
    REQUIRE(wiring.control({ "Math 1 Mode", ui::ControlGesture::Commit, 2.0 }).changed);
    CHECK(parameter(*session.document(), "Math 1 Mode") == "2.0");

    native.native = false;
    REQUIRE(wiring.syncAudioEngine());
    for (const auto& [id, field] : editor.values)
        CHECK_MESSAGE(! field.presetLocked, id.toStdString());
}

TEST_CASE("every advertised modulation source has native preset route text")
{
    for (const auto& category : ui::modulationSourceCategories())
        for (const auto& source : category.instances)
            CHECK_MESSAGE(app::routeSourceText(source).has_value(),
                          ui::modulationSourceName(source).toStdString());

    CHECK(app::routeSourceText({ ui::ModulatorKind::Expression, 2 }) == "Slide 1:0");
    CHECK(app::routeSourceText({ ui::ModulatorKind::Macro, 4 }) == "Macro:4");
    CHECK(app::routeSourceText({ ui::ModulatorKind::Random, 3 }) == "Note On Randomise 4:0");
    CHECK(app::routeSourceText({ ui::ModulatorKind::FlipFlop, 0 }) == "Note On Flip Flop 1:0");
    CHECK(app::routeSourceText({ ui::ModulatorKind::Keytracking, 3 }) == "Keytracking 4:0");
    CHECK_FALSE(app::routeSourceText({ ui::ModulatorKind::FlipFlop, 1 }).has_value());
    CHECK_FALSE(app::routeSourceText({ ui::ModulatorKind::Keytracking, 4 }).has_value());
}

TEST_CASE("previews make one edit and one reload while an unchanged commit reloads nothing")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));
    const auto before = *session.document()->bytes();

    for (int index = 0; index < 20; ++index)
        CHECK(wiring.control({
            "Source 1 Level",
            ui::ControlGesture::Preview,
            0.5 + index * 0.001
        }).changed == false);
    CHECK(*session.document()->bytes() == before);
    CHECK_FALSE(session.unsaved());
    CHECK(reloads == 0);

    REQUIRE(wiring.control({
        "Source 1 Level",
        ui::ControlGesture::Commit,
        0.5
    }).changed);
    CHECK(reloads == 1);
    CHECK(preserve);
    REQUIRE(fields.size() == 1);
    CHECK(fields.front().id
          == "PARAM.Source 1 Level.value");
    CHECK(session.unsaved());

    CHECK_FALSE(wiring.control({
        "Source 1 Level",
        ui::ControlGesture::Commit,
        0.5
    }).changed);
    CHECK(reloads == 1);
}

TEST_CASE("a Unison edit sends the Studio Player read scale")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    REQUIRE(wiring.control({
        "Source 1 Wavetable Unison",
        ui::ControlGesture::Commit,
        1.0
    }).changed);
    REQUIRE(fields.size() == 1);
    CHECK(fields.front().id
          == "PARAM.Source 1 Wavetable Unison.value");
    CHECK(fields.front().rawValue == "1.0");
    CHECK(fields.front().scale == doctest::Approx(4.0 / 9.0));
}

TEST_CASE("a Unison route weight sends the Studio Player read scale")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto connectionIndex =
        session.document()->connections().size();
    const auto endMatrix = bytes.find("</MODMATRIX>");
    REQUIRE(endMatrix != std::string::npos);
    bytes.insert(
        endMatrix,
        "    <CONNECTION source=\"Amp Envelope:0\" "
        "dest=\"Source 1:7\" weight=\"0.9\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());
    const auto plan = preset::planModMatrixWeight(
        *parsed.document, connectionIndex, "0.8");
    REQUIRE(plan.valid());

    const auto fields =
        app::presetReadbackFields(*parsed.document, plan);
    REQUIRE(fields.size() == 1);
    CHECK(fields.front().id
          == "MODMATRIX.connection."
              + std::to_string(connectionIndex) + ".weight");
    CHECK(fields.front().rawValue == "0.8");
    CHECK(fields.front().scale == doctest::Approx(4.0 / 9.0));
}

TEST_CASE("route spans add each amount times its curve range on the destination field")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    for (const auto& connection : session.document()->connections())
        REQUIRE((connection.destination != "Source 1:3" && connection.destination != "Source 2:3"
                 && connection.destination != "Source 3:3"));
    const auto endMatrix = bytes.find("</MODMATRIX>");
    REQUIRE(endMatrix != std::string::npos);
    bytes.insert(
        endMatrix,
        "    <CONNECTION source=\"LFO 1:0\" dest=\"Source 1:3\" weight=\"0.5\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.2\" coef=\"0.0\"/>\n"
        "        <NODE x=\"0.5\" y=\"0.9\" coef=\"0.3\"/>\n"
        "        <NODE x=\"1.0\" y=\"0.6\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n"
        "    <CONNECTION source=\"Strike 1:0\" dest=\"Source 1:3\" weight=\"-2.0\">\n"
        "      <CURVE_STATE/>\n"
        "    </CONNECTION>\n"
        "    <CONNECTION source=\"Strike 1:0\" dest=\"Source 2:3\" weight=\"0.3\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());
    const auto first = preset::routeDestinationField("Source 1:3");
    const auto second = preset::routeDestinationField("Source 2:3");
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    const auto amount = [](double weight, double scale) { return std::clamp(weight * scale, -1.0, 1.0); };

    ui::SynthStructure structure;
    auto values = ui::documentControlValues(*parsed.document);
    REQUIRE(values.count(juce::String(first->field)) == 1);
    REQUIRE(values.count(juce::String(second->field)) == 1);
    REQUIRE(values.count("Source 3 Pan") == 1);
    (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    // The LFO curve moves from 0.2 to 0.9. The Strike route has no nodes, so it is linear from 0 to 1.
    const auto lfo = amount(0.5, first->amountScale);
    const auto strike = -2.0 * first->amountScale;
    const auto& mixed = values.at(juce::String(first->field)).modulation;
    REQUIRE(mixed.has_value());
    CHECK(mixed->minimum == doctest::Approx(0.2 * lfo + strike));
    CHECK(mixed->maximum == doctest::Approx(0.9 * lfo));
    CHECK(mixed->dimension == ui::MpeDimension::None);
    CHECK_FALSE(mixed->current.has_value());

    const auto& gesture = values.at(juce::String(second->field)).modulation;
    REQUIRE(gesture.has_value());
    CHECK(gesture->minimum == doctest::Approx(0.0));
    CHECK(gesture->maximum == doctest::Approx(amount(0.3, second->amountScale)));
    CHECK(gesture->dimension == ui::MpeDimension::Strike);

    CHECK_FALSE(values.at("Source 3 Pan").modulation.has_value());
}

TEST_CASE("route spans use the reachable range set by the modulation source level")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto endMatrix = bytes.find("</MODMATRIX>");
    REQUIRE(endMatrix != std::string::npos);
    bytes.insert(
        endMatrix,
        "    <CONNECTION source=\"LFO 1:0\" dest=\"Source 1:3\" weight=\"1.0\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"0.5\" y=\"0.5\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());
    auto values = ui::documentControlValues(*parsed.document);
    values.at("LFO 1 Level").raw = 0.25;
    ui::SynthStructure structure;

    (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    const auto& span = values.at("Source 1 Pan").modulation;
    REQUIRE(span.has_value());
    CHECK(span->minimum == doctest::Approx(0.0));
    CHECK(span->maximum == doctest::Approx(0.125));
}

TEST_CASE("a bipolar source spans both sides of the base and matches the live marker")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto endMatrix = bytes.find("</MODMATRIX>");
    REQUIRE(endMatrix != std::string::npos);
    bytes.insert(
        endMatrix,
        "    <CONNECTION source=\"LFO 1:0\" dest=\"Source 1:3\" weight=\"0.5\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n"
        "    <CONNECTION source=\"Glidetracking:0\" dest=\"Source 2:3\" weight=\"0.5\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());
    auto values = ui::documentControlValues(*parsed.document);
    REQUIRE(values.count("LFO 1 Polarity") == 1);
    values.at("LFO 1 Polarity").raw = 1.0;
    values.at("LFO 1 Level").raw = 1.0;
    ui::SynthStructure structure;

    const auto choices = app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    for (const auto* field : { "Source 1 Pan", "Source 2 Pan" })
    {
        CAPTURE(field);
        const auto& span = values.at(field).modulation;
        REQUIRE(span.has_value());
        CHECK(span->minimum < 0.0);
        CHECK(span->minimum == doctest::Approx(-span->maximum));
        // The marker at each end of the bipolar source sits on the end of the range.
        solstice::synth::LiveDestinationValue live;
        const auto lane = std::string(field) == "Source 1 Pan" ? 5 : 36;
        live.routeInputBipolar[lane] = true;
        live.routeInputs[lane] = -1.0F;
        const auto low = solstice::editor::liveRouteOffset(choices.liveRoutes, field, live);
        live.routeInputs[lane] = 1.0F;
        const auto high = solstice::editor::liveRouteOffset(choices.liveRoutes, field, live);
        REQUIRE(low.has_value());
        REQUIRE(high.has_value());
        CHECK(*low == doctest::Approx(span->minimum));
        CHECK(*high == doctest::Approx(span->maximum));
    }
}

TEST_CASE("a loaded preset gives its stored macro names to the macro knobs")
{
    app::PresetSession session;
    const auto baseline = *session.document()->bytes();
    const auto start = baseline.find("<MacroDescriptions");
    REQUIRE(start != std::string::npos);
    const auto close = baseline.find("</MacroDescriptions>", start);
    const auto stop = close != std::string::npos ? close + std::string_view("</MacroDescriptions>").size()
                                                 : baseline.find("/>", start) + 2;
    const auto withBlock = [&](const std::string& block)
    { return baseline.substr(0, start) + block + baseline.substr(stop); };

    const auto parsed = preset::parse(withBlock("<MacroDescriptions>\r\n"
                                                "    <MacroDescription:0 Value=\"Rhythm Mod\"/>\r\n"
                                                "    <MacroDescription:4 Value=\"Cutoff &amp; Down\"/>\r\n"
                                                "  </MacroDescriptions>"));
    REQUIRE(parsed.valid());
    auto values = ui::documentControlValues(*parsed.document);
    ui::SynthStructure structure;
    structure.macroDescriptions.push_back({ "Macro 2", "Fixture name" });

    (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    REQUIRE(structure.macroDescriptions.size() == 2);
    CHECK(structure.macroDescriptions[0].schemaId == "Macro 1");
    CHECK(structure.macroDescriptions[0].text == "Rhythm Mod");
    CHECK(structure.macroDescriptions[1].schemaId == "Macro 5");
    CHECK(structure.macroDescriptions[1].text == "Cutoff & Down");

    // A preset with no stored names keeps no name from the previous preset.
    const auto plain = preset::parse(withBlock("<MacroDescriptions/>"));
    REQUIRE(plain.valid());
    (void) app::projectStructure(*plain.document, {}, {}, true, structure, values);
    CHECK(structure.macroDescriptions.empty());
}

TEST_CASE("Multi-mod moves change only the selected coordinates and reopen in the desktop editor")
{
    TestDirectory directory;
    for (std::size_t lane = 0; lane < 2; ++lane)
    {
        CAPTURE(lane);
        app::PresetSession session;
        auto editor = app::makeEditorViewState();
        std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
        app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
        auto expected = *session.document()->bytes();
        const auto& point = session.document()->multiModCurves().at(lane).points.at(1);
        ui::NodeEvent move { lane == 0 ? "Multi-mod 1" : "Multi-mod 2", 1,
                             ui::ControlGesture::Preview, { 0.375, 0.25 } };
        CHECK_FALSE(wiring.synth(move).changed);
        move.gesture = ui::ControlGesture::Cancel;
        CHECK_FALSE(wiring.synth(move).changed);
        CHECK(sent.empty());
        CHECK(*session.document()->bytes() == expected);

        expected.replace(point.y.valueSpan.start, point.y.valueSpan.end - point.y.valueSpan.start, "0.25");
        expected.replace(point.x.valueSpan.start, point.x.valueSpan.end - point.x.valueSpan.start, "0.375");
        move.gesture = ui::ControlGesture::Commit;
        REQUIRE(wiring.synth(move).changed);
        CHECK(*session.document()->bytes() == expected);
        REQUIRE(sent.size() == 1);
        CHECK(*sent.back()->bytes() == expected);
        CHECK(editor.synth.multiModNodes[lane].at(1) == move.position);
        CHECK_FALSE(wiring.synth(move).changed);
        move.change = ui::NodeChange::Bend;
        CHECK_FALSE(wiring.synth(move).ok());
        CHECK_FALSE(preset::planMultiModPointMove(*session.document(), lane + 1, 0, 0.5, 0.1).valid());
        CHECK(*session.document()->bytes() == expected);

        const auto file = directory.path() / (std::to_string(lane) + ".equatorpreset");
        REQUIRE(session.save(file, false).ok);
        app::PresetSession reopened;
        REQUIRE(reopened.open(file).ok);
        CHECK(*reopened.document()->bytes() == *session.document()->bytes());
        ui::SynthStructure restored;
        auto values = ui::documentControlValues(*reopened.document());
        (void) app::projectStructure(*reopened.document(), {}, {}, true, restored, values);
        CHECK(restored.multiModNodes == editor.synth.multiModNodes);
        CHECK(restored.multiModShapes == editor.synth.multiModShapes);
    }
}

TEST_CASE("Multi-mod projection gives the line that the engine plays for each stored shape")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto block = bytes.find("<MM_INSTANCE2>");
    const auto close = bytes.find("</MM_INSTANCE2>", block);
    REQUIRE(block != std::string::npos);
    REQUIRE(close != std::string::npos);
    const auto withNodes = [&bytes, block, close](const std::string& nodes)
    {
        auto changed = bytes;
        changed.replace(block, close - block,
                        "<MM_INSTANCE2>\n    <CURVE_STATE>\n" + nodes + "    </CURVE_STATE>\n  ");
        return changed;
    };
    const auto shape = [&withNodes](const std::string& nodes)
    {
        const auto changed = withNodes(nodes);
        const auto parsed = preset::parse(changed);
        REQUIRE(parsed.valid());
        ui::SynthStructure structure;
        auto values = ui::documentControlValues(*parsed.document);
        (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);
        CHECK(*parsed.document->bytes() == changed);
        if (structure.multiModShapes[1].empty())
            CHECK(structure.multiModNodes[1].empty());
        else
            CHECK(structure.multiModNodes[1].size() == parsed.document->multiModCurves().at(1).points.size());
        return structure.multiModShapes;
    };

    // A bent rise, then a vertical step at the repeated X, then a straight line.
    const auto shapes = shape("      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.5\"/>\n"
                              "      <NODE x=\"0.5\" y=\"1.0\" coef=\"0.0\"/>\n"
                              "      <NODE x=\"0.5\" y=\"0.25\"/>\n"
                              "      <NODE x=\"1.0\" y=\"0.75\"/>\n");
    const std::vector<ui::GraphPoint> triangle { { 0.0, 0.0 }, { 0.5, 1.0 }, { 1.0, 0.0 } };
    CHECK(shapes[0] == triangle);

    const auto& bent = shapes[1];
    REQUIRE(bent.size() == 35);
    CHECK(bent.front() == ui::GraphPoint { 0.0, 0.0 });
    const auto quarter = std::find_if(bent.begin(), bent.end(), [](const auto& point) { return point.x == 0.25; });
    REQUIRE(quarter != bent.end());
    CHECK(quarter->y == doctest::Approx(0.25));
    CHECK(bent[bent.size() - 3] == ui::GraphPoint { 0.5, 1.0 });
    CHECK(bent[bent.size() - 2] == ui::GraphPoint { 0.5, 0.25 });
    CHECK(bent.back() == ui::GraphPoint { 1.0, 0.75 });

    // Interior ends: the engine holds the first Y before the first X and the last Y after the last X. The step at each
    // repeated end X and the bend between them stay.
    const auto inner = shape("      <NODE x=\"0.25\" y=\"0.1\"/>\n"
                             "      <NODE x=\"0.25\" y=\"0.9\" coef=\"-0.5\"/>\n"
                             "      <NODE x=\"0.75\" y=\"0.2\"/>\n"
                             "      <NODE x=\"0.75\" y=\"0.6\"/>\n")[1];
    REQUIRE(inner.size() == 37);
    CHECK(inner[0] == ui::GraphPoint { 0.0, 0.1f });
    CHECK(inner[1] == ui::GraphPoint { 0.25, 0.1f });
    CHECK(inner[2] == ui::GraphPoint { 0.25, 0.9f });
    const auto middle = std::find_if(inner.begin(), inner.end(), [](const auto& point) { return point.x == 0.5; });
    REQUIRE(middle != inner.end());
    CHECK(middle->y == doctest::Approx(0.9 + std::sqrt(0.5) * (0.2 - 0.9)).epsilon(0.0001));
    CHECK(inner[inner.size() - 3] == ui::GraphPoint { 0.75, 0.2f });
    CHECK(inner[inner.size() - 2] == ui::GraphPoint { 0.75, 0.6f });
    CHECK(inner.back() == ui::GraphPoint { 1.0, 0.6f });

    auto asymmetric = withNodes("      <NODE x=\"0.0\" y=\"0.0\"/>\n"
                                "      <NODE x=\"0.37500\" y=\"0.80\" coef=\"-0.5\" extra=\"keep\"/>\n"
                                "      <NODE x=\"1.0\" y=\"1.0\"/>\n");
    const auto source = preset::parse(asymmetric);
    REQUIRE(source.valid());
    const auto move = preset::planMultiModPointMove(*source.document, 2, 1, 0.375, 0.25);
    REQUIRE(move.valid());
    const auto moved = preset::apply(*source.document, move.plan);
    REQUIRE(moved.valid());
    asymmetric.replace(asymmetric.find("0.80", block), 4, "0.25");
    CHECK(*moved.document->bytes() == asymmetric);

    const auto scientific = withNodes("      <NODE x=\"0.0\" y=\"0.0\" coef=\"2e-1\"/>\n"
                                      "      <NODE x=\"1.0\" y=\"1.0\"/>\n");
    const auto parsed = preset::parse(scientific);
    CHECK_FALSE(parsed.valid());
    REQUIRE(parsed.document != nullptr);
    REQUIRE(parsed.diagnostics().size() == 1);
    CHECK(parsed.diagnostics().front().code == "invalid-number");
    const auto coefficient = scientific.find("coef=\"2e-1\"", block);
    REQUIRE(coefficient != std::string::npos);
    const auto offset = coefficient + std::string("coef=\"").size();
    REQUIRE(offset < scientific.size());
    CHECK(parsed.diagnostics().front().offset == offset);
    CHECK(scientific.substr(offset, 4) == "2e-1");
    CHECK(*parsed.document->bytes() == scientific);

    // The engine rejects these validly parsed shapes, so the graph shows no line.
    CHECK(shape("      <NODE x=\"0.0\" y=\"0.0\" coef=\"1.1\"/>\n      <NODE x=\"1.0\" y=\"1.0\"/>\n")[1].empty());
    CHECK(shape("      <NODE x=\"0.6\" y=\"0.0\"/>\n      <NODE x=\"0.4\" y=\"1.0\"/>\n")[1].empty());
    CHECK(shape("      <NODE x=\"0.0\" y=\"0.0\"/>\n")[1].empty());
}

TEST_CASE("Keytracking projection gives the stored mode of each curve and keeps an unknown token")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto block = bytes.find("<KEYTRACKING3");
    REQUIRE(block != std::string::npos);
    const auto value = bytes.find("mode=\"", block) + 6;
    const auto end = bytes.find('"', value);
    REQUIRE(end < bytes.find('>', block));
    bytes.replace(value, end - value, "7");
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());

    ui::SynthStructure structure;
    auto values = ui::documentControlValues(*parsed.document);
    (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    REQUIRE(structure.keytracking.size() == 4);
    CHECK(structure.keytracking[0].id == "keytracking.1");
    CHECK(structure.keytracking[0].mode == ui::KeytrackingMode::Add);
    CHECK(structure.keytracking[1].mode == ui::KeytrackingMode::LimitMax);
    CHECK(structure.keytracking[2].mode == ui::KeytrackingMode::Unknown);
    CHECK(structure.keytracking[2].modeToken == "7");
    CHECK(structure.keytracking[3].mode == ui::KeytrackingMode::LimitMax);
    for (int index = 0; index < 4; ++index)
        CHECK(structure.keytracking[static_cast<std::size_t>(index)].instance == index);
    CHECK(*parsed.document->bytes() == bytes);

    // A KEYTRACKING2 block with no points gives no curve 2. The other curves keep their stored numbers.
    const auto second = bytes.find("<KEYTRACKING2");
    const auto close = bytes.find("</KEYTRACKING2>");
    REQUIRE(second != std::string::npos);
    REQUIRE(close != std::string::npos);
    bytes.replace(second, close + std::string("</KEYTRACKING2>").size() - second, "<KEYTRACKING2 mode=\"2\"/>");
    const auto sparse = preset::parse(bytes);
    REQUIRE(sparse.valid());
    (void) app::projectStructure(*sparse.document, {}, {}, true, structure, values);
    REQUIRE(structure.keytracking.size() == 3);
    CHECK(structure.keytracking[0].instance == 0);
    CHECK(structure.keytracking[1].instance == 2);
    CHECK(structure.keytracking[1].id == "keytracking.3");
    CHECK(structure.keytracking[1].mode == ui::KeytrackingMode::Unknown);
    CHECK(structure.keytracking[2].instance == 3);
}

TEST_CASE("Keytracking projection accepts only the fixed decimal mode tokens that playback accepts")
{
    app::PresetSession session;
    auto bytes = *session.document()->bytes();
    const auto setMode = [&bytes](const std::string& block, const std::string& token)
    {
        const auto at = bytes.find("<" + block);
        REQUIRE(at != std::string::npos);
        const auto value = bytes.find("mode=\"", at) + 6;
        const auto end = bytes.find('"', value);
        REQUIRE(end < bytes.find('>', at));
        bytes.replace(value, end - value, token);
    };
    setMode("KEYTRACKING2", "2e0");
    setMode("KEYTRACKING4", "2.0");
    // The parser reports 2e0 as an invalid decimal. An older preset with this diagnostic still opens, so the projection
    // must not show a mode that playback rejects.
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.document != nullptr);

    ui::SynthStructure structure;
    auto values = ui::documentControlValues(*parsed.document);
    (void) app::projectStructure(*parsed.document, {}, {}, true, structure, values);

    REQUIRE(structure.keytracking.size() == 4);
    CHECK(structure.keytracking[1].mode == ui::KeytrackingMode::Unknown);
    CHECK(structure.keytracking[1].modeToken == "2e0");
    CHECK(structure.keytracking[3].mode == ui::KeytrackingMode::LimitMax);
    CHECK(*parsed.document->bytes() == bytes);
}

TEST_CASE("an off-grid knob commit writes the nearest step")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    const auto fine = wiring.control({
        "Fine Tune", ui::ControlGesture::Commit, 12.37 });
    CHECK_MESSAGE(fine.changed, fine.error);
    CHECK(parameter(*session.document(), "Fine Tune") == "12.0");

    const auto keytracking = wiring.control({
        "Filter 1 Keytracking", ui::ControlGesture::Commit, 0.4537 });
    CHECK_MESSAGE(keytracking.changed, keytracking.error);
    CHECK(parameter(*session.document(), "Filter 1 Keytracking") == "0.45");
}

TEST_CASE("live macro values do not edit bytes and a late Open release is dropped")
{
    TestDirectory directory;
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));
    const auto bytes = *session.document()->bytes();

    REQUIRE(wiring.macro({
        0, ui::ControlGesture::Preview, 0.75, 7
    }).ok());
    CHECK(macros == 1);
    CHECK(*session.document()->bytes() == bytes);
    CHECK_FALSE(session.unsaved());

    const auto file = directory.path() / "opened.equatorpreset";
    std::ofstream output(file, std::ios::binary);
    output.write(bytes.data(), bytes.size());
    output.close();
    REQUIRE(session.open(file).ok);
    wiring.documentReplaced();

    CHECK(wiring.macro({
        0, ui::ControlGesture::Preview, 0.5, 7
    }).ok());
    CHECK(wiring.macro({
        0, ui::ControlGesture::Commit, 0.25, 7
    }).ok());
    CHECK(macros == 1);
    CHECK(reloads == 1);
    CHECK_FALSE(preserve);
    CHECK(*session.document()->bytes() == bytes);
    REQUIRE(wiring.macro({
        0, ui::ControlGesture::Commit, 0.3, 0
    }).ok());
    CHECK(macros == 2);
}

TEST_CASE("Save As keeps a live macro gesture on the copied preset")
{
    TestDirectory directory;
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 4;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    REQUIRE(wiring.macro({
        3, ui::ControlGesture::Preview, 0.4, 9
    }).ok());
    REQUIRE(session.saveAs(
        directory.path() / "copy.equatorpreset", false).ok);
    wiring.documentReplaced(true);
    REQUIRE(wiring.macro({
        3, ui::ControlGesture::Commit, 0.8, 9
    }).ok());

    CHECK(macros == 2);
    CHECK(reloads == 1);
    CHECK(preserve);
}

TEST_CASE("a plugin replacement cancels one macro drag")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    REQUIRE(wiring.macro({
        2, ui::ControlGesture::Preview, 0.2, 14
    }).ok());
    ++generation;
    CHECK(wiring.macro({
        2, ui::ControlGesture::Preview, 0.4, 14
    }).ok());
    CHECK(wiring.macro({
        2, ui::ControlGesture::Commit, 0.6, 14
    }).ok());
    CHECK(macros == 1);

    REQUIRE(wiring.macro({
        2, ui::ControlGesture::Commit, 0.7, 0
    }).ok());
    CHECK(macros == 2);
}

TEST_CASE("an acceptance preset reopens with five edits and untouched bytes")
{
    TestDirectory directory;
    app::PresetSession session;
    const auto original = *session.document()->bytes();
    std::vector<preset::ByteSpan> spans;
    std::vector<std::string> expected;

    const auto edit = [&](const std::string& id, std::string value)
    {
        const auto plan = preset::planParamValue(
            *session.document(), id, value);
        REQUIRE(plan.valid());
        REQUIRE(plan.plan.edits.size() == 1);
        REQUIRE(plan.plan.edits.front().expectedOriginal.size()
                == plan.plan.edits.front().replacement.size());
        spans.push_back({
            plan.plan.edits.front().start,
            plan.plan.edits.front().end
        });
        expected.push_back(std::move(value));
        REQUIRE(session.applyEdit(
                    session.revision(), plan.plan)
                    .ok);
    };

    edit("Source 1 Wavetable Position", "0.5000000000000000");
    edit("Filter 1 Cutoff", "0.400000000000000");
    edit("Amp Envelope Attack", "0.5");
    edit("Source 1 to FX 1 Mixer Gain", "0.5");

    const auto modulation = preset::planModMatrixWeight(
        *session.document(), 0, "0.5000000000000000");
    REQUIRE(modulation.valid());
    REQUIRE(modulation.plan.edits.size() == 1);
    REQUIRE(modulation.plan.edits.front().expectedOriginal.size()
            == modulation.plan.edits.front().replacement.size());
    spans.push_back({
        modulation.plan.edits.front().start,
        modulation.plan.edits.front().end
    });
    REQUIRE(session.applyEdit(
                session.revision(), modulation.plan)
                .ok);

    const auto file = directory.path() / "acceptance.equatorpreset";
    REQUIRE(session.save(file, false).ok);

    app::PresetSession reopened;
    REQUIRE(reopened.open(file).ok);
    CHECK(parameter(
              *reopened.document(),
              "Source 1 Wavetable Position")
          == expected[0]);
    CHECK(parameter(
              *reopened.document(), "Filter 1 Cutoff")
          == expected[1]);
    CHECK(parameter(
              *reopened.document(), "Amp Envelope Attack")
          == expected[2]);
    CHECK(parameter(
              *reopened.document(),
              "Source 1 to FX 1 Mixer Gain")
          == expected[3]);
    CHECK(reopened.document()->connections().front()
              .weight.value
          == "0.5000000000000000");

    auto originalMasked = original;
    auto savedMasked = *reopened.document()->bytes();
    REQUIRE(originalMasked.size() == savedMasked.size());
    for (const auto& span : spans)
    {
        std::fill(
            originalMasked.begin() + span.start,
            originalMasked.begin() + span.end, '*');
        std::fill(
            savedMasked.begin() + span.start,
            savedMasked.begin() + span.end, '*');
    }
    CHECK(savedMasked == originalMasked);
}

TEST_CASE("LiveAudio lower-zone input maps all five gestures to the piano")
{
    host::LiveAudio live;
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOn(
            2, 60, 100.0F / 127.0F));
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::channelPressureChange(2, 90));
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::pitchWheel(2, 12288));
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::controllerEvent(2, 74, 110));
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOff(
            2, 60, 55.0F / 127.0F));

    app::PianoFeedbackMapper mapper;
    const auto notes = mapper.map(
        live.feedback(),
        host::HostMidiRouter::pitchBendRange());
    REQUIRE(notes.size() == 1);
    CHECK(notes[0].input == ui::PianoInput::External);
    CHECK(notes[0].note == 60);
    CHECK(notes[0].voice == 2);
    CHECK(notes[0].strike == 100);
    CHECK(notes[0].press == 90);
    CHECK(notes[0].glide == doctest::Approx(24.0).epsilon(0.001));
    CHECK(notes[0].slide == 110);
    CHECK(notes[0].released);
    CHECK(notes[0].lift == 55);
}

TEST_CASE("synth sends Sampler and Granular source types through the planner and the saved preset reopens")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));
    const auto instruments = session.document()->samplerInstruments().size();

    // Source 1 is Wavetable and Source 3 is Granular in the default preset.
    const std::pair<const char*, double> steps[] {
        { "Source 1 Type", 1.0 }, { "Source 1 Type", 3.0 }, { "Source 3 Type", 0.0 }, { "Source 3 Type", 1.0 }
    };
    for (const auto& [id, value] : steps)
    {
        const auto result = wiring.synth(ui::ControlEvent { id, ui::ControlGesture::Commit, value });
        INFO(id << " -> " << value << ": " << result.error);
        REQUIRE(result.changed);
        CHECK(std::any_of(result.warnings.begin(), result.warnings.end(),
                          [](const auto& warning) { return warning.code == "settings-reset"; }));
        CHECK(parameter(*session.document(), id).rfind(std::to_string(static_cast<int>(value)), 0) == 0);
    }
    CHECK(reloads == 4);
    // Each type change keeps the sample set references.
    CHECK(session.document()->samplerInstruments().size() == instruments);

    TestDirectory directory;
    const auto file = directory.path() / "sources.equatorpreset";
    REQUIRE(session.save(file, false).ok);
    const auto saved = *session.document()->bytes();
    app::PresetSession reopened;
    REQUIRE(reopened.open(file).ok);
    CHECK(parameter(*reopened.document(), "Source 1 Type").rfind("3", 0) == 0);
    CHECK(parameter(*reopened.document(), "Source 3 Type").rfind("1", 0) == 0);
    CHECK(*reopened.document()->bytes() == saved);

    const auto before = *session.document()->bytes();
    CHECK_FALSE(wiring.synth(ui::ControlEvent { "Source 1 Type", ui::ControlGesture::Commit, 4.0 }).ok());
    CHECK(*session.document()->bytes() == before);
}

TEST_CASE("instrument choices list local sample sets and stored references and write through the planner")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));
    wiring.setInstruments({ { "abcdef01-2345-6789-abcd-ef0123456789", "Glass Pad", "Night Keys",
                              app::WavetableSource::Soundpack, {} } });

    const auto& slots = editor.synth.instrumentSlots;
    const auto slot = [&slots](const juce::String& name)
    {
        const auto found = std::find_if(slots.begin(), slots.end(), [&name](const auto& item) { return item.name == name; });
        REQUIRE(found != slots.end());
        return static_cast<int>(found - slots.begin());
    };
    REQUIRE(slots.size() == 4);
    CHECK(slots[0].name == "Glass Pad");
    CHECK(slots[0].available);
    CHECK_FALSE(slots[static_cast<std::size_t>(slot("Granular - Textures"))].available);
    REQUIRE(editor.synth.sourceInstrument.size() == 6);
    CHECK(editor.synth.sourceInstrument[2] == slot("Granular - Textures"));
    CHECK(editor.synth.sourceInstrument[4] == slot("OBXa - Big Unison Stack"));
    CHECK(editor.synth.sourceContent[2] == "Granular - Textures");
    CHECK(editor.synth.sourceContent[4] == "OBXa - Big Unison Stack");

    // The stored instrument is a no-op. Another stored instrument with no local file cannot load.
    CHECK(wiring.instrumentChoice(4, slot("OBXa - Big Unison Stack")).ok());
    CHECK_FALSE(wiring.instrumentChoice(4, slot("OBXa - Big Unison Stack")).changed);
    CHECK(wiring.instrumentChoice(2, slot("Nylon Guitar")).error == "The sample set is not on this computer.");
    CHECK_FALSE(wiring.instrumentChoice(2, 99).ok());
    CHECK(reloads == 0);

    const auto chosen = wiring.instrumentChoice(2, 0);
    INFO(chosen.error);
    REQUIRE(chosen.changed);
    CHECK(reloads == 1);
    const auto& stored = session.document()->samplerInstruments();
    const auto granular = std::find_if(stored.begin(), stored.end(), [](const auto& item) { return item.source == 2; });
    REQUIRE(granular != stored.end());
    CHECK(granular->uuid.value == "abcdef01-2345-6789-abcd-ef0123456789");
    CHECK(granular->name.value == "Glass Pad");
    CHECK(editor.synth.sourceInstrument[2] == 0);
    CHECK(editor.synth.sourceContent[2] == "Glass Pad");
}

TEST_CASE("an Equator 1 preset shows its fixed source types and stays play-only")
{
    TestDirectory directory;
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.0\" uuid=\"00000000000000000000000000000749\" tags=\"fixture\">\r\n"
        "  <PARAM id=\"Sampler 1Enabled\" value=\"1\"/>\r\n"
        "  <SAMPLER><Module_0><Instrument Name=\"Old Keys\" UUID=\"11111111-2222-3333-4444-555555555555\"/>"
        "</Module_0></SAMPLER>\r\n"
        "</EQUATOR_PRESET>\r\n";
    const auto file = directory.path() / "equator1.equatorpreset";
    std::ofstream output(file, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    REQUIRE(session.open(file).ok);
    wiring.documentReplaced();

    CHECK(app::presetAccess(*session.document()) == app::PresetAccess::PlayOnly);
    CHECK(*session.document()->bytes() == bytes);
    CHECK(editor.values.at("Source 1 Type").raw == 0.0);
    CHECK(editor.values.at("Source 4 Type").raw == 1.0);
    CHECK(editor.values.at("Source 6 Type").raw == 2.0);
    CHECK(editor.values.at("Source 4 Enabled").raw == 1.0);
    CHECK(editor.values.at("Source 1 Enabled").present);
    CHECK(editor.values.at("Source 1 Enabled").raw == 0.0);
    REQUIRE(editor.synth.sourceContent.size() > 3);
    CHECK(editor.synth.sourceContent[3] == "Old Keys");

    // The shown power does not make the preset editable.
    CHECK_FALSE(wiring.synth(ui::ControlEvent { "Source 1 Enabled", ui::ControlGesture::Commit, 1.0 }).ok());
    CHECK(*session.document()->bytes() == bytes);
    CHECK_FALSE(session.unsaved());
}

TEST_CASE("wavetable choices list the built-in tables as browser rows and store the built-in ID")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));
    wiring.setWavetables(solstice::editor::builtInWavetables());
    wiring.setUserContentFolders("C:\\User\\Wavetables", "C:\\User\\Samples");
    CHECK(editor.synth.userWavetableFolder == "C:\\User\\Wavetables");
    CHECK(editor.synth.userInstrumentFolder == "C:\\User\\Samples");

    const auto& slots = editor.synth.wavetableSlots;
    const auto triangle = std::find_if(slots.begin(), slots.end(), [](const auto& slot) { return slot.name == "Triangle"; });
    REQUIRE(triangle != slots.end());
    CHECK(triangle->item.origin == ui::ContentOrigin::BuiltIn);
    CHECK(triangle->item.category == "Single Cycle");
    CHECK(triangle->item.path.isEmpty());
    const auto index = static_cast<int>(triangle - slots.begin());

    const auto chosen = wiring.contentChoice(0, index);
    INFO(chosen.error);
    REQUIRE(chosen.changed);
    const auto& stored = session.document()->wavetableSlots();
    const auto source1 = std::find_if(stored.begin(), stored.end(), [](const auto& slot) { return slot.source == 0; });
    REQUIRE(source1 != stored.end());
    CHECK(source1->id.value == "triangle");
    REQUIRE(source1->name);
    CHECK(source1->name->value == "Triangle");
    REQUIRE(editor.synth.sourceWavetable.size() == 6);
    CHECK(editor.synth.sourceWavetable[0] == index);
    CHECK(editor.synth.sourceContent[0] == "Triangle");
}

TEST_CASE("Expression curve nodes map graph space to the stored range and write through the planners")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    const auto& curves = editor.synth.modulation.curves;
    REQUIRE(curves.size() == 20);
    const auto glide = std::find_if(curves.begin(), curves.end(), [](const auto& curve) { return curve.id == "expression.GLIDE0"; });
    REQUIRE(glide != curves.end());
    CHECK(glide->dimension == ui::MpeDimension::Glide);
    CHECK(glide->instance == 0);
    REQUIRE(glide->points.size() == 3);
    CHECK(glide->points[1].x == doctest::Approx(0.5));
    const auto strike3 = std::find_if(curves.begin(), curves.end(), [](const auto& curve) { return curve.id == "expression.STRIKE3"; });
    REQUIRE(strike3 != curves.end());
    CHECK(strike3->instance == 3);
    CHECK(strike3->points.size() == 2);

    const auto points = [&session](const std::string& name)
    {
        const auto& all = session.document()->expressionCurves();
        const auto found = std::find_if(all.begin(), all.end(), [&name](const auto& curve) { return curve.name == name; });
        REQUIRE(found != all.end());
        return found->points;
    };

    ui::NodeEvent node { "expression.GLIDE0", 1, ui::ControlGesture::Preview, { 0.25, 0.75 }, ui::NodeChange::Move };
    CHECK_FALSE(wiring.synth(node).changed);
    node.gesture = ui::ControlGesture::Commit;
    REQUIRE(wiring.synth(node).changed);
    CHECK(points("GLIDE0")[1].x.value == "-0.5");
    CHECK(points("GLIDE0")[1].y.value == "0.5");

    node = { "expression.GLIDE0", -1, ui::ControlGesture::Commit, { 0.75, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    REQUIRE(points("GLIDE0").size() == 4);
    CHECK(points("GLIDE0")[2].x.value == "0.5");
    CHECK(points("GLIDE0")[2].y.value == "-0.5");

    node = { "expression.GLIDE0", 2, ui::ControlGesture::Commit, {}, ui::NodeChange::Remove };
    REQUIRE(wiring.synth(node).changed);
    CHECK(points("GLIDE0").size() == 3);

    // An empty curve expands to its linear end points and the new point.
    node = { "expression.STRIKE0", -1, ui::ControlGesture::Commit, { 0.5, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    REQUIRE(points("STRIKE0").size() == 3);
    CHECK(points("STRIKE0")[1].x.value == "0.5");
    CHECK(points("STRIKE0")[1].y.value == "0.25");
    CHECK(reloads == 4);

    // The end points stay in place.
    const auto before = *session.document()->bytes();
    node = { "expression.STRIKE0", 0, ui::ControlGesture::Commit, { 0.1, 0.1 }, ui::NodeChange::Move };
    CHECK_FALSE(wiring.synth(node).ok());
    node = { "expression.UNKNOWN0", 1, ui::ControlGesture::Commit, { 0.1, 0.1 }, ui::NodeChange::Move };
    CHECK_FALSE(wiring.synth(node).ok());
    CHECK(*session.document()->bytes() == before);
    CHECK(reloads == 4);
}

TEST_CASE("Expression point edits read back the whole curve and keep exact bytes through undo, redo, and save")
{
    TestDirectory directory;
    app::PresetSession session;
    app::PresetHistory history;
    history.observe(session);
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(session, editor, testHost(reloads, macros, generation, fields, preserve));
    const auto field = [&fields](const std::string& id)
    {
        const auto found = std::find_if(fields.begin(), fields.end(), [&id](const auto& item) { return item.id == id; });
        REQUIRE(found != fields.end());
        return found->rawValue;
    };

    const auto empty = *session.document()->bytes();
    ui::NodeEvent node { "expression.STRIKE0", -1, ui::ControlGesture::Commit, { 0.5, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    history.observe(session);
    CHECK(field("STRIKE0.node.count") == "3");
    CHECK(field("STRIKE0.node.0.x") == "0.0");
    CHECK(field("STRIKE0.node.1.x") == "0.5");
    CHECK(field("STRIKE0.node.1.y") == "0.25");
    CHECK(field("STRIKE0.node.2.y") == "1.0");

    node = { "expression.STRIKE0", 1, ui::ControlGesture::Commit, { 0.75, 0.5 }, ui::NodeChange::Move };
    REQUIRE(wiring.synth(node).changed);
    history.observe(session);
    CHECK(field("STRIKE0.node.1.x") == "0.75");
    CHECK(field("STRIKE0.node.1.y") == "0.5");
    const auto moved = *session.document()->bytes();

    node = { "expression.STRIKE0", 1, ui::ControlGesture::Commit, {}, ui::NodeChange::Remove };
    REQUIRE(wiring.synth(node).changed);
    history.observe(session);
    CHECK(field("STRIKE0.node.count") == "2");
    CHECK(reloads == 3);

    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == moved);
    REQUIRE(history.undo(session).ok);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == empty);
    REQUIRE(history.redo(session).ok);
    REQUIRE(history.redo(session).ok);
    CHECK(*session.document()->bytes() == moved);

    const auto file = directory.path() / "strike.equatorpreset";
    REQUIRE(session.saveAs(file, false).ok);
    const auto saved = *session.document()->bytes();
    app::PresetSession reopened;
    REQUIRE(reopened.open(file).ok);
    CHECK(*reopened.document()->bytes() == saved);
    const auto& curves = reopened.document()->expressionCurves();
    const auto strike = std::find_if(curves.begin(), curves.end(), [](const auto& curve) { return curve.name == "STRIKE0"; });
    REQUIRE(strike != curves.end());
    REQUIRE(strike->points.size() == 3);
    CHECK(strike->points[1].x.value == "0.75");
    CHECK(strike->points[1].y.value == "0.5");
}

TEST_CASE("Slide curves read their range from the first stored end point and a move keeps unchanged tokens")
{
    TestDirectory directory;
    auto bytes = *app::PresetSession().document()->bytes();
    const std::string newline = bytes.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    // SLIDE0 keeps the Relative points of init MPE, with one y token that a decimal round trip changes.
    const auto slide0 = bytes.find("<SLIDE0>");
    REQUIRE(slide0 != std::string::npos);
    const auto token = bytes.find("y=\"0.0\"", slide0);
    REQUIRE(token != std::string::npos);
    bytes.replace(token, 7, "y=\"0.1234567\"");
    // SLIDE1 is empty, so only the Slide mode gives its range.
    const auto slide1 = bytes.find("<SLIDE1>");
    const auto slide1End = bytes.find("</SLIDE1>");
    REQUIRE(slide1 != std::string::npos);
    REQUIRE(slide1End != std::string::npos);
    bytes.replace(slide1, slide1End - slide1, "<SLIDE1>" + newline + "    <CURVE_STATE/>" + newline + "  ");
    const auto file = directory.path() / "slide.equatorpreset";
    {
        std::ofstream out(file, std::ios::binary);
        out << bytes;
    }

    app::PresetSession session;
    REQUIRE(session.open(file).ok);
    // The Absolute mode does not change the stored Relative points of SLIDE0.
    const auto mode = preset::planParamValue(*session.document(), "Slide Absolute To Relative Mode Enabled", "0.0");
    REQUIRE(mode.valid());
    REQUIRE(session.applyEdit(session.revision(), mode.plan).ok);

    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(session, editor, testHost(reloads, macros, generation, fields, preserve));

    const auto curve = [&editor](const juce::String& id)
    {
        const auto& curves = editor.synth.modulation.curves;
        const auto found = std::find_if(curves.begin(), curves.end(), [&id](const auto& item) { return item.id == id; });
        REQUIRE(found != curves.end());
        return *found;
    };
    const auto points = [&session](const std::string& name)
    {
        const auto& all = session.document()->expressionCurves();
        const auto found = std::find_if(all.begin(), all.end(), [&name](const auto& item) { return item.name == name; });
        REQUIRE(found != all.end());
        return found->points;
    };

    const auto relative = curve("expression.SLIDE0");
    REQUIRE(relative.points.size() == 3);
    CHECK(relative.points[0].x == doctest::Approx(0.0));
    CHECK(relative.points[1].x == doctest::Approx(0.5));
    CHECK(relative.points[2].x == doctest::Approx(1.0));

    // Only x moves, so the stored y token stays as it is.
    ui::NodeEvent node { "expression.SLIDE0", 1, ui::ControlGesture::Commit, { 0.25, relative.points[1].y },
                         ui::NodeChange::Move };
    REQUIRE(wiring.synth(node).changed);
    CHECK(points("SLIDE0")[1].x.value == "-0.5");
    CHECK(points("SLIDE0")[1].y.value == "0.1234567");
    // With the Absolute flag, Equator2 converts the stored Relative points on load, so the readback expects (v + 1) / 2.
    const auto readback = [&fields](const std::string& id)
    {
        const auto found = std::find_if(fields.begin(), fields.end(), [&id](const auto& item) { return item.id == id; });
        REQUIRE(found != fields.end());
        return std::stod(found->rawValue);
    };
    CHECK(readback("SLIDE0.node.count") == 3);
    CHECK(readback("SLIDE0.node.0.x") == doctest::Approx(0.0));
    CHECK(readback("SLIDE0.node.1.x") == doctest::Approx(0.25));
    CHECK(readback("SLIDE0.node.1.y") == doctest::Approx(0.56172835));
    CHECK(readback("SLIDE0.node.2.y") == doctest::Approx(1.0));

    // The empty SLIDE1 uses the Absolute range 0 to 1 of the Slide mode.
    node = { "expression.SLIDE1", -1, ui::ControlGesture::Commit, { 0.5, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    const auto added = points("SLIDE1");
    REQUIRE(added.size() == 3);
    CHECK(added[0].x.value == "0.0");
    CHECK(added[1].x.value == "0.5");
    CHECK(added[1].y.value == "0.25");
}

TEST_CASE("Sampler and Granular fields edit only the values that the preset stores")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    REQUIRE(editor.values.count("Source 3 Granular Rate") == 1);
    REQUIRE(editor.values.count("Source 4 Sampler Start Offset") == 1);

    for (const std::string id : { "Source 3 Granular Rate", "Source 4 Sampler Start Offset" })
    {
        const auto result = wiring.control({ juce::String(id), ui::ControlGesture::Commit, 0.25 });
        INFO(id << ": " << result.error);
        REQUIRE(result.changed);
        CHECK(std::stod(parameter(*session.document(), id)) == doctest::Approx(0.25));
    }
    CHECK(reloads == 2);
    REQUIRE(fields.size() == 1);
    CHECK(fields.front().id == "PARAM.Source 4 Sampler Start Offset.value");

    // Source 1 is not a Granular source, so the edit adds nothing.
    const auto before = *session.document()->bytes();
    const auto missing = wiring.control({ "Source 1 Granular Rate", ui::ControlGesture::Commit, 0.25 });
    CHECK_FALSE(missing.ok());
    CHECK(*session.document()->bytes() == before);
    const auto* granular = ui::findSourceControl("Source 1 Granular Rate");
    REQUIRE(granular != nullptr);
    CHECK_FALSE(ui::fieldValue(editor.values, *granular).settable);
}

TEST_CASE("an older preset shows a field that its format does not store with no value, and an edit adds it")
{
    TestDirectory directory;
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macros = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macros, generation, fields, preserve));

    const std::string id = "Source 4 Sampler Start Offset";
    auto bytes = *session.document()->bytes();
    const auto version = bytes.find("2.0.11");
    REQUIRE(version != std::string::npos);
    bytes.replace(version, 6, "2.0.9");
    const auto record = bytes.find("<PARAM id=\"" + id + "\"");
    REQUIRE(record != std::string::npos);
    const auto start = bytes.rfind('\n', record) + 1;
    bytes.erase(start, bytes.find('\n', record) + 1 - start);
    const auto file = directory.path() / "older.equatorpreset";
    {
        std::ofstream output(file, std::ios::binary);
        output << bytes;
    }

    REQUIRE(session.open(file).ok);
    REQUIRE(session.editable());
    REQUIRE(session.upgradedFrom() == "2.0.9");
    wiring.sync();

    const auto* spec = ui::findSourceControl(id);
    REQUIRE(spec != nullptr);
    const auto field = ui::fieldValue(editor.values, *spec);
    CHECK_FALSE(field.present);
    CHECK(field.settable);
    CHECK(ui::fieldEditable(*spec, field));
    const auto model = ui::makeControlModel(*spec, field);
    CHECK(model.enabled);
    CHECK(model.valueText == "No value");

    const auto result = wiring.control({ juce::String(id), ui::ControlGesture::Commit, 0.25 });
    INFO(result.error);
    REQUIRE(result.changed);
    CHECK(std::stod(parameter(*session.document(), id)) == doctest::Approx(0.25));
    CHECK(ui::fieldValue(editor.values, *spec).present);

    REQUIRE(session.save().ok);
    std::ifstream input(file, std::ios::binary);
    const std::string saved { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const auto reopened = preset::parse(saved);
    REQUIRE(reopened.valid());
    CHECK(std::stod(parameter(*reopened.document, id)) == doctest::Approx(0.25));
}


TEST_CASE("Piano feedback shows no Lift for notes released while the piano was hidden")
{
    host::LiveAudio live;
    double clock = 1000.0;
    app::PianoFeedbackMapper mapper([&clock] { return clock; });
    const auto tick = [&]
    {
        return mapper.map(
            live.feedback(),
            host::HostMidiRouter::pitchBendRange());
    };

    // SYNTH shows two held notes.
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOn(2, 60, 100.0F / 127.0F));
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOn(3, 64, 90.0F / 127.0F));
    REQUIRE(tick().size() == 2);

    // Another page shows, so no tick reads the feedback. The user releases one note.
    clock += 5000.0;
    live.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOff(3, 64, 40.0F / 127.0F));

    // SYNTH shows again.
    mapper.resume([&live] { return live.feedback(); });
    const auto first = tick();
    REQUIRE(first.size() == 1);
    CHECK(first[0].note == 60);
    CHECK_FALSE(first[0].released);
}

TEST_CASE("Piano feedback flashes Strike for one frame, shows a tap between frames, and keeps a steady note still")
{
    host::LiveAudio live;
    double clock = 1000.0;
    app::PianoFeedbackMapper mapper([&clock] { return clock; });
    const auto tick = [&]
    {
        clock += 33.0;
        return mapper.map(live.feedback(), host::HostMidiRouter::pitchBendRange());
    };

    live.receiveExternalMidi("keyboard", juce::MidiMessage::noteOn(2, 60, 100.0F / 127.0F));
    const auto first = tick();
    REQUIRE(first.size() == 1);
    CHECK(first[0].attack);
    const auto second = tick();
    REQUIRE(second.size() == 1);
    CHECK_FALSE(second[0].attack);
    // A held note with steady values gives equal frames, so the surface repaints nothing.
    for (int frame = 0; frame < 30; ++frame)
        CHECK(tick() == second);

    // A tap that starts and ends between two frames shows its Strike and its Lift together.
    live.receiveExternalMidi("keyboard", juce::MidiMessage::noteOn(3, 64, 90.0F / 127.0F));
    live.receiveExternalMidi("keyboard", juce::MidiMessage::noteOff(3, 64, 40.0F / 127.0F));
    const auto tap = tick();
    const auto found = std::find_if(tap.begin(), tap.end(), [](const auto& note) { return note.note == 64; });
    REQUIRE(found != tap.end());
    CHECK(found->attack);
    CHECK(found->released);
    CHECK(found->lift == 40);
    const auto fading = tick();
    const auto faded = std::find_if(fading.begin(), fading.end(), [](const auto& note) { return note.note == 64; });
    REQUIRE(faded != fading.end());
    CHECK_FALSE(faded->attack);
    CHECK(faded->released);

    // A held note that the mapper read before a resume does not flash again.
    mapper.resume([&live] { return live.feedback(); });
    const auto resumed = tick();
    const auto held = std::find_if(resumed.begin(), resumed.end(), [](const auto& note) { return note.note == 60; });
    REQUIRE(held != resumed.end());
    CHECK_FALSE(held->attack);
}

TEST_CASE("a locked preset gives its lock reason and keeps the real dependency state")
{
    TestDirectory directory;
    const auto factoryRoot = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    app::PresetSession session(factoryRoot);
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(
            reloads, macroCalls, generation, fields, preserve));

    const auto hasNotice = [](const ui::ControlModel& model, ui::HelpNoticeKind kind)
    {
        return std::any_of(
            model.help->notices.begin(), model.help->notices.end(),
            [kind](const ui::HelpNotice& notice) { return notice.kind == kind; });
    };

    // Sync on keeps LFO Frequency editable in the draft.
    REQUIRE(wiring.control({
        "LFO 1 BPM Sync Enabled",
        ui::ControlGesture::Commit,
        1.0
    }).changed);
    const auto* frequency = ui::findControl("LFO 1 Frequency");
    const auto* cutoff = ui::findControl("Filter 1 Cutoff");
    REQUIRE(frequency != nullptr);
    REQUIRE(cutoff != nullptr);
    REQUIRE(ui::fieldValue(editor.values, *frequency).dependenciesHold);
    const auto draft = ui::makeControlModel(
        *frequency, ui::fieldValue(editor.values, *frequency));
    REQUIRE(draft.help.has_value());
    CHECK_FALSE(hasNotice(draft, ui::HelpNoticeKind::DisabledDependency));
    CHECK(ui::makeControlModel(
        *cutoff, ui::fieldValue(editor.values, *cutoff)).enabled);

    auto bytes = *session.document()->bytes();
    const auto write = [](const std::filesystem::path& path, const std::string& text)
    {
        std::ofstream output(path, std::ios::binary);
        output << text;
    };
    const auto factoryFile = factoryRoot / "factory.equatorpreset";
    write(factoryFile, bytes);
    // Preset format 2.0.9 opens as play-only.
    const auto replace = [&bytes](const std::string& from, const std::string& to)
    {
        const auto found = bytes.find(from);
        REQUIRE(found != std::string::npos);
        bytes.replace(found, from.size(), to);
    };
    replace("2.0.11", "2.0.9");
    replace(" description=\"\"", "");
    const auto macros = bytes.find("  <MacroValues/>");
    if (macros != std::string::npos)
        bytes.erase(macros, bytes.find('\n', macros) + 1 - macros);
    const auto playOnlyFile = directory.path() / "play-only.equatorpreset";
    write(playOnlyFile, bytes);

    const auto checkLocked = [&](
        ui::HelpNoticeKind kind, const juce::String& nextAction)
    {
        for (const auto* spec : { frequency, cutoff })
        {
            CAPTURE(spec->schemaId);
            const auto field = ui::fieldValue(editor.values, *spec);
            CHECK(field.presetLocked);
            const auto model = ui::makeControlModel(*spec, field);
            CHECK_FALSE(model.enabled);
            CHECK_FALSE(ui::fieldEditable(*spec, field));
            REQUIRE(model.help.has_value());
            REQUIRE_FALSE(model.help->notices.empty());
            CHECK(model.help->notices.front().kind == kind);
            CHECK(model.help->notices.front().reason.isNotEmpty());
            CHECK(model.help->notices.front().nextAction == nextAction);
            CHECK_FALSE(hasNotice(model, ui::HelpNoticeKind::DisabledDependency));
        }
        // The lock owns the disabled reason. Frequency has no Sync dependency.
        CHECK(ui::fieldValue(editor.values, *frequency).dependenciesHold);
        CHECK(ui::fieldValue(editor.values, *cutoff).dependenciesHold);
    };

    // A factory 2.0.11 preset accepts edits, so no field is locked.
    REQUIRE(session.open(factoryFile).ok);
    REQUIRE(session.editable());
    wiring.sync();
    CHECK_FALSE(ui::fieldValue(editor.values, *cutoff).presetLocked);
    CHECK(ui::makeControlModel(*cutoff, ui::fieldValue(editor.values, *cutoff)).enabled);

    REQUIRE(session.open(playOnlyFile).ok);
    REQUIRE_FALSE(session.editable());
    wiring.sync();
    checkLocked(ui::HelpNoticeKind::PlayOnly,
                "Open a preset in format 2.0.6 to 2.0.11 to edit.");
}

TEST_CASE("structural edits make one commit, one reload, and exact-byte undo/redo")
{
    app::PresetSession session;
    app::PresetHistory history;
    history.observe(session);

    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));

    const auto doc0Bytes = *session.document()->bytes();
    CHECK_FALSE(session.unsaved());
    CHECK_FALSE(history.canUndo());

    // 1. Add Bitcrusher to slot 1 -> 1 commit, 1 reload, 1 undo step, unsaved = true.
    const auto r1 = wiring.effectType(1, preset::EffectType::Bitcrusher, wiring.documentGeneration());
    REQUIRE(r1.ok());
    REQUIRE(r1.changed);
    CHECK(reloads == 1);
    CHECK(session.unsaved());
    history.observe(session);
    CHECK(history.canUndo());
    const auto doc1Bytes = *session.document()->bytes();

    // No-op: same effect type makes no commit, no reload, no history step.
    const auto rNoop = wiring.effectType(1, preset::EffectType::Bitcrusher, wiring.documentGeneration());
    CHECK(rNoop.ok());
    CHECK_FALSE(rNoop.changed);
    CHECK(reloads == 1);
    history.observe(session);

    // 2. Move slot 1 to slot 3.
    const auto r2 = wiring.effectMove(1, 3, wiring.documentGeneration());
    REQUIRE(r2.ok());
    REQUIRE(r2.changed);
    CHECK(reloads == 2);
    history.observe(session);

    // 3. Add a modulation route to Bitcrusher Drive (Effect 3:0).
    const auto r3 = wiring.addConnection("LFO 1:0", "Effect 3:0", wiring.documentGeneration());
    REQUIRE(r3.ok());
    REQUIRE(r3.changed);
    CHECK(reloads == 3);
    history.observe(session);

    // Duplicate route add is a no-op.
    const auto rDup = wiring.addConnection("LFO 1:0", "Effect 3:0", wiring.documentGeneration());
    CHECK(rDup.ok());
    CHECK_FALSE(rDup.changed);
    CHECK(reloads == 3);

    // 4. Remove the added route (last connection).
    const auto lastConn = session.document()->connections().size() - 1;
    const auto r4 = wiring.removeConnection(lastConn, wiring.documentGeneration());
    REQUIRE(r4.ok());
    REQUIRE(r4.changed);
    CHECK(reloads == 4);
    history.observe(session);

    // 5. Wavetable choice on Source 1.
    const auto r5 = wiring.wavetableChoice(
        1, "0b4c845e23f54619b4c94fee7c823a28", std::string("Digi Wow"), wiring.documentGeneration());
    REQUIRE(r5.ok());
    REQUIRE(r5.changed);
    CHECK(reloads == 5);
    history.observe(session);

    // 6. Keytracking point add, move, remove on curve 1.
    const auto r6 = wiring.addKeytrackingPoint(1, "0.5", "0.75", wiring.documentGeneration());
    REQUIRE(r6.ok());
    REQUIRE(r6.changed);
    CHECK(reloads == 6);
    history.observe(session);

    const auto r7 = wiring.moveKeytrackingPoint(1, 1, "0.4", "0.6", wiring.documentGeneration());
    REQUIRE(r7.ok());
    REQUIRE(r7.changed);
    CHECK(reloads == 7);
    history.observe(session);

    const auto r8 = wiring.removeKeytrackingPoint(1, 1, wiring.documentGeneration());
    REQUIRE(r8.ok());
    REQUIRE(r8.changed);
    CHECK(reloads == 8);
    history.observe(session);

    // Undo all 8 steps back to doc0 and verify exact bytes and unsaved marker.
    for (int step = 0; step < 8; ++step)
    {
        REQUIRE(history.undo(session).ok);
        wiring.documentReplaced(true);
    }
    CHECK(*session.document()->bytes() == doc0Bytes);
    CHECK_FALSE(session.unsaved());
    CHECK_FALSE(history.canUndo());
    CHECK(history.canRedo());

    // Redo step 1 restores doc1Bytes exactly and sets unsaved again.
    REQUIRE(history.redo(session).ok);
    wiring.documentReplaced(true);
    CHECK(*session.document()->bytes() == doc1Bytes);
    CHECK(session.unsaved());
}

TEST_CASE("structural edits surface settings-reset and missing-destination warnings")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));

    // Add Bitcrusher to slot 1 and a route to its Drive (Effect 1:0).
    REQUIRE(wiring.effectType(1, preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
    REQUIRE(wiring.addConnection("LFO 1:0", "Effect 1:0", wiring.documentGeneration()).changed);

    // Changing slot 1 to Empty leaves the route in place and returns missing-destination.
    const auto effectChanged = wiring.effectType(1, preset::EffectType::Empty, wiring.documentGeneration());
    REQUIRE(effectChanged.ok());
    REQUIRE(effectChanged.changed);
    REQUIRE_FALSE(effectChanged.warnings.empty());
    CHECK(effectChanged.warnings.front().code == "missing-destination");

    // Switching Source 1 from Wavetable to Noise returns settings-reset.
    const auto sourceChanged = wiring.sourceType(1, preset::SourceType::Noise, wiring.documentGeneration());
    REQUIRE(sourceChanged.ok());
    REQUIRE(sourceChanged.changed);
    const auto hasSettingsReset = std::any_of(
        sourceChanged.warnings.begin(), sourceChanged.warnings.end(),
        [](const preset::PlanResult::Warning& w) { return w.code == "settings-reset"; });
    CHECK(hasSettingsReset);
}

TEST_CASE("native source type transitions preserve field support")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(
        session, editor, std::make_unique<NativeEditorEngine>(sent));
    const auto heard = solstice::synth::runtimePresetParameterIds(*session.document());
    const std::array<preset::SourceType, 6> transitions {
        preset::SourceType::Noise,
        preset::SourceType::Wavetable,
        preset::SourceType::Sampler,
        preset::SourceType::Wavetable,
        preset::SourceType::Granular,
        preset::SourceType::Wavetable
    };

    std::array<std::chrono::milliseconds, transitions.size()> timings {};
    std::size_t step = 0;
    for (const auto type : transitions)
    {
        const auto started = std::chrono::steady_clock::now();
        const auto result = wiring.sourceType(
            1, type, wiring.documentGeneration());
        timings[step++] = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        REQUIRE(result.ok());
        REQUIRE(result.changed);
        CHECK_FALSE(result.warnings.empty());
        const auto fresh =
            solstice::synth::runtimePresetParameterIds(*session.document());
        CHECK(fresh == heard);
        for (const auto& [id, field] : editor.values)
        {
            if (! field.present)
                continue;
            const bool supported =
                std::binary_search(fresh.begin(), fresh.end(), id.toStdString());
            CHECK_MESSAGE(field.presetLocked != supported, id.toStdString());
        }
    }

    // The replacement changes the Source ID set without changing any non-source input to the cached probe.
    const auto alteredPlan = preset::planSourceType(
        *session.document(), 2, preset::SourceType::Granular);
    REQUIRE(alteredPlan.valid());
    const auto altered = preset::apply(
        *session.document(), alteredPlan.plan);
    REQUIRE(altered.valid());
    REQUIRE(session.restoreDocument(
        altered.document, std::nullopt, app::PresetSource::Draft, {}).ok);
    wiring.documentReplaced(true);
    const auto alteredFresh =
        solstice::synth::runtimePresetParameterIds(*session.document());
    CHECK(alteredFresh == heard);
    for (const auto& [id, field] : editor.values)
    {
        if (! field.present)
            continue;
        const bool supported =
            std::binary_search(
                alteredFresh.begin(), alteredFresh.end(), id.toStdString());
        CHECK_MESSAGE(field.presetLocked != supported, id.toStdString());
    }

    if (juce::SystemStats::getEnvironmentVariable(
            "SOLSTICE_TEST_PROFILE", {}).isNotEmpty())
        for (const auto timing : timings)
            std::cerr << "source-transition-ms " << timing.count() << "\n";
    CHECK(sent.size() == transitions.size() + 1);
}

TEST_CASE("a weighted MPE route add is one reload and one undo step, and inert adds and deletes write nothing")
{
    app::PresetSession session;
    app::PresetHistory history;
    history.observe(session);
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));
    const auto original = *session.document()->bytes();

    const auto staleGeneration = wiring.documentGeneration();
    const auto added = wiring.addConnection("Press 2:0", "Amp Envelope:4", wiring.documentGeneration(), 0.25);
    REQUIRE(added.ok());
    REQUIRE(added.changed);
    CHECK(reloads == 1);
    history.observe(session);
    CHECK(session.document()->bytes()->find("source=\"Press 2:0\" dest=\"Amp Envelope:4\" weight=\"0.25\"")
          != std::string::npos);
    const auto afterAdd = *session.document()->bytes();

    // A duplicate pair and a stale delete change no bytes and reload nothing.
    CHECK_FALSE(wiring.addConnection("Press 2:0", "Amp Envelope:4", wiring.documentGeneration(), 0.5).changed);
    const auto index = wiring.findConnection("Press 2:0", "Amp Envelope:4");
    REQUIRE(index);
    const auto stale = wiring.removeConnection(*index, staleGeneration);
    CHECK_FALSE(stale.ok());
    CHECK(*session.document()->bytes() == afterAdd);
    CHECK(reloads == 1);

    // One undo step returns the original bytes.
    REQUIRE(history.undo(session).ok);
    wiring.documentReplaced(true);
    CHECK(*session.document()->bytes() == original);
    CHECK_FALSE(history.canUndo());
}

TEST_CASE("the matrix draft adds the chosen source and destination")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));

    const auto& modulation = editor.synth.modulation;
    const auto sourceIndex = modulation.sources.indexOf("LFO 5");
    const auto destinationIndex =
        modulation.destinations.indexOf("Amp Envelope Level");
    REQUIRE(sourceIndex >= 0);
    REQUIRE(destinationIndex >= 0);
    CAPTURE(sourceIndex);
    CAPTURE(destinationIndex);
    const auto eventId =
        "route.add." + juce::String(sourceIndex) + "."
        + juce::String(destinationIndex);
    CAPTURE(eventId);
    const auto result = wiring.synth(ui::ControlEvent {
        eventId,
        ui::ControlGesture::Commit, 0.0 });
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(result.changed);
    CHECK(reloads == 1);
    REQUIRE(session.document()->connections().size() > 0);
    const auto connection =
        wiring.findConnection("LFO 5:0", "Amp Envelope:4");
    CHECK(connection.has_value());
}

TEST_CASE("Macro 1 to Filter 1 Cutoff starts at +50% and a duplicate keeps the edited amount")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(session, editor, testHost(reloads, macroCalls, generation, fields, preserve));
    const auto& matrix = editor.synth.modulation;
    const auto source = matrix.sources.indexOf("Macro 1");
    const auto target = matrix.destinations.indexOf("Filter 1 Cutoff");
    REQUIRE(source >= 0);
    REQUIRE(target >= 0);
    const ui::ControlEvent add { "route.add." + juce::String(source) + "." + juce::String(target),
                                 ui::ControlGesture::Commit, 0.0 };
    REQUIRE(wiring.synth(add).changed);
    const auto index = wiring.findConnection("Macro:0", "Filter 1:0");
    REQUIRE(index.has_value());
    CHECK(matrix.connections.at(*index).weight == doctest::Approx(0.5));
    REQUIRE(wiring.connectionWeight(*index, session.revision(), -0.25).changed);
    CHECK_FALSE(wiring.synth(add).changed);
    CHECK(matrix.connections.at(*index).weight == doctest::Approx(-0.25));
    REQUIRE(wiring.removeConnection(*index, wiring.documentGeneration()).changed);
    CHECK_FALSE(wiring.findConnection("Macro:0", "Filter 1:0").has_value());
}

TEST_CASE("stale structural actions after undo or document replacement are inert")
{
    app::PresetSession session;
    app::PresetHistory history;
    history.observe(session);

    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));

    const auto staleGen = wiring.documentGeneration();
    REQUIRE(wiring.effectType(1, preset::EffectType::Bitcrusher, staleGen).changed);
    history.observe(session);
    REQUIRE(history.undo(session).ok);
    wiring.documentReplaced(true);

    const auto beforeLate = *session.document()->bytes();
    const auto reloadsBeforeLate = reloads;

    // Late action with staleGen after undo must be rejected and make no change or reload.
    const auto lateAfterUndo = wiring.effectType(1, preset::EffectType::Chorus, staleGen);
    CHECK_FALSE(lateAfterUndo.ok());
    CHECK_FALSE(lateAfterUndo.changed);
    CHECK(*session.document()->bytes() == beforeLate);
    CHECK(reloads == reloadsBeforeLate);

    // Capture current generation, then replace the document with newDocument().
    const auto beforeNewGen = wiring.documentGeneration();
    REQUIRE(session.newDocument().ok);
    wiring.documentReplaced(false);
    const auto afterNewBytes = *session.document()->bytes();
    const auto reloadsAfterNew = reloads;

    const auto lateAfterNew = wiring.wavetableChoice(
        1, "0b4c845e23f54619b4c94fee7c823a28", std::string("Digi Wow"), beforeNewGen);
    CHECK_FALSE(lateAfterNew.ok());
    CHECK_FALSE(lateAfterNew.changed);
    CHECK(*session.document()->bytes() == afterNewBytes);
    CHECK(reloads == reloadsAfterNew);
}

TEST_CASE("page events reach the structural plans: effect settings, routes, keytracking, and source type")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));
    REQUIRE(editor.synth.structuralEdits);

    // An effect setting without a catalog entry writes through the effect setting range.
    REQUIRE(wiring.effectType(1, preset::EffectType::Chorus, wiring.documentGeneration()).changed);
    const auto setting = preset::effectSettings(preset::EffectType::Chorus).front();
    const auto middle = (setting.minimum + setting.maximum) / 2.0;
    const auto id = "Effect 1 " + setting.name;
    const auto effect = wiring.control({ juce::String(id), ui::ControlGesture::Commit, middle });
    INFO(effect.error);
    REQUIRE(effect.ok());
    CHECK(effect.changed);
    CHECK(std::stod(parameter(*session.document(), id)) == doctest::Approx(middle).epsilon(0.01));

    // MOD MATRIX: add a free route, change its amount, and delete it.
    const auto routes = session.document()->connections().size();
    std::vector<std::pair<std::string, std::string>> old;
    for (const auto& connection : session.document()->connections())
        old.emplace_back(connection.source, connection.destination);
    const auto added = wiring.synth(ui::ControlEvent { "route.add", ui::ControlGesture::Commit, 0.0 });
    REQUIRE(added.ok());
    REQUIRE(session.document()->connections().size() == routes + 1);
    std::pair<std::string, std::string> pair;
    for (const auto& connection : session.document()->connections())
        if (std::find(old.begin(), old.end(), std::make_pair(connection.source, connection.destination)) == old.end())
            pair = { connection.source, connection.destination };
    REQUIRE_FALSE(pair.first.empty());
    const auto position = wiring.findConnection(pair.first, pair.second);
    REQUIRE(position.has_value());
    const auto route = "route." + std::to_string(*position);
    REQUIRE(wiring.synth(ui::ControlEvent { juce::String(route + ".weight"), ui::ControlGesture::Commit, 0.25 }).changed);
    CHECK(std::stod(session.document()->connections()[*position].weight.value) != 0.0);
    REQUIRE(wiring.synth(ui::ControlEvent { juce::String(route + ".delete"), ui::ControlGesture::Commit, 0.0 }).changed);
    CHECK(session.document()->connections().size() == routes);
    CHECK_FALSE(wiring.findConnection(pair.first, pair.second).has_value());

    // Keytracking: a committed add, move, and remove change the point count of curve 1.
    REQUIRE_FALSE(editor.synth.keytracking.empty());
    const auto points = editor.synth.keytracking.front().points.size();
    ui::NodeEvent node { "keytracking.1", -1, ui::ControlGesture::Commit, { 0.5, 0.75 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    REQUIRE(editor.synth.keytracking.front().points.size() == points + 1);
    node = { "keytracking.1", 1, ui::ControlGesture::Preview, { 0.4, 0.6 }, ui::NodeChange::Move };
    CHECK_FALSE(wiring.synth(node).changed);
    node.gesture = ui::ControlGesture::Commit;
    REQUIRE(wiring.synth(node).changed);
    CHECK(editor.synth.keytracking.front().points[1].x == doctest::Approx(0.4));
    node = { "keytracking.1", 1, ui::ControlGesture::Commit, {}, ui::NodeChange::Remove };
    REQUIRE(wiring.synth(node).changed);
    CHECK(editor.synth.keytracking.front().points.size() == points);

    // The source type preview gives the settings-reset warning and writes nothing.
    const auto before = *session.document()->bytes();
    const auto preview = wiring.previewSourceType(1, preset::SourceType::Noise);
    REQUIRE(preview.ok());
    CHECK_FALSE(preview.changed);
    CHECK(std::any_of(preview.warnings.begin(), preview.warnings.end(),
                      [](const auto& warning) { return warning.code == "settings-reset"; }));
    CHECK(*session.document()->bytes() == before);
    CHECK(app::presetWarningText(preview.warnings).find("resets") != std::string::npos);

    // The planner changes Wavetable to Sampler and Sampler to Noise.
    REQUIRE(wiring.synth(ui::ControlEvent { "Source 1 Type", ui::ControlGesture::Commit, 1.0 }).changed);
    CHECK(parameter(*session.document(), "Source 1 Type").rfind("1", 0) == 0);
    REQUIRE(wiring.synth(ui::ControlEvent { "Source 1 Type", ui::ControlGesture::Commit, 2.0 }).changed);
    CHECK(parameter(*session.document(), "Source 1 Type").rfind("2", 0) == 0);
}

TEST_CASE("the Pitch Bend or Glide switch writes the Glidetracking connection of its source")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(
        session, editor,
        testHost(reloads, macroCalls, generation, fields, preserve));
    REQUIRE(editor.synth.structuralEdits);

    const std::string glide = "Glidetracking:0";
    const std::string pitch = "Source 2:1";
    const auto event = [](double value, ui::ControlGesture gesture = ui::ControlGesture::Commit)
    { return ui::ControlEvent { "Source 2 Pitch Bend", gesture, value }; };

    // Start from on, so the test does not depend on the start preset.
    if (! wiring.findConnection(glide, pitch))
        REQUIRE(wiring.synth(event(1.0)).changed);
    REQUIRE(editor.synth.sourceGlide.size() == 6);
    CHECK(editor.synth.sourceGlide[1]);
    const auto routes = session.document()->connections().size();

    // A preview writes nothing. Off removes the connection, and a second off does nothing.
    CHECK_FALSE(wiring.synth(event(0.0, ui::ControlGesture::Preview)).changed);
    REQUIRE(wiring.findConnection(glide, pitch).has_value());
    const auto off = wiring.synth(event(0.0));
    INFO(off.error);
    REQUIRE(off.changed);
    CHECK_FALSE(wiring.findConnection(glide, pitch).has_value());
    CHECK(session.document()->connections().size() == routes - 1);
    CHECK_FALSE(editor.synth.sourceGlide[1]);
    const auto again = wiring.synth(event(0.0));
    CHECK(again.ok());
    CHECK_FALSE(again.changed);

    // On adds the connection back with the full amount.
    const auto on = wiring.synth(event(1.0));
    INFO(on.error);
    REQUIRE(on.changed);
    const auto found = wiring.findConnection(glide, pitch);
    REQUIRE(found.has_value());
    CHECK(std::stod(session.document()->connections()[*found].weight.value) == doctest::Approx(1.0));
    CHECK(editor.synth.sourceGlide[1]);
    CHECK(session.document()->connections().size() == routes);
}
TEST_CASE("a transfer function node move writes only the node values, and a stale or locked edit keeps the bytes")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    int reloads = 0;
    int macroCalls = 0;
    std::uint64_t generation = 1;
    std::vector<host::PresetReadbackField> fields;
    bool preserve = false;
    app::PresetWiring wiring(session, editor, testHost(reloads, macroCalls, generation, fields, preserve));

    REQUIRE(wiring.addConnection("LFO 1:0", "Filter 1:0", wiring.documentGeneration()).changed);
    const auto index = session.document()->connections().size() - 1;
    const auto nodes = session.document()->connections()[index].nodes;
    REQUIRE(nodes.size() >= 2);
    const auto reloadsBefore = reloads;

    // An end node keeps its stored x. Only the y value bytes change.
    const auto before = *session.document()->bytes();
    const auto span = nodes.front().y.valueSpan;
    const auto moved = wiring.connectionNode(index, session.revision(), 0, 0.75, -0.25);
    REQUIRE(moved.ok());
    REQUIRE(moved.changed);
    CHECK(reloads == reloadsBefore + 1);
    const auto after = *session.document()->bytes();
    const auto& node = session.document()->connections()[index].nodes.front();
    CHECK(node.x.value == nodes.front().x.value);
    CHECK(node.y.value == "-0.25");
    CHECK(after.compare(0, span.start, before, 0, span.start) == 0);
    const auto tail = before.size() - span.end;
    CHECK(after.compare(after.size() - tail, tail, before, before.size() - tail, tail) == 0);

    // The same values make no edit and no reload.
    const auto same = wiring.connectionNode(index, session.revision(), 0, 0.75, -0.25);
    CHECK(same.ok());
    CHECK_FALSE(same.changed);
    CHECK(reloads == reloadsBefore + 1);

    // A revision from before the edit can name a different connection, so it is rejected.
    const auto stale = wiring.connectionNode(index, session.revision() - 1, 0, 0.0, 0.5);
    CHECK_FALSE(stale.ok());
    CHECK(*session.document()->bytes() == after);

    // A node that the connection does not have is rejected.
    CHECK_FALSE(wiring.connectionNode(index, session.revision(), nodes.size(), 0.0, 0.5).ok());
    CHECK(*session.document()->bytes() == after);
    CHECK(reloads == reloadsBefore + 1);
}

TEST_CASE("a route curve bend previews, commits as one undo step, and inner nodes add and remove")
{
    app::PresetSession session;
    app::PresetHistory history;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    REQUIRE(wiring.addConnection("LFO 1:0", "Filter 1:0", wiring.documentGeneration()).changed);
    history.observe(session);
    const auto index = session.document()->connections().size() - 1;
    const auto last = session.document()->connections()[index].nodes.size() - 1;
    const auto before = *session.document()->bytes();
    const auto coef = [index](const preset::PresetDocument& document, std::size_t node)
    {
        const auto& value = document.connections()[index].nodes[node].coef;
        return value ? value->value : std::string {};
    };

    // A Preview plays the bend and keeps the document. A Cancel plays the stored bytes again.
    const auto sentBefore = sent.size();
    CHECK(wiring.connectionBend(index, session.revision(), 0, 0.5, ui::ControlGesture::Preview).ok());
    REQUIRE(sent.size() == sentBefore + 1);
    CHECK(coef(*sent.back(), 0) == "0.5");
    CHECK(*session.document()->bytes() == before);
    CHECK(wiring.connectionBend(index, session.revision(), 0, 0.5, ui::ControlGesture::Cancel).ok());
    REQUIRE(sent.size() == sentBefore + 2);
    CHECK(*sent.back()->bytes() == before);

    const auto bent = wiring.connectionBend(index, session.revision(), 0, 0.5, ui::ControlGesture::Commit);
    REQUIRE(bent.ok());
    REQUIRE(bent.changed);
    history.observe(session);
    CHECK(coef(*session.document(), 0) == "0.5");
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == before);
    REQUIRE(history.redo(session).ok);
    CHECK(coef(*session.document(), 0) == "0.5");

    // The last node starts no segment, so it has no bend.
    const auto bentBytes = *session.document()->bytes();
    CHECK_FALSE(wiring.connectionBend(index, session.revision(), last, 0.5, ui::ControlGesture::Commit).ok());
    CHECK(*session.document()->bytes() == bentBytes);

    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.5, 0.25).changed);
    auto nodes = session.document()->connections()[index].nodes;
    REQUIRE(nodes.size() == last + 2);
    CHECK(nodes[1].x.value == "0.5");
    CHECK(nodes[1].y.value == "0.25");

    // An end node stays. An inner node goes.
    const auto added = *session.document()->bytes();
    CHECK_FALSE(wiring.connectionNodeRemove(index, session.revision(), 0).ok());
    CHECK(*session.document()->bytes() == added);
    REQUIRE(wiring.connectionNodeRemove(index, session.revision(), 1).changed);
    CHECK(session.document()->connections()[index].nodes.size() == last + 1);
}

TEST_CASE("a route curve reset is one undo step and the copy text holds the curve nodes")
{
    app::PresetSession session;
    app::PresetHistory history;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    REQUIRE(wiring.addConnection("LFO 1:0", "Filter 1:0", wiring.documentGeneration()).changed);
    history.observe(session);
    const auto index = session.document()->connections().size() - 1;
    const auto straight = *session.document()->bytes();

    CHECK_FALSE(wiring.connectionCurveReset(index, session.revision()).changed);
    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.5, 0.25).changed);
    history.observe(session);
    REQUIRE(wiring.connectionBend(index, session.revision(), 0, 0.5, ui::ControlGesture::Commit).changed);
    history.observe(session);
    const auto bent = *session.document()->bytes();

    const auto text = wiring.connectionCurveText(index, session.revision());
    REQUIRE(text);
    CHECK(text->find("<NODE x=\"0.0\" y=\"0.0\" coef=\"0.5\"/>") != std::string::npos);
    CHECK(text->find("<NODE x=\"0.5\" y=\"0.25\"") != std::string::npos);
    CHECK(text->find("<CONNECTION") == std::string::npos);
    CHECK_FALSE(wiring.connectionCurveText(index, session.revision() + 1));

    const auto sentBefore = sent.size();
    CHECK_FALSE(wiring.connectionCurveReset(index, session.revision() + 1).ok());
    CHECK(*session.document()->bytes() == bent);
    CHECK(sent.size() == sentBefore);

    REQUIRE(wiring.connectionCurveReset(index, session.revision()).changed);
    history.observe(session);
    CHECK(*session.document()->bytes() == straight);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == bent);
}

TEST_CASE("route point drags, insertions, and deletions are one undo step each, and a vertical step survives a save")
{
    TestDirectory directory;
    app::PresetSession session;
    app::PresetHistory history;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    REQUIRE(wiring.addConnection("LFO 1:0", "Filter 1:0", wiring.documentGeneration()).changed);
    history.observe(session);
    const auto index = session.document()->connections().size() - 1;
    const auto straight = *session.document()->bytes();

    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.5, 0.25).changed);
    history.observe(session);
    const auto one = *session.document()->bytes();
    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.75, 0.75).changed);
    history.observe(session);
    const auto two = *session.document()->bytes();
    // Drag the second inner point onto the input of the first to make a vertical step.
    REQUIRE(wiring.connectionNode(index, session.revision(), 2, 0.5, 0.75).changed);
    history.observe(session);
    const auto step = *session.document()->bytes();
    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.25, 0.5).changed);
    history.observe(session);
    REQUIRE(wiring.connectionNodeRemove(index, session.revision(), 1).changed);
    history.observe(session);

    REQUIRE(history.undo(session).ok);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == step);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == two);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == one);
    REQUIRE(history.undo(session).ok);
    CHECK(*session.document()->bytes() == straight);
    for (int redo = 0; redo < 3; ++redo)
        REQUIRE(history.redo(session).ok);
    CHECK(*session.document()->bytes() == step);

    const auto file = directory.path() / "step.equatorpreset";
    REQUIRE(session.saveAs(file, false).ok);
    const auto saved = *session.document()->bytes();
    app::PresetSession reopened;
    REQUIRE(reopened.open(file).ok);
    CHECK(*reopened.document()->bytes() == saved);
    std::vector<ui::GraphPoint> points;
    std::vector<double> bends;
    for (const auto& node : reopened.document()->connections()[index].nodes)
    {
        points.push_back({ std::stod(node.x.value), std::stod(node.y.value) });
        bends.push_back(node.coef ? std::stod(node.coef->value) : 0.0);
    }
    REQUIRE(points.size() == 4);
    CHECK(points[1].x == points[2].x);
    // The first point at the tie gives the output. The next segment starts from the last point.
    CHECK(editor::curveOutput(points, bends, 0.5).value_or(-1.0) == doctest::Approx(0.25));
    CHECK(editor::curveOutput(points, bends, 0.5001).value_or(-1.0) == doctest::Approx(0.75).epsilon(0.001));
}

TEST_CASE("a curve point drag plays each preview, and Escape writes nothing and plays the stored curve")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    ui::NodeEvent node { "expression.PRESS0", -1, ui::ControlGesture::Commit, { 0.5, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    const auto before = *session.document()->bytes();
    const auto revision = session.revision();
    const auto sentBefore = sent.size();

    node = { "expression.PRESS0", 1, ui::ControlGesture::Preview, { 0.75, 0.5 }, ui::NodeChange::Move };
    CHECK(wiring.synth(node).ok());
    REQUIRE(sent.size() == sentBefore + 1);
    const auto press = [](const preset::PresetDocument& document)
    {
        const auto& curves = document.expressionCurves();
        return *std::find_if(curves.begin(), curves.end(), [](const auto& curve) { return curve.name == "PRESS0"; });
    };
    CHECK(press(*sent.back()).points[1].x.value == "0.75");
    node.gesture = ui::ControlGesture::Cancel;
    CHECK(wiring.synth(node).ok());
    CHECK_FALSE(wiring.synth(node).changed);
    REQUIRE(sent.size() == sentBefore + 2);
    CHECK(*sent.back()->bytes() == before);
    CHECK(*session.document()->bytes() == before);
    CHECK(session.revision() == revision);

    REQUIRE(wiring.addConnection("LFO 1:0", "Filter 1:0", wiring.documentGeneration()).changed);
    const auto index = session.document()->connections().size() - 1;
    REQUIRE(wiring.connectionNodeAdd(index, session.revision(), 0.5, 0.25).changed);
    const auto routeBytes = *session.document()->bytes();
    const auto routeSent = sent.size();
    CHECK(wiring.connectionNode(index, session.revision(), 1, 0.6, 0.5, ui::ControlGesture::Preview).ok());
    REQUIRE(sent.size() == routeSent + 1);
    CHECK(sent.back()->connections()[index].nodes[1].x.value == "0.6");
    CHECK(*session.document()->bytes() == routeBytes);
    CHECK(wiring.connectionNode(index, session.revision(), 1, 0.6, 0.5, ui::ControlGesture::Cancel).ok());
    REQUIRE(sent.size() == routeSent + 2);
    CHECK(*sent.back()->bytes() == routeBytes);
    CHECK(*session.document()->bytes() == routeBytes);
}

TEST_CASE("an Expression curve bend writes the point coef and the editor trace comes from the synth evaluator")
{
    app::PresetSession session;
    auto editor = app::makeEditorViewState();
    std::vector<std::shared_ptr<const preset::PresetDocument>> sent;
    app::PresetWiring wiring(session, editor, std::make_unique<NativeEditorEngine>(sent));
    ui::NodeEvent node { "expression.STRIKE0", -1, ui::ControlGesture::Commit, { 0.5, 0.25 }, ui::NodeChange::Add };
    REQUIRE(wiring.synth(node).changed);
    const auto before = *session.document()->bytes();

    node = { "expression.STRIKE0", 0, ui::ControlGesture::Preview, {}, ui::NodeChange::Bend, 0.5 };
    CHECK(wiring.synth(node).ok());
    CHECK(*session.document()->bytes() == before);
    node.gesture = ui::ControlGesture::Commit;
    REQUIRE(wiring.synth(node).changed);

    const auto& curves = session.document()->expressionCurves();
    const auto strike = std::find_if(curves.begin(), curves.end(), [](const auto& curve) { return curve.name == "STRIKE0"; });
    REQUIRE(strike != curves.end());
    REQUIRE(strike->points[0].coef);
    CHECK(strike->points[0].coef->value == "0.5");

    const auto& models = editor.synth.modulation.curves;
    const auto model = std::find_if(models.begin(), models.end(), [](const auto& curve) { return curve.id == "expression.STRIKE0"; });
    REQUIRE(model != models.end());
    REQUIRE(model->bends.size() == 3);
    CHECK(model->bends[0] == doctest::Approx(0.5));
    CHECK(model->trace.size() > model->points.size());

    const auto trace = editor::curveTrace({ { 0.0, 0.0 }, { 1.0, 1.0 } }, { 0.5, 0.0 }, true);
    const auto middle = std::find_if(trace.begin(), trace.end(), [](const auto& point) { return point.x == 0.5; });
    REQUIRE(middle != trace.end());
    CHECK(middle->y == doctest::Approx(0.7317073).epsilon(0.001));
    CHECK(editor::curveTrace({ { 0.0, 0.0 }, { 1.0, 1.0 } }, { 0.0, 0.0 }).empty());
}

TEST_CASE("the live markers read the latest note, and a route marker reads the expression curve output")
{
    editor::StructureChoices choices;
    choices.expression = { { "STRIKE0", 0.0, 1.0 }, { "GLIDE0", -1.0, 1.0 }, { "SLIDE0", -1.0, 1.0 },
                           { "PRESS0", 0.0, 1.0 }, { "LIFT0", 0.0, 1.0 } };
    editor::EngineFeedback feedback;
    CHECK_FALSE(editor::expressionMarkers(feedback, choices)[3]);

    // The newest voice gives the values. A centered bend and slide sit in the middle of a bipolar curve.
    feedback.noteCount = 3;
    feedback.notes[0] = {};
    feedback.notes[0].active = true;
    feedback.notes[0].voiceId = 1;
    feedback.notes[1].active = true;
    feedback.notes[1].voiceId = 5;
    feedback.notes[1].strikeVelocity = 127;
    feedback.notes[1].pressure = 127;
    feedback.notes[2].voiceId = 9;
    const auto markers = editor::expressionMarkers(feedback, choices);
    CHECK(markers[0].value_or(-1.0) == doctest::Approx(1.0));
    CHECK(markers[1].value_or(-1.0) == doctest::Approx(0.5));
    CHECK(markers[2].value_or(-1.0) == doctest::Approx(0.5));
    CHECK(markers[3].value_or(-1.0) == doctest::Approx(1.0));
    CHECK(markers[4].value_or(-1.0) == doctest::Approx(0.0));
    choices.expression[2] = { "SLIDE0", 0.0, 1.0 };
    CHECK(editor::expressionMarkers(feedback, choices)[2].value_or(-1.0) == doctest::Approx(64.0 / 127.0));

    // The route reads the output of the Press 2 Expression curve.
    ui::ModulationModel modulation;
    ui::DimensionCurveModel press;
    press.id = "expression.PRESS1";
    press.dimension = ui::MpeDimension::Press;
    press.instance = 1;
    press.points = { { 0.0, 0.0 }, { 1.0, 1.0 } };
    press.bends = { 0.5, 0.0 };
    modulation.curves.push_back(press);
    std::array<std::optional<double>, 5> live {};
    live[3] = 0.5;
    const ui::ModulationSourceId pressTwo { ui::ModulatorKind::Expression, 3, 1 };
    CHECK(editor::routeMarker(live, modulation, pressTwo).value_or(-1.0) == doctest::Approx(0.7317073));
    CHECK(editor::curveOutput(press.points, press.bends, 0.5).value_or(-1.0) == doctest::Approx(0.7317073));
    CHECK_FALSE(editor::routeMarker(live, modulation, { ui::ModulatorKind::Expression, 3, 0 }));
    CHECK_FALSE(editor::routeMarker(live, modulation, { ui::ModulatorKind::Envelope, 0 }));
    live[3].reset();
    CHECK_FALSE(editor::routeMarker(live, modulation, pressTwo));
}