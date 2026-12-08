#include <doctest/doctest.h>

#include "HostSession.h"
#include "FieldProof.h"
#include "HostMidi.h"
#include "LiveAudio.h"
#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetReload.h"
#include "PresetStateAdapter.h"
#include "Win.h"

#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr auto pluginPath =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

double rms (const solstice::host::RenderResult& render)
{
    double sum = 0.0;
    for (const auto sample : render.interleavedSamples)
        sum += static_cast<double> (sample) * sample;
    return render.interleavedSamples.empty()
        ? 0.0
        : std::sqrt (
              sum / static_cast<double> (
                  render.interleavedSamples.size()));
}

std::string parameterValue (
    const solstice::preset::PresetDocument& document,
    const std::string& id)
{
    for (const auto& parameter : document.parameters())
        if (parameter.id == id)
            return parameter.value.value;
    return {};
}

std::vector<solstice::host::MidiRenderEvent> mpeRenderEvents (
    const bool includeSecondNote,
    const int bendChannel = 0)
{
    std::vector<solstice::host::MidiRenderEvent> events;
    const auto append = [&events] (const juce::MidiBuffer& buffer,
                                   const std::size_t offset)
    {
        std::size_t index = 0;
        for (const auto event : buffer)
            events.push_back (
                {offset + index++, event.getMessage()});
    };

    solstice::host::HostMidiRouter router;
    append (router.configurationMessages(), 512);
    append (
        router.send ({
                         solstice::host::HostMidiCommand::Kind::NoteStart,
                         1,
                         60,
                         100})
            .messages,
        1024);
    if (includeSecondNote)
        append (
            router.send ({
                             solstice::host::HostMidiCommand::Kind::NoteStart,
                             2,
                             64,
                             100})
                .messages,
            1024);
    if (bendChannel != 0)
        events.push_back (
            {24000,
             juce::MidiMessage::pitchWheel (bendChannel, 12000)});
    append (
        router.send ({
                         solstice::host::HostMidiCommand::Kind::NoteEnd,
                         1,
                         60,
                         64})
            .messages,
        60000);
    if (includeSecondNote)
        append (
            router.send ({
                             solstice::host::HostMidiCommand::Kind::NoteEnd,
                             2,
                             64,
                             64})
                .messages,
            60000);
    return events;
}

double differenceRms (
    const solstice::host::RenderResult& first,
    const solstice::host::RenderResult& second)
{
    double sum = 0.0;
    for (std::size_t index = 0;
         index < first.interleavedSamples.size();
         ++index)
    {
        const auto difference =
            static_cast<double> (first.interleavedSamples[index])
            - second.interleavedSamples[index];
        sum += difference * difference;
    }
    return std::sqrt (
        sum / static_cast<double> (first.interleavedSamples.size()));
}

std::string changedField (const std::filesystem::path& path)
{
    const auto name = path.filename().string();
    const auto parent = path.parent_path().filename().string();
    if (parent == "mpe-init-filter-1")
        return "Filter 1 Enabled";
    if (parent == "mpe-filter-1-on")
        return name.find ("cutoff") != std::string::npos
            ? "Filter 1 Cutoff" : "Filter 1 Type";
    if (parent == "mpe-init-lfo-1")
        return name.find ("frequency") != std::string::npos
            ? "LFO 1 Frequency" : "LFO 1 Wave Shape";
    if (parent == "mpe-init-source-1")
    {
        static const std::map<std::string, std::string> names {
            {"enabled", "Source 1 Enabled"},
            {"level", "Source 1 Level"},
            {"coarse", "Source 1 Coarse"},
            {"fine", "Source 1 Fine"},
            {"pan", "Source 1 Pan"},
        };
        for (const auto& entry : names)
            if (name.find (entry.first) != std::string::npos)
                return entry.second;
    }
    if (parent == "mpe-init-amp-env")
    {
        static const std::map<std::string, std::string> names {
            {"attack", "Amp Envelope Attack"},
            {"decay", "Amp Envelope Decay"},
            {"sustain", "Amp Envelope Sustain"},
            {"release", "Amp Envelope Release"},
        };
        for (const auto& entry : names)
            if (name.find (entry.first) != std::string::npos)
                return entry.second;
    }
    return {};
}

std::string jsonString (const std::string& value)
{
    std::ostringstream output;
    output << '"';
    for (const char character : value)
    {
        if (character == '"' || character == '\\')
            output << '\\';
        output << character;
    }
    return output.str() + "\"";
}

std::filesystem::path factoryLibraryPath()
{
    const auto documents =
        solstice::win::knownFolder (
            solstice::win::KnownFolder::PublicDocuments);
    if (! documents.status.ok)
        return {};
    return documents.path / "ROLI" / "Equator2" / "Factory Library";
}

std::map<std::filesystem::path, std::string> factoryLibraryHashes (
    const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> paths;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator (root))
        if (entry.is_regular_file())
            paths.push_back (entry.path());
    std::sort (paths.begin(), paths.end());

    std::vector<solstice::win::HashResult> results (paths.size());
    std::atomic<std::size_t> next {0};
    std::vector<std::thread> workers;
    const auto workerCount = std::min<std::size_t> (
        paths.size(),
        std::min<unsigned int> (
            8,
            std::max<unsigned int> (
                1, std::thread::hardware_concurrency())));
    for (std::size_t worker = 0; worker < workerCount; ++worker)
    {
        workers.emplace_back (
            [&]
            {
                for (auto index = next.fetch_add (1);
                     index < paths.size();
                     index = next.fetch_add (1))
                    results[index] =
                        solstice::win::sha256File (paths[index]);
            });
    }
    for (auto& worker : workers)
        worker.join();

    std::map<std::filesystem::path, std::string> hashes;
    for (std::size_t index = 0; index < paths.size(); ++index)
    {
        CAPTURE(paths[index].generic_string());
        REQUIRE(results[index].status.ok);
        hashes.emplace (paths[index], results[index].sha256);
    }
    return hashes;
}
} // namespace

TEST_CASE ("real host plays one factory preset of each version")
{
    const auto factoryRoot = factoryLibraryPath();
    const auto presetsRoot = factoryRoot / "Presets";
    if (factoryRoot.empty()
        || ! std::filesystem::is_directory (presetsRoot))
    {
        MESSAGE("The Factory Library is missing. This test case is skipped.");
        return;
    }

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto hashesBefore = factoryLibraryHashes (factoryRoot);
    REQUIRE_FALSE(hashesBefore.empty());
    std::cout << "Factory files hashed=" << hashesBefore.size()
              << '\n'
              << std::flush;

    std::vector<std::filesystem::path> presetPaths;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator (presetsRoot))
        if (entry.is_regular_file()
            && entry.path().extension() == ".equatorpreset")
            presetPaths.push_back (entry.path());
    std::sort (presetPaths.begin(), presetPaths.end());

    std::map<
        std::string,
        std::vector<
            std::pair<std::filesystem::path,
                      std::shared_ptr<
                          const solstice::preset::PresetDocument>>>>
        presetsByVersion;
    for (const auto& path : presetPaths)
    {
        const auto parsed =
            solstice::preset::parse (readFile (path));
        REQUIRE(parsed.document);
        if (parsed.document->version().value.empty()
            || parsed.document->uuid().value.empty())
            continue;
        presetsByVersion[parsed.document->version().value].emplace_back (
            path, parsed.document);
    }
    REQUIRE_FALSE(presetsByVersion.empty());

    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    bool first = true;
    std::cout << "Factory versions:";
    for (const auto& [version, candidates] : presetsByVersion)
    {
        std::cout << ' ' << version;
        CAPTURE(version);
        bool provedVersion = false;
        for (const auto& selected : candidates)
        {
            const auto reload = solstice::host::reloadBlocking (
                *loaded.session,
                *selected.second,
                first ? solstice::host::presetReloadFirstLoadSettlePolls : 0);
            first = false;
            if (! reload.ok())
                continue;

            const auto render = loaded.session->renderFixedMidi();
            if (! render.ok())
                continue;
            const auto renderRms = rms (render);
            if (renderRms <= 0.000001)
                continue;

            CAPTURE(selected.first.generic_string());
            CHECK(
                solstice::host::PresetStateAdapter::loadedPresetUuid (
                    reload.state)
                == selected.second->uuid().value);
            std::cout << " RMS=" << std::setprecision (9) << renderRms;
            provedVersion = true;
            break;
        }
        CHECK(provedVersion);
    }
    std::cout << " hashes=" << hashesBefore.size() << '\n';

    const auto hashesAfter = factoryLibraryHashes (factoryRoot);
    CHECK(hashesAfter == hashesBefore);
}

TEST_CASE("real host proves a scalar field sample")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load(pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto root = std::filesystem::path(SOLSTICE_SOURCE_DIR);
    const auto facts = solstice::host::readFieldProofFacts(
        root / "preset-schema/2.0.11.field-values.json");
    REQUIRE_MESSAGE(facts.ok(), facts.error);
    const auto contexts = solstice::host::readFieldProofContexts(
        root / "preset-schema/2.0.11.field-contexts.json");
    REQUIRE_MESSAGE(contexts.ok(), contexts.error);
    constexpr std::array<const char*, 12> fieldIds {
        "Source 1 Level",
        "Source 1 Pan",
        "Source 1 Coarse",
        "Source 1 Fine",
        "Source 1 Wavetable Position",
        "Filter 1 Enabled",
        "Filter 1 Cutoff",
        "Filter 1 Type",
        "Amp Envelope Attack",
        "Amp Envelope Sustain",
        "Amp Envelope Release",
        "Preset Level",
    };
    std::vector<solstice::host::FieldProofFact> selected;
    for (const auto id : fieldIds)
    {
        const auto found = std::find_if(
            facts.facts.begin(),
            facts.facts.end(),
            [id](const auto& fact) { return fact.id == id; });
        REQUIRE(found != facts.facts.end());
        selected.push_back(*found);
    }
    const auto preset = solstice::preset::parse(readFile(
        root / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(preset.valid());
    const auto results = solstice::host::proveFieldFacts(
        *loaded.session, *preset.document, selected, contexts.contexts);
    REQUIRE(results.size() == fieldIds.size());
    for (const auto& result : results)
    {
        CAPTURE(result.field);
        CHECK(result.readbackPass);
        CHECK(result.clampPass);
        CHECK(result.renderPass);
    }
}

TEST_CASE("real host records scalar export readback evidence")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto root =
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data/equator2-2.0.11/evidence";
    struct Result
    {
        std::string exportPath;
        std::string batch;
        std::string field;
        std::string value;
        bool pass;
    };
    std::vector<Result> results;
    bool first = true;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator (root))
    {
        if (! entry.is_regular_file()
            || entry.path().extension() != ".equatorpreset")
            continue;
        const auto name = entry.path().filename().string();
        if (name == "00-baseline.equatorpreset"
            || name == "01-repeat.equatorpreset")
            continue;
        const auto field = changedField (entry.path());
        if (field.empty())
            continue;

        const auto parsed =
            solstice::preset::parse (readFile (entry.path()));
        REQUIRE(parsed.valid());
        const auto value = parameterValue (*parsed.document, field);
        REQUIRE_FALSE(value.empty());
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session,
            *parsed.document,
            first
                ? solstice::host::presetReloadFirstLoadSettlePolls
                : 0,
            {{"PARAM." + field + ".value", value}});
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        first = false;
        const auto readback =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                reload.state);
        REQUIRE(readback.error.empty());
        const auto actual = readback.values.at ("PARAM." + field + ".value");
        CHECK(actual == value);
        results.push_back ({
            entry.path().lexically_relative (
                std::filesystem::path (SOLSTICE_SOURCE_DIR))
                .generic_string(),
            entry.path().parent_path().filename().string(),
            field,
            value,
            actual == value,
        });
    }

    REQUIRE(results.size() == 61);
    std::sort (results.begin(), results.end(),
               [] (const Result& left, const Result& right)
               {
                   return left.exportPath < right.exportPath;
               });

    if (const auto* evidenceOutput =
            std::getenv ("SOLSTICE_HOST_EVIDENCE_OUTPUT"))
    {
        std::ofstream output (
            evidenceOutput,
            std::ios::binary | std::ios::trunc);
        REQUIRE(output.good());
        output << "{\n  \"plugin\": \"ROLI Studio Player.vst3\",\n"
               << "  \"hostResults\": [\n";
        for (std::size_t index = 0; index < results.size(); ++index)
        {
            const auto& result = results[index];
            output << "    {\n      \"batch\": " << jsonString (result.batch)
                   << ",\n      \"export\": " << jsonString (result.exportPath)
                   << ",\n      \"field\": " << jsonString (result.field)
                   << ",\n      \"value\": " << jsonString (result.value)
                   << ",\n      \"pass\": " << (result.pass ? "true" : "false")
                   << "\n    }" << (index + 1 == results.size() ? "\n" : ",\n");
        }
        output << "  ]\n}\n";
        REQUIRE(output.good());
    }
}

TEST_CASE("real host proves legacy Unison modulation migration")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load(pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto root = std::filesystem::path(SOLSTICE_SOURCE_DIR);
    const auto parsed = solstice::preset::parse(readFile(
        root / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());

    const auto ordinaryRoute =
        solstice::preset::planModMatrixWeight(
            *parsed.document, 0, "0.9");
    REQUIRE(ordinaryRoute.valid());
    const auto ordinaryApplied =
        solstice::preset::apply(*parsed.document, ordinaryRoute.plan);
    REQUIRE(ordinaryApplied.valid());
    const auto ordinaryReload =
        solstice::host::reloadBlocking(
            *loaded.session,
            *ordinaryApplied.document,
            0);
    REQUIRE_MESSAGE(ordinaryReload.ok(), ordinaryReload.error);
    const auto ordinaryRead =
        solstice::host::PresetStateAdapter::readLoadedPreset(
            ordinaryReload.state);
    REQUIRE(ordinaryRead.error.empty());
    const auto ordinaryWeight =
        ordinaryRead.values.at("MODMATRIX.connection.0.weight");
    std::cout << "ordinary-route-weight-readback\t"
              << ordinaryWeight << '\n';
    CHECK(ordinaryWeight == "0.9");

    const auto ordinaryUuid =
        solstice::preset::planRootUuid(
            *ordinaryApplied.document,
            "9d8aa4d3d4f14f70a3dc47bcae0e1231");
    REQUIRE(ordinaryUuid.valid());
    const auto ordinaryIdentified =
        solstice::preset::apply(
            *ordinaryApplied.document, ordinaryUuid.plan);
    REQUIRE(ordinaryIdentified.valid());

    auto unison = solstice::preset::planParamValue(
        *ordinaryIdentified.document, "Source 1 Wavetable Unison", "1.0");
    REQUIRE(unison.valid());
    auto applied =
        solstice::preset::apply(*ordinaryIdentified.document, unison.plan);
    REQUIRE(applied.valid());
    unison = solstice::preset::planParamValue(
        *applied.document, "Source 2 Wavetable Unison", "1.0");
    REQUIRE(unison.valid());
    applied =
        solstice::preset::apply(*applied.document, unison.plan);
    REQUIRE(applied.valid());

    auto bytes = *applied.document->bytes();
    const auto source1Connection =
        applied.document->connections().size();
    auto endMatrix = bytes.find("</MODMATRIX>");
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
    const auto source2Connection = source1Connection + 1;
    endMatrix = bytes.find("</MODMATRIX>");
    bytes.insert(
        endMatrix,
        "    <CONNECTION source=\"Amp Envelope:0\" "
        "dest=\"Source 2:7\" weight=\"0.9\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto withConnection = solstice::preset::parse(bytes);
    REQUIRE(withConnection.valid());

    const auto reload = solstice::host::reloadBlocking(
        *loaded.session, *withConnection.document, 0);
    REQUIRE_MESSAGE(reload.ok(), reload.error);
    const auto readback =
        solstice::host::PresetStateAdapter::readLoadedPreset(reload.state);
    REQUIRE(readback.error.empty());

    const auto source1Read =
        readback.values.at(
            "PARAM.Source 1 Wavetable Unison.value");
    const auto source2Read =
        readback.values.at(
            "PARAM.Source 2 Wavetable Unison.value");
    const auto source1Weight =
        readback.values.at(
            "MODMATRIX.connection."
            + std::to_string(source1Connection) + ".weight");
    const auto source2Weight =
        readback.values.at(
            "MODMATRIX.connection."
            + std::to_string(source2Connection) + ".weight");
    const auto source1Voices =
        std::llround(std::stod(source1Read) * 9.0 + 1.0);
    const auto source2Voices =
        std::llround(std::stod(source2Read) * 9.0 + 1.0);
    std::cout << "legacy-unison-readback\t" << source1Read
              << "\t" << source2Read
              << "\tlegacy-unison-text\t" << source1Voices
              << "\t" << source2Voices
              << "\tlegacy-route-weight-readback\t" << source1Weight
              << "\t" << source2Weight
              << '\n';
    CHECK(source1Voices == 5);
    CHECK(source2Voices == 5);
    CHECK(std::stod(source1Read)
          == doctest::Approx(4.0 / 9.0).epsilon(1e-6));
    CHECK(std::stod(source2Read)
          == doctest::Approx(4.0 / 9.0).epsilon(1e-6));
    CHECK(std::stod(source1Weight)
          == doctest::Approx(0.4).epsilon(1e-6));
    CHECK(std::stod(source2Weight)
          == doctest::Approx(0.4).epsilon(1e-6));

    const auto version = bytes.find("version=\"2.0.11\"");
    REQUIRE(version != std::string::npos);
    bytes.replace(version + std::string("version=\"").size(), 6, "2.0.12");
    const auto current = loaded.session->getState();
    REQUIRE(current.ok());
    const auto modernState =
        solstice::host::PresetStateAdapter::build(bytes, current);
    REQUIRE_MESSAGE(modernState.ok(), modernState.error);
    REQUIRE(loaded.session->setState(modernState).ok());
    solstice::host::LoadedPreset modernRead;
    bool modernReady = false;
    for (int poll = 0; poll < 20; ++poll)
    {
        solstice::host::pumpMessages(250);
        modernRead =
            solstice::host::PresetStateAdapter::readLoadedPreset(
                loaded.session->getState());
        if (! modernRead.error.empty())
            continue;
        const auto source1 = modernRead.values.find(
            "PARAM.Source 1 Wavetable Unison.value");
        const auto source2 = modernRead.values.find(
            "PARAM.Source 2 Wavetable Unison.value");
        const auto weight1 = modernRead.values.find(
            "MODMATRIX.connection."
            + std::to_string(source1Connection) + ".weight");
        const auto weight2 = modernRead.values.find(
            "MODMATRIX.connection."
            + std::to_string(source2Connection) + ".weight");
        if (source1 != modernRead.values.end()
            && source2 != modernRead.values.end()
            && weight1 != modernRead.values.end()
            && weight2 != modernRead.values.end()
            && source1->second == "1.0"
            && source2->second == "1.0"
            && weight1->second == "0.9"
            && weight2->second == "0.9")
        {
            modernReady = true;
            break;
        }
    }
    REQUIRE(modernReady);
    std::cout << "modern-unison-readback\t"
              << modernRead.values.at(
                     "PARAM.Source 1 Wavetable Unison.value")
              << "\t"
              << modernRead.values.at(
                     "PARAM.Source 2 Wavetable Unison.value")
              << "\tmodern-route-weight-readback\t"
              << modernRead.values.at(
                     "MODMATRIX.connection."
                     + std::to_string(source1Connection) + ".weight")
              << "\t"
              << modernRead.values.at(
                     "MODMATRIX.connection."
                     + std::to_string(source2Connection) + ".weight")
              << '\n';
}

TEST_CASE("real host plays an edited init MPE preset")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto initBytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto initPreset = solstice::preset::parse (initBytes);
    REQUIRE(initPreset.valid());

    const auto loadedInit = solstice::host::reloadBlocking (
        *loaded.session,
        *initPreset.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedInit.ok(), loadedInit.error);
    const auto initRender = loaded.session->renderFixedMidi();
    REQUIRE(initRender.ok());
    const auto initRms = rms (initRender);
    CHECK(initRms > 0.000001);

    struct ParameterChange
    {
        const char* id;
        const char* value;
    };
    constexpr ParameterChange changes[] = {
        {"Source 1 Wavetable Position", "0"},
        {"Filter 1 Enabled", "1"},
        {"Filter 1 Cutoff", "0.5258612678031461"},
        {"Amp Envelope Attack", "0.012"},
        {"LFO 2 Frequency", "0.2"},
        {"Effect 1 Type", "4"},
        {"Effect 1 Enabled", "1"},
    };

    auto edited = initPreset.document;
    for (const auto& change : changes)
    {
        const auto plan = solstice::preset::planParamValue (
            *edited, change.id, change.value);
        REQUIRE(plan.valid());
        const auto applied = solstice::preset::apply (*edited, plan.plan);
        REQUIRE(applied.valid());
        edited = applied.document;
    }

    constexpr auto editedUuid = "b6970f78e8ca48f5b8b4bc20d15d8b42";
    const auto uuidPlan =
        solstice::preset::planRootUuid (*edited, editedUuid);
    REQUIRE(uuidPlan.valid());
    const auto uuidApplied =
        solstice::preset::apply (*edited, uuidPlan.plan);
    REQUIRE(uuidApplied.valid());
    edited = uuidApplied.document;

    const auto reopened = solstice::preset::parse (*edited->bytes());
    REQUIRE(reopened.valid());
    CHECK(reopened.document->uuid().value == editedUuid);
    for (const auto& change : changes)
        CHECK(parameterValue (*reopened.document, change.id)
                  == change.value);

    const auto loadedEdited =
        solstice::host::reloadBlocking (*loaded.session, *edited, 0);
    REQUIRE_MESSAGE(loadedEdited.ok(), loadedEdited.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
                  loadedEdited.state)
          == editedUuid);
    const auto editedRender = loaded.session->renderFixedMidi();
    REQUIRE(editedRender.ok());
    const auto editedRms = rms (editedRender);
    CHECK(editedRms > 0.000001);
    CHECK(std::abs (editedRms - initRms) > 0.000001);

    std::cout << "Edited init MPE RMS init="
                  << std::setprecision (9) << initRms
                  << " edited=" << editedRms << '\n';
}

TEST_CASE("real host reloads A B A in one instance")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto presetBytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto presetA = solstice::preset::parse (presetBytes);
    REQUIRE(presetA.valid());

    const auto levelPlan = solstice::preset::planParamValue (
        *presetA.document, "Preset Level", "0.2");
    REQUIRE(levelPlan.valid());
    const auto levelEdit = solstice::preset::apply (
        *presetA.document, levelPlan.plan);
    REQUIRE(levelEdit.valid());
    const auto presetB = levelEdit;

    const auto loadedA = solstice::host::reloadBlocking (
        *loaded.session,
        *presetA.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedA.ok(), loadedA.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedA.state)
          == presetA.document->uuid().value);
    const auto renderA = loaded.session->renderFixedMidi();
    REQUIRE(renderA.ok());
    const auto rmsA = rms (renderA);
    CHECK(rmsA > 0.000001);

    const auto loadedB = solstice::host::reloadBlocking (
        *loaded.session,
        *presetB.document,
        0,
        {{"PARAM.Preset Level.value", "0.2"}});
    REQUIRE_MESSAGE(loadedB.ok(), loadedB.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedB.state)
          == presetA.document->uuid().value);
    const auto readB =
        solstice::host::PresetStateAdapter::readLoadedPreset (
            loadedB.state);
    CHECK(readB.values.at ("PARAM.Preset Level.value") == "0.2");
    const auto renderB = loaded.session->renderFixedMidi();
    REQUIRE(renderB.ok());
    const auto rmsB = rms (renderB);
    CHECK(rmsB > 0.000001);
    CHECK(rmsB < rmsA);

    const auto loadedAAgain = solstice::host::reloadBlocking (
        *loaded.session,
        *presetA.document,
        0,
        {{ "PARAM.Preset Level.value",
           parameterValue (*presetA.document, "Preset Level")}});
    REQUIRE_MESSAGE(loadedAAgain.ok(), loadedAAgain.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedAAgain.state)
          == presetA.document->uuid().value);
    const auto renderAAgain = loaded.session->renderFixedMidi();
    REQUIRE(renderAAgain.ok());
    const auto rmsAAgain = rms (renderAAgain);
    CHECK(rmsAAgain > 0.000001);
    CHECK(rmsAAgain == doctest::Approx (rmsA).epsilon (0.05));

    std::cout << "RMS A=" << std::setprecision (9) << rmsA
              << " B=" << rmsB << " A2=" << rmsAAgain << '\n';
}

TEST_CASE("real host bends only one member channel")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto preset = solstice::preset::parse (readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset"));
    REQUIRE(preset.valid());
    const auto reloadAndRender =
        [&] (const std::vector<solstice::host::MidiRenderEvent>& events)
    {
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session,
            *preset.document,
            solstice::host::presetReloadFirstLoadSettlePolls);
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        auto render = loaded.session->renderMidi (events);
        REQUIRE_MESSAGE(render.ok(), render.error);
        return render;
    };

    const auto plain = reloadAndRender (mpeRenderEvents (true));
    const auto unusedBend =
        reloadAndRender (mpeRenderEvents (true, 4));
    const auto bent =
        reloadAndRender (mpeRenderEvents (true, 3));
    const auto oneNote =
        reloadAndRender (mpeRenderEvents (false));
    const auto oneNoteWithUnusedBend =
        reloadAndRender (mpeRenderEvents (false, 3));

    const auto unusedDelta = differenceRms (plain, unusedBend);
    const auto delta = differenceRms (plain, bent);
    const auto oneNoteDelta =
        differenceRms (oneNote, oneNoteWithUnusedBend);
    CHECK(unusedDelta < 0.000001);
    CHECK(delta > 0.000001);
    CHECK(oneNoteDelta < 0.000001);
    std::cout << "MPE bend difference RMS=" << std::setprecision (9)
              << delta << " unused=" << unusedDelta
              << " one-note=" << oneNoteDelta << '\n';
}

TEST_CASE("real host finds performance parameters")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto parameters = loaded.session->listParameters();
    REQUIRE(parameters.ok());
    const auto performance =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    CHECK(performance.macro1.id == 659925057);
    CHECK(performance.macro2.id == 659925058);
    CHECK(performance.macro3.id == 659925059);
    CHECK(performance.x.id == 659925060);
    CHECK(performance.y.id == 659925061);
    CHECK(performance.level.id == 1335647034);
}

TEST_CASE("real host readbacks the global MPE layout")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto parameters = loaded.session->listParameters();
    REQUIRE(parameters.ok());
    const auto mpe =
        solstice::host::findMpeParameters (parameters);
    REQUIRE(mpe.found);

    const solstice::host::MpeLayout upperLayout {true, true, 8};
    const auto upperValues =
        solstice::host::mpeParameterValues (upperLayout);
    const std::array<const solstice::host::PerformanceParameter*, 5> upperParameters {
        &mpe.enabled, &mpe.zoneType, &mpe.channels,
        &mpe.firstChannel, &mpe.lastChannel};
    for (std::size_t index = 0; index < upperParameters.size(); ++index)
        CHECK(loaded.session->setParameterValue (
                  *upperParameters[index], upperValues[index])
                  .ok());

    std::array<float, 5> upperRead {};
    for (std::size_t index = 0; index < upperParameters.size(); ++index)
    {
        const auto read =
            loaded.session->readParameterValue (*upperParameters[index]);
        REQUIRE_MESSAGE(read.ok(), read.error);
        upperRead[index] = read.value;
        CHECK(read.value
              == doctest::Approx (upperValues[index]).epsilon (0.001));
    }

    const solstice::host::MpeLayout offLayout {false, false, 15};
    const auto offValues =
        solstice::host::mpeParameterValues (offLayout);
    for (std::size_t index = 0; index < upperParameters.size(); ++index)
        CHECK(loaded.session->setParameterValue (
                  *upperParameters[index], offValues[index])
                  .ok());

    std::array<float, 5> offRead {};
    for (std::size_t index = 0; index < upperParameters.size(); ++index)
    {
        const auto read =
            loaded.session->readParameterValue (*upperParameters[index]);
        REQUIRE_MESSAGE(read.ok(), read.error);
        offRead[index] = read.value;
        CHECK(read.value
              == doctest::Approx (offValues[index]).epsilon (0.001));
    }

    std::cout << "MPE readback enabled="
              << upperRead[0]
              << " zone=" << upperRead[1]
              << " channels=" << upperRead[2]
              << " offEnabled=" << offRead[0]
              << " offLastChannel=" << offRead[4]
              << '\n';
}

TEST_CASE("real host moves five live performance parameters")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto parameters =
        loaded.session->listParameters();
    REQUIRE(parameters.ok());
    const auto performance =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    const std::array<const solstice::host::PerformanceParameter*, 5> slots {
        &performance.macro1,
        &performance.macro2,
        &performance.macro3,
        &performance.x,
        &performance.y};
    const std::array<float, 5> values {0.11F, 0.24F, 0.37F, 0.63F, 0.89F};

    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        CHECK(loaded.session->setParameterValue (
                  *slots[index], values[index])
                  .ok());
        const auto read =
            loaded.session->readParameterValue (*slots[index]);
        CHECK_MESSAGE(read.ok(), read.error);
        CHECK(read.value
              == doctest::Approx (values[index]).epsilon (0.001));
    }
}

TEST_CASE("real host reloads a preset while live audio is open")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto presetBytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto presetA = solstice::preset::parse (presetBytes);
    REQUIRE(presetA.valid());

    const auto levelPlan = solstice::preset::planParamValue (
        *presetA.document, "Preset Level", "0.2");
    REQUIRE(levelPlan.valid());
    const auto levelEdit = solstice::preset::apply (
        *presetA.document, levelPlan.plan);
    REQUIRE(levelEdit.valid());
    const auto uuidPlan = solstice::preset::planRootUuid (
        *levelEdit.document,
        "848d262d8ecb4782b64c0cf785589367");
    REQUIRE(uuidPlan.valid());
    const auto presetB = solstice::preset::apply (
        *levelEdit.document, uuidPlan.plan);
    REQUIRE(presetB.valid());

    const auto loadedA = solstice::host::reloadBlocking (
        *loaded.session,
        *presetA.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedA.ok(), loadedA.error);

    solstice::host::LiveAudio liveAudio;
    const auto opened = liveAudio.open (*loaded.session);
    REQUIRE_MESSAGE(opened.ok(), opened.error);

    CHECK(loaded.session->isLive());
    const auto liveRender = loaded.session->renderFixedMidi();
    CHECK(liveRender.error
          == "Render needs an offline host. Close live audio first.");

    const auto loadedB = solstice::host::reloadBlocking (
        *loaded.session, *presetB.document, 0);
    REQUIRE_MESSAGE(loadedB.ok(), loadedB.error);
    liveAudio.close();
    CHECK_FALSE(loaded.session->isLive());

    const auto renderB = loaded.session->renderFixedMidi();
    REQUIRE(renderB.ok());
    const auto rmsB = rms (renderB);
    CHECK(rmsB
          == doctest::Approx (0.0148883).epsilon (0.05));
    std::cout << "Live reload B RMS=" << std::setprecision (9) << rmsB
              << '\n';
}

TEST_CASE("real host closes live audio before an offline render")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto presetBytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto preset = solstice::preset::parse (presetBytes);
    REQUIRE(preset.valid());
    const auto reload = solstice::host::reloadBlocking (
        *loaded.session,
        *preset.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(reload.ok(), reload.error);

    solstice::host::LiveAudio liveAudio;
    const auto opened = liveAudio.open (*loaded.session);
    REQUIRE_MESSAGE(opened.ok(), opened.error);

    solstice::host::pumpMessages (1000);
    liveAudio.close();
    const auto render = loaded.session->renderFixedMidi();
    REQUIRE(render.ok());
    const auto outputRms = rms (render);
    CHECK(outputRms > 0.000001);
    std::cout << "Live close offline RMS=" << std::setprecision (9)
              << outputRms << '\n';
}

TEST_CASE("real host releases a local note when live audio closes")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto preset = solstice::preset::parse (readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset"));
    REQUIRE(preset.valid());
    const auto reload = solstice::host::reloadBlocking (
        *loaded.session,
        *preset.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(reload.ok(), reload.error);

    solstice::host::LiveAudio liveAudio;
    const auto opened = liveAudio.open (*loaded.session);
    REQUIRE_MESSAGE(opened.ok(), opened.error);
    const auto started = liveAudio.sendLocalMidi (
        {solstice::host::HostMidiCommand::Kind::NoteStart,
         91,
         60,
         100});
    REQUIRE_MESSAGE(started.accepted, started.error);
    solstice::host::pumpMessages (200);
    liveAudio.close();

    const auto silence =
        loaded.session->renderMidi ({});
    REQUIRE_MESSAGE(silence.ok(), silence.error);
    const auto silenceRms = rms (silence);
    CHECK(silenceRms < 0.0001);
    std::cout << "Close release silence RMS="
              << std::setprecision (9) << silenceRms << '\n';
}

TEST_CASE("real host reports a missing plugin path")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto result = solstice::host::HostSession::load (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "missing-plugin.vst3");
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("not found") != std::string::npos);
}

TEST_CASE("real host rejects another installed VST3 instrument")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const std::filesystem::path otherPlugin =
        R"(C:\Program Files\Common Files\VST3\Equator2.vst3)";
    REQUIRE(std::filesystem::exists (otherPlugin));

    const auto result =
        solstice::host::HostSession::load (otherPlugin);
    CHECK_FALSE(result.ok());
    CHECK(result.error == "Unsupported VST3 plugin: Equator2.");
}
