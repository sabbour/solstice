#include "PresetWiring.h"

#include "LiveAudio.h"
#include "panels/SchemaControls.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
namespace app = solstice::app;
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

app::PresetWiringHost testHost(
    int& reloads,
    int& macroCalls,
    std::uint64_t& generation,
    std::vector<host::PresetReadbackField>& lastFields,
    bool& preserveLive)
{
    return {
        [&](
            std::shared_ptr<const preset::PresetDocument>,
            std::vector<host::PresetReadbackField> fields,
            const bool preserve)
        {
            ++reloads;
            lastFields = std::move(fields);
            preserveLive = preserve;
        },
        [&](const int, const double value)
        {
            ++macroCalls;
            return host::HostResult {
                value >= 0.0 && value <= 1.0
                    ? std::string {}
                    : std::string {
                        "The live macro value is invalid." }
            };
        },
        [&] { return generation; }
    };
}

} // namespace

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

    // Sync on: the LFO frequency no longer applies. In the editable draft its help names the setting that turns it on.
    REQUIRE(wiring.control({
        "LFO 1 BPM Sync Enabled",
        ui::ControlGesture::Commit,
        1.0
    }).changed);
    const auto* blocked = ui::findControl("LFO 1 Frequency");
    const auto* cutoff = ui::findControl("Filter 1 Cutoff");
    REQUIRE(blocked != nullptr);
    REQUIRE(cutoff != nullptr);
    REQUIRE_FALSE(ui::fieldValue(editor.values, *blocked).dependenciesHold);
    const auto draft = ui::makeControlModel(
        *blocked, ui::fieldValue(editor.values, *blocked));
    REQUIRE(draft.help.has_value());
    CHECK(hasNotice(draft, ui::HelpNoticeKind::DisabledDependency));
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
        for (const auto* spec : { blocked, cutoff })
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
        // The lock keeps the real dependency state of each field.
        CHECK_FALSE(ui::fieldValue(editor.values, *blocked).dependenciesHold);
        CHECK(ui::fieldValue(editor.values, *cutoff).dependenciesHold);
    };

    REQUIRE(session.open(factoryFile).ok);
    REQUIRE_FALSE(session.editable());
    wiring.sync();
    checkLocked(ui::HelpNoticeKind::FactoryReadOnly,
                "Use Save As to open an editable copy.");

    REQUIRE(session.open(playOnlyFile).ok);
    REQUIRE_FALSE(session.editable());
    wiring.sync();
    checkLocked(ui::HelpNoticeKind::PlayOnly,
                "Open a format 2.0.11 preset to edit.");
}