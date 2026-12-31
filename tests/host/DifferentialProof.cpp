#include <doctest/doctest.h>

#include "AssetDecoder.h"
#include "DifferentialArtifacts.h"
#include "DifferentialCampaign.h"
#include "DifferentialMetrics.h"
#include "EffectDifferentialCases.h"
#include "LiveAudioEngine.h"
#include "LocalAssetResolver.h"
#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "PresetReload.h"
#include "PresetStateAdapter.h"
#include "SolsticeCommit.h"
#include "SourceDifferentialCases.h"
#include "Win.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <ctime>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
namespace preset = solstice::preset;
namespace synth = solstice::synth;
using solstice::host::HostSession;
using solstice::host::PerformanceParameter;
using solstice::host::RenderResult;

constexpr auto referencePath = LR"(C:\Program Files\Common Files\VST3\Equator2.vst3)";
constexpr auto studioPlayerPath = LR"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";
constexpr auto uuid = "2c1d99b1f8d047889d08e2efb5d5f237";
constexpr auto pinkPresetHash = "68C0BE0BCA26BCE954B297420459A1000255E7773D44654219483DA96AB14163";
constexpr auto coreMarker = 0xFF470020U;
constexpr std::uint32_t renderRate = 48000;
constexpr std::size_t blockSize = 512;
using differential::preRollFrames;
constexpr std::size_t frames = 98304;
constexpr std::size_t latencyPadding = 4096;
constexpr std::size_t renderFrames = preRollFrames + frames + latencyPadding;
constexpr double beatsPerMinute = 120.0;
constexpr std::size_t deterministicRepeats = 2, stochasticRepeats = 3;
constexpr std::size_t flangerRepeats = 3;
constexpr std::size_t noiseGateRepeats = 3;
constexpr int referenceRenderTimeoutExitCode = 70;
constexpr auto referenceSampleReadinessTimeout = std::chrono::seconds (30);
constexpr differential::FrameRange soft {8192, 20480}, loud {57344, 69632};
static_assert (HostSession::sampleRate == renderRate && HostSession::blockSize == blockSize);
static_assert (sizeof (float) == 4);

std::filesystem::path referenceRunFile (std::string_view name)
{
    const auto* root = std::getenv ("SOLSTICE_DIFFERENTIAL_EXPORT_ROOT");
    const auto* runId = std::getenv ("SOLSTICE_DIFFERENTIAL_RUN_ID");
    if (root != nullptr && *root != '\0' && runId != nullptr && *runId != '\0')
        return std::filesystem::path (root) / runId / name;
    const auto* artifactRoot =
        std::getenv ("SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT");
    return artifactRoot != nullptr && *artifactRoot != '\0'
        ? std::filesystem::path (artifactRoot) / name : std::filesystem::path {};
}

void writeReferenceRunFile (
    const std::filesystem::path& path, const juce::var& evidence)
{
    if (path.empty())
        return;
    const auto temporary = std::filesystem::path (path).replace_extension (".tmp");
    std::ofstream output (temporary);
    if (! output)
        return;
    output << juce::JSON::toString (evidence, true) << '\n';
    output.flush();
    output.close();
    std::error_code error;
    std::filesystem::remove (path, error);
    std::filesystem::rename (temporary, path, error);
    if (error)
        std::filesystem::remove (temporary, error);
}

void updateReferenceStageWatchdog (
    std::string_view caseId, std::size_t run, std::string_view stage,
    std::string_view state)
{
    if (stage != "load" && stage != "state")
        return;
    const auto path = referenceRunFile ("reference-stage.json");
    if (state == "complete" || state == "blocked")
    {
        std::error_code error;
        std::filesystem::remove (path, error);
        return;
    }
    if (state != "start")
        return;
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("status", "running");
    evidence->setProperty (
        "stage", juce::String ("reference-") + juce::String (stage.data(),
            static_cast<int> (stage.size())));
    evidence->setProperty (
        "caseId", juce::String (caseId.data(), static_cast<int> (caseId.size())));
    evidence->setProperty ("run", static_cast<int> (run));
    writeReferenceRunFile (path, juce::var (evidence.release()));
}

void referenceStage (
    std::string_view caseId, std::size_t run, std::string_view stage,
    std::string_view state, std::string_view detail = {})
{
    std::cerr << "Reference stage: " << caseId << " repeat " << run
              << " " << stage << " " << state;
    if (! detail.empty())
        std::cerr << " " << detail;
    std::cerr << std::endl;
    updateReferenceStageWatchdog (caseId, run, stage, state);
}

class ReferenceTeardown
{
public:
    ReferenceTeardown (
        std::unique_ptr<HostSession>& session, std::string_view caseId,
        std::size_t run)
        : session (session), caseId (caseId), run (run) {}

    ~ReferenceTeardown()
    {
        referenceStage (caseId, run, "teardown", "start");
        session.reset();
        referenceStage (caseId, run, "teardown", "complete");
    }

private:
    std::unique_ptr<HostSession>& session;
    std::string caseId;
    std::size_t run;
};

std::chrono::milliseconds referenceRenderTimeout()
{
    constexpr auto defaultTimeout = std::chrono::seconds (120);
    const auto* text = std::getenv ("SOLSTICE_REFERENCE_RENDER_TIMEOUT_MS");
    if (text == nullptr || *text == '\0')
        return defaultTimeout;
    try
    {
        const auto milliseconds = std::stoll (text);
        return milliseconds > 0
            ? std::chrono::milliseconds (milliseconds) : defaultTimeout;
    }
    catch (...)
    {
        return defaultTimeout;
    }
}

// Do not run the message loop while the reference renders. A pending Equator2
// message-thread callback cuts the playing voices at the next block boundary.
template <class T>
std::optional<T> awaitReferenceFuture (
    std::future<T>& future, std::chrono::milliseconds timeout)
{
    if (future.wait_for (timeout) != std::future_status::ready)
        return std::nullopt;
    return future.get();
}

void writeReferenceTimeout (
    std::string_view caseId, std::size_t run, std::string_view stage,
    std::chrono::milliseconds timeout)
{
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("status", "blocked");
    evidence->setProperty (
        "stage", juce::String (stage.data(), static_cast<int> (stage.size())));
    evidence->setProperty (
        "caseId", juce::String (caseId.data(), static_cast<int> (caseId.size())));
    evidence->setProperty ("run", static_cast<int> (run));
    evidence->setProperty (
        "timeoutMilliseconds", static_cast<double> (timeout.count()));
    evidence->setProperty (
        "message", "The reference render exceeded its process-safe deadline.");
    writeReferenceRunFile (
        referenceRunFile ("reference-timeout.json"),
        juce::var (evidence.release()));
}

RenderResult renderReferenceTimeline (
    HostSession& session,
    const std::vector<solstice::host::MidiRenderEvent>& events,
    std::size_t frameCount, std::string_view caseId, std::size_t run,
    std::string_view stage = "render", bool realTime = false)
{
    referenceStage (caseId, run, stage, "start");
    auto future = std::async (std::launch::async, [&]
    {
        return session.renderTimeline (events, frameCount, beatsPerMinute, realTime);
    });
    const auto timeout = referenceRenderTimeout();
    auto rendered = awaitReferenceFuture (future, timeout);
    if (! rendered)
    {
        referenceStage (
            caseId, run, stage, "blocked",
            "timeout " + std::to_string (timeout.count()) + " ms");
        writeReferenceTimeout (caseId, run, "reference-render", timeout);
        std::_Exit (referenceRenderTimeoutExitCode);
    }
    referenceStage (caseId, run, stage, "complete");
    return std::move (*rendered);
}

[[nodiscard]] bool sampleSourceNeedsPrime (
    const differential::CaseSource source) noexcept
{
    return source == differential::CaseSource::Sampler
        || source == differential::CaseSource::Granular;
}

[[nodiscard]] bool referenceSourceNeedsPrime (
    const differential::CaseSource source) noexcept
{
    return source == differential::CaseSource::Wavetable
        || sampleSourceNeedsPrime (source);
}

[[nodiscard]] bool referenceReadinessCanSound (
    const differential::DifferentialCase& definition) noexcept
{
    if (definition.id.find ("/no-send/") != std::string::npos)
        return false;
    for (const auto& edit : definition.parameters)
    {
        for (int source = 1; source <= 6; ++source)
        {
            const auto prefix = "Source " + std::to_string (source) + " ";
            if ((edit.id == prefix + "Enabled" && edit.value == "0")
                || (edit.id == prefix + "Level" && edit.value == "0")
                || (edit.id == prefix + "Mute" && edit.value == "1")
                || (edit.id == prefix + "Sampler Start Offset"
                    && edit.value == "1"))
                return false;
        }
    }
    return true;
}

template <class T>
struct ValueResult
{
    std::optional<T> value;
    std::string error;
    [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

struct BuiltPreset
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::string hash;
};

struct ReferenceReadback
{
    std::map<juce::String, juce::String> parameters;
    std::vector<std::array<juce::String, 3>> routes;
};

struct PerformanceReadback
{
    std::array<float, 6> values {};
    bool masterAvailable = false;
    std::int64_t masterParameterId = 0;
    std::string masterParameterName;
};

struct ReferenceState
{
    std::unique_ptr<juce::XmlElement> wrapper;
    juce::ValueTree core;
};

struct ReferencePlugin
{
    std::filesystem::path plugin;
    std::string hash;
    std::string version;
    std::string error;
    bool studioPlayer = false;
};

struct RenderBatch
{
    std::vector<RenderResult> renders;
    std::vector<std::string> hash;
    std::vector<int> latency;
    std::vector<PerformanceReadback> performance;
};

// Paths are relative to the run folder.
struct ExportedPair
{
    int run = 0;
    std::string equator2;
    std::string solstice;
    std::string equator2TrimmedSha256;
    std::string solsticeTrimmedSha256;
};
using ExportedCases = std::map<std::string, std::vector<ExportedPair>>;

std::string wavFileStem (const std::string& value)
{
    std::string result;
    for (const auto character : value)
    {
        const auto byte = static_cast<unsigned char> (character);
        result.push_back (std::isalnum (byte) || character == '-'
                              || character == '_' || character == '.'
                          ? static_cast<char> (std::tolower (byte)) : '-');
    }
    return result.substr (0, 160);
}

void writeUint16 (std::ofstream& stream, std::uint16_t value)
{
    const char bytes[] {
        static_cast<char> (value & 0xFFU),
        static_cast<char> ((value >> 8U) & 0xFFU)
    };
    stream.write (bytes, sizeof (bytes));
}

void writeUint32 (std::ofstream& stream, std::uint32_t value)
{
    const char bytes[] {
        static_cast<char> (value & 0xFFU),
        static_cast<char> ((value >> 8U) & 0xFFU),
        static_cast<char> ((value >> 16U) & 0xFFU),
        static_cast<char> ((value >> 24U) & 0xFFU)
    };
    stream.write (bytes, sizeof (bytes));
}

bool writeAlignedWav (
    const std::filesystem::path& path, const RenderResult& render,
    std::size_t startFrame, std::size_t frameCount)
{
    if (! render.ok() || render.channels == 0 || render.channels > 2
        || startFrame > render.frames || frameCount > render.frames - startFrame
        || render.interleavedSamples.size() != render.frames * render.channels
        || frameCount > (std::numeric_limits<std::uint32_t>::max() - 36U)
                         / (render.channels * sizeof (float)))
        return false;

    std::ofstream stream (path, std::ios::binary);
    if (! stream)
        return false;
    const auto channels = static_cast<std::uint16_t> (render.channels);
    const auto bytesPerFrame = static_cast<std::uint32_t> (
        channels * sizeof (float));
    const auto dataSize = static_cast<std::uint32_t> (frameCount * bytesPerFrame);
    stream.write ("RIFF", 4);
    writeUint32 (stream, 40U + dataSize);
    stream.write ("WAVEfmt ", 8);
    writeUint32 (stream, 16U);
    writeUint16 (stream, 3U);
    writeUint16 (stream, channels);
    writeUint32 (stream, render.sampleRate);
    writeUint32 (stream, render.sampleRate * bytesPerFrame);
    writeUint16 (stream, static_cast<std::uint16_t> (bytesPerFrame));
    writeUint16 (stream, static_cast<std::uint16_t> (sizeof (float) * 8U));
    stream.write ("fact", 4);
    writeUint32 (stream, 4U);
    writeUint32 (stream, static_cast<std::uint32_t> (frameCount));
    stream.write ("data", 4);
    writeUint32 (stream, dataSize);
    for (std::size_t frame = 0; frame < frameCount; ++frame)
        for (std::size_t channel = 0; channel < render.channels; ++channel)
        {
            std::uint32_t bits = 0;
            const auto sample = render.interleavedSamples[
                (startFrame + frame) * render.channels + channel];
            std::memcpy (&bits, &sample, sizeof bits);
            writeUint32 (stream, bits);
        }
    return stream.good();
}

class AlignedWavExporter
{
public:
    explicit AlignedWavExporter (std::filesystem::path directory)
        : root (std::move (directory)) {}

    [[nodiscard]] bool active() const noexcept { return ! root.empty(); }
    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return root; }

    bool addPair (
        const std::string& id, const std::string& family, const std::string& outcome,
        const std::string& metric, std::size_t run,
        const RenderResult& equator2, std::size_t equator2Start,
        const RenderResult& solstice, std::size_t solsticeStart)
    {
        if (! active())
            return true;
        if (equator2.sampleRate != solstice.sampleRate
            || equator2.channels != solstice.channels)
            return false;
        std::filesystem::create_directories (root);
        const auto stem = wavFileStem (id) + "-" + std::to_string (run + 1);
        const auto equator2Name = stem + "-equator2.wav";
        const auto solsticeName = stem + "-solstice.wav";
        if (! writeAlignedWav (
                root / equator2Name, equator2, equator2Start, frames)
            || ! writeAlignedWav (
                root / solsticeName, solstice, solsticeStart, frames))
            return false;
        auto object = std::make_unique<juce::DynamicObject>();
        object->setProperty ("id", juce::String (id));
        object->setProperty ("family", juce::String (family));
        object->setProperty ("outcome", juce::String (outcome));
        object->setProperty ("metric", juce::String (metric));
        object->setProperty ("run", static_cast<int> (run + 1));
        object->setProperty ("equator2", juce::String (equator2Name));
        object->setProperty ("solstice", juce::String (solsticeName));
        object->setProperty ("sampleRate", static_cast<int> (equator2.sampleRate));
        object->setProperty ("frames", static_cast<int> (frames));
        object->setProperty (
            "equator2StartFrame", static_cast<int> (equator2Start));
        object->setProperty (
            "solsticeStartFrame", static_cast<int> (solsticeStart));
        entries.add (juce::var (object.release()));
        return true;
    }

    bool writeIndex (const std::string& name = "index.json") const
    {
        if (! active())
            return true;
        auto report = std::make_unique<juce::DynamicObject>();
        report->setProperty ("schema", "solstice.aligned-wav-export");
        report->setProperty ("schemaVersion", 1);
        report->setProperty ("frames", static_cast<int> (frames));
        report->setProperty ("format", "32-bit float WAV");
        report->setProperty ("pairs", entries);
        const auto index = juce::File (juce::String ((root / name).string()))
            .replaceWithText (
                juce::JSON::toString (juce::var (report.release()), true) + "\n");
        if (! index)
            return false;

        std::map<std::string, juce::Array<juce::var>> cases;
        for (const auto& entry : entries)
            cases[entry["id"].toString().toStdString()].add (entry);
        juce::String html {
            "<!doctype html><meta charset=\"utf-8\"><title>Reverb A/B report</title>"
            "<style>body{font:14px sans-serif;margin:24px}table{border-collapse:collapse}"
            "th,td{border:1px solid #aaa;padding:8px;text-align:left;vertical-align:top}"
            "audio{display:block;max-width:320px}code{white-space:pre-wrap}</style>"
            "<h1>Reverb A/B report</h1><p>Local-only evidence. No files are uploaded.</p>"
            "<table><thead><tr><th>Case</th><th>Equator2</th><th>Solstice</th>"
            "<th>Status and metric</th></tr></thead><tbody>"
        };
        const auto escape = [] (juce::String text)
        {
            return text.replace ("&", "&amp;").replace ("<", "&lt;").replace ("\"", "&quot;");
        };
        for (const auto& [id, runs] : cases)
        {
            html += "<tr><td><code>" + escape (juce::String (id)) + "</code></td><td>";
            for (const auto& run : runs)
                html += "<audio controls preload=\"none\" src=\""
                    + escape (run["equator2"].toString()) + "\"></audio>";
            html += "</td><td>";
            for (const auto& run : runs)
                html += "<audio controls preload=\"none\" src=\""
                    + escape (run["solstice"].toString()) + "\"></audio>";
            html += "</td><td><strong>" + escape (runs[0]["outcome"].toString())
                + "</strong><br><code>" + escape (runs[0]["metric"].toString())
                + "</code></td></tr>";
        }
        html += "</tbody></table>";
        return juce::File (juce::String ((root / "report.html").string()))
            .replaceWithText (html);
    }

private:
    std::filesystem::path root;
    juce::Array<juce::var> entries;
};

const preset::ParameterRecord* parameterValue (
    const preset::PresetDocument& document, std::string_view id)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if (parameters.begin(), parameters.end(),
        [id] (const auto& item) { return item.id == id; });
    if (found == parameters.end())
        return nullptr;
    return &*found;
}

std::shared_ptr<const preset::PresetDocument> applyPlan (
    const preset::PresetDocument& document, preset::PlanResult plan, std::string& error)
{
    if (! plan.valid())
    {
        error = plan.diagnostics.empty()
            ? "The edit plan failed." : plan.diagnostics.front().message;
        return {};
    }
    auto edited = preset::apply (document, std::move (plan.plan));
    if (! edited.valid())
    {
        error = edited.diagnostics.empty()
            ? "The preset edit failed." : edited.diagnostics.front().message;
        return {};
    }
    return edited.document;
}

ValueResult<std::shared_ptr<const preset::PresetDocument>> parseCanonical (
    const preset::Baseline& baseline, std::string& error)
{
    auto bytes = preset::emitCanonical (baseline, uuid);
    const auto begin = bytes.find ("<MODMATRIX>");
    const auto end = bytes.find ("</MODMATRIX>", begin);
    if (begin == std::string::npos || end == std::string::npos)
    {
        error = "The baseline MODMATRIX block is missing.";
        return {{}, error};
    }
    const auto body = begin + std::string_view ("<MODMATRIX>").size();
    bytes.replace (body, end - body, "\r\n");
    auto parsed = preset::parse (std::move (bytes));
    if (! parsed.valid())
        return {{}, parsed.diagnostics().empty() ? "The preset parse failed."
                                                 : parsed.diagnostics().front().message};
    return {parsed.document, {}};
}

preset::SourceType sourceType (const differential::CaseSource source)
{
    using differential::CaseSource;
    switch (source)
    {
        case CaseSource::Wavetable: return preset::SourceType::Wavetable;
        case CaseSource::Sine: return preset::SourceType::Wavetable;
        case CaseSource::Sampler: return preset::SourceType::Sampler;
        case CaseSource::WhiteNoise:
        case CaseSource::PinkNoise:
        case CaseSource::CrackleNoise: return preset::SourceType::Noise;
        case CaseSource::Granular: return preset::SourceType::Granular;
    }
    return preset::SourceType::Noise;
}

std::optional<preset::EffectType> effectType (const differential::CaseEffect effect)
{
    using differential::CaseEffect;
    switch (effect)
    {
        case CaseEffect::Bitcrusher: return preset::EffectType::Bitcrusher;
        case CaseEffect::SimpleDistortion: return preset::EffectType::SimpleDist;
        case CaseEffect::Equalizer: return preset::EffectType::Eq;
        case CaseEffect::Chorus: return preset::EffectType::Chorus;
        case CaseEffect::RoomReverb: return preset::EffectType::RoomReverb;
        case CaseEffect::ModelDistortion: return preset::EffectType::ModelDist;
        case CaseEffect::Flanger: return preset::EffectType::Flanger;
        case CaseEffect::Phaser: return preset::EffectType::Phaser;
        case CaseEffect::Filter: return preset::EffectType::Filter;
        case CaseEffect::UtilityGain: return preset::EffectType::UtilityGain;
        case CaseEffect::None: break;
    }
    return std::nullopt;
}

std::shared_ptr<const preset::PresetDocument> updateParameter (
    std::shared_ptr<const preset::PresetDocument> document,
    const differential::ParameterEdit& edit, std::string& error)
{
    auto plan = preset::planParamValue (*document, edit.id, edit.value);
    // Frozen hashes distinguish equal numbers with different spellings, such as 1 and 1.0.
    if (plan.valid() && plan.plan.edits.empty())
    {
        const auto& stored = parameterValue (*document, edit.id)->value;
        if (stored.value != edit.value)
            plan.plan.edits.push_back ({stored.valueSpan.start, stored.valueSpan.end,
                                        edit.value, edit.id, stored.value});
    }
    return applyPlan (*document, std::move (plan), error);
}

std::shared_ptr<const preset::PresetDocument> addRoute (
    std::shared_ptr<const preset::PresetDocument> document,
    const differential::RouteEdit& edit, std::string& error)
{
    return applyPlan (*document, preset::planModMatrixAdd (
        *document, edit.source, edit.destination, edit.weight), error);
}

std::shared_ptr<const preset::PresetDocument> addFixtureRoute (
    const preset::PresetDocument& document,
    const differential::RouteEdit& edit, std::string& error)
{
    auto bytes = *document.bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    const auto route =
        "    <CONNECTION source=\"" + edit.source + "\" dest=\""
        + edit.destination + "\" weight=\"" + edit.weight + "\">\r\n"
          "      <CURVE_STATE>\r\n"
          "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
          "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
          "      </CURVE_STATE>\r\n"
          "    </CONNECTION>\r\n";
    if (close != std::string::npos)
        bytes.insert (close, route);
    else if (const auto open = bytes.find ("<MODMATRIX");
             open != std::string::npos)
    {
        const auto end = bytes.find ('>', open);
        if (end == std::string::npos || end == open
            || bytes[end - 1] != '/')
        {
            error = "The MODMATRIX insertion point is not available: "
                + bytes.substr (open, std::min<std::size_t> (160, bytes.size() - open));
            return {};
        }
        bytes.replace (
            open, end - open + 1,
            "<MODMATRIX>\r\n" + route + "</MODMATRIX>");
    }
    else
    {
        const auto root = bytes.find ("<EQUATOR_PRESET");
        const auto end = root == std::string::npos
            ? std::string::npos : bytes.find ('>', root);
        if (end == std::string::npos)
        {
            error = "The preset root is not available.";
            return {};
        }
        bytes.insert (
            end + 1, "\r\n  <MODMATRIX>\r\n" + route + "  </MODMATRIX>");
    }
    const auto parsed = preset::parse (std::move (bytes));
    if (! parsed.valid())
    {
        error = "The fixture route is invalid.";
        return {};
    }
    return parsed.document;
}

ValueResult<BuiltPreset> buildPreset (const differential::DifferentialCase& definition)
{
    auto baseline = preset::baseline();
    const auto set = [&] (const std::string& id, const std::string& value)
    {
        const auto found = std::find_if (baseline.parameters.begin(), baseline.parameters.end(),
            [&] (const auto& item) { return item.id == id; });
        if (found == baseline.parameters.end())
            return false;
        found->defaultToken = value;
        return true;
    };
    const auto& fixture = definition.sourceFixture;
    const int slot = fixture ? fixture->slot : 1;
    for (int source = 1; source <= 6; ++source)
    {
        const auto prefix = "Source " + std::to_string (source) + " ";
        set (prefix + "Enabled", source == slot ? "1" : "0");
        if (fixture || source == slot)
            for (const auto* bus : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
                set (prefix + "to " + bus + " Mixer Gain",
                     source == slot && std::string_view (bus) == "Dry" ? "1" : "0");
    }
    set ("Filter Routing Type", "1");
    set ("Output to FX 1 Mixer Gain", "0");
    set ("Output to FX 2 Mixer Gain", "0");
    set ("Output to Dry Mixer Gain", "0");
    set ("Amp Envelope Level", "0.25");
    set ("Amp Envelope Release", "0.2");
    set ("Preset Level", "1");
    std::string error;
    auto parsed = parseCanonical (baseline, error);
    if (! parsed.ok())
        return {{}, error};
    auto document = *parsed.value;
    const auto kind = sourceType (definition.source);
    if (fixture || kind != preset::SourceType::Wavetable)
    {
        document = applyPlan (*document, preset::planSourceType (*document, slot, kind), error);
        if (! document)
            return {{}, error};
    }
    if (definition.source == differential::CaseSource::Sine)
    {
        document = applyPlan (*document, preset::planWavetableChoice (
            *document, slot, "sine", {}), error);
        if (! document)
            return {{}, error};
    }
    if (fixture && ! fixture->assetId.empty())
    {
        document = applyPlan (*document, kind == preset::SourceType::Wavetable
            ? preset::planWavetableChoice (*document, slot, fixture->assetId, fixture->assetName)
            : preset::planSamplerInstrumentChoice (*document, slot, fixture->assetId, fixture->assetName), error);
        if (! document)
            return {{}, error};
    }
    if (! fixture && (definition.source == differential::CaseSource::WhiteNoise
        || definition.source == differential::CaseSource::CrackleNoise))
    {
        const auto value = definition.source == differential::CaseSource::WhiteNoise ? "0" : "2";
        document = updateParameter (document, {"Source 1 Noise Type", value}, error);
        if (! document)
            return {{}, error};
    }
    if (! fixture && definition.source == differential::CaseSource::Granular)
    {
        document = applyPlan (*document, preset::planSamplerInstrumentChoice (
            *document, 1, "818b302d-dcb9-420d-a70f-1b5bc78559b5", "Granular - Textures"), error);
        if (! document)
            return {{}, error};
    }
    if (const auto effect = effectType (definition.effect))
    {
        document = applyPlan (*document, preset::planEffectType (*document, 1, *effect), error);
        if (! document)
            return {{}, error};
    }
    for (const auto& edit : definition.parameters)
    {
        // The frozen sweep predates the editor rule that keeps equivalent numeric tokens.
        const auto* field = fixture ? parameterValue (*document, edit.id) : nullptr;
        if (field && field->value.value != edit.value
            && std::stod (field->value.value) == std::stod (edit.value))
            document = applyPlan (*document, {{document->revision(),
                {{field->value.valueSpan.start, field->value.valueSpan.end,
                  edit.value, edit.id, field->value.value}}}, {}}, error);
        else
            document = updateParameter (document, edit, error);
        if (! document)
            return {{}, error};
    }
    for (const auto& route : definition.routes)
    {
        const auto previous = document;
        document = fixture ? applyPlan (*document, preset::planModMatrixAdd (
            *document, route.source, route.destination, route.weight), error)
            : addRoute (previous, route, error);
        if (! document && (definition.id.rfind ("modulation-274-", 0) == 0
                           || definition.id.rfind ("modulation-398-", 0) == 0
                           || definition.id.rfind ("modulation-583-", 0) == 0
                           || definition.id.rfind ("modulation-629-", 0) == 0))
        {
            error.clear();
            document = addFixtureRoute (*previous, route, error);
        }
        if (! document)
            return {{}, error};
    }
    const bool hasAmpOutput = std::any_of (
        document->connections().begin(), document->connections().end(),
        [] (const auto& route) { return route.source == "Amp Envelope:0"; });
    if (! hasAmpOutput)
    {
        const auto previous = document;
        const differential::RouteEdit output {
            "Amp Envelope:0", "Output Mixer Gain:2", "1"};
        document = addRoute (previous, output, error);
        if (! document && (definition.id.rfind ("modulation-274-", 0) == 0
                           || definition.id.rfind ("modulation-398-", 0) == 0
                           || definition.id.rfind ("modulation-583-", 0) == 0
                           || definition.id.rfind ("modulation-629-", 0) == 0))
        {
            error.clear();
            document = addFixtureRoute (*previous, output, error);
        }
        if (! document)
            return {{}, error};
    }
    if (fixture)
    {
        document = applyPlan (*document, preset::planRootUuid (*document, fixture->uuid), error);
        if (! document)
            return {{}, error};
    }
    else if (definition.source == differential::CaseSource::Granular)
    {
        const juce::File granularFixture (
            juce::File (SOLSTICE_SOURCE_DIR).getChildFile (
                R"(test-data\equator2-2.0.11\evidence\mpe-init-sources\t03-source1-noise-to-granular.equatorpreset)"));
        auto parsedFixture = preset::parse (granularFixture.loadFileAsString().toStdString());
        if (! parsedFixture.valid())
            return {{}, "The controlled Granular preset is invalid."};
        document = parsedFixture.document;
        const auto replace = [&] (
            std::string field, const char* value) -> bool
        {
            document = updateParameter (
                document, {std::move (field), value}, error);
            return document != nullptr;
        };
        for (int source = 1; source <= 6; ++source)
            if (! replace ("Source " + std::to_string (source) + " Enabled",
                          source == 1 ? "1" : "0")
                || ! replace ("Source " + std::to_string (source) + " to Dry Mixer Gain",
                              source == 1 ? "1" : "0")
                || ! replace ("Source " + std::to_string (source) + " to Filter 1 Mixer Gain", "0")
                || ! replace ("Source " + std::to_string (source) + " to Filter 2 Mixer Gain", "0")
                || ! replace ("Source " + std::to_string (source) + " to FX 1 Mixer Gain", "0")
                || ! replace ("Source " + std::to_string (source) + " to FX 2 Mixer Gain", "0"))
                return {{}, error};
        for (int effect = 1; effect <= 12; ++effect)
            if (! replace ("Effect " + std::to_string (effect) + " Enabled", "0"))
                return {{}, error};
        if (! replace ("Filter Routing Type", "1")
            || ! replace ("Output to FX 1 Mixer Gain", "0")
            || ! replace ("Output to FX 2 Mixer Gain", "0")
            || ! replace ("Output to Dry Mixer Gain", "0")
            || ! replace ("Amp Envelope Level", "0.25")
            || ! replace ("Amp Envelope Release", "0.2")
            || ! replace ("Preset Level", "1"))
            return {{}, error};
        while (! document->connections().empty())
        {
            document = applyPlan (
                *document, preset::planModMatrixRemove (
                    *document, document->connections().size() - 1), error);
            if (! document)
                return {{}, error};
        }
        document = addRoute (
            document, {"Amp Envelope:0", "Output Mixer Gain:2", "1"}, error);
        if (! document)
            return {{}, error};
        const auto& rootUuid = document->uuid();
        document = applyPlan (
            *document, {{document->revision(),
                         {{rootUuid.valueSpan.start, rootUuid.valueSpan.end,
                           uuid, "uuid", rootUuid.value}}}, {}}, error);
        if (! document)
            return {{}, error};
    }
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    if (fixture && ! fixture->hash.empty() && hash.sha256 != fixture->hash)
        return {{}, "The source fixture changed SHA-256: " + hash.sha256};
    if (definition.id == "pink-noise-dry-strike" && hash.sha256 != pinkPresetHash)
        return {{}, "The Pink Noise fixture changed SHA-256 from the frozen case: "
                 + hash.sha256};
    return {BuiltPreset {document, hash.sha256}, {}};
}

std::filesystem::path referenceBinary (const std::filesystem::path& path)
{
    return std::filesystem::is_directory (path)
        ? path / "Contents" / "x86_64-win" / path.filename() : path;
}

ReferencePlugin inspectReferencePlugin (
    juce::DynamicLibrary& module, const std::filesystem::path& path = referencePath,
    bool studioPlayer = false)
{
    const auto binary = referenceBinary (path);
    const auto hash = solstice::win::sha256File (binary);
    if (! hash.status.ok)
        return {{}, {}, {}, hash.status.message, studioPlayer};
    // Repeated DLL remapping can stall the Windows loader on Arm64.
    if (! module.open (juce::String (binary.wstring().c_str())))
        return {path, hash.sha256, {},
                "Cannot open the " + std::string (studioPlayer ? "Studio Player" : "Equator2")
                    + " VST3 module.",
                studioPlayer};
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    format.findAllTypesForFile (
        descriptions, juce::File (path.wstring().c_str()).getFullPathName());
    std::string version;
    if (! descriptions.isEmpty())
        version = descriptions[0]->version.toStdString();
    return {path, hash.sha256, version, {}, studioPlayer};
}

ValueResult<ReferenceState> readReferenceState (HostSession& session)
{
    const auto state = session.getState();
    if (! state.ok())
        return {{}, state.error};
    auto wrapper = juce::AudioProcessor::getXmlFromBinary (
        state.bytes.data(), static_cast<int> (state.bytes.size()));
    if (wrapper == nullptr)
        return {{}, "The Equator2 state wrapper is invalid."};
    const auto* component = wrapper->getChildByName ("IComponent");
    if (component == nullptr)
        return {{}, "The Equator2 state has no IComponent."};
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding (component->getAllSubText()) || data.getSize() <= 4)
        return {{}, "The Equator2 component payload is invalid."};
    juce::MemoryInputStream stream (data, false);
    if (static_cast<std::uint32_t> (stream.readInt()) != coreMarker)
        return {{}, "Equator2 VST3 component state has an unknown layout."};
    stream.readString();
    auto core = juce::ValueTree::readFromStream (stream);
    if (! core.hasType ("Eq2CoreState"))
        return {{}, "The Equator2 core state type changed."};
    return {ReferenceState {std::move (wrapper), std::move (core)}, {}};
}

std::vector<std::array<juce::String, 3>> referenceRoutes (
    const juce::ValueTree& presetValue)
{
    std::vector<std::array<juce::String, 3>> routes;
    const auto matrix = presetValue.getChildWithName ("MODMATRIX");
    for (const auto connection : matrix)
        if (connection.hasType ("CONNECTION"))
            routes.push_back ({
                connection["source"].toString(),
                connection["dest"].toString(),
                connection["weight"].toString()});
    return routes;
}

std::map<juce::String, juce::String> referenceParameters (
    const juce::ValueTree& presetValue)
{
    std::map<juce::String, juce::String> values;
    for (const auto item : presetValue)
        if (item.hasType ("PARAM"))
            values.emplace (item["id"].toString(), item["value"].toString());
    return values;
}

ValueResult<ReferenceReadback> applyReferencePreset (
    HostSession& session, const preset::PresetDocument& document, int slot = 1)
{
    auto state = readReferenceState (session);
    if (! state.ok())
        return {{}, state.error};
    const auto xml = juce::XmlDocument::parse (juce::String (*document.bytes()));
    if (xml == nullptr)
        return {{}, "The generated preset does not parse as Equator2 XML."};
    const auto requested = juce::ValueTree::fromXml (*xml);
    const auto previous = state.value->core.getChildWithName ("EQUATOR_PRESET");
    if (! previous.isValid())
        return {{}, "The Equator2 state has no preset."};
    const auto index = state.value->core.indexOf (previous);
    state.value->core.removeChild (index, nullptr);
    state.value->core.addChild (requested, index, nullptr);
    state.value->core.setProperty ("modified", false, nullptr);
    juce::MemoryOutputStream component;
    component.writeInt (static_cast<int> (coreMarker));
    component.writeString (requested.getProperty ("uuid").toString());
    state.value->core.writeToStream (component);
    auto* node = state.value->wrapper->getChildByName ("IComponent");
    node->deleteAllChildElements();
    node->addTextElement (component.getMemoryBlock().toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary (*state.value->wrapper, wrapped);
    solstice::host::PluginStateBlob blob;
    const auto* start = static_cast<const std::byte*> (wrapped.getData());
    blob.bytes.assign (start, start + wrapped.getSize());
    const auto loaded = session.setState (blob);
    if (! loaded.ok())
        return {{}, loaded.error};

    const auto typeId = "Source " + juce::String (slot) + " Type";
    juce::ValueTree readback;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        solstice::host::pumpMessages (50);
        auto current = readReferenceState (session);
        if (! current.ok())
            return {{}, current.error};
        readback = current.value->core.getChildWithName ("EQUATOR_PRESET");
        juce::String requestedType, readbackType;
        for (const auto item : requested)
            if (item.hasType ("PARAM") && item["id"] == typeId)
                requestedType = item["value"].toString();
        for (const auto item : readback)
            if (item.hasType ("PARAM") && item["id"] == typeId)
                readbackType = item["value"].toString();
        if (readback.getProperty ("uuid").toString() == requested.getProperty ("uuid").toString()
            && (requestedType.isEmpty() || requestedType == readbackType))
            break;
    }
    juce::String finalRequestedType, finalReadbackType;
    for (const auto item : requested)
        if (item.hasType ("PARAM") && item["id"] == typeId)
            finalRequestedType = item["value"].toString();
    for (const auto item : readback)
        if (item.hasType ("PARAM") && item["id"] == typeId)
            finalReadbackType = item["value"].toString();
    if (readback.getProperty ("uuid").toString() != requested.getProperty ("uuid").toString()
        || (! finalRequestedType.isEmpty() && finalRequestedType != finalReadbackType))
        return {{}, "Equator2 did not load the fixed preset."};
    if (requested.getChildWithName ("WAVETABlE").getChild (slot - 1)["id"].toString() == "pulse"
        && readback.getChildWithName ("WAVETABlE").getChild (slot - 1)["id"].toString() != "pulse")
        return {{}, "Equator2 did not keep the pulse waveform."};
    if (finalRequestedType == "1.0" || finalRequestedType == "3.0")
        for (const auto* block : {"WAVETABlE", "SAMPLER"})
            if (! requested.getChildWithName (block).isEquivalentTo (
                    readback.getChildWithName (block)))
                return {{}, std::string ("Equator2 did not keep the ") + block + " state."};
    return {ReferenceReadback {
        referenceParameters (readback), referenceRoutes (readback)}, {}};
}

ValueResult<ReferenceReadback> applyStudioPlayerPreset (
    HostSession& session, const preset::PresetDocument& document)
{
    const auto reloaded = solstice::host::reloadBlocking (
        session, document, solstice::host::presetReloadFirstLoadSettlePolls);
    if (! reloaded.ok())
        return {{}, reloaded.error};
    const auto readback =
        solstice::host::PresetStateAdapter::readLoadedPreset (reloaded.state);
    if (readback.uuid != document.uuid().value || ! readback.error.empty())
        return {{}, readback.error.empty()
            ? "Studio Player did not load the fixed Equator2 preset."
            : readback.error};

    ReferenceReadback result;
    constexpr std::string_view prefix {"PARAM."};
    constexpr std::string_view suffix {".value"};
    for (const auto& [path, value] : readback.values)
    {
        const std::string_view view (path);
        if (view.size() >= prefix.size() + suffix.size()
            && view.substr (0, prefix.size()) == prefix
            && view.substr (view.size() - suffix.size()) == suffix)
            result.parameters.emplace (
                juce::String (path.substr (
                    prefix.size(), path.size() - prefix.size() - suffix.size())),
                juce::String (value));
    }
    const auto count = readback.values.find ("MODMATRIX.connection.count");
    if (count != readback.values.end())
    {
        const auto routeCount = std::clamp (
            juce::String (count->second).getIntValue(), 0, 128);
        for (int route = 0; route < routeCount; ++route)
        {
            const auto base = "MODMATRIX.connection." + std::to_string (route);
            const auto source = readback.values.find (base + ".source");
            const auto destination = readback.values.find (base + ".dest");
            const auto weight = readback.values.find (base + ".weight");
            if (source == readback.values.end() || destination == readback.values.end()
                || weight == readback.values.end())
                return {{}, "Studio Player did not return the complete modulation route."};
            result.routes.push_back (
                {juce::String (source->second), juce::String (destination->second),
                 juce::String (weight->second)});
        }
    }
    return {std::move (result), {}};
}

ValueResult<PerformanceReadback> applyPerformance (
    HostSession& session, const std::optional<differential::PerformanceFixture>& fixture,
    const std::string_view pluginName, const bool requirePublicIdentities)
{
    const auto listed = session.listParameters();
    if (! listed.ok())
        return {{}, listed.error};
    constexpr std::array<std::pair<std::string_view, std::int64_t>, 5> macros {
        std::pair<std::string_view, std::int64_t> {"Synth Macro 1", 659925057},
        {"Synth Macro 2", 659925058},
        {"Synth Macro 3", 659925059},
        {"Synth Macro 4", 659925060},
        {"Synth Macro 5", 659925061}
    };
    std::array<PerformanceParameter, 5> discoveredMacros {};
    for (std::size_t index = 0; index < macros.size(); ++index)
    {
        const auto& [name, id] = macros[index];
        const auto shortName = name.substr (std::string_view ("Synth ").size());
        const auto found = std::find_if (
            listed.parameters.begin(), listed.parameters.end(),
            [&] (const auto& parameter)
            {
                return (! requirePublicIdentities || parameter.id == id)
                    && (parameter.name == name || parameter.name == shortName);
            });
        if (found == listed.parameters.end())
            return {{}, std::string (pluginName) + " parameter is missing: "
                + std::string (name) + "."};
        discoveredMacros[index] = {found->index, found->id};
    }
    const differential::PerformanceFixture defaults;
    const auto& requested = fixture ? *fixture : defaults;
    const std::array<float, 5> macroValues {
        requested.macro1, requested.macro2, requested.macro3,
        requested.macro4, requested.macro5
    };
    for (std::size_t i = 0; fixture && i < macros.size(); ++i)
    {
        const auto applied =
            session.setParameterValue (discoveredMacros[i], macroValues[i]);
        if (! applied.ok())
            return {{}, applied.error};
    }
    PerformanceReadback readback;
    for (std::size_t i = 0; i < macros.size(); ++i)
    {
        const auto read = session.readParameterValue (discoveredMacros[i]);
        if (! read.ok())
            return {{}, read.error};
        readback.values[i] = read.value;
    }
    constexpr std::int64_t volumeId = 1335647034;
    const auto volume = std::find_if (
        listed.parameters.begin(), listed.parameters.end(),
        [] (const auto& parameter)
        {
            return parameter.id == volumeId && parameter.name == "Volume";
        });
    if (volume == listed.parameters.end())
    {
        if (fixture && requested.master != 1.0F)
            return {{}, std::string (pluginName)
                + " parameter is missing: Volume (1335647034)."};
        return {readback, {}};
    }
    const PerformanceParameter master {volume->index, volume->id};
    if (fixture && requested.master != 1.0F)
    {
        const auto applied = session.setParameterValue (master, requested.master);
        if (! applied.ok())
            return {{}, applied.error};
    }
    const auto read = session.readParameterValue (master);
    if (! read.ok())
        return {{}, read.error};
    readback.values.back() = read.value;
    readback.masterAvailable = true;
    readback.masterParameterId = volume->id;
    readback.masterParameterName = volume->name;
    return {readback, {}};
}

synth::PerformanceSnapshot performanceSnapshot (
    const std::optional<differential::PerformanceFixture>& fixture)
{
    if (! fixture)
        return {};
    return {fixture->macro1, fixture->macro2, fixture->macro3,
            fixture->macro4, fixture->macro5, fixture->master,
            fixture->master != 1.0F};
}

RenderResult renderNative (
    const synth::RuntimePreset& preset,
    const std::vector<solstice::host::MidiRenderEvent>& events,
    const synth::PerformanceSnapshot& performance)
{
    const auto processor = std::make_unique<synth::PresetProcessor> (preset, renderRate);
    const auto adapter = std::make_unique<synth::PresetProcessorAdapter> (*processor);
    const synth::MidiChannelLayout layout {
        synth::MidiChannelMode::Lower, differential::mpeMemberChannels
    };
    juce::AudioBuffer<float> buffer (2, static_cast<int> (blockSize));
    RenderResult result {{}, renderRate, 2, renderFrames, std::vector<float> (renderFrames * 2)};
    for (std::size_t start = 0; start < renderFrames; start += blockSize)
    {
        juce::MidiBuffer midi;
        for (const auto& event : events)
            if (event.sampleOffset >= start && event.sampleOffset < start + blockSize)
                midi.addEvent (event.message, static_cast<int> (event.sampleOffset - start));
        adapter->processBlock (buffer, midi, performance, layout);
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            result.interleavedSamples[2 * (start + i)] = buffer.getReadPointer (0)[i];
            result.interleavedSamples[2 * (start + i) + 1] = buffer.getReadPointer (1)[i];
        }
    }
    return result;
}

std::string hashRender (const RenderResult& render)
{
    if (render.interleavedSamples.empty())
        return {};
    const std::string_view bytes {
        reinterpret_cast<const char*> (render.interleavedSamples.data()),
        render.interleavedSamples.size() * sizeof (float)
    };
    const auto hash = solstice::win::sha256Bytes (bytes);
    return hash.status.ok ? hash.sha256 : std::string {};
}

std::string hashRenderRange (
    const RenderResult& render, std::size_t startFrame, std::size_t frameCount)
{
    if (render.channels != 2 || startFrame > render.frames
        || frameCount > render.frames - startFrame)
        return {};
    const std::string_view bytes {
        reinterpret_cast<const char*> (
            render.interleavedSamples.data() + startFrame * render.channels),
        frameCount * render.channels * sizeof (float)
    };
    const auto hash = solstice::win::sha256Bytes (bytes);
    return hash.status.ok ? hash.sha256 : std::string {};
}

std::string writeFloatWav (const std::filesystem::path& path, const RenderResult& render,
                           std::size_t startFrame, std::size_t frameCount)
{
    static_assert (std::numeric_limits<float>::is_iec559);
    static_assert (sizeof (float) == 4);
    if (startFrame > render.frames || frameCount > render.frames - startFrame
        || render.channels != 2 || render.sampleRate == 0
        || render.interleavedSamples.size() != render.frames * render.channels)
        throw std::runtime_error ("The WAV trim is outside the render.");
    const auto sampleCount = frameCount * render.channels;
    const auto dataBytes = sampleCount * sizeof (float);
    if (dataBytes > std::numeric_limits<std::uint32_t>::max()
        || dataBytes + 48 > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error ("The WAV render is too large.");
    if (! path.parent_path().empty())
        std::filesystem::create_directories (path.parent_path());
    std::ofstream output (path, std::ios::binary | std::ios::trunc);
    if (! output)
        throw std::runtime_error ("The WAV output could not be opened.");
    const auto write16 = [&] (std::uint16_t value)
    {
        for (std::uint32_t shift = 0; shift < 16; shift += 8)
            output.put (static_cast<char> ((value >> shift) & 0xFFU));
    };
    const auto write32 = [&] (std::uint32_t value)
    {
        for (std::uint32_t shift = 0; shift < 32; shift += 8)
            output.put (static_cast<char> ((value >> shift) & 0xFFU));
    };
    output.write ("RIFF", 4);
    write32 (static_cast<std::uint32_t> (48 + dataBytes));
    output.write ("WAVEfmt ", 8);
    write32 (16);
    write16 (3);
    write16 (static_cast<std::uint16_t> (render.channels));
    write32 (render.sampleRate);
    write32 (static_cast<std::uint32_t> (
        render.sampleRate * render.channels * sizeof (float)));
    write16 (static_cast<std::uint16_t> (render.channels * sizeof (float)));
    write16 (32);
    output.write ("fact", 4);
    write32 (4);
    write32 (static_cast<std::uint32_t> (frameCount));
    output.write ("data", 4);
    write32 (static_cast<std::uint32_t> (dataBytes));
    const std::string_view payload {
        reinterpret_cast<const char*> (
            render.interleavedSamples.data() + startFrame * render.channels),
        dataBytes
    };
    output.write (payload.data(), static_cast<std::streamsize> (dataBytes));
    if (! output)
        throw std::runtime_error ("The WAV output could not be written.");
    const auto hash = solstice::win::sha256Bytes (payload);
    if (! hash.status.ok)
        throw std::runtime_error ("The WAV payload could not be hashed: " + hash.status.message);
    return hash.sha256;
}

std::string exportFileName (std::string value)
{
    std::replace_if (value.begin(), value.end(), [] (unsigned char character)
    {
        return ! std::isalnum (character) && character != '-' && character != '_';
    }, '-');
    return value;
}

std::filesystem::path exportRoot()
{
    const auto* root = std::getenv ("SOLSTICE_DIFFERENTIAL_EXPORT_ROOT");
    if (root != nullptr && *root != '\0')
        return root;
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile ("Documents").getChildFile ("SolsticeParityWavs")
        .getFullPathName().toWideCharPointer();
}

std::string exportRunId()
{
    const auto* id = std::getenv ("SOLSTICE_DIFFERENTIAL_RUN_ID");
    if (id != nullptr && *id != '\0')
        return id;
    const auto now = std::time (nullptr);
    std::tm utc {};
    gmtime_s (&utc, &now);
    std::array<char, 32> text {};
    std::strftime (text.data(), text.size(), "%Y%m%d-%H%M%SZ", &utc);
    return text.data();
}

// Creates root/runId. It refuses a run ID that is not one folder name and a folder
// that already exists, so a run never replaces the audio of an earlier run.
std::optional<std::filesystem::path> newRunDirectory (
    const std::filesystem::path& root, const std::string& runId, std::string& error)
{
    if (runId.empty() || runId == "." || runId == ".."
        || runId.find_first_of ("/\\:") != std::string::npos)
    {
        error = "The run ID must be one folder name: " + runId;
        return std::nullopt;
    }
    const auto directory = root / runId;
    std::error_code code;
    if (! std::filesystem::create_directories (directory, code))
    {
        error = (code ? "The run folder could not be created: "
                      : "The run folder already exists. Each run needs a new folder: ")
            + directory.generic_string();
        return std::nullopt;
    }
    return directory;
}

std::optional<std::filesystem::path> openResumeDirectory (
    const std::filesystem::path& root, const std::string& runId,
    std::string& error)
{
    if (runId.empty() || runId == "." || runId == ".."
        || runId.find_first_of ("/\\:") != std::string::npos)
    {
        error = "The run ID must be one folder name: " + runId;
        return std::nullopt;
    }
    const auto directory = root / runId;
    if (! std::filesystem::is_directory (directory))
    {
        error = "The source recovery run folder is missing: "
            + directory.generic_string();
        return std::nullopt;
    }
    if (std::filesystem::exists (directory / "campaign.json")
        || std::filesystem::exists (directory / "index.json"))
    {
        error = "The source recovery run already has canonical output.";
        return std::nullopt;
    }
    return directory;
}

bool alignedRenders (const RenderBatch& batch)
{
    for (std::size_t run = 0; run < batch.renders.size(); ++run)
    {
        const auto& render = batch.renders[run];
        const auto latency = batch.latency[run];
        if (latency < 0 || static_cast<std::size_t> (latency) > latencyPadding
            || render.frames != renderFrames || render.sampleRate != renderRate
            || render.channels != 2)
            return false;
    }
    return ! batch.renders.empty();
}

// Writes the measured range of each run after latency compensation.
std::vector<ExportedPair> exportPairs (const std::filesystem::path& runDirectory,
                                       const std::string& exportId,
                                       const RenderBatch& host, const RenderBatch& native)
{
    std::vector<ExportedPair> pairs;
    for (std::size_t run = 0; run < host.renders.size() && run < native.renders.size(); ++run)
    {
        const auto prefix = exportFileName (exportId) + "/run-" + std::to_string (run + 1);
        ExportedPair pair {static_cast<int> (run + 1),
                           prefix + "-equator2-a.wav", prefix + "-solstice-b.wav", {}, {}};
        pair.equator2TrimmedSha256 = writeFloatWav (
            runDirectory / pair.equator2, host.renders[run],
            preRollFrames + static_cast<std::size_t> (host.latency[run]), frames);
        pair.solsticeTrimmedSha256 = writeFloatWav (
            runDirectory / pair.solstice, native.renders[run],
            preRollFrames + static_cast<std::size_t> (native.latency[run]), frames);
        pairs.push_back (std::move (pair));
    }
    return pairs;
}

juce::var exportedRuns (const ExportedCases& exported, const std::string& id)
{
    juce::Array<juce::var> runs;
    if (const auto found = exported.find (id); found != exported.end())
        for (const auto& pair : found->second)
        {
            auto run = std::make_unique<juce::DynamicObject>();
            run->setProperty ("run", pair.run);
            run->setProperty ("equator2A", juce::String (pair.equator2));
            run->setProperty ("solsticeB", juce::String (pair.solstice));
            run->setProperty (
                "equator2TrimmedSha256", juce::String (pair.equator2TrimmedSha256));
            run->setProperty (
                "solsticeTrimmedSha256", juce::String (pair.solsticeTrimmedSha256));
            runs.add (juce::var (run.release()));
        }
    return runs;
}

// Lists every campaign case and every anchor run. An entry without aligned renders
// has no runs, and its firstFailure gives the exact blocker.
juce::var listeningIndex (const juce::var& campaign, const ExportedCases& exported,
                          const std::string& runId)
{
    auto index = std::make_unique<juce::DynamicObject>();
    index->setProperty ("format", "aligned-float32-wav-pairs-v2");
    index->setProperty ("runId", juce::String (runId));
    index->setProperty ("sampleRate", static_cast<int> (renderRate));
    index->setProperty ("channels", 2);
    index->setProperty ("frames", static_cast<int> (frames));
    index->setProperty ("campaign", "campaign.json");
    juce::Array<juce::var> entries;
    if (const auto* cases = campaign["cases"].getArray())
        for (const auto& item : *cases)
        {
            auto entry = std::make_unique<juce::DynamicObject>();
            entry->setProperty ("caseId", item["id"]);
            entry->setProperty ("kind", "case");
            entry->setProperty ("family", item["family"]);
            entry->setProperty ("status", item["status"]);
            entry->setProperty ("firstFailure", item["firstFailure"]);
            entry->setProperty ("metrics", item["metrics"]);
            const auto runs = exportedRuns (exported, item["id"].toString().toStdString());
            entry->setProperty ("pairCount", static_cast<int> (runs.size()));
            entry->setProperty ("runs", runs);
            entries.add (juce::var (entry.release()));
        }
    if (campaign["mode"].toString() != "musical"
        && campaign["anchors"].getArray() != nullptr)
    {
        const auto* anchors = campaign["anchors"].getArray();
        for (int number = 0; number < anchors->size(); ++number)
        {
            const auto& anchor = anchors->getReference (number);
            const auto id = anchor["id"].toString().toStdString() + "-" + std::to_string (number + 1);
            const bool measured = anchor["measured"];
            auto entry = std::make_unique<juce::DynamicObject>();
            entry->setProperty ("caseId", juce::String (id));
            entry->setProperty ("kind", "anchor");
            entry->setProperty ("position", anchor["position"]);
            entry->setProperty ("family", "Load history");
            entry->setProperty ("status", measured ? "anchor" : "blocked");
            if (measured)
                entry->setProperty ("firstFailure", juce::var {});
            else
            {
                auto failure = std::make_unique<juce::DynamicObject>();
                failure->setProperty ("stage", anchor["stage"]);
                failure->setProperty ("message", anchor["message"]);
                entry->setProperty ("firstFailure", juce::var (failure.release()));
            }
            entry->setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
            const auto runs = exportedRuns (exported, id);
            entry->setProperty ("pairCount", static_cast<int> (runs.size()));
            entry->setProperty ("runs", runs);
            entries.add (juce::var (entry.release()));
        }
    }
    index->setProperty ("cases", entries);
    return juce::var (index.release());
}

void publishSourceProgress (
    const std::filesystem::path& runDirectory, const std::string& runId,
    const differential::BatchResult& completed, const ExportedCases& exported,
    std::size_t& publishedCases, std::size_t& publishedAnchors,
    const std::string& runnerSha256, const std::string& manifestHash)
{
    const auto root = runDirectory / "completed";
    std::filesystem::create_directories (root / "cases");
    std::filesystem::create_directories (root / "anchors");
    auto provenance = std::make_unique<juce::DynamicObject>();
    provenance->setProperty (
        "sourceRevision", juce::String (solstice::buildCommitFull));
    provenance->setProperty ("runId", juce::String (runId));
    provenance->setProperty ("runnerSha256", juce::String (runnerSha256));
    provenance->setProperty ("manifestFingerprint", juce::String (manifestHash));
    const juce::var provenanceValue (provenance.release());
    while (publishedCases < completed.cases.size())
    {
        const auto position = publishedCases++;
        const auto& item = completed.cases[position];
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty (
            "state", item.result.measurement ? "rendered-unjudged" : "blocked");
        result->setProperty ("firstFailureStage",
            juce::String (item.result.firstFailureStage));
        result->setProperty (
            "firstFailure", juce::String (item.result.firstFailure));
        result->setProperty ("evidence", item.result.evidence);
        auto checkpoint = std::make_unique<juce::DynamicObject>();
        checkpoint->setProperty (
            "schema", "solstice.differential-diagnostic-case");
        checkpoint->setProperty ("schemaVersion", 1);
        checkpoint->setProperty ("diagnostic", true);
        checkpoint->setProperty ("canonical", false);
        checkpoint->setProperty (
            "sourceRevision", juce::String (solstice::buildCommitFull));
        checkpoint->setProperty ("position", static_cast<int> (position));
        checkpoint->setProperty ("runId", juce::String (runId));
        checkpoint->setProperty ("caseId", juce::String (item.definition.id));
        checkpoint->setProperty ("result", juce::var (result.release()));
        checkpoint->setProperty ("runs", exportedRuns (exported, item.definition.id));
        checkpoint->setProperty (
            "judgementInput", differential::caseJudgementInput (
                item, position, manifestHash, provenanceValue));
        std::ostringstream name;
        name << std::setw (4) << std::setfill ('0') << position + 1 << ".json";
        const auto path = root / "cases" / name.str();
        writeReferenceRunFile (path, juce::var (checkpoint.release()));
        REQUIRE(std::filesystem::is_regular_file (path));
    }
    while (publishedAnchors < completed.anchors.size())
    {
        const auto number = publishedAnchors++;
        const auto& item = completed.anchors[number];
        const auto exportId = "anchor-wavetable-default-" + std::to_string (number + 1);
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty (
            "state", item.result.measurement ? "rendered-unjudged" : "blocked");
        result->setProperty ("firstFailureStage",
            juce::String (item.result.firstFailureStage));
        result->setProperty (
            "firstFailure", juce::String (item.result.firstFailure));
        result->setProperty ("evidence", item.result.evidence);
        auto checkpoint = std::make_unique<juce::DynamicObject>();
        checkpoint->setProperty (
            "schema", "solstice.differential-diagnostic-anchor");
        checkpoint->setProperty ("schemaVersion", 1);
        checkpoint->setProperty ("diagnostic", true);
        checkpoint->setProperty ("canonical", false);
        checkpoint->setProperty (
            "sourceRevision", juce::String (solstice::buildCommitFull));
        checkpoint->setProperty ("number", static_cast<int> (number));
        checkpoint->setProperty ("position", static_cast<int> (item.position));
        checkpoint->setProperty ("runId", juce::String (runId));
        checkpoint->setProperty ("caseId", juce::String (exportId));
        checkpoint->setProperty ("result", juce::var (result.release()));
        checkpoint->setProperty ("runs", exportedRuns (exported, exportId));
        checkpoint->setProperty (
            "judgementInput", differential::anchorJudgementInput (
                item, number, manifestHash, provenanceValue));
        std::ostringstream name;
        name << std::setw (4) << std::setfill ('0') << item.position << ".json";
        const auto path = root / "anchors" / name.str();
        writeReferenceRunFile (path, juce::var (checkpoint.release()));
        REQUIRE(std::filesystem::is_regular_file (path));
    }
}

std::string currentRunnerSha256()
{
    const auto hash = solstice::win::sha256File (
        juce::File::getSpecialLocation (juce::File::currentExecutableFile)
            .getFullPathName().toStdString());
    if (! hash.status.ok)
        throw std::runtime_error (
            "The differential runner could not be hashed: " + hash.status.message);
    return hash.sha256;
}

std::string wavPayloadSha256 (const std::filesystem::path& path)
{
    std::ifstream input (path, std::ios::binary);
    if (! input)
        throw std::runtime_error ("A recovered WAV file is missing: "
                                  + path.generic_string());
    std::vector<char> bytes (
        (std::istreambuf_iterator<char> (input)), std::istreambuf_iterator<char>());
    constexpr std::size_t headerSize = 56;
    constexpr std::size_t expectedPayload = frames * 2 * sizeof (float);
    const auto read32 = [&] (std::size_t offset)
    {
        std::uint32_t value = 0;
        for (std::size_t byte = 0; byte < 4; ++byte)
            value |= static_cast<std::uint32_t> (
                static_cast<unsigned char> (bytes[offset + byte])) << (8 * byte);
        return value;
    };
    if (bytes.size() != headerSize + expectedPayload
        || std::memcmp (bytes.data(), "RIFF", 4) != 0
        || std::memcmp (bytes.data() + 8, "WAVEfmt ", 8) != 0
        || std::memcmp (bytes.data() + 36, "fact", 4) != 0
        || std::memcmp (bytes.data() + 48, "data", 4) != 0)
        throw std::runtime_error ("A recovered WAV file has the wrong format: "
                                  + path.generic_string());
    if (read32 (24) != renderRate
        || static_cast<unsigned char> (bytes[22]) != 2
        || static_cast<unsigned char> (bytes[34]) != 32
        || read32 (44) != frames
        || read32 (52) != expectedPayload)
        throw std::runtime_error ("A recovered WAV file has wrong dimensions: "
                                  + path.generic_string());
    const auto hash = solstice::win::sha256Bytes (
        std::string_view (bytes.data() + headerSize, expectedPayload));
    if (! hash.status.ok)
        throw std::runtime_error (
            "A recovered WAV payload could not be hashed: " + hash.status.message);
    return hash.sha256;
}

std::vector<ExportedPair> loadExportedPairs (
    const std::filesystem::path& runDirectory, const std::string& id,
    const juce::var& value)
{
    const auto* runs = value.getArray();
    if (runs == nullptr || runs->size() > static_cast<int> (stochasticRepeats))
        throw std::runtime_error ("The recovered WAV run count is not bounded for " + id);
    std::vector<ExportedPair> result;
    for (int index = 0; index < runs->size(); ++index)
    {
        const auto& run = runs->getReference (index);
        if (static_cast<int> (run["run"]) != index + 1)
            throw std::runtime_error ("The recovered WAV run order is wrong for " + id);
        const auto prefix = exportFileName (id) + "/run-" + std::to_string (index + 1);
        ExportedPair pair {
            index + 1,
            run["equator2A"].toString().toStdString(),
            run["solsticeB"].toString().toStdString(),
            run["equator2TrimmedSha256"].toString().toStdString(),
            run["solsticeTrimmedSha256"].toString().toStdString()};
        if (pair.equator2 != prefix + "-equator2-a.wav"
            || pair.solstice != prefix + "-solstice-b.wav"
            || pair.equator2TrimmedSha256.length() != 64
            || pair.solsticeTrimmedSha256.length() != 64)
            throw std::runtime_error ("The recovered WAV association is wrong for " + id);
        if (wavPayloadSha256 (runDirectory / pair.equator2) != pair.equator2TrimmedSha256
            || wavPayloadSha256 (runDirectory / pair.solstice)
                != pair.solsticeTrimmedSha256)
            throw std::runtime_error ("A recovered WAV payload fingerprint is wrong for " + id);
        result.push_back (std::move (pair));
    }
    return result;
}

bool sameProvenance (
    const juce::var& actual, const std::string& runId,
    const std::string& runnerSha256, const std::string& manifestHash)
{
    const auto* object = actual.getDynamicObject();
    return object != nullptr
        && object->getProperty ("sourceRevision").toString()
            == juce::String (solstice::buildCommitFull)
        && object->getProperty ("runId").toString() == juce::String (runId)
        && object->getProperty ("runnerSha256").toString()
            == juce::String (runnerSha256)
        && object->getProperty ("manifestFingerprint").toString()
            == juce::String (manifestHash);
}

bool sameReference (
    const juce::var& evidence, const ReferencePlugin& reference)
{
    const auto* engines = evidence["engines"].getDynamicObject();
    const auto* equator2 = engines == nullptr
        ? nullptr : engines->getProperty ("equator2").getDynamicObject();
    return equator2 != nullptr
        && equator2->getProperty ("plugin").toString()
            == (reference.studioPlayer
                ? "ROLI Studio Player.vst3" : "Equator2.vst3")
        && equator2->getProperty ("version").toString()
            == juce::String (reference.version)
        && equator2->getProperty ("vst3Sha256").toString()
            == juce::String (reference.hash);
}

juce::var midiEvidence (const std::vector<solstice::host::MidiRenderEvent>& events);
juce::var protocolEvidence (std::size_t repeats);

bool sameFrozenInputs (
    const juce::var& evidence, const differential::DifferentialCase& definition)
{
    const auto repeats = differential::stochasticSource (definition.source)
        ? stochasticRepeats : deterministicRepeats;
    const auto expectedMidi = midiEvidence (differential::fixedMidi (definition.midi));
    const auto expectedAudio = protocolEvidence (repeats);
    return juce::JSON::toString (evidence["midi"])
            == juce::JSON::toString (expectedMidi)
        && juce::JSON::toString (evidence["audio"])
            == juce::JSON::toString (expectedAudio);
}

struct RecoveredSourceProgress
{
    differential::BatchResult batch;
    ExportedCases exported;
    std::size_t cases = 0, anchors = 0;
};

bool wrongRecoveredPairCount (
    const differential::CaseResult& result, std::size_t pairCount)
{
    return result.measurement
        && (result.measurement->equator2.size() != pairCount
            || result.measurement->solstice.size() != pairCount);
}

RecoveredSourceProgress loadRecoveredSourceProgress (
    const std::filesystem::path& runDirectory, const std::string& runId,
    const std::vector<differential::DifferentialCase>& manifest,
    const ReferencePlugin& reference, const std::string& runnerSha256,
    const std::string& manifestHash)
{
    RecoveredSourceProgress recovered;
    const auto load = [&] (const std::filesystem::path& path,
                           const char* schema, bool anchor,
                           std::size_t expectedNumber, std::size_t position)
    {
        const auto checkpoint = juce::JSON::parse (
            juce::File (juce::String (path.wstring().c_str())).loadFileAsString());
        const auto* object = checkpoint.getDynamicObject();
        if (object == nullptr
            || object->getProperty ("schema").toString() != juce::String (schema)
            || static_cast<int> (object->getProperty ("schemaVersion")) != 1
            || ! static_cast<bool> (object->getProperty ("diagnostic"))
            || static_cast<bool> (object->getProperty ("canonical"))
            || object->getProperty ("runId").toString() != juce::String (runId)
            || object->getProperty ("sourceRevision").toString()
                != juce::String (solstice::buildCommitFull))
            throw std::runtime_error (
                "A recovered source checkpoint has wrong identity: "
                + path.filename().generic_string());
        const auto expectedId = anchor
            ? "anchor-wavetable-default-" + std::to_string (expectedNumber + 1)
            : manifest[expectedNumber].id;
        if (static_cast<std::int64_t> (object->getProperty ("position"))
                != static_cast<std::int64_t> (position)
            || object->getProperty ("caseId").toString().toStdString() != expectedId)
            throw std::runtime_error (
                "A recovered source checkpoint names the wrong position: "
                + path.filename().generic_string());
        if (anchor)
        {
            differential::AnchorRun item;
            std::string error;
            if (! differential::loadAnchorJudgementInput (
                    object->getProperty ("judgementInput"), manifestHash,
                    expectedNumber, position, item, error)
                || ! sameProvenance (
                    item.result.provenance, runId, runnerSha256, manifestHash)
                || ! sameReference (item.result.evidence, reference)
                || ! sameFrozenInputs (
                    item.result.evidence, differential::anchorCase()))
                throw std::runtime_error ("A recovered anchor is invalid: " + error);
            const auto exportId = "anchor-wavetable-default-"
                + std::to_string (expectedNumber + 1);
            auto pairs = loadExportedPairs (
                runDirectory, exportId, object->getProperty ("runs"));
            if (wrongRecoveredPairCount (item.result, pairs.size()))
                throw std::runtime_error (
                    "A recovered anchor has the wrong WAV pair count.");
            recovered.exported[exportId] = std::move (pairs);
            recovered.batch.anchors.push_back (std::move (item));
            ++recovered.anchors;
        }
        else
        {
            differential::CompletedCase item;
            std::string error;
            if (! differential::loadJudgementInput (
                    object->getProperty ("judgementInput"), manifest[expectedNumber],
                    manifestHash, position, item, error)
                || ! sameProvenance (
                    item.result.provenance, runId, runnerSha256, manifestHash)
                || ! sameReference (item.result.evidence, reference)
                || ! sameFrozenInputs (item.result.evidence, manifest[expectedNumber]))
                throw std::runtime_error ("A recovered case is invalid: " + error);
            const auto* fixture = manifest[expectedNumber].sourceFixture
                ? &*manifest[expectedNumber].sourceFixture : nullptr;
            if (fixture != nullptr
                && item.result.evidence["preset"]["sha256"].toString()
                    != juce::String (fixture->hash))
                throw std::runtime_error (
                    "A recovered case uses the wrong frozen preset: "
                    + item.definition.id);
            auto pairs = loadExportedPairs (
                runDirectory, manifest[expectedNumber].id,
                object->getProperty ("runs"));
            if (wrongRecoveredPairCount (item.result, pairs.size()))
                throw std::runtime_error (
                    "A recovered case has the wrong WAV pair count: "
                    + item.definition.id);
            recovered.exported[manifest[expectedNumber].id] = std::move (pairs);
            recovered.batch.cases.push_back (std::move (item));
            ++recovered.cases;
        }
    };
    const auto checkpoints = [&] (const std::filesystem::path& directory)
    {
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory (directory))
            for (const auto& entry : std::filesystem::directory_iterator (directory))
            {
                if (! entry.is_regular_file() || entry.path().extension() != ".json")
                    throw std::runtime_error (
                        "The recovered progress directory contains foreign data.");
                files.push_back (entry.path());
            }
        std::sort (files.begin(), files.end());
        return files;
    };
    const auto caseFiles = checkpoints (runDirectory / "completed" / "cases");
    if (caseFiles.size() > manifest.size())
        throw std::runtime_error ("The recovered source cases are missing or unbounded.");
    for (std::size_t position = 0; position < caseFiles.size(); ++position)
    {
        std::ostringstream name;
        name << std::setw (4) << std::setfill ('0') << position + 1 << ".json";
        if (caseFiles[position].filename().generic_string() != name.str())
            throw std::runtime_error ("The recovered source case prefix is not exact.");
        load (caseFiles[position], "solstice.differential-diagnostic-case",
              false, position, position);
    }
    std::vector<std::size_t> anchorPositions {0};
    for (std::size_t position = differential::anchorInterval;
         position < manifest.size(); position += differential::anchorInterval)
        anchorPositions.push_back (position);
    anchorPositions.push_back (manifest.size());
    const auto anchorFiles = checkpoints (runDirectory / "completed" / "anchors");
    if (anchorFiles.empty() || anchorFiles.size() > 16 || anchorFiles.size() > anchorPositions.size())
        throw std::runtime_error ("The recovered source anchors are missing or unbounded.");
    for (std::size_t number = 0; number < anchorFiles.size(); ++number)
    {
        std::ostringstream name;
        name << std::setw (4) << std::setfill ('0') << anchorPositions[number] << ".json";
        if (anchorFiles[number].filename().generic_string() != name.str())
            throw std::runtime_error ("The recovered source anchor prefix is not exact.");
        load (anchorFiles[number], "solstice.differential-diagnostic-anchor",
              true, number, anchorPositions[number]);
    }
    return recovered;
}

void writeCapturedRender (const std::filesystem::path& root, std::string name,
                           const RenderResult& render, int latency)
{
    std::replace_if (name.begin(), name.end(),
        [] (char value) { return ! std::isalnum (static_cast<unsigned char> (value)); }, '-');
    const auto file = root / (name + ".f32");
    std::ofstream output (file, std::ios::binary);
    REQUIRE(output.is_open());
    output.write (reinterpret_cast<const char*> (render.interleavedSamples.data()),
                  static_cast<std::streamsize> (
                      render.interleavedSamples.size() * sizeof (float)));
    REQUIRE(output.good());
    auto metadata = std::make_unique<juce::DynamicObject>();
    metadata->setProperty ("file", juce::String (file.filename().u8string()));
    metadata->setProperty ("sampleRate", static_cast<std::int64_t> (render.sampleRate));
    metadata->setProperty ("channels", static_cast<std::int64_t> (render.channels));
    metadata->setProperty ("frames", static_cast<std::int64_t> (render.frames));
    metadata->setProperty ("latencyFrames", latency);
    const auto text = juce::JSON::toString (juce::var (metadata.release()), true);
    juce::File (juce::String ((root / (name + ".json")).u8string()))
        .replaceWithText (text);
}

std::string lowercase (std::string text)
{
    std::transform (text.begin(), text.end(), text.begin(),
        [] (unsigned char value) { return static_cast<char> (std::tolower (value)); });
    return text;
}

std::optional<std::pair<std::uint32_t, std::string>> fileIdentity (
    const std::filesystem::path& file)
{
    std::ifstream input (file, std::ios::binary);
    if (! input)
        return std::nullopt;
    std::array<char, 136> bytes {};
    input.read (bytes.data(), static_cast<std::streamsize> (bytes.size()));
    const auto size = static_cast<std::size_t> (input.gcount());
    if (size < 10 || std::string_view (bytes.data(), 4) != "ROLI")
        return std::nullopt;
    std::uint32_t version = 0;
    for (std::uint32_t shift = 0; shift < 32; shift += 8)
        version |= static_cast<std::uint32_t> (
            static_cast<unsigned char> (bytes[4 + shift / 8])) << shift;
    const auto begin = bytes.begin() + 8;
    const auto end = bytes.begin() + static_cast<std::ptrdiff_t> (size);
    const auto close = std::find (begin, end, '\0');
    if (close == end || close == begin || std::distance (begin, close) > 64)
        return std::nullopt;
    return std::pair<std::uint32_t, std::string> {version, {begin, close}};
}

std::vector<std::filesystem::path> assetFiles (
    const std::vector<std::filesystem::path>& roots, std::string_view extension)
{
    std::vector<std::filesystem::path> files;
    for (const auto& root : roots)
    {
        std::error_code error;
        std::filesystem::recursive_directory_iterator iterator (
            root, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        while (iterator != end)
        {
            std::error_code typeError;
            if (! typeError && iterator->is_regular_file (typeError)
                && lowercase (iterator->path().extension().u8string()) == extension)
                files.push_back (iterator->path());
            iterator.increment (error);
            if (error)
                error.clear();
        }
    }
    std::sort (files.begin(), files.end());
    files.erase (std::unique (files.begin(), files.end()), files.end());
    return files;
}

std::vector<std::filesystem::path> assetRoots (
    const bool wavetable)
{
    const auto documents = solstice::win::knownFolder (
        solstice::win::KnownFolder::PublicDocuments);
    if (! documents.status.ok)
        return {};
    const auto roli = documents.path / "ROLI";
    return wavetable
        ? std::vector<std::filesystem::path> {
            roli / "Equator2" / "Factory Library" / "Wavetables",
            roli / "Soundpacks"
          }
        : std::vector<std::filesystem::path> {
            roli / "Equator2" / "Factory Library" / "Samples",
            roli / "Soundpacks"
          };
}

juce::var assetEvidence (
    const preset::PresetDocument& document, const differential::CaseSource source,
    const std::size_t index = 0)
{
    juce::Array<juce::var> evidence;
    std::string kind;
    std::string id;
    if (source == differential::CaseSource::Wavetable)
    {
        kind = "wavetable";
        for (const auto& slot : document.wavetableSlots())
            if (slot.source == index)
                id = slot.id.value;
    }
    else if (source == differential::CaseSource::Sampler
             || source == differential::CaseSource::Granular)
    {
        kind = "instrument";
        for (const auto& instrument : document.samplerInstruments())
            if (instrument.source == index)
                id = instrument.uuid.value;
    }
    if (id.empty())
        return evidence;

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("kind", juce::String (kind));
    object->setProperty ("id", juce::String (id));
    const bool wavetable = kind == "wavetable";
    const auto files = assetFiles (
        assetRoots (wavetable), wavetable ? ".equatorwavetable" : ".roliinstrument");
    std::filesystem::path match;
    for (const auto& file : files)
    {
        const auto identity = fileIdentity (file);
        if (! identity)
            continue;
        std::string candidate = identity->second;
        if (! wavetable && candidate.size() == 32)
            candidate = candidate.substr (0, 8) + "-" + candidate.substr (8, 4) + "-"
                + candidate.substr (12, 4) + "-" + candidate.substr (16, 4) + "-"
                + candidate.substr (20);
        if (candidate == id)
        {
            match = file;
            break;
        }
    }
    juce::Array<juce::var> inputs;
    if (! match.empty())
    {
        const auto appendHash = [&] (const std::filesystem::path& file)
        {
            const auto hash = solstice::win::sha256File (file);
            if (! hash.status.ok)
                return false;
            auto input = std::make_unique<juce::DynamicObject>();
            input->setProperty ("role", juce::String (
                file.extension().u8string() == ".roliinstrument"
                    ? "instrument" : file.extension().u8string() == ".equatorwavetable"
                    ? "wavetable" : "audio"));
            input->setProperty ("sha256", juce::String (hash.sha256));
            inputs.add (juce::var (input.release()));
            return true;
        };
        if (appendHash (match) && ! wavetable)
        {
            const auto decoded = synth::decodeRoliInstrument (match);
            if (decoded.ok())
            {
                std::unordered_set<std::string> audioFiles;
                for (const auto& region : decoded.value.regions)
                    if (audioFiles.insert (region.sampleFile.generic_u8string()).second)
                        appendHash (region.sampleFile);
            }
        }
    }
    object->setProperty ("inputs", inputs);
    object->setProperty ("available", ! match.empty());
    evidence.add (juce::var (object.release()));
    return evidence;
}

juce::var parameterEvidence (
    const preset::PresetDocument& document, const std::vector<std::string>& fields)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& field : fields)
    {
        const auto value = parameterValue (document, field);
        object->setProperty (
            juce::String (field),
            value != nullptr ? juce::var (juce::String (value->value.value)) : juce::var {});
    }
    return juce::var (object.release());
}

juce::var referenceParameterEvidence (
    const ReferenceReadback& reference, const std::vector<std::string>& fields)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& field : fields)
    {
        const auto found = reference.parameters.find (juce::String (field));
        object->setProperty (juce::String (field),
            found == reference.parameters.end() ? juce::var {} : juce::var (found->second));
    }
    return juce::var (object.release());
}

juce::var routeEvidence (const preset::PresetDocument& document)
{
    juce::Array<juce::var> routes;
    for (const auto& connection : document.connections())
    {
        auto route = std::make_unique<juce::DynamicObject>();
        route->setProperty ("source", juce::String (connection.source));
        route->setProperty ("destination", juce::String (connection.destination));
        route->setProperty ("weight", juce::String (connection.weight.value));
        routes.add (juce::var (route.release()));
    }
    return routes;
}

juce::var readbackRouteEvidence (const ReferenceReadback& readback)
{
    juce::Array<juce::var> routes;
    for (const auto& connection : readback.routes)
    {
        auto route = std::make_unique<juce::DynamicObject>();
        route->setProperty ("source", connection[0]);
        route->setProperty ("destination", connection[1]);
        route->setProperty ("weight", connection[2]);
        routes.add (juce::var (route.release()));
    }
    return routes;
}

juce::var midiEvidence (const std::vector<solstice::host::MidiRenderEvent>& events)
{
    juce::Array<juce::var> midi;
    for (const auto& event : events)
    {
        auto item = std::make_unique<juce::DynamicObject>();
        item->setProperty ("frame", static_cast<int> (event.sampleOffset));
        item->setProperty ("bytes", juce::String::toHexString (
            event.message.getRawData(), event.message.getRawDataSize(), 0));
        midi.add (juce::var (item.release()));
    }
    return midi;
}

juce::var performanceEvidence (const std::array<float, 6>& values)
{
    auto performance = std::make_unique<juce::DynamicObject>();
    constexpr std::array<std::string_view, 6> names {
        "macro1", "macro2", "macro3", "macro4", "macro5", "master"
    };
    for (std::size_t index = 0; index < names.size(); ++index)
        performance->setProperty (
            juce::String (names[index].data(), static_cast<int> (names[index].size())),
            values[index]);
    return juce::var (performance.release());
}

juce::var performanceEvidence (const PerformanceReadback& readback)
{
    auto performance = std::make_unique<juce::DynamicObject>();
    constexpr std::array<std::string_view, 6> names {
        "macro1", "macro2", "macro3", "macro4", "macro5", "master"
    };
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        const auto name = juce::String (
            names[index].data(), static_cast<int> (names[index].size()));
        if (index == names.size() - 1 && ! readback.masterAvailable)
            performance->setProperty (name, juce::var {});
        else
            performance->setProperty (name, readback.values[index]);
    }
    performance->setProperty ("masterAvailable", readback.masterAvailable);
    if (readback.masterAvailable)
    {
        performance->setProperty (
            "masterParameterId", static_cast<std::int64_t> (readback.masterParameterId));
        performance->setProperty (
            "masterParameterName", juce::String (readback.masterParameterName));
    }
    return juce::var (performance.release());
}

std::array<float, 6> performanceValues (
    const std::optional<differential::PerformanceFixture>& fixture)
{
    const differential::PerformanceFixture defaults;
    const auto& values = fixture ? *fixture : defaults;
    return {values.macro1, values.macro2, values.macro3,
            values.macro4, values.macro5, values.master};
}

bool routesMatch (const preset::PresetDocument& document, const ReferenceReadback& readback)
{
    const auto requested = routeEvidence (document);
    const auto actual = readbackRouteEvidence (readback);
    return juce::JSON::toString (requested) == juce::JSON::toString (actual);
}

bool sourceReadbackMatches (const ReferenceReadback& dry, const ReferenceReadback& target)
{
    const auto isEffect = [] (const juce::String& field)
    {
        return field.startsWith ("Effect ");
    };
    const auto dryFields = static_cast<std::size_t> (std::count_if (
        dry.parameters.begin(), dry.parameters.end(),
        [&] (const auto& entry) { return ! isEffect (entry.first); }));
    const auto targetFields = static_cast<std::size_t> (std::count_if (
        target.parameters.begin(), target.parameters.end(),
        [&] (const auto& entry) { return ! isEffect (entry.first); }));
    if (dryFields != targetFields)
        return false;
    for (const auto& [field, value] : dry.parameters)
    {
        if (isEffect (field))
            continue;
        const auto found = target.parameters.find (field);
        if (found == target.parameters.end() || found->second != value)
            return false;
    }
    return dry.routes == target.routes;
}

juce::var emptyCaseEvidence (const differential::DifferentialCase& definition,
                             const ReferencePlugin& reference)
{
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("preset", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("source", juce::String (sourceName (definition.source).data()));
    evidence->setProperty ("assets", juce::Array<juce::var> {});
    evidence->setProperty ("midi", juce::Array<juce::var> {});
    evidence->setProperty ("audio", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("audioFiles", differential::emptyAudioEvidence());
    auto engines = std::make_unique<juce::DynamicObject>();
    auto equator2 = std::make_unique<juce::DynamicObject>();
    equator2->setProperty ("plugin", reference.studioPlayer
        ? "ROLI Studio Player.vst3" : "Equator2.vst3");
    equator2->setProperty ("version", juce::String (reference.version));
    equator2->setProperty ("vst3Sha256", juce::String (reference.hash));
    engines->setProperty ("equator2", juce::var (equator2.release()));
    evidence->setProperty (
        "referenceEngine",
        juce::String (reference.studioPlayer
            ? "ROLI Studio Player.vst3 " : "Equator2.vst3 ")
        + juce::String (reference.version));
    auto solstice = std::make_unique<juce::DynamicObject>();
    static const auto executable = solstice::win::sha256File (
        juce::File::getSpecialLocation (juce::File::currentExecutableFile)
            .getFullPathName().toStdString());
    solstice->setProperty ("runnerSha256",
        juce::String (executable.status.ok ? executable.sha256 : std::string {}));
    engines->setProperty ("solstice", juce::var (solstice.release()));
    evidence->setProperty ("engines", juce::var (engines.release()));
    evidence->setProperty ("requested", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("readback", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("runs", juce::var (std::make_unique<juce::DynamicObject>().release()));
    return juce::var (evidence.release());
}

std::string readbackFailure (
    const preset::PresetDocument& document,
    const differential::DifferentialCase& definition,
    const ReferenceReadback& readback, const PerformanceReadback& performance)
{
    const auto* effectType = parameterValue (document, "Effect 1 Type");
    for (const auto& field : definition.fieldIds)
    {
        if (field == "Master Level")
            continue;
        std::string referenceField = field;
        constexpr std::string_view simpleLeft = "Effect 1 Simple Delay Left ";
        if (effectType != nullptr && effectType->value.value == "5.0"
            && std::string_view (field).substr (0, simpleLeft.size()) == simpleLeft)
            referenceField = "Effect 1 Simple Delay Right " + field.substr (simpleLeft.size());
        else if (effectType != nullptr
                 && ((effectType->value.value == "5.0") || (effectType->value.value == "6.0"))
                 && field == "Effect 1 Delay Left Length")
            referenceField = "Effect 1 Delay Right Length";
        const auto expected = parameterValue (document, referenceField);
        if (expected == nullptr)
            return "The requested preset field is missing: " + field + ".";
        const auto found = readback.parameters.find (juce::String (field));
        if (found == readback.parameters.end())
            return "The readback field is missing: " + field + ".";
        if (found->second.getDoubleValue()
            != doctest::Approx (std::stod (expected->value.value)).epsilon (1e-6))
            return "Readback field " + field + " expected "
                + expected->value.value + " but returned "
                + found->second.toStdString() + ".";
    }
    const auto* leftLength = parameterValue (document, "Effect 1 Delay Left Length");
    const auto* rightLength = parameterValue (document, "Effect 1 Delay Right Length");
    if (effectType != nullptr
        && (effectType->value.value == "5.0" || effectType->value.value == "6.0")
        && leftLength != nullptr && rightLength != nullptr)
    {
        const auto foundLeft = readback.parameters.find ("Effect 1 Delay Left Length");
        const auto foundRight = readback.parameters.find ("Effect 1 Delay Right Length");
        if (foundLeft == readback.parameters.end()
            || foundRight == readback.parameters.end())
            return "Studio Player did not return both linked delay lengths.";
        const auto right = std::stod (rightLength->value.value);
        if (foundLeft->second.getDoubleValue() != doctest::Approx (right).epsilon (1e-6)
            || foundRight->second.getDoubleValue() != doctest::Approx (right).epsilon (1e-6))
            return "Studio Player changed the linked delay lengths from "
                + std::to_string (right) + ".";
    }
    const auto requested = performanceValues (definition.performance);
    for (std::size_t i = 0; i < requested.size(); ++i)
    {
        if (i == requested.size() - 1
            && ! performance.masterAvailable
            && definition.id != "global-master-level")
            continue;
        if (! std::isfinite (performance.values[i])
            || (! (i == requested.size() - 1 && ! performance.masterAvailable)
            && std::abs (requested[i] - performance.values[i]) > 1.0e-5F)
        )
        {
            constexpr std::array<std::string_view, 6> names {
                "Macro 1", "Macro 2", "Macro 3", "Macro 4",
                "Macro 5", "Volume"
            };
            return "Live " + std::string (names[i]) + " expected "
                + std::to_string (requested[i]) + " but returned "
                + std::to_string (performance.values[i]) + ".";
        }
    }
    if (definition.id == "global-master-level")
    {
        if (! performance.masterAvailable)
            return "ROLI Studio Player Volume is unavailable.";
        if (performance.masterParameterId != 1335647034
            || performance.masterParameterName != "Volume")
            return "ROLI Studio Player Volume identity expected 1335647034 but returned "
                + std::to_string (performance.masterParameterId)
                + " (" + performance.masterParameterName + ").";
    }
    if (! routesMatch (document, readback))
        return "Readback routes expected "
            + juce::JSON::toString (routeEvidence (document)).toStdString()
            + " but returned "
            + juce::JSON::toString (readbackRouteEvidence (readback)).toStdString()
            + ".";
    return {};
}

bool readbackMatches (const preset::PresetDocument& document,
                      const differential::DifferentialCase& definition,
                      const ReferenceReadback& readback, const PerformanceReadback& performance)
{
    return readbackFailure (document, definition, readback, performance).empty();
}

ValueResult<BuiltPreset> buildCampaignPreset (
    const differential::DifferentialCase& definition);

RenderBatch renderReferenceBatch (
    const ReferencePlugin& plugin, const preset::PresetDocument& document,
    const differential::DifferentialCase& definition,
    const std::vector<solstice::host::MidiRenderEvent>& events,
    ReferenceReadback& firstReadback,
    PerformanceReadback& performanceReadback, std::size_t repeats, std::string& error,
    bool& readbacksMatch, std::string* readbackError = nullptr,
    const std::filesystem::path& runDirectory = {})
{
    RenderBatch batch;
    for (std::size_t run = 0; run < repeats; ++run)
    {
        const auto repeatNumber = run + 1;
        referenceStage (definition.id, repeatNumber, "load", "start");
        auto loaded = plugin.studioPlayer
            ? HostSession::load (plugin.plugin)
            : HostSession::loadEquator2Reference (plugin.plugin);
        if (! loaded.ok())
        {
            referenceStage (
                definition.id, repeatNumber, "load", "blocked", loaded.error);
            error = loaded.error;
            return batch;
        }
        referenceStage (definition.id, repeatNumber, "load", "complete");
        ReferenceTeardown teardown (
            loaded.session, definition.id, repeatNumber);

        const bool chorusNoise = definition.effect == differential::CaseEffect::Chorus
            && definition.source == differential::CaseSource::PinkNoise;
        const bool primeSource = referenceSourceNeedsPrime (definition.source) || chorusNoise;
        // Equator2 streams Sampler audio from disk. A render that goes faster than
        // the audio plays can end a note before its release ends.
        const bool streamsSamples = definition.source == differential::CaseSource::Sampler;
        referenceStage (definition.id, repeatNumber, "state", "start");
        if (primeSource)
            solstice::host::makeHostSessionEngine (*loaded.session)->reset();
        const auto slot = definition.sourceFixture ? definition.sourceFixture->slot : 1;
        auto readback = plugin.studioPlayer
            ? applyStudioPlayerPreset (*loaded.session, document)
            : applyReferencePreset (*loaded.session, document, slot);
        if (! readback.ok())
        {
            referenceStage (
                definition.id, repeatNumber, "state", "blocked", readback.error);
            error = readback.error;
            return batch;
        }
        const auto pluginName = plugin.studioPlayer
            ? std::string_view {"ROLI Studio Player.vst3"}
            : std::string_view {"Equator2.vst3"};
        auto appliedPerformance = applyPerformance (
            *loaded.session, definition.performance, pluginName,
            plugin.studioPlayer);
        if (! appliedPerformance.ok())
        {
            referenceStage (
                definition.id, repeatNumber, "state", "blocked",
                appliedPerformance.error);
            error = appliedPerformance.error;
            return batch;
        }
        referenceStage (definition.id, repeatNumber, "state", "complete");
        if (primeSource)
        {
            referenceStage (
                definition.id, repeatNumber, "state", "start", "prime");
            const auto preroll = loaded.session->renderMidi ({}, blockSize);
            if (! preroll.ok())
            {
                referenceStage (
                    definition.id, repeatNumber, "state", "blocked",
                    preroll.error);
                error = preroll.error;
                return batch;
            }
            referenceStage (definition.id, repeatNumber, "state", "prime");
            const auto primed = plugin.studioPlayer
                ? applyStudioPlayerPreset (*loaded.session, document)
                : applyReferencePreset (*loaded.session, document, slot);
            if (! primed.ok())
            {
                referenceStage (
                    definition.id, repeatNumber, "state", "blocked", primed.error);
                error = primed.error;
                return batch;
            }
            const auto primedPerformance = applyPerformance (
                *loaded.session, definition.performance, pluginName,
                plugin.studioPlayer);
            if (! primedPerformance.ok())
            {
                referenceStage (
                    definition.id, repeatNumber, "state", "blocked",
                    primedPerformance.error);
                error = primedPerformance.error;
                return batch;
            }
            readback = primed;
            appliedPerformance = primedPerformance;
            referenceStage (
                definition.id, repeatNumber, "state", "complete", "prime");
        }
        referenceStage (definition.id, repeatNumber, "readback", "start");
        const auto failure = readbackFailure (
            document, definition, *readback.value, *appliedPerformance.value);
        readbacksMatch = readbacksMatch && failure.empty();
        if (! failure.empty() && readbackError != nullptr && readbackError->empty())
        {
            *readbackError = std::string (pluginName) + " repeat "
                + std::to_string (run + 1) + ": " + failure;
        }
        referenceStage (
            definition.id, repeatNumber, "readback",
            failure.empty() ? "complete" : "blocked", failure);
        solstice::host::RenderResult readyPrefix;
        bool haveReadyPrefix = false;
        if (primeSource && referenceReadinessCanSound (definition) && failure.empty())
        {
            constexpr std::size_t readinessFrames = 32768;
            std::vector<solstice::host::MidiRenderEvent> readinessEvents;
            std::copy_if (
                events.begin(), events.end(), std::back_inserter (readinessEvents),
                [] (const auto& event) { return event.sampleOffset < readinessFrames; });
            bool audible = false;
            std::string readinessError;
            const bool primeGranularBank = definition.sourceFixture
                && definition.source == differential::CaseSource::Granular;
            const std::vector<solstice::host::MidiRenderEvent> noEvents;
            const auto deadline =
                std::chrono::steady_clock::now() + referenceSampleReadinessTimeout;
            // A silent note advances the Granular random streams. A fixed 25-second
            // prime sometimes completed only 14 to 17 reloads and lost the first note.
            constexpr std::size_t granularBankReloads = 18;
            std::size_t attempt = 0;
            do
            {
                const bool priming = primeGranularBank && attempt < granularBankReloads;
                const auto stage = priming ? "bank-prime" : "sample-readiness";
                solstice::host::pumpMessages (250);
                auto readiness = renderReferenceTimeline (
                    *loaded.session, priming ? noEvents : readinessEvents,
                    readinessFrames, definition.id, repeatNumber, stage);
                if (! readiness.ok())
                {
                    readinessError = readiness.error;
                    break;
                }
                constexpr std::size_t channelCount = 2;
                constexpr std::size_t sustainedStart = 20480;
                constexpr std::size_t sustainedEnd = 28672;
                audible = ! priming && std::any_of (
                    readiness.interleavedSamples.begin()
                        + sustainedStart * channelCount,
                    readiness.interleavedSamples.begin()
                        + sustainedEnd * channelCount,
                    [] (const float sample)
                    {
                        return std::abs (sample) > differential::silenceFloor;
                    });
                if (audible
                    && (definition.source == differential::CaseSource::Wavetable || chorusNoise))
                {
                    for (std::size_t start = 8192;
                         start < sustainedEnd && audible; start += 1024)
                    {
                        audible = std::any_of (
                            readiness.interleavedSamples.begin()
                                + start * channelCount,
                            readiness.interleavedSamples.begin()
                                + (start + 1024) * channelCount,
                            [] (const float sample)
                            {
                                return std::abs (sample) > differential::silenceFloor;
                            });
                    }
                }
                if (audible)
                {
                    readyPrefix = std::move (readiness);
                    haveReadyPrefix = true;
                    break;
                }
                if (primeGranularBank && ! priming)
                {
                    if (! runDirectory.empty())
                        writeFloatWav (runDirectory / "failed-prefixes" / exportFileName (definition.id)
                                           / ("repeat-" + std::to_string (repeatNumber) + ".wav"),
                                       readiness, 0, readinessFrames);
                    readinessError = "The first Granular note had a silent readiness window. Retry with a fresh reference instance.";
                    break;
                }
                referenceStage (
                    definition.id, repeatNumber, stage,
                    "poll", "attempt " + std::to_string (++attempt));
                referenceStage (
                    definition.id, repeatNumber, "state", "start", "readiness-retry");
                solstice::host::makeHostSessionEngine (*loaded.session)->reset();
                const auto firstBlock = loaded.session->renderMidi ({}, blockSize);
                if (! firstBlock.ok())
                {
                    readinessError = firstBlock.error;
                    referenceStage (
                        definition.id, repeatNumber, "state", "blocked",
                        readinessError);
                    break;
                }
                if (! plugin.studioPlayer && sampleSourceNeedsPrime (definition.source))
                {
                    // When the same preset state is applied again, a cold Equator2
                    // sample bank stayed silent for 30 seconds. A different preset
                    // first makes Equator2 load the bank again.
                    const auto neutral = buildCampaignPreset (differential::anchorCase());
                    const auto cleared = neutral.ok()
                        ? applyReferencePreset (*loaded.session, *neutral.value->document)
                        : ValueResult<ReferenceReadback> {{}, neutral.error};
                    if (! cleared.ok())
                    {
                        readinessError = cleared.error;
                        referenceStage (
                            definition.id, repeatNumber, "state", "blocked",
                            readinessError);
                        break;
                    }
                }
                readback = plugin.studioPlayer
                    ? applyStudioPlayerPreset (*loaded.session, document)
                    : applyReferencePreset (*loaded.session, document, slot);
                if (! readback.ok())
                {
                    readinessError = readback.error;
                    referenceStage (
                        definition.id, repeatNumber, "state", "blocked",
                        readinessError);
                    break;
                }
                appliedPerformance = applyPerformance (
                    *loaded.session, definition.performance, pluginName,
                    plugin.studioPlayer);
                if (! appliedPerformance.ok())
                {
                    readinessError = appliedPerformance.error;
                    referenceStage (
                        definition.id, repeatNumber, "state", "blocked",
                        readinessError);
                    break;
                }
                referenceStage (
                    definition.id, repeatNumber, "state",
                    "complete", "readiness-retry");
            } while (std::chrono::steady_clock::now() < deadline);
            if (! audible)
            {
                if (primeGranularBank && readinessError.empty())
                    readinessError = "The Granular bank timed out before the first MIDI note.";
                const auto message = readinessError.empty()
                    ? "The primed reference sample bank is silent after "
                        + std::to_string (
                            referenceSampleReadinessTimeout.count()) + " seconds."
                    : readinessError;
                referenceStage (
                    definition.id, repeatNumber, "sample-readiness",
                    "blocked", message);
                error = message;
                return batch;
            }
        }
        if (run == 0)
        {
            firstReadback = std::move (*readback.value);
            performanceReadback = *appliedPerformance.value;
        }
        batch.performance.push_back (*appliedPerformance.value);
        auto renderEvents = events;
        auto remainingFrames = renderFrames;
        if (haveReadyPrefix)
        {
            constexpr std::size_t prefixFrames = 32768;
            renderEvents.erase (
                std::remove_if (
                    renderEvents.begin(), renderEvents.end(),
                    [] (const auto& event)
                    {
                        return event.sampleOffset < prefixFrames;
                    }),
                renderEvents.end());
            for (auto& event : renderEvents)
                event.sampleOffset -= prefixFrames;
            remainingFrames -= prefixFrames;
        }
        auto rendered = renderReferenceTimeline (
            *loaded.session, renderEvents, remainingFrames,
            definition.id, repeatNumber, "render", streamsSamples);
        if (! rendered.ok())
        {
            referenceStage (
                definition.id, repeatNumber, "render", "blocked", rendered.error);
            error = rendered.error;
            return batch;
        }
        if (haveReadyPrefix)
        {
            readyPrefix.interleavedSamples.insert (
                readyPrefix.interleavedSamples.end(),
                rendered.interleavedSamples.begin(),
                rendered.interleavedSamples.end());
            readyPrefix.frames += rendered.frames;
            rendered = std::move (readyPrefix);
        }
        batch.renders.push_back (std::move (rendered));
        batch.latency.push_back (loaded.session->latencyFrames());
        batch.hash.push_back (hashRender (batch.renders.back()));
    }
    return batch;
}

RenderResult renderRack (const synth::EffectRackConfig& config, RenderResult input, float postGain)
{
    synth::EffectRack rack (config, input.sampleRate);
    synth::StereoBlock fx1, fx2;
    for (std::size_t start = 0; start < input.frames; start += blockSize)
    {
        const auto count = std::min (blockSize, input.frames - start);
        fx2 = {};
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            fx1.left[frame] = input.interleavedSamples[(start + frame) * 2] / postGain;
            fx1.right[frame] = input.interleavedSamples[(start + frame) * 2 + 1] / postGain;
        }
        rack.processBlock (
            fx1.left.data(), fx1.right.data(), fx2.left.data(), fx2.right.data(), count, beatsPerMinute);
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            input.interleavedSamples[(start + frame) * 2]
                = postGain * (fx1.left[frame] + fx2.left[frame]);
            input.interleavedSamples[(start + frame) * 2 + 1]
                = postGain * (fx1.right[frame] + fx2.right[frame]);
        }
    }
    return input;
}

RenderResult renderRackBeforePostGain (
    const synth::EffectRackConfig& config, RenderResult input)
{
    synth::EffectRack rack (config, input.sampleRate);
    const bool mixed = config.routing == synth::EffectRouting::Mixed
        || config.routing == synth::EffectRouting::MixedFeedback;
    synth::StereoBlock fx1, fx2;
    for (std::size_t start = 0; start < input.frames; start += blockSize)
    {
        const auto count = std::min (blockSize, input.frames - start);
        fx2 = {};
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            fx1.left[frame] = input.interleavedSamples[(start + frame) * 2];
            fx1.right[frame] = input.interleavedSamples[(start + frame) * 2 + 1];
        }
        rack.processBlock (
            fx1.left.data(), fx1.right.data(), fx2.left.data(), fx2.right.data(), count,
            beatsPerMinute);
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            input.interleavedSamples[(start + frame) * 2]
                = mixed ? fx2.left[frame] : fx1.left[frame];
            input.interleavedSamples[(start + frame) * 2 + 1]
                = mixed ? fx2.right[frame] : fx1.right[frame];
        }
    }
    return input;
}

double batchResidualRms (const RenderBatch& left, const RenderBatch& right)
{
    REQUIRE(left.renders.size() == right.renders.size());
    REQUIRE(left.latency.size() == left.renders.size());
    REQUIRE(right.latency.size() == right.renders.size());
    double maximum = 0.0;
    for (std::size_t run = 0; run < left.renders.size(); ++run)
    {
        const auto residual = differential::alignedResidualRms (
            left.renders[run], right.renders[run], left.latency[run], right.latency[run],
            preRollFrames, frames);
        REQUIRE(residual);
        maximum = std::max (maximum, *residual);
    }
    return maximum;
}

double repeatResidualRms (const RenderBatch& batch)
{
    REQUIRE(batch.renders.size() >= 2);
    double maximum = 0.0;
    for (std::size_t run = 1; run < batch.renders.size(); ++run)
    {
        const auto residual = differential::alignedResidualRms (
            batch.renders[0], batch.renders[run], batch.latency[0], batch.latency[run],
            preRollFrames, frames);
        REQUIRE(residual);
        maximum = std::max (maximum, *residual);
    }
    return maximum;
}

juce::var runEvidence (const RenderBatch& batch)
{
    juce::Array<juce::var> runs;
    for (std::size_t run = 0; run < batch.renders.size(); ++run)
    {
        auto item = std::make_unique<juce::DynamicObject>();
        item->setProperty ("audioSha256", juce::String (batch.hash[run]));
        item->setProperty ("ok", batch.renders[run].ok() && ! batch.hash[run].empty());
        if (batch.performance.size() == batch.renders.size())
            item->setProperty (
                "performance", performanceEvidence (batch.performance[run]));
        if (batch.latency[run] >= 0)
            item->setProperty ("latencyFrames", batch.latency[run]);
        runs.add (juce::var (item.release()));
    }
    return runs;
}

juce::var protocolEvidence (std::size_t repeats)
{
    auto audio = std::make_unique<juce::DynamicObject>();
    audio->setProperty ("sampleRate", static_cast<int> (renderRate));
    audio->setProperty ("blockSize", static_cast<int> (blockSize));
    audio->setProperty ("frames", static_cast<int> (frames));
    audio->setProperty ("renderFrames", static_cast<int> (renderFrames));
    audio->setProperty ("channels", 2);
    audio->setProperty ("preRollFrames", static_cast<int> (preRollFrames));
    audio->setProperty ("setupFrame", static_cast<int> (differential::mpeSetupFrame));
    audio->setProperty ("mpeZone", "lower-15");
    audio->setProperty ("mpeMemberBendSemitones", differential::mpeMemberBend);
    audio->setProperty ("mpeMasterBendSemitones", differential::mpeMasterBend);
    audio->setProperty ("beatsPerMinute", beatsPerMinute);
    audio->setProperty ("timeSignature", "4/4");
    audio->setProperty ("transport", "stopped");
    audio->setProperty ("freshInstancePerRender", true);
    audio->setProperty ("referenceModulePolicy", "keep-loaded");
    audio->setProperty ("repeatsPerEngine", static_cast<int> (repeats));
    audio->setProperty ("analysisFrames", static_cast<int> (differential::analysisFrames));
    audio->setProperty ("octaveBands", static_cast<int> (differential::bandCount));
    audio->setProperty ("onsetHopFrames", static_cast<int> (differential::onsetHop));
    audio->setProperty ("silenceFloor", differential::silenceFloor);
    audio->setProperty ("softWindowStart", static_cast<int> (soft.begin));
    audio->setProperty ("softWindowEnd", static_cast<int> (soft.end));
    audio->setProperty ("loudWindowStart", static_cast<int> (loud.begin));
    audio->setProperty ("loudWindowEnd", static_cast<int> (loud.end));
    return juce::var (audio.release());
}

constexpr std::array<std::string_view, 42> foundationCaseIds {{
    "source-wavetable-digital",
    "source-sampler-nylon-guitar",
    "source-noise-white",
    "pink-noise-dry-strike",
    "source-noise-crackle",
    "source-granular-textures",
    "filter-lp12",
    "filter-lp24",
    "filter-bp",
    "filter-notch",
    "filter-hp12",
    "filter-hp24",
    "filter-comb",
    "filter-sv-lp12",
    "filter-sv-bp12",
    "filter-sv-hp12",
    "filter-sv-lp24",
    "filter-sv-bp24",
    "filter-sv-hp24",
    "filter-saturation",
    "filter-wavefolder",
    "routing-direct-dry",
    "routing-filter-1-dry",
    "routing-filter-2-dry",
    "routing-fx1-parallel",
    "routing-fx2-parallel",
    "routing-fx1-to-fx2-mixed",
    "effect-bitcrusher",
    "effect-simple-distortion",
    "effect-equalizer",
    "effect-filter",
    "effect-utility-gain",
    "modulation-amp-envelope-output",
    "modulation-macro-1",
    "modulation-macro-2",
    "modulation-macro-3",
    "modulation-macro-4",
    "modulation-macro-5",
    "mpe-strike-amp-envelope",
    "mpe-glide-source-pitch",
    "global-preset-level",
    "global-master-level"
}};

template <std::size_t N>
std::vector<differential::DifferentialCase> selectedOrderedManifest (
    const std::vector<differential::DifferentialCase>& catalog,
    const std::array<std::string_view, N>& ids)
{
    std::vector<differential::DifferentialCase> selected;
    selected.reserve (N);
    for (const auto id : ids)
    {
        std::vector<differential::DifferentialCase> matches;
        std::copy_if (catalog.begin(), catalog.end(), std::back_inserter (matches),
            [id] (const auto& item) { return item.id == id; });
        if (matches.size() != 1)
            throw std::runtime_error (
                "Differential selection needs one catalog entry for "
                + std::string (id) + ".");
        selected.push_back (std::move (matches.front()));
    }
    return selected;
}

bool selectedCase (
    const differential::DifferentialCase& definition, const juce::String& filter)
{
    const juce::String exact (
        std::getenv ("SOLSTICE_DIFFERENTIAL_EXACT_FILTER")
            ? std::getenv ("SOLSTICE_DIFFERENTIAL_EXACT_FILTER") : "");
    if (exact == "1")
        return filter.isEmpty()
            || juce::String (definition.id).equalsIgnoreCase (filter);
    return filter.isEmpty()
        || juce::String (definition.id).containsIgnoreCase (filter)
        || juce::String (familyName (definition.family).data()).containsIgnoreCase (filter);
}

std::vector<differential::DifferentialCase> selectedChorusManifest()
{
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Chorus")
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::Chorus;
        definition.fieldIds = {item.field};
        definition.parameters = {{item.field, item.value}};
        selected.push_back (std::move (definition));
    }
    return selected;
}

std::vector<differential::DifferentialCase> selectedRoomReverbManifest()
{
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Room Reverb")
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::RoomReverb;
        definition.fieldIds = {item.field};
        definition.parameters = {{item.field, item.value}};
        selected.push_back (std::move (definition));
    }
    return selected;
}

std::vector<differential::DifferentialCase> selectedModelDistortionManifest()
{
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Model Dist")
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::ModelDistortion;
        definition.fieldIds = {item.field};
        definition.parameters = {{item.field, item.value}};
        selected.push_back (std::move (definition));
    }
    return selected;
}

std::vector<differential::DifferentialCase> selectedFlangerManifest()
{
    const std::map<std::string, std::string> controls {
        {"Flanger/slot-1/Effect 1 Flanger Rate/1",
         "Flanger/slot-1/Effect 1 Flanger Rate/0"},
        {"Flanger/slot-1/Effect 1 Flanger Depth/1",
         "Flanger/slot-1/Effect 1 Flanger Depth/0"},
        {"Flanger/slot-1/Effect 1 Flanger Position/1",
         "Flanger/slot-1/Effect 1 Flanger Position/0"},
        {"Flanger/slot-1/Effect 1 Flanger Feedback/1",
         "Flanger/slot-1/Effect 1 Flanger Feedback/0"},
        {"Flanger/slot-1/Effect 1 Flanger Stereo Width/1",
         "Flanger/slot-1/Effect 1 Flanger Stereo Width/0"},
        {"Flanger/slot-1/Effect 1 Flanger Phase/0.5",
         "Flanger/slot-1/Effect 1 Flanger Phase/0"},
        {"Flanger/slot-1/Effect 1 Flanger Mode/1",
         "Flanger/slot-1/Effect 1 Flanger Mode/0"},
        {"Flanger/slot-1/Effect 1 Flanger Dry / Wet/1",
         "Flanger/slot-1/Effect 1 Flanger Dry / Wet/0"}};
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Flanger")
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::Flanger;
        std::set<std::string> fields {
            item.field, "Effect 1 Type", "Effect 1 Enabled",
            "Effects Bypass", "Effect Routing Type"};
        definition.fieldIds.assign (fields.begin(), fields.end());
        definition.parameters = {{item.field, item.value}};
        if (const auto control = controls.find (definition.id); control != controls.end())
            definition.controlCaseId = control->second;
        selected.push_back (std::move (definition));
    }
    return selected;
}

std::string utilityControlId (const differential::EffectCase& item)
{
    const auto control = [&] (const char* value)
    {
        return item.family + "/slot-1/" + item.field + "/" + value;
    };
    if (item.field == "Effect 1 Utility Gain")
        return item.value == "0.5" ? "" : control ("0.5");
    if (item.field == "Effect 1 Utility Pan")
        return item.value == "0" ? "" : control ("0");
    if (item.field == "Effect 1 Utility Width")
        return item.value == "0.5" ? "" : control ("0.5");
    if (item.field == "Effect 1 Utility Phase Shift L"
        || item.field == "Effect 1 Utility Phase Shift R")
        return item.value == "0" ? "" : control ("0");
    if (item.field == "Effect 1 Utility Output Config")
        return item.value == "0" ? "" : control ("0");
    return {};
}

std::vector<differential::DifferentialCase> selectedUtilityGainManifest (const juce::String& filter)
{
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    const auto selectedGroup = [&] (const differential::EffectCase& item)
    {
        if (filter.equalsIgnoreCase ("utility gain"))
            return true;
        if (filter.equalsIgnoreCase ("utility gain gain"))
            return item.field == "Effect 1 Type"
                || item.field == "Effect 1 Utility Gain";
        if (filter.equalsIgnoreCase ("utility gain pan"))
            return item.field == "Effect 1 Utility Pan";
        if (filter.equalsIgnoreCase ("utility gain width"))
            return item.field == "Effect 1 Utility Width";
        if (filter.equalsIgnoreCase ("utility gain phase"))
            return item.field.find ("Phase Shift") != std::string::npos;
        if (filter.equalsIgnoreCase ("utility gain output"))
            return item.field == "Effect 1 Utility Output Config";
        return false;
    };
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Utility Gain" || ! selectedGroup (item))
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::UtilityGain;
        definition.fieldIds = {item.field};
        if (item.field != "Effect 1 Type")
            definition.fieldIds.push_back ("Effect 1 Type");
        definition.parameters = {{item.field, item.value}};
        definition.controlCaseId = utilityControlId (item);
        selected.push_back (std::move (definition));
    }
    REQUIRE_FALSE(selected.empty());
    return selected;
}

std::vector<differential::DifferentialCase> selectedPhaserManifest();

std::vector<differential::DifferentialCase> selectedManifest (
    const juce::String& filter)
{
    if (filter.startsWithIgnoreCase ("source-matrix"))
    {
        auto cases = differential::sourceCases (juce::File (SOLSTICE_SOURCE_DIR));
        cases.erase (std::remove_if (cases.begin(), cases.end(),
            [&] (const auto& item) { return ! selectedCase (item, filter); }), cases.end());
        const auto* count = std::getenv ("SOLSTICE_DIFFERENTIAL_MAX_CASES");
        if (count != nullptr && *count != '\0')
        {
            char* end = nullptr;
            const auto parsed = std::strtoull (count, &end, 10);
            if (end != count && *end == '\0' && parsed > 0 && parsed < cases.size())
                cases.resize (static_cast<std::size_t> (parsed));
        }
        return cases;
    }
    if (filter.equalsIgnoreCase ("chorus"))
        return selectedChorusManifest();
    if (filter.equalsIgnoreCase ("musical"))
        return differential::musicalManifest();
    if (filter.equalsIgnoreCase ("room reverb"))
        return selectedRoomReverbManifest();
    if (filter.equalsIgnoreCase ("model dist"))
        return selectedModelDistortionManifest();
    if (filter.equalsIgnoreCase ("flanger"))
        return selectedFlangerManifest();
    if (filter.equalsIgnoreCase ("phaser"))
        return selectedPhaserManifest();
    if (filter.equalsIgnoreCase ("modulation-amp-envelope-attack-slope"))
    {
        constexpr std::array<std::string_view, 2> ids {{
            "modulation-amp-envelope-output",
            "modulation-amp-envelope-attack-slope"}};
        return selectedOrderedManifest (differential::differentialManifest(), ids);
    }
    if (filter.isEmpty())
        return selectedOrderedManifest (
            differential::differentialManifest(), foundationCaseIds);
    if (filter.startsWithIgnoreCase ("utility gain"))
        return selectedUtilityGainManifest (filter);
    auto phaser = selectedPhaserManifest();
    std::vector<differential::DifferentialCase> selectedPhaser;
    std::copy_if (
        phaser.begin(), phaser.end(), std::back_inserter (selectedPhaser),
        [&] (const auto& item) { return selectedCase (item, filter); });
    if (! selectedPhaser.empty())
        return selectedPhaser;
    auto flanger = selectedFlangerManifest();
    std::vector<differential::DifferentialCase> selectedFlanger;
    std::copy_if (
        flanger.begin(), flanger.end(), std::back_inserter (selectedFlanger),
        [&] (const auto& item) { return selectedCase (item, filter); });
    if (! selectedFlanger.empty())
        return selectedFlanger;
    std::vector<differential::DifferentialCase> selected;
    std::copy_if (differential::differentialManifest().begin(),
                  differential::differentialManifest().end(),
                  std::back_inserter (selected),
                  [&] (const auto& item) { return selectedCase (item, filter); });
    return selected;
}

std::vector<differential::DifferentialCase> selectedPhaserManifest()
{
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    std::vector<differential::DifferentialCase> selected;
    for (const auto& item : differential::effectCases (root))
    {
        if (item.family != "Phaser")
            continue;
        differential::DifferentialCase definition;
        definition.id = item.id();
        definition.family = differential::CaseFamily::Effects;
        definition.source = differential::CaseSource::PinkNoise;
        definition.effect = differential::CaseEffect::Phaser;
        definition.fieldIds = {item.field};
        definition.parameters = {
            {item.field, item.value}};
        for (const auto& [field, value] : item.context)
        {
            definition.fieldIds.push_back (field);
            definition.parameters.push_back ({field, value});
        }
        const auto activePair = [&] (const char* field, const char* value,
                                    const char* controlValue)
        {
            if (item.field == field && item.value == value)
                definition.controlCaseId =
                    "Phaser/slot-1/" + std::string (field) + "/" + controlValue;
        };
        activePair ("Effect 1 Phaser Pitch", "1", "0");
        activePair ("Effect 1 Phaser Resonance", "1", "0");
        activePair ("Effect 1 Phaser Depth", "1", "0");
        activePair ("Effect 1 Phaser Rate", "1", "0");
        activePair ("Effect 1 Phaser Phase Offset", "0.5", "0");
        activePair ("Effect 1 Phaser Dry / Wet", "1", "0");
        activePair ("Effect 1 Phaser Sync", "0", "1");
        activePair ("Effect 1 Phaser Feedback", "1", "0");
        activePair ("Effect 1 Phaser Stages", "3", "0");
        selected.push_back (std::move (definition));
    }
    return selected;
}

std::map<std::string, std::pair<std::string, std::string>> frozenPhaserIdentities (
    const juce::File& root)
{
    std::map<std::string, std::pair<std::string, std::string>> result;
    juce::StringArray lines;
    lines.addLines (root.getChildFile (
        "test-data/equator2-2.0.11/evidence/equator2-differential-effects/"
        "equator2-effect-fixtures.jsonl").loadFileAsString());
    for (const auto& line : lines)
    {
        if (line.trim().isEmpty())
            continue;
        const auto row = juce::JSON::parse (line);
        const auto id = row["case"].toString().toStdString();
        if (! juce::String (id).startsWith ("Phaser/"))
            continue;
        result.emplace (
            id, std::pair {
                row["presetUuid"].toString().toStdString(),
                row["presetSha256"].toString().toStdString()});
    }
    return result;
}

bool studioPlayerReference (const differential::DifferentialCase& definition)
{
    return definition.id == "global-master-level";
}

std::shared_ptr<const preset::PresetDocument> buildEffectPreset (
    std::shared_ptr<const preset::PresetDocument> document, const differential::EffectCase& item)
{
    std::string error;
    const auto commit = [&] (preset::PlanResult plan)
    {
        document = applyPlan (*document, std::move (plan), error);
        REQUIRE_MESSAGE(document, error);
    };
    const auto set = [&] (const std::string& field, const std::string& token)
    {
        document = updateParameter (document, {field, token}, error);
        REQUIRE_MESSAGE(document, error);
    };
    const auto route = [&] (const differential::RouteEdit& edit)
    {
        document = addRoute (document, edit, error);
        REQUIRE_MESSAGE(document, error);
    };

    const auto caseHash = solstice::win::sha256Bytes (item.id());
    REQUIRE_MESSAGE(caseHash.status.ok, caseHash.status.message);
    const auto caseUuid = juce::String (caseHash.sha256.substr (0, 32)).toLowerCase().toStdString();
    const auto& record = document->uuid();
    commit ({{document->revision(), {{record.valueSpan.start, record.valueSpan.end,
                                      caseUuid, "uuid", record.value}}}, {}});
    const std::string bus = item.field == "Output to Dry Mixer Gain" ? "Dry"
        : item.slot > 6 || item.field == "Output to FX 2 Mixer Gain" ? "FX 2" : "FX 1";
    set ("Source 1 to Dry Mixer Gain", "0");
    set ("Source 1 to " + bus + " Mixer Gain", "1");
    set ("Source 1 Noise Width", "0.5");
    commit (preset::planModMatrixRemove (*document, 1));
    route ({"Amp Envelope:0", "Output Mixer Gain:" + std::to_string (
        bus == "Dry" ? 2 : bus == "FX 2" ? 1 : 0), "1"});
    commit (preset::planEffectType (*document, item.slot, item.type));
    if (item.context.count ("Effect 7 Utility Gain") != 0)
        commit (preset::planEffectType (*document, 7, preset::EffectType::UtilityGain));
    for (const auto& [field, token] : item.context)
        set (field, token);
    if (item.field == "Effect Modulation Mode")
        route ({"Strike 1:0", "Effect 1:118", "0.5"});

    if (item.field == "Effect " + std::to_string (item.slot) + " Type")
        return document;
    if (item.field.find (" EQ Type ") != std::string::npos)
    {
        // Equator2 reads these fields but does not export them for EQ.
        const auto anchor = document->parameters().back().span.end;
        commit ({{document->revision(), {{anchor, anchor, "\r\n  <PARAM id=\"" + item.field
            + "\" value=\"" + item.value + "\"/>", item.field, ""}}}, {}});
    }
    else
        set (item.field, item.value);
    return document;
}

ValueResult<BuiltPreset> buildChorusPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.size() != 1 || definition.fieldIds.size() != 1)
        return {{}, "A Chorus campaign case needs one field and one value."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Chorus campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& edit = definition.parameters.front();
    const auto document = buildEffectPreset (
        base.value->document,
        {"Chorus", edit.id, edit.value, 1, preset::EffectType::Chorus});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildRoomReverbPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.size() != 1 || definition.fieldIds.size() != 1)
        return {{}, "A Room Reverb campaign case needs one field and one value."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Room Reverb campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& edit = definition.parameters.front();
    const auto document = buildEffectPreset (
        base.value->document,
        {"Room Reverb", edit.id, edit.value, 1, preset::EffectType::RoomReverb});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildModelDistortionPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.size() != 1 || definition.fieldIds.size() != 1)
        return {{}, "A Model Distortion campaign case needs one field and one value."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Model Distortion campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& edit = definition.parameters.front();
    const auto document = buildEffectPreset (
        base.value->document,
        {"Model Dist", edit.id, edit.value, 1, preset::EffectType::ModelDist});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildFlangerPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.size() != 1 || definition.fieldIds.empty())
        return {{}, "A Flanger campaign case needs one field and one value."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Flanger campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& edit = definition.parameters.front();
    const auto document = buildEffectPreset (
        base.value->document,
        {"Flanger", edit.id, edit.value, 1, preset::EffectType::Flanger});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildUtilityGainPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.size() != 1)
        return {{}, "A Utility Gain campaign case needs one field and one value."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Utility Gain campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& edit = definition.parameters.front();
    const auto document = buildEffectPreset (
        base.value->document,
        {"Utility Gain", edit.id, edit.value, 1, preset::EffectType::UtilityGain});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildPhaserPreset (
    const differential::DifferentialCase& definition)
{
    if (definition.parameters.empty() || definition.fieldIds.empty()
        || definition.parameters.size() != definition.fieldIds.size())
        return {{}, "A Phaser campaign case needs matching fields and values."};
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    if (pink == manifest.end())
        return {{}, "The Phaser campaign base is missing."};
    const auto base = buildPreset (*pink);
    if (! base.ok())
        return base;
    const auto& field = definition.fieldIds.front();
    const auto edit = std::find_if (
        definition.parameters.begin(), definition.parameters.end(),
        [&] (const auto& item) { return item.id == field; });
    if (edit == definition.parameters.end())
        return {{}, "The Phaser campaign case has no tested value."};
    differential::Values context;
    for (const auto& item : definition.parameters)
        if (item.id != field)
            context[item.id] = item.value;
    const auto document = buildEffectPreset (
        base.value->document,
        {"Phaser", edit->id, edit->value, 1, preset::EffectType::Phaser, context});
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

ValueResult<BuiltPreset> buildCampaignPreset (
    const differential::DifferentialCase& definition)
{
    const bool fm = definition.id.rfind ("modulation-398-group-fm-zero-", 0) == 0;
    if (fm || definition.id.rfind ("modulation-398-slot-chorus-width-", 0) == 0)
    {
        const auto built = buildPreset (definition);
        const auto* expected = fm
            ? "03B261DE60FB94CAC05FD38C92DBEEB550DD6DDA023DB39CCB823D0C3E6ACD19"
            : "C6EB9B3BE90F91C1AE6B245FD44C75695FC19282424EBADC502CE2562A9A6ADE";
        if (built.ok() && built.value->hash != expected)
            return {{}, "The #398 route fixture hash changed."};
        return built;
    }
    if (definition.effect == differential::CaseEffect::Chorus)
        return buildChorusPreset (definition);
    if (definition.effect == differential::CaseEffect::RoomReverb)
        return buildRoomReverbPreset (definition);
    if (definition.effect == differential::CaseEffect::ModelDistortion)
        return buildModelDistortionPreset (definition);
    if (definition.effect == differential::CaseEffect::Flanger)
        return buildFlangerPreset (definition);
    if (definition.effect == differential::CaseEffect::Phaser)
        return buildPhaserPreset (definition);
    return buildPreset (definition);
}

ValueResult<BuiltPreset> buildMusicalPreset (
    const differential::DifferentialCase& definition)
{
    auto built = buildPreset (definition);
    if (! built.ok())
        return built;
    std::string error;
    auto document = applyPlan (
        *built.value->document,
        preset::planWavetableChoice (
            *built.value->document, 1, "sine", ""),
        error);
    if (! document)
        return {{}, error};
    if (document->wavetableSlots().empty()
        || document->wavetableSlots().front().id.value != "sine")
        return {{}, "The musical preset did not select the built-in sine wavetable."};
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    return {BuiltPreset {document, hash.sha256}, {}};
}

bool delayEffect (const differential::EffectCase& item)
{
    return item.type == preset::EffectType::SimpleDelay;
}

bool modelGrainDelayEffect (const differential::EffectCase& item)
{
    return item.type == preset::EffectType::ModelDelay
        || item.type == preset::EffectType::GrainDelay;
}

differential::DifferentialCase delayDefinition (const differential::EffectCase& item)
{
    differential::DifferentialCase definition;
    definition.id = item.id();
    definition.family = differential::CaseFamily::Effects;
    definition.source = differential::CaseSource::PinkNoise;
    definition.midi = differential::MidiFixture::Velocity;
    std::set<std::string> fields {item.field, "Effect 1 Type"};
    for (const auto& entry : item.context)
        fields.insert (entry.first);
    if (item.type == preset::EffectType::Flanger)
    {
        fields.insert ("Effect 1 Enabled");
        fields.insert ("Effects Bypass");
        fields.insert ("Effect Routing Type");
    }
    definition.fieldIds.assign (fields.begin(), fields.end());
    return definition;
}

differential::DifferentialCase noiseGateDefinition (const differential::EffectCase& item)
{
    auto definition = delayDefinition (item);
    definition.fieldIds.clear();
    std::set<std::string> fields {
        item.field,
        "Effect 1 Type",
        "Effect 1 Enabled",
        "Effect 1 Noise Gate Attack",
        "Effect 1 Noise Gate Hold",
        "Effect 1 Noise Gate Release",
        "Effect 1 Noise Gate Threshold",
        "Effect 1 Noise Gate Hysteresis",
        "Effect 1 Noise Gate Dry / Wet",
        "Effect 1 Noise Gate Low Pass",
        "Effect 1 Noise Gate High Pass",
        "Source 1 Type",
        "Source 1 Noise Type",
        "Source 1 Noise Width",
        "Source 1 to FX 1 Mixer Gain",
        "Source 1 to FX 2 Mixer Gain",
        "Source 1 to Dry Mixer Gain",
        "Effect Routing Type",
        "Effect Routing Feedback",
        "Effects Bypass",
        "Output to FX 1 Mixer Gain",
        "Output to FX 2 Mixer Gain",
        "Output to Dry Mixer Gain"
    };
    for (const auto& entry : item.context)
        fields.insert (entry.first);
    definition.fieldIds.assign (fields.begin(), fields.end());
    return definition;
}

juce::var sourceHashEvidence (std::initializer_list<const char*> paths)
{
    const juce::File root (SOLSTICE_SOURCE_DIR);
    juce::Array<juce::var> files;
    for (const auto path : paths)
    {
        const auto hash = solstice::win::sha256File (
            root.getChildFile (path).getFullPathName().toStdString());
        REQUIRE_MESSAGE(hash.status.ok, hash.status.message);
        auto item = std::make_unique<juce::DynamicObject>();
        item->setProperty ("path", path);
        item->setProperty ("sha256", juce::String (hash.sha256));
        files.add (juce::var (item.release()));
    }
    return files;
}

bool sourceTreeDirty()
{
    juce::ChildProcess process;
    if (! process.start (juce::StringArray {
             "git", "-C", juce::String (SOLSTICE_SOURCE_DIR),
             "status", "--porcelain", "--untracked-files=no"}))
        throw std::runtime_error ("The differential source status could not start.");
    const auto output = process.readAllProcessOutput().trim();
    if (process.getExitCode() != 0)
        throw std::runtime_error ("The differential source status failed.");
    return output.isNotEmpty();
}

bool roomDryWetSelfControl (const differential::DifferentialCase& definition)
{
    return definition.effect == differential::CaseEffect::RoomReverb
        && definition.fieldIds.size() == 1
        && definition.parameters.size() == 1
        && definition.fieldIds.front() == "Effect 1 Room Reverb Dry / Wet"
        && definition.parameters.front().value == "0";
}

std::shared_ptr<const preset::PresetDocument> buildPairedDryPreset (
    std::shared_ptr<const preset::PresetDocument> document)
{
    const auto* value = parameterValue (
        *document, "Effect 1 Room Reverb Dry / Wet");
    if (value == nullptr)
        return {};
    if (value->value.value == "0")
        return document;
    std::string error;
    const auto edited = applyPlan (
        *document, preset::planParamValue (
            *document, "Effect 1 Room Reverb Dry / Wet", "0"), error);
    REQUIRE_MESSAGE(edited, error);
    return edited;
}

std::shared_ptr<const preset::PresetDocument> buildPairedUtilityInput (
    std::shared_ptr<const preset::PresetDocument> document)
{
    std::string error;
    const auto edited = applyPlan (
        *document,
        preset::planEffectType (*document, 1, preset::EffectType::Empty),
        error);
    REQUIRE_MESSAGE(edited, error);
    return edited;
}

double sampleRms (const RenderResult& render, std::size_t start, std::size_t frameCount)
{
    const auto end = std::min (render.frames, start + frameCount);
    if (end <= start)
        return 0.0;
    double sum = 0.0;
    for (std::size_t frame = start; frame < end; ++frame)
        sum += render.interleavedSamples[2 * frame]
                   * static_cast<double> (render.interleavedSamples[2 * frame])
            + render.interleavedSamples[2 * frame + 1]
                   * static_cast<double> (render.interleavedSamples[2 * frame + 1]);
    return std::sqrt (sum / static_cast<double> (2 * (end - start)));
}

RenderResult renderEffectRack (
    const RenderResult& input, const synth::EffectRackConfig& config)
{
    RenderResult result {
        {}, input.sampleRate, input.channels, input.frames,
        std::vector<float> (input.interleavedSamples.size())};
    std::array<std::array<float, blockSize>, 4> lanes {};
    synth::EffectRack rack (config, input.sampleRate);
    const bool mixed = config.routing == synth::EffectRouting::Mixed
        || config.routing == synth::EffectRouting::MixedFeedback;
    for (std::size_t start = 0; start < input.frames; start += blockSize)
    {
        const auto count = std::min (blockSize, input.frames - start);
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            lanes[0][frame] = input.interleavedSamples[2 * (start + frame)];
            lanes[1][frame] = input.interleavedSamples[2 * (start + frame) + 1];
        }
        std::fill (lanes[2].begin(), lanes[2].end(), 0.0F);
        std::fill (lanes[3].begin(), lanes[3].end(), 0.0F);
        rack.processBlock (
            lanes[0].data(), lanes[1].data(), lanes[2].data(), lanes[3].data(), count);
        const auto& outLeft = mixed ? lanes[2] : lanes[0];
        const auto& outRight = mixed ? lanes[3] : lanes[1];
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            result.interleavedSamples[2 * (start + frame)] = outLeft[frame];
            result.interleavedSamples[2 * (start + frame) + 1] = outRight[frame];
        }
    }
    return result;
}

double residualRms (
    const RenderResult& reference, const RenderResult& candidate,
    std::size_t referenceStart, std::size_t candidateStart,
    std::size_t frameCount)
{
    if (referenceStart >= reference.frames || candidateStart >= candidate.frames)
        return 0.0;
    const auto count = std::min ({
        frameCount,
        reference.frames - referenceStart,
        candidate.frames - candidateStart
    });
    if (count == 0)
        return 0.0;
    double sum = 0.0;
    for (std::size_t frame = 0; frame < count; ++frame)
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto difference = static_cast<double> (
                reference.interleavedSamples[
                    2 * (referenceStart + frame) + channel])
                - candidate.interleavedSamples[
                    2 * (candidateStart + frame) + channel];
            sum += difference * difference;
        }
    return std::sqrt (sum / static_cast<double> (2 * count));
}

bool exactRender (const RenderResult& left, const RenderResult& right)
{
    return left.ok() && right.ok()
        && left.sampleRate == right.sampleRate
        && left.channels == right.channels
        && left.frames == right.frames
        && left.interleavedSamples.size() == right.interleavedSamples.size()
        && std::memcmp (
            left.interleavedSamples.data(), right.interleavedSamples.data(),
            left.interleavedSamples.size() * sizeof (float)) == 0;
}

void addPostNoteOffMetrics (
    differential::Features& features, const RenderResult& render,
    std::size_t startFrame)
{
    constexpr std::array<std::size_t, 2> noteOffs {24576, 73728};
    constexpr std::size_t decayFrames = 4096, decayOffset = 16384;
    for (std::size_t tail = 0; tail < noteOffs.size(); ++tail)
    {
        const auto early = sampleRms (
            render, startFrame + noteOffs[tail], decayFrames);
        const auto late = sampleRms (
            render, startFrame + noteOffs[tail] + decayOffset, decayFrames);
        const auto earlyDb = 20.0 * std::log10 (
            std::max (early, differential::silenceFloor));
        const auto lateDb = 20.0 * std::log10 (
            std::max (late, differential::silenceFloor));
        features.windows["tail" + std::to_string (tail + 1) + "LevelDb"].push_back (
            {earlyDb, differential::levelToleranceDb});
        features.windows["tail" + std::to_string (tail + 1) + "DecayDb"].push_back (
            {lateDb - earlyDb, differential::levelToleranceDb});
        for (std::size_t segment = 0; segment < 4; ++segment)
        {
            const auto offset = segment * decayFrames;
            const auto half = decayFrames / 2;
            const auto segmentRms = sampleRms (
                render, startFrame + noteOffs[tail] + offset, decayFrames);
            const auto firstHalf = sampleRms (
                render, startFrame + noteOffs[tail] + offset, half);
            const auto secondHalf = sampleRms (
                render, startFrame + noteOffs[tail] + offset + half, half);
            const auto firstHalfDb = 20.0 * std::log10 (
                std::max (firstHalf, differential::silenceFloor));
            const auto secondHalfDb = 20.0 * std::log10 (
                std::max (secondHalf, differential::silenceFloor));
            const auto prefix = "tail" + std::to_string (tail + 1)
                + "Segment" + std::to_string (segment + 1);
            features.windows[prefix + "LevelDb"].push_back ({
                20.0 * std::log10 (
                    std::max (segmentRms, differential::silenceFloor)),
                differential::levelToleranceDb
            });
            features.windows[prefix + "DecayDb"].push_back (
                {secondHalfDb - firstHalfDb, differential::levelToleranceDb});
        }
    }
}

differential::Features subtractFeatures (
    const differential::Features& value, const differential::Features& control)
{
    auto result = value;
    for (auto& [name, measured] : result.paired)
    {
        const auto found = control.paired.find (name);
        REQUIRE(found != control.paired.end());
        measured.value -= found->second.value;
        measured.minimumTolerance = std::max (
            measured.minimumTolerance, found->second.minimumTolerance);
    }
    for (auto& [name, measurements] : result.windows)
    {
        const auto found = control.windows.find (name);
        REQUIRE(found != control.windows.end());
        REQUIRE(found->second.size() == measurements.size());
        for (std::size_t index = 0; index < measurements.size(); ++index)
        {
            measurements[index].value -= found->second[index].value;
            measurements[index].minimumTolerance = std::max (
                measurements[index].minimumTolerance,
                found->second[index].minimumTolerance);
        }
    }
    return result;
}

std::vector<differential::MetricResult> compareSingleRealization (
    const std::vector<differential::Features>& equator2,
    const std::vector<differential::Features>& solstice)
{
    auto result = compareRenders (equator2, solstice, {}, {}, false);
    const auto statistics = compareRenders (equator2, solstice, {}, {}, true);
    for (const auto& metric : statistics)
        if (metric.name != "onsetFrame")
            result.push_back (metric);
    return result;
}

bool completeMetricSet (
    const std::vector<differential::Features>& equator2,
    const std::vector<differential::Features>& solstice,
    const std::vector<differential::MetricResult>& metrics)
{
    if (equator2.empty() || solstice.empty())
        return false;
    std::set<std::string> expected;
    for (const auto& [name, unused] : equator2.front().paired)
        expected.insert (name);
    for (const auto& [name, unused] : equator2.front().windows)
        expected.insert (name);
    const auto keysMatch = [&] (const differential::Features& features)
    {
        std::set<std::string> actual;
        for (const auto& [name, unused] : features.paired)
            actual.insert (name);
        for (const auto& [name, unused] : features.windows)
            actual.insert (name);
        return actual == expected;
    };
    if (! std::all_of (equator2.begin(), equator2.end(), keysMatch)
        || ! std::all_of (solstice.begin(), solstice.end(), keysMatch)
        || metrics.size() != expected.size())
        return false;
    std::set<std::string> actual;
    for (const auto& metric : metrics)
        if (! actual.insert (metric.name).second)
            return false;
    return actual == expected;
}

bool completeTailMetrics (const std::vector<differential::MetricResult>& metrics)
{
    static const std::array<std::string_view, 20> required {
        "tail1LevelDb", "tail1DecayDb", "tail2LevelDb", "tail2DecayDb",
        "tail1Segment1LevelDb", "tail1Segment1DecayDb",
        "tail1Segment2LevelDb", "tail1Segment2DecayDb",
        "tail1Segment3LevelDb", "tail1Segment3DecayDb",
        "tail1Segment4LevelDb", "tail1Segment4DecayDb",
        "tail2Segment1LevelDb", "tail2Segment1DecayDb",
        "tail2Segment2LevelDb", "tail2Segment2DecayDb",
        "tail2Segment3LevelDb", "tail2Segment3DecayDb",
        "tail2Segment4LevelDb", "tail2Segment4DecayDb"
    };
    return std::all_of (required.begin(), required.end(), [&] (std::string_view name)
    {
        return std::any_of (metrics.begin(), metrics.end(), [&] (const auto& metric)
        {
            return std::string_view (metric.name) == name;
        });
    });
}

struct UtilityComparison
{
    bool exact = false;
    bool strict = false;
    bool close = false;
    bool silence = false;
    bool oneSidedSilence = false;
    double residualRmsValue = 0.0;
    double referenceRmsValue = 0.0;
    double closeLimit = 0.0;
    double peakDifferenceDb = 0.0;
    double sideDifferenceDb = 0.0;
    std::vector<differential::MetricResult> metrics;
};

UtilityComparison compareUtility (
    const RenderBatch& reference, const RenderBatch& candidate,
    const std::vector<differential::Features>& referenceFeatures,
    const std::vector<differential::Features>& candidateFeatures)
{
    UtilityComparison result;
    REQUIRE(reference.renders.size() == candidate.renders.size());
    REQUIRE(reference.latency.size() == candidate.latency.size());
    result.exact = true;
    const auto allReferenceSilent = std::all_of (
        referenceFeatures.begin(), referenceFeatures.end(),
        [] (const auto& features) { return features.silent; });
    const auto allCandidateSilent = std::all_of (
        candidateFeatures.begin(), candidateFeatures.end(),
        [] (const auto& features) { return features.silent; });
    result.silence = allReferenceSilent && allCandidateSilent;
    result.oneSidedSilence = allReferenceSilent != allCandidateSilent
        || std::any_of (
            referenceFeatures.begin(), referenceFeatures.end(),
            [] (const auto& features) { return features.silent; }) !=
           std::any_of (
               candidateFeatures.begin(), candidateFeatures.end(),
               [] (const auto& features) { return features.silent; });
    for (std::size_t run = 0; run < reference.renders.size(); ++run)
    {
        const auto referenceStart = preRollFrames
            + static_cast<std::size_t> (reference.latency[run]);
        const auto candidateStart = preRollFrames
            + static_cast<std::size_t> (candidate.latency[run]);
        result.residualRmsValue = std::max (
            result.residualRmsValue,
            residualRms (
                reference.renders[run], candidate.renders[run],
                referenceStart, candidateStart, frames));
        result.referenceRmsValue = std::max (
            result.referenceRmsValue, sampleRms (
                reference.renders[run], referenceStart, frames));
        const auto sampleCount = frames * 2;
        result.exact = result.exact
            && reference.renders[run].sampleRate == candidate.renders[run].sampleRate
            && reference.renders[run].channels == 2
            && candidate.renders[run].channels == 2
            && referenceStart + frames <= reference.renders[run].frames
            && candidateStart + frames <= candidate.renders[run].frames
            && std::memcmp (
                reference.renders[run].interleavedSamples.data() + referenceStart * 2,
                candidate.renders[run].interleavedSamples.data() + candidateStart * 2,
                sampleCount * sizeof (float)) == 0;
    }
    result.metrics = differential::compareRenders (
        referenceFeatures, candidateFeatures, {}, {}, false);
    result.strict = completeMetricSet (
        referenceFeatures, candidateFeatures, result.metrics)
        && std::all_of (
            result.metrics.begin(), result.metrics.end(),
            [] (const auto& metric) { return metric.matches(); });
    for (const auto& metric : result.metrics)
    {
        if (metric.name == "peakDb")
            result.peakDifferenceDb = std::max (
                result.peakDifferenceDb, metric.difference());
        else if (metric.name == "sideRmsDb")
            result.sideDifferenceDb = std::max (
                result.sideDifferenceDb, metric.difference());
    }
    result.closeLimit = std::max (
        differential::silenceFloor, 0.0316 * result.referenceRmsValue);
    result.close = ! result.oneSidedSilence
        && result.residualRmsValue <= result.closeLimit
        && result.peakDifferenceDb <= 0.5 && result.sideDifferenceDb <= 0.5;
    return result;
}

juce::var utilityComparisonEvidence (const UtilityComparison& comparison)
{
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty ("exact", comparison.exact);
    result->setProperty ("strict", comparison.strict);
    result->setProperty ("close", comparison.close);
    result->setProperty ("silence", comparison.silence);
    result->setProperty ("oneSidedSilence", comparison.oneSidedSilence);
    result->setProperty ("residualRms", comparison.residualRmsValue);
    result->setProperty ("referenceRms", comparison.referenceRmsValue);
    result->setProperty ("closeLimit", comparison.closeLimit);
    result->setProperty ("peakDifferenceDb", comparison.peakDifferenceDb);
    result->setProperty ("sideDifferenceDb", comparison.sideDifferenceDb);
    auto metrics = std::make_unique<juce::DynamicObject>();
    for (const auto& metric : comparison.metrics)
        metrics->setProperty (
            juce::String (metric.name), differential::scalarEvidence (metric));
    result->setProperty ("metrics", juce::var (metrics.release()));
    return juce::var (result.release());
}

struct UtilityReferenceSummary
{
    std::vector<float> samples;
    double leftRms = 0.0, rightRms = 0.0, outputRms = 0.0, sideRms = 0.0;
};

UtilityReferenceSummary utilityReferenceSummary (
    const RenderBatch& reference)
{
    REQUIRE_FALSE(reference.renders.empty());
    REQUIRE_FALSE(reference.latency.empty());
    const auto& render = reference.renders.front();
    const auto start = preRollFrames
        + static_cast<std::size_t> (reference.latency.front()) + loud.begin;
    const auto count = loud.end - loud.begin;
    REQUIRE(start + count <= render.frames);
    UtilityReferenceSummary result;
    result.samples.assign (
        render.interleavedSamples.begin() + static_cast<std::ptrdiff_t> (2 * start),
        render.interleavedSamples.begin() + static_cast<std::ptrdiff_t> (2 * (start + count)));
    double left = 0.0, right = 0.0, side = 0.0;
    for (std::size_t frame = 0; frame < count; ++frame)
    {
        const double l = result.samples[2 * frame], r = result.samples[2 * frame + 1];
        left += l * l;
        right += r * r;
        side += (l - r) * (l - r) * 0.25;
    }
    const double frameCount = static_cast<double> (count);
    result.leftRms = std::sqrt (left / frameCount);
    result.rightRms = std::sqrt (right / frameCount);
    result.outputRms = std::sqrt ((left + right) / (2.0 * frameCount));
    result.sideRms = std::sqrt (side / frameCount);
    return result;
}

double signedUtilityResidual (
    const UtilityReferenceSummary& target,
    const UtilityReferenceSummary& control,
    const std::array<std::array<int, 2>, 2>& channel,
    const std::array<int, 2>& signs)
{
    REQUIRE(target.samples.size() == control.samples.size());
    double sum = 0.0;
    for (std::size_t frame = 0; frame < target.samples.size() / 2; ++frame)
        for (std::size_t output = 0; output < 2; ++output)
        {
            double expected = 0.0;
            for (std::size_t input = 0; input < 2; ++input)
                expected += channel[output][input]
                    * static_cast<double> (control.samples[2 * frame + input]);
            expected *= signs[output];
            const auto difference =
                static_cast<double> (target.samples[2 * frame + output]) - expected;
            sum += difference * difference;
        }
    return std::sqrt (sum / static_cast<double> (target.samples.size()));
}

bool utilityControlDirection (
    const std::string& field, const std::string& value,
    const UtilityReferenceSummary& target,
    const UtilityReferenceSummary& control,
    double& signedResidual)
{
    constexpr std::array<std::array<int, 2>, 2> identity {{{1, 0}, {0, 1}}};
    const auto changed = std::abs (target.outputRms - control.outputRms)
        > differential::silenceFloor
        || signedUtilityResidual (
            target, control, identity, {1, 1})
            > differential::silenceFloor;
    if (field == "Effect 1 Utility Gain")
        return value == "0"
            ? target.outputRms <= differential::silenceFloor
              && control.outputRms > differential::silenceFloor
            : value == "1" && target.outputRms > control.outputRms;
    if (field == "Effect 1 Utility Pan")
        return value == "-1"
            ? target.leftRms > target.rightRms
            : value == "1" && target.rightRms > target.leftRms;
    if (field == "Effect 1 Utility Width")
        return value == "0"
            ? target.sideRms <= control.sideRms
            : value == "1" && target.sideRms > control.sideRms;
    if (field == "Effect 1 Utility Phase Shift L"
        || field == "Effect 1 Utility Phase Shift R")
    {
        const bool left = field == "Effect 1 Utility Phase Shift L";
        signedResidual = signedUtilityResidual (
            target, control, identity,
            {left ? -1 : 1, left ? 1 : -1});
        return changed && signedResidual <= differential::silenceFloor;
    }
    if (field == "Effect 1 Utility Output Config")
    {
        const auto channels = value == "1"
            ? std::array<std::array<int, 2>, 2> {{{1, 0}, {1, 0}}}
            : value == "2"
                ? std::array<std::array<int, 2>, 2> {{{0, 1}, {0, 1}}}
                : std::array<std::array<int, 2>, 2> {{{0, 1}, {1, 0}}};
        signedResidual = signedUtilityResidual (
            target, control, channels, {1, 1});
        return changed && signedResidual <= differential::silenceFloor;
    }
    return false;
}

std::pair<RenderResult, int> renderEffectReference (
    const ReferencePlugin& plugin, const preset::PresetDocument& document,
    const std::vector<solstice::host::MidiRenderEvent>& events)
{
    auto loaded = HostSession::loadEquator2Reference (plugin.plugin);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto readback = applyReferencePreset (*loaded.session, document);
    REQUIRE_MESSAGE(readback.ok(), readback.error);
    auto render = renderReferenceTimeline (
        *loaded.session, events, renderFrames, "effect-reference", 1);
    REQUIRE_MESSAGE(render.ok(), render.error);
    return {std::move (render), loaded.session->latencyFrames()};
}
} // namespace

TEST_CASE("aligned WAV export writes the requested float stereo trim")
{
    const std::filesystem::path output =
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "build" / "x64-release" / "aligned-wav-export-test.wav";
    RenderResult render {{}, 48000, 2, 4,
        {1.0F, -1.0F, 0.25F, -0.5F, 0.75F, -0.75F, 0.0F, 0.5F}};
    const auto trimmedHash = writeFloatWav (output, render, 1, 2);
    std::ifstream input (output, std::ios::binary);
    REQUIRE(input.good());
    std::vector<char> bytes ((std::istreambuf_iterator<char> (input)),
                             std::istreambuf_iterator<char>());
    REQUIRE(bytes.size() == 72);
    CHECK(std::string_view (bytes.data(), 4) == "RIFF");
    CHECK(std::string_view (bytes.data() + 8, 4) == "WAVE");
    CHECK(static_cast<unsigned char> (bytes[20]) == 3);
    CHECK(static_cast<unsigned char> (bytes[34]) == 32);
    std::uint32_t frameCount = 0;
    std::memcpy (&frameCount, bytes.data() + 44, sizeof (frameCount));
    CHECK(frameCount == 2);
    std::array<float, 4> samples {};
    std::memcpy (samples.data(), bytes.data() + 56, samples.size() * sizeof (float));
    CHECK(samples == std::array<float, 4> {0.25F, -0.5F, 0.75F, -0.75F});
    const auto expectedHash = solstice::win::sha256Bytes (
        std::string_view (bytes.data() + 56, samples.size() * sizeof (float)));
    REQUIRE(expectedHash.status.ok);
    CHECK(trimmedHash == expectedHash.sha256);
    CHECK(trimmedHash != hashRender (render));
    input.close();
    std::filesystem::remove (output);
}

TEST_CASE("differential performance evidence uses the native default master")
{
    const auto values = performanceValues (std::nullopt);
    CHECK(values == std::array<float, 6> {0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F});
    const auto snapshot = performanceSnapshot (std::nullopt);
    CHECK(snapshot.master == 1.0F);
    CHECK_FALSE(snapshot.masterEnabled);
    const auto halfMaster = performanceSnapshot (
        differential::PerformanceFixture {0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.5F});
    CHECK(halfMaster.master == 0.5F);
    CHECK(halfMaster.masterEnabled);
}

TEST_CASE("source matrix fixtures")
{
    const auto cases = selectedManifest ("source-matrix");
    REQUIRE(cases.size() == 150);
    for (const auto& item : cases)
    {
        CAPTURE(item.id);
        const auto built = buildCampaignPreset (item);
        CHECK_MESSAGE(built.ok(), built.error);
    }
}

static differential::CaseMeasurement measureSourcePair (
    const ReferencePlugin& reference, const synth::LocalAssetResolver& assets,
    const differential::DifferentialCase& definition, const preset::PresetDocument& document)
{
    using namespace differential;
    const auto midi = fixedMidi (definition.midi);
    const auto compiled = synth::compileRuntimePreset (document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
    ReferenceReadback readback;
    PerformanceReadback performance;
    bool matches = true;
    std::string error;
    const bool granular = definition.source == CaseSource::Granular;
    const auto repeats = granular ? stochasticRepeats : deterministicRepeats;
    const auto host = renderReferenceBatch (
        reference, document, definition, midi, readback, performance,
        repeats, error, matches);
    REQUIRE_MESSAGE(error.empty(), error);
    REQUIRE(matches);
    REQUIRE(host.renders.size() == repeats);
    if (definition.id != anchorCase().id)
        REQUIRE(exactRepeats (host.renders));
    CaseMeasurement measurement;
    measurement.stochastic = granular;
    std::vector<RenderResult> nativeRenders;
    for (std::size_t i = 0; i < repeats; ++i)
    {
        nativeRenders.push_back (renderNative (
            *compiled.preset, midi, performanceSnapshot (definition.performance)));
        REQUIRE(host.latency[i] >= 0);
        const auto a = measure (host.renders[i], preRollFrames + host.latency[i], frames, soft, loud);
        const auto b = measure (nativeRenders.back(), preRollFrames, frames, soft, loud);
        REQUIRE(a);
        REQUIRE(b);
        REQUIRE_FALSE(a->silent);
        REQUIRE_FALSE(b->silent);
        measurement.equator2.push_back (*a);
        measurement.solstice.push_back (*b);
    }
    measurement.exactSolsticeRepeats = exactRepeats (nativeRenders);
    REQUIRE(measurement.exactSolsticeRepeats);
    return measurement;
}

TEST_CASE("isolated ring modulation follows both source levels but ignores their pan")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const synth::LocalAssetResolver assets;
    const auto cases = selectedManifest ("source-matrix/wavetable/Ring Mod Source/1");
    REQUIRE(cases.size() == 1);
    const auto base = buildCampaignPreset (cases.front());
    REQUIRE_MESSAGE(base.ok(), base.error);
    std::string error;
    auto wet = updateParameter (base.value->document, {"Source 1 to Dry Mixer Gain", "0"}, error);
    REQUIRE_MESSAGE(wet, error);
    for (const std::string field : {"Source 1 Pan", "Source 2 Pan", "Source 1 Level", "Source 2 Level"})
    {
        CAPTURE(field);
        auto definition = cases.front();
        definition.id = "isolated ring " + field;
        definition.sourceFixture.reset();
        definition.controlCaseId.clear();
        definition.fieldIds.push_back (field);
        auto doc = updateParameter (wet, {field, "0.75"}, error);
        REQUIRE_MESSAGE(doc, error);
        const auto pair = measureSourcePair (reference, assets, definition, *doc);
        const auto judgement = judgeCase (pair, {}, {});
        int checked = 0;
        for (const auto& metric : judgement.metrics)
            if (metric.name == "outputRmsDb" || metric.name == "midRmsDb" || metric.name == "sideRmsDb")
            {
                CAPTURE(metric.name);
                CHECK(metric.matches());
                ++checked;
            }
        CHECK(checked == 3);
    }
}

TEST_CASE("wavetable unison keeps the reference pitch order across the stereo field")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const synth::LocalAssetResolver assets;
    const auto cases = selectedManifest ("source-matrix/wavetable/Wavetable Stereo Spread/1");
    REQUIRE(cases.size() == 1);
    const auto base = buildCampaignPreset (cases.front());
    REQUIRE_MESSAGE(base.ok(), base.error);
    std::string error;
    for (const std::string unison : {"0.25", "0.5", "0.75", "1"})
    {
        CAPTURE(unison);
        auto definition = cases.front();
        definition.id = "unison-probe/" + unison;
        definition.sourceFixture.reset();
        definition.controlCaseId.clear();
        definition.fieldIds.push_back ("Source 1 Wavetable Detune");
        auto doc = updateParameter (base.value->document, {"Source 1 Wavetable Unison", unison}, error);
        REQUIRE_MESSAGE(doc, error);
        doc = updateParameter (doc, {"Source 1 Wavetable Detune", "0.5"}, error);
        REQUIRE_MESSAGE(doc, error);
        const auto strict = judgeCase (measureSourcePair (reference, assets, definition, *doc), {}, {});
        CHECK_MESSAGE(strict.status == CaseStatus::MetricPass, strict.message);
    }
}

static void checkActiveSource (const differential::BatchResult& batch);

TEST_CASE("active pulse width moves both engines in the same direction")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const synth::LocalAssetResolver assets;
    const auto cases = selectedManifest ("source-matrix/wavetable/Wavetable Pulse Width/0.5");
    REQUIRE(cases.size() == 1);
    const auto base = buildCampaignPreset (cases.front());
    REQUIRE_MESSAGE(base.ok(), base.error);
    const auto& digital = *base.value->document;
    REQUIRE_FALSE(digital.wavetableSlots().empty());
    REQUIRE(digital.wavetableSlots().front().id.value == "51e4c29db49544c3970d13482978978b");
    std::string error;
    const auto pulse = applyPlan (digital, preset::planWavetableChoice (digital, 1, "pulse", "Pulse"), error);
    REQUIRE_MESSAGE(pulse, error);
    const auto anchor = buildCampaignPreset (anchorCase());
    REQUIRE_MESSAGE(anchor.ok(), anchor.error);
    const auto pulseCase = [&] (const std::string& width)
    {
        auto definition = cases.front();
        definition.id = "active-pulse-width/" + width;
        definition.parameters = {{"Source 1 Wavetable Pulse Width", width}};
        definition.controlCaseId.clear();
        definition.sourceFixture.reset();
        return definition;
    };
    const auto low = pulseCase ("0.25");
    auto high = pulseCase ("0.5");
    high.controlCaseId = low.id;
    const auto batch = executeBatch ({low, high}, [&] (const DifferentialCase& definition)
    {
        const bool isAnchor = definition.id == anchorCase().id;
        const auto document = isAnchor ? anchor.value->document
                                       : updateParameter (pulse, definition.parameters.front(), error);
        REQUIRE_MESSAGE(document, error);
        if (! isAnchor)
            REQUIRE(document->wavetableSlots().front().id.value == "pulse");
        return CaseResult {CaseStatus::Blocked, {}, {}, emptyCaseEvidence (definition, reference),
                           measureSourcePair (reference, assets, definition, *document)};
    });
    checkActiveSource (batch);
}

static void checkActiveSource (const differential::BatchResult& batch)
{
    using namespace differential;
    REQUIRE(batch.cases.size() == 2);
    REQUIRE(batch.anchors.size() == 2);
    for (const auto& item : batch.anchors)
        REQUIRE_MESSAGE(item.result.measurement, item.result.firstFailure);
    for (const auto& item : batch.cases)
    {
        REQUIRE_MESSAGE(item.result.measurement, item.result.firstFailure);
        // Anchor variation can hide an error in a single source.
        const auto strict = judgeCase (*item.result.measurement, {}, {});
        CHECK_MESSAGE(strict.status == CaseStatus::MetricPass, item.definition.id, ": ", strict.message);
        std::cout << item.definition.id << " " << statusName (item.result.status)
                  << ", " << strict.metrics.size() << " metrics without load history: "
                  << statusName (strict.status) << '\n';
    }
    CHECK(batch.cases.front().result.status == CaseStatus::MetricPass);
    CHECK(batch.cases.back().result.status == CaseStatus::AudiblePass);
    const auto& control = *batch.cases.front().result.measurement;
    const auto& target = *batch.cases.back().result.measurement;
    const auto native = compareRenders (target.solstice, control.solstice, {}, {}, target.stochastic);
    for (const auto& history : {History {}, batch.equator2History})
    {
        const auto change = audibleChange (target, control, history, false);
        REQUIRE(change);
        const auto same = std::find_if (native.begin(), native.end(),
            [&] (const auto& metric) { return metric.name == change->name; });
        REQUIRE(same != native.end());
        const auto referenceDelta = change->equator2 - change->solstice;
        const auto nativeDelta = same->equator2 - same->solstice;
        std::cout << batch.cases.back().definition.id << ": " << change->name << " Equator2 "
                  << referenceDelta << ", Solstice " << nativeDelta << ", limits "
                  << change->tolerance() << " and " << same->tolerance() << '\n';
        CHECK_FALSE(same->matches());
        CHECK(referenceDelta * nativeDelta > 0.0);
    }
}

static void proveGranularControl (const std::string& field, const std::string& lowValue,
                                  const std::string& context = {})
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const synth::LocalAssetResolver assets;
    const auto prefix = "source-matrix/granular/Granular " + field + "/";
    const auto cases = selectedManifest (prefix + lowValue);
    REQUIRE_FALSE(cases.empty());
    auto low = cases.front();
    REQUIRE(low.id == prefix + lowValue);
    const auto base = buildCampaignPreset (low);
    REQUIRE_MESSAGE(base.ok(), base.error);
    auto document = base.value->document;
    std::string error;
    if (! context.empty())
    {
        low.fieldIds.push_back ("Source 1 Granular " + context);
        document = updateParameter (document, {low.fieldIds.back(), "0"}, error);
        REQUIRE_MESSAGE(document, error);
    }
    if (field == "Update Grain Pitch")
        low.midi = MidiFixture::GrainPitch;
    low.id = "active-granular/" + field + "/" + lowValue;
    low.controlCaseId.clear();
    auto high = low;
    high.id = "active-granular/" + field + "/1";
    high.controlCaseId = low.id;
    REQUIRE(high.parameters.size() == 1);
    REQUIRE(high.parameters.front().id == "Source 1 Granular " + field);
    high.parameters.front().value = "1";
    const auto anchor = buildCampaignPreset (anchorCase());
    REQUIRE_MESSAGE(anchor.ok(), anchor.error);
    const auto batch = executeBatch ({low, high}, [&] (const DifferentialCase& definition)
    {
        const auto doc = definition.id == anchorCase().id ? anchor.value->document
            : updateParameter (document, definition.parameters.front(), error);
        REQUIRE_MESSAGE(doc, error);
        return CaseResult {CaseStatus::Blocked, {}, {}, emptyCaseEvidence (definition, reference),
                           measureSourcePair (reference, assets, definition, *doc)};
    });
    checkActiveSource (batch);
}

TEST_CASE("active granular grain direction")
{
    proveGranularControl ("Grain Direction", "0", "Start Position Random Depth");
}

TEST_CASE("active granular grain shape")
{
    proveGranularControl ("Grain Shape", "0.5");
}

TEST_CASE("active granular update grain pitch")
{
    proveGranularControl ("Update Grain Pitch", "0", "Rate");
}

TEST_CASE("reference future wait completes and times out")
{
    std::promise<int> complete;
    auto completeFuture = complete.get_future();
    auto producer = std::thread ([&] {
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
        complete.set_value (42);
    });
    const auto value = awaitReferenceFuture (
        completeFuture, std::chrono::milliseconds (500));
    producer.join();
    REQUIRE(value);
    CHECK(*value == 42);

    std::promise<int> blocked;
    auto blockedFuture = blocked.get_future();
    constexpr auto timeout = std::chrono::milliseconds (40);
    const auto start = std::chrono::steady_clock::now();
    CHECK_FALSE(awaitReferenceFuture (blockedFuture, timeout));
    CHECK(std::chrono::steady_clock::now() - start >= timeout);
}

TEST_CASE("reference future wait does not run queued messages")
{
    juce::ScopedJuceInitialiser_GUI juce;
    std::atomic<bool> delivered {false};
    juce::MessageManager::callAsync ([&delivered] { delivered = true; });
    std::promise<int> complete;
    auto completeFuture = complete.get_future();
    auto producer = std::thread ([&] {
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
        complete.set_value (42);
    });
    const auto value = awaitReferenceFuture (
        completeFuture, std::chrono::milliseconds (5000));
    producer.join();
    REQUIRE(value);
    CHECK(*value == 42);
    CHECK_FALSE(delivered.load());

    solstice::host::pumpMessages (50);
    CHECK(delivered.load());
}

TEST_CASE("reference Granular Textures cold and primed readiness")
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (
        referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const auto cases = selectedManifest ("source-matrix/granular/baseline");
    const auto target = std::find_if (
        cases.begin(), cases.end(), [] (const auto& item)
        {
            return item.id == "source-matrix/granular/baseline";
        });
    REQUIRE(target != cases.end());
    const auto built = buildCampaignPreset (*target);
    REQUIRE_MESSAGE(built.ok(), built.error);
    const auto events = fixedMidi (differential::MidiFixture::SourceSweep);
    std::vector<solstice::host::MidiRenderEvent> readinessEvents;
    std::copy_if (
        events.begin(), events.end(), std::back_inserter (readinessEvents),
        [] (const auto& event) { return event.sampleOffset < 32768; });
    const auto render = [&] (const bool primed)
    {
        auto loaded = HostSession::loadEquator2Reference (reference.plugin);
        REQUIRE_MESSAGE(loaded.ok(), loaded.error);
        solstice::host::makeHostSessionEngine (*loaded.session)->reset();
        auto state = applyReferencePreset (
            *loaded.session, *built.value->document, 1);
        REQUIRE_MESSAGE(state.ok(), state.error);
        const auto firstBlock = loaded.session->renderMidi ({}, blockSize);
        REQUIRE_MESSAGE(firstBlock.ok(), firstBlock.error);
        if (primed)
        {
            state = applyReferencePreset (
                *loaded.session, *built.value->document, 1);
            REQUIRE_MESSAGE(state.ok(), state.error);
        }
        const auto label =
            "granular-textures-" + std::string (primed ? "primed" : "cold");
        const auto probe = [&]
        {
            auto result = renderReferenceTimeline (
                *loaded.session, readinessEvents, 32768, label, 1,
                "sample-readiness");
            REQUIRE_MESSAGE(result.ok(), result.error);
            float peak = 0.0F;
            for (const auto sample : result.interleavedSamples)
                peak = std::max (peak, std::abs (sample));
            return peak;
        };
        solstice::host::pumpMessages (250);
        auto peak = probe();
        const auto deadline =
            std::chrono::steady_clock::now() + referenceSampleReadinessTimeout;
        while (primed && peak <= differential::silenceFloor
               && std::chrono::steady_clock::now() < deadline)
        {
            solstice::host::pumpMessages (250);
            solstice::host::makeHostSessionEngine (*loaded.session)->reset();
            const auto block = loaded.session->renderMidi ({}, blockSize);
            REQUIRE_MESSAGE(block.ok(), block.error);
            state = applyReferencePreset (
                *loaded.session, *built.value->document, 1);
            REQUIRE_MESSAGE(state.ok(), state.error);
            peak = probe();
        }
        return peak;
    };

    CHECK(sampleSourceNeedsPrime (differential::CaseSource::Sampler));
    CHECK(sampleSourceNeedsPrime (differential::CaseSource::Granular));
    CHECK_FALSE(sampleSourceNeedsPrime (differential::CaseSource::Wavetable));
    CHECK(referenceSourceNeedsPrime (differential::CaseSource::Wavetable));
    const auto coldPeak = render (false);
    const auto primedPeak = render (true);
    CAPTURE(coldPeak);
    CAPTURE(primedPeak);
    CHECK(primedPeak > differential::silenceFloor);
}

TEST_CASE("reference OBXa sample-bank load and state discriminator")
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (
        referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);

    const auto analogCases = selectedManifest (
        "source-matrix/sampler/asset/d2f5670e-0d83-4b11-a596-434aa19e6a73");
    const auto obxaCases = selectedManifest (
        "source-matrix/sampler/asset/2c2f60ac-7f5c-43d6-8f61-01013ffa8ace");
    REQUIRE(analogCases.size() == 1);
    REQUIRE(obxaCases.size() == 1);
    const auto& analog = analogCases.front();
    const auto& obxa = obxaCases.front();
    const auto analogPreset = buildCampaignPreset (analog);
    const auto obxaPreset = buildCampaignPreset (obxa);
    REQUIRE_MESSAGE(analogPreset.ok(), analogPreset.error);
    REQUIRE_MESSAGE(obxaPreset.ok(), obxaPreset.error);

    synth::LocalAssetResolver assets;
    const auto obxaAsset = assets.resolveSample (
        "2c2f60ac-7f5c-43d6-8f61-01013ffa8ace");
    REQUIRE(obxaAsset.regionCount > 0);
    const auto* obxaRoot = std::find_if (
        obxaAsset.regions, obxaAsset.regions + obxaAsset.regionCount,
        [] (const synth::SampleRegion& region)
        {
            return region.lowNote <= 60 && region.highNote >= 60
                && region.rootNote == 60;
        });
    REQUIRE(obxaRoot != obxaAsset.regions + obxaAsset.regionCount);

    constexpr std::size_t discriminatorFrames = 32768;
    auto note62 = fixedMidi (differential::MidiFixture::SourceSweep);
    note62.erase (
        std::remove_if (
            note62.begin(), note62.end(),
            [] (const auto& event)
            {
                return event.sampleOffset >= discriminatorFrames;
            }),
        note62.end());
    auto note60 = note62;
    std::size_t changedNotes = 0;
    for (auto& event : note60)
    {
        if (! event.message.isNoteOnOrOff()
            || event.message.getNoteNumber() != 62)
            continue;
        const auto velocity = event.message.getVelocity();
        event.message = event.message.isNoteOn()
            ? juce::MidiMessage::noteOn (
                event.message.getChannel(), 60, velocity)
            : juce::MidiMessage::noteOff (
                event.message.getChannel(), 60, velocity);
        ++changedNotes;
    }
    REQUIRE(changedNotes == 2);

    auto loaded = HostSession::loadEquator2Reference (reference.plugin);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    ReferenceTeardown teardown (
        loaded.session, "obxa-sample-bank-discriminator", 1);
    juce::Array<juce::var> probes;
    bool allReadbacksMatch = true;
    const auto probe = [&] (
        const std::string& label, const differential::DifferentialCase& definition,
        const BuiltPreset& preset, int note,
        const std::vector<solstice::host::MidiRenderEvent>& events)
    {
        std::string readbackError;
        const auto primeState = [&]
        {
            solstice::host::makeHostSessionEngine (*loaded.session)->reset();
            const auto state = applyReferencePreset (
                *loaded.session, *preset.document, 1);
            REQUIRE_MESSAGE(state.ok(), state.error);
            const auto firstBlock = loaded.session->renderMidi ({}, blockSize);
            REQUIRE_MESSAGE(firstBlock.ok(), firstBlock.error);
            const auto primedState = applyReferencePreset (
                *loaded.session, *preset.document, 1);
            REQUIRE_MESSAGE(primedState.ok(), primedState.error);
            const auto performance = applyPerformance (
                *loaded.session, definition.performance, "Equator2.vst3", false);
            REQUIRE_MESSAGE(performance.ok(), performance.error);
            readbackError = readbackFailure (
                *preset.document, definition, *primedState.value, *performance.value);
            allReadbacksMatch = allReadbacksMatch && readbackError.empty();
            CHECK_MESSAGE(readbackError.empty(), readbackError);
        };
        primeState();

        const auto started = std::chrono::steady_clock::now();
        const auto deadline = started + referenceSampleReadinessTimeout;
        std::size_t attempts = 0;
        float completePeak = 0.0F;
        float sustainedPeak = 0.0F;
        for (;;)
        {
            solstice::host::pumpMessages (250);
            const auto rendered = renderReferenceTimeline (
                *loaded.session, events, discriminatorFrames,
                "obxa-sample-bank-discriminator-" + label, ++attempts,
                "sample-readiness");
            REQUIRE_MESSAGE(rendered.ok(), rendered.error);
            completePeak = 0.0F;
            sustainedPeak = 0.0F;
            for (std::size_t index = 0;
                 index < rendered.interleavedSamples.size(); ++index)
            {
                const auto peak = std::abs (rendered.interleavedSamples[index]);
                completePeak = std::max (completePeak, peak);
                if (index / 2 >= 20480 && index / 2 < 28672)
                    sustainedPeak = std::max (sustainedPeak, peak);
            }
            if (sustainedPeak > differential::silenceFloor
                || std::chrono::steady_clock::now() >= deadline)
                break;
            primeState();
        }
        const auto elapsedSeconds =
            std::chrono::duration<double> (
                std::chrono::steady_clock::now() - started).count();
        auto evidence = std::make_unique<juce::DynamicObject>();
        evidence->setProperty ("label", juce::String (label));
        evidence->setProperty ("caseId", juce::String (definition.id));
        evidence->setProperty ("presetSha256", juce::String (preset.hash));
        evidence->setProperty ("note", note);
        evidence->setProperty ("completePeak", completePeak);
        evidence->setProperty ("sustainedPeak", sustainedPeak);
        evidence->setProperty ("attempts", static_cast<int> (attempts));
        evidence->setProperty ("elapsedSeconds", elapsedSeconds);
        evidence->setProperty ("readbackMatches", readbackError.empty());
        evidence->setProperty ("readbackError", juce::String (readbackError));
        probes.add (juce::var (evidence.release()));
        return sustainedPeak;
    };

    const auto analogBefore = probe (
        "healthy-before", analog, *analogPreset.value, 62, note62);
    const auto obxaNote62 = probe (
        "obxa-note62", obxa, *obxaPreset.value, 62, note62);
    const auto obxaRoot60 = probe (
        "obxa-root60", obxa, *obxaPreset.value, 60, note60);
    const auto analogAfter = probe (
        "healthy-after", analog, *analogPreset.value, 62, note62);
    CHECK(analogAfter > differential::silenceFloor);

    const auto sampleBankBlocked = allReadbacksMatch
        && analogBefore > differential::silenceFloor
        && analogAfter > differential::silenceFloor
        && obxaNote62 <= differential::silenceFloor
        && obxaRoot60 <= differential::silenceFloor;
    const auto obxaAudible = allReadbacksMatch
        && analogAfter > differential::silenceFloor
        && obxaNote62 > differential::silenceFloor
        && obxaRoot60 > differential::silenceFloor;
    const auto classification = ! allReadbacksMatch
        ? "state-load"
        : sampleBankBlocked ? "sample-bank"
        : obxaAudible ? "audible-after-cold-start" : "unresolved";
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("schema", "solstice.obxa-sample-bank-discriminator");
    evidence->setProperty ("schemaVersion", 1);
    evidence->setProperty ("classification", classification);
    evidence->setProperty ("allReadbacksMatch", allReadbacksMatch);
    evidence->setProperty ("assetId", "2c2f60ac-7f5c-43d6-8f61-01013ffa8ace");
    evidence->setProperty ("mappedRootNote", obxaRoot->rootNote);
    evidence->setProperty ("probes", probes);
    const auto result = juce::var (evidence.release());
    std::cout << "OBXa discriminator: "
              << juce::JSON::toString (result, false) << '\n';
    writeReferenceRunFile (
        referenceRunFile ("obxa-sample-bank-discriminator.json"), result);
}

static void checkMacroPair (const char* filter)
{
    const auto cases = selectedManifest (filter);
    REQUIRE(cases.size() == 2);
    CHECK(cases[1].controlCaseId == cases[0].id);
    CHECK(cases[0].midi == cases[1].midi);
    REQUIRE(cases[0].performance);
    REQUIRE(cases[1].performance);
    CHECK(cases[0].performance->macro1 == 0.0F);
    CHECK(cases[1].performance->macro1 == 1.0F);
    for (const auto& item : cases)
    {
        CAPTURE(item.id);
        const auto built = buildCampaignPreset (item);
        CHECK_MESSAGE(built.ok(), built.error);
    }
}

TEST_CASE("#398 Chorus Width fixtures preserve the retained inputs")
{
    checkMacroPair ("modulation-398-slot-chorus-width");
}

TEST_CASE("#398 Macro FM fixtures preserve the retained inputs")
{
    checkMacroPair ("modulation-398-group-fm-zero");
}

// These route proofs compile campaign presets that use installed ROLI assets.
// CTest reports exit code 77 as a skip when the Factory Library is not installed.
static void skipWithoutLocalRoliContent()
{
    std::error_code error;
    for (const auto wavetable : {true, false})
    {
        const auto roots = assetRoots (wavetable);
        if (roots.empty() || ! std::filesystem::is_directory (roots.front(), error))
            std::exit (77);
    }
}

TEST_CASE("#398 Filter 2 dry-gain route matches a fixed send")
{
    skipWithoutLocalRoliContent();
    const auto cases = selectedManifest (
        "modulation-398-group-filter2-dry-gain");
    REQUIRE(cases.size() == 2);
    const synth::LocalAssetResolver assets;
    const auto render = [&] (const differential::DifferentialCase& definition)
    {
        const auto built = buildCampaignPreset (definition);
        REQUIRE_MESSAGE(built.ok(), built.error);
        const auto compiled = synth::compileRuntimePreset (
            *built.value->document, assets);
        REQUIRE_MESSAGE(
            compiled.preset, compiled.errorMessage (*built.value->document));
        return renderNative (
            *compiled.preset, fixedMidi (definition.midi),
            performanceSnapshot (definition.performance));
    };
    const auto control = render (cases[0]);
    const auto routed = render (cases[1]);
    REQUIRE(control.ok());
    REQUIRE(routed.ok());
    CHECK_FALSE(exactRender (control, routed));

    auto fixedDefinition = cases[1];
    for (auto& parameter : fixedDefinition.parameters)
        if (parameter.id == "Input 2 to Dry Mixer Gain")
            parameter.value = "0.75";
    fixedDefinition.routes.clear();
    const auto fixed = render (fixedDefinition);
    REQUIRE(fixed.ok());
    CHECK(exactRender (routed, fixed));
}

TEST_CASE("#398 Math Quantise route matches a fixed resolution")
{
    skipWithoutLocalRoliContent();
    const auto cases = selectedManifest (
        "modulation-398-group-math-quantise");
    REQUIRE(cases.size() == 2);
    const synth::LocalAssetResolver assets;
    for (const auto& item : cases)
    {
        const auto built = buildCampaignPreset (item);
        REQUIRE_MESSAGE(built.ok(), built.error);
        CHECK(built.value->hash
              == "B426F29C3BD3A0F957AD3CE44575150A2A9DC45C7DB10DB178CB37355D52681A");
    }
    const auto render = [&] (const differential::DifferentialCase& definition)
    {
        const auto built = buildCampaignPreset (definition);
        REQUIRE_MESSAGE(built.ok(), built.error);
        const auto compiled = synth::compileRuntimePreset (
            *built.value->document, assets);
        REQUIRE_MESSAGE(
            compiled.preset, compiled.errorMessage (*built.value->document));
        return renderNative (
            *compiled.preset, fixedMidi (definition.midi),
            performanceSnapshot (definition.performance));
    };
    const auto control = render (cases[0]);
    const auto routed = render (cases[1]);
    REQUIRE(control.ok());
    REQUIRE(routed.ok());
    CHECK_FALSE(exactRender (control, routed));

    auto fixedDefinition = cases[1];
    for (auto& parameter : fixedDefinition.parameters)
        if (parameter.id == "Math 1 Quantise Resolution")
            parameter.value = "0.5";
    fixedDefinition.routes.erase (fixedDefinition.routes.begin());
    const auto fixed = render (fixedDefinition);
    REQUIRE(fixed.ok());
    CHECK(exactRender (routed, fixed));
}

TEST_CASE("#398 LFO Fade route matches a fixed Fade without assets")
{
    const synth::LocalAssetResolver assets;
    const auto cases = selectedManifest ("modulation-398-lfo-fade-");
    REQUIRE(cases.size() == 4);
    std::vector<RenderResult> renders;
    for (const auto& item : cases)
    {
        CAPTURE(item.id);
        const auto built = buildCampaignPreset (item);
        REQUIRE_MESSAGE(built.ok(), built.error);
        CHECK_MESSAGE(
            std::find_if (
                built.value->document->wavetableSlots().begin(),
                built.value->document->wavetableSlots().end(),
                [] (const auto& slot) { return slot.source == 0 && slot.id.value == "sine"; })
                != built.value->document->wavetableSlots().end(),
            "The probe must use the built-in sine table.");
        const auto compiled = synth::compileRuntimePreset (*built.value->document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*built.value->document));
        renders.push_back (renderNative (
            *compiled.preset, fixedMidi (item.midi),
            performanceSnapshot (item.performance)));
        CHECK(renders.back().ok());
        float peak = 0.0F;
        for (const auto sample : renders.back().interleavedSamples)
            peak = std::max (peak, std::abs (sample));
        CHECK(peak > differential::silenceFloor);
    }
    CHECK_FALSE(exactRender (renders[0], renders[1]));
    CHECK(exactRender (renders[1], renders[2]));
    CHECK(exactRender (renders[1], renders[3]));
}

TEST_CASE("#398 Chorus Width native response")
{
    const auto cases = selectedManifest ("modulation-398-slot-chorus-width");
    REQUIRE(cases.size() == 2);
    const auto built = buildCampaignPreset (cases[0]);
    REQUIRE_MESSAGE(built.ok(), built.error);
    const synth::LocalAssetResolver assets;
    const auto compiled = synth::compileRuntimePreset (*built.value->document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*built.value->document));
    std::string error;
    const auto highDocument = updateParameter (
        built.value->document, {"Effect 1 Chorus Stereo Width", "0.75"}, error);
    REQUIRE_MESSAGE(highDocument != nullptr, error);
    const auto highCompiled = synth::compileRuntimePreset (*highDocument, assets);
    REQUIRE_MESSAGE(highCompiled.preset, highCompiled.errorMessage (*highDocument));
    const auto midi = fixedMidi (cases[0].midi);
    const auto low = renderNative (*compiled.preset, midi, performanceSnapshot (cases[0].performance));
    const auto high = renderNative (*compiled.preset, midi, performanceSnapshot (cases[1].performance));
    const auto fixed = renderNative (*highCompiled.preset, midi, performanceSnapshot (cases[0].performance));
    REQUIRE(low.ok());
    REQUIRE(high.ok());
    REQUIRE(fixed.ok());
    CHECK(high.interleavedSamples == fixed.interleavedSamples);
    const auto sideRms = [] (const RenderResult& render)
    {
        double sum = 0.0;
        constexpr std::size_t begin = differential::preRollFrames + 8192;
        constexpr std::size_t end = differential::preRollFrames + 20480;
        for (auto frame = begin; frame < end; ++frame)
        {
            const auto left = render.interleavedSamples[frame * 2];
            const auto right = render.interleavedSamples[frame * 2 + 1];
            const auto side = (static_cast<double> (left) - right) * 0.5;
            sum += side * side;
        }
        return std::sqrt (sum / static_cast<double> (end - begin));
    };
    const auto lowSide = sideRms (low);
    const auto highSide = sideRms (high);
    REQUIRE(lowSide > 0.0);
    REQUIRE(highSide > 0.0);
    const auto responseDb = 20.0 * std::log10 (highSide / lowSide);
    CHECK(std::abs (responseDb - 11.48884) < 0.05);
}

TEST_CASE("differential campaign selects the fixed foundation and attack control")
{
    const auto foundation = selectedManifest (juce::String {});
    REQUIRE(foundation.size() == foundationCaseIds.size());
    for (std::size_t index = 0; index < foundation.size(); ++index)
        CHECK(foundation[index].id == foundationCaseIds[index]);
    CHECK(std::none_of (foundation.begin(), foundation.end(), [] (const auto& item)
    {
        return item.id == "modulation-amp-envelope-attack-slope";
    }));
    const auto utility = std::find_if (foundation.begin(), foundation.end(), [] (const auto& item)
    {
        return item.id == "effect-utility-gain";
    });
    REQUIRE(utility != foundation.end());
    const auto built = buildCampaignPreset (*utility);
    REQUIRE_MESSAGE(built.ok(), built.error);
    CHECK(built.value->hash == "80AE32874F0A4843A2F8D494D31EA2E0FD10F697F34CFB1C3AAE5127F1CAEBD1");

    const auto attack = selectedManifest (
        "modulation-amp-envelope-attack-slope");
    REQUIRE(attack.size() == 2);
    CHECK(attack[0].id == "modulation-amp-envelope-output");
    CHECK(attack[1].id == "modulation-amp-envelope-attack-slope");
    CHECK(attack[1].controlCaseId == attack[0].id);

    auto duplicateCatalog = differential::differentialManifest();
    duplicateCatalog.push_back (duplicateCatalog.front());
    CHECK_THROWS_WITH (
        selectedOrderedManifest (duplicateCatalog, foundationCaseIds),
        doctest::Contains ("one catalog entry"));
    auto missingCatalog = differential::differentialManifest();
    missingCatalog.erase (std::remove_if (
        missingCatalog.begin(), missingCatalog.end(),
        [] (const auto& item) { return item.id == "global-master-level"; }),
        missingCatalog.end());
    CHECK_THROWS_WITH (
        selectedOrderedManifest (missingCatalog, foundationCaseIds),
        doctest::Contains ("one catalog entry"));
}

TEST_CASE("differential master readback uses the live Volume identity")
{
    const auto& manifest = differential::differentialManifest();
    const auto master = std::find_if (
        manifest.begin(), manifest.end(), [] (const auto& item)
        { return item.id == "global-master-level"; });
    REQUIRE(master != manifest.end());
    const auto built = buildCampaignPreset (*master);
    REQUIRE_MESSAGE(built.ok(), built.error);

    ReferenceReadback readback;
    for (const auto& connection : built.value->document->connections())
    {
        readback.routes.push_back ({
            juce::String (connection.source),
            juce::String (connection.destination),
            juce::String (connection.weight.value)});
    }
    PerformanceReadback performance;
    performance.values.back() = 0.5F;
    performance.masterAvailable = true;
    performance.masterParameterId = 1335647034;
    performance.masterParameterName = "Volume";
    CHECK(readbackMatches (*built.value->document, *master, readback, performance));

    auto changedValue = performance;
    changedValue.values.back() = 0.25F;
    CHECK_FALSE(readbackMatches (
        *built.value->document, *master, readback, changedValue));
    auto missingVolume = performance;
    missingVolume.masterAvailable = false;
    CHECK_FALSE(readbackMatches (
        *built.value->document, *master, readback, missingVolume));
    auto changedIdentity = performance;
    changedIdentity.masterParameterId = 44;
    CHECK_FALSE(readbackMatches (
        *built.value->document, *master, readback, changedIdentity));
    auto changedRoute = readback;
    changedRoute.routes.front()[2] = "0.5";
    CHECK_FALSE(readbackMatches (
        *built.value->document, *master, changedRoute, performance));

    const auto presetLevel = std::find_if (
        manifest.begin(), manifest.end(), [] (const auto& item)
        { return item.id == "global-preset-level"; });
    REQUIRE(presetLevel != manifest.end());
    const auto presetBuilt = buildCampaignPreset (*presetLevel);
    REQUIRE_MESSAGE(presetBuilt.ok(), presetBuilt.error);
    CHECK_FALSE(readbackMatches (
        *presetBuilt.value->document, *presetLevel, {}, PerformanceReadback {}));
}

TEST_CASE("differential evidence keeps each actual reference engine identity")
{
    ReferencePlugin equator2;
    equator2.version = "2.5.2";
    equator2.hash = "equator2-hash";
    const auto equator2Evidence = emptyCaseEvidence (
        differential::differentialManifest().front(), equator2);
    CHECK(equator2Evidence["referenceEngine"].toString()
          == "Equator2.vst3 2.5.2");
    CHECK(equator2Evidence["engines"]["equator2"]["plugin"].toString()
          == "Equator2.vst3");

    ReferencePlugin studioPlayer;
    studioPlayer.version = "1.4.1";
    studioPlayer.hash = "studio-player-hash";
    studioPlayer.studioPlayer = true;
    const auto studioPlayerEvidence = emptyCaseEvidence (
        *std::find_if (
            differential::differentialManifest().begin(),
            differential::differentialManifest().end(),
            [] (const auto& item) { return item.id == "global-master-level"; }),
        studioPlayer);
    CHECK(studioPlayerEvidence["referenceEngine"].toString()
          == "ROLI Studio Player.vst3 1.4.1");
    CHECK(studioPlayerEvidence["engines"]["equator2"]["plugin"].toString()
          == "ROLI Studio Player.vst3");
}

TEST_CASE("aligned WAV export keeps completed pairs after a later repeat fails")
{
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "build" / "x64-release" / "partial-pair-test";
    std::filesystem::remove_all (root);
    RenderBatch host;
    host.renders.emplace_back (RenderResult {
        {}, renderRate, 2, renderFrames, std::vector<float> (renderFrames * 2)});
    host.latency.push_back (0);
    RenderBatch native;
    native.renders = host.renders;
    native.renders.push_back (host.renders.front());
    native.latency = {0, 0};
    const auto pairs = exportPairs (root, "partial-case", host, native);
    CHECK(pairs.size() == 1);
    CHECK(std::filesystem::is_regular_file (root / pairs.front().equator2));
    CHECK(std::filesystem::is_regular_file (root / pairs.front().solstice));
    CHECK_FALSE(pairs.front().equator2TrimmedSha256.empty());
    CHECK_FALSE(pairs.front().solsticeTrimmedSha256.empty());
    std::filesystem::remove_all (root);
}

TEST_CASE("source progress writes diagnostic evidence without a final result")
{
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "build" / "x64-release" / "diagnostic-progress-test";
    std::filesystem::remove_all (root);
    differential::BatchResult batch;
    differential::DifferentialCase definition;
    definition.id = "source-matrix/wavetable/baseline";
    const auto caseId = definition.id;
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("preset", "raw-evidence");
    differential::CaseResult rendered {
        differential::CaseStatus::Blocked, {}, {}, juce::var (evidence.release())};
    rendered.measurement.emplace();
    batch.cases.push_back ({std::move (definition), std::move (rendered)});
    batch.anchors.push_back ({0, differential::CaseResult {}});
    const ExportedCases exported {
        {caseId, {{1, "case/run-1-equator2-a.wav",
                   "case/run-1-solstice-b.wav"}}}};
    std::size_t cases = 0, anchors = 0;
    publishSourceProgress (
        root, "run", batch, exported, cases, anchors,
        currentRunnerSha256(), differential::manifestFingerprint (
            selectedManifest ("source-matrix")));

    CHECK(cases == 1);
    CHECK(anchors == 1);
    const auto casePath = root / "completed" / "cases" / "0001.json";
    const auto anchorPath = root / "completed" / "anchors" / "0000.json";
    REQUIRE(std::filesystem::is_regular_file (casePath));
    REQUIRE(std::filesystem::is_regular_file (anchorPath));
    const auto checkpoint = juce::JSON::parse (
        juce::File (juce::String (casePath.wstring().c_str())).loadFileAsString());
    CHECK(checkpoint["schema"].toString()
          == "solstice.differential-diagnostic-case");
    CHECK(static_cast<bool> (checkpoint["diagnostic"]));
    CHECK_FALSE(static_cast<bool> (checkpoint["canonical"]));
    CHECK(checkpoint["sourceRevision"].toString() == solstice::buildCommitFull);
    CHECK(checkpoint["result"]["state"].toString() == "rendered-unjudged");
    CHECK(checkpoint["result"]["evidence"]["preset"].toString() == "raw-evidence");
    CHECK(checkpoint["judgementInput"]["schema"].toString()
          == "solstice.differential-judgement-input");
    CHECK(checkpoint["judgementInput"]["fingerprint"].toString().isNotEmpty());
    const auto checkpointBody = juce::JSON::parse (
        checkpoint["judgementInput"]["payload"].toString());
    CHECK(checkpointBody["provenance"]["runnerSha256"].toString()
          == juce::String (currentRunnerSha256()));
    CHECK(checkpointBody["provenance"]["manifestFingerprint"].toString().isNotEmpty());
    CHECK_FALSE(std::filesystem::exists (root / "campaign.json"));
    CHECK_FALSE(std::filesystem::exists (root / "index.json"));
    std::filesystem::remove_all (root);
}

TEST_CASE("source recovery reloads one pinned synthetic prefix and WAV pair")
{
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "build" / "x64-release" / "source-recovery-prefix-test";
    std::filesystem::remove_all (root);
    const auto manifest = selectedManifest ("source-matrix");
    const auto manifestHash = differential::manifestFingerprint (manifest);
    const auto runnerHash = currentRunnerSha256();
    const auto runId = "synthetic-source-recovery";
    std::string error;
    const auto runDirectory = newRunDirectory (root, runId, error);
    REQUIRE(runDirectory);
    ReferencePlugin reference;
    reference.version = "2.5.2";
    reference.hash = "synthetic-reference-hash";

    differential::BatchResult batch;
    const auto& definition = manifest.front();
    auto caseEvidence = emptyCaseEvidence (definition, reference);
    caseEvidence["preset"].getDynamicObject()->setProperty (
        "sha256", juce::String (definition.sourceFixture->hash));
    caseEvidence.getDynamicObject()->setProperty (
        "midi", midiEvidence (differential::fixedMidi (definition.midi)));
    caseEvidence.getDynamicObject()->setProperty (
        "audio", protocolEvidence (
            differential::stochasticSource (definition.source)
                ? stochasticRepeats : deterministicRepeats));
    differential::CaseResult caseResult {
        differential::CaseStatus::Blocked, "synthetic-interrupt",
        "The next reference repeat timed out.", caseEvidence};
    batch.cases.push_back ({definition, std::move (caseResult)});
    auto anchorEvidence = emptyCaseEvidence (differential::anchorCase(), reference);
    anchorEvidence.getDynamicObject()->setProperty (
        "midi", midiEvidence (
            differential::fixedMidi (differential::anchorCase().midi)));
    anchorEvidence.getDynamicObject()->setProperty (
        "audio", protocolEvidence (deterministicRepeats));
    batch.anchors.push_back ({
        0, {differential::CaseStatus::Blocked, "synthetic-interrupt",
            "The next anchor repeat timed out.", anchorEvidence}});
    RenderBatch host;
    host.renders.emplace_back (RenderResult {
        {}, renderRate, 2, renderFrames, std::vector<float> (renderFrames * 2)});
    host.latency.push_back (0);
    RenderBatch native = host;
    const ExportedCases exported {
        {definition.id, exportPairs (*runDirectory, definition.id, host, native)},
        {"anchor-wavetable-default-1",
         exportPairs (*runDirectory, "anchor-wavetable-default-1", host, native)}};
    std::size_t cases = 0, anchors = 0;
    publishSourceProgress (
        *runDirectory, runId, batch, exported, cases, anchors,
        runnerHash, manifestHash);

    const auto recovered = loadRecoveredSourceProgress (
        *runDirectory, runId, manifest, reference, runnerHash, manifestHash);
    CHECK(recovered.cases == 1);
    CHECK(recovered.anchors == 1);
    CHECK(recovered.batch.cases.front().definition.id == definition.id);
    CHECK(recovered.exported.at (definition.id).size() == 1);
    const std::string restoredAnchorId = "anchor-wavetable-default-1";
    REQUIRE(recovered.exported.find (restoredAnchorId)
            != recovered.exported.end());
    REQUIRE(recovered.exported.at (restoredAnchorId).size() == 1);
    const auto restoredAnchorCheckpoint =
        *runDirectory / "completed" / "anchors" / "0000.json";
    const auto restoredCheckpoint = juce::JSON::parse (
        juce::File (juce::String (
            restoredAnchorCheckpoint.wstring().c_str())).loadFileAsString());
    CHECK(restoredCheckpoint["runs"][0]["equator2A"].toString()
          == juce::String (restoredAnchorId
                           + "/run-1-equator2-a.wav"));
    CHECK(restoredCheckpoint["runs"][0]["solsticeB"].toString()
          == juce::String (restoredAnchorId
                           + "/run-1-solstice-b.wav"));

    differential::BatchResult extended = recovered.batch;
    differential::CaseResult nextAnchor {
        differential::CaseStatus::Blocked, "synthetic-interrupt",
        "The next case stopped.", anchorEvidence};
    extended.anchors.push_back ({10, std::move (nextAnchor)});
    const std::string newAnchorId = "anchor-wavetable-default-2";
    auto newAnchorHost = host;
    auto newAnchorNative = native;
    ExportedCases extendedExports = recovered.exported;
    extendedExports[newAnchorId] =
        exportPairs (*runDirectory, newAnchorId, newAnchorHost, newAnchorNative);
    cases = recovered.cases;
    anchors = recovered.anchors;
    publishSourceProgress (
        *runDirectory, runId, extended, extendedExports, cases, anchors,
        runnerHash, manifestHash);
    const auto newAnchorCheckpoint =
        *runDirectory / "completed" / "anchors" / "0010.json";
    REQUIRE(std::filesystem::is_regular_file (newAnchorCheckpoint));
    const auto nextCheckpoint = juce::JSON::parse (
        juce::File (juce::String (
            newAnchorCheckpoint.wstring().c_str())).loadFileAsString());
    CHECK(nextCheckpoint["caseId"].toString()
          == juce::String (newAnchorId));
    REQUIRE(nextCheckpoint["runs"].getArray()->size() == 1);
    CHECK(nextCheckpoint["runs"][0]["equator2A"].toString()
          == juce::String (newAnchorId + "/run-1-equator2-a.wav"));
    CHECK(nextCheckpoint["runs"][0]["solsticeB"].toString()
          == juce::String (newAnchorId + "/run-1-solstice-b.wav"));

    const auto casePath = *runDirectory / "completed" / "cases" / "0001.json";
    const auto original = juce::File (juce::String (casePath.wstring().c_str()))
        .loadFileAsString();
    juce::File (juce::String ((*runDirectory / "campaign.json").wstring().c_str()))
        .replaceWithText ("{}\n");
    CHECK_FALSE(openResumeDirectory (root, runId, error));
    CHECK(error.find ("canonical output") != std::string::npos);
    std::filesystem::remove (*runDirectory / "campaign.json");

    auto malformed = juce::JSON::parse (original);
    malformed["judgementInput"].getDynamicObject()->setProperty (
        "fingerprint", "foreign");
    REQUIRE(juce::File (juce::String (casePath.wstring().c_str()))
        .replaceWithText (juce::JSON::toString (malformed, true)));
    CHECK_THROWS(loadRecoveredSourceProgress (
        *runDirectory, runId, manifest, reference, runnerHash, manifestHash));
    REQUIRE(juce::File (juce::String (casePath.wstring().c_str()))
        .replaceWithText (original));

    auto wrongReference = recovered.batch.cases.front();
    wrongReference.result.evidence["engines"]["equator2"]
        .getDynamicObject()->setProperty ("vst3Sha256", "foreign-reference-hash");
    auto wrongReferenceCheckpoint = juce::JSON::parse (original);
    wrongReferenceCheckpoint.getDynamicObject()->setProperty (
        "judgementInput", differential::caseJudgementInput (
            wrongReference, 0, manifestHash,
            wrongReference.result.provenance));
    REQUIRE(juce::File (juce::String (casePath.wstring().c_str()))
        .replaceWithText (juce::JSON::toString (
            wrongReferenceCheckpoint, true)));
    CHECK_THROWS(loadRecoveredSourceProgress (
        *runDirectory, runId, manifest, reference, runnerHash, manifestHash));
    REQUIRE(juce::File (juce::String (casePath.wstring().c_str()))
        .replaceWithText (original));

    const auto wav = *runDirectory / exported.at (definition.id).front().equator2;
    std::ofstream changed (wav, std::ios::binary | std::ios::in);
    changed.seekp (60);
    changed.put ('X');
    changed.close();
    CHECK_THROWS(loadRecoveredSourceProgress (
        *runDirectory, runId, manifest, reference, runnerHash, manifestHash));
    exportPairs (*runDirectory, definition.id, host, native);

    const auto foreign = *runDirectory / "completed" / "cases" / "foreign.json";
    juce::File (juce::String (foreign.wstring().c_str())).replaceWithText ("{}\n");
    CHECK_THROWS(loadRecoveredSourceProgress (
        *runDirectory, runId, manifest, reference, runnerHash, manifestHash));
    std::filesystem::remove_all (root);
}

TEST_CASE("each listening run gets a new folder")
{
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "build" / "x64-release" / "listening-run-test";
    std::filesystem::remove_all (root);
    std::string error;
    const auto first = newRunDirectory (root, "20261213-000000Z-abc", error);
    REQUIRE(first);
    CHECK(std::filesystem::is_directory (*first));
    CHECK_FALSE(newRunDirectory (root, "20261213-000000Z-abc", error));
    CHECK(error.find ("already exists") != std::string::npos);
    for (const auto* id : {"", "..", "a/b", "a\\b", "C:x"})
        CHECK_FALSE(newRunDirectory (root, id, error));
    std::filesystem::remove_all (root);
}

TEST_CASE("listening index lists every case, anchor, and blocker")
{
    const auto campaign = juce::JSON::parse (R"({
        "cases": [
            {"id": "rendered", "family": "Sources", "status": "metric-pass",
             "firstFailure": null, "metrics": {}},
            {"id": "stopped", "family": "Effects", "status": "blocked",
             "firstFailure": {"stage": "solstice-compile", "message": "Route 2 cannot compile."},
             "metrics": {}}],
        "anchors": [{"id": "anchor-wavetable-default", "position": 0, "measured": true}]})");
    const ExportedCases exported {
        {"rendered", {{1, "rendered/run-1-equator2-a.wav", "rendered/run-1-solstice-b.wav"}}},
        {"anchor-wavetable-default-1", {{1, "anchor/run-1-equator2-a.wav",
                                         "anchor/run-1-solstice-b.wav"}}}};
    const auto index = listeningIndex (campaign, exported, "run");
    const auto* cases = index["cases"].getArray();
    REQUIRE(cases != nullptr);
    REQUIRE(cases->size() == 3);
    CHECK((*cases)[0]["runs"][0]["solsticeB"].toString() == "rendered/run-1-solstice-b.wav");
    CHECK(static_cast<int> ((*cases)[0]["pairCount"]) == 1);
    CHECK((*cases)[1]["runs"].size() == 0);
    CHECK(static_cast<int> ((*cases)[1]["pairCount"]) == 0);
    CHECK((*cases)[1]["firstFailure"]["message"].toString() == "Route 2 cannot compile.");
    CHECK((*cases)[2]["caseId"].toString() == "anchor-wavetable-default-1");
    CHECK((*cases)[2]["status"].toString() == "anchor");
    CHECK((*cases)[2]["runs"].size() == 1);
    CHECK(static_cast<int> ((*cases)[2]["pairCount"]) == 1);
}

TEST_CASE("shared campaign selects all 13 Chorus cases")
{
    const auto selected = selectedChorusManifest();
    REQUIRE(selected.size() == 13);
    CHECK(selected.front().id == "Chorus/slot-1/Effect 1 Type/4");
    CHECK(selected.back().id == "Chorus/slot-1/Effect 1 Chorus Dry / Wet/1");
    for (const auto& item : selected)
    {
        CHECK(item.family == differential::CaseFamily::Effects);
        CHECK(item.source == differential::CaseSource::PinkNoise);
        CHECK(item.effect == differential::CaseEffect::Chorus);
        CHECK(item.fieldIds.size() == 1);
        CHECK(item.parameters.size() == 1);
    }
}

TEST_CASE("shared campaign selects all 13 Room Reverb cases")
{
    const auto selected = selectedRoomReverbManifest();
    REQUIRE(selected.size() == 13);
    CHECK(selected.front().id == "Room Reverb/slot-1/Effect 1 Type/8");
    CHECK(selected.back().id
          == "Room Reverb/slot-1/Effect 1 Room Reverb Dry / Wet/1");
    for (const auto& item : selected)
    {
        CHECK(item.family == differential::CaseFamily::Effects);
        CHECK(item.source == differential::CaseSource::PinkNoise);
        CHECK(item.effect == differential::CaseEffect::RoomReverb);
        CHECK(item.fieldIds.size() == 1);
        CHECK(item.parameters.size() == 1);
    }
    CHECK(std::count_if (
        selected.begin(), selected.end(), roomDryWetSelfControl) == 1);
}

TEST_CASE("shared campaign selects all 44 Model Distortion cases")
{
    const auto selected = selectedModelDistortionManifest();
    REQUIRE(selected.size() == 44);
    CHECK(selected.front().id == "Model Dist/slot-1/Effect 1 Type/12");
    CHECK(selected.back().id
          == "Model Dist/slot-1/Effect 1 Model Distortion Dry / Wet/1");
    for (const auto& item : selected)
    {
        CHECK(item.family == differential::CaseFamily::Effects);
        CHECK(item.source == differential::CaseSource::PinkNoise);
        CHECK(item.effect == differential::CaseEffect::ModelDistortion);
        CHECK(item.fieldIds.size() == 1);
        CHECK(item.parameters.size() == 1);
    }
}

TEST_CASE("shared campaign selects all 24 Flanger cases and eight audible controls")
{
    const auto selected = selectedFlangerManifest();
    REQUIRE(selected.size() == 24);
    CHECK(selected.front().id == "Flanger/slot-1/Effect 1 Type/13");
    CHECK(selected.back().id
          == "Flanger/slot-1/Effect 1 Flanger Dry / Wet/1");
    for (const auto& item : selected)
    {
        CHECK(item.family == differential::CaseFamily::Effects);
        CHECK(item.source == differential::CaseSource::PinkNoise);
        CHECK(item.effect == differential::CaseEffect::Flanger);
        CHECK(item.fieldIds.size() >= 4);
        CHECK(item.parameters.size() == 1);
    }
    CHECK(std::count_if (
        selected.begin(), selected.end(),
        [] (const auto& item) { return ! item.controlCaseId.empty(); }) == 8);
}

TEST_CASE("shared campaign selects all 27 Phaser cases and nine audible controls")
{
    const auto selected = selectedPhaserManifest();
    REQUIRE(selected.size() == 27);
    CHECK(selected.front().id == "Phaser/slot-1/Effect 1 Type/14");
    CHECK(selected.back().id == "Phaser/slot-1/Effect 1 Phaser Stages/3");
    for (const auto& item : selected)
    {
        CHECK(item.family == differential::CaseFamily::Effects);
        CHECK(item.source == differential::CaseSource::PinkNoise);
        CHECK(item.effect == differential::CaseEffect::Phaser);
        CHECK_FALSE(item.fieldIds.empty());
        CHECK(item.fieldIds.size() == item.parameters.size());
    }
    CHECK(std::count_if (
        selected.begin(), selected.end(),
        [] (const auto& item) { return ! item.controlCaseId.empty(); }) == 9);
}

bool isDryWetSelfControl (const differential::EffectCase& item)
{
    const auto prefix = item.type == preset::EffectType::ModelDist
        ? "Model Distortion" : item.family;
    return item.field == "Effect " + std::to_string (item.slot) + " "
        + prefix + " Dry / Wet" && item.value == "0";
}

std::shared_ptr<const preset::PresetDocument> buildPairedDryPreset (
    std::shared_ptr<const preset::PresetDocument> document,
    const differential::EffectCase& item)
{
    const auto prefix = item.type == preset::EffectType::ModelDist
        ? "Model Distortion" : item.family;
    const auto field = "Effect " + std::to_string (item.slot) + " "
        + prefix + " Dry / Wet";
    if (const auto* value = parameterValue (*document, field);
        value != nullptr && value->value.value == "0")
        return document;
    std::string error;
    const auto edited = applyPlan (
        *document, preset::planParamValue (*document, field, "0"), error);
    REQUIRE_MESSAGE(edited, error);
    return edited;
}

double repeatResidualRms (const std::vector<RenderResult>& renders,
                          const std::vector<int>& latencies)
{
    REQUIRE(renders.size() == latencies.size());
    if (renders.size() < 2)
        return 0.0;
    auto maximum = 0.0;
    REQUIRE(latencies.front() >= 0);
    for (std::size_t run = 1; run < renders.size(); ++run)
    {
        REQUIRE(latencies[run] >= 0);
        maximum = std::max (maximum, residualRms (
            renders.front(), renders[run],
            preRollFrames + static_cast<std::size_t> (latencies.front()),
            preRollFrames + static_cast<std::size_t> (latencies[run]), frames));
    }
    return maximum;
}

TEST_CASE("Big Reverb family matrix diagnostic")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    const auto runId = exportRunId() + "-reverb";
    std::string exportError;
    const auto runDirectory = newRunDirectory (exportRoot(), runId, exportError);
    if (! runDirectory)
        FAIL(exportError);
    AlignedWavExporter wavExport (*runDirectory);
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (
        referenceModule, referencePath, false);
    const synth::LocalAssetResolver assets ({}, {});
    const auto& manifest = differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    REQUIRE(pink != manifest.end());
    const auto base = buildPreset (*pink);
    REQUIRE_MESSAGE(base.ok(), base.error);
    const juce::File root (SOLSTICE_SOURCE_DIR);
    const auto allCases = effectCases (root);
    std::vector<EffectCase> selected;
    for (const auto& item : allCases)
        if (item.family == "Big Reverb")
        {
            const juce::String filter (
                std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER")
                    ? std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") : "");
            if (filter.isEmpty() || juce::String (item.family).containsIgnoreCase (filter)
                || juce::String (item.id()).containsIgnoreCase (filter))
                selected.push_back (item);
        }
    REQUIRE_FALSE(selected.empty());
    for (const auto* family : {"Big Reverb"})
    {
        const auto hasFamily = std::any_of (
            selected.begin(), selected.end(),
            [family] (const auto& item) { return item.family == family; });
        const auto hasDry = std::any_of (
            selected.begin(), selected.end(),
            [family] (const auto& item)
            {
                return item.family == family
                    && item.field.find (" Dry / Wet") != std::string::npos
                    && item.value == "0";
            });
        if (hasFamily && ! hasDry)
        {
            const auto dry = std::find_if (
                allCases.begin(), allCases.end(),
                [family] (const auto& item)
                {
                    return item.family == family
                        && item.field.find (" Dry / Wet") != std::string::npos
                        && item.value == "0";
                });
            REQUIRE(dry != allCases.end());
            selected.push_back (*dry);
        }
    }
    const auto repeatsValue = std::getenv ("SOLSTICE_REVERB_REPEATS");
    const auto repeatCount = repeatsValue == nullptr
        ? stochasticRepeats : std::max<std::size_t> (2, std::stoull (repeatsValue));
    const auto midi = fixedMidi (MidiFixture::Velocity);
    const auto definitionFor = [] (const EffectCase& item)
    {
        return DifferentialCase {item.id(), CaseFamily::Effects, CaseSource::PinkNoise,
                                 CaseEffect::None, MidiFixture::Velocity, {item.field}};
    };
    struct Rendered
    {
        EffectCase item;
        std::shared_ptr<const preset::PresetDocument> document;
        std::shared_ptr<const preset::PresetDocument> pairedDryDocument;
        synth::EffectRackConfig rack;
        RenderBatch reference;
        RenderBatch pairedDryReference;
        RenderBatch native;
        std::string documentHash;
        std::string pairedDryDocumentHash;
    };
    std::vector<Rendered> rendered;
    for (const auto& item : selected)
    {
        CAPTURE(item.id());
        auto document = buildEffectPreset (base.value->document, item);
        const auto compiled = synth::compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        auto pairedDryDocument = buildPairedDryPreset (document, item);
        const auto documentHash = solstice::win::sha256Bytes (*document->bytes());
        const auto pairedDryDocumentHash =
            solstice::win::sha256Bytes (*pairedDryDocument->bytes());
        REQUIRE_MESSAGE(documentHash.status.ok, documentHash.status.message);
        REQUIRE_MESSAGE(pairedDryDocumentHash.status.ok, pairedDryDocumentHash.status.message);
        const auto definition = definitionFor (item);
        Rendered entry {item, std::move (document), std::move (pairedDryDocument),
                        compiled.preset->effects, {}, {}, {}, documentHash.sha256,
                        pairedDryDocumentHash.sha256};
        std::string error;
        bool readbacksMatch = true;
        ReferenceReadback readback;
        PerformanceReadback performance;
        entry.reference = renderReferenceBatch (
            reference, *entry.document, definition, midi, readback, performance,
            repeatCount, error, readbacksMatch);
        REQUIRE_MESSAGE(error.empty(), error);
        REQUIRE(readbacksMatch);
        if (! isDryWetSelfControl (item))
        {
            ReferenceReadback pairedDryReadback;
            PerformanceReadback pairedDryPerformance;
            bool pairedDryReadbacksMatch = true;
            entry.pairedDryReference = renderReferenceBatch (
                reference, *entry.pairedDryDocument, definition, midi,
                pairedDryReadback, pairedDryPerformance, repeatCount, error,
                pairedDryReadbacksMatch);
            REQUIRE_MESSAGE(error.empty(), error);
            REQUIRE(pairedDryReadbacksMatch);
        }
        for (std::size_t run = 0; run < repeatCount; ++run)
        {
            entry.native.renders.push_back (
                renderNative (*compiled.preset, midi, performanceSnapshot (std::nullopt)));
            entry.native.hash.push_back (hashRender (entry.native.renders.back()));
            entry.native.latency.push_back (0);
        }
        rendered.push_back (std::move (entry));
    }

    const RenderResult* sourceIdentityInput = nullptr;
    std::string sourceIdentityCase;
    for (const auto& entry : rendered)
    {
        if (isDryWetSelfControl (entry.item)
            || entry.pairedDryReference.renders.empty())
            continue;
        if (sourceIdentityInput == nullptr)
        {
            sourceIdentityInput = &entry.pairedDryReference.renders.front();
            sourceIdentityCase = entry.item.id();
        }
        break;
    }

    juce::Array<juce::var> evidence;
    std::size_t parityCaseCount = 0, parityPassCount = 0;
    std::size_t selfControlCount = 0, selfControlPassCount = 0;
    std::size_t exactSolsticeRepeatCount = 0, sourceIdentityPassCount = 0;
    std::vector<double> parityResiduals, parityResidualRatios;
    for (const auto& entry : rendered)
    {
        const auto selfControl = isDryWetSelfControl (entry.item);
        const auto& pairedInput = selfControl
            ? entry.reference : entry.pairedDryReference;
        REQUIRE(pairedInput.renders.size() == repeatCount);
        std::vector<Features> measuredReference, measuredNative;
        std::vector<Features> isolatedNative;
        std::vector<RenderResult> isolatedRenders;
        auto maxEndToEndResidual = 0.0;
        auto maxIsolatedResidual = 0.0;
        auto candidateRms = 0.0;
        for (std::size_t run = 0; run < repeatCount; ++run)
        {
            REQUIRE(entry.reference.latency[run] == pairedInput.latency[run]);
            const auto referenceStart = preRollFrames
                + static_cast<std::size_t> (entry.reference.latency[run]);
            const auto referenceMeasurement = measure (
                entry.reference.renders[run], referenceStart, frames, soft, loud);
            const auto nativeMeasurement = measure (
                entry.native.renders[run], preRollFrames, frames, soft, loud);
            REQUIRE(referenceMeasurement);
            REQUIRE(nativeMeasurement);
            auto rack = renderEffectRack (
                pairedInput.renders[run], entry.rack);
            const auto isolatedMeasurement = measure (
                rack, referenceStart, frames, soft, loud);
            REQUIRE(isolatedMeasurement);
            auto referenceFeatures = *referenceMeasurement;
            auto nativeFeatures = *nativeMeasurement;
            auto isolatedFeatures = *isolatedMeasurement;
            addPostNoteOffMetrics (
                referenceFeatures, entry.reference.renders[run],
                referenceStart);
            addPostNoteOffMetrics (
                nativeFeatures, entry.native.renders[run], preRollFrames);
            addPostNoteOffMetrics (
                isolatedFeatures, rack, referenceStart);
            measuredReference.push_back (std::move (referenceFeatures));
            measuredNative.push_back (std::move (nativeFeatures));
            isolatedNative.push_back (std::move (isolatedFeatures));
            maxIsolatedResidual = std::max (maxIsolatedResidual,
                residualRms (entry.reference.renders[run], rack,
                             referenceStart, referenceStart, frames));
            candidateRms = std::max (
                candidateRms, sampleRms (rack, referenceStart, frames));
            maxEndToEndResidual = std::max (maxEndToEndResidual,
                residualRms (entry.reference.renders[run],
                             entry.native.renders[run],
                             referenceStart, preRollFrames, frames));
            isolatedRenders.push_back (std::move (rack));
        }
        const auto metrics =
            compareSingleRealization (measuredReference, measuredNative);
        const auto isolatedMetrics =
            compareSingleRealization (measuredReference, isolatedNative);
        const auto referenceStart = preRollFrames
            + static_cast<std::size_t> (entry.reference.latency.front());
        const auto referenceRms = sampleRms (
            entry.reference.renders.front(), referenceStart, frames);
        const auto endToEndResidualRatio = maxEndToEndResidual
            / std::max (referenceRms, differential::silenceFloor);
        auto object = std::make_unique<juce::DynamicObject>();
        object->setProperty ("case", juce::String (entry.item.id()));
        object->setProperty ("family", juce::String (entry.item.family));
        object->setProperty ("presetSha256", juce::String (entry.documentHash));
        object->setProperty (
            "pairedDryPresetSha256", juce::String (entry.pairedDryDocumentHash));
        object->setProperty (
            "pairedInputPolicy", "same preset settings with effect Dry / Wet set to zero");
        juce::Array<juce::var> pairedInputHashes;
        for (const auto& hash : pairedInput.hash)
            pairedInputHashes.add (juce::String (hash));
        object->setProperty ("pairedDryRenderSha256", pairedInputHashes);
        object->setProperty ("isolatedResidualRms", maxIsolatedResidual);
        object->setProperty ("referenceRms", referenceRms);
        object->setProperty ("candidateRms", candidateRms);
        object->setProperty ("endToEndResidualRms", maxEndToEndResidual);
        object->setProperty ("endToEndResidualRatio", endToEndResidualRatio);
        juce::Array<juce::var> scalar;
        for (const auto& metric : metrics)
        {
            auto measured = scalarEvidence (metric);
            measured.getDynamicObject()->setProperty ("name", juce::String (metric.name));
            scalar.add (std::move (measured));
        }
        object->setProperty ("metrics", scalar);
        juce::Array<juce::var> isolated;
        for (const auto& metric : isolatedMetrics)
        {
            auto measured = scalarEvidence (metric);
            measured.getDynamicObject()->setProperty ("name", juce::String (metric.name));
            isolated.add (std::move (measured));
        }
        object->setProperty ("isolatedMetrics", isolated);
        const auto exactRepeatsPassed = exactRepeats (entry.native.renders);
        const auto exactReferenceRepeats = exactRepeats (entry.reference.renders);
        const auto exactPairedInputRepeats = exactRepeats (pairedInput.renders);
        const auto exactIsolatedRepeats = exactRepeats (isolatedRenders);
        const auto audible = std::none_of (
            measuredReference.begin(), measuredReference.end(),
            [] (const Features& measured) { return measured.silent; })
            && std::none_of (
                measuredNative.begin(), measuredNative.end(),
                [] (const Features& measured) { return measured.silent; })
            && std::none_of (
                isolatedNative.begin(), isolatedNative.end(),
                [] (const Features& measured) { return measured.silent; });
        const auto directMetricsComplete = completeMetricSet (
                measuredReference, measuredNative, metrics);
        const auto transferMetricsComplete = completeMetricSet (
                measuredReference, isolatedNative, isolatedMetrics);
        const auto tailMetricsComplete = completeTailMetrics (isolatedMetrics);
        const auto transferMetricPass = transferMetricsComplete && tailMetricsComplete
            && std::all_of (
                isolatedMetrics.begin(), isolatedMetrics.end(),
                [] (const MetricResult& metric) { return metric.matches(); });
        const auto endToEndPass = ! metrics.empty() && std::all_of (
            metrics.begin(), metrics.end(),
            [] (const MetricResult& metric) { return metric.matches(); });
        const auto isolatedResidualRatio = maxIsolatedResidual
            / std::max (referenceRms, differential::silenceFloor);
        const auto referenceRepeatResidual = repeatResidualRms (
            entry.reference.renders, entry.reference.latency);
        const auto pairedInputRepeatResidual = repeatResidualRms (
            pairedInput.renders, pairedInput.latency);
        const auto isolatedRepeatLatencies =
            std::vector<int> (isolatedRenders.size(), entry.reference.latency.front());
        const auto isolatedRepeatResidual = repeatResidualRms (
            isolatedRenders, isolatedRepeatLatencies);
        const auto isolatedResidualNoiseRms = referenceRepeatResidual
            + pairedInputRepeatResidual + isolatedRepeatResidual;
        const auto isolatedResidualBoundRms =
            isolatedResidualNoiseRms + differential::silenceFloor;
        const auto isolatedResidualBound = isolatedResidualBoundRms
            / std::max (referenceRms, differential::silenceFloor);
        const auto isolatedResidualPass =
            maxIsolatedResidual <= isolatedResidualBoundRms;
        const auto sourceSampleIdentity = ! selfControl && sourceIdentityInput != nullptr
            && std::all_of (pairedInput.renders.begin(), pairedInput.renders.end(),
                [sourceIdentityInput] (const auto& render)
                { return exactRender (*sourceIdentityInput, render); });
        const auto nonemptyMetrics = directMetricsComplete
            && transferMetricsComplete && tailMetricsComplete;
        const auto transferPass = sourceSampleIdentity && transferMetricPass
            && isolatedResidualPass;
        const auto casePass = ! selfControl && exactRepeatsPassed
            && exactReferenceRepeats && exactPairedInputRepeats
            && exactIsolatedRepeats && audible && nonemptyMetrics && transferPass;
        const auto selfControlPass = selfControl && exactRepeatsPassed
            && exactReferenceRepeats && exactPairedInputRepeats
            && exactIsolatedRepeats && audible && nonemptyMetrics
            && transferMetricPass && isolatedResidualPass;
        exactSolsticeRepeatCount += exactRepeatsPassed ? 1 : 0;
        if (selfControl)
        {
            ++selfControlCount;
            selfControlPassCount += selfControlPass ? 1 : 0;
        }
        else
        {
            ++parityCaseCount;
            parityPassCount += casePass ? 1 : 0;
            sourceIdentityPassCount += sourceSampleIdentity ? 1 : 0;
            parityResiduals.push_back (maxIsolatedResidual);
            parityResidualRatios.push_back (isolatedResidualRatio);
        }
        object->setProperty ("exactSolsticeRepeats", exactRepeatsPassed);
        object->setProperty ("exactReferenceRepeats", exactReferenceRepeats);
        object->setProperty ("exactPairedInputRepeats", exactPairedInputRepeats);
        object->setProperty ("exactIsolatedRepeats", exactIsolatedRepeats);
        object->setProperty ("audible", audible);
        object->setProperty ("sourceSampleIdentity", sourceSampleIdentity);
        object->setProperty ("directMetricsComplete", directMetricsComplete);
        object->setProperty ("transferMetricsComplete", transferMetricsComplete);
        object->setProperty ("tailMetricsComplete", tailMetricsComplete);
        object->setProperty ("transferMetricPass", transferMetricPass);
        object->setProperty ("isolatedMetricPass", transferMetricPass);
        object->setProperty ("endToEndMetricPass", endToEndPass);
        object->setProperty ("isolatedResidualNoiseRms", isolatedResidualNoiseRms);
        object->setProperty ("isolatedResidualBoundRms", isolatedResidualBoundRms);
        object->setProperty ("isolatedResidualBound", isolatedResidualBound);
        object->setProperty ("isolatedResidualRatio", isolatedResidualRatio);
        object->setProperty ("isolatedResidualPass", isolatedResidualPass);
        object->setProperty ("nonemptyMetrics", nonemptyMetrics);
        object->setProperty ("usesIsolatedTransfer", ! selfControl);
        object->setProperty ("selfControl", selfControl);
        object->setProperty ("parityEligible", ! selfControl);
        object->setProperty ("transferPass", transferPass);
        object->setProperty ("casePass", casePass);
        object->setProperty ("selfControlPass", selfControl ? selfControlPass : false);
        CHECK(selfControl ? selfControlPass : casePass);
        if (wavExport.active())
        {
            auto failureMetric = std::string {};
            for (const auto& metric : isolatedMetrics)
                if (! metric.matches())
                {
                    failureMetric = metric.name;
                    break;
                }
            if (failureMetric.empty() && ! isolatedResidualPass)
                failureMetric = "isolatedResidualRms";
            const auto outcome = selfControl
                ? selfControlPass ? "self-control-pass" : "mismatch"
                : casePass ? "parity-pass" : "mismatch";
            for (std::size_t run = 0; run < repeatCount; ++run)
                REQUIRE(wavExport.addPair (
                    entry.item.id(), entry.item.family, outcome, failureMetric, run,
                    entry.reference.renders[run],
                    preRollFrames + static_cast<std::size_t> (
                        entry.reference.latency[run]),
                    entry.native.renders[run], preRollFrames));
        }
        evidence.add (juce::var (object.release()));
        if (const auto* directory = std::getenv ("SOLSTICE_REVERB_DUMP_DIR"))
        {
            std::filesystem::create_directories (directory);
            const auto prefix = std::filesystem::path (directory)
                / (entry.item.family + "-" + std::to_string (evidence.size() - 1) + ".f32");
            std::ofstream output (prefix, std::ios::binary);
            output.write (reinterpret_cast<const char*> (
                              entry.reference.renders.front().interleavedSamples.data()),
                          static_cast<std::streamsize> (
                              entry.reference.renders.front().interleavedSamples.size()
                              * sizeof (float)));
            std::ofstream candidate (prefix.string() + ".candidate", std::ios::binary);
            candidate.write (reinterpret_cast<const char*> (
                                 isolatedRenders.front().interleavedSamples.data()),
                             static_cast<std::streamsize> (
                                 isolatedRenders.front().interleavedSamples.size()
                                 * sizeof (float)));
        }
        std::cout << entry.item.id() << ": isolatedResidualRms="
                  << maxIsolatedResidual << '\n';
    }
    const auto mean = [] (const std::vector<double>& values)
    {
        double sum = 0.0;
        for (const auto value : values)
            sum += value;
        return values.empty() ? 0.0 : sum / static_cast<double> (values.size());
    };
    const auto maximum = [] (const std::vector<double>& values)
    {
        return values.empty() ? 0.0
            : *std::max_element (values.begin(), values.end());
    };
    auto report = std::make_unique<juce::DynamicObject>();
    report->setProperty ("schemaVersion", 3);
    report->setProperty ("repeatCount", static_cast<int> (repeatCount));
    report->setProperty (
        "realizationPolicy",
        "deterministic single realization; fresh-instance repeats are determinism checks");
    report->setProperty (
        "metricPolicy",
        "complete paired and render-level transfer metrics, including level and decay in four segments after both note-offs");
    report->setProperty (
        "sourceInputPolicy",
        "Each residual uses a fresh Equator2 Dry / Wet zero render from the same case UUID and source settings."
        " Exact full-render equality across parity-case dry inputs proves one deterministic source realization.");
    report->setProperty (
        "sourceIdentityAnchorCase", juce::String (sourceIdentityCase));
    report->setProperty ("caseCount", static_cast<int> (rendered.size()));
    report->setProperty ("parityCaseCount", static_cast<int> (parityCaseCount));
    report->setProperty ("parityPassCount", static_cast<int> (parityPassCount));
    report->setProperty (
        "sourceIdentityPassCount", static_cast<int> (sourceIdentityPassCount));
    report->setProperty ("selfControlCount", static_cast<int> (selfControlCount));
    report->setProperty ("selfControlPassCount", static_cast<int> (selfControlPassCount));
    report->setProperty (
        "exactSolsticeRepeatCount", static_cast<int> (exactSolsticeRepeatCount));
    report->setProperty ("meanIsolatedResidualRms", mean (parityResiduals));
    report->setProperty ("maxIsolatedResidualRms", maximum (parityResiduals));
    report->setProperty ("meanIsolatedResidualRatio", mean (parityResidualRatios));
    report->setProperty ("maxIsolatedResidualRatio", maximum (parityResidualRatios));
    report->setProperty ("cases", evidence);
    const auto output = std::getenv ("SOLSTICE_REVERB_OUTPUT")
        ? juce::File (std::getenv ("SOLSTICE_REVERB_OUTPUT"))
        : juce::File (juce::String (runDirectory->wstring().c_str()))
              .getChildFile ("reverb-family-matrix.json");
    REQUIRE(output.replaceWithText (juce::JSON::toString (juce::var (report.release()), true)
                                    + "\n"));
    REQUIRE(wavExport.writeIndex ("reverb-index.json"));
    std::cout << "Local report: "
              << wavExport.directory().generic_string() << '\n';
    CHECK(rendered.size() == selected.size());

}

TEST_CASE("effect matrix fixtures")
{
    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    REQUIRE(pink != manifest.end());
    const auto base = buildPreset (*pink);
    REQUIRE_MESSAGE(base.ok(), base.error);

    const juce::File root (SOLSTICE_SOURCE_DIR);
    const auto path = root.getChildFile (
        R"(test-data\equator2-2.0.11\evidence\equator2-differential-effects\equator2-effect-fixtures.jsonl)");
    juce::StringArray lines;
    path.readLines (lines);
    std::map<std::string, juce::var> frozen;
    for (const auto& line : lines)
    {
        if (line.isEmpty())
            continue;
        const auto row = juce::JSON::parse (line);
        REQUIRE(row.isObject());
        REQUIRE(frozen.emplace (row["case"].toString().toStdString(), row).second);
    }
    REQUIRE(frozen.size() == 556);
    const synth::LocalAssetResolver assets ({}, {});
    std::set<std::pair<std::string, std::string>> settings;
    std::size_t accepted = 0;
    std::size_t noiseGateCases = 0;
    const auto events = differential::fixedMidi (differential::MidiFixture::Velocity);
    const synth::PerformanceSnapshot performance;
    const auto empty = buildEffectPreset (
        base.value->document, {"Chorus Control", "Effect 1 Type", "0"});
    const auto emptyCompiled = solstice::synth::compileRuntimePreset (*empty, assets);
    REQUIRE(emptyCompiled.preset);
    const auto dry = renderNative (*emptyCompiled.preset, events, performance);
    std::map<std::string, std::vector<float>> chorusMin;
    std::size_t chorusCases = 0;
    std::map<std::pair<std::string, std::string>, std::vector<float>> utilityRenders;
    std::size_t utilityCases = 0;
    for (const auto& item : differential::effectCases (root))
    {
        CAPTURE(item.id());
        auto expected = frozen.extract (item.id());
        REQUIRE_FALSE(expected.empty());
        const auto document = buildEffectPreset (base.value->document, item);
        const auto hash = solstice::win::sha256Bytes (*document->bytes());
        REQUIRE_MESSAGE(hash.status.ok, hash.status.message);
        const auto& row = expected.mapped();
        CHECK(hash.sha256 == row["presetSha256"].toString().toStdString());
        CHECK(document->uuid().value == row["presetUuid"].toString().toStdString());
        REQUIRE(document->effectSlots().size() == 12);
        for (std::size_t slot = 0; slot < document->effectSlots().size(); ++slot)
            CHECK(document->effectSlots()[slot].categoryId.value
                == row["slotCategories"][static_cast<int> (slot)].toString().toStdString());
        const auto* field = parameterValue (*document, item.field);
        REQUIRE(field != nullptr);
        CHECK(juce::String (field->value.value).getDoubleValue()
            == juce::String (item.value).getDoubleValue());
        if (item.family.find ("Rack") != 0 && item.field != "Effect 1 Type")
            settings.emplace (item.family, item.field);
        const auto compiled = synth::compileRuntimePreset (*document, assets);
        accepted += compiled.preset.has_value();
        if (item.family == "Noise Gate")
        {
            ++noiseGateCases;
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            const auto& runtimeSlot = compiled.preset->effects.slots[item.slot - 1];
            REQUIRE(runtimeSlot.type == synth::EffectType::NoiseGate);
            REQUIRE(runtimeSlot.enabled);
            const auto* enabled = parameterValue (*document,
                "Effect " + std::to_string (item.slot) + " Enabled");
            REQUIRE(enabled != nullptr);
            CHECK(enabled->value.value == "1.0");
            CHECK(row["slotEnabled"][static_cast<int> (item.slot - 1)].operator bool() == false);
            CHECK(row["slotEnabled"][5].operator bool() == true);
        }
        if (item.family == "Chorus")
        {
            ++chorusCases;
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            const auto& slot = compiled.preset->effects.slots[item.slot - 1];
            CHECK(slot.enabled);
            CHECK(slot.type == solstice::synth::EffectType::Chorus);
            auto render = renderNative (*compiled.preset, events, performance);
            CHECK(render.interleavedSamples
                == renderNative (*compiled.preset, events, performance).interleavedSamples);
            const auto zeroMix = item.field == "Effect 1 Chorus Dry / Wet" && item.value == "0";
            CHECK((render.interleavedSamples == dry.interleavedSamples) == zeroMix);
            if (item.value == "0")
                chorusMin.emplace (item.field, std::move (render.interleavedSamples));
            else if (item.value == "1")
                CHECK(render.interleavedSamples != chorusMin.at (item.field));
        }
        if (item.family == "Utility Gain")
        {
            ++utilityCases;
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            const auto* enabled = parameterValue (*document, "Effect 1 Enabled");
            REQUIRE(enabled != nullptr);
            const bool enabledValue =
                enabled->value.value == "1.0" || enabled->value.value == "1";
            CHECK(enabledValue);
            CHECK(static_cast<bool> (row["slotEnabled"][5]));
            CHECK(compiled.preset->effects.slots[0].enabled);
            CHECK(compiled.preset->effects.slots[0].type
                  == solstice::synth::EffectType::UtilityGain);
            auto render = renderNative (*compiled.preset, events, performance);
            CHECK(render.interleavedSamples
                  == renderNative (*compiled.preset, events, performance).interleavedSamples);
            utilityRenders.emplace (
                std::make_pair (item.field, item.value),
                std::move (render.interleavedSamples));
        }
    }
    CHECK(frozen.empty());
    CHECK(settings.size() == 146);
    std::cout << "Frozen effect fixtures: 556; native compile accepted: " << accepted
              << "; native compile rejected: " << 556 - accepted << '\n';
    CHECK(chorusCases == 13);
    CHECK(chorusMin.size() == 4);
    CHECK(utilityCases == 18);
    CHECK(utilityRenders.size() == utilityCases);
    const auto utility = [&] (const char* field, const char* value)
        -> const std::vector<float>&
    {
        const auto found = utilityRenders.find ({field, value});
        REQUIRE(found != utilityRenders.end());
        return found->second;
    };
    const auto silent = [] (const std::vector<float>& render)
    {
        return std::all_of (
            render.begin(), render.end(),
            [] (float sample) { return std::abs (sample) <= differential::silenceFloor; });
    };
    CHECK(silent (utility ("Effect 1 Utility Gain", "0")));
    for (const auto& [field, control, values] : std::array {
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Gain", "0.5", {"0", "1"}},
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Pan", "0", {"-1", "1"}},
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Width", "0.5", {"0", "1"}},
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Phase Shift L", "0", {"1"}},
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Phase Shift R", "0", {"1"}},
             std::tuple<const char*, const char*, std::vector<const char*>> {
                 "Effect 1 Utility Output Config", "0", {"1", "2", "3"}}})
    {
        CAPTURE(field);
        for (const auto* value : values)
            CHECK(utility (field, control) != utility (field, value));
    }
    CHECK(noiseGateCases == 25);
}

TEST_CASE("capture Equator2 Compressor transfer")
{
    const auto* capture = std::getenv ("SOLSTICE_COMPRESSOR_CAPTURE");
    REQUIRE_MESSAGE(capture != nullptr,
        "Set SOLSTICE_COMPRESSOR_CAPTURE to a path inside the worktree.");
    REQUIRE_MESSAGE(capture[0] != '\0',
        "Set SOLSTICE_COMPRESSOR_CAPTURE to a nonempty worktree path.");
    const std::filesystem::path captureRoot (capture);
    std::filesystem::create_directories (captureRoot);

    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    REQUIRE(pink != manifest.end());
    const auto base = buildPreset (*pink);
    REQUIRE_MESSAGE(base.ok(), base.error);

    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary module;
    const auto reference = inspectReferencePlugin (module);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const auto events = differential::fixedMidi (differential::MidiFixture::Velocity);
    const auto empty = buildEffectPreset (
        base.value->document, {"Transfer", "Effect 1 Type", "0", 1, preset::EffectType::Empty});
    auto [dry, dryLatency] = renderEffectReference (reference, *empty, events);
    writeCapturedRender (captureRoot, "empty", dry, dryLatency);

    for (const auto& item : differential::effectCases (juce::File (SOLSTICE_SOURCE_DIR)))
    {
        if (item.family != "Compressor")
            continue;
        CAPTURE(item.id());
        const auto document = buildEffectPreset (base.value->document, item);
        auto [render, latency] = renderEffectReference (reference, *document, events);
        writeCapturedRender (captureRoot, item.id(), render, latency);
        std::cout << "Captured " << item.id() << '\n';
    }
}

TEST_CASE("run isolated Simple Delay transfer campaign")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const juce::File root (SOLSTICE_SOURCE_DIR);
    auto baseCase = std::find_if (
        differentialManifest().begin(), differentialManifest().end(),
        [] (const auto& item) { return item.id == "pink-noise-dry-strike"; });
    REQUIRE(baseCase != differentialManifest().end());
    const auto base = buildPreset (*baseCase);
    REQUIRE_MESSAGE(base.ok(), base.error);
    const auto artifacts = differential::openArtifactRun ("simple-delay-isolated");
    const synth::LocalAssetResolver assets ({}, {});
    const auto midi = differential::fixedMidi (MidiFixture::Velocity);
    const auto repeats = deterministicRepeats;
    const auto filter = juce::String (
        std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") ? std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") : "");
    std::vector<differential::EffectCase> selected;
    for (const auto& item : differential::effectCases (root))
        if (delayEffect (item)
            && (filter.isEmpty() || juce::String (item.family).containsIgnoreCase (filter)
                || juce::String (item.id()).containsIgnoreCase (filter)))
            selected.push_back (item);
    const auto addLinkOff = [&] (const std::string& field, const std::string& value)
    {
        differential::EffectCase item {
            "Simple Delay Link Off", field, value, 1, preset::EffectType::SimpleDelay,
            {
                {"Effect 1 LR Delay Link Enabled", "0"},
                {"Effect 1 Delay Left Length", "0"},
                {"Effect 1 Delay Right Length", "1"},
                {"Effect 1 Simple Delay Left Feedback", "0"},
                {"Effect 1 Simple Delay Right Feedback", "0.5"},
                {"Effect 1 Simple Delay Left Wet", "0"},
                {"Effect 1 Simple Delay Right Wet", "1"}
            }};
        item.context.erase (field);
        if (filter.isEmpty()
            || juce::String (item.family).containsIgnoreCase (filter)
            || juce::String (item.id()).containsIgnoreCase (filter))
            selected.push_back (std::move (item));
    };
    addLinkOff ("Effect 1 Delay Left Length", "0.25");
    addLinkOff ("Effect 1 Simple Delay Left Feedback", "1");
    addLinkOff ("Effect 1 Simple Delay Left Wet", "0.75");
    REQUIRE_FALSE(selected.empty());
    if (filter.isEmpty())
    {
        REQUIRE(selected.size() == 26);
        REQUIRE(std::count_if (selected.begin(), selected.end(),
            [] (const auto& item) { return item.family == "Simple Delay"; }) == 23);
    }
    const auto dryItem = differential::EffectCase {
        "Delay rack input", "Effect 1 Type", "0", 1, preset::EffectType::Empty};
    auto dryDefinition = delayDefinition (dryItem);
    const auto dryDocument = buildEffectPreset (base.value->document, dryItem);
    ReferenceReadback dryReadback;
    PerformanceReadback dryPerformance;
    std::string dryError;
    bool dryReadbackMatches = true;
    const auto dry = renderReferenceBatch (
        reference, *dryDocument, dryDefinition, midi, dryReadback, dryPerformance,
        deterministicRepeats, dryError, dryReadbackMatches);
    REQUIRE_MESSAGE(dryError.empty(), dryError);
    REQUIRE(dryReadbackMatches);
    REQUIRE(exactRepeats (dry.renders));
    const auto dryAudio = differential::exportRenderPair (
        artifacts, "Delay rack input", dry.renders, dry.latency, {}, {},
        preRollFrames, frames);
    REQUIRE(dryAudio["equator2"].getArray()->size() == deterministicRepeats);
    REQUIRE(dryAudio["solstice"].getArray()->isEmpty());

    std::map<std::string, std::map<std::string, int>> counts;
    juce::Array<juce::var> evidence;
    int rendered = 0;
    std::set<std::string> audioPaths;
    for (const auto& item : selected)
    {
        CAPTURE(item.id());
        std::cerr << "Rendering " << item.id() << '\n';
        const auto document = buildEffectPreset (base.value->document, item);
        const auto presetHash = solstice::win::sha256Bytes (*document->bytes());
        REQUIRE_MESSAGE(presetHash.status.ok, presetHash.status.message);
        const auto definition = delayDefinition (item);
        const auto compiled = synth::compileRuntimePreset (*document, assets);
        if (! compiled.preset)
        {
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty ("case", juce::String (item.id()));
            row->setProperty ("presetUuid", juce::String (document->uuid().value));
            row->setProperty ("presetSha256", juce::String (presetHash.sha256));
            row->setProperty ("status", "native-rejected");
            row->setProperty ("error", juce::String (compiled.errorMessage (*document)));
            row->setProperty ("audioFiles", differential::emptyAudioEvidence());
            evidence.add (juce::var (row.release()));
            ++counts[item.family]["native-rejected"];
            continue;
        }
        ReferenceReadback readback;
        PerformanceReadback performance;
        std::string referenceError;
        bool readbacksMatch = true;
        auto host = renderReferenceBatch (
            reference, *document, definition, midi, readback, performance,
            repeats, referenceError, readbacksMatch);
        if (referenceError.empty())
        {
            REQUIRE(host.latency == dry.latency);
            REQUIRE(sourceReadbackMatches (dryReadback, readback));
        }
        if (! referenceError.empty() || ! readbacksMatch)
        {
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty ("case", juce::String (item.id()));
            row->setProperty ("presetUuid", juce::String (document->uuid().value));
            row->setProperty ("presetSha256", juce::String (presetHash.sha256));
            row->setProperty ("status", "render-unavailable");
            row->setProperty (
                "error", juce::String (referenceError.empty()
                    ? "Equator2 did not return the effective delay state." : referenceError));
            row->setProperty ("audioFiles", differential::emptyAudioEvidence());
            evidence.add (juce::var (row.release()));
            ++counts[item.family]["render-unavailable"];
            continue;
        }
        RenderBatch native;
        native.renders.reserve (deterministicRepeats);
        native.hash.reserve (deterministicRepeats);
        native.latency = host.latency;
        for (std::size_t run = 0; run < deterministicRepeats; ++run)
        {
            REQUIRE(dry.hash[run] == hashRender (dry.renders[run]));
            native.renders.push_back (
                renderRack (compiled.preset->effects, dry.renders[run],
                            compiled.preset->presetGain));
            native.hash.push_back (hashRender (native.renders.back()));
        }
        CaseMeasurement measurement;
        measurement.exactSolsticeRepeats = exactRepeats (native.renders);
        const auto collect = [&] (const RenderBatch& batch, std::vector<Features>& output)
        {
            for (std::size_t run = 0; run < batch.renders.size(); ++run)
            {
                const auto latency = batch.latency[run];
                REQUIRE(latency >= 0);
                auto measured = differential::measure (
                    batch.renders[run],
                    preRollFrames + static_cast<std::size_t> (latency), frames, soft, loud);
                REQUIRE(measured.has_value());
                output.push_back (std::move (*measured));
            }
        };
        collect (host, measurement.equator2);
        collect (native, measurement.solstice);
        const auto judgement = judgeCase (measurement, {}, {});
        const auto residualRms = batchResidualRms (host, native);
        const auto residualTolerance =
            repeatResidualRms (host) + repeatResidualRms (native)
            + differential::silenceFloor;
        const auto residualMatches = residualRms <= residualTolerance;
        auto finalStatus = judgement.status;
        auto firstFailureStage = judgement.stage;
        auto firstFailure = judgement.message;
        if ((finalStatus == CaseStatus::MetricPass
             || finalStatus == CaseStatus::SilencePass
             || finalStatus == CaseStatus::AudiblePass)
            && ! residualMatches)
        {
            finalStatus = CaseStatus::Mismatch;
            firstFailureStage = "sample-residual";
            firstFailure = "residualRms";
        }
        REQUIRE(residualMatches);
        const auto passed = finalStatus == CaseStatus::MetricPass
            || finalStatus == CaseStatus::SilencePass
            || finalStatus == CaseStatus::AudiblePass;
        REQUIRE(passed);
        auto row = std::make_unique<juce::DynamicObject>();
        row->setProperty ("case", juce::String (item.id()));
        row->setProperty ("presetUuid", juce::String (document->uuid().value));
        row->setProperty ("presetSha256", juce::String (presetHash.sha256));
        row->setProperty ("family", juce::String (item.family));
        row->setProperty ("field", juce::String (item.field));
        row->setProperty ("value", juce::String (item.value));
        row->setProperty ("status", juce::String (statusName (finalStatus).data()));
        row->setProperty ("firstFailureStage", juce::String (firstFailureStage));
        row->setProperty ("firstFailure", juce::String (firstFailure));
        row->setProperty ("residualRms", residualRms);
        row->setProperty ("residualTolerance", residualTolerance);
        row->setProperty ("residualMatches", residualMatches);
        row->setProperty ("sameInputConstruction", true);
        row->setProperty ("inputReadbackMatches", true);
        row->setProperty ("targetLatencyFrames", host.latency[0]);
        row->setProperty ("dryInputLatencyFrames", dry.latency[0]);
        juce::Array<juce::var> inputHashes;
        for (const auto& hash : dry.hash)
            inputHashes.add (juce::String (hash));
        row->setProperty ("dryInputAudioSha256", inputHashes);
        const auto audio = differential::exportRenderPair (
            artifacts, item.id(), host.renders, host.latency,
            native.renders, native.latency, preRollFrames, frames);
        REQUIRE(audio["equator2"].getArray()->size() == repeats);
        REQUIRE(audio["solstice"].getArray()->size() == repeats);
        const auto* audioRuns = audio["runs"].getArray();
        REQUIRE(audioRuns != nullptr);
        REQUIRE(audioRuns->size() == repeats);
        for (const auto& audioRun : *audioRuns)
            for (const auto* field : {
                     "equator2WavSha256", "solsticeWavSha256",
                     "equator2TrimmedSha256", "solsticeTrimmedSha256"})
                REQUIRE(audioRun[field].toString().length() == 64);
        for (const auto& engine : {"equator2", "solstice"})
            for (const auto& path : *audio[engine].getArray())
                REQUIRE(audioPaths.insert (path.toString().toStdString()).second);
        row->setProperty ("audioFiles", audio);
        juce::Array<juce::var> metrics;
        for (const auto& metric : judgement.metrics)
        {
            auto data = std::make_unique<juce::DynamicObject>();
            data->setProperty ("name", juce::String (metric.name));
            data->setProperty ("equator2", metric.equator2);
            data->setProperty ("solstice", metric.solstice);
            data->setProperty ("difference", metric.difference());
            data->setProperty ("tolerance", metric.tolerance());
            data->setProperty ("matches", metric.matches());
            metrics.add (juce::var (data.release()));
        }
        auto residual = std::make_unique<juce::DynamicObject>();
        residual->setProperty ("name", "residualRms");
        residual->setProperty ("difference", residualRms);
        residual->setProperty ("tolerance", residualTolerance);
        residual->setProperty ("matches", residualMatches);
        metrics.add (juce::var (residual.release()));
        row->setProperty ("metrics", metrics);
        evidence.add (juce::var (row.release()));
        ++counts[item.family][std::string (statusName (finalStatus))];
        ++rendered;
    }
    REQUIRE(rendered > 0);
    if (filter.isEmpty())
    {
        REQUIRE(evidence.size() == selected.size());
        std::size_t baseRows = 0, baseWavs = 0;
        for (const auto& row : evidence)
            if (row["family"].toString() == "Simple Delay")
            {
                ++baseRows;
                baseWavs += row["audioFiles"]["equator2"].size();
                baseWavs += row["audioFiles"]["solstice"].size();
            }
        REQUIRE(baseRows == 23);
        REQUIRE(baseWavs == 92);
        REQUIRE(rendered == selected.size());
        REQUIRE(audioPaths.size() == static_cast<std::size_t> (rendered * 4));
        REQUIRE(
            artifacts.audioDirectory.findChildFiles (
                juce::File::findFiles, false, "*.wav").size()
            == audioPaths.size() + 2);
        const auto dryFiles = artifacts.audioDirectory.findChildFiles (
            juce::File::findFiles, false, "Delay_rack_input-*.wav");
        REQUIRE(dryFiles.size() == 2);
    }
    const auto output = artifacts.directory.getChildFile ("evidence.jsonl");
    juce::FileOutputStream stream (output);
    REQUIRE(stream.openedOk());
    REQUIRE(stream.setPosition (0));
    REQUIRE(stream.truncate().wasOk());
    for (const auto& row : evidence)
        REQUIRE(stream.writeText (juce::JSON::toString (row, true) + "\n", false, false, "\n"));
    stream.flush();
    REQUIRE(stream.getStatus().wasOk());
    REQUIRE(differential::writeHtmlReport (
        artifacts, "Solstice Simple Delay differential report", evidence));
    const auto reportFile = artifacts.directory.getChildFile ("report.html");
    const auto reportText = reportFile.loadFileAsString().toStdString();
    const auto occurrences = [&] (const std::string_view needle)
    {
        std::size_t count = 0;
        for (std::size_t position = 0;
             (position = reportText.find (needle, position)) != std::string::npos;
             position += needle.size())
            ++count;
        return count;
    };
    if (filter.isEmpty())
    {
        REQUIRE(occurrences ("class=\"case-row\"") == evidence.size());
        REQUIRE(occurrences ("<audio controls")
                == selected.size() * 2 * deterministicRepeats);
    }
    const auto runnerPath =
        juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto runnerHash = solstice::win::sha256File (
        runnerPath.getFullPathName().toStdString());
    REQUIRE_MESSAGE(runnerHash.status.ok, runnerHash.status.message);
    const auto evidenceHash = solstice::win::sha256File (
        output.getFullPathName().toStdString());
    const auto reportHash = solstice::win::sha256File (
        reportFile.getFullPathName().toStdString());
    REQUIRE_MESSAGE(evidenceHash.status.ok, evidenceHash.status.message);
    REQUIRE_MESSAGE(reportHash.status.ok, reportHash.status.message);
    auto index = std::make_unique<juce::DynamicObject>();
    index->setProperty ("schema", "solstice.differential-run-index");
    index->setProperty ("schemaVersion", 2);
    index->setProperty ("campaign", "simple-delay-isolated");
    index->setProperty ("sourceCommit", juce::String (solstice::buildCommitFull));
    index->setProperty ("sourceCommitShort", juce::String (solstice::buildCommit));
    index->setProperty ("sourceDirty", sourceTreeDirty());
    index->setProperty ("selectedCases", static_cast<int> (selected.size()));
    index->setProperty ("renderedCases", rendered);
    index->setProperty ("reportRows", evidence.size());
    index->setProperty ("pairedCaseWavCount", static_cast<int> (audioPaths.size()));
    index->setProperty ("dryInputWavCount",
        static_cast<int> (dryAudio["equator2"].getArray()->size()));
    index->setProperty ("runDirectory", artifacts.directory.getFullPathName());
    index->setProperty ("evidence", output.getFileName());
    index->setProperty ("evidenceSha256", juce::String (evidenceHash.sha256));
    index->setProperty ("report", reportFile.getFileName());
    index->setProperty ("reportSha256", juce::String (reportHash.sha256));
    auto referenceEvidence = std::make_unique<juce::DynamicObject>();
    referenceEvidence->setProperty ("plugin", "Equator2.vst3");
    referenceEvidence->setProperty ("version", juce::String (reference.version));
    referenceEvidence->setProperty (
        "vst3Sha256", juce::String (reference.hash));
    index->setProperty ("referenceEngine",
        juce::String ("Equator2.vst3 ") + juce::String (reference.version));
    index->setProperty ("reference", juce::var (referenceEvidence.release()));
    const auto midiHash = solstice::win::sha256Bytes (
        juce::JSON::toString (midiEvidence (midi)).toStdString());
    REQUIRE_MESSAGE(midiHash.status.ok, midiHash.status.message);
    const auto manifestHash = solstice::win::sha256File (
        root.getChildFile (
            "test-data/equator2-2.0.11/evidence/equator2-differential-effects/"
            "equator2-effect-fixtures.jsonl")
            .getFullPathName().toStdString());
    REQUIRE_MESSAGE(manifestHash.status.ok, manifestHash.status.message);
    auto inputs = std::make_unique<juce::DynamicObject>();
    inputs->setProperty ("manifestSha256", juce::String (manifestHash.sha256));
    inputs->setProperty ("midiSha256", juce::String (midiHash.sha256));
    inputs->setProperty ("repeatsPerEngine", static_cast<int> (repeats));
    juce::Array<juce::var> dryInputHashes;
    for (const auto& hash : dry.hash)
        dryInputHashes.add (juce::String (hash));
    inputs->setProperty ("dryInputAudioSha256", dryInputHashes);
    inputs->setProperty ("dryInputAudio", dryAudio);
    index->setProperty ("inputs", juce::var (inputs.release()));
    juce::Array<juce::var> caseBindings;
    for (const auto& row : evidence)
    {
        auto binding = std::make_unique<juce::DynamicObject>();
        for (const auto* field : {
                 "case", "family", "field", "value", "status",
                 "presetUuid", "presetSha256", "sameInputConstruction",
                 "inputReadbackMatches", "targetLatencyFrames",
                 "dryInputLatencyFrames", "dryInputAudioSha256",
                 "residualRms", "residualTolerance", "strictResidualRms",
                 "strictResidualTolerance", "strictResidualMatches",
                 "exactZeroMix", "exactSolsticeRepeats", "repeatsPerEngine"})
            binding->setProperty (field, row[field]);
        binding->setProperty ("audioFiles", row["audioFiles"]);
        caseBindings.add (juce::var (binding.release()));
    }
    index->setProperty ("cases", caseBindings);
    auto runner = std::make_unique<juce::DynamicObject>();
    runner->setProperty ("path", runnerPath.getFullPathName());
    runner->setProperty ("sha256", juce::String (runnerHash.sha256));
    index->setProperty ("executable", juce::var (runner.release()));
    index->setProperty (
        "sources", sourceHashEvidence ({
            "src/synth/EffectRack.cpp",
            "src/synth/EffectRack.h",
            "src/synth/ModelDelayLongTransfer.inc",
            "src/synth/RuntimePreset.cpp",
            "src/synth/RuntimePreset.h",
            "src/host/HostSession.cpp",
            "src/host/HostSession.h",
            "src/plugin/SolsticeAudioProcessor.cpp",
            "tests/host/DifferentialProof.cpp",
            "tests/host/DifferentialArtifacts.h",
            "tests/host/DifferentialArtifactTests.cpp",
            "tests/host/DifferentialCampaign.cpp"
        }));
    index->setProperty ("dryInputWavFiles", dryAudio["equator2"]);
    const auto indexFile = artifacts.directory.getChildFile ("index.json");
    REQUIRE(indexFile.replaceWithText (
        juce::JSON::toString (juce::var (index.release()), true) + "\n"));
    std::cout << "Index: " << indexFile.getFullPathName() << '\n';
    std::cout << "Report: "
              << reportFile.getFullPathName() << '\n';
    std::cout << "Evidence: " << output.getFullPathName() << '\n';
    for (const auto& [familyName, values] : counts)
    {
        std::cout << familyName;
        for (const auto& [status, count] : values)
            std::cout << " | " << status << ": " << count;
        std::cout << '\n';
    }
}

enum class IsolatedTransferFamily
{
    Compressor,
    ModelGrainDelay,
    ModelDistortion,
    Flanger,
    NoiseGate,
    Phaser
};

static void runIsolatedTransferCampaign (IsolatedTransferFamily family);

TEST_CASE("run isolated Compressor transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::Compressor);
}

TEST_CASE("run isolated Model and Grain Delay transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::ModelGrainDelay);
}

TEST_CASE("run isolated Model Distortion transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::ModelDistortion);
}

TEST_CASE("run isolated Flanger transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::Flanger);
}

TEST_CASE("run isolated Noise Gate transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::NoiseGate);
}

TEST_CASE("run isolated Phaser transfer campaign")
{
    runIsolatedTransferCampaign (IsolatedTransferFamily::Phaser);
}

static void runIsolatedTransferCampaign (IsolatedTransferFamily family)
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const juce::File root (SOLSTICE_SOURCE_DIR);
    auto baseCase = std::find_if (
        differentialManifest().begin(), differentialManifest().end(),
        [] (const auto& item) { return item.id == "pink-noise-dry-strike"; });
    REQUIRE(baseCase != differentialManifest().end());
    const auto base = buildPreset (*baseCase);
    REQUIRE_MESSAGE(base.ok(), base.error);
    const bool compressor = family == IsolatedTransferFamily::Compressor;
    const bool modelDistortion = family == IsolatedTransferFamily::ModelDistortion;
    const bool flanger = family == IsolatedTransferFamily::Flanger;
    const bool noiseGate = family == IsolatedTransferFamily::NoiseGate;
    const bool phaser = family == IsolatedTransferFamily::Phaser;
    const auto repeats = noiseGate ? noiseGateRepeats
        : flanger || modelDistortion || phaser ? flangerRepeats : deterministicRepeats;
    const auto campaign = compressor ? "compressor-isolated"
        : modelDistortion ? "model-dist-isolated"
        : flanger ? "flanger-isolated"
        : noiseGate ? "noise-gate-isolated"
        : phaser ? "phaser-isolated" : "model-grain-delay-isolated";
    const auto artifacts = differential::openArtifactRun (campaign);
    const synth::LocalAssetResolver assets ({}, {});
    const auto midi = differential::fixedMidi (MidiFixture::Velocity);
    const auto frozenPhaser = phaser
        ? frozenPhaserIdentities (root)
        : decltype (frozenPhaserIdentities (root)) {};
    if (phaser)
        REQUIRE(frozenPhaser.size() == 27);
    const auto filter = juce::String (
        std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") ? std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") : "");
    std::vector<differential::EffectCase> selected;
    const bool exactFilter =
        juce::String (std::getenv ("SOLSTICE_DIFFERENTIAL_EXACT_FILTER")
            ? std::getenv ("SOLSTICE_DIFFERENTIAL_EXACT_FILTER") : "") == "1";
    for (const auto& item : differential::effectCases (root))
        if ((compressor ? item.type == preset::EffectType::Compressor
             : modelDistortion ? item.type == preset::EffectType::ModelDist
             : flanger ? item.type == preset::EffectType::Flanger
             : noiseGate ? item.type == preset::EffectType::NoiseGate
             : phaser ? item.type == preset::EffectType::Phaser
                       : modelGrainDelayEffect (item))
            && (filter.isEmpty()
                || (exactFilter
                    ? juce::String (item.id()).equalsIgnoreCase (filter)
                    : juce::String (item.family).containsIgnoreCase (filter)
                        || juce::String (item.id()).containsIgnoreCase (filter))))
            selected.push_back (item);
    if (noiseGate)
    {
        const auto addActiveHold = [&] (const char* value)
        {
            differential::EffectCase item {
                "Noise Gate Active Hold",
                "Effect 1 Noise Gate Hold",
                value,
                1,
                preset::EffectType::NoiseGate,
                {
                    {"Effect 1 Noise Gate Attack", "0"},
                    {"Effect 1 Noise Gate Release", "0"},
                    {"Effect 1 Noise Gate Threshold", "0.5"},
                    {"Effect 1 Noise Gate Hysteresis", "1"},
                    {"Effect 1 Noise Gate Dry / Wet", "1"},
                    {"Effect 1 Noise Gate Low Pass", "1"},
                    {"Effect 1 Noise Gate High Pass", "0"}
                }};
            if (filter.isEmpty() || juce::String (item.id()).containsIgnoreCase (filter)
                || juce::String ("Noise Gate Hold active control").containsIgnoreCase (filter))
                selected.push_back (std::move (item));
        };
        addActiveHold ("0");
        addActiveHold ("1");
    }
    REQUIRE_FALSE(selected.empty());
    if (noiseGate && filter.isEmpty())
        REQUIRE(selected.size() == 27);
    else if (compressor && filter.isEmpty())
        REQUIRE(selected.size() == 22);
    else if (modelDistortion && filter.isEmpty())
        REQUIRE(selected.size() == 44);
    else if (flanger && filter.isEmpty())
        REQUIRE(selected.size() == 24);
    else if (phaser && filter.isEmpty())
        REQUIRE(selected.size() == 27);
    else if (filter.isEmpty())
    {
        REQUIRE(selected.size() == 82);
        REQUIRE(std::count_if (selected.begin(), selected.end(),
            [] (const auto& item) { return item.family == "Model Delay"; }) == 46);
        REQUIRE(std::count_if (selected.begin(), selected.end(),
            [] (const auto& item) { return item.family == "Grain Delay"; }) == 36);
    }
    const auto inputName = compressor ? "Compressor rack input"
        : modelDistortion ? "Model Distortion rack input"
        : flanger ? "Flanger rack input"
        : noiseGate ? "Noise Gate rack input"
        : phaser ? "Phaser rack input" : "Delay rack input";
    const auto dryItem = differential::EffectCase {
        inputName, "Effect 1 Type", "0", 1, preset::EffectType::Empty};
    auto dryDefinition = delayDefinition (dryItem);
    const auto dryDocument = buildEffectPreset (base.value->document, dryItem);
    ReferenceReadback dryReadback;
    PerformanceReadback dryPerformance;
    std::string dryError;
    bool dryReadbackMatches = true;
    const auto dry = renderReferenceBatch (
        reference, *dryDocument, dryDefinition, midi, dryReadback, dryPerformance,
        repeats, dryError, dryReadbackMatches);
    REQUIRE_MESSAGE(dryError.empty(), dryError);
    REQUIRE(dryReadbackMatches);
    REQUIRE(exactRepeats (dry.renders));
    const auto dryAudio = differential::exportRenderPair (
        artifacts, inputName, dry.renders, dry.latency, {}, {},
        preRollFrames, frames);
    REQUIRE(dryAudio["equator2"].getArray()->size() == static_cast<int> (repeats));
    REQUIRE(dryAudio["solstice"].getArray()->isEmpty());

    std::map<std::string, std::map<std::string, int>> counts;
    juce::Array<juce::var> evidence;
    int rendered = 0;
    std::size_t strictPassCount = 0, closePassCount = 0;
    std::set<std::string> audioPaths;
    std::map<std::string, std::pair<double, double>> audibleLevels;
    std::map<std::string, CaseMeasurement> noiseGateMeasurements;
    for (const auto& item : selected)
    {
        CAPTURE(item.id());
        std::cerr << "Rendering " << item.id() << '\n';
        const auto document = buildEffectPreset (base.value->document, item);
        const auto presetHash = solstice::win::sha256Bytes (*document->bytes());
        REQUIRE_MESSAGE(presetHash.status.ok, presetHash.status.message);
        if (phaser)
        {
            const auto identity = frozenPhaser.find (item.id());
            REQUIRE(identity != frozenPhaser.end());
            REQUIRE(document->uuid().value == identity->second.first);
            REQUIRE(presetHash.sha256 == identity->second.second);
        }
        const auto definition = noiseGate
            ? noiseGateDefinition (item) : delayDefinition (item);
        const auto compiled = synth::compileRuntimePreset (*document, assets);
        if (! compiled.preset)
        {
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty ("case", juce::String (item.id()));
            row->setProperty ("presetUuid", juce::String (document->uuid().value));
            row->setProperty ("presetSha256", juce::String (presetHash.sha256));
            row->setProperty ("status", "native-rejected");
            row->setProperty ("error", juce::String (compiled.errorMessage (*document)));
            row->setProperty ("audioFiles", differential::emptyAudioEvidence());
            evidence.add (juce::var (row.release()));
            ++counts[item.family]["native-rejected"];
            continue;
        }
        if (noiseGate)
        {
            REQUIRE(compiled.preset->effects.slots[item.slot - 1].enabled);
            const auto* enabled = parameterValue (*document, "Effect 1 Enabled");
            REQUIRE(enabled != nullptr);
            REQUIRE(enabled->value.value == "1.0");
        }
        ReferenceReadback readback;
        PerformanceReadback performance;
        std::string referenceError;
        bool readbacksMatch = true;
        auto host = renderReferenceBatch (
            reference, *document, definition, midi, readback, performance,
            repeats, referenceError, readbacksMatch);
        if (referenceError.empty())
        {
            REQUIRE(host.latency == dry.latency);
            REQUIRE(sourceReadbackMatches (dryReadback, readback));
        }
        if (! referenceError.empty() || ! readbacksMatch)
        {
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty ("case", juce::String (item.id()));
            row->setProperty ("presetUuid", juce::String (document->uuid().value));
            row->setProperty ("presetSha256", juce::String (presetHash.sha256));
            row->setProperty ("status", "render-unavailable");
            row->setProperty (
                "error", juce::String (referenceError.empty()
                    ? "Equator2 did not return the expected effect state." : referenceError));
            row->setProperty ("audioFiles", differential::emptyAudioEvidence());
            evidence.add (juce::var (row.release()));
            ++counts[item.family]["render-unavailable"];
            continue;
        }
        RenderBatch pairedDry;
        const bool selfControl = isDryWetSelfControl (item);
        if ((flanger || phaser) && ! selfControl)
        {
            const auto pairedDocument = buildPairedDryPreset (document, item);
            ReferenceReadback pairedReadback;
            PerformanceReadback pairedPerformance;
            bool pairedReadbackMatches = true;
            pairedDry = renderReferenceBatch (
                reference, *pairedDocument, definition, midi, pairedReadback,
                pairedPerformance, repeats, referenceError, pairedReadbackMatches);
            REQUIRE_MESSAGE(referenceError.empty(), referenceError);
            REQUIRE(pairedReadbackMatches);
            REQUIRE(sourceReadbackMatches (readback, pairedReadback));
            REQUIRE(pairedDry.latency == host.latency);
        }
        const auto& isolatedInput = flanger || phaser
            ? (selfControl ? host : pairedDry) : dry;
        REQUIRE(isolatedInput.renders.size() == repeats);
        REQUIRE(isolatedInput.latency == host.latency);
        if (flanger || phaser)
            REQUIRE(batchResidualRms (isolatedInput, dry)
                    <= differential::silenceFloor);
        RenderBatch native;
        native.renders.reserve (repeats);
        native.hash.reserve (repeats);
        native.latency = host.latency;
        for (std::size_t run = 0; run < repeats; ++run)
        {
            REQUIRE(isolatedInput.hash[run] == hashRender (isolatedInput.renders[run]));
            native.renders.push_back (
                renderRack (compiled.preset->effects, isolatedInput.renders[run],
                            compiled.preset->presetGain));
            native.hash.push_back (hashRender (native.renders.back()));
        }
        CaseMeasurement measurement;
        measurement.exactSolsticeRepeats = exactRepeats (native.renders);
        const auto collect = [&] (const RenderBatch& batch, std::vector<Features>& output)
        {
            for (std::size_t run = 0; run < batch.renders.size(); ++run)
            {
                const auto latency = batch.latency[run];
                REQUIRE(latency >= 0);
                auto measured = differential::measure (
                    batch.renders[run],
                    preRollFrames + static_cast<std::size_t> (latency), frames, soft, loud);
                REQUIRE(measured.has_value());
                output.push_back (std::move (*measured));
            }
        };
        collect (host, measurement.equator2);
        collect (native, measurement.solstice);
        if (modelDistortion
            && ! measurement.equator2.front().silent
            && ! measurement.solstice.front().silent)
        {
            audibleLevels[item.field + "\n" + item.value] = {
                measurement.equator2.front().paired.at ("outputRmsDb").value,
                measurement.solstice.front().paired.at ("outputRmsDb").value};
        }
        const auto judgement = judgeCase (measurement, {}, {});
        const auto residualRms = batchResidualRms (host, native);
        const auto defaultResidualTolerance =
            repeatResidualRms (host) + repeatResidualRms (native)
            + differential::silenceFloor;
        auto referenceRms = 0.0;
        for (std::size_t run = 0; run < host.renders.size(); ++run)
            referenceRms = std::max (referenceRms, sampleRms (
                host.renders[run],
                preRollFrames + static_cast<std::size_t> (host.latency[run]), frames));
        double peakDbDifference = 0.0, sideDbDifference = 0.0;
        for (const auto& metric : judgement.metrics)
        {
            if (metric.name == "peakDb")
                peakDbDifference = metric.difference();
            else if (metric.name == "sideRmsDb")
                sideDbDifference = metric.difference();
        }
        const auto closeLimit = std::max (
            differential::silenceFloor, 0.0316 * referenceRms);
        const auto zeroMix = (modelDistortion
            && item.field == "Effect 1 Model Distortion Dry / Wet"
            && item.value == "0")
            || (phaser && item.field == "Effect 1 Phaser Dry / Wet" && item.value == "0");
        bool exactZeroMix = true;
        std::size_t zeroMixBitMismatches = 0;
        double zeroMixMaximumDifference = 0.0;
        for (std::size_t run = 0; zeroMix && run < dry.renders.size(); ++run)
        {
            auto slotInput = dry.renders[run];
            for (auto& sample : slotInput.interleavedSamples)
                sample /= compiled.preset->presetGain;
            auto isolatedConfig = compiled.preset->effects;
            isolatedConfig.routing = synth::EffectRouting::Parallel;
            const auto slotOutput = renderRackBeforePostGain (
                isolatedConfig, slotInput);
            for (std::size_t sample = 0; sample < slotInput.interleavedSamples.size();
                 ++sample)
            {
                if (std::memcmp (&slotInput.interleavedSamples[sample],
                                 &slotOutput.interleavedSamples[sample], sizeof (float)) != 0)
                    ++zeroMixBitMismatches;
                zeroMixMaximumDifference = std::max (
                    zeroMixMaximumDifference,
                    static_cast<double> (std::abs (
                        slotInput.interleavedSamples[sample]
                        - slotOutput.interleavedSamples[sample])));
            }
            const auto exactSamples =
                zeroMixBitMismatches == 0
                && slotInput.sampleRate == slotOutput.sampleRate
                && slotInput.channels == slotOutput.channels
                && slotInput.frames == slotOutput.frames;
            exactZeroMix = exactZeroMix && exactSamples;
        }
        const auto strictResidualTolerance = flanger || modelDistortion || phaser
            ? differential::silenceFloor : defaultResidualTolerance;
        const auto residualTolerance = noiseGate
            ? closeLimit
            : flanger
            ? std::max (differential::silenceFloor,
                        0.03162277660168379 * referenceRms)
            : phaser
            ? std::max (differential::silenceFloor,
                        0.03162277660168379 * referenceRms)
            : modelDistortion && ! zeroMix
                ? std::max (differential::silenceFloor, 0.0316 * referenceRms)
                : strictResidualTolerance;
        const auto strictResidualMatches = flanger
            ? residualRms < strictResidualTolerance
            : residualRms <= strictResidualTolerance;
        const auto residualMatches = zeroMix || residualRms <= residualTolerance;
        const auto basePass = judgement.status == CaseStatus::MetricPass
            || judgement.status == CaseStatus::SilencePass
            || judgement.status == CaseStatus::AudiblePass;
        const auto closeMetricsPass = std::all_of (
            judgement.metrics.begin(), judgement.metrics.end(),
            [] (const MetricResult& metric)
            {
                return metric.matches()
                    || ((metric.name == "peakDb" || metric.name == "sideRmsDb")
                        && metric.difference() <= 0.5);
            });
        auto strictStatus = judgement.status;
        auto strictFailureStage = judgement.stage;
        auto strictFailure = judgement.message;
        if (basePass && (! strictResidualMatches || ! exactZeroMix))
        {
            strictStatus = CaseStatus::Mismatch;
            strictFailureStage = "sample-residual";
            strictFailure = "residualRms";
        }
        const auto strictPass = basePass && strictResidualMatches && exactZeroMix;
        if (noiseGate)
        {
            REQUIRE(exactRepeats (host.renders));
            REQUIRE(measurement.exactSolsticeRepeats);
        }
        const auto closePass = noiseGate
            ? judgement.stage != "silence"
                && std::isfinite (residualRms)
                && std::isfinite (referenceRms)
                && std::isfinite (peakDbDifference)
                && std::isfinite (sideDbDifference)
                && residualRms <= closeLimit
                && peakDbDifference <= 0.5
                && sideDbDifference <= 0.5
            : flanger
            ? (basePass || judgement.stage == "metric")
                && closeMetricsPass && residualMatches && measurement.exactSolsticeRepeats
            : phaser
                ? basePass && closeMetricsPass && residualMatches
                    && measurement.exactSolsticeRepeats
            : modelDistortion
                ? basePass && residualMatches && exactZeroMix
                : basePass && residualMatches;
        strictPassCount += strictPass ? 1U : 0U;
        closePassCount += closePass ? 1U : 0U;
        auto finalStatus = closePass
            ? (judgement.status == CaseStatus::SilencePass
                   ? CaseStatus::SilencePass : CaseStatus::MetricPass)
            : CaseStatus::Mismatch;
        auto firstFailureStage = closePass ? std::string {} : judgement.stage;
        auto firstFailure = closePass ? std::string {} : judgement.message;
        if (! closePass && closeMetricsPass && ! residualMatches)
        {
            finalStatus = CaseStatus::Mismatch;
            firstFailureStage = "sample-residual";
            firstFailure = "residualRms";
        }
        if (! closePass && modelDistortion && basePass && ! exactZeroMix)
        {
            finalStatus = CaseStatus::Mismatch;
            firstFailureStage = "zero-mix";
            firstFailure = "dry samples changed";
        }
        auto row = std::make_unique<juce::DynamicObject>();
        row->setProperty ("case", juce::String (item.id()));
        row->setProperty ("presetUuid", juce::String (document->uuid().value));
        row->setProperty ("presetSha256", juce::String (presetHash.sha256));
        row->setProperty ("family", juce::String (item.family));
        row->setProperty ("field", juce::String (item.field));
        row->setProperty ("value", juce::String (item.value));
        row->setProperty ("status", juce::String (statusName (finalStatus).data()));
        if (noiseGate)
        {
            row->setProperty ("strictStatus", strictPass ? "strict-pass" : "strict-mismatch");
            row->setProperty ("strictPass", strictPass);
            row->setProperty ("closeStatus", closePass ? "close-pass" : "close-mismatch");
            row->setProperty ("closePass", closePass);
            row->setProperty ("closeLimit", closeLimit);
            row->setProperty ("peakDbDifference", peakDbDifference);
            row->setProperty ("sideDbDifference", sideDbDifference);
            row->setProperty ("slotPowerRequested", true);
            row->setProperty ("slotPowerReadback", true);
            row->setProperty ("historicalSlotPower", false);
        }
        row->setProperty ("firstFailureStage", juce::String (firstFailureStage));
        row->setProperty ("firstFailure", juce::String (firstFailure));
        row->setProperty ("residualRms", residualRms);
        row->setProperty ("referenceRms", referenceRms);
        row->setProperty ("strictResidualTolerance", strictResidualTolerance);
        row->setProperty ("strictResidualMatches", strictResidualMatches);
        row->setProperty ("strictStatus", juce::String (statusName (strictStatus).data()));
        row->setProperty ("strictFailureStage", juce::String (strictFailureStage));
        row->setProperty ("strictFailure", juce::String (strictFailure));
        row->setProperty ("residualTolerance", residualTolerance);
        row->setProperty ("residualMatches", residualMatches);
        row->setProperty ("strictResidualRms", residualRms);
        row->setProperty ("zeroMix", zeroMix);
        row->setProperty ("exactZeroMix", exactZeroMix);
        row->setProperty ("zeroMixBitMismatches",
            static_cast<int> (zeroMixBitMismatches));
        row->setProperty ("zeroMixMaximumDifference", zeroMixMaximumDifference);
        row->setProperty ("exactSolsticeRepeats", measurement.exactSolsticeRepeats);
        row->setProperty ("repeatsPerEngine", static_cast<int> (repeats));
        row->setProperty ("strictPass", strictPass);
        row->setProperty ("closePass", closePass);
        row->setProperty ("sameInputConstruction", true);
        row->setProperty ("inputReadbackMatches", true);
        row->setProperty ("targetLatencyFrames", host.latency[0]);
        row->setProperty ("dryInputLatencyFrames", isolatedInput.latency[0]);
        juce::Array<juce::var> inputHashes;
        for (const auto& hash : isolatedInput.hash)
            inputHashes.add (juce::String (hash));
        row->setProperty ("dryInputAudioSha256", inputHashes);
        const auto audio = differential::exportRenderPair (
            artifacts, item.id(), host.renders, host.latency,
            native.renders, native.latency, preRollFrames, frames);
        REQUIRE(audio["equator2"].getArray()->size() == static_cast<int> (repeats));
        REQUIRE(audio["solstice"].getArray()->size() == static_cast<int> (repeats));
        const auto* audioRuns = audio["runs"].getArray();
        REQUIRE(audioRuns != nullptr);
        REQUIRE(audioRuns->size() == static_cast<int> (repeats));
        for (const auto& audioRun : *audioRuns)
            for (const auto* field : {
                     "equator2WavSha256", "solsticeWavSha256",
                     "equator2TrimmedSha256", "solsticeTrimmedSha256"})
                REQUIRE(audioRun[field].toString().length() == 64);
        for (const auto& engine : {"equator2", "solstice"})
            for (const auto& path : *audio[engine].getArray())
                REQUIRE(audioPaths.insert (path.toString().toStdString()).second);
        row->setProperty ("audioFiles", audio);
        if ((flanger || phaser) && ! selfControl)
        {
            const auto pairedAudio = differential::exportRenderPair (
                artifacts, item.id() + " paired dry", isolatedInput.renders,
                isolatedInput.latency, {}, {}, preRollFrames, frames);
            REQUIRE(pairedAudio["equator2"].getArray()->size() == repeats);
            for (const auto& path : *pairedAudio["equator2"].getArray())
                REQUIRE(audioPaths.insert (path.toString().toStdString()).second);
            row->setProperty ("pairedDryAudio", pairedAudio);
        }
        juce::Array<juce::var> metrics;
        for (const auto& metric : judgement.metrics)
        {
            auto data = std::make_unique<juce::DynamicObject>();
            data->setProperty ("name", juce::String (metric.name));
            data->setProperty ("equator2", metric.equator2);
            data->setProperty ("solstice", metric.solstice);
            data->setProperty ("difference", metric.difference());
            data->setProperty ("tolerance", metric.tolerance());
            data->setProperty ("matches", metric.matches());
            metrics.add (juce::var (data.release()));
        }
        auto residual = std::make_unique<juce::DynamicObject>();
        residual->setProperty ("name", "residualRms");
        residual->setProperty ("difference", residualRms);
        residual->setProperty ("tolerance", residualTolerance);
        residual->setProperty ("matches", residualMatches);
        metrics.add (juce::var (residual.release()));
        row->setProperty ("metrics", metrics);
        if (noiseGate)
            REQUIRE(noiseGateMeasurements.emplace (item.id(), measurement).second);
        evidence.add (juce::var (row.release()));
        ++counts[item.family][std::string (statusName (finalStatus))];
        if (noiseGate)
        {
            ++counts[item.family][strictPass ? "strict-pass" : "strict-mismatch"];
            ++counts[item.family][closePass ? "close-pass" : "close-mismatch"];
        }
        ++rendered;
    }
    REQUIRE(rendered > 0);
    if (noiseGate && filter.isEmpty())
    {
        juce::StringArray frozenLines;
        root.getChildFile (
            "test-data/equator2-2.0.11/evidence/equator2-differential-effects/"
            "equator2-effect-fixtures.jsonl").readLines (frozenLines);
        std::map<std::string, juce::var> frozen;
        std::vector<std::string> frozenOrder;
        for (const auto& line : frozenLines)
        {
            if (line.isEmpty())
                continue;
            const auto row = juce::JSON::parse (line);
            if (row["family"].toString() != "Noise Gate")
                continue;
            const auto id = row["case"].toString().toStdString();
            REQUIRE(frozen.emplace (id, row).second);
            frozenOrder.push_back (id);
        }
        REQUIRE(frozenOrder.size() == 25);
        REQUIRE(frozen.size() == 25);
        REQUIRE(selected.size() == frozenOrder.size() + 2);
        for (std::size_t i = 0; i < frozenOrder.size(); ++i)
            REQUIRE(selected[i].id() == frozenOrder[i]);
        REQUIRE(evidence.size() == static_cast<int> (selected.size()));
        for (std::size_t i = 0; i < frozenOrder.size(); ++i)
        {
            const auto expected = frozen.find (selected[i].id());
            REQUIRE(expected != frozen.end());
            const auto& row = expected->second;
            REQUIRE(row["slotEnabled"][0].operator bool() == false);
            REQUIRE(row["slotEnabled"][5].operator bool() == true);
            REQUIRE(reference.hash == row["equator2Vst3Sha256"].toString().toStdString());
            REQUIRE(evidence[static_cast<int> (i)]["case"].toString().toStdString()
                    == selected[i].id());
            REQUIRE(evidence[static_cast<int> (i)]["presetUuid"].toString()
                    == row["presetUuid"].toString());
            REQUIRE(evidence[static_cast<int> (i)]["presetSha256"].toString()
                    == row["presetSha256"].toString());
        }
    }
    juce::Array<juce::var> audibleControls;
    int audibleControlPasses = 0;
    if (noiseGate && filter.isEmpty())
    {
        REQUIRE(noiseGateMeasurements.size() == 27);
        constexpr std::array<const char*, 8> fields {
            "Effect 1 Noise Gate Attack", "Effect 1 Noise Gate Hold",
            "Effect 1 Noise Gate Release", "Effect 1 Noise Gate Threshold",
            "Effect 1 Noise Gate Hysteresis", "Effect 1 Noise Gate Dry / Wet",
            "Effect 1 Noise Gate Low Pass", "Effect 1 Noise Gate High Pass"};
        for (const auto field : fields)
        {
            const auto zero = field == std::string_view {"Effect 1 Noise Gate Hold"}
                ? std::string {
                    "Noise Gate Active Hold/slot-1/Effect 1 Noise Gate Hold/0"}
                : "Noise Gate/slot-1/" + std::string (field) + "/0";
            const auto one = field == std::string_view {"Effect 1 Noise Gate Hold"}
                ? std::string {
                    "Noise Gate Active Hold/slot-1/Effect 1 Noise Gate Hold/1"}
                : "Noise Gate/slot-1/" + std::string (field) + "/1";
            const auto low = noiseGateMeasurements.find (zero);
            const auto high = noiseGateMeasurements.find (one);
            REQUIRE(low != noiseGateMeasurements.end());
            REQUIRE(high != noiseGateMeasurements.end());
            const auto referenceMetrics = compareRenders (
                low->second.equator2, high->second.equator2, {}, {}, false);
            const auto native = compareRenders (
                low->second.solstice, high->second.solstice, {}, {}, false);
            std::string metricName;
            double referenceDirection = 0.0, nativeDirection = 0.0;
            bool pass = false;
            for (const auto& left : referenceMetrics)
            {
                if (left.matches())
                    continue;
                const auto right = std::find_if (
                    native.begin(), native.end(),
                    [&] (const MetricResult& candidate)
                    { return candidate.name == left.name && ! candidate.matches(); });
                if (right == native.end())
                    continue;
                referenceDirection = left.equator2 - left.solstice;
                nativeDirection = right->equator2 - right->solstice;
                if (referenceDirection * nativeDirection > 0.0)
                {
                    metricName = left.name;
                    pass = true;
                    break;
                }
            }
            auto control = std::make_unique<juce::DynamicObject>();
            control->setProperty ("field", juce::String (field));
            control->setProperty ("lowCase", juce::String (zero));
            control->setProperty ("highCase", juce::String (one));
            control->setProperty ("repeats", static_cast<int> (repeats));
            control->setProperty ("activePair",
                field == std::string_view {"Effect 1 Noise Gate Hold"});
            control->setProperty ("metric", juce::String (metricName));
            control->setProperty ("referenceDirection", referenceDirection);
            control->setProperty ("solsticeDirection", nativeDirection);
            control->setProperty ("status", pass ? "audible-pass" : "no-audible-match");
            audibleControls.add (juce::var (control.release()));
            audibleControlPasses += pass ? 1 : 0;
        }
        REQUIRE(audibleControls.size() == 8);
    }
    if (filter.isEmpty())
    {
        REQUIRE(evidence.size() == static_cast<int> (selected.size()));
        REQUIRE(rendered == static_cast<int> (selected.size()));
        const auto expectedAudioPaths = selected.size() * 2 * repeats
            + ((flanger || phaser) ? (selected.size() - 1) * repeats : 0);
        REQUIRE(audioPaths.size() == expectedAudioPaths);
        REQUIRE(
            artifacts.audioDirectory.findChildFiles (
                juce::File::findFiles, false, "*.wav").size()
            == audioPaths.size() + static_cast<int> (repeats));
        const auto dryFiles = artifacts.audioDirectory.findChildFiles (
            juce::File::findFiles, false,
            compressor ? "Compressor_rack_input-*.wav"
                : modelDistortion ? "Model_Distortion_rack_input-*.wav"
                : flanger ? "Flanger_rack_input-*.wav"
                : noiseGate ? "Noise_Gate_rack_input-*.wav"
                : phaser ? "Phaser_rack_input-*.wav" : "Delay_rack_input-*.wav");
        REQUIRE(dryFiles.size() == static_cast<int> (repeats));
        if (flanger)
        {
            REQUIRE(closePassCount == selected.size());
            REQUIRE(counts["Flanger"]["mismatch"] == 0);
            REQUIRE(counts["Flanger"]["native-rejected"] == 0);
            REQUIRE(counts["Flanger"]["render-unavailable"] == 0);
        }
        if (noiseGate)
        {
            CHECK(counts["Noise Gate"]["close-pass"] == 25);
            CHECK(counts["Noise Gate"]["native-rejected"] == 0);
            CHECK(counts["Noise Gate"]["render-unavailable"] == 0);
            CHECK(audibleControlPasses == 8);
        }
        if (phaser)
        {
            REQUIRE(closePassCount == selected.size());
            REQUIRE(counts["Phaser"]["mismatch"] == 0);
            REQUIRE(counts["Phaser"]["native-rejected"] == 0);
            REQUIRE(counts["Phaser"]["render-unavailable"] == 0);
        }
    }
    const auto output = artifacts.directory.getChildFile ("evidence.jsonl");
    juce::FileOutputStream stream (output);
    REQUIRE(stream.openedOk());
    REQUIRE(stream.setPosition (0));
    REQUIRE(stream.truncate().wasOk());
    for (const auto& row : evidence)
        REQUIRE(stream.writeText (juce::JSON::toString (row, true) + "\n", false, false, "\n"));
    stream.flush();
    REQUIRE(stream.getStatus().wasOk());
    const auto controlsOutput = artifacts.directory.getChildFile ("audible-controls.jsonl");
    std::string controlsSha256;
    if (noiseGate)
    {
        juce::FileOutputStream controlsStream (controlsOutput);
        REQUIRE(controlsStream.openedOk());
        for (const auto& control : audibleControls)
            REQUIRE(controlsStream.writeText (
                juce::JSON::toString (control, true) + "\n", false, false, "\n"));
        controlsStream.flush();
        REQUIRE(controlsStream.getStatus().wasOk());
        const auto hash = solstice::win::sha256File (
            controlsOutput.getFullPathName().toStdString());
        REQUIRE_MESSAGE(hash.status.ok, hash.status.message);
        controlsSha256 = hash.sha256;
    }
    REQUIRE(differential::writeHtmlReport (
        artifacts, compressor ? "Solstice Compressor differential report"
            : modelDistortion ? "Solstice Model Distortion differential report"
            : flanger ? "Solstice Flanger differential report"
            : noiseGate ? "Solstice Noise Gate differential report"
                      : "Solstice Model and Grain Delay differential report", evidence));
    const auto reportFile = artifacts.directory.getChildFile ("report.html");
    const auto reportText = reportFile.loadFileAsString().toStdString();
    const auto occurrences = [&] (const std::string_view needle)
    {
        std::size_t count = 0;
        for (std::size_t position = 0;
             (position = reportText.find (needle, position)) != std::string::npos;
             position += needle.size())
            ++count;
        return count;
    };
    if (filter.isEmpty())
    {
        REQUIRE(occurrences ("class=\"case-row\"") == evidence.size());
        REQUIRE(occurrences ("<audio controls") == selected.size() * 2 * repeats);
    }
    const auto runnerPath =
        juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto runnerHash = solstice::win::sha256File (
        runnerPath.getFullPathName().toStdString());
    REQUIRE_MESSAGE(runnerHash.status.ok, runnerHash.status.message);
    const auto evidenceHash = solstice::win::sha256File (
        output.getFullPathName().toStdString());
    const auto reportHash = solstice::win::sha256File (
        reportFile.getFullPathName().toStdString());
    REQUIRE_MESSAGE(evidenceHash.status.ok, evidenceHash.status.message);
    REQUIRE_MESSAGE(reportHash.status.ok, reportHash.status.message);
    auto index = std::make_unique<juce::DynamicObject>();
    index->setProperty ("schema", "solstice.differential-run-index");
    index->setProperty ("schemaVersion", 2);
    index->setProperty ("campaign", campaign);
    index->setProperty ("sourceCommit", juce::String (solstice::buildCommitFull));
    index->setProperty ("sourceCommitShort", juce::String (solstice::buildCommit));
    index->setProperty ("sourceDirty", sourceTreeDirty());
    index->setProperty ("selectedCases", static_cast<int> (selected.size()));
    index->setProperty ("repeatCount", static_cast<int> (repeats));
    index->setProperty ("renderedCases", rendered);
    index->setProperty ("repeatsPerEngine", static_cast<int> (repeats));
    index->setProperty ("strictPassCount", static_cast<int> (strictPassCount));
    index->setProperty ("closePassCount", static_cast<int> (closePassCount));
    index->setProperty ("reportRows", evidence.size());
    index->setProperty ("pairedCaseWavCount", static_cast<int> (audioPaths.size()));
    index->setProperty ("dryInputWavCount",
        static_cast<int> (dryAudio["equator2"].getArray()->size()));
    index->setProperty ("runDirectory", artifacts.directory.getFullPathName());
    index->setProperty ("evidence", output.getFileName());
    index->setProperty ("evidenceSha256", juce::String (evidenceHash.sha256));
    index->setProperty ("report", reportFile.getFileName());
    index->setProperty ("reportSha256", juce::String (reportHash.sha256));
    auto referenceEvidence = std::make_unique<juce::DynamicObject>();
    referenceEvidence->setProperty ("plugin", "Equator2.vst3");
    referenceEvidence->setProperty ("version", juce::String (reference.version));
    referenceEvidence->setProperty (
        "vst3Sha256", juce::String (reference.hash));
    index->setProperty ("referenceEngine",
        juce::String ("Equator2.vst3 ") + juce::String (reference.version));
    index->setProperty ("reference", juce::var (referenceEvidence.release()));
    const auto midiHash = solstice::win::sha256Bytes (
        juce::JSON::toString (midiEvidence (midi)).toStdString());
    REQUIRE_MESSAGE(midiHash.status.ok, midiHash.status.message);
    const auto manifestHash = solstice::win::sha256File (
        root.getChildFile (
            "test-data/equator2-2.0.11/evidence/equator2-differential-effects/"
            "equator2-effect-fixtures.jsonl")
            .getFullPathName().toStdString());
    REQUIRE_MESSAGE(manifestHash.status.ok, manifestHash.status.message);
    auto inputs = std::make_unique<juce::DynamicObject>();
    inputs->setProperty ("manifestSha256", juce::String (manifestHash.sha256));
    inputs->setProperty ("midiSha256", juce::String (midiHash.sha256));
    juce::Array<juce::var> dryInputHashes;
    for (const auto& hash : dry.hash)
        dryInputHashes.add (juce::String (hash));
    inputs->setProperty ("dryInputAudioSha256", dryInputHashes);
    inputs->setProperty ("dryInputAudio", dryAudio);
    index->setProperty ("inputs", juce::var (inputs.release()));
    juce::Array<juce::var> caseBindings;
    for (const auto& row : evidence)
    {
        auto binding = std::make_unique<juce::DynamicObject>();
        for (const auto* field : {
                 "case", "family", "field", "value", "status",
                 "presetUuid", "presetSha256", "sameInputConstruction",
                 "inputReadbackMatches", "targetLatencyFrames",
                 "dryInputLatencyFrames", "dryInputAudioSha256",
                 "residualRms", "referenceRms",
                 "strictResidualTolerance", "strictResidualMatches",
                 "strictStatus", "strictFailureStage", "strictFailure",
                 "residualTolerance", "strictPass", "closePass"})
            binding->setProperty (field, row[field]);
        binding->setProperty ("audioFiles", row["audioFiles"]);
        if (row.getDynamicObject()->hasProperty ("pairedDryAudio"))
            binding->setProperty ("pairedDryAudio", row["pairedDryAudio"]);
        caseBindings.add (juce::var (binding.release()));
    }
    index->setProperty ("cases", caseBindings);
    index->setProperty ("audibleControls", audibleControls);
    index->setProperty ("audibleControlCount", audibleControls.size());
    index->setProperty ("audibleControlPassCount", audibleControlPasses);
    if (noiseGate)
    {
        index->setProperty ("audibleControlFile", controlsOutput.getFileName());
        index->setProperty ("audibleControlFileSha256", juce::String (controlsSha256));
    }
    auto runner = std::make_unique<juce::DynamicObject>();
    runner->setProperty ("path", runnerPath.getFullPathName());
    runner->setProperty ("sha256", juce::String (runnerHash.sha256));
    index->setProperty ("executable", juce::var (runner.release()));
    index->setProperty (
        "sources", sourceHashEvidence ({
            "src/synth/EffectRack.cpp",
            "src/synth/EffectRack.h",
            "src/synth/RuntimePreset.cpp",
            "src/synth/RuntimePreset.h",
            "src/host/HostSession.cpp",
            "src/host/HostSession.h",
            "src/plugin/SolsticeAudioProcessor.cpp",
            "tests/host/DifferentialProof.cpp",
            "tests/host/DifferentialArtifacts.h",
            "tests/host/DifferentialArtifactTests.cpp",
            "tests/host/DifferentialCampaign.cpp"
        }));
    index->setProperty ("dryInputWavFiles", dryAudio["equator2"]);
    const auto indexFile = artifacts.directory.getChildFile ("index.json");
    REQUIRE(indexFile.replaceWithText (
        juce::JSON::toString (juce::var (index.release()), true) + "\n"));
    std::cout << "Index: " << indexFile.getFullPathName() << '\n';
    std::cout << "Report: "
              << reportFile.getFullPathName() << '\n';
    std::cout << "Evidence: " << output.getFullPathName() << '\n';
    for (const auto& [familyName, values] : counts)
    {
        std::cout << familyName;
        for (const auto& [status, count] : values)
            std::cout << " | " << status << ": " << count;
        std::cout << '\n';
    }
    if (compressor)
        CHECK(counts["Compressor"]["metric-pass"] == static_cast<int> (selected.size()));
    if (modelDistortion && filter.isEmpty())
    {
        REQUIRE(counts["Model Dist"]["metric-pass"] == 42);
        REQUIRE(counts["Model Dist"]["silence-pass"] == 2);
        REQUIRE(counts["Model Dist"]["mismatch"] == 0);
        REQUIRE(counts["Model Dist"]["native-rejected"] == 0);
        REQUIRE(counts["Model Dist"]["render-unavailable"] == 0);
        const auto strictPasses = std::count_if (
            evidence.begin(), evidence.end(), [] (const auto& row)
            {
                return static_cast<bool> (row["strictResidualMatches"])
                    || (static_cast<bool> (row["zeroMix"])
                        && static_cast<bool> (row["exactZeroMix"]));
            });
        CHECK(strictPasses >= 39);
        std::cout << "Strict residual or transparency passes: "
                  << strictPasses << "/44\n";
        const std::array<std::tuple<std::string, std::string, std::string>, 7> controls {{
            {"Drive", "0", "1"}, {"Kind", "0", "24"}, {"Low Cut", "0", "1"},
            {"High Cut", "0", "1"}, {"Input Gain", "0.5", "1"},
            {"Output Gain", "0.5", "1"}, {"Dry / Wet", "0.5", "1"}}};
        for (const auto& [control, low, high] : controls)
        {
            const auto field = "Effect 1 Model Distortion " + control;
            const auto lowKey = field + "\n" + low;
            const auto highKey = field + "\n" + high;
            const auto referenceDelta =
                audibleLevels.at (highKey).first - audibleLevels.at (lowKey).first;
            const auto solsticeDelta =
                audibleLevels.at (highKey).second - audibleLevels.at (lowKey).second;
            CHECK(std::abs (referenceDelta) > 0.05);
            CHECK(std::abs (solsticeDelta) > 0.05);
            CHECK(std::signbit (referenceDelta) == std::signbit (solsticeDelta));
            std::cout << "Audible control " << control << ": "
                      << referenceDelta << " dB reference, "
                      << solsticeDelta << " dB Solstice\n";
        }
    }
}

TEST_CASE("run the cross-family differential campaign")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule, studioPlayerModule;
    const auto reference = inspectReferencePlugin (
        referenceModule, referencePath, false);
    const auto studioPlayer = inspectReferencePlugin (
        studioPlayerModule, studioPlayerPath, true);
    const synth::LocalAssetResolver assets;
    const auto filter = juce::SystemStats::getEnvironmentVariable ("SOLSTICE_DIFFERENTIAL_FILTER", {});
    const auto manifest = selectedManifest (filter);
    if (manifest.empty())
        FAIL("SOLSTICE_DIFFERENTIAL_FILTER selected no cases.");
    const bool resumeSource =
        filter.equalsIgnoreCase ("source-matrix")
        && juce::SystemStats::getEnvironmentVariable (
            "SOLSTICE_DIFFERENTIAL_RESUME_SOURCE", {}) == "1";
    const auto runId = exportRunId();
    std::string exportError;
    const auto runDirectory = resumeSource
        ? openResumeDirectory (exportRoot(), runId, exportError)
        : newRunDirectory (exportRoot(), runId, exportError);
    if (! runDirectory)
        FAIL(exportError);
    std::cout << "Run folder: " << runDirectory->generic_string() << '\n';
    const auto manifestHash = differential::manifestFingerprint (manifest);
    const auto runnerSha256 = currentRunnerSha256();
    std::optional<RecoveredSourceProgress> recovered;
    if (resumeSource)
        recovered = loadRecoveredSourceProgress (
            *runDirectory, runId, manifest, reference, runnerSha256, manifestHash);
    ExportedCases exported = recovered ? recovered->exported : ExportedCases {};
    std::size_t anchorRuns = recovered ? recovered->anchors : 0;
    const bool musicalCampaign = filter.equalsIgnoreCase ("musical");
    const bool chorusCampaign =
        manifest.front().family == CaseFamily::Effects
        && manifest.front().effect == differential::CaseEffect::Chorus;
    const bool roomCampaign =
        manifest.front().effect == differential::CaseEffect::RoomReverb;
    const bool modelDistortionCampaign =
        manifest.front().effect == differential::CaseEffect::ModelDistortion;
    const bool utilityCampaign = filter.startsWithIgnoreCase ("utility gain");
    const bool modulation274Campaign =
        manifest.front().id.rfind ("modulation-274-", 0) == 0;
    const bool flangerCampaign =
        manifest.size() == 24
        && manifest.front().effect == differential::CaseEffect::Flanger;
    const bool phaserCampaign =
        manifest.size() == 27
        && manifest.front().effect == differential::CaseEffect::Phaser;
    std::optional<RenderResult> roomSourceIdentityInput;
    std::string roomSourceIdentityCase;
    std::optional<RenderResult> utilitySourceIdentityInput;
    std::map<std::string, UtilityReferenceSummary> utilityReferences;

    std::size_t publishedCases = recovered ? recovered->cases : 0;
    std::size_t publishedAnchors = recovered ? recovered->anchors : 0;
    const bool publishSourceProgress =
        filter.equalsIgnoreCase ("source-matrix");
    differential::BatchObserver progressObserver;
    if (publishSourceProgress)
        progressObserver = [&] (const differential::BatchResult& completed)
        {
            ::publishSourceProgress (
                *runDirectory, runId, completed, exported,
                publishedCases, publishedAnchors, runnerSha256, manifestHash);
        };
    const auto executeCase = [&] (const DifferentialCase& definition)
    {
        std::cerr << "Rendering " << definition.id << '\n';
        const bool musical = musicalCampaign;
        const bool roomCase =
            definition.effect == differential::CaseEffect::RoomReverb
            && ! musical;
        const bool utilityCase = utilityCampaign && definition.effect == differential::CaseEffect::UtilityGain;
        const auto exportId = definition.id == anchorCase().id
            ? definition.id + "-" + std::to_string (++anchorRuns) : definition.id;
        const auto& caseReference =
            studioPlayerReference (definition) ? studioPlayer : reference;
        auto evidence = emptyCaseEvidence (definition, caseReference);
        const auto midi = fixedMidi (definition.midi);
        evidence.getDynamicObject()->setProperty ("midi", midiEvidence (midi));
        const auto stochastic = stochasticSource (definition.source);
        const bool flangerCase =
            definition.effect == differential::CaseEffect::Flanger;
        const bool phaserCase =
            definition.effect == differential::CaseEffect::Phaser;
        const auto repeats = modelDistortionCampaign || flangerCase || phaserCase
            ? flangerRepeats
            : stochastic ? stochasticRepeats : deterministicRepeats;
        evidence.getDynamicObject()->setProperty ("audio", protocolEvidence (repeats));
        const auto built = musical
            ? buildMusicalPreset (definition)
            : utilityCase ? buildUtilityGainPreset (definition)
                          : buildCampaignPreset (definition);
        if (! built.ok())
        {
            return CaseResult {
                CaseStatus::Blocked, "preset-build", built.error, evidence};
        }
        auto* presetEvidence = evidence["preset"].getDynamicObject();
        presetEvidence->setProperty (
            "uuid", juce::String (built.value->document->uuid().value));
        presetEvidence->setProperty ("sha256", juce::String (built.value->hash));
        if (musical)
            presetEvidence->setProperty (
                "wavetableId",
                juce::String (built.value->document->wavetableSlots().front().id.value));
        auto resolved = assetEvidence (*built.value->document, definition.source,
            definition.sourceFixture ? definition.sourceFixture->slot - 1 : 0);
        if (definition.sourceFixture)
        {
            // A source that cannot sound loads no asset. The frozen sweep lists none for it.
            const auto prefix = "Source " + std::to_string (definition.sourceFixture->slot) + " ";
            const auto number = [&] (const std::string& field)
            {
                const auto* record = parameterValue (*built.value->document, prefix + field);
                return record != nullptr ? juce::String (record->value.value).getDoubleValue() : -1.0;
            };
            if (number ("Enabled") == 0.0 || number ("Mute") == 1.0 || number ("Level") == 0.0)
                resolved = juce::Array<juce::var> {};
        }
        if (((definition.sourceFixture && definition.sourceFixture->slot == 1)
             || definition.id.rfind ("modulation-398-group-fm-zero-", 0) == 0)
            && std::find (definition.fieldIds.begin(), definition.fieldIds.end(),
                          "Source 2 Enabled") != definition.fieldIds.end())
        {
            const auto second = assetEvidence (*built.value->document, CaseSource::Wavetable, 1);
            if (const auto* entries = second.getArray())
                resolved.getArray()->addArray (*entries);
        }
        evidence.getDynamicObject()->setProperty ("assets", resolved);
        auto requested = evidence["requested"].getDynamicObject();
        requested->setProperty ("parameters",
            parameterEvidence (*built.value->document, definition.fieldIds));
        requested->setProperty ("routes", routeEvidence (*built.value->document));
        requested->setProperty (
            "performance", performanceEvidence (performanceValues (definition.performance)));

        const auto compiled = synth::compileRuntimePreset (*built.value->document, assets);
        if (! compiled.preset)
        {
            return CaseResult {
                CaseStatus::Blocked, "solstice-compile",
                compiled.errorMessage (*built.value->document), evidence};
        }
        if (! caseReference.error.empty())
            return CaseResult {
                CaseStatus::Blocked, "reference-load", caseReference.error, evidence};

        ReferenceReadback readback;
        PerformanceReadback performanceReadback;
        std::string referenceError;
        std::string readbackError;
        bool readbacksMatch = true;
        auto host = renderReferenceBatch (
            caseReference, *built.value->document, definition, midi,
            readback, performanceReadback, repeats, referenceError,
            readbacksMatch, &readbackError, *runDirectory);
        auto runs = evidence["runs"].getDynamicObject();
        if (! referenceError.empty())
            return CaseResult {CaseStatus::Blocked, "reference-render",
                               referenceError, evidence};

        RenderBatch pairedDryReference, isolatedUtility, native;
        std::shared_ptr<const preset::PresetDocument> pairedDryDocument;
        const bool selfControl = roomDryWetSelfControl (definition);
        if (roomCase)
        {
            pairedDryDocument = buildPairedDryPreset (built.value->document);
            if (! pairedDryDocument)
                return CaseResult {
                    CaseStatus::Blocked, "paired-preset",
                    "The Room Reverb Dry / Wet field is missing.", evidence};
            if (! selfControl)
            {
                ReferenceReadback pairedDryReadback;
                PerformanceReadback pairedDryPerformance;
                bool pairedDryReadbacksMatch = true;
                auto pairedDefinition = definition;
                for (auto& edit : pairedDefinition.parameters)
                    if (edit.id == "Effect 1 Room Reverb Dry / Wet")
                        edit.value = "0";
                pairedDryReference = renderReferenceBatch (
                    caseReference, *pairedDryDocument, pairedDefinition, midi,
                    pairedDryReadback, pairedDryPerformance, repeats,
                    referenceError, pairedDryReadbacksMatch);
                if (! referenceError.empty())
                    return CaseResult {CaseStatus::Blocked, "paired-reference-render",
                                       referenceError, evidence};
                if (! pairedDryReadbacksMatch)
                    return CaseResult {CaseStatus::Blocked, "paired-reference-readback",
                                       "Equator2 did not return the paired Dry / Wet zero state.",
                                       evidence};
            }
            auto& pairedInput = selfControl ? host : pairedDryReference;
            if (pairedInput.renders.size() != host.renders.size())
                return CaseResult {CaseStatus::Blocked, "paired-repeat-policy",
                                   "The Room Reverb wet and paired dry repeat counts differ.",
                                   evidence};
            for (std::size_t run = 0; run < pairedInput.renders.size(); ++run)
            {
                if (host.latency[run] != pairedInput.latency[run])
                    return CaseResult {CaseStatus::Blocked, "paired-latency",
                                       "The Room Reverb wet and paired dry latencies differ.",
                                       evidence};
                native.renders.push_back (
                    renderEffectRack (pairedInput.renders[run],
                                      compiled.preset->effects));
                native.latency.push_back (pairedInput.latency[run]);
                host.hash[run] = hashRenderRange (
                    host.renders[run],
                    preRollFrames + static_cast<std::size_t> (host.latency[run]),
                    frames);
                pairedInput.hash[run] = hashRenderRange (
                    pairedInput.renders[run],
                    preRollFrames + static_cast<std::size_t> (pairedInput.latency[run]),
                    frames);
                native.hash.push_back (hashRenderRange (
                    native.renders.back(),
                    preRollFrames + static_cast<std::size_t> (native.latency[run]),
                    frames));
            }
            const auto pairedHash = solstice::win::sha256Bytes (*pairedDryDocument->bytes());
            if (! pairedHash.status.ok)
                return CaseResult {CaseStatus::Blocked, "paired-preset-hash",
                                   pairedHash.status.message, evidence};
            presetEvidence->setProperty (
                "pairedDrySha256", juce::String (pairedHash.sha256));
            runs->setProperty ("pairedDry", runEvidence (pairedInput));
            if (! selfControl && ! roomSourceIdentityInput && ! pairedInput.renders.empty())
            {
                roomSourceIdentityInput = pairedInput.renders.front();
                roomSourceIdentityCase = definition.id;
            }
        }
        else if (utilityCase)
        {
            const auto pairedDocument = buildPairedUtilityInput (built.value->document);
            auto pairedDefinition = definition;
            pairedDefinition.id += "/empty-input";
            pairedDefinition.fieldIds = {"Effect 1 Type"};
            pairedDefinition.parameters = {{"Effect 1 Type", "0"}};
            ReferenceReadback pairedReadback;
            PerformanceReadback pairedPerformance;
            bool pairedReadbacksMatch = true;
            pairedDryReference = renderReferenceBatch (
                caseReference, *pairedDocument, pairedDefinition, midi,
                pairedReadback, pairedPerformance, repeats,
                referenceError, pairedReadbacksMatch);
            if (! referenceError.empty())
                return CaseResult {CaseStatus::Blocked, "paired-reference-render",
                                   referenceError, evidence};
            if (! pairedReadbacksMatch)
                return CaseResult {CaseStatus::Blocked, "paired-reference-readback",
                                   "Equator2 did not return the empty Utility input state.",
                                   evidence};
            const auto pairedPresetHash = solstice::win::sha256Bytes (*pairedDocument->bytes());
            if (! pairedPresetHash.status.ok)
                return CaseResult {CaseStatus::Blocked, "paired-preset-hash",
                                   pairedPresetHash.status.message, evidence};
            presetEvidence->setProperty (
                "pairedInputSha256", juce::String (pairedPresetHash.sha256));
            for (std::size_t run = 0; run < pairedDryReference.renders.size(); ++run)
            {
                if (host.latency[run] != pairedDryReference.latency[run])
                    return CaseResult {CaseStatus::Blocked, "paired-latency",
                                       "The Utility target and paired input latencies differ.",
                                       evidence};
                isolatedUtility.renders.push_back (
                    renderEffectRack (
                        pairedDryReference.renders[run], compiled.preset->effects));
                isolatedUtility.latency.push_back (pairedDryReference.latency[run]);
                pairedDryReference.hash.push_back (
                    hashRender (pairedDryReference.renders[run]));
                isolatedUtility.hash.push_back (
                    hashRender (isolatedUtility.renders.back()));
            }
            if (! utilitySourceIdentityInput && ! pairedDryReference.renders.empty())
                utilitySourceIdentityInput = pairedDryReference.renders.front();
            runs->setProperty ("pairedInput", runEvidence (pairedDryReference));
            runs->setProperty ("isolated", runEvidence (isolatedUtility));
            const auto performance = performanceSnapshot (definition.performance);
            for (std::size_t run = 0; run < repeats; ++run)
            {
                native.renders.push_back (renderNative (
                    *compiled.preset, midi, performance));
                native.hash.push_back (hashRender (native.renders.back()));
                native.latency.push_back (0);
            }
            utilityReferences.emplace (
                definition.id, utilityReferenceSummary (host));
        }
        else
        {
            const auto performance = performanceSnapshot (definition.performance);
            for (std::size_t run = 0; run < repeats; ++run)
            {
                native.renders.push_back (renderNative (*compiled.preset, midi, performance));
                native.hash.push_back (hashRender (native.renders.back()));
                native.latency.push_back (0);
            }
        }
        runs->setProperty ("equator2", runEvidence (host));
        runs->setProperty ("solstice", runEvidence (native));
        if (alignedRenders (host) && alignedRenders (native)
            && (! musical || definition.id != anchorCase().id))
            exported[exportId] = exportPairs (*runDirectory, exportId, host, native);

        evidence["readback"].getDynamicObject()->setProperty (
            "parameters", referenceParameterEvidence (readback, definition.fieldIds));
        evidence["readback"].getDynamicObject()->setProperty (
            "routes", readbackRouteEvidence (readback));
        evidence["readback"].getDynamicObject()->setProperty (
            "performance", performanceEvidence (performanceReadback));
        if (! readbacksMatch)
            return CaseResult {CaseStatus::Blocked, "reference-readback",
                               readbackError.empty()
                                   ? "The reference did not return the requested controls and routes."
                                   : readbackError,
                               evidence};

        CaseMeasurement measurement;
        measurement.stochastic = stochastic;
        measurement.exactSolsticeRepeats = exactRepeats (native.renders);
        runs->setProperty ("exactSolsticeRepeats", measurement.exactSolsticeRepeats);
        std::vector<Features> isolatedUtilityFeatures;
        const auto collect = [&] (const RenderBatch& batch, const char* engine,
                                  std::vector<Features>& output)
        {
            const auto evidence = runs->getProperty (engine);
            for (std::size_t run = 0; run < batch.renders.size(); ++run)
            {
                const auto& render = batch.renders[run];
                const auto latency = batch.latency[run];
                if (latency < 0 || static_cast<std::size_t> (latency) > latencyPadding
                    || render.frames != renderFrames || render.sampleRate != renderRate)
                    return false;
                auto measured = differential::measure (
                    render, preRollFrames + static_cast<std::size_t> (latency), frames, soft, loud);
                if (! measured)
                    return false;
                if (roomCase)
                    addPostNoteOffMetrics (
                        *measured, render,
                        preRollFrames + static_cast<std::size_t> (latency));
                evidence[static_cast<int> (run)].getDynamicObject()->setProperty ("peak", measured->peak);
                output.push_back (std::move (*measured));
            }
            return true;
        };
        if (! collect (host, "equator2", measurement.equator2)
            || ! collect (native, "solstice", measurement.solstice))
            return CaseResult {CaseStatus::Blocked, "measurement",
                               "A render has invalid audio, length, sample rate, or latency.", evidence};
        measurement.equator2Renders = host.renders;
        measurement.solsticeRenders = native.renders;
        measurement.equator2Latencies = host.latency;
        measurement.solsticeLatencies = native.latency;
        if (modelDistortionCampaign
            && definition.fieldIds.front() == "Effect 1 Model Distortion Dry / Wet"
            && definition.parameters.front().value == "0")
        {
            auto emptyRack = *compiled.preset;
            emptyRack.effects.slots[0] = {};
            bool exactEmptyRack = true;
            const auto performance = performanceSnapshot (definition.performance);
            for (const auto& rendered : native.renders)
            {
                const auto control = renderNative (emptyRack, midi, performance);
                exactEmptyRack = exactEmptyRack && exactRender (rendered, control);
            }
            evidence.getDynamicObject()->setProperty ("exactEmptyRack", exactEmptyRack);
            if (! exactEmptyRack)
                return CaseResult {CaseStatus::Mismatch, "zero-mix",
                    "Model Distortion zero mix differs from the empty rack.", evidence};
        }
        if (phaserCampaign
            && definition.fieldIds.front() == "Effect 1 Phaser Dry / Wet"
            && definition.parameters.front().value == "0")
        {
            auto emptyRack = *compiled.preset;
            emptyRack.effects.slots[0] = {};
            bool exactEmptyRack = true;
            const auto performance = performanceSnapshot (definition.performance);
            for (const auto& rendered : native.renders)
            {
                const auto control = renderNative (emptyRack, midi, performance);
                exactEmptyRack = exactEmptyRack && exactRender (rendered, control);
            }
            evidence.getDynamicObject()->setProperty ("exactEmptyRack", exactEmptyRack);
            if (! exactEmptyRack)
                return CaseResult {CaseStatus::Mismatch, "zero-mix",
                    "Phaser zero mix differs from the empty rack.", evidence};
        }
        if (utilityCase && ! collect (
                isolatedUtility, "isolated", isolatedUtilityFeatures))
            return CaseResult {CaseStatus::Blocked, "isolated-measurement",
                               "An isolated Utility render has invalid audio, length, sample rate, or latency.",
                               evidence};
        if (measurement.stochastic)
        {
            const auto independent = [] (const std::vector<Features>& renders)
            {
                std::set<std::uint64_t> fingerprints;
                return std::all_of (renders.begin(), renders.end(), [&] (const auto& render)
                {
                    return fingerprints.insert (render.fingerprint).second;
                });
            };
            if (! independent (measurement.equator2)
                || ! independent (measurement.solstice))
            {
                runs->setProperty (
                    "statisticalBasis", "deterministic-window-distribution");
            }
            else
            {
                measurement.independentStochasticRepeats = true;
                runs->setProperty ("statisticalBasis", "independent-seeded-renders");
            }
        }
        else
        {
            runs->setProperty ("statisticalBasis", "deterministic-render-repeats");
        }
        if (musical
            && (std::any_of (
                    measurement.equator2.begin(), measurement.equator2.end(),
                    [] (const Features& render) { return render.silent; })
                || std::any_of (
                    measurement.solstice.begin(), measurement.solstice.end(),
                    [] (const Features& render) { return render.silent; })
                || ! measurement.exactSolsticeRepeats))
        {
            return CaseResult {
                CaseStatus::Blocked, "musical-readiness",
                "Both engines need finite audible output and exact native repeats.",
                evidence};
        }
        if (utilityCase)
        {
            const auto isolated = compareUtility (
                host, isolatedUtility, measurement.equator2, isolatedUtilityFeatures);
            const auto endToEnd = compareUtility (
                host, native, measurement.equator2, measurement.solstice);
            const auto exactReferenceRepeats = exactRepeats (host.renders);
            const auto exactPairedInputRepeats = exactRepeats (
                pairedDryReference.renders);
            const auto exactIsolatedRepeats = exactRepeats (
                isolatedUtility.renders);
            const auto sourceIdentity =
                utilitySourceIdentityInput
                && std::all_of (
                    pairedDryReference.renders.begin(), pairedDryReference.renders.end(),
                    [&] (const RenderResult& render)
                    {
                        return exactRender (*utilitySourceIdentityInput, render);
                    });
            evidence.getDynamicObject()->setProperty (
                "isolatedUtility", utilityComparisonEvidence (isolated));
            evidence.getDynamicObject()->setProperty (
                "endToEndUtility", utilityComparisonEvidence (endToEnd));
            evidence.getDynamicObject()->setProperty (
                "exactReferenceRepeats", exactReferenceRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactPairedInputRepeats", exactPairedInputRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactIsolatedRepeats", exactIsolatedRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactSolsticeRepeats", measurement.exactSolsticeRepeats);
            evidence.getDynamicObject()->setProperty (
                "sourceSampleIdentity", sourceIdentity);
            const auto silencePass = definition.parameters.front().value == "0"
                && definition.parameters.front().id == "Effect 1 Utility Gain"
                && isolated.silence && endToEnd.silence;
            const auto audiblePass =
                isolated.exact || isolated.strict || isolated.close;
            const auto proofPass = exactReferenceRepeats && exactPairedInputRepeats
                && exactIsolatedRepeats && measurement.exactSolsticeRepeats
                && sourceIdentity && (silencePass || audiblePass);
            evidence.getDynamicObject()->setProperty ("utilityParityPass", proofPass);
            evidence.getDynamicObject()->setProperty ("utilitySilencePass", silencePass);
        }
        if (roomCase)
        {
            const auto& pairedInput = selfControl ? host : pairedDryReference;
            const auto exactReferenceRepeats = exactRepeats (host.renders);
            const auto exactPairedInputRepeats = exactRepeats (pairedInput.renders);
            const auto exactIsolatedRepeats = exactRepeats (native.renders);
            const auto sourceSampleIdentity =
                ! selfControl && roomSourceIdentityInput
                && std::all_of (
                    pairedInput.renders.begin(), pairedInput.renders.end(),
                    [&] (const RenderResult& render)
                    { return exactRender (*roomSourceIdentityInput, render); });
            double isolatedResidualRms = 0.0, referenceRms = 0.0;
            for (std::size_t run = 0; run < host.renders.size(); ++run)
            {
                const auto referenceStart = preRollFrames
                    + static_cast<std::size_t> (host.latency[run]);
                const auto candidateStart = preRollFrames
                    + static_cast<std::size_t> (native.latency[run]);
                referenceRms = std::max (
                    referenceRms, sampleRms (
                        host.renders[run], referenceStart, frames));
                isolatedResidualRms = std::max (
                    isolatedResidualRms, residualRms (
                        host.renders[run], native.renders[run],
                        referenceStart, candidateStart, frames));
            }
            const auto strictMetrics = compareSingleRealization (
                measurement.equator2, measurement.solstice);
            const auto metricsComplete = completeMetricSet (
                measurement.equator2, measurement.solstice, strictMetrics);
            const auto tailMetricsComplete = completeTailMetrics (strictMetrics);
            const auto metricsPass = ! strictMetrics.empty()
                && std::all_of (
                    strictMetrics.begin(), strictMetrics.end(),
                    [] (const MetricResult& metric) { return metric.matches(); });
            const auto audible = std::none_of (
                measurement.equator2.begin(), measurement.equator2.end(),
                [] (const Features& render) { return render.silent; })
                && std::none_of (
                    measurement.solstice.begin(), measurement.solstice.end(),
                    [] (const Features& render) { return render.silent; });
            const auto residualPass =
                isolatedResidualRms < differential::silenceFloor;
            const auto selfControlPass = selfControl && exactReferenceRepeats
                && exactPairedInputRepeats && exactIsolatedRepeats && audible
                && metricsComplete && tailMetricsComplete && metricsPass
                && residualPass;
            const auto parityPass = ! selfControl && exactReferenceRepeats
                && exactPairedInputRepeats && exactIsolatedRepeats
                && measurement.exactSolsticeRepeats && sourceSampleIdentity
                && audible && metricsComplete && tailMetricsComplete
                && metricsPass && residualPass;
            runs->setProperty ("exactReferenceRepeats", exactReferenceRepeats);
            runs->setProperty ("exactPairedInputRepeats", exactPairedInputRepeats);
            runs->setProperty ("exactIsolatedRepeats", exactIsolatedRepeats);
            juce::Array<juce::var> metricEvidence;
            for (const auto& metric : strictMetrics)
            {
                auto value = scalarEvidence (metric);
                value.getDynamicObject()->setProperty ("name", juce::String (metric.name));
                metricEvidence.add (std::move (value));
            }
            evidence.getDynamicObject()->setProperty (
                "isolatedMetrics", metricEvidence);
            evidence.getDynamicObject()->setProperty ("selfControl", selfControl);
            evidence.getDynamicObject()->setProperty (
                "sourceSampleIdentity", sourceSampleIdentity);
            evidence.getDynamicObject()->setProperty (
                "exactReferenceRepeats", exactReferenceRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactSolsticeRepeats", measurement.exactSolsticeRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactPairedInputRepeats", exactPairedInputRepeats);
            evidence.getDynamicObject()->setProperty (
                "exactIsolatedRepeats", exactIsolatedRepeats);
            evidence.getDynamicObject()->setProperty ("metricsComplete", metricsComplete);
            evidence.getDynamicObject()->setProperty (
                "tailMetricsComplete", tailMetricsComplete);
            evidence.getDynamicObject()->setProperty ("metricsPass", metricsPass);
            evidence.getDynamicObject()->setProperty ("referenceRms", referenceRms);
            evidence.getDynamicObject()->setProperty (
                "isolatedResidualRms", isolatedResidualRms);
            evidence.getDynamicObject()->setProperty (
                "isolatedResidualBound", differential::silenceFloor);
            evidence.getDynamicObject()->setProperty ("residualPass", residualPass);
            evidence.getDynamicObject()->setProperty (
                "strictPass", selfControl ? selfControlPass : parityPass);
        }
        return CaseResult {CaseStatus::Blocked, {}, {}, evidence, std::move (measurement)};
    };
    auto batch = resumeSource
        ? executeRecoveredBatch (
            manifest, recovered->batch, executeCase, progressObserver)
        : executeBatch (manifest, executeCase, progressObserver);

    std::size_t roomParityCount = 0, roomParityPassCount = 0;
    std::size_t roomSelfControlCount = 0, roomSelfControlPassCount = 0;
    std::size_t roomExactRepeatCount = 0, roomSourceIdentityCount = 0;
    double roomMaximumResidual = 0.0, roomMeanResidual = 0.0;
    std::string roomSourceIdentityAnchor = roomSourceIdentityCase;
    std::size_t utilityPassCount = 0, utilitySilenceCount = 0;
    std::size_t utilityControlCount = 0, utilityControlPassCount = 0;
    std::size_t utilityExactCount = 0, utilityStrictCount = 0, utilityCloseCount = 0;
    if (utilityCampaign)
    {
        for (auto& completed : batch.cases)
        {
            auto& detail = completed.result.evidence;
            bool controlPass = true;
            double signedResidual = 0.0;
            if (! completed.definition.controlCaseId.empty())
            {
                ++utilityControlCount;
                const auto control = std::find_if (
                    batch.cases.begin(), batch.cases.end(),
                    [&] (const CompletedCase& candidate)
                    {
                        return candidate.definition.id
                            == completed.definition.controlCaseId;
                    });
                const auto target = utilityReferences.find (completed.definition.id);
                const auto controlReference = utilityReferences.find (
                    completed.definition.controlCaseId);
                const auto& edit = completed.definition.parameters.front();
                controlPass = control != batch.cases.end()
                    && target != utilityReferences.end()
                    && controlReference != utilityReferences.end()
                    && utilityControlDirection (
                        edit.id, edit.value, target->second, controlReference->second,
                        signedResidual);
                utilityControlPassCount += controlPass ? 1 : 0;
            }
            detail.getDynamicObject()->setProperty (
                "utilityControlPass", controlPass);
            detail.getDynamicObject()->setProperty (
                "utilityControlSignedResidual", signedResidual);
            const auto proofPass =
                completed.result.status != CaseStatus::Blocked
                && static_cast<bool> (
                    detail.getProperty ("utilityParityPass", false))
                && controlPass;
            if (proofPass)
            {
                ++utilityPassCount;
                const auto silence =
                    static_cast<bool> (detail.getProperty ("utilitySilencePass", false));
                utilitySilenceCount += silence ? 1 : 0;
                completed.result.status = silence
                    ? CaseStatus::SilencePass
                    : completed.definition.controlCaseId.empty()
                        ? CaseStatus::MetricPass
                        : CaseStatus::AudiblePass;
                completed.result.firstFailureStage.clear();
                completed.result.firstFailure.clear();
                const auto* isolated =
                    detail["isolatedUtility"].getDynamicObject();
                const auto* endToEnd =
                    detail["endToEndUtility"].getDynamicObject();
                REQUIRE(isolated != nullptr);
                REQUIRE(endToEnd != nullptr);
                utilityExactCount +=
                    static_cast<bool> (isolated->getProperty ("exact")) ? 1 : 0;
                utilityStrictCount +=
                    static_cast<bool> (isolated->getProperty ("strict")) ? 1 : 0;
                utilityCloseCount +=
                    static_cast<bool> (isolated->getProperty ("close")) ? 1 : 0;
            }
            else if (completed.result.status != CaseStatus::Blocked)
            {
                completed.result.status = CaseStatus::Mismatch;
                completed.result.firstFailureStage = "utility-parity";
                completed.result.firstFailure =
                    "Utility Gain did not pass repeat, input, control, or audio comparison.";
            }
        }
    }
    if (roomCampaign)
    {
        for (auto& completed : batch.cases)
        {
            const auto& detail = completed.result.evidence;
            const auto selfControl =
                static_cast<bool> (detail.getProperty ("selfControl", false));
            const auto strictPass =
                static_cast<bool> (detail.getProperty ("strictPass", false));
            const auto residual =
                static_cast<double> (detail.getProperty ("isolatedResidualRms", 0.0));
            if (static_cast<bool> (
                    detail.getProperty ("exactSolsticeRepeats", false)))
                ++roomExactRepeatCount;
            if (selfControl)
            {
                ++roomSelfControlCount;
                roomSelfControlPassCount += strictPass ? 1 : 0;
            }
            else
            {
                ++roomParityCount;
                roomParityPassCount += strictPass ? 1 : 0;
                roomMeanResidual += residual;
                roomMaximumResidual = std::max (roomMaximumResidual, residual);
                roomSourceIdentityCount += static_cast<bool> (
                    detail.getProperty ("sourceSampleIdentity", false)) ? 1 : 0;
            }
            if (! strictPass && completed.result.status != CaseStatus::Blocked)
            {
                completed.result.status = CaseStatus::Mismatch;
                completed.result.firstFailureStage = "strict-room-transfer";
                completed.result.firstFailure =
                    "Room Reverb did not pass the isolated repeat, identity, tail, or residual check.";
            }
        }
        roomMeanResidual = roomParityCount == 0
            ? 0.0 : roomMeanResidual / static_cast<double> (roomParityCount);
    }
    std::size_t modelControlPasses = 0;
    std::size_t modelClosePasses = 0;
    std::size_t modelStrictEndToEndPasses = 0;
    juce::Array<juce::var> modelControls;
    if (modelDistortionCampaign)
    {
        for (auto& completed : batch.cases)
        {
            if (completed.result.status == CaseStatus::MetricPass)
                ++modelStrictEndToEndPasses;
            if (completed.result.status != CaseStatus::Mismatch)
                continue;
            const auto* metrics =
                completed.result.evidence["metrics"].getDynamicObject();
            if (metrics == nullptr)
                continue;
            std::size_t failures = 0;
            bool close = true;
            juce::Array<juce::var> closeMetrics;
            for (const auto& property : metrics->getProperties())
            {
                const auto* metric = property.value.getDynamicObject();
                if (metric == nullptr
                    || static_cast<bool> (metric->getProperty ("matches")))
                    continue;
                ++failures;
                const auto name = property.name.toString().toStdString();
                const auto difference =
                    static_cast<double> (metric->getProperty ("difference"));
                const bool allowed =
                    (name == "sideToMidDb" && difference <= 3.0)
                    || (name == "softLevelDb" && difference <= 1.5)
                    || (name == "onsetFrame" && difference <= 2048.0);
                close = close && allowed;
                auto detail = std::make_unique<juce::DynamicObject>();
                detail->setProperty ("name", juce::String (name));
                detail->setProperty ("difference", difference);
                closeMetrics.add (juce::var (detail.release()));
            }
            if (failures == 0 || failures > 2 || ! close)
                continue;
            completed.result.status = CaseStatus::MetricPass;
            completed.result.firstFailureStage.clear();
            completed.result.firstFailure.clear();
            completed.result.evidence.getDynamicObject()->setProperty (
                "endToEndClosePass", true);
            completed.result.evidence.getDynamicObject()->setProperty (
                "endToEndCloseMetrics", closeMetrics);
            ++modelClosePasses;
        }
        const std::array<std::tuple<std::string, std::string, std::string>, 7> controls {{
            {"Drive", "0", "1"}, {"Kind", "0", "24"}, {"Low Cut", "0", "1"},
            {"High Cut", "0", "1"}, {"Input Gain", "0.5", "1"},
            {"Output Gain", "0.5", "1"}, {"Dry / Wet", "0.5", "1"}}};
        for (const auto& [control, low, high] : controls)
        {
            const auto field = "Effect 1 Model Distortion " + control;
            const auto find = [&] (const std::string& value)
            {
                return std::find_if (batch.cases.begin(), batch.cases.end(),
                    [&] (const CompletedCase& item)
                    {
                        return item.definition.fieldIds == std::vector<std::string> {field}
                            && ! item.definition.parameters.empty()
                            && item.definition.parameters.front().value == value;
                    });
            };
            const auto lowCase = find (low);
            const auto highCase = find (high);
            REQUIRE(lowCase != batch.cases.end());
            REQUIRE(highCase != batch.cases.end());
            REQUIRE(lowCase->result.measurement);
            REQUIRE(highCase->result.measurement);
            const auto referenceDelta =
                highCase->result.measurement->equator2.front().paired.at (
                    "outputRmsDb").value
                - lowCase->result.measurement->equator2.front().paired.at (
                    "outputRmsDb").value;
            const auto solsticeDelta =
                highCase->result.measurement->solstice.front().paired.at (
                    "outputRmsDb").value
                - lowCase->result.measurement->solstice.front().paired.at (
                    "outputRmsDb").value;
            const auto pass = std::abs (referenceDelta) > 0.05
                && std::abs (solsticeDelta) > 0.05
                && std::signbit (referenceDelta) == std::signbit (solsticeDelta);
            modelControlPasses += pass ? 1 : 0;
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty ("field", juce::String (field));
            item->setProperty ("controlValue", juce::String (low));
            item->setProperty ("testValue", juce::String (high));
            item->setProperty ("metric", "outputRmsDb");
            item->setProperty ("referenceDelta", referenceDelta);
            item->setProperty ("solsticeDelta", solsticeDelta);
            item->setProperty ("pass", pass);
            modelControls.add (juce::var (item.release()));
        }
    }

    auto evidence = campaignEvidence (batch);
    if (musicalCampaign)
    {
        evidence.getDynamicObject()->setProperty ("mode", "musical");
        const auto* cases = evidence["cases"].getArray();
        for (const auto& item : *cases)
            item.getDynamicObject()->setProperty ("listeningOnly", true);
        for (const auto& anchor : batch.anchors)
            CHECK(anchor.result.measurement.has_value());
    }
    if (roomCampaign)
    {
        auto proof = std::make_unique<juce::DynamicObject>();
        proof->setProperty ("schemaVersion", 1);
        proof->setProperty ("sourceIdentityAnchorCase", juce::String (roomSourceIdentityAnchor));
        proof->setProperty ("caseCount", static_cast<int> (batch.cases.size()));
        proof->setProperty ("parityCaseCount", static_cast<int> (roomParityCount));
        proof->setProperty ("parityPassCount", static_cast<int> (roomParityPassCount));
        proof->setProperty (
            "sourceIdentityPassCount", static_cast<int> (roomSourceIdentityCount));
        proof->setProperty (
            "selfControlCount", static_cast<int> (roomSelfControlCount));
        proof->setProperty (
            "selfControlPassCount", static_cast<int> (roomSelfControlPassCount));
        proof->setProperty (
            "exactSolsticeRepeatCount", static_cast<int> (roomExactRepeatCount));
        proof->setProperty ("meanIsolatedResidualRms", roomMeanResidual);
        proof->setProperty ("maxIsolatedResidualRms", roomMaximumResidual);
        proof->setProperty ("residualBound", differential::silenceFloor);
        evidence.getDynamicObject()->setProperty (
            "roomReverbProof", juce::var (proof.release()));
    }
    if (modelDistortionCampaign)
    {
        auto proof = std::make_unique<juce::DynamicObject>();
        proof->setProperty ("schemaVersion", 1);
        proof->setProperty ("caseCount", static_cast<int> (batch.cases.size()));
        proof->setProperty (
            "strictEndToEndPassCount", static_cast<int> (modelStrictEndToEndPasses));
        proof->setProperty (
            "closeEndToEndPassCount", static_cast<int> (modelClosePasses));
        proof->setProperty ("audibleControlCount", static_cast<int> (modelControlPasses));
        proof->setProperty ("audibleControls", modelControls);
        const auto zeroMix = std::find_if (batch.cases.begin(), batch.cases.end(),
            [] (const CompletedCase& item)
            {
                return item.definition.id
                    == "Model Dist/slot-1/Effect 1 Model Distortion Dry / Wet/0";
            });
        const auto exactEmptyRack = zeroMix != batch.cases.end()
            && static_cast<bool> (
                zeroMix->result.evidence.getProperty ("exactEmptyRack", false));
        proof->setProperty ("exactEmptyRack", exactEmptyRack);
        evidence.getDynamicObject()->setProperty (
            "modelDistortionProof", juce::var (proof.release()));
    }
    if (utilityCampaign)
    {
        auto proof = std::make_unique<juce::DynamicObject>();
        proof->setProperty ("caseCount", static_cast<int> (batch.cases.size()));
        proof->setProperty ("passCount", static_cast<int> (utilityPassCount));
        proof->setProperty ("silencePassCount", static_cast<int> (utilitySilenceCount));
        proof->setProperty ("controlCount", static_cast<int> (utilityControlCount));
        proof->setProperty (
            "controlPassCount", static_cast<int> (utilityControlPassCount));
        proof->setProperty (
            "exactComparisonCount", static_cast<int> (utilityExactCount));
        proof->setProperty (
            "strictComparisonCount", static_cast<int> (utilityStrictCount));
        proof->setProperty (
            "closeComparisonCount", static_cast<int> (utilityCloseCount));
        evidence.getDynamicObject()->setProperty (
            "utilityGainProof", juce::var (proof.release()));
    }
    REQUIRE(validCampaignEvidence (evidence));
    const auto runFolder = juce::File (juce::String (runDirectory->wstring().c_str()));
    const auto evidenceText = juce::JSON::toString (evidence, true) + "\n";
    const auto campaignFile = runFolder.getChildFile ("campaign.json");
    REQUIRE(campaignFile.replaceWithText (evidenceText));
    std::cout << "Evidence: " << campaignFile.getFullPathName() << '\n';
    if (const auto* copy = std::getenv ("SOLSTICE_DIFFERENTIAL_OUTPUT"); copy != nullptr && *copy != '\0')
    {
        REQUIRE(juce::File (copy).replaceWithText (evidenceText));
        std::cout << "Evidence copy: " << juce::File (copy).getFullPathName() << '\n';
    }
    const auto wavIndex = runFolder.getChildFile ("index.json");
    REQUIRE(wavIndex.replaceWithText (
        juce::JSON::toString (listeningIndex (evidence, exported, runId), true) + "\n"));
    std::cout << "Aligned WAV index: " << wavIndex.getFullPathName() << '\n';
    const std::size_t completedPairs = std::accumulate (
        exported.begin(), exported.end(), std::size_t {0},
        [] (const std::size_t total, const auto& item) { return total + item.second.size(); });
    std::cout << "Aligned WAV pairs: " << completedPairs << '\n';
    const auto* totals = evidence["statusCounts"].getDynamicObject();
    for (const auto& completed : batch.cases)
        std::cout << completed.definition.id << ": "
                  << statusName (completed.result.status) << ": "
                  << completed.result.firstFailureStage << ": "
                  << completed.result.firstFailure << '\n';
    for (const auto* name : {"silence-pass", "metric-pass", "audible-pass", "mismatch", "blocked"})
        std::cout << name << ": " << static_cast<int> (totals->getProperty (name)) << '\n';
    if (! musicalCampaign && ! chorusCampaign && ! modulation274Campaign)
        CHECK(static_cast<int> (totals->getProperty ("mismatch")) == 0);
    CHECK(static_cast<int> (totals->getProperty ("blocked")) == 0);
    if (roomCampaign)
    {
        CHECK(roomParityCount == 12);
        CHECK(roomParityPassCount == 12);
        CHECK(roomSourceIdentityCount == 12);
        CHECK(roomSelfControlCount == 1);
        CHECK(roomSelfControlPassCount == 1);
        CHECK(roomExactRepeatCount == 13);
        CHECK(roomMaximumResidual < differential::silenceFloor);
    }
    if (modelDistortionCampaign)
    {
        CHECK(modelControlPasses == 7);
        CHECK(static_cast<int> (totals->getProperty ("metric-pass")) == 42);
        CHECK(static_cast<int> (totals->getProperty ("silence-pass")) == 2);
    }
    if (utilityCampaign)
    {
        CHECK(utilityPassCount == batch.cases.size());
        const auto silenceRows = std::count_if (
            batch.cases.begin(), batch.cases.end(),
            [] (const CompletedCase& item)
            {
                return item.definition.parameters.size() == 1
                    && item.definition.parameters.front().id
                        == "Effect 1 Utility Gain"
                    && item.definition.parameters.front().value == "0";
            });
        const auto controlRows = std::count_if (
            batch.cases.begin(), batch.cases.end(),
            [] (const CompletedCase& item)
            {
                return ! item.definition.controlCaseId.empty();
            });
        CHECK(utilitySilenceCount == static_cast<std::size_t> (silenceRows));
        CHECK(utilityControlCount == static_cast<std::size_t> (controlRows));
        CHECK(utilityControlPassCount == utilityControlCount);
    }
    if (flangerCampaign)
    {
        CHECK(static_cast<int> (totals->getProperty ("audible-pass")) == 8);
        CHECK(static_cast<int> (totals->getProperty ("metric-pass")) == 16);
        CHECK(static_cast<int> (totals->getProperty ("silence-pass")) == 0);
        CHECK(static_cast<int> (totals->getProperty ("mismatch")) == 0);
        CHECK(static_cast<int> (totals->getProperty ("blocked")) == 0);
    }
    if (phaserCampaign)
    {
        CHECK(static_cast<int> (totals->getProperty ("audible-pass")) == 9);
        CHECK(static_cast<int> (totals->getProperty ("metric-pass")) == 18);
        CHECK(static_cast<int> (totals->getProperty ("mismatch")) == 0);
        CHECK(static_cast<int> (totals->getProperty ("blocked")) == 0);
        CHECK(completedPairs == 89);
    }
    CHECK(completedPairs > 0);
}

TEST_CASE("compare Chorus with symmetric metrics")
{
    using differential::EffectCase;
    using differential::Features;
    using solstice::synth::EffectRack;
    using solstice::synth::StereoBlock;

    const auto& manifest = differential::differentialManifest();
    const auto pink = std::find_if (manifest.begin(), manifest.end(), [] (const auto& item)
    {
        return item.id == "pink-noise-dry-strike";
    });
    REQUIRE(pink != manifest.end());
    const auto base = buildPreset (*pink);
    REQUIRE_MESSAGE(base.ok(), base.error);
    const auto root = juce::File (SOLSTICE_SOURCE_DIR);
    const auto items = differential::effectCases (root);
    juce::ScopedJuceInitialiser_GUI juce;
    juce::DynamicLibrary referenceModule;
    const auto reference = inspectReferencePlugin (referenceModule, referencePath, false);
    REQUIRE_MESSAGE(reference.error.empty(), reference.error);
    const synth::LocalAssetResolver assets ({}, {});
    const auto events = differential::fixedMidi (differential::MidiFixture::Velocity);
    const auto performance = performanceSnapshot (pink->performance);
    auto definition = *pink;
    definition.fieldIds = {"Effect 1 Type"};
    definition.effect = differential::CaseEffect::Chorus;

    const auto dryDocument = buildEffectPreset (
        base.value->document, {"Chorus Control", "Effect 1 Type", "0"});
    ReferenceReadback dryReadback;
    PerformanceReadback dryPerformance;
    std::string dryError;
    bool dryReadbackMatches = true;
    const auto dryReference = renderReferenceBatch (
        reference, *dryDocument, definition, events, dryReadback, dryPerformance,
        stochasticRepeats, dryError, dryReadbackMatches);
    REQUIRE_MESSAGE(dryError.empty(), dryError);
    REQUIRE(dryReadbackMatches);

    const auto collect = [] (const RenderBatch& batch, std::vector<Features>& output)
    {
        for (std::size_t run = 0; run < batch.renders.size(); ++run)
        {
            const auto latency = batch.latency[run];
            REQUIRE(latency >= 0);
            REQUIRE(static_cast<std::size_t> (latency) <= latencyPadding);
            auto measured = differential::measure (
                batch.renders[run], preRollFrames + static_cast<std::size_t> (latency),
                frames, soft, loud);
            REQUIRE(measured);
            output.push_back (std::move (*measured));
        }
    };

    std::size_t cases = 0, isolatedPasses = 0, endToEndPasses = 0, endToEndOnsetPasses = 0;
    const differential::History history;
    juce::Array<juce::var> evidenceRows;
    for (const auto& item : items)
    {
        if (item.family != "Chorus")
            continue;
        ++cases;
        std::cout << "Case: " << item.id() << std::endl;
        const auto document = buildEffectPreset (base.value->document, item);
        const auto compiled = synth::compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));

        definition.fieldIds = {item.field};
        ReferenceReadback readback;
        PerformanceReadback performanceReadback;
        std::string referenceError;
        bool readbacksMatch = true;
        const auto host = renderReferenceBatch (
            reference, *document, definition, events, readback, performanceReadback,
            stochasticRepeats, referenceError, readbacksMatch);
        REQUIRE_MESSAGE(referenceError.empty(), referenceError);
        REQUIRE(readbacksMatch);

        RenderBatch native;
        for (std::size_t run = 0; run < stochasticRepeats; ++run)
        {
            native.renders.push_back (renderNative (*compiled.preset, events, performance));
            native.latency.push_back (0);
        }
        std::vector<Features> hostFeatures, nativeFeatures;
        collect (host, hostFeatures);
        collect (native, nativeFeatures);
        const auto endToEnd = differential::compareRenders (
            hostFeatures, nativeFeatures, history, history, true);
        const auto endToEndFailures = std::count_if (
            endToEnd.begin(), endToEnd.end(),
            [] (const auto& metric) { return ! metric.matches(); });
        const auto endToEndOnsetFailures = std::count_if (
            endToEnd.begin(), endToEnd.end(), [] (const auto& metric)
            {
                return metric.name == "onsetFrame" && ! metric.matches();
            });
        for (const auto& metric : endToEnd)
            if (! metric.matches())
                std::cout << "  end-to-end " << metric.name << ": "
                          << metric.equator2 << " vs " << metric.solstice << "; "
                          << metric.difference() << " > " << metric.tolerance() << '\n';
        if (endToEndFailures == 0)
            ++endToEndPasses;
        if (endToEndOnsetFailures == 0)
            ++endToEndOnsetPasses;

        auto isolated = dryReference;
        for (auto& repeat : isolated.renders)
        {
            EffectRack rack (compiled.preset->effects, renderRate);
            StereoBlock fx1, fx2;
            for (std::size_t start = 0; start < renderFrames; start += blockSize)
            {
                fx2 = {};
                for (std::size_t frame = 0; frame < blockSize; ++frame)
                {
                    fx1.left[frame] = repeat.interleavedSamples[(start + frame) * 2];
                    fx1.right[frame] = repeat.interleavedSamples[(start + frame) * 2 + 1];
                }
                rack.processBlock (
                    fx1.left.data(), fx1.right.data(), fx2.left.data(), fx2.right.data(), blockSize);
                for (std::size_t frame = 0; frame < blockSize; ++frame)
                {
                    repeat.interleavedSamples[(start + frame) * 2]
                        = fx1.left[frame] + fx2.left[frame];
                    repeat.interleavedSamples[(start + frame) * 2 + 1]
                        = fx1.right[frame] + fx2.right[frame];
                }
            }
        }
        std::vector<Features> isolatedFeatures;
        collect (isolated, isolatedFeatures);
        const auto isolatedMetrics = differential::compareRenders (
            hostFeatures, isolatedFeatures, history, history, true);
        const auto isolatedFailures = std::count_if (
            isolatedMetrics.begin(), isolatedMetrics.end(),
            [] (const auto& metric) { return ! metric.matches(); });
        for (const auto& metric : isolatedMetrics)
            if (! metric.matches())
                std::cout << "  isolated " << metric.name << ": "
                          << metric.equator2 << " vs " << metric.solstice << "; "
                          << metric.difference() << " > " << metric.tolerance() << '\n';
        if (isolatedFailures == 0)
            ++isolatedPasses;
        auto row = std::make_unique<juce::DynamicObject>();
        row->setProperty ("schema", "solstice.chorus-symmetric-evidence");
        row->setProperty ("schemaVersion", 2);
        row->setProperty ("case", juce::String (item.id()));
        row->setProperty ("family", juce::String (item.family));
        row->setProperty ("field", juce::String (item.field));
        row->setProperty ("value", juce::String (item.value));
        row->setProperty ("slot", static_cast<int> (item.slot));
        row->setProperty ("presetUuid", juce::String (document->uuid().value));
        const auto presetHash = solstice::win::sha256Bytes (*document->bytes());
        REQUIRE_MESSAGE(presetHash.status.ok, presetHash.status.message);
        row->setProperty ("presetSha256", juce::String (presetHash.sha256));
        row->setProperty ("equator2Vst3Sha256", juce::String (reference.hash));
        row->setProperty ("sampleRate", static_cast<int> (renderRate));
        row->setProperty ("blockSize", static_cast<int> (blockSize));
        row->setProperty ("frames", static_cast<int> (frames));
        row->setProperty ("repeats", static_cast<int> (stochasticRepeats));
        row->setProperty (
            "windowSamplePolicy", "pooled render windows; not independent repeats");
        row->setProperty ("isolatedMetricFailures", static_cast<int> (isolatedFailures));
        row->setProperty (
            "endToEndOnsetFailures", static_cast<int> (endToEndOnsetFailures));
        row->setProperty ("endToEndMetricFailures", static_cast<int> (std::count_if (
            endToEnd.begin(), endToEnd.end(),
            [] (const auto& metric) { return ! metric.matches(); })));
        auto endToEndEvidence = std::make_unique<juce::DynamicObject>();
        for (const auto& metric : endToEnd)
            endToEndEvidence->setProperty (
                juce::String (metric.name), differential::scalarEvidence (metric));
        row->setProperty ("endToEndMetrics", juce::var (endToEndEvidence.release()));
        auto isolatedEvidence = std::make_unique<juce::DynamicObject>();
        for (const auto& metric : isolatedMetrics)
            isolatedEvidence->setProperty (
                juce::String (metric.name), differential::scalarEvidence (metric));
        row->setProperty ("isolatedMetrics", juce::var (isolatedEvidence.release()));
        evidenceRows.add (juce::var (row.release()));
        std::cout << "Matrix: isolated "
                  << (isolatedFailures == 0 ? "pass" : "fail")
                  << "; end-to-end "
                  << (endToEndFailures == 0 ? "pass" : "fail")
                  << "; end-to-end onset "
                  << (endToEndOnsetFailures == 0 ? "pass" : "fail") << '\n';
    }
    CHECK(cases == 13);
    CHECK(isolatedPasses == cases);
    CHECK(endToEndPasses == cases);
    CHECK(endToEndOnsetPasses == cases);
    REQUIRE(evidenceRows.size() == static_cast<int> (cases));
    if (const auto* evidenceOutput = std::getenv ("SOLSTICE_CHORUS_EVIDENCE_OUTPUT"))
    {
        juce::String lines;
        for (const auto& row : evidenceRows)
            lines += juce::JSON::toString (row, true) + "\n";
        const juce::File output (evidenceOutput);
        REQUIRE_MESSAGE(output.replaceWithText (lines),
                         "Cannot write Chorus symmetric evidence.");
        std::cout << "Evidence: " << output.getFullPathName() << '\n';
    }
    std::cout << "Chorus symmetric: isolated " << isolatedPasses << '/' << cases
              << "; end-to-end " << endToEndPasses << '/' << cases
              << "; end-to-end onset " << endToEndOnsetPasses << '/' << cases << '\n';
}
