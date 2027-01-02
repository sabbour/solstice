#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <ostream> // Doctest needs the stream operator to print std::string_view.
#include <set>
#include <string_view>

namespace
{
using namespace solstice::ui;

bool endsWith(std::string_view value, std::string_view suffix)
{
    return value.size() >= suffix.size()
        && value.substr(value.size() - suffix.size()) == suffix;
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

const solstice::preset::ParameterRecord* findParameter(
    const solstice::preset::PresetDocument& document, std::string_view id)
{
    for (const auto& parameter : document.parameters())
        if (parameter.id == id)
            return &parameter;
    return nullptr;
}
} // namespace

TEST_CASE("Control catalog preserves the schema inventory and section order")
{
    const auto& catalog = controlCatalog();
    REQUIRE(catalog.size() == 458);
    CHECK(catalog.front().schemaId == "FMEnabled");
    CHECK(catalog[4].schemaId == "Octave Shift");
    CHECK(catalog[5].schemaId == "Source 1 Type");
    CHECK(catalog.back().schemaId == "Effects Bypass");

    std::set<std::string_view> ids;
    std::set<std::string_view> sections;
    for (const auto& spec : catalog)
    {
        CHECK(ids.insert(spec.schemaId).second);
        sections.insert(spec.section);
    }
    CHECK(sections.size() == 39);
    CHECK(controlsInSection("Source 1").size() == 42);
}

TEST_CASE("Control catalog keeps fixture values inside each range")
{
    for (const auto& spec : controlCatalog())
    {
        CAPTURE(spec.schemaId);
        CHECK(spec.fixtureValue >= spec.minimum);
        CHECK(spec.fixtureValue <= spec.maximum);
        if (spec.kind == ControlKind::Stepper)
        {
            const auto integer = static_cast<int>(spec.fixtureValue);
            CHECK(spec.fixtureValue == integer);
        }
        if (spec.fixtureValue < -1.0 || spec.fixtureValue > 1.0)
            CHECK(spec.kind == ControlKind::Stepper);
    }
}

TEST_CASE("Control catalog marks only confirmed ranges and enums as known")
{
    for (const auto& spec : controlCatalog())
    {
        CAPTURE(spec.schemaId);
        if (spec.editability == Editability::ReadOnly)
            CHECK_FALSE(spec.rangeKnown);
        else
            CHECK(spec.rangeKnown);
    }
}

TEST_CASE("Control catalog hides sampler and granular fields")
{
    for (const auto& spec : controlCatalog())
    {
        if (spec.schemaId.find("Sampler") != std::string_view::npos
            || spec.schemaId.find("Granular") != std::string_view::npos)
        {
            CAPTURE(spec.schemaId);
            CHECK(spec.placement == ControlPlacement::Hidden);
            CHECK(spec.editability == Editability::ReadOnly);
        }
    }
}

TEST_CASE("Control catalog uses toggle suffixes")
{
    for (const auto& spec : controlCatalog())
    {
        // Pre and post or absolute and relative choices are named modes, not on and off states.
        const auto namedModes = spec.choices.size() == 2 && spec.choices.front().label != "Off";
        if ((endsWith(spec.schemaId, "Enabled")
             || endsWith(spec.schemaId, "Mute")
             || endsWith(spec.schemaId, "Solo"))
            && !namedModes)
            CHECK(spec.kind == ControlKind::Toggle);
    }
}

TEST_CASE("Control catalog handles known and unknown lookups")
{
    const auto* control = findControl("Voice Count");
    REQUIRE(control != nullptr);
    CHECK(control->kind == ControlKind::Stepper);
    CHECK(control->fixtureValue == 16.0);
    CHECK(control->section == "Global");
    CHECK(control->label == "Voice Count");
    CHECK(control->fixtureText == "16.0");
    CHECK(findControl("Unknown control") == nullptr);
    CHECK(controlsInSection("Unknown section").empty());
}

TEST_CASE("Every control has help and captured display facts")
{
    const auto& catalog = controlCatalog();
    const auto& help = helpCatalog();
    // The 8 page and workflow topics of Slice B, the 54 top bar, dialog, and menu topics of Slice C-top-bar, the 3
    // SYNTH topics of Slice C-synth, the 60 lower workspace topics of Slice C-workspace, the 4 GLOBAL topics of
    // Slice C-global, the 5 unsaved dialog topics of Slice C-unsaved, the 40 INSTALL, crop, and onboarding topics of
    // Slice C-workflow, the 53 preset browser, SAVE AS, and banner topics of Slice D, and the 6 plug-in shell and MIDI
    // Settings topics of Solstice VST3 E, the 5 SEABOARD tab, page, and preset selector topics, the PRISM entry, and the
    // 2 update rows of the app menu, the 3 tuning selectors, Open ROLI folder on INSTALL, and the Tuning button.
    constexpr std::pair<std::string_view, std::string_view> prismSettings[] {
        {"audio.prism", "PRISM settings"},
        {"prism.noteModel", "Note model"},
        {"prism.license", "Review model license"},
        {"prism.tokens", "Get a read token"},
        {"prism.save-token", "Save token"},
        {"prism.remove-token", "Remove token"},
        {"prism.audio", "Audio and MIDI"}
    };
    CHECK(help.size() == catalog.size() + 8 + 54 + 3 + 60 + 4 + 5 + 40 + 53 + 6 + 5 + 1 + 2 + 3 + 1 + 1
                         + std::size(prismSettings));
    const auto checkHelp = [](std::string_view id, std::string_view title) {
        CAPTURE(id);
        const auto* topic = findHelp(id);
        REQUIRE(topic != nullptr);
        CHECK(topic->title == title);
        CHECK_FALSE(topic->summary.empty());
        CHECK_FALSE(topic->detail.empty());
    };
    for (const auto& [id, title] : prismSettings)
        checkHelp(id, title);
    checkHelp("workspace.macros.rename", "Rename macros");
    checkHelp("workspace.multimod.load", "Load Multi-mod");
    checkHelp("workspace.multimod.save", "Save Multi-mod as");
    checkHelp("workspace.notes.standard-channel", "MIDI CHANNEL");
    checkHelp("workspace.notes.standard-bend", "PITCHBEND RANGE");
    for (const auto& spec : catalog)
    {
        CAPTURE(spec.schemaId);
        const auto* topic = findHelp(spec.schemaId);
        REQUIRE(topic != nullptr);
        CHECK_FALSE(topic->title.empty());
        CHECK_FALSE(topic->summary.empty());
        CHECK_FALSE(topic->detail.empty());
    }
    CHECK(findHelp("Unknown help") == nullptr);
}

TEST_CASE("Help uses editor labels and exact formatted values")
{
    const auto* cutoff = findControl("Filter 1 Cutoff");
    const auto* coarse = findControl("Source 1 Coarse");
    const auto* sync = findControl("LFO 1 BPM Sync Enabled");
    const auto* shape = findControl("LFO 1 Wave Shape");
    REQUIRE(cutoff != nullptr);
    REQUIRE(coarse != nullptr);
    REQUIRE(sync != nullptr);
    REQUIRE(shape != nullptr);

    CHECK(findHelp(cutoff->schemaId)->title == "Cut");
    REQUIRE(findHelp(cutoff->schemaId)->relatedControlLabels.size() == 2);
    CHECK(findHelp(cutoff->schemaId)->relatedControlLabels[0] == "Filter type");
    CHECK(findHelp(cutoff->schemaId)->relatedControlLabels[1] == "Power");
    CHECK(findHelp(coarse->schemaId)->title == "Coarse");
    CHECK(findHelp(sync->schemaId)->title == "SYNC");
    CHECK(findHelp(shape->schemaId)->title == "Wave shape");

    CHECK(formatDisplayValue(*cutoff, 0.0) == "20 Hz");
    CHECK(formatDisplayValue(*cutoff, 0.5) == "548 Hz");
    CHECK(formatDisplayValue(*cutoff, 0.6) == "1.1 kHz");
    CHECK(formatDisplayValue(*cutoff, 1.0) == "15.0 kHz");
    CHECK(formatDisplayValue(*coarse, -1.0) == "-48");
    CHECK(formatDisplayValue(*coarse, -0.5) == "-24");
    CHECK(formatDisplayValue(*coarse, 1.0) == "48");
    CHECK(formatDisplayValue(*sync, 0.0) == "Off");
    CHECK(formatDisplayValue(*sync, 0.5) == "On");
    CHECK(formatDisplayValue(*sync, 1.0) == "On");
    CHECK(formatDisplayValue(*shape, 0.0) == "Square");
    CHECK(formatDisplayValue(*shape, 3.0) == "Sine");
    CHECK(formatDisplayValue(*shape, 6.0) == "Random SH");
}

TEST_CASE("Help keeps unconfirmed values as stored values")
{
    const auto* mapping = findControl("Pressure Mapping Coef");
    REQUIRE(mapping != nullptr);
    CHECK_FALSE(mapping->rangeKnown);
    CHECK(mapping->unit.empty());
    CHECK(formatDisplayValue(*mapping, mapping->fixtureValue)
          == "0.0");
    CHECK_FALSE(findHelp(mapping->schemaId)->summary.empty());
}

TEST_CASE("Control catalog labels fields from their matrix section")
{
    const auto* control = findControl("Source 1 Filter Cutoff");
    REQUIRE(control != nullptr);
    CHECK(control->section == "Source 1");
    CHECK(control->label == "Filter Cutoff");

    control = findControl("Filter Routing Type");
    REQUIRE(control != nullptr);
    CHECK(control->section == "Global");
    CHECK(control->label == "Filter Routing Type");
}

TEST_CASE("control conversion uses confirmed field formulas")
{
    const auto* cutoff = findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    CHECK(rawToDisplay(*cutoff, 0.0) == doctest::Approx(20.0));
    CHECK(rawToDisplay(*cutoff, 1.0) == doctest::Approx(15000.0));
    CHECK(displayToRaw(*cutoff, 15000.0).value() == doctest::Approx(1.0));
    CHECK(formatDisplayValue(*cutoff, 0.0) == "20 Hz");
    CHECK(formatDisplayValue(*cutoff, 1.0) == "15.0 kHz");

    const auto* coarse = findControl("Source 1 Coarse");
    REQUIRE(coarse != nullptr);
    CHECK(rawToDisplay(*coarse, 1.0 / 48.0) == doctest::Approx(1.0));
    CHECK(displayToRaw(*coarse, 1.0).value() == doctest::Approx(1.0 / 48.0));
    CHECK(formatDisplayValue(*coarse, 1.0 / 48.0) == "1");

    const auto* release = findControl("Amp Envelope Release");
    REQUIRE(release != nullptr);
    CHECK(rawToDisplay(*release, 0.0) == doctest::Approx(0.005));
    CHECK(rawToDisplay(*release, 1.0) == doctest::Approx(32.0));
    CHECK(formatDisplayValue(*release, 0.0) == "5 ms");
    CHECK(formatDisplayValue(*release, 1.0) == "32.00 s");

    const auto* decay = findControl("Envelope 2 Decay");
    REQUIRE(decay != nullptr);
    CHECK(rawToDisplay(*decay, 0.1) == doctest::Approx(0.320099));
    CHECK(displayToRaw(*decay, 32.0).value() == doctest::Approx(1.0));
    CHECK(formatDisplayValue(*decay, 0.0) == "0 ms");
    CHECK(formatDisplayValue(*decay, 0.1) == "0.32 s");
    CHECK(formatDisplayValue(*decay, 1.0) == "32.00 s");

    const auto* level = findControl("Source 1 Level");
    REQUIRE(level != nullptr);
    CHECK(formatDisplayValue(*level, 0.0) == "-INF dB");
    CHECK(formatDisplayValue(*level, 1.0) == "0.0 dB");
    CHECK(formatDisplayValue(*level, 0.25) == "-17.2 dB");
    CHECK(formatDisplayValue(*level, 0.00002) == "-100.0 dB");
}

TEST_CASE("control formatting keeps fixed decimal syntax")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    const auto* attack = findControl("Amp Envelope Attack");
    REQUIRE(attack != nullptr);
    const auto plan = planControlRawValue(*parsed.document, *attack, 0.00005);
    REQUIRE(plan.valid());
    CHECK(plan.plan.edits.front().replacement == "0.00005");
    CHECK(solstice::preset::apply(*parsed.document, plan.plan).valid());

    const auto* level = findControl("Source 1 Level");
    REQUIRE(level != nullptr);
    const auto raw = displayToRaw(*level, -90.0);
    REQUIRE(raw);
    CHECK(std::isfinite(*raw));
    const auto levelPlan = planControlRawValue(*parsed.document, *level, *raw);
    REQUIRE(levelPlan.valid());
    CHECK(solstice::preset::apply(*parsed.document, levelPlan.plan).valid());
}

TEST_CASE("control conversion formats all editable formula families")
{
    const auto* tone = findControl("Filter 1 Tone HPF");
    REQUIRE(tone != nullptr);
    CHECK(formatDisplayValue(*tone, 0.0) == "10 Hz");
    CHECK(formatDisplayValue(*tone, 0.5) == "387 Hz");
    CHECK(formatDisplayValue(*tone, 1.0) == "15.0 kHz");

    const auto* fade = findControl("LFO 1 Fade");
    REQUIRE(fade != nullptr);
    CHECK(formatDisplayValue(*fade, 0.0) == "0 ms");
    CHECK(formatDisplayValue(*fade, 0.5) == "2.50 s");
    CHECK(formatDisplayValue(*fade, 1.0) == "5.00 s");

    const auto* glide = findControl("Portamento Duration");
    REQUIRE(glide != nullptr);
    CHECK(formatDisplayValue(*glide, 0.0) == "0.00 s");
    CHECK(formatDisplayValue(*glide, 0.5) == "1.25 s");
    CHECK(formatDisplayValue(*glide, 1.0) == "10.00 s");

    const auto* quantise = findControl("Math 1 Quantise Resolution");
    REQUIRE(quantise != nullptr);
    CHECK(formatDisplayValue(*quantise, 0.0) == "2 steps");
    CHECK(formatDisplayValue(*quantise, 0.1) == "4 steps");
    CHECK(formatDisplayValue(*quantise, 0.5) == "65 steps");
    CHECK(formatDisplayValue(*quantise, 1.0) == "255 steps");

    const auto* unison = findControl("Source 1 Wavetable Unison");
    REQUIRE(unison != nullptr);
    CHECK(unison->kind == ControlKind::Knob);
    CHECK(unison->editability == Editability::Editable);
    CHECK(unison->minimum == doctest::Approx(0.0));
    CHECK(unison->maximum == doctest::Approx(1.0));
    CHECK(unison->studioPlayerNote
          == "ROLI Studio Player plays a maximum of 5 unison voices.");
    CHECK(unison->studioPlayerReadScale == doctest::Approx(4.0 / 9.0));
    CHECK(unison->studioPlayerModulationDestination == "Source 1:7");
    CHECK(formatDisplayValue(*unison, 0.0) == "1");
    CHECK(formatDisplayValue(*unison, 0.5) == "6");
    CHECK(formatDisplayValue(*unison, 1.0) == "10");

    const auto* octave = findControl("Octave Shift");
    REQUIRE(octave != nullptr);
    CHECK(formatDisplayValue(*octave, -3.0) == "-3 Oct");
    CHECK(formatDisplayValue(*octave, 0.0) == "0 Oct");
    CHECK(formatDisplayValue(*octave, 3.0) == "+3 Oct");

    const auto* voices = findControl("Voice Count");
    REQUIRE(voices != nullptr);
    CHECK(formatDisplayValue(*voices, 2.0) == "2 Voices");

    const auto* presetLevel = findControl("Preset Level");
    REQUIRE(presetLevel != nullptr);
    CHECK(formatDisplayValue(*presetLevel, 1.0) == "6.0 dB");
}

TEST_CASE("both Unison knobs plan the full Equator2 range")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    const auto ids = {
        "Source 1 Wavetable Unison",
        "Source 2 Wavetable Unison"
    };

    for (const auto* id : ids)
    {
        const auto* spec = findControl(id);
        REQUIRE(spec != nullptr);
        CHECK(spec->kind == ControlKind::Knob);
        CHECK(spec->editability == Editability::Editable);
        CHECK(spec->minimum == doctest::Approx(0.0));
        CHECK(spec->maximum == doctest::Approx(1.0));
        CHECK((spec->studioPlayerModulationDestination == "Source 1:7"
               || spec->studioPlayerModulationDestination == "Source 2:7"));
        CHECK(planControlRawValue(*document, *spec, 1.0).valid());
        CHECK_FALSE(planControlRawValue(*document, *spec, 1.1).valid());

        const auto plan = planControlRawValue(*document, *spec, 1.0);
        REQUIRE(plan.valid());
        const auto applied =
            solstice::preset::apply(*document, plan.plan);
        REQUIRE(applied.valid());
        document = applied.document;
    }

    const auto uuid = solstice::preset::planRootUuid(
        *document, "a1e5c0de000040a8a000000000000010");
    REQUIRE(uuid.valid());
    const auto applied = solstice::preset::apply(*document, uuid.plan);
    REQUIRE(applied.valid());
    CHECK(*applied.document->bytes()
          == readFile(
              std::filesystem::path(SOLSTICE_SOURCE_DIR)
              / "test-data/equator2-2.0.11/evidence/mpe-init-unison"
              / "10-unison-max-input.equatorpreset"));
}

TEST_CASE("raw step controls expose every display step")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());

    const auto* coarse = findControl("Source 1 Coarse");
    REQUIRE(coarse != nullptr);
    CHECK(coarse->step == doctest::Approx(1.0 / 48.0));
    for (const double semitones : {-48.0, -1.0, 0.0, 1.0, 48.0})
    {
        const double raw = semitones / 48.0;
        CHECK(formatDisplayValue(*coarse, raw)
              == std::to_string(static_cast<long long>(semitones)));
        const auto token = formatRawToken(*coarse, raw);
        const auto plan = solstice::preset::planParamValue(
            *parsed.document, "Source 1 Coarse", token);
        REQUIRE(plan.valid());
        const auto* parameter = findParameter(*parsed.document, "Source 1 Coarse");
        REQUIRE(parameter != nullptr);
        const bool same = std::stod(parameter->value.value) == raw;
        REQUIRE(plan.plan.edits.size() == (same ? 0U : 1U));
        if (!same)
            CHECK(plan.plan.edits.front().replacement == token);
        const auto applied = solstice::preset::apply(*parsed.document, plan.plan);
        REQUIRE(applied.valid());
        if (same)
            CHECK(*applied.document->bytes() == *parsed.document->bytes());
    }

    for (const auto& spec : controlCatalog())
    {
        if (spec.editability != Editability::Editable
            || !spec.choices.empty()
            || spec.step <= 0.0)
            continue;
        CAPTURE(spec.schemaId);
        const auto next = stepControlRawValue(spec, spec.minimum, 1);
        REQUIRE(next);
        CHECK(*next > spec.minimum);
        CHECK(rawToDisplay(spec, *next)
              == doctest::Approx(rawToDisplay(spec, spec.minimum) + 1.0));
        const auto plan =
            planControlRawValue(*parsed.document, spec, *next);
        REQUIRE(plan.valid());
        CHECK(solstice::preset::apply(*parsed.document, plan.plan).valid());
    }
}

TEST_CASE("display conversion rejects non-finite inverse values")
{
    const auto* cutoff = findControl("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    CHECK_FALSE(displayToRaw(*cutoff, 0.0));
    CHECK_FALSE(displayToRaw(
        *cutoff, std::numeric_limits<double>::infinity()));
    CHECK_FALSE(displayToRaw(
        *cutoff, std::numeric_limits<double>::quiet_NaN()));
}

TEST_CASE("integer display values do not print negative zero")
{
    const auto* pan = findControl("Source 1 Pan");
    REQUIRE(pan != nullptr);
    CHECK(formatDisplayValue(*pan, -0.003) == "0%");
    const auto* coarse = findControl("Source 1 Coarse");
    REQUIRE(coarse != nullptr);
    CHECK(formatDisplayValue(*coarse, -0.001) == "0");
}

TEST_CASE("LFO frequency stays editable with Sync on")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    const auto* frequency = findControl("LFO 1 Frequency");
    REQUIRE(frequency != nullptr);
    CHECK(formatDisplayValue(
        *parsed.document, *frequency, frequency->fixtureValue) == "4.00 Hz");

    const auto sync = solstice::preset::planParamValue(
        *parsed.document, "LFO 1 BPM Sync Enabled", "1.0");
    REQUIRE(sync.valid());
    const auto synced = solstice::preset::apply(*parsed.document, sync.plan);
    REQUIRE(synced.valid());
    CHECK(formatDisplayValue(
        *synced.document, *frequency, frequency->fixtureValue)
        == "4.00 Hz");
    CHECK(planControlRawValue(
        *synced.document, *frequency, 0.5).valid());
}

TEST_CASE("control writer accepts confirmed range and enum values")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());

    for (const auto& spec : controlCatalog())
    {
        if (spec.editability != Editability::Editable)
            continue;
        CAPTURE(spec.schemaId);
        if (!spec.choices.empty())
        {
            for (const auto& choice : spec.choices)
            {
                const double raw = std::stod(std::string(choice.raw));
                const auto plan = planControlRawValue(*parsed.document, spec, raw);
                REQUIRE(plan.valid());
                const auto* parameter = findParameter(*parsed.document, spec.schemaId);
                const bool same = parameter != nullptr
                    && std::stod(parameter->value.value) == raw;
                REQUIRE(plan.plan.edits.size() == (same ? 0U : 1U));
                const auto applied =
                    solstice::preset::apply(*parsed.document, plan.plan);
                REQUIRE(applied.valid());
                if (same)
                    CHECK(*applied.document->bytes() == *parsed.document->bytes());
            }
            CHECK_FALSE(planControlRawValue(
                *parsed.document, spec, spec.maximum + 1.0).valid());
        }
        else
        {
            for (const double raw : {spec.minimum, spec.maximum})
            {
                const auto plan = planControlRawValue(*parsed.document, spec, raw);
                REQUIRE(plan.valid());
                const auto* parameter = findParameter(*parsed.document, spec.schemaId);
                const bool same = parameter != nullptr
                    && std::stod(parameter->value.value) == raw;
                REQUIRE(plan.plan.edits.size() == (same ? 0U : 1U));
                const auto applied =
                    solstice::preset::apply(*parsed.document, plan.plan);
                REQUIRE(applied.valid());
                if (same)
                    CHECK(*applied.document->bytes() == *parsed.document->bytes());
            }
            CHECK_FALSE(planControlRawValue(
                *parsed.document, spec, spec.minimum - 0.1).valid());
            CHECK_FALSE(planControlRawValue(
                *parsed.document, spec, spec.maximum + 0.1).valid());
        }
    }
}

TEST_CASE("equal control value preserves the original decimal token")
{
    const auto parsed = solstice::preset::parse(
        readFile(std::filesystem::path(SOLSTICE_SOURCE_DIR)
            / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    const auto* enabled = findControl("Source 1 Enabled");
    REQUIRE(enabled != nullptr);

    const auto plan = planControlRawValue(*parsed.document, *enabled, 1.0);
    REQUIRE(plan.valid());
    CHECK(plan.plan.edits.empty());
    const auto applied = solstice::preset::apply(*parsed.document, plan.plan);
    REQUIRE(applied.valid());
    CHECK(*applied.document->bytes() == *parsed.document->bytes());
}

TEST_CASE("confirmed exports match exact scalar writer output")
{
    const auto initPath = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "test-data/equator2-2.0.11/init-mpe.equatorpreset";
    const auto initBytes = readFile(initPath);
    const auto init = solstice::preset::parse(initBytes);
    REQUIRE(init.valid());
    const auto evidence = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "test-data/equator2-2.0.11/evidence";
    std::size_t checked = 0;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(evidence))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".equatorpreset")
            continue;
        if (!std::filesystem::exists(
                entry.path().parent_path() / "confirmed.json"))
            continue;
        const auto filename = entry.path().filename().string();
        if (filename == "00-baseline.equatorpreset"
            || filename == "01-repeat.equatorpreset")
            continue;

        const auto exported = solstice::preset::parse(readFile(entry.path()));
        REQUIRE(exported.valid());
        solstice::preset::EditPlan combined{init.document->revision(), {}};
        std::set<std::string> changed;
        for (const auto& parameter : exported.document->parameters())
        {
            const auto* original = findParameter(*init.document, parameter.id);
            REQUIRE(original != nullptr);
            if (original->value.value == parameter.value.value)
                continue;
            if (entry.path().string().find("amp-env-attack") != std::string::npos
                && parameter.id == "Amp Envelope Decay")
                continue;
            const auto* spec = findControl(parameter.id);
            REQUIRE(spec != nullptr);
            const auto plan = planControlRawValue(
                *init.document, *spec, std::stod(parameter.value.value));
            CAPTURE(entry.path().string());
            CAPTURE(parameter.id);
            if (!plan.diagnostics.empty())
                CAPTURE(plan.diagnostics.front().code);
            REQUIRE(plan.valid());
            combined.edits.push_back(plan.plan.edits.front());
            changed.insert(parameter.id);
        }
        if (changed.empty())
            continue;

        const auto applied = solstice::preset::apply(*init.document, combined);
        REQUIRE(applied.valid());

        std::string expected = *exported.document->bytes();
        auto ignored = std::vector<std::pair<std::size_t, std::string>>{
            {exported.document->uuid().valueSpan.start, init.document->uuid().value},
        };
        if (entry.path().string().find("amp-env-attack") != std::string::npos)
        {
            const auto* exportDecay = findParameter(
                *exported.document, "Amp Envelope Decay");
            const auto* initialDecay = findParameter(
                *init.document, "Amp Envelope Decay");
            REQUIRE(exportDecay != nullptr);
            REQUIRE(initialDecay != nullptr);
            ignored.push_back({
                exportDecay->value.valueSpan.start,
                initialDecay->value.value,
            });
        }
        std::sort(ignored.begin(), ignored.end(), [](const auto& left, const auto& right) {
            return left.first > right.first;
        });
        for (const auto& replacement : ignored)
        {
            const auto size = replacement.first
                == exported.document->uuid().valueSpan.start
                ? exported.document->uuid().value.size()
                : findParameter(*exported.document, "Amp Envelope Decay")
                    ->value.value.size();
            expected.replace(replacement.first, size, replacement.second);
        }
        CHECK(*applied.document->bytes() == expected);
        ++checked;
    }
    CHECK(checked == 67);
}
