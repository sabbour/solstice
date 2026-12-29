#include <doctest/doctest.h>

#include "HostSession.h"
#include "EditorViewState.h"
#include "FieldProof.h"
#include "HostMidi.h"
#include "LiveAudio.h"
#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetReload.h"
#include "PresetSession.h"
#include "PresetStateAdapter.h"
#include "PresetWiring.h"
#include "Win.h"
#include "EditorEngine.h"
#include "LocalAssetResolver.h"
#include "RuntimePreset.h"
#include "schema/ControlCatalog.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <utility>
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

TEST_CASE("real host proves the bounded Equator 1 Reverb Wet pair")
{
    const auto factoryRoot = factoryLibraryPath();
    const std::array<std::pair<const char*, const char*>, 2> cases {{
        {"Drama Brass", "Drama Brass.equatorpreset"},
        {"Kevin's Bass", "Kevin's Bass.equatorpreset"}
    }};
    const auto presetsRoot = factoryRoot / "Presets" / "equator1" / "BLOCKS";
    if (factoryRoot.empty()
        || ! std::filesystem::is_regular_file (
               presetsRoot / cases.front().second)
        || ! std::filesystem::is_regular_file (
               presetsRoot / cases.back().second)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The bounded Studio Player reference inputs are missing. This test case is skipped.");
        return;
    }

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    for (const auto& entry : cases)
    {
        CAPTURE(entry.first);
        const auto path = presetsRoot / entry.second;
        const auto sourceBytes = readFile (path);
        const auto sourceHash = solstice::win::sha256File (path);
        REQUIRE(sourceHash.status.ok);
        const auto parsed = solstice::preset::parse (sourceBytes);
        REQUIRE(parsed.document);
        REQUIRE(solstice::preset::playable (*parsed.document));
        REQUIRE(solstice::preset::isEquator1Version (
            parsed.document->version().value));

        const auto originalWet = parameterValue (
            *parsed.document, "Reverb Wet");
        const bool hasExpectedWet =
            originalWet == "0.5" || originalWet == "0";
        REQUIRE(hasExpectedWet);
        const std::string changedWet =
            originalWet == "0" ? "1" : "0";
        const auto edit = solstice::preset::planParamValue (
            *parsed.document, "Reverb Wet", changedWet);
        REQUIRE(edit.valid());
        REQUIRE(edit.plan.edits.size() == 1);
        const auto changed =
            solstice::preset::apply (*parsed.document, edit.plan);
        REQUIRE(changed.document);
        REQUIRE(solstice::preset::playable (*changed.document));
        CHECK(*changed.document->bytes() != sourceBytes);

        const auto baseline = solstice::host::reloadBlocking (
            *loaded.session,
            *parsed.document,
            solstice::host::presetReloadFirstLoadSettlePolls,
            {{"PARAM.Reverb Wet.value", originalWet, 1.0}});
        REQUIRE_MESSAGE(baseline.ok(), baseline.error);
        const auto baselineRead =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                baseline.state);
        REQUIRE_MESSAGE(baselineRead.error.empty(), baselineRead.error);
        CHECK(baselineRead.engineNode == "Equator");
        CHECK(baselineRead.uuid == parsed.document->uuid().value);
        CHECK(baselineRead.version == parsed.document->version().value);
        const auto baselineAudio = loaded.session->renderFixedMidi();
        REQUIRE_MESSAGE(baselineAudio.ok(), baselineAudio.error);
        const auto baselineRms = rms (baselineAudio);
        REQUIRE(baselineRms > 0.000001);

        const auto wet = solstice::host::reloadBlocking (
            *loaded.session,
            *changed.document,
            0,
            {{"PARAM.Reverb Wet.value", changedWet, 1.0}});
        REQUIRE_MESSAGE(wet.ok(), wet.error);
        const auto wetRead =
            solstice::host::PresetStateAdapter::readLoadedPreset (wet.state);
        REQUIRE_MESSAGE(wetRead.error.empty(), wetRead.error);
        CHECK(wetRead.engineNode == "Equator");
        CHECK(wetRead.uuid == parsed.document->uuid().value);
        CHECK(wetRead.version == parsed.document->version().value);
        const auto wetAudio = loaded.session->renderFixedMidi();
        REQUIRE_MESSAGE(wetAudio.ok(), wetAudio.error);

        const auto control = solstice::host::reloadBlocking (
            *loaded.session,
            *parsed.document,
            0,
            {{"PARAM.Reverb Wet.value", originalWet, 1.0}});
        REQUIRE_MESSAGE(control.ok(), control.error);
        const auto controlRead =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                control.state);
        REQUIRE_MESSAGE(controlRead.error.empty(), controlRead.error);
        CHECK(controlRead.values.at ("PARAM.Reverb Wet.value") == originalWet);
        const auto controlAudio = loaded.session->renderFixedMidi();
        REQUIRE_MESSAGE(controlAudio.ok(), controlAudio.error);

        const auto responseRms = differenceRms (baselineAudio, wetAudio);
        const auto controlRms = differenceRms (baselineAudio, controlAudio);
        CHECK(responseRms > 0.000001);
        CHECK(responseRms > 4.0 * controlRms);
        CHECK(readFile (path) == sourceBytes);
        const auto hashAfter = solstice::win::sha256File (path);
        REQUIRE(hashAfter.status.ok);
        CHECK(hashAfter.sha256 == sourceHash.sha256);

        std::cout << "equator1-reference\t" << entry.first
                  << "\tnode=" << baselineRead.engineNode
                  << "\tuuid=" << baselineRead.uuid
                  << "\tversion=" << baselineRead.version
                  << "\twet=" << originalWet << "->" << changedWet
                  << "\tbaseline-rms=" << std::setprecision (9) << baselineRms
                  << "\tcontrol-rms=" << controlRms
                  << "\tresponse-rms=" << responseRms
                  << "\tsha256=" << sourceHash.sha256 << '\n';
    }
}

TEST_CASE("real host proves bounded Equator 1 FM Depth config zero routes")
{
    struct Case
    {
        const char* name;
        std::size_t route;
        const char* source;
        const char* destination;
        std::size_t macro;
    };
    const std::array<Case, 2> cases {{
        {"8-Bit Octaves", 78, "Macro:2", "FM Depth A:0", 2},
        {"Rich Solo Clavineer", 95, "Macro:1", "FM Depth B:0", 1}}};
    const auto presetsRoot = factoryLibraryPath()
        / "Presets" / "equator1";
    if (! std::filesystem::is_directory (presetsRoot)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The bounded Studio Player FM reference inputs are missing. This test case is skipped.");
        return;
    }

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto parameters = loaded.session->listParameters();
    REQUIRE_MESSAGE(parameters.ok(), parameters.error);
    const auto performance =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    const std::array<const solstice::host::PerformanceParameter*, 5> macros {
        &performance.macro1, &performance.macro2, &performance.macro3,
        &performance.x, &performance.y};

    for (const auto& entry : cases)
    {
        CAPTURE(entry.name);
        const std::array<std::filesystem::path, 2> candidates {
            presetsRoot / "BLOCKS"
                / (std::string (entry.name) + ".equatorpreset"),
            presetsRoot / "RISE"
                / (std::string (entry.name) + ".equatorpreset")};
        const auto path = std::find_if (
            candidates.begin(), candidates.end(),
            [] (const auto& item) { return std::filesystem::is_regular_file (item); });
        REQUIRE(path != candidates.end());
        const auto sourceBytes = readFile (*path);
        const auto parsed = solstice::preset::parse (sourceBytes);
        REQUIRE(parsed.document);
        REQUIRE(solstice::preset::playable (*parsed.document));
        const auto version = parsed.document->version().value;
        REQUIRE((version == "1.9.3" || version == "1.9.0"));
        REQUIRE(parameterValue (*parsed.document, "FMEnabled") == "1");
        REQUIRE(parameterValue (*parsed.document, "FM Configuration") == "0");
        REQUIRE(entry.route < parsed.document->connections().size());
        CHECK(parsed.document->connections()[entry.route].source == entry.source);
        CHECK(parsed.document->connections()[entry.route].destination == entry.destination);
        const auto plan = solstice::preset::planModMatrixWeight (
            *parsed.document, entry.route, "0");
        REQUIRE(plan.valid());
        const auto zero = solstice::preset::apply (*parsed.document, plan.plan);
        REQUIRE(zero.document);
        REQUIRE(solstice::preset::playable (*zero.document));
        CHECK(*zero.document->bytes() != sourceBytes);

        const auto render = [&] (
            const solstice::preset::PresetDocument& document,
            const std::string& expectedWeight)
        {
            const auto reload = solstice::host::reloadBlocking (
                *loaded.session, document,
                solstice::host::presetReloadFirstLoadSettlePolls,
                {{"MODMATRIX.connection." + std::to_string (entry.route)
                      + ".source", entry.source, 1.0},
                 {"MODMATRIX.connection." + std::to_string (entry.route)
                      + ".dest", entry.destination, 1.0},
                 {"MODMATRIX.connection." + std::to_string (entry.route)
                      + ".weight", expectedWeight, 1.0}});
            REQUIRE_MESSAGE(reload.ok(), reload.error);
            const auto read =
                solstice::host::PresetStateAdapter::readLoadedPreset (
                    reload.state);
            REQUIRE_MESSAGE(read.error.empty(), read.error);
            CHECK(read.engineNode == "Equator");
            CHECK(read.uuid == parsed.document->uuid().value);
            CHECK(read.version == parsed.document->version().value);
            CHECK(read.values.at (
                "MODMATRIX.connection." + std::to_string (entry.route)
                    + ".weight") == expectedWeight);
            for (const auto& macro : macros)
                REQUIRE(loaded.session->setParameterValue (*macro, 0.0F).ok());
            REQUIRE(loaded.session->setParameterValue (
                        *macros[entry.macro], 1.0F)
                    .ok());
            const auto audio = loaded.session->renderFixedMidi();
            REQUIRE_MESSAGE(audio.ok(), audio.error);
            return audio;
        };

        const auto zeroAudio = render (
            *zero.document, "0");
        const auto controlAudio = render (
            *zero.document, "0");
        const auto responseAudio = render (
            *parsed.document,
            parsed.document->connections()[entry.route].weight.value);
        const auto controlRms = differenceRms (zeroAudio, controlAudio);
        const auto responseRms = differenceRms (zeroAudio, responseAudio);
        CHECK(rms (zeroAudio) > 0.000001);
        CHECK(responseRms > 0.000001);
        CHECK(responseRms > 4.0 * controlRms);
        CHECK(readFile (*path) == sourceBytes);
        std::cout << "equator1-fm-reference\t" << entry.name
                  << "\tconfig=0"
                  << "\troute=" << entry.route + 1
                  << "\tsource=" << entry.source
                  << "\tdest=" << entry.destination
                  << "\tzero-rms=" << std::setprecision (9) << rms (zeroAudio)
                  << "\tcontrol-rms=" << controlRms
                  << "\tresponse-rms=" << responseRms << '\n';
    }
}

TEST_CASE("real host proves the Equator 1 FM configuration networks")
{
    struct Case
    {
        const char* folder;
        const char* name;
        const char* configuration;
        // One-based carrier and modulator for FM Depth A, then for FM Depth B.
        std::array<std::array<std::size_t, 2>, 2> paths;
    };
    const std::array<Case, 4> cases {{
        {"BLOCKS", "8-Bit Octaves", "0", {{{2, 1}, {3, 2}}}},
        {"BLOCKS", "Buzzy Synth Pick", "1", {{{1, 2}, {3, 1}}}},
        {"RISE", "DX Pad", "2", {{{3, 1}, {3, 2}}}},
        {"BLOCKS", "Heart Of The Machine", "3", {{{2, 1}, {3, 1}}}}}};
    const auto presetsRoot = factoryLibraryPath() / "Presets" / "equator1";
    if (! std::filesystem::is_directory (presetsRoot)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The Studio Player FM topology inputs are missing. This test case is skipped.");
        return;
    }

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const solstice::synth::LocalAssetResolver assets;

    using Document = std::shared_ptr<const solstice::preset::PresetDocument>;
    const auto set = [] (Document document, const std::string& id,
                         const std::string& value)
    {
        const auto exists = std::any_of (
            document->parameters().begin(), document->parameters().end(),
            [&id] (const auto& parameter) { return parameter.id == id; });
        const auto plan = exists
            ? solstice::preset::planParamValue (*document, id, value)
            : solstice::preset::planParamAdd (*document, id, value);
        REQUIRE_MESSAGE(plan.valid(), id);
        auto applied = solstice::preset::apply (*document, plan.plan);
        REQUIRE(applied.document);
        return Document (applied.document);
    };
    struct Render
    {
        std::vector<float> samples;
        bool ok = false;
        std::string error;
    };
    const auto difference = [] (const Render& first, const Render& second)
    {
        double sum = 0.0;
        const auto count = std::min (first.samples.size(), second.samples.size());
        for (std::size_t i = 0; i < count; ++i)
        {
            const double delta = static_cast<double> (first.samples[i]) - second.samples[i];
            sum += delta * delta;
        }
        return count == 0 ? 0.0 : std::sqrt (sum / static_cast<double> (count));
    };
    const auto level = [] (const Render& render)
    {
        double sum = 0.0;
        for (const auto sample : render.samples)
            sum += static_cast<double> (sample) * sample;
        return render.samples.empty()
            ? 0.0 : std::sqrt (sum / static_cast<double> (render.samples.size()));
    };
    constexpr int note = 48;
    // A response counts when it is audible and four times larger than the repeat difference.
    const auto responds = [] (double response, double control)
    {
        return response > 1.0e-4 && response > 4.0 * control;
    };
    const auto reference = [&] (const solstice::preset::PresetDocument& document,
                                const std::string& depthA, const std::string& depthB)
    {
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session, document,
            solstice::host::presetReloadFirstLoadSettlePolls,
            {{"PARAM.FM Depth A.value", depthA, 1.0},
             {"PARAM.FM Depth B.value", depthB, 1.0}});
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        const auto read =
            solstice::host::PresetStateAdapter::readLoadedPreset (reload.state);
        REQUIRE_MESSAGE(read.error.empty(), read.error);
        CHECK(read.engineNode == "Equator");
        const std::vector<solstice::host::MidiRenderEvent> events {
            {0, juce::MidiMessage::noteOn (1, note, 100.0F)},
            {48000, juce::MidiMessage::noteOff (1, note)}};
        const auto audio = loaded.session->renderMidi (events);
        REQUIRE_MESSAGE(audio.ok(), audio.error);
        return Render {audio.interleavedSamples, true, {}};
    };
    const auto native = [&] (const solstice::preset::PresetDocument& document)
    {
        const auto compiled = solstice::synth::compileRuntimePreset (document, assets);
        if (! compiled.preset)
            return Render {{}, false, compiled.errorMessage (document)};
        solstice::synth::PresetProcessor processor (*compiled.preset, 48000.0);
        solstice::synth::StereoBlock block;
        constexpr std::size_t release = 48000;
        constexpr std::size_t frames = 2 * release;
        const solstice::synth::MidiEvent on {
            solstice::synth::MidiEvent::Type::NoteOn, 0, note, 100, 1};
        const solstice::synth::MidiEvent off {
            solstice::synth::MidiEvent::Type::NoteOff,
            release % block.frames, note, 0, 1};
        Render result {{}, true, {}};
        result.samples.reserve (2 * frames);
        for (std::size_t start = 0; start < frames; start += block.frames)
        {
            const auto count = std::min (block.frames, frames - start);
            const auto* event = start == 0 ? &on
                : start <= release && release < start + count ? &off : nullptr;
            processor.processBlock (block, event, event ? 1U : 0U, count);
            for (std::size_t i = 0; i < count; ++i)
            {
                result.samples.push_back (block.left[i]);
                result.samples.push_back (block.right[i]);
            }
        }
        return result;
    };

    static constexpr std::array<const char*, 3> oscillators {"OSC 1", "OSC 2", "OSC 3"};
    static constexpr std::array<const char*, 5> sends {"Filter 1", "Filter 2", "FX", "Reverb", "Dry"};
    for (const auto& entry : cases)
    {
        CAPTURE(entry.name);
        const auto path = presetsRoot / entry.folder
            / (std::string (entry.name) + ".equatorpreset");
        const auto sourceBytes = readFile (path);
        REQUIRE_FALSE(sourceBytes.empty());
        const auto parsed = solstice::preset::parse (sourceBytes);
        REQUIRE(parsed.document);
        REQUIRE(parameterValue (*parsed.document, "FMEnabled") == "1");
        REQUIRE(parameterValue (*parsed.document, "FM Configuration") == entry.configuration);

        auto base = Document (parsed.document);
        for (std::size_t route = 0; route < base->connections().size(); ++route)
        {
            const auto& connection = base->connections()[route];
            if ((connection.destination.rfind ("FM Depth", 0) == 0
                 || connection.destination.find ("Mixer Gain") != std::string::npos)
                && connection.weight.value != "0")
            {
                const auto plan = solstice::preset::planModMatrixWeight (*base, route, "0");
                REQUIRE(plan.valid());
                base = Document (solstice::preset::apply (*base, plan.plan).document);
                REQUIRE(base);
            }
        }
        for (const auto* id : {"Sampler 1Enabled", "Sampler 2Enabled", "NoiseEnabled", "RingModEnabled"})
            if (! parameterValue (*base, id).empty())
                base = set (base, id, "0");
        for (const auto* oscillator : oscillators)
            if (! parameterValue (*base, std::string (oscillator) + "Enabled").empty())
                base = set (base, std::string (oscillator) + "Enabled", "1");
        // The carrier takes the loudest original send to each bus so it uses an audible path of the preset.
        std::array<std::string, 5> carrierSends;
        for (std::size_t bus = 0; bus < sends.size(); ++bus)
        {
            double loudest = 0.0;
            for (const auto* oscillator : oscillators)
            {
                const auto value = parameterValue (*base, std::string (oscillator) + sends[bus]);
                if (! value.empty() && std::stod (value) >= loudest)
                {
                    loudest = std::stod (value);
                    carrierSends[bus] = value;
                }
            }
            if (carrierSends[bus].empty())
                carrierSends[bus] = "0";
        }

        for (std::size_t carrier = 0; carrier < 3; ++carrier)
        {
            auto isolated = base;
            for (std::size_t source = 0; source < 3; ++source)
                for (std::size_t bus = 0; bus < sends.size(); ++bus)
                    isolated = set (isolated, std::string (oscillators[source]) + sends[bus],
                                    source == carrier ? carrierSends[bus] : "0");
            const auto withDepth = [&] (const char* a, const char* b)
            {
                return set (set (isolated, "FM Depth A", a), "FM Depth B", b);
            };
            const auto zero = withDepth ("0", "0");
            const auto zeroReference = reference (*zero, "0", "0");
            const auto controlReference = difference (zeroReference, reference (*zero, "0", "0"));
            const auto zeroNative = native (*zero);
            const auto controlNative = zeroNative.ok ? difference (zeroNative, native (*zero)) : 0.0;
            for (const auto depth : {'A', 'B'})
            {
                const auto active = depth == 'A' ? withDepth ("0.5", "0") : withDepth ("0", "0.5");
                const auto activeReference = depth == 'A'
                    ? reference (*active, "0.5", "0") : reference (*active, "0", "0.5");
                const auto activeNative = native (*active);
                const auto responseReference = difference (zeroReference, activeReference);
                const auto responseNative = activeNative.ok && zeroNative.ok
                    ? difference (zeroNative, activeNative) : -1.0;
                std::cout << "equator1-fm-topology\t" << entry.name
                          << "\tconfig=" << entry.configuration
                          << "\tcarrier=" << carrier + 1
                          << "\tdepth=" << depth
                          << "\treference-level=" << std::setprecision (6) << level (zeroReference)
                          << "\treference-control=" << controlReference
                          << "\treference-response=" << responseReference
                          << "\tnative-level=" << level (zeroNative)
                          << "\tnative-control=" << controlNative
                          << "\tnative-response=" << responseNative
                          << "\tnative-error=" << activeNative.error
                          << "\tnative-zero-error=" << zeroNative.error << '\n';
                const auto& expected = entry.paths[depth == 'A' ? 0 : 1];
                REQUIRE_MESSAGE(zeroNative.ok, zeroNative.error);
                REQUIRE_MESSAGE(activeNative.ok, activeNative.error);
                CHECK(responds (responseReference, controlReference) == (carrier + 1 == expected[0]));
                CHECK(responds (responseNative, controlNative) == (carrier + 1 == expected[0]));
                if (! responds (responseReference, controlReference))
                    continue;
                for (std::size_t modulator = 0; modulator < 3; ++modulator)
                {
                    if (modulator == carrier)
                        continue;
                    const auto coarseId = std::string (oscillators[modulator]) + "Coarse";
                    const auto coarse = std::stod (
                        parameterValue (*active, coarseId).empty()
                            ? "0" : parameterValue (*active, coarseId));
                    std::ostringstream shifted;
                    shifted << std::setprecision (9) << (coarse > 0.5 ? coarse - 0.0625 : coarse + 0.0625);
                    const auto moved = set (active, coarseId, shifted.str());
                    const auto movedReference = depth == 'A'
                        ? reference (*moved, "0.5", "0") : reference (*moved, "0", "0.5");
                    const auto movedNative = native (*moved);
                    REQUIRE_MESSAGE(movedNative.ok, movedNative.error);
                    const auto movedResponseReference = difference (activeReference, movedReference);
                    const auto movedResponseNative = difference (activeNative, movedNative);
                    std::cout << "equator1-fm-modulator\t" << entry.name
                              << "\tconfig=" << entry.configuration
                              << "\tcarrier=" << carrier + 1
                              << "\tdepth=" << depth
                              << "\tmoved=" << modulator + 1
                              << "\treference-response=" << std::setprecision (6)
                              << movedResponseReference
                              << "\treference-control=" << controlReference
                              << "\tnative-response=" << movedResponseNative
                              << "\tnative-control=" << controlNative << '\n';
                    CHECK(responds (movedResponseReference, controlReference)
                          == (modulator + 1 == expected[1]));
                    CHECK(responds (movedResponseNative, controlNative)
                          == (modulator + 1 == expected[1]));
                }
            }
        }
        CHECK(readFile (path) == sourceBytes);
    }

    for (const auto& entry : {Case {"BLOCKS", "Cloud Drifting", "2"}, Case {"RISE", "DX Pad", "2"}})
    {
        CAPTURE(entry.name);
        const auto path = presetsRoot / entry.folder
            / (std::string (entry.name) + ".equatorpreset");
        const auto sourceBytes = readFile (path);
        const auto parsed = solstice::preset::parse (sourceBytes);
        REQUIRE(parsed.document);
        const auto original = Document (parsed.document);
        const auto depthA = parameterValue (*original, "FM Depth A");
        const auto depthB = parameterValue (*original, "FM Depth B");
        const auto zero = set (original, "FM Depth A", "0");
        const auto unchanged = reference (*original, depthA, depthB);
        const auto repeat = reference (*original, depthA, depthB);
        const auto zeroReference = reference (*zero, "0", depthB);
        const auto nativeOriginal = native (*original);
        const auto nativeZero = native (*zero);
        std::cout << "equator1-fm-depth-a\t" << entry.name
                  << "\tconfig=" << entry.configuration
                  << "\tdepth-a=" << depthA << "\tdepth-b=" << depthB
                  << "\treference-level=" << std::setprecision (6) << level (unchanged)
                  << "\treference-control=" << difference (unchanged, repeat)
                  << "\treference-response=" << difference (unchanged, zeroReference)
                  << "\tnative-level=" << level (nativeOriginal)
                  << "\tnative-response="
                  << (nativeOriginal.ok && nativeZero.ok ? difference (nativeOriginal, nativeZero) : -1.0)
                  << "\tnative-error=" << nativeOriginal.error
                  << "\tnative-zero-error=" << nativeZero.error << '\n';
        CHECK(responds (difference (unchanged, zeroReference), difference (unchanged, repeat)));
        REQUIRE_MESSAGE(nativeOriginal.ok, nativeOriginal.error);
        REQUIRE_MESSAGE(nativeZero.ok, nativeZero.error);
        CHECK(responds (difference (nativeOriginal, nativeZero),
                        difference (nativeOriginal, native (*original))));
        CHECK(readFile (path) == sourceBytes);
    }
}

TEST_CASE("real host measures bounded Equator 1 Keytracking mode zero routes")
{
    struct Case
    {
        const char* name;
        std::size_t route;
        const char* destination;
        bool populated;
    };
    const std::array<Case, 2> cases {{
        {"Club Legend", 59, "Filter 1 Cutoff:0", false},
        {"3 Octave Vintage Lead", 51, "Filter 1 Cutoff:0", true}}};
    const auto presetsRoot = factoryLibraryPath()
        / "Presets" / "equator1" / "BLOCKS";
    if (! std::filesystem::is_directory (presetsRoot)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The bounded Studio Player Keytracking inputs are missing. This test case is skipped.");
        return;
    }

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    for (const auto& entry : cases)
    {
        CAPTURE(entry.name);
        const auto path = presetsRoot
            / (std::string (entry.name) + ".equatorpreset");
        const auto sourceBytes = readFile (path);
        REQUIRE_FALSE(sourceBytes.empty());
        const auto sourceHash = solstice::win::sha256File (path);
        REQUIRE(sourceHash.status.ok);
        const auto parsed = solstice::preset::parse (sourceBytes);
        REQUIRE(parsed.document);
        REQUIRE(solstice::preset::playable (*parsed.document));
        REQUIRE(solstice::preset::isEquator1Version (
            parsed.document->version().value));
        REQUIRE(entry.route < parsed.document->connections().size());
        const auto& route = parsed.document->connections()[entry.route];
        CHECK(route.source == "Keytracking 1:0");
        CHECK(route.destination == entry.destination);
        REQUIRE(parsed.document->keytrackingCurves().size() >= 1);
        const auto& keytracking =
            parsed.document->keytrackingCurves()[0];
        CHECK(keytracking.mode.value == "0");
        CHECK(keytracking.points.empty() == ! entry.populated);

        const auto zeroPlan =
            solstice::preset::planModMatrixWeight (
                *parsed.document, entry.route, "0");
        REQUIRE(zeroPlan.valid());
        const auto zero =
            solstice::preset::apply (*parsed.document, zeroPlan.plan);
        REQUIRE(zero.document);
        REQUIRE(solstice::preset::playable (*zero.document));
        CHECK(*zero.document->bytes() != sourceBytes);

        const auto render = [&] (
            const solstice::preset::PresetDocument& document,
            const std::string& expectedWeight,
            const int note)
        {
            const auto prefix =
                "MODMATRIX.connection." + std::to_string (entry.route);
            const auto reload = solstice::host::reloadBlocking (
                *loaded.session, document,
                solstice::host::presetReloadFirstLoadSettlePolls,
                {{prefix + ".source", "Keytracking 1:0", 1.0},
                 {prefix + ".dest", entry.destination, 1.0},
                 {prefix + ".weight", expectedWeight, 1.0}});
            REQUIRE_MESSAGE(reload.ok(), reload.error);
            const auto read =
                solstice::host::PresetStateAdapter::readLoadedPreset (
                    reload.state);
            REQUIRE_MESSAGE(read.error.empty(), read.error);
            CHECK(read.engineNode == "Equator");
            CHECK(read.uuid == parsed.document->uuid().value);
            CHECK(read.version == parsed.document->version().value);
            CHECK(read.values.at (prefix + ".source")
                  == "Keytracking 1:0");
            CHECK(read.values.at (prefix + ".dest") == entry.destination);
            CHECK(read.values.at (prefix + ".weight") == expectedWeight);
            const std::vector<solstice::host::MidiRenderEvent> events {
                {0, juce::MidiMessage::noteOn (1, note, 100.0F)},
                {48000, juce::MidiMessage::noteOff (1, note)}};
            const auto audio = loaded.session->renderMidi (events);
            REQUIRE_MESSAGE(audio.ok(), audio.error);
            REQUIRE(rms (audio) > 0.000001);
            return audio;
        };

        bool provedResponse = false;
        for (const int note : {36, 84})
        {
            const auto control =
                render (*zero.document, "0", note);
            const auto repeat =
                render (*zero.document, "0", note);
            const auto active =
                render (*parsed.document, route.weight.value, note);
            const auto controlRms = differenceRms (control, repeat);
            const auto responseRms = differenceRms (control, active);
            provedResponse =
                provedResponse || responseRms > 4.0 * controlRms;
            std::cout << "equator1-keytracking-reference\t" << entry.name
                      << "\troute=" << entry.route + 1
                      << "\tnote=" << note
                      << "\tmode=0"
                      << "\tnodes="
                      << keytracking.points.size()
                      << "\tzero-rms=" << std::setprecision (9)
                      << rms (control)
                      << "\tcontrol-rms=" << controlRms
                      << "\tresponse-rms=" << responseRms << '\n';
        }
        CHECK(provedResponse);
        CHECK(readFile (path) == sourceBytes);
        const auto hashAfter = solstice::win::sha256File (path);
        REQUIRE(hashAfter.status.ok);
        CHECK(hashAfter.sha256 == sourceHash.sha256);
    }
}

TEST_CASE("real host measures audible Equator 1 sampler Keytracking control")
{
    const auto path = factoryLibraryPath()
        / "Presets" / "equator1" / "RISE"
        / "Space Piano.equatorpreset";
    if (! std::filesystem::is_regular_file (path)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The Studio Player sampler Keytracking inputs are missing. This test case is skipped.");
        return;
    }

    constexpr std::array<std::size_t, 2> routeIndices {{44, 45}};
    const auto sourceBytes = readFile (path);
    const auto sourceHash = solstice::win::sha256File (path);
    REQUIRE(sourceHash.status.ok);
    const auto parsed = solstice::preset::parse (sourceBytes);
    REQUIRE(parsed.document);
    REQUIRE(solstice::preset::playable (*parsed.document));
    REQUIRE(solstice::preset::isEquator1Version (
        parsed.document->version().value));
    REQUIRE(parsed.document->uuid().value
            == "19497024ae704e2e8914ee94e52d17ce");
    REQUIRE(parsed.document->keytrackingCurves().size() >= 1);
    CHECK(parsed.document->keytrackingCurves()[0].mode.value == "1");
    for (std::size_t index = 0; index < routeIndices.size(); ++index)
    {
        const auto routeIndex = routeIndices[index];
        REQUIRE(routeIndex < parsed.document->connections().size());
        const auto& route =
            parsed.document->connections()[routeIndex];
        CHECK(route.source == "Keytracking 1:0");
        CHECK(route.destination
              == std::string ("Sampler Level:")
                  + std::to_string (index));
        CHECK(route.weight.value == "1");
        REQUIRE(route.mapping.has_value());
        CHECK(route.mapping->value == "0");
    }

    using Document =
        std::shared_ptr<const solstice::preset::PresetDocument>;
    auto zero = Document (parsed.document);
    for (const auto routeIndex : routeIndices)
    {
        const auto plan = solstice::preset::planModMatrixWeight (
            *zero, routeIndex, "0");
        REQUIRE(plan.valid());
        const auto applied =
            solstice::preset::apply (*zero, plan.plan);
        REQUIRE(applied.document);
        zero = Document (applied.document);
    }
    CHECK(*zero->bytes() != sourceBytes);
    auto samplersDisabled = Document (parsed.document);
    for (const auto* id : {"Sampler 1Enabled", "Sampler 2Enabled"})
    {
        const auto plan = solstice::preset::planParamValue (
            *samplersDisabled, id, "0");
        REQUIRE(plan.valid());
        const auto applied =
            solstice::preset::apply (*samplersDisabled, plan.plan);
        REQUIRE(applied.document);
        samplersDisabled = Document (applied.document);
    }

    struct Render
    {
        std::vector<float> samples;
    };
    const auto rmsOf = [] (const Render& render)
    {
        double sum = 0.0;
        for (const auto sample : render.samples)
            sum += static_cast<double> (sample) * sample;
        return render.samples.empty()
            ? 0.0
            : std::sqrt (
                sum / static_cast<double> (render.samples.size()));
    };
    const auto difference = [] (
        const Render& first, const Render& second)
    {
        REQUIRE(first.samples.size() == second.samples.size());
        double sum = 0.0;
        for (std::size_t index = 0;
             index < first.samples.size();
             ++index)
        {
            const auto delta =
                static_cast<double> (first.samples[index])
                - second.samples[index];
            sum += delta * delta;
        }
        return first.samples.empty()
            ? 0.0
            : std::sqrt (
                sum / static_cast<double> (first.samples.size()));
    };

    constexpr int note = 74;
    const std::vector<solstice::host::MidiRenderEvent> referenceEvents {
        {0, juce::MidiMessage::noteOn (1, note, 100.0F)},
        {48000, juce::MidiMessage::noteOff (1, note)}};
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded =
        solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto reference = [&] (
        const solstice::preset::PresetDocument& document,
        const std::string& expectedWeight)
    {
        std::vector<solstice::host::PresetReadbackField> expected;
        for (const auto routeIndex : routeIndices)
        {
            const auto prefix =
                "MODMATRIX.connection." + std::to_string (routeIndex);
            expected.push_back (
                {prefix + ".source", "Keytracking 1:0", 1.0});
            expected.push_back (
                {prefix + ".dest",
                 "Sampler Level:"
                     + std::to_string (
                         routeIndex - routeIndices.front()),
                 1.0});
            expected.push_back (
                {prefix + ".weight", expectedWeight, 1.0});
        }
        const auto reloaded = solstice::host::reloadBlocking (
            *loaded.session, document,
            solstice::host::presetReloadFirstLoadSettlePolls,
            expected);
        REQUIRE_MESSAGE(reloaded.ok(), reloaded.error);
        const auto read =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                reloaded.state);
        REQUIRE_MESSAGE(read.error.empty(), read.error);
        CHECK(read.engineNode == "Equator");
        CHECK(read.uuid == parsed.document->uuid().value);
        for (const auto routeIndex : routeIndices)
        {
            const auto prefix =
                "MODMATRIX.connection." + std::to_string (routeIndex);
            CHECK(read.values.at (prefix + ".weight")
                  == expectedWeight);
        }
        const auto audio =
            loaded.session->renderMidi (referenceEvents);
        REQUIRE_MESSAGE(audio.ok(), audio.error);
        return Render {audio.interleavedSamples};
    };

    const solstice::synth::LocalAssetResolver assets;
    const auto native = [&] (
        const solstice::preset::PresetDocument& document)
    {
        const auto compiled =
            solstice::synth::compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(
            compiled.preset, compiled.errorMessage (document));
        solstice::synth::PresetProcessor processor (
            *compiled.preset, 48000.0);
        solstice::synth::StereoBlock block;
        constexpr std::size_t release = 48000;
        constexpr std::size_t frames = 2 * release;
        const solstice::synth::MidiEvent on {
            solstice::synth::MidiEvent::Type::NoteOn,
            0, note, 100, 1};
        const solstice::synth::MidiEvent off {
            solstice::synth::MidiEvent::Type::NoteOff,
            release % block.frames, note, 0, 1};
        Render result;
        result.samples.reserve (2 * frames);
        for (std::size_t start = 0; start < frames;
             start += block.frames)
        {
            const auto count =
                std::min (block.frames, frames - start);
            const auto* event = start == 0 ? &on
                : start <= release && release < start + count
                    ? &off
                    : nullptr;
            processor.processBlock (
                block, event, event ? 1U : 0U, count);
            for (std::size_t index = 0; index < count; ++index)
            {
                result.samples.push_back (block.left[index]);
                result.samples.push_back (block.right[index]);
            }
        }
        return result;
    };

    const auto zeroReference = reference (*zero, "0");
    const auto repeatReference = reference (*zero, "0");
    const auto fullReference = reference (
        *parsed.document, "1");
    const auto zeroNative = native (*zero);
    const auto repeatNative = native (*zero);
    const auto fullNative = native (*parsed.document);
    const auto samplersDisabledNative =
        native (*samplersDisabled);
    const auto referenceControl =
        difference (zeroReference, repeatReference);
    const auto nativeControl =
        difference (zeroNative, repeatNative);
    const auto referenceResponse =
        difference (zeroReference, fullReference);
    const auto nativeResponse =
        difference (zeroNative, fullNative);
    std::cout << "equator1-sampler-keytracking\t"
              << "preset=Space Piano\tnote=" << note
              << "\treference-zero=" << std::setprecision (9)
              << rmsOf (zeroReference)
              << "\treference-control=" << referenceControl
              << "\treference-response=" << referenceResponse
              << "\tnative-zero=" << rmsOf (zeroNative)
              << "\tnative-control=" << nativeControl
              << "\tnative-response=" << nativeResponse
              << "\tnative-zero-disabled="
              << difference (zeroNative, samplersDisabledNative)
              << '\n';
    CHECK(rmsOf (zeroReference) > 0.000001);
    CHECK(rmsOf (fullReference) > 0.000001);
    CHECK(rmsOf (fullNative) > 0.000001);
    CHECK(referenceResponse > 4.0 * referenceControl);
    CHECK(difference (zeroNative, samplersDisabledNative) == 0.0);
    CHECK(readFile (path) == sourceBytes);
    const auto hashAfter = solstice::win::sha256File (path);
    REQUIRE(hashAfter.status.ok);
    CHECK(hashAfter.sha256 == sourceHash.sha256);
}

TEST_CASE("real host and Solstice agree which Equator 1 presets need Press and Slide")
{
    // Crickets FX raises its levels only from Press and Slide. Angelic Choir also plays a plain note.
    const auto roli = factoryLibraryPath().parent_path().parent_path();
    struct Case
    {
        std::filesystem::path path;
        bool gestureOnly;
    };
    const std::array<Case, 3> cases {{
        {factoryLibraryPath() / "Presets" / "equator1" / "BLOCKS" / "Crickets FX.equatorpreset", true},
        {roli / "Soundpacks" / "Video Games" / "Equator" / "Presets" / "Crickets FX.equatorpreset", true},
        {roli / "Soundpacks" / "Express your Elf" / "Equator" / "Presets" / "Angelic Choir.equatorpreset", false}}};
    if (! std::filesystem::exists (pluginPath)
        || ! std::all_of (cases.begin(), cases.end(),
                          [] (const Case& item) { return std::filesystem::is_regular_file (item.path); }))
    {
        MESSAGE("The Studio Player gesture inputs are missing. This test case is skipped.");
        return;
    }
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const solstice::synth::LocalAssetResolver assets;
    constexpr std::size_t release = 48000;
    constexpr std::size_t frames = 2 * release;
    const auto peakOf = [] (const std::vector<float>& samples)
    {
        float peak = 0.0F;
        for (const auto sample : samples)
            peak = std::max (peak, std::abs (sample));
        return peak;
    };
    for (const auto& [path, gestureOnly] : cases)
    {
        CAPTURE(path.u8string());
        const auto bytes = readFile (path);
        const auto before = solstice::win::sha256File (path);
        const auto parsed = solstice::preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session, *parsed.document, solstice::host::presetReloadFirstLoadSettlePolls, {});
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        const auto reference = [&] (const bool gestures)
        {
            std::vector<solstice::host::MidiRenderEvent> events {
                {0, juce::MidiMessage::noteOn (2, 60, juce::uint8 (100))}};
            if (gestures)
            {
                events.push_back ({0, juce::MidiMessage::channelPressureChange (2, 64)});
                events.push_back ({0, juce::MidiMessage::controllerEvent (2, 74, 64)});
            }
            events.push_back ({release, juce::MidiMessage::noteOff (2, 60)});
            const auto audio = loaded.session->renderMidi (events, frames);
            REQUIRE_MESSAGE(audio.ok(), audio.error);
            return audio.interleavedSamples;
        };
        // Studio Player loads sample sets in the background. A cold SFZ set of Angelic Choir takes about a minute,
        // and its oscillators sound at a steady level before that. Wait 90 s, then for four equal gesture renders.
        for (int wait = 0; wait < 45; ++wait)
            solstice::host::pumpMessages (2000);
        auto gestured = reference (true);
        for (int attempt = 0, stable = 0; attempt < 90 && stable < 3; ++attempt)
        {
            solstice::host::pumpMessages (2000);
            const auto again = reference (true);
            stable = peakOf (gestured) > 1.0e-4F
                    && std::abs (peakOf (again) - peakOf (gestured)) <= 0.15F * peakOf (again)
                ? stable + 1 : 0;
            gestured = again;
        }
        // Load the preset again so that no voice, gesture or effect tail of the gesture renders remains.
        const auto again = solstice::host::reloadBlocking (
            *loaded.session, *parsed.document, solstice::host::presetReloadFirstLoadSettlePolls, {});
        REQUIRE_MESSAGE(again.ok(), again.error);
        bool quiet = false;
        for (int attempt = 0; attempt < 20 && ! quiet; ++attempt)
        {
            const auto tail = loaded.session->renderMidi ({}, frames);
            REQUIRE_MESSAGE(tail.ok(), tail.error);
            quiet = peakOf (tail.interleavedSamples) <= 1.0e-6F;
        }
        CHECK(quiet);
        const auto plain = reference (false);
        std::cout << "gesture-only\t" << path.stem().u8string() << "\tstudio plain peak=" << peakOf (plain)
                  << "\tgesture peak=" << peakOf (gestured) << '\n';
        CHECK(peakOf (gestured) > 1.0e-4F);
        CHECK((peakOf (plain) <= 1.0e-6F) == gestureOnly);

        const auto compiled = solstice::synth::compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        const auto native = [&] (const bool gestures)
        {
            solstice::synth::PresetProcessor processor (*compiled.preset, 48000.0);
            solstice::synth::StereoBlock block;
            const std::array<solstice::synth::MidiEvent, 3> start {{
                {solstice::synth::MidiEvent::Type::NoteOn, 0, 60, 100, 1},
                {solstice::synth::MidiEvent::Type::ChannelPressure, 0, 60, 100, 1, 0, 64},
                {solstice::synth::MidiEvent::Type::ControlChange, 0, 60, 100, 1, 74, 64}}};
            const solstice::synth::MidiEvent off {
                solstice::synth::MidiEvent::Type::NoteOff, release % block.frames, 60, 0, 1};
            std::vector<float> samples;
            for (std::size_t begin = 0; begin < frames; begin += block.frames)
            {
                const auto count = std::min (block.frames, frames - begin);
                const auto* event = begin == 0 ? start.data()
                    : begin <= release && release < begin + count ? &off : nullptr;
                const auto events = event == nullptr ? 0U : begin == 0 && gestures ? 3U : 1U;
                processor.processBlock (block, event, events, count);
                for (std::size_t i = 0; i < count; ++i)
                {
                    samples.push_back (block.left[i]);
                    samples.push_back (block.right[i]);
                }
            }
            return samples;
        };
        CHECK((peakOf (native (false)) <= 1.0F / 32768.0F) == gestureOnly);
        CHECK(peakOf (native (true)) > 1.0e-4F);
        const auto after = solstice::win::sha256File (path);
        CHECK(after.sha256 == before.sha256);
    }
}

TEST_CASE("real host round trips 2.x through Equator 1")
{
    const auto factoryRoot = factoryLibraryPath();
    const auto legacyPath = factoryRoot
        / "Presets" / "equator1" / "BLOCKS" / "Drama Brass.equatorpreset";
    if (factoryRoot.empty()
        || ! std::filesystem::is_regular_file (legacyPath)
        || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The Studio Player round-trip inputs are missing. This test case is skipped.");
        return;
    }

    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR);
    const auto modern = solstice::preset::parse (readFile (
        root / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    const auto legacy =
        solstice::preset::parse (readFile (legacyPath));
    REQUIRE(modern.valid());
    REQUIRE(legacy.document);
    REQUIRE(solstice::preset::playable (*legacy.document));

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto check = [&] (
        const solstice::preset::PresetDocument& expected,
        const char* node,
        const char* loadedVersion,
        const int settlePolls)
    {
        const auto reload =
            solstice::host::reloadBlocking (
                *loaded.session, expected, settlePolls);
        if (! reload.ok())
        {
            const auto state = loaded.session->getState();
            if (state.ok())
            {
                const auto actual =
                    solstice::host::PresetStateAdapter::readLoadedPreset (
                        state);
                std::cout << "equator1-roundtrip-failure\trequested-node="
                          << node << "\tactual-node=" << actual.engineNode
                          << "\trequested-uuid=" << expected.uuid().value
                          << "\tactual-uuid=" << actual.uuid
                          << "\trequested-version="
                          << expected.version().value
                          << "\tactual-version=" << actual.version
                          << "\terror=" << actual.error << '\n';
            }
        }
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        const auto read =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                reload.state);
        REQUIRE(read.error.empty());
        CHECK(read.engineNode == node);
        CHECK(read.uuid == expected.uuid().value);
        CHECK(read.version == loadedVersion);
        std::cout << "equator1-roundtrip\tnode=" << read.engineNode
                  << "\tuuid=" << read.uuid
                  << "\tversion=" << read.version << '\n';
    };

    check (
        *modern.document,
        "Equator2",
        "2.0.16",
        solstice::host::presetReloadFirstLoadSettlePolls);
    check (*legacy.document, "Equator", "1.9.6", 0);
    check (*modern.document, "Equator2", "2.0.16", 0);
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
    const auto parameters = loaded.session->listParameters();
    REQUIRE_MESSAGE(parameters.ok(), parameters.error);
    const auto performance =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    const auto mpe = solstice::host::findMpeParameters (parameters);
    REQUIRE(mpe.found);
    const auto level =
        loaded.session->readParameterValue (performance.level);
    REQUIRE_MESSAGE(level.ok(), level.error);

    solstice::host::LiveAudio liveAudio;
    const auto opened = liveAudio.open (*loaded.session);
    REQUIRE_MESSAGE(opened.ok(), opened.error);
    const auto note = liveAudio.sendLocalMidi (
        {solstice::host::HostMidiCommand::Kind::NoteStart, 1, 60, 100});
    REQUIRE(note.accepted);
    solstice::host::pumpMessages (100);

    CHECK(loaded.session->isLive());
    const auto liveRender = loaded.session->renderFixedMidi();
    CHECK(liveRender.error
          == "Render needs an offline host. Close live audio first.");

    const auto currentState = loaded.session->getState();
    REQUIRE_MESSAGE(currentState.ok(), currentState.error);
    const auto candidateState =
        solstice::host::PresetStateAdapter::build (
            *presetB.document, currentState);
    REQUIRE_MESSAGE(candidateState.ok(), candidateState.error);
    const auto candidatePreset =
        solstice::host::PresetStateAdapter::readLoadedPreset (
            candidateState);
    CHECK(candidatePreset.hasMpeConfiguration);

    const auto loadedB = solstice::host::reloadBlocking (
        *loaded.session, *presetB.document, 1);
    REQUIRE_MESSAGE(loadedB.ok(), loadedB.error);
    REQUIRE(loaded.session->setParameterValue (
                performance.level, level.value)
                .ok());
    const auto mpeValues = solstice::host::mpeParameterValues ({});
    const std::array<const solstice::host::PerformanceParameter*, 5>
        mpeParameters {
            &mpe.enabled,
            &mpe.zoneType,
            &mpe.channels,
            &mpe.firstChannel,
            &mpe.lastChannel
        };
    for (std::size_t index = 0; index < mpeParameters.size(); ++index)
        REQUIRE(loaded.session->setParameterValue (
                    *mpeParameters[index], mpeValues[index])
                    .ok());
    const auto refreshed = liveAudio.refresh();
    REQUIRE_MESSAGE(refreshed.ok(), refreshed.error);
    for (int poll = 0;
         poll < 20 && liveAudio.lastOutputPeak() <= 1.0e-5F;
         ++poll)
    {
        solstice::host::pumpMessages (50);
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
    }
    const auto feedback = liveAudio.feedback();
    REQUIRE(feedback.noteCount == 1);
    CHECK(feedback.notes[0].active);
    CHECK(liveAudio.midiReplayCount() > 0);
    CHECK(liveAudio.lastOutputPeak() > 1.0e-5F);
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

namespace
{
std::shared_ptr<const solstice::preset::PresetDocument> applyChecked (
    const std::shared_ptr<const solstice::preset::PresetDocument>& document,
    const solstice::preset::PlanResult& planned)
{
    REQUIRE(document != nullptr);
    REQUIRE(planned.valid());
    const auto applied = solstice::preset::apply (*document, planned.plan);
    REQUIRE(applied.valid());
    return applied.document;
}

std::shared_ptr<const solstice::preset::PresetDocument> withUuid (
    const std::shared_ptr<const solstice::preset::PresetDocument>& document,
    const std::string& uuid)
{
    return applyChecked (
        document, solstice::preset::planRootUuid (*document, uuid));
}

std::shared_ptr<const solstice::preset::PresetDocument> setParam (
    const std::shared_ptr<const solstice::preset::PresetDocument>& document,
    const std::string& id,
    const std::string& value)
{
    return applyChecked (
        document, solstice::preset::planParamValue (*document, id, value));
}

std::shared_ptr<const solstice::preset::PresetDocument> initMpeDocument()
{
    const auto parsed = solstice::preset::parse (readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::shared_ptr<const solstice::preset::PresetDocument> withKeytracking2Mode (
    const std::shared_ptr<const solstice::preset::PresetDocument>& document,
    const std::string& mode)
{
    const auto curve = std::find_if (
        document->keytrackingCurves().begin(), document->keytrackingCurves().end(),
        [] (const auto& item) { return item.curve == 2; });
    REQUIRE(curve != document->keytrackingCurves().end());
    const auto& span = curve->mode.valueSpan;
    REQUIRE(span.end == span.start + 1);
    REQUIRE(mode.size() == 1);
    auto bytes = *document->bytes();
    REQUIRE(bytes.substr (span.start, span.end - span.start) == curve->mode.value);
    bytes[span.start] = mode[0];
    const auto parsed = solstice::preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    auto restored = *parsed.document->bytes();
    restored[span.start] = curve->mode.value[0];
    CHECK(restored == *document->bytes());
    return parsed.document;
}

std::map<std::string, std::string> keytrackingFields (
    const solstice::preset::PresetDocument& document)
{
    std::map<std::string, std::string> fields;
    for (const auto& curve : document.keytrackingCurves())
    {
        const auto name = "KEYTRACKING" + std::to_string (curve.curve);
        fields[name + ".mode"] = curve.mode.value;
        fields[name + ".node.count"] = std::to_string (curve.points.size());
        for (std::size_t index = 0; index < curve.points.size(); ++index)
        {
            const auto prefix = name + ".node." + std::to_string (index);
            fields[prefix + ".pitch"] = curve.points[index].pitch.value;
            fields[prefix + ".amount"] = curve.points[index].amount.value;
        }
    }
    return fields;
}

void checkKeytrackingFields (
    const solstice::host::LoadedPreset& readback,
    const std::map<std::string, std::string>& fields)
{
    REQUIRE(readback.error.empty());
    for (const auto& field : fields)
    {
        CAPTURE(field.first);
        const auto found = readback.values.find (field.first);
        REQUIRE(found != readback.values.end());
        CHECK(found->second == field.second);
    }
}

solstice::host::LoadedPreset restoreKeytrackingState (
    solstice::host::HostSession& session,
    const solstice::host::PluginStateBlob& state,
    const std::string& uuid)
{
    // Let the new player graph finish its startup restore before setting a dumped state.
    solstice::host::pumpMessages (
        solstice::host::presetReloadFirstLoadSettlePolls
        * solstice::host::presetReloadPollIntervalMilliseconds);
    solstice::host::LoadedPreset last;
    for (int attempt = 0; attempt < solstice::host::presetReloadMaximumAttempts; ++attempt)
    {
        const auto set = session.setState (state);
        REQUIRE_MESSAGE(set.ok(), set.error);
        int matches = 0;
        for (int poll = 0; poll < solstice::host::presetReloadMaximumPolls; ++poll)
        {
            solstice::host::pumpMessages (solstice::host::presetReloadPollIntervalMilliseconds);
            const auto current = session.getState();
            REQUIRE_MESSAGE(current.ok(), current.error);
            last = solstice::host::PresetStateAdapter::readLoadedPreset (current);
            if (last.error.empty() && last.engineNode == "Equator2" && last.uuid == uuid)
            {
                if (++matches == 3)
                    return last;
            }
            else
                matches = 0;
        }
    }
    const auto restored = last.error.empty() && last.engineNode == "Equator2" && last.uuid == uuid;
    CHECK_MESSAGE(restored,
                  "The fresh instance did not keep the dumped preset UUID: " << uuid
                      << "; last UUID: " << last.uuid << "; last error: " << last.error);
    return last;
}

std::optional<std::size_t> findConnection (
    const solstice::host::LoadedPreset& loaded,
    const std::string& source,
    const std::string& dest)
{
    const auto countIt = loaded.values.find ("MODMATRIX.connection.count");
    if (countIt == loaded.values.end())
        return std::nullopt;
    const auto count = static_cast<std::size_t> (std::stoul (countIt->second));
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto prefix =
            "MODMATRIX.connection." + std::to_string (index);
        const auto sourceIt = loaded.values.find (prefix + ".source");
        const auto destIt = loaded.values.find (prefix + ".dest");
        if (sourceIt != loaded.values.end() && destIt != loaded.values.end()
            && sourceIt->second == source && destIt->second == dest)
            return index;
    }
    return std::nullopt;
}

// One MPE note on a member channel. The gesture value goes through the app MIDI router, so
// Glide is a per-note pitch bend, Slide is CC74, Press is channel pressure, and Lift is the note-off velocity.
std::vector<solstice::host::MidiRenderEvent> gestureEvents (
    const solstice::host::HostMidiCommand::Kind gesture, const int value)
{
    using Kind = solstice::host::HostMidiCommand::Kind;
    std::vector<solstice::host::MidiRenderEvent> events;
    const auto append = [&events] (const juce::MidiBuffer& buffer, const std::size_t offset)
    {
        std::size_t index = 0;
        for (const auto event : buffer)
            events.push_back ({offset + index++, event.getMessage()});
    };
    solstice::host::HostMidiRouter router;
    append (router.configurationMessages(), 512);
    const auto start = router.send ({Kind::NoteStart, 1, 60, gesture == Kind::NoteStart ? value : 100});
    REQUIRE(start.accepted);
    append (start.messages, 1024);
    if (gesture == Kind::PitchBend || gesture == Kind::Pressure || gesture == Kind::Slide)
    {
        const auto moved = router.send ({gesture, 1, 60, value});
        REQUIRE(moved.accepted);
        append (moved.messages, 2048);
    }
    const auto end = router.send ({Kind::NoteEnd, 1, 60, gesture == Kind::NoteEnd ? value : 64});
    REQUIRE(end.accepted);
    append (end.messages, 24000);
    return events;
}
} // namespace

TEST_CASE("real host proves structural edits")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto base = initMpeDocument();
    const auto loadedBase = solstice::host::reloadBlocking (
        *loaded.session,
        *base,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedBase.ok(), loadedBase.error);
    const auto renderBase = loaded.session->renderFixedMidi();
    REQUIRE(renderBase.ok());
    const auto rmsBase = rms (renderBase);
    CHECK(rmsBase > 0.000001);

    // 1. Effect type change and slot settings.
    {
        auto bitcrusher = applyChecked (
            base,
            solstice::preset::planEffectType (
                *base, 1, solstice::preset::EffectType::Bitcrusher));
        bitcrusher = setParam (bitcrusher, "Effect 1 Bitcrusher Crush", "0.8");
        bitcrusher = setParam (bitcrusher, "Effect 1 Bitcrusher Reduce", "0.7");
        bitcrusher = withUuid (bitcrusher, "11111111111111111111111111111101");

        const auto loadedBitcrusher =
            solstice::host::reloadBlocking (*loaded.session, *bitcrusher, 0);
        REQUIRE_MESSAGE(loadedBitcrusher.ok(), loadedBitcrusher.error);
        const auto readBitcrusher =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedBitcrusher.state);
        REQUIRE(readBitcrusher.error.empty());
        CHECK(readBitcrusher.values.at ("EFFECT_CHAIN.slot.0.categoryId")
              == "1");
        CHECK(readBitcrusher.values.at ("PARAM.Effect 1 Type.value") == "1.0");
        CHECK(readBitcrusher.values.at ("PARAM.Effect 1 Enabled.value")
              == "1.0");
        CHECK(std::stod (readBitcrusher.values.at (
                  "PARAM.Effect 1 Bitcrusher Crush.value"))
              == doctest::Approx (0.8).epsilon (1e-6));
        CHECK(std::stod (readBitcrusher.values.at (
                  "PARAM.Effect 1 Bitcrusher Reduce.value"))
              == doctest::Approx (0.7).epsilon (1e-6));
        const auto renderBitcrusher = loaded.session->renderFixedMidi();
        REQUIRE(renderBitcrusher.ok());
        CHECK(differenceRms (renderBase, renderBitcrusher) > 0.001);

        auto utility = applyChecked (
            bitcrusher,
            solstice::preset::planEffectType (
                *bitcrusher, 1, solstice::preset::EffectType::UtilityGain));
        utility = setParam (utility, "Effect 1 Utility Gain", "0.25");
        utility = withUuid (utility, "11111111111111111111111111111102");

        const auto loadedUtility =
            solstice::host::reloadBlocking (*loaded.session, *utility, 0);
        REQUIRE_MESSAGE(loadedUtility.ok(), loadedUtility.error);
        const auto readUtility =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedUtility.state);
        REQUIRE(readUtility.error.empty());
        CHECK(readUtility.values.at ("EFFECT_CHAIN.slot.0.categoryId")
              == "16");
        CHECK(readUtility.values.at ("PARAM.Effect 1 Type.value") == "16.0");
        CHECK(std::stod (readUtility.values.at (
                  "PARAM.Effect 1 Utility Gain.value"))
              == doctest::Approx (0.25).epsilon (1e-6));
        const auto renderUtility = loaded.session->renderFixedMidi();
        REQUIRE(renderUtility.ok());
        CHECK(rms (renderUtility) < rmsBase * 0.5);

        auto emptied = applyChecked (
            utility,
            solstice::preset::planEffectType (
                *utility, 1, solstice::preset::EffectType::Empty));
        emptied = withUuid (emptied, "11111111111111111111111111111103");

        const auto loadedEmpty =
            solstice::host::reloadBlocking (*loaded.session, *emptied, 0);
        REQUIRE_MESSAGE(loadedEmpty.ok(), loadedEmpty.error);
        const auto readEmpty =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedEmpty.state);
        REQUIRE(readEmpty.error.empty());
        CHECK(readEmpty.values.at ("EFFECT_CHAIN.slot.0.categoryId") == "0");
        CHECK(readEmpty.values.at ("PARAM.Effect 1 Type.value") == "0.0");
        CHECK(readEmpty.values.at ("PARAM.Effect 1 Enabled.value") == "0.0");
        const auto renderEmpty = loaded.session->renderFixedMidi();
        REQUIRE(renderEmpty.ok());
        CHECK(rms (renderEmpty) == doctest::Approx (rmsBase).epsilon (0.05));
    }

    // 2. Effect move and swap.
    {
        auto before = applyChecked (
            base,
            solstice::preset::planEffectType (
                *base, 1, solstice::preset::EffectType::SimpleDist));
        before = setParam (before, "Effect 1 Simple Distortion Drive", "0.9");
        before = applyChecked (
            before,
            solstice::preset::planEffectType (
                *before, 2, solstice::preset::EffectType::UtilityGain));
        before = setParam (before, "Effect 2 Utility Gain", "0.25");
        before = applyChecked (
            before,
            solstice::preset::planModMatrixAdd (
                *before, "LFO 1:0", "Effect 1:6"));
        before = applyChecked (
            before,
            solstice::preset::planModMatrixWeight (
                *before, before->connections().size() - 1, "0.2"));
        before = withUuid (before, "22222222222222222222222222222201");

        const auto loadedBefore =
            solstice::host::reloadBlocking (*loaded.session, *before, 0);
        REQUIRE_MESSAGE(loadedBefore.ok(), loadedBefore.error);
        const auto readBefore =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedBefore.state);
        REQUIRE(readBefore.error.empty());
        CHECK(readBefore.values.at ("EFFECT_CHAIN.slot.0.categoryId") == "2");
        CHECK(readBefore.values.at ("EFFECT_CHAIN.slot.1.categoryId") == "16");
        CHECK(findConnection (readBefore, "LFO 1:0", "Effect 1:6").has_value());
        const auto renderBefore = loaded.session->renderFixedMidi();
        REQUIRE(renderBefore.ok());

        auto swapped = applyChecked (
            before, solstice::preset::planEffectMove (*before, 1, 2));
        swapped = withUuid (swapped, "22222222222222222222222222222202");

        const auto loadedSwapped =
            solstice::host::reloadBlocking (*loaded.session, *swapped, 0);
        REQUIRE_MESSAGE(loadedSwapped.ok(), loadedSwapped.error);
        const auto readSwapped =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedSwapped.state);
        REQUIRE(readSwapped.error.empty());
        CHECK(readSwapped.values.at ("EFFECT_CHAIN.slot.0.categoryId") == "16");
        CHECK(readSwapped.values.at ("EFFECT_CHAIN.slot.1.categoryId") == "2");
        CHECK(readSwapped.values.at ("PARAM.Effect 1 Type.value") == "16.0");
        CHECK(readSwapped.values.at ("PARAM.Effect 2 Type.value") == "2.0");
        CHECK(std::stod (readSwapped.values.at (
                  "PARAM.Effect 1 Utility Gain.value"))
              == doctest::Approx (0.25).epsilon (1e-6));
        CHECK(std::stod (readSwapped.values.at (
                  "PARAM.Effect 2 Simple Distortion Drive.value"))
              == doctest::Approx (0.9).epsilon (1e-6));
        CHECK(findConnection (readSwapped, "LFO 1:0", "Effect 2:6").has_value());
        CHECK_FALSE(
            findConnection (readSwapped, "LFO 1:0", "Effect 1:6").has_value());
        const auto renderSwapped = loaded.session->renderFixedMidi();
        REQUIRE(renderSwapped.ok());
        CHECK(differenceRms (renderBefore, renderSwapped) > 0.0001);

        auto moved = applyChecked (
            swapped, solstice::preset::planEffectMove (*swapped, 2, 3));
        moved = withUuid (moved, "22222222222222222222222222222203");

        const auto loadedMoved =
            solstice::host::reloadBlocking (*loaded.session, *moved, 0);
        REQUIRE_MESSAGE(loadedMoved.ok(), loadedMoved.error);
        const auto readMoved =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedMoved.state);
        REQUIRE(readMoved.error.empty());
        CHECK(readMoved.values.at ("EFFECT_CHAIN.slot.1.categoryId") == "0");
        CHECK(readMoved.values.at ("EFFECT_CHAIN.slot.2.categoryId") == "2");
        CHECK(readMoved.values.at ("PARAM.Effect 2 Type.value") == "0.0");
        CHECK(readMoved.values.at ("PARAM.Effect 2 Enabled.value") == "0.0");
        CHECK(readMoved.values.at ("PARAM.Effect 3 Type.value") == "2.0");
        CHECK(std::stod (readMoved.values.at (
                  "PARAM.Effect 3 Simple Distortion Drive.value"))
              == doctest::Approx (0.9).epsilon (1e-6));
        CHECK(findConnection (readMoved, "LFO 1:0", "Effect 3:6").has_value());
    }

    // 3. Route add and remove.
    {
        auto routeBase = setParam (base, "Filter 1 Enabled", "1.0");
        routeBase = setParam (routeBase, "Filter 1 Cutoff", "0.2");
        routeBase = setParam (routeBase, "LFO 1 Frequency", "0.5");
        routeBase = withUuid (routeBase, "33333333333333333333333333333301");
        const auto baseCount = routeBase->connections().size();

        const auto loadedRouteBase =
            solstice::host::reloadBlocking (*loaded.session, *routeBase, 0);
        REQUIRE_MESSAGE(loadedRouteBase.ok(), loadedRouteBase.error);
        const auto renderRouteBase = loaded.session->renderFixedMidi();
        REQUIRE(renderRouteBase.ok());

        auto added = applyChecked (
            routeBase,
            solstice::preset::planModMatrixAdd (
                *routeBase, "LFO 1:0", "Filter 1:0"));
        REQUIRE(added->connections().size() == baseCount + 1);
        std::optional<std::size_t> addedIndex;
        for (std::size_t index = 0; index < added->connections().size(); ++index)
        {
            if (added->connections()[index].source == "LFO 1:0"
                && added->connections()[index].destination == "Filter 1:0")
            {
                addedIndex = index;
                break;
            }
        }
        REQUIRE(addedIndex.has_value());
        added = withUuid (added, "33333333333333333333333333333302");

        const auto loadedAdded =
            solstice::host::reloadBlocking (*loaded.session, *added, 0);
        REQUIRE_MESSAGE(loadedAdded.ok(), loadedAdded.error);
        const auto readAdded =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedAdded.state);
        REQUIRE(readAdded.error.empty());
        CHECK(readAdded.values.at ("MODMATRIX.connection.count")
              == std::to_string (baseCount + 1));
        const auto readAddedIndex =
            findConnection (readAdded, "LFO 1:0", "Filter 1:0");
        REQUIRE(readAddedIndex.has_value());
        CHECK(readAdded.values.at (
                  "MODMATRIX.connection." + std::to_string (*readAddedIndex)
                  + ".weight")
              == "1.0");

        auto weighted = applyChecked (
            added,
            solstice::preset::planModMatrixWeight (*added, *addedIndex, "0.8"));
        weighted = withUuid (weighted, "33333333333333333333333333333303");

        const auto loadedWeighted =
            solstice::host::reloadBlocking (*loaded.session, *weighted, 0);
        REQUIRE_MESSAGE(loadedWeighted.ok(), loadedWeighted.error);
        const auto readWeighted =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedWeighted.state);
        REQUIRE(readWeighted.error.empty());
        CHECK(std::stod (readWeighted.values.at (
                  "MODMATRIX.connection." + std::to_string (*readAddedIndex)
                  + ".weight"))
              == doctest::Approx (0.8).epsilon (1e-6));
        const auto renderWeighted = loaded.session->renderFixedMidi();
        REQUIRE(renderWeighted.ok());
        CHECK(differenceRms (renderRouteBase, renderWeighted) > 0.001);

        auto removed = applyChecked (
            weighted,
            solstice::preset::planModMatrixRemove (*weighted, *addedIndex));
        removed = withUuid (removed, "33333333333333333333333333333304");

        const auto loadedRemoved =
            solstice::host::reloadBlocking (*loaded.session, *removed, 0);
        REQUIRE_MESSAGE(loadedRemoved.ok(), loadedRemoved.error);
        const auto readRemoved =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedRemoved.state);
        REQUIRE(readRemoved.error.empty());
        CHECK(readRemoved.values.at ("MODMATRIX.connection.count")
              == std::to_string (baseCount));
        CHECK_FALSE(
            findConnection (readRemoved, "LFO 1:0", "Filter 1:0").has_value());
        const auto renderRemoved = loaded.session->renderFixedMidi();
        REQUIRE(renderRemoved.ok());
        CHECK(differenceRms (renderRouteBase, renderRemoved) < 0.0001);
    }

    // 4. Source type switch and wavetable reference.
    {
        auto sine = applyChecked (
            base,
            solstice::preset::planWavetableChoice (
                *base, 1, "sine", std::string ("")));
        sine = withUuid (sine, "44444444444444444444444444444401");

        const auto loadedSine =
            solstice::host::reloadBlocking (*loaded.session, *sine, 0);
        REQUIRE_MESSAGE(loadedSine.ok(), loadedSine.error);
        const auto readSine =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedSine.state);
        REQUIRE(readSine.error.empty());
        CHECK(readSine.values.at ("WAVETABlE.slot.0.id") == "sine");
        const auto renderSine = loaded.session->renderFixedMidi();
        REQUIRE(renderSine.ok());
        const auto rmsSine = rms (renderSine);
        CHECK(rmsSine > 0.000001);
        CHECK(differenceRms (renderBase, renderSine) > 0.001);

        auto noise = applyChecked (
            sine,
            solstice::preset::planSourceType (
                *sine, 1, solstice::preset::SourceType::Noise));
        noise = withUuid (noise, "44444444444444444444444444444402");

        const auto loadedNoise =
            solstice::host::reloadBlocking (*loaded.session, *noise, 0);
        REQUIRE_MESSAGE(loadedNoise.ok(), loadedNoise.error);
        const auto readNoise =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedNoise.state);
        REQUIRE(readNoise.error.empty());
        CHECK(readNoise.values.at ("PARAM.Source 1 Type.value") == "2.0");
        CHECK(readNoise.values.at ("PARAM.Source 1 Noise Type.value") == "1.0");
        const auto renderNoise = loaded.session->renderFixedMidi();
        REQUIRE(renderNoise.ok());
        CHECK(rms (renderNoise) > 0.000001);
        CHECK(differenceRms (renderSine, renderNoise) > 0.001);

        auto back = applyChecked (
            noise,
            solstice::preset::planSourceType (
                *noise, 1, solstice::preset::SourceType::Wavetable));
        back = withUuid (back, "44444444444444444444444444444403");

        const auto loadedBack =
            solstice::host::reloadBlocking (*loaded.session, *back, 0);
        REQUIRE_MESSAGE(loadedBack.ok(), loadedBack.error);
        const auto readBack =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedBack.state);
        REQUIRE(readBack.error.empty());
        CHECK(readBack.values.at ("PARAM.Source 1 Type.value") == "0.0");
        CHECK(readBack.values.at ("WAVETABlE.slot.0.id") == "sine");
        const auto renderBack = loaded.session->renderFixedMidi();
        REQUIRE(renderBack.ok());
        CHECK(rms (renderBack) == doctest::Approx (rmsSine).epsilon (0.05));
    }

    // 5. Keytracking point edit.
    {
        auto keyBase = setParam (base, "Filter 1 Enabled", "1.0");
        keyBase = setParam (keyBase, "Filter 1 Cutoff", "0.0");
        keyBase = applyChecked (
            keyBase,
            solstice::preset::planModMatrixAdd (
                *keyBase, "Keytracking 1:0", "Filter 1:0"));
        keyBase = applyChecked (
            keyBase,
            solstice::preset::planModMatrixWeight (
                *keyBase, keyBase->connections().size() - 1, "1.0"));
        keyBase = withUuid (keyBase, "55555555555555555555555555555501");

        const auto loadedKeyBase =
            solstice::host::reloadBlocking (*loaded.session, *keyBase, 0);
        REQUIRE_MESSAGE(loadedKeyBase.ok(), loadedKeyBase.error);
        const auto readKeyBase =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedKeyBase.state);
        REQUIRE(readKeyBase.error.empty());
        CHECK(readKeyBase.values.at ("KEYTRACKING1.node.count") == "2");
        const auto renderKeyBase = loaded.session->renderFixedMidi();
        REQUIRE(renderKeyBase.ok());

        auto edited = applyChecked (
            keyBase,
            solstice::preset::planKeytrackingPointAdd (
                *keyBase, 1, "0.5", "0.2"));
        edited = applyChecked (
            edited,
            solstice::preset::planKeytrackingPointMove (
                *edited, 1, 1, "0.5", "0.95"));
        edited = withUuid (edited, "55555555555555555555555555555502");

        const auto loadedEdited =
            solstice::host::reloadBlocking (*loaded.session, *edited, 0);
        REQUIRE_MESSAGE(loadedEdited.ok(), loadedEdited.error);
        const auto readEdited =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedEdited.state);
        REQUIRE(readEdited.error.empty());
        CHECK(readEdited.values.at ("KEYTRACKING1.node.count") == "3");
        CHECK(std::stod (readEdited.values.at ("KEYTRACKING1.node.1.pitch"))
              == doctest::Approx (0.5).epsilon (1e-6));
        CHECK(std::stod (readEdited.values.at ("KEYTRACKING1.node.1.amount"))
              == doctest::Approx (0.95).epsilon (1e-6));
        const auto renderEdited = loaded.session->renderFixedMidi();
        REQUIRE(renderEdited.ok());
        CHECK(differenceRms (renderKeyBase, renderEdited) > 0.001);

        auto removed = applyChecked (
            edited,
            solstice::preset::planKeytrackingPointRemove (*edited, 1, 1));
        removed = withUuid (removed, "55555555555555555555555555555503");

        const auto loadedRemoved =
            solstice::host::reloadBlocking (*loaded.session, *removed, 0);
        REQUIRE_MESSAGE(loadedRemoved.ok(), loadedRemoved.error);
        const auto readRemoved =
            solstice::host::PresetStateAdapter::readLoadedPreset (
                loadedRemoved.state);
        REQUIRE(readRemoved.error.empty());
        CHECK(readRemoved.values.at ("KEYTRACKING1.node.count") == "2");
        const auto renderRemoved = loaded.session->renderFixedMidi();
        REQUIRE(renderRemoved.ok());
        CHECK(differenceRms (renderKeyBase, renderRemoved) < 0.0001);
    }

    // 6. Expression point edits. The fixed render uses full velocity, which the locked end point maps to 1.
    // A half velocity reads the inner part of the Strike curve.
    {
        const std::vector<solstice::host::MidiRenderEvent> halfStrike {
            {0, juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (64))},
            {48000U, juce::MidiMessage::noteOff (1, 60)}};
        auto strikeBase = setParam (base, "Filter 1 Enabled", "1.0");
        strikeBase = setParam (strikeBase, "Filter 1 Cutoff", "0.0");
        strikeBase = applyChecked (
            strikeBase,
            solstice::preset::planModMatrixAdd (*strikeBase, "Strike 1:0", "Filter 1:0"));
        strikeBase = applyChecked (
            strikeBase,
            solstice::preset::planModMatrixWeight (
                *strikeBase, strikeBase->connections().size() - 1, "1.0"));
        strikeBase = withUuid (strikeBase, "66666666666666666666666666666601");

        const auto loadedStrikeBase =
            solstice::host::reloadBlocking (*loaded.session, *strikeBase, 0);
        REQUIRE_MESSAGE(loadedStrikeBase.ok(), loadedStrikeBase.error);
        const auto readStrikeBase =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedStrikeBase.state);
        REQUIRE(readStrikeBase.error.empty());
        CHECK(readStrikeBase.values.at ("STRIKE0.node.count") == "0");
        const auto renderStrikeBase = loaded.session->renderMidi (halfStrike);
        REQUIRE(renderStrikeBase.ok());

        auto added = applyChecked (
            strikeBase,
            solstice::preset::planExpressionPointAdd (*strikeBase, "STRIKE0", "0.5", "0.2"));
        const auto move =
            solstice::preset::planExpressionPointMove (*added, "STRIKE0", 1, "0.5", "0.95");
        auto edited = withUuid (applyChecked (added, move), "66666666666666666666666666666602");

        // The app readback fields for the move cover the whole curve, so the reload proves each stored point.
        const auto moveFields = solstice::app::presetReadbackFields (*edited, move);
        REQUIRE(moveFields.size() >= 7);
        const auto loadedEdited =
            solstice::host::reloadBlocking (*loaded.session, *edited, 0, moveFields);
        REQUIRE_MESSAGE(loadedEdited.ok(), loadedEdited.error);
        const auto readEdited =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedEdited.state);
        REQUIRE(readEdited.error.empty());
        CHECK(readEdited.values.at ("STRIKE0.node.count") == "3");
        CHECK(std::stod (readEdited.values.at ("STRIKE0.node.1.x"))
              == doctest::Approx (0.5).epsilon (1e-6));
        CHECK(std::stod (readEdited.values.at ("STRIKE0.node.1.y"))
              == doctest::Approx (0.95).epsilon (1e-6));
        const auto renderEdited = loaded.session->renderMidi (halfStrike);
        REQUIRE(renderEdited.ok());
        CHECK(differenceRms (renderStrikeBase, renderEdited) > 0.001);

        const auto remove =
            solstice::preset::planExpressionPointRemove (*edited, "STRIKE0", 1);
        auto removed = withUuid (applyChecked (edited, remove), "66666666666666666666666666666603");
        const auto loadedRemoved = solstice::host::reloadBlocking (
            *loaded.session, *removed, 0,
            solstice::app::presetReadbackFields (*removed, remove));
        REQUIRE_MESSAGE(loadedRemoved.ok(), loadedRemoved.error);
        const auto readRemoved =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedRemoved.state);
        REQUIRE(readRemoved.error.empty());
        CHECK(readRemoved.values.at ("STRIKE0.node.count") == "2");
        const auto renderRemoved = loaded.session->renderMidi (halfStrike);
        REQUIRE(renderRemoved.ok());
        CHECK(differenceRms (renderStrikeBase, renderRemoved) < 0.0001);

        // With the Absolute flag, the host converts the stored Relative SLIDE0 points on load. The app readback
        // fields expect the converted values, so the reload passes.
        auto absolute = setParam (base, "Slide Absolute To Relative Mode Enabled", "0.0");
        const auto slideMove =
            solstice::preset::planExpressionPointMove (*absolute, "SLIDE0", 1, "-0.5", "0.2");
        auto slid = withUuid (applyChecked (absolute, slideMove), "66666666666666666666666666666604");
        const auto loadedSlide = solstice::host::reloadBlocking (
            *loaded.session, *slid, 0,
            solstice::app::presetReadbackFields (*slid, slideMove));
        REQUIRE_MESSAGE(loadedSlide.ok(), loadedSlide.error);
        const auto readSlide =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedSlide.state);
        REQUIRE(readSlide.error.empty());
        CHECK(readSlide.values.at ("SLIDE0.node.count") == "3");
        CHECK(std::stod (readSlide.values.at ("SLIDE0.node.0.x")) == doctest::Approx (0.0));
        CHECK(std::stod (readSlide.values.at ("SLIDE0.node.1.x")) == doctest::Approx (0.25));
        CHECK(std::stod (readSlide.values.at ("SLIDE0.node.1.y")) == doctest::Approx (0.6));
        CHECK(std::stod (readSlide.values.at ("SLIDE0.node.2.y")) == doctest::Approx (1.0));
    }
}

TEST_CASE("real host proves Keytracking curve 2 mode state round trips")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto base = initMpeDocument();
    REQUIRE(base->keytrackingCurves().size() == 4);
    const auto baselineFields = keytrackingFields (*base);
    REQUIRE(baselineFields.at ("KEYTRACKING1.mode") == "0");
    REQUIRE(baselineFields.at ("KEYTRACKING2.mode") == "2");
    REQUIRE(baselineFields.at ("KEYTRACKING3.mode") == "2");
    REQUIRE(baselineFields.at ("KEYTRACKING4.mode") == "2");
    for (const auto* mode : {"0", "1", "2", "3"})
    {
        CAPTURE(mode);
        auto fields = baselineFields;
        fields["KEYTRACKING2.mode"] = mode;
        const auto uuid = "716" + std::string (28, '0') + mode;
        const auto identified = withUuid (base, uuid);
        const auto preset = withKeytracking2Mode (identified, mode);
        CHECK(keytrackingFields (*preset) == fields);
        CHECK(preset->uuid().value == uuid);

        solstice::host::PluginStateBlob dumped;
        {
            const auto writer = solstice::host::HostSession::load (pluginPath);
            REQUIRE_MESSAGE(writer.ok(), writer.error);
            const auto loaded = solstice::host::reloadBlocking (
                *writer.session, *preset, solstice::host::presetReloadFirstLoadSettlePolls);
            REQUIRE_MESSAGE(loaded.ok(), loaded.error);
            dumped = writer.session->getState();
            REQUIRE_MESSAGE(dumped.ok(), dumped.error);
            const auto read = solstice::host::PresetStateAdapter::readLoadedPreset (dumped);
            REQUIRE(read.error.empty());
            CHECK(read.uuid == uuid);
            checkKeytrackingFields (read, fields);
        }

        const auto reader = solstice::host::HostSession::load (pluginPath);
        REQUIRE_MESSAGE(reader.ok(), reader.error);
        const auto restored = restoreKeytrackingState (*reader.session, dumped, uuid);
        REQUIRE(restored.error.empty());
        CHECK(restored.uuid == uuid);
        checkKeytrackingFields (restored, fields);
        std::cout << "keytracking-mode\t" << mode << '\t' << uuid
                  << "\tstate-bytes\t" << dumped.bytes.size() << '\n';
    }
}

TEST_CASE("real host reads back filter topology and all Ring Mod sends")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto uuidFor = [] (int value)
    {
        const auto text = std::to_string (value);
        return std::string (32 - text.size(), '0') + text;
    };
    const std::array<std::string, 5> sends {
        "Ring Mod to Filter 1 Mixer Gain",
        "Ring Mod to Filter 2 Mixer Gain",
        "Ring Mod to FX 1 Mixer Gain",
        "Ring Mod to FX 2 Mixer Gain",
        "Ring Mod to Dry Mixer Gain",
    };
    auto base = initMpeDocument();
    base = setParam (base, "Filter 1 Enabled", "1.0");
    base = setParam (base, "Filter 2 Enabled", "1.0");
    base = setParam (base, "Filter 1 Cutoff", "0.3");
    base = setParam (base, "Filter 2 Type", "4.0");
    base = setParam (base, "Filter 2 Cutoff", "0.7");
    base = setParam (base, "Ring Mod Enabled", "1.0");
    base = setParam (base, "Source 1 Ring Mod Source", "1.0");
    base = setParam (base, "Source 1 Ring Mod Amount", "1.0");
    base = setParam (base, "Source 2 Enabled", "1.0");
    base = setParam (base, "Source 2 to Filter 1 Mixer Gain", "0.0");
    base = setParam (base, "Source 2 to Filter 2 Mixer Gain", "0.0");
    base = applyChecked (
        base,
        solstice::preset::planEffectType (
            *base, 1, solstice::preset::EffectType::UtilityGain));
    base = setParam (base, "Effect 1 Utility Gain", "0.5");
    base = applyChecked (
        base,
        solstice::preset::planEffectType (
            *base, 2, solstice::preset::EffectType::UtilityGain));
    base = setParam (base, "Effect 2 Utility Gain", "0.5");
    for (const auto& id : sends)
        base = setParam (base, id, "0.0");
    base = setParam (base, "Filter Routing Type", "1.0");
    base = withUuid (base, uuidFor (1));
    CHECK(std::stod (parameterValue (*base, "Filter 1 Enabled"))
          == doctest::Approx (1.0));
    CHECK(std::stod (parameterValue (*base, "Filter 2 Enabled"))
          == doctest::Approx (1.0));

    const auto loadedBase = solstice::host::reloadBlocking (
        *loaded.session,
        *base,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedBase.ok(), loadedBase.error);
    const auto readBase =
        solstice::host::PresetStateAdapter::readLoadedPreset (loadedBase.state);
    REQUIRE(readBase.error.empty());
    const auto value = [] (const solstice::host::LoadedPreset& state,
                           const std::string& id)
    {
        return std::stod (state.values.at ("PARAM." + id + ".value"));
    };
    CHECK(value (readBase, "Filter 1 Enabled") == doctest::Approx (1.0));
    CHECK(value (readBase, "Filter 2 Enabled") == doctest::Approx (1.0));
    const auto renderBase = loaded.session->renderFixedMidi();
    REQUIRE(renderBase.ok());

    auto combined = base;
    constexpr std::array<double, 5> combinedValues { 0.2, 0.35, 0.5, 0.65, 0.8 };
    for (std::size_t index = 0; index < sends.size(); ++index)
        combined = setParam (combined, sends[index], std::to_string (combinedValues[index]));
    combined = withUuid (combined, uuidFor (2));
    const auto loadedCombined = solstice::host::reloadBlocking (*loaded.session, *combined, 0);
    REQUIRE_MESSAGE(loadedCombined.ok(), loadedCombined.error);
    const auto readCombined =
        solstice::host::PresetStateAdapter::readLoadedPreset (loadedCombined.state);
    REQUIRE(readCombined.error.empty());
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        CAPTURE(sends[index]);
        CHECK(value (readCombined, sends[index]) == doctest::Approx (combinedValues[index]));
        CHECK(std::stod (parameterValue (*combined, sends[index]))
              == doctest::Approx (combinedValues[index]));
    }
    CHECK(value (readCombined, "Filter 1 Enabled") == doctest::Approx (1.0));
    CHECK(value (readCombined, "Filter 2 Enabled") == doctest::Approx (1.0));
    const auto renderCombined = loaded.session->renderFixedMidi();
    REQUIRE(renderCombined.ok());
    CHECK(differenceRms (renderBase, renderCombined) > 0.001);

    for (int topology = 0; topology < 4; ++topology)
    {
        CAPTURE(topology);
        auto preset = setParam (base, "Filter Routing Type", std::to_string (topology));
        preset = withUuid (preset, uuidFor (3 + topology));
        const auto reloaded = solstice::host::reloadBlocking (*loaded.session, *preset, 0);
        REQUIRE_MESSAGE(reloaded.ok(), reloaded.error);
        const auto read = solstice::host::PresetStateAdapter::readLoadedPreset (reloaded.state);
        REQUIRE(read.error.empty());
        CHECK(std::stod (parameterValue (*preset, "Filter Routing Type"))
              == doctest::Approx (topology));
        CHECK(value (read, "Filter Routing Type") == doctest::Approx (topology));
        CHECK(value (read, "Filter 1 Enabled") == doctest::Approx (1.0));
        CHECK(value (read, "Filter 2 Enabled") == doctest::Approx (1.0));
        for (std::size_t index = 0; index < sends.size(); ++index)
            CHECK(value (read, sends[index]) == doctest::Approx (0.0));

        const auto render = loaded.session->renderFixedMidi();
        REQUIRE(render.ok());
        if (topology == 0 || topology == 3)
            CHECK(differenceRms (renderBase, render) > 0.0001);
    }

    for (std::size_t changed = 0; changed < sends.size(); ++changed)
    {
        CAPTURE(sends[changed]);
        auto preset = setParam (base, sends[changed], "0.5");
        preset = withUuid (preset, uuidFor (7 + static_cast<int> (changed)));
        const auto reloaded = solstice::host::reloadBlocking (*loaded.session, *preset, 0);
        REQUIRE_MESSAGE(reloaded.ok(), reloaded.error);
        const auto read = solstice::host::PresetStateAdapter::readLoadedPreset (reloaded.state);
        REQUIRE(read.error.empty());
        CHECK(value (read, "Filter 1 Enabled") == doctest::Approx (1.0));
        CHECK(value (read, "Filter 2 Enabled") == doctest::Approx (1.0));
        CHECK(value (read, "Filter Routing Type") == doctest::Approx (1.0));
        for (std::size_t index = 0; index < sends.size(); ++index)
            CHECK(value (read, sends[index]) == doctest::Approx (index == changed ? 0.5 : 0.0));
        const auto render = loaded.session->renderFixedMidi();
        REQUIRE(render.ok());
        CHECK(differenceRms (renderBase, render) > 0.001);
    }
}

TEST_CASE("real host plays MPE Expression curve edits")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    using Kind = solstice::host::HostMidiCommand::Kind;

    struct Case
    {
        std::string curve;
        std::string source;
        Kind gesture;
        int value;
        std::string y;
        double readX;
        double readY;
    };
    // Each gesture reads the inner part of its curve, where the new point moves the curve far from the line.
    // Equator2 holds Glide at its end for a large bend, so the Glide gesture is a 6 semitone bend.
    // With the Absolute flag, the host converts the stored Relative Slide points (v + 1) / 2 on load, so the
    // stored point (0.5, 0.95) reads back at (0.75, 0.975), and the Slide gesture is CC74 95 near x = 0.75.
    std::vector<Case> cases;
    for (int instance = 0; instance < 4; ++instance)
    {
        const auto index = std::to_string (instance);
        const auto source = [&instance] (const char* gesture)
        { return std::string (gesture) + " " + std::to_string (instance + 1) + ":0"; };
        cases.push_back ({"STRIKE" + index, source ("Strike"), Kind::NoteStart, 64, "0.95", 0.5, 0.95});
        cases.push_back ({"GLIDE" + index, source ("Glide"), Kind::PitchBend, 9216, "-0.8", 0.5, -0.8});
        cases.push_back ({"SLIDE" + index, source ("Slide"), Kind::Slide, 95, "0.95", 0.75, 0.975});
        cases.push_back ({"PRESS" + index, source ("Press"), Kind::Pressure, 64, "0.95", 0.5, 0.95});
        cases.push_back ({"LIFT" + index, source ("Lift"), Kind::NoteEnd, 64, "0.95", 0.5, 0.95});
    }

    auto base = setParam (initMpeDocument(), "Filter 1 Enabled", "1.0");
    base = setParam (base, "Filter 1 Cutoff", "0.0");
    // A long release lets the Lift route change the filter after the note-off.
    base = setParam (base, "Amp Envelope Release", "0.5");
    // The test uses the Absolute Slide mode, so the CC74 value sets the Slide curve input.
    base = setParam (base, "Slide Absolute To Relative Mode Enabled", "0.0");
    int uuidSuffix = 1;
    for (const auto& item : cases)
    {
        const std::string curveName = item.curve;
        CAPTURE(curveName);
        const auto events = gestureEvents (item.gesture, item.value);
        auto routed = applyChecked (
            base, solstice::preset::planModMatrixAdd (*base, item.source, "Filter 1:0"));
        const auto& connections = routed->connections();
        const auto route = std::find_if (connections.begin(), connections.end(), [&item] (const auto& connection) {
            return connection.source == item.source && connection.destination == "Filter 1:0";
        });
        REQUIRE(route != connections.end());
        const auto routeIndex = static_cast<std::size_t> (std::distance (connections.begin(), route));
        routed = applyChecked (routed, solstice::preset::planModMatrixWeight (*routed, routeIndex, "1.0"));
        char uuid[33];
        std::snprintf (uuid, sizeof (uuid), "777777777777777777777777777777%02d", uuidSuffix++);
        routed = withUuid (routed, uuid);

        const auto loadedRouted = solstice::host::reloadBlocking (*loaded.session, *routed, 0);
        REQUIRE_MESSAGE(loadedRouted.ok(), loadedRouted.error);
        const auto readRouted =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedRouted.state);
        REQUIRE(readRouted.error.empty());
        CHECK(findConnection (readRouted, item.source, "Filter 1:0").has_value());
        const auto countKey = item.curve + ".node.count";
        const auto routedCount = std::stoul (readRouted.values.at (countKey));
        const auto renderRouted = loaded.session->renderMidi (events);
        REQUIRE(renderRouted.ok());

        const auto add = solstice::preset::planExpressionPointAdd (*routed, item.curve, "0.5", item.y);
        std::snprintf (uuid, sizeof (uuid), "777777777777777777777777777777%02d", uuidSuffix++);
        const auto edited = withUuid (applyChecked (routed, add), uuid);
        const auto loadedEdited = solstice::host::reloadBlocking (
            *loaded.session, *edited, 0, solstice::app::presetReadbackFields (*edited, add));
        REQUIRE_MESSAGE(loadedEdited.ok(), loadedEdited.error);
        const auto readEdited =
            solstice::host::PresetStateAdapter::readLoadedPreset (loadedEdited.state);
        REQUIRE(readEdited.error.empty());
        CHECK(std::stod (readEdited.values.at ("PARAM.Slide Absolute To Relative Mode Enabled.value")) == 0.0);
        // An empty curve gets its two end points with the new point.
        const auto editedCount = std::stoul (readEdited.values.at (countKey));
        CHECK(editedCount == (routedCount == 0 ? 3U : routedCount + 1));
        bool found = false;
        for (std::size_t index = 0; index < editedCount; ++index)
        {
            const auto prefix = item.curve + ".node." + std::to_string (index);
            if (std::stod (readEdited.values.at (prefix + ".x")) == doctest::Approx (item.readX))
            {
                found = true;
                CHECK(std::stod (readEdited.values.at (prefix + ".y"))
                      == doctest::Approx (item.readY).epsilon (1e-6));
            }
        }
        CHECK(found);
        const auto renderEdited = loaded.session->renderMidi (events);
        REQUIRE(renderEdited.ok());
        const auto delta = differenceRms (renderRouted, renderEdited);
        std::cout << item.curve << " via " << item.source << " difference RMS=" << std::setprecision (9)
                  << delta << '\n';
        CHECK(delta > 0.001);
    }
}

TEST_CASE("real host plays Expression and route curve bends")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    // Press at half way reads the middle of each curve. A bend of 0.9 moves it far below the line.
    const auto events = gestureEvents (solstice::host::HostMidiCommand::Kind::Pressure, 64);
    auto base = setParam (initMpeDocument(), "Filter 1 Enabled", "1.0");
    base = setParam (base, "Filter 1 Cutoff", "0.0");
    auto routed = applyChecked (base, solstice::preset::planModMatrixAdd (*base, "Press 1:0", "Filter 1:0"));
    const auto& connections = routed->connections();
    const auto found = std::find_if (connections.begin(), connections.end(), [] (const auto& connection) {
        return connection.source == "Press 1:0" && connection.destination == "Filter 1:0";
    });
    REQUIRE(found != connections.end());
    const auto route = static_cast<std::size_t> (std::distance (connections.begin(), found));
    routed = applyChecked (routed, solstice::preset::planModMatrixWeight (*routed, route, "1.0"));
    routed = withUuid (routed, "88888888888888888888888888888801");

    const auto loadedRouted = solstice::host::reloadBlocking (*loaded.session, *routed, 0);
    REQUIRE_MESSAGE(loadedRouted.ok(), loadedRouted.error);
    const auto readRouted = solstice::host::PresetStateAdapter::readLoadedPreset (loadedRouted.state);
    REQUIRE(readRouted.error.empty());
    const auto readIndex = findConnection (readRouted, "Press 1:0", "Filter 1:0");
    REQUIRE(readIndex.has_value());
    const auto renderRouted = loaded.session->renderMidi (events);
    REQUIRE(renderRouted.ok());

    struct Case
    {
        const char* name;
        solstice::preset::PlanResult plan;
        std::string coefKey;
        const char* uuid;
    };
    const std::vector<Case> cases {
        {"PRESS0 bend", solstice::preset::planExpressionPointCoef (*routed, "PRESS0", 0, "0.9"),
         "PRESS0.node.0.coef", "88888888888888888888888888888802"},
        {"route bend", solstice::preset::planModMatrixNodeCoef (*routed, route, 0, "0.9"),
         "MODMATRIX.connection." + std::to_string (*readIndex) + ".node.0.coef",
         "88888888888888888888888888888803"},
    };
    for (const auto& item : cases)
    {
        const std::string name = item.name;
        CAPTURE(name);
        const auto bent = withUuid (applyChecked (routed, item.plan), item.uuid);
        const auto loadedBent = solstice::host::reloadBlocking (
            *loaded.session, *bent, 0, solstice::app::presetReadbackFields (*bent, item.plan));
        REQUIRE_MESSAGE(loadedBent.ok(), loadedBent.error);
        const auto readBent = solstice::host::PresetStateAdapter::readLoadedPreset (loadedBent.state);
        REQUIRE(readBent.error.empty());
        REQUIRE(readBent.values.count (item.coefKey) == 1);
        CHECK(std::stod (readBent.values.at (item.coefKey)) == doctest::Approx (0.9));
        const auto renderBent = loaded.session->renderMidi (events);
        REQUIRE(renderBent.ok());
        const auto delta = differenceRms (renderRouted, renderBent);
        std::cout << item.name << " difference RMS=" << std::setprecision (9) << delta << '\n';
        CHECK(delta > 0.001);
    }
}

namespace
{
std::string extractModule0Instrument(const std::string& bytes)
{
    const auto modStart = bytes.find("<MODULE0>");
    const auto modEnd = bytes.find("</MODULE0>", modStart);
    if (modStart == std::string::npos || modEnd == std::string::npos)
        return {};
    const auto instStart = bytes.find("<INSTRUMENT ", modStart);
    const auto instEnd = bytes.find("/>", instStart);
    if (instStart == std::string::npos || instEnd == std::string::npos || instEnd > modEnd)
        return {};
    return bytes.substr(instStart, instEnd - instStart + 2);
}

bool replaceModuleInstrument(std::string& bytes, const int moduleIndex, const std::string& instrumentTag)
{
    const auto openTag = "<MODULE" + std::to_string(moduleIndex) + ">";
    const auto closeTag = "</MODULE" + std::to_string(moduleIndex) + ">";
    const auto modStart = bytes.find(openTag);
    const auto modEnd = bytes.find(closeTag, modStart);
    if (modStart == std::string::npos || modEnd == std::string::npos)
        return false;
    const auto instStart = bytes.find("<INSTRUMENT ", modStart);
    const auto instEnd = bytes.find("/>", instStart);
    if (instStart == std::string::npos || instEnd == std::string::npos || instEnd > modEnd)
        return false;
    bytes.replace(instStart, instEnd - instStart + 2, instrumentTag);
    return true;
}

std::shared_ptr<const solstice::preset::PresetDocument> injectLocalRoliInstruments(
    const solstice::preset::PresetDocument& baseline)
{
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (! documents.status.ok)
        std::exit(77);
    const auto equatorRoot = documents.path / "ROLI" / "Equator2";
    if (! std::filesystem::is_directory(equatorRoot))
    {
        MESSAGE("ROLI Equator2 assets are missing under Public Documents. Skipping with code 77.");
        std::exit(77);
    }

    const auto findInstrumentByName = [&equatorRoot] (const std::string& targetName) -> std::string
    {
        const auto presetsRoot = equatorRoot / "Factory Library" / "Presets";
        if (! std::filesystem::is_directory(presetsRoot))
            return {};
        const auto needle = "name=\"" + targetName + "\"";
        for (const auto& entry : std::filesystem::recursive_directory_iterator(presetsRoot))
        {
            if (! entry.is_regular_file() || entry.path().extension() != ".equatorpreset")
                continue;
            const auto bytes = readFile(entry.path());
            const auto at = bytes.find(needle);
            if (at == std::string::npos)
                continue;
            const auto start = bytes.rfind("<INSTRUMENT ", at);
            const auto end = bytes.find("/>", at);
            if (start != std::string::npos && end != std::string::npos && end - start < 256)
                return bytes.substr(start, end - start + 2);
        }
        return {};
    };

    const auto smallestInstrumentName = [&equatorRoot] (const char* sub) -> std::string
    {
        const auto root = equatorRoot / "Factory Library" / "Samples" / sub;
        if (! std::filesystem::is_directory(root))
            return {};
        std::uintmax_t bestSize = (std::numeric_limits<std::uintmax_t>::max)();
        std::string bestName;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
        {
            if (! entry.is_regular_file() || entry.path().extension() != ".roliinstrument")
                continue;
            std::uintmax_t folderSize = 0;
            for (const auto& f : std::filesystem::directory_iterator(entry.path().parent_path()))
                if (f.is_regular_file())
                    folderSize += f.file_size();
            if (folderSize < bestSize)
            {
                bestSize = folderSize;
                bestName = entry.path().stem().string();
            }
        }
        return bestName;
    };

    std::string samplerInstrument = findInstrumentByName("Concert Flute - Attack");
    if (samplerInstrument.empty())
        if (const auto name = smallestInstrumentName("sampler"); ! name.empty())
            samplerInstrument = findInstrumentByName(name);
    if (samplerInstrument.empty())
        if (const auto name = smallestInstrumentName("sampler"); ! name.empty())
            samplerInstrument = findInstrumentByName(name);
    std::string granularInstrument;
    if (const auto name = smallestInstrumentName("granular"); ! name.empty())
        granularInstrument = findInstrumentByName(name);

    const auto templates = equatorRoot / "Factory Library" / "Preset Templates" / "MPE";
    if (samplerInstrument.empty())
        if (const auto p = templates / "Acoustic Guitar.equatorpreset"; std::filesystem::is_regular_file(p))
            samplerInstrument = extractModule0Instrument(readFile(p));
    if (granularInstrument.empty())
        if (const auto p = templates / "Granular Basic Scan.equatorpreset"; std::filesystem::is_regular_file(p))
            granularInstrument = extractModule0Instrument(readFile(p));

    if (samplerInstrument.empty() || granularInstrument.empty())
    {
        const auto presetsRoot = equatorRoot / "Factory Library" / "Presets";
        if (std::filesystem::is_directory(presetsRoot))
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(presetsRoot))
            {
                if (! entry.is_regular_file() || entry.path().extension() != ".equatorpreset")
                    continue;
                const auto bytes = readFile(entry.path());
                const auto parsed = solstice::preset::parse(bytes);
                if (! parsed.valid())
                    continue;
                const auto type = parameterValue(*parsed.document, "Source 1 Type");
                if (samplerInstrument.empty() && type == "1.0")
                    samplerInstrument = extractModule0Instrument(bytes);
                if (granularInstrument.empty() && type == "3.0")
                    granularInstrument = extractModule0Instrument(bytes);
                if (! samplerInstrument.empty() && ! granularInstrument.empty())
                    break;
            }
        }
    }

    if (samplerInstrument.empty() || granularInstrument.empty())
    {
        MESSAGE("No local ROLI Sampler/Granular instrument found under Public Documents. Skipping with code 77.");
        std::exit(77);
    }

    auto bytes = *baseline.bytes();
    REQUIRE(replaceModuleInstrument(bytes, 2, granularInstrument));
    REQUIRE(replaceModuleInstrument(bytes, 3, samplerInstrument));
    REQUIRE(replaceModuleInstrument(bytes, 4, samplerInstrument));
    const auto reparsed = solstice::preset::parse(bytes);
    REQUIRE(reparsed.valid());
    return reparsed.document;
}
} // namespace

TEST_CASE("real host proves all editable fields")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto root = std::filesystem::path(SOLSTICE_SOURCE_DIR);
    const auto facts = solstice::host::readFieldProofFacts(
        root / "preset-schema/2.0.11.field-values.json");
    REQUIRE_MESSAGE(facts.ok(), facts.error);
    const auto contexts = solstice::host::readFieldProofContexts(
        root / "preset-schema/2.0.11.field-contexts.json");
    REQUIRE_MESSAGE(contexts.ok(), contexts.error);

    const auto basePreset = solstice::preset::parse(readFile(
        root / "test-data/equator2-2.0.11/init-mpe.equatorpreset"));
    REQUIRE(basePreset.valid());
    const auto injected = injectLocalRoliInstruments(*basePreset.document);

    const auto loaded = solstice::host::HostSession::load(pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto results = solstice::host::proveFieldFacts(
        *loaded.session,
        *injected,
        facts.facts,
        contexts.contexts,
        [](const std::string& line) { std::cout << line << '\n' << std::flush; });
    REQUIRE(results.size() == facts.facts.size());

    std::size_t passedAll = 0;
    std::size_t readbackPassed = 0;
    std::size_t clampPassed = 0;
    std::size_t renderPassed = 0;
    std::size_t renderExcluded = 0;
    std::size_t accepted = 0;
    for (const auto& result : results)
    {
        if (result.readbackPass) ++readbackPassed;
        if (result.clampPass) ++clampPassed;
        if (result.renderPass) ++renderPassed;
        if (result.renderExcluded) ++renderExcluded;
        if (result.readbackPass && result.clampPass
            && (result.renderPass || result.renderExcluded))
            ++accepted;
        if (result.pass) ++passedAll;
        if (! result.pass)
        {
            std::cout << "FAIL " << result.field
                      << " readback=" << result.readbackPass
                      << " clamp=" << result.clampPass
                      << " render=" << result.renderPass
                      << " diff=" << result.renderDifferenceRms
                      << " noise=" << result.renderNoiseRms << '\n';
            for (const auto& f : result.failures)
                std::cout << "  -> " << f << '\n';
        }
        CAPTURE(result.field);
        CHECK(result.readbackPass);
        CHECK(result.clampPass);
        const bool renderAccepted = result.renderPass || result.renderExcluded;
        CHECK(renderAccepted);
    }
    std::cout << "Exhaustive sweep summary: total=" << results.size()
              << " readback=" << readbackPassed
              << " clamp=" << clampPassed
              << " render=" << renderPassed
              << " excluded=" << renderExcluded
              << " accepted=" << accepted
              << " allPass=" << passedAll << '\n';
}

class RealHostEditorEngine final : public solstice::editor::EditorEngine
{
public:
    RealHostEditorEngine(
        solstice::host::HostSession& session,
        bool& firstReload,
        std::vector<solstice::host::PresetReadbackField>& fields,
        solstice::host::ReloadResult& reload)
        : session_(session),
          firstReload_(firstReload),
          fields_(fields),
          reload_(reload)
    {
    }

    solstice::editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(
        std::function<void(
            const solstice::editor::EngineStatus&)>) override {}
    solstice::editor::CommitResult applyPreset(
        solstice::editor::DocumentCommit commit,
        std::vector<std::string> changedFields,
        bool) override
    {
        fields_.clear();
        for (const auto& field : changedFields)
        {
            constexpr std::string_view prefix { "PARAM." };
            constexpr std::string_view suffix { ".value" };
            const auto view = std::string_view(field);
            if (view.size() < prefix.size() + suffix.size()
                || view.substr(0, prefix.size()) != prefix
                || view.substr(view.size() - suffix.size()) != suffix)
                continue;
            const auto id = std::string(view.substr(
                prefix.size(),
                view.size() - prefix.size() - suffix.size()));
            const auto found = std::find_if(
                commit.document->parameters().begin(),
                commit.document->parameters().end(),
                [&id](const solstice::preset::ParameterRecord& value)
                { return value.id == id; });
            const auto* spec = solstice::ui::findControl(id);
            if (found == commit.document->parameters().end()
                || spec == nullptr)
                return { false, "The changed field is unavailable." };
            fields_.push_back({
                field, found->value.value, spec->studioPlayerReadScale });
        }
        reload_ = solstice::host::reloadBlocking(
            session_,
            *commit.document,
            firstReload_
                ? solstice::host::presetReloadFirstLoadSettlePolls
                : 0,
            fields_);
        firstReload_ = false;
        return { reload_.ok(), reload_.error };
    }
    void retry() override {}
    solstice::ui::LiveMacros liveMacros() const override { return {}; }
    solstice::editor::CommitResult setPerformance(
        solstice::editor::PerformanceControl,
        double,
        solstice::editor::GestureEdge) override { return {}; }
    solstice::editor::CommitResult pianoGesture(
        const solstice::ui::PianoGestureAction&) override { return {}; }
    void resetNotes() override {}
    solstice::editor::EngineFeedback feedback() const override { return {}; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    solstice::editor::MpeLayout mpe() const override { return {}; }
    solstice::editor::CommitResult setMpe(
        const solstice::editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override { return 0; }

private:
    solstice::host::HostSession& session_;
    bool& firstReload_;
    std::vector<solstice::host::PresetReadbackField>& fields_;
    solstice::host::ReloadResult& reload_;
};

TEST_CASE("real host wires representative UI controls through PresetWiring")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load(pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    solstice::app::PresetSession session;
    auto editor = solstice::app::makeEditorViewState();
    bool firstReload = true;
    std::vector<solstice::host::PresetReadbackField> lastReadback;
    solstice::host::ReloadResult lastReload;
    RealHostEditorEngine engine(
        *loaded.session, firstReload, lastReadback, lastReload);
    solstice::app::PresetWiring wiring(
        session,
        editor,
        engine);

    struct ControlCase
    {
        const char* area;
        const char* id;
        double value;
    };
    constexpr std::array<ControlCase, 5> cases {{
        {"Synth", "Source 1 Level", 0.42},
        {"Routing", "Source 1 to Filter 1 Mixer Gain", 0.55},
        {"Effects", "Effect 1 Enabled", 1.0},
        {"Global", "Octave Shift", 1.0},
        {"Lower Workspace", "Amp Envelope Attack", 0.25},
    }};

    for (const auto& item : cases)
    {
        CAPTURE(item.area);
        CAPTURE(item.id);
        const auto* spec = solstice::ui::findControl(item.id);
        REQUIRE(spec != nullptr);
        const auto result = wiring.control({
            item.id,
            solstice::ui::ControlGesture::Commit,
            item.value
        });
        REQUIRE_MESSAGE(result.ok(), result.error);
        REQUIRE(result.changed);
        REQUIRE_MESSAGE(lastReload.ok(), lastReload.error);
        const auto read = solstice::host::PresetStateAdapter::readLoadedPreset(lastReload.state);
        REQUIRE(read.error.empty());
        const auto key = std::string("PARAM.") + item.id + ".value";
        REQUIRE(read.values.count(key) == 1);
        const auto actual = std::stod(read.values.at(key));
        CHECK(actual == doctest::Approx(item.value * spec->studioPlayerReadScale).epsilon(1e-5));
    }
}

TEST_CASE("real host matches the Equator 1 oscillator waveform codes")
{
    const auto path = factoryLibraryPath() / "Presets" / "equator1" / "BLOCKS"
        / "Aegean Sea Dulcimera.equatorpreset";
    if (! std::filesystem::is_regular_file (path) || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The Studio Player waveform inputs are missing. This test case is skipped.");
        return;
    }
    using Document = std::shared_ptr<const solstice::preset::PresetDocument>;
    const auto set = [] (Document document, const std::string& id, const std::string& value)
    {
        const auto exists = std::any_of (
            document->parameters().begin(), document->parameters().end(),
            [&id] (const auto& parameter) { return parameter.id == id; });
        const auto plan = exists
            ? solstice::preset::planParamValue (*document, id, value)
            : solstice::preset::planParamAdd (*document, id, value);
        REQUIRE_MESSAGE(plan.valid(), id);
        auto applied = solstice::preset::apply (*document, plan.plan);
        REQUIRE(applied.document);
        return Document (applied.document);
    };

    // Oscillator 1 plays alone to Dry at 220 Hz. Envelope 4 keeps its level connection
    // because Equator 1 gates the oscillator level with it.
    const auto sourceBytes = readFile (path);
    const auto parsed = solstice::preset::parse (sourceBytes);
    REQUIRE(parsed.document);
    auto base = Document (parsed.document);
    for (std::size_t route = 0; route < base->connections().size(); ++route)
    {
        const auto& connection = base->connections()[route];
        if (connection.weight.value != "0"
            && ! (connection.source == "Envelope 4:0"
                  && connection.destination == "Oscillator Level:0"))
        {
            const auto plan = solstice::preset::planModMatrixWeight (*base, route, "0");
            REQUIRE(plan.valid());
            base = Document (solstice::preset::apply (*base, plan.plan).document);
        }
    }
    for (const auto& [id, value] : std::initializer_list<std::pair<const char*, const char*>> {
             {"OSC 2Enabled", "0"}, {"OSC 3Enabled", "0"}, {"Sampler 1Enabled", "0"},
             {"Sampler 2Enabled", "0"}, {"NoiseEnabled", "0"}, {"RingModEnabled", "0"},
             {"FMEnabled", "0"}, {"FM Depth A", "0"}, {"FM Depth B", "0"},
             {"OSC 1Enabled", "1"}, {"OSC 1Level", "1"}, {"OSC 1Pan", "0"},
             {"OSC 1Filter 1", "0"}, {"OSC 1Filter 2", "0"}, {"OSC 1FX", "0"},
             {"OSC 1Reverb", "0"}, {"OSC 1Dry", "1"}, {"OSC 1Coarse", "0"}, {"OSC 1Fine", "0"},
             {"OSC 1PulseWidth", "0.25"}, {"Output gain to Dry", "1"}, {"Octave Shift", "0"},
             {"Transpose", "0"}, {"Fine Tune", "0"}, {"DelayEnabled", "0"},
             {"ChorusEnabled", "0"}, {"ReverbEnabled", "0"}, {"EQEnabled", "0"},
             {"BitcrusherEnabled", "0"}, {"DistortionEnabled", "0"},
             {"Amp EnvelopeRepeatType", "0"}, {"Amp EnvelopeAttack", "0"},
             {"Amp EnvelopeSustain", "1"}, {"Amp EnvelopeLevel", "1"},
             {"Envelope 4RepeatType", "0"}, {"Envelope 4Attack", "0"},
             {"Envelope 4Sustain", "1"}, {"Envelope 4Level", "1"}})
        base = set (base, id, value);

    constexpr int note = 57;
    constexpr std::size_t release = 48000;
    constexpr std::size_t frames = 60000;
    constexpr std::size_t harmonics = 64;
    using Spectrum = std::array<std::complex<double>, harmonics>;
    // 24,000 frames hold exactly 110 cycles of 220 Hz, so each harmonic is one exact bin.
    const auto spectrum = [] (const std::vector<float>& interleaved)
    {
        Spectrum result {};
        constexpr std::size_t start = 12000;
        constexpr std::size_t count = 24000;
        constexpr double tau = 6.2831853071795864769;
        for (std::size_t h = 0; h < harmonics; ++h)
            for (std::size_t i = 0; i < count; ++i)
                result[h] += static_cast<double> (interleaved[2 * (start + i)])
                    * std::polar (1.0, -tau * static_cast<double> ((h + 1) * 220 * i) / 48000.0);
        return result;
    };
    const auto norm = [] (const Spectrum& value)
    {
        double sum = 0.0;
        for (const auto& bin : value)
            sum += std::norm (bin);
        return std::sqrt (sum);
    };
    // The best time shift aligns the two cycles. A different shape cannot reach 1.
    const auto similarity = [&norm] (const Spectrum& first, const Spectrum& second)
    {
        constexpr double tau = 6.2831853071795864769;
        double best = -1.0;
        for (int step = 0; step < 4096; ++step)
        {
            double sum = 0.0;
            for (std::size_t h = 0; h < harmonics; ++h)
                sum += std::real (std::conj (first[h]) * second[h]
                    * std::polar (1.0, tau * step * static_cast<double> (h + 1) / 4096.0));
            best = std::max (best, sum);
        }
        return best / (norm (first) * norm (second));
    };

    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const solstice::synth::LocalAssetResolver assets;
    bool first = true;
    const auto reference = [&] (const solstice::preset::PresetDocument& document, const std::string& code)
    {
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session, document,
            first ? solstice::host::presetReloadFirstLoadSettlePolls : 0,
            {{"PARAM.OSC 1Waveform.value", code, 1.0}});
        first = false;
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        const auto read = solstice::host::PresetStateAdapter::readLoadedPreset (reload.state);
        REQUIRE_MESSAGE(read.error.empty(), read.error);
        CHECK(read.engineNode == "Equator");
        const auto audio = loaded.session->renderMidi (
            {{0, juce::MidiMessage::noteOn (1, note, 100.0F)},
             {release, juce::MidiMessage::noteOff (1, note)}}, frames);
        REQUIRE_MESSAGE(audio.ok(), audio.error);
        return audio.interleavedSamples;
    };
    const auto native = [&] (const solstice::preset::PresetDocument& document)
    {
        std::vector<float> samples;
        const auto compiled = solstice::synth::compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        solstice::synth::PresetProcessor processor (*compiled.preset, 48000.0);
        solstice::synth::StereoBlock block;
        const solstice::synth::MidiEvent on {solstice::synth::MidiEvent::Type::NoteOn, 0, note, 100, 1};
        const solstice::synth::MidiEvent off {
            solstice::synth::MidiEvent::Type::NoteOff, release % block.frames, note, 0, 1};
        for (std::size_t start = 0; start < frames; start += block.frames)
        {
            const auto count = std::min (block.frames, frames - start);
            const auto* event = start == 0 ? &on
                : start <= release && release < start + count ? &off : nullptr;
            processor.processBlock (block, event, event ? 1U : 0U, count);
            for (std::size_t i = 0; i < count; ++i)
            {
                samples.push_back (block.left[i]);
                samples.push_back (block.right[i]);
            }
        }
        return samples;
    };

    // Each row is an oscillator code and the pulse width of the render.
    const std::vector<std::pair<std::string, std::string>> rows {
        {"1", "0.25"}, {"0", "0.25"}, {"0", "0.5"}, {"2", "0.25"}, {"3", "0.25"}, {"4", "0.25"},
        {"5", "0.25"}, {"7", "0.25"}, {"8", "0.25"}, {"9", "0.25"}, {"10", "0.25"},
        {"11", "0.25"}, {"12", "0.25"}, {"13", "0.25"}, {"14", "0.25"}, {"23", "0.25"},
        {"24", "0.25"}, {"25", "0.25"}, {"26", "0.25"}, {"27", "0.25"}, {"28", "0.25"},
        {"29", "0.25"}, {"30", "0.25"}, {"31", "0.25"}, {"32", "0.25"}, {"33", "0.25"},
        {"34", "0.25"}, {"35", "0.25"}, {"36", "0.25"}, {"37", "0.25"}, {"38", "0.25"},
        {"39", "0.25"}, {"6", "0.25"}, {"15", "0.25"}, {"16", "0.25"}, {"17", "0.25"},
        {"18", "0.25"}, {"19", "0.25"}, {"20", "0.25"}, {"21", "0.25"}, {"22", "0.25"},
        {"40", "0.25"}, {"41", "0.25"}, {"42", "0.25"}, {"43", "0.25"}, {"44", "0.25"},
        {"45", "0.25"}, {"46", "0.25"}, {"47", "0.25"}, {"48", "0.25"}};
    double sineGain = 0.0;
    for (const auto& [code, width] : rows)
    {
        CAPTURE(code);
        CAPTURE(width);
        const auto document = set (set (base, "OSC 1Waveform", code), "OSC 1PulseWidth", width);
        const auto referenceSpectrum = spectrum (reference (*document, code));
        const auto nativeSpectrum = spectrum (native (*document));
        const auto shape = similarity (referenceSpectrum, nativeSpectrum);
        const auto gain = norm (nativeSpectrum) / norm (referenceSpectrum);
        if (sineGain == 0.0)
            sineGain = gain;
        std::cout << "equator1-waveform\tcode=" << code << "\twidth=" << width
                  << "\tsimilarity=" << std::setprecision (7) << shape
                  << "\tlevel=" << gain / sineGain << '\n';
        CHECK(shape > (code == "0" ? 0.998 : 0.99999));
        CHECK(gain / sineGain == doctest::Approx (1.0).epsilon (0.01));
    }

    CHECK(readFile (path) == sourceBytes);
}

TEST_CASE("real host measures voices that have no Amp Envelope output route")
{
    // Equator 1 presets route the Amp Envelope to source levels, never to an output bus.
    // The default Noise preset of Solstice had no routes at all. This probe prints the level of
    // the reference and of Solstice, and checks that both still sound at the end or both stop.
    const auto presetsRoot = factoryLibraryPath() / "Presets" / "equator1";
    if (! std::filesystem::is_directory (presetsRoot) || ! std::filesystem::exists (pluginPath))
    {
        MESSAGE("The Studio Player release inputs are missing. This test case is skipped.");
        return;
    }
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const solstice::synth::LocalAssetResolver assets;
    constexpr std::size_t release = 48000;
    constexpr std::size_t frames = 4 * release;
    constexpr int note = 60;
    const auto windows = [] (const std::vector<float>& samples)
    {
        std::string text;
        constexpr std::size_t window = 12000;
        for (std::size_t start = 0; start + window <= samples.size() / 2; start += window)
        {
            double sum = 0.0;
            for (std::size_t i = start; i < start + window; ++i)
                sum += 0.5 * (samples[2 * i] * samples[2 * i] + samples[2 * i + 1] * samples[2 * i + 1]);
            std::ostringstream value;
            value << std::setprecision (3) << std::sqrt (sum / window);
            text += value.str() + " ";
        }
        return text;
    };
    const auto measure = [&] (const std::string& name,
                              const solstice::preset::PresetDocument& document, const int velocity)
    {
        CAPTURE(name);
        const auto reload = solstice::host::reloadBlocking (
            *loaded.session, document, solstice::host::presetReloadFirstLoadSettlePolls, {});
        REQUIRE_MESSAGE(reload.ok(), reload.error);
        const std::vector<solstice::host::MidiRenderEvent> events {
            {0, juce::MidiMessage::noteOn (1, note, juce::uint8 (velocity))},
            {release, juce::MidiMessage::noteOff (1, note)}};
        const auto audio = loaded.session->renderMidi (events, frames);
        REQUIRE_MESSAGE(audio.ok(), audio.error);

        const auto compiled = solstice::synth::compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        solstice::synth::PresetProcessor processor (*compiled.preset, 48000.0);
        solstice::synth::StereoBlock block;
        const solstice::synth::MidiEvent on {
            solstice::synth::MidiEvent::Type::NoteOn, 0, note, velocity, 1};
        const solstice::synth::MidiEvent off {
            solstice::synth::MidiEvent::Type::NoteOff, release % block.frames, note, 0, 1};
        std::vector<float> native;
        for (std::size_t start = 0; start < frames; start += block.frames)
        {
            const auto count = std::min (block.frames, frames - start);
            const auto* event = start == 0 ? &on
                : start <= release && release < start + count ? &off : nullptr;
            processor.processBlock (block, event, event ? 1U : 0U, count);
            for (std::size_t i = 0; i < count; ++i)
            {
                native.push_back (block.left[i]);
                native.push_back (block.right[i]);
            }
        }
        std::cout << "no-output-route\t" << name << "\tvelocity=" << velocity << "\treference\t"
                  << windows (audio.interleavedSamples) << '\n'
                  << "no-output-route\t" << name << "\tvelocity=" << velocity << "\tsolstice\t"
                  << windows (native) << '\n';
        // The last half second shows whether the voice still sounds long after its release.
        const auto tail = [] (const std::vector<float>& samples)
        {
            const auto first = samples.size() - release;
            return std::any_of (samples.begin() + static_cast<std::ptrdiff_t> (first), samples.end(),
                                [] (float value) { return std::abs (value) > 0.0001F; });
        };
        CHECK(tail (native) == tail (audio.interleavedSamples));
    };

    // Oscillator presets only: Studio Player renders of sample presets depend on load readiness.
    for (const auto* name : {"3 Octave Vintage Lead", "Classic Acid Bass"})
    {
        std::filesystem::path path;
        for (const auto& entry : std::filesystem::recursive_directory_iterator (presetsRoot))
            if (entry.path().filename() == std::string (name) + ".equatorpreset")
                path = entry.path();
        REQUIRE_FALSE(path.empty());
        const auto parsed = solstice::preset::parse (readFile (path));
        REQUIRE(parsed.document);
        measure (name, *parsed.document, 100);
    }

    // The Solstice default Noise preset: the Equator2 init values, one Noise source to Dry.
    for (const bool keepRoutes : {false, true})
    {
        auto source = solstice::preset::baseline();
        const auto set = [&] (const std::string& id, const std::string& value)
        {
            const auto entry = std::find_if (source.parameters.begin(), source.parameters.end(),
                [&] (const auto& parameter) { return parameter.id == id; });
            REQUIRE(entry != source.parameters.end());
            entry->defaultToken = value;
        };
        for (std::size_t slot = 1; slot <= 6; ++slot)
        {
            const auto prefix = "Source " + std::to_string (slot) + " ";
            set (prefix + "Enabled", slot == 1 ? "1" : "0");
            set (prefix + "Type", "2");
            set (prefix + "Level", "1");
            for (const auto* bus : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
                set (prefix + "to " + bus + " Mixer Gain",
                     slot == 1 && std::string_view (bus) == "Dry" ? "1" : "0");
        }
        set ("Filter Routing Type", "1");
        set ("Amp Envelope Release", "0.2");
        if (! keepRoutes)
            set ("Output to Dry Mixer Gain", "1");
        auto bytes = solstice::preset::emitCanonical (source, "00000000000000000000000000000042");
        if (! keepRoutes)
        {
            const auto start = bytes.find ("<MODMATRIX>") + std::string_view {"<MODMATRIX>"}.size();
            bytes.replace (start, bytes.find ("</MODMATRIX>", start) - start, "\r\n");
        }
        const auto parsed = solstice::preset::parse (bytes);
        REQUIRE(parsed.document);
        for (const int velocity : {100, 30})
            measure (keepRoutes ? "noise-init-routes" : "noise-no-routes", *parsed.document, velocity);
    }
}
