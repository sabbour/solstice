#include "PrismNoteAnalysis.h"
#include "DesktopAudioSettings.h"
#include "PrismCache.h"
#include "PrismController.h"
#include "PrismLocalImport.h"
#include "PrismStemChoice.h"
#include "PrismAudition.h"
#include "PrismMatch.h"
#include "PrismSeparation.h"
#include "Preset.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <process.h>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace app = solstice::app;

class SmokeDirectory final
{
public:
    SmokeDirectory()
        : path_(std::filesystem::temp_directory_path()
                / ("spn-" + std::to_string(_getpid())))
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~SmokeDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

struct Tone
{
    double start;
    double end;
    double frequency;
    double level;
};

void writePhrase(const std::filesystem::path& path, const std::vector<Tone>& tones, double seconds)
{
    std::filesystem::create_directories(path.parent_path());
    constexpr int kSampleRate = 22050;
    const auto frames = static_cast<int>(seconds * kSampleRate);
    std::vector<float> samples(static_cast<std::size_t>(frames));
    constexpr double kPi = 3.14159265358979323846;
    for (const auto& tone : tones) {
        for (int frame = 0; frame < frames; ++frame) {
            const auto time = static_cast<double>(frame) / kSampleRate;
            if (time < tone.start || time >= tone.end)
                continue;
            const auto attack = std::min(1.0, (time - tone.start) / 0.02);
            const auto release = std::min(1.0, (tone.end - time) / 0.08);
            samples[static_cast<std::size_t>(frame)] += static_cast<float>(
                tone.level * attack * release * std::sin(2.0 * kPi * tone.frequency * (time - tone.start)));
        }
    }

    std::unique_ptr<juce::OutputStream> stream(
        new juce::FileOutputStream(
            juce::File(path.wstring().c_str())));
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(kSampleRate)
        .withNumChannels(1)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, frames));
}

void writeTone(
    const std::filesystem::path& path,
    const std::vector<double>& frequencies,
    double seconds)
{
    std::vector<Tone> tones;
    for (const auto hz : frequencies)
        tones.push_back({ 0.0, seconds, hz, 0.6 / static_cast<double>(frequencies.size()) });
    writePhrase(path, tones, seconds);
}

void writeMelody(const std::filesystem::path& path)
{
    std::vector<Tone> tones;
    double start = 0.08;
    for (const auto hz : { 440.0, 523.251, 659.255, 523.251 }) {
        tones.push_back({start, start + 0.38, hz, 0.45});
        tones.push_back({start, start + 0.32, hz * 2, 0.18});
        tones.push_back({start, start + 0.22, hz * 3, 0.08});
        start += 0.48;
    }
    writePhrase(path, tones, 2.0);
}

std::filesystem::path writeCachedStem(
    const std::filesystem::path& root,
    std::string_view id,
    std::uint64_t start,
    std::uint64_t end,
    const std::vector<double>& frequencies,
    double seconds)
{
    const auto path = root / "sources" / "synthetic" / "clips"
        / (std::to_string(start) + "-" + std::to_string(end))
        / (std::string(id) + ".wav");
    writeTone(path, frequencies, seconds);
    return path;
}

} // namespace

TEST_CASE("MuScriptor Large opens masked Settings and refreshes the first-use link")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    SmokeDirectory directory;
    app::PrismTokenStore tokens { L"Solstice.Tests." + std::to_wstring(_getpid()) };
    struct Cleanup {
        app::PrismTokenStore& tokens;
        ~Cleanup() { (void) tokens.remove(); }
    } cleanup { tokens };
    juce::ApplicationProperties properties;
    juce::PropertiesFile::Options options;
    options.applicationName = "SolsticeTokenSmoke";
    options.doNotSave = true;
    properties.setStorageParameters(options);
    app::HostService host(properties);
    solstice::ui::AppShell shell;
    shell.setSize(1200, 800);
    app::PrismController prism(shell, directory.path() / "cache");
    app::DesktopAudioSettings settings(shell, host, {}, tokens);
    prism.useTokenSettings([&] {
        settings.show(&prism);
        settings.panel().showPrismSettings();
    }, tokens);
    prism.open();
    CHECK(prism.panel().model().needsHuggingFaceToken);
    prism.panel().tokenSettingsButton().onClick();
    REQUIRE(shell.modal() == &settings.panel());
    auto controls = settings.panel().controls();
    REQUIRE(controls.size() == 8);
    auto& field = dynamic_cast<juce::TextEditor&>(*controls[3]);
    CHECK(field.getPasswordCharacter() != 0);
    for (auto draft : { "first-test-value", "replacement-test-value" }) {
        field.setText(draft);
        field.onReturnKey();
        CHECK(field.isEmpty());
        REQUIRE(tokens.present());
        CHECK_FALSE(prism.panel().model().needsHuggingFaceToken);
        CHECK_FALSE(properties.getUserSettings()->getAllProperties().getAllValues().contains(draft));
    }
    dynamic_cast<juce::Button&>(*controls[5]).onClick();
    CHECK_FALSE(tokens.present());
    CHECK(prism.panel().model().needsHuggingFaceToken);
}

TEST_CASE("MuScriptor Large refuses an empty offline cache and leaves no note entry")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(cache.root(), "other", 0, 22050, { 440.0 }, 1);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "note-model.json";
    const auto result = app::analyzePrismStem(cache, manifest, "synthetic", {stem, "other", 0, 22050},
                                               {}, app::PrismModelDownload::Refused);
    CHECK(result.status == app::PrismNoteAnalysisStatus::ModelUnavailable);
    CHECK_FALSE(std::filesystem::exists(cache.root() / "sources" / "synthetic" / "analysis"));
}

TEST_CASE("MuScriptor reuses the original Small notes offline but never for a different model")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(cache.root(), "other", 0, 22050, { 440.0 }, 1);
    const auto hash = juce::String(solstice::win::sha256File(stem).sha256).toLowerCase().toStdString();
    REQUIRE(hash.size() == 64);
    const auto relative = std::filesystem::path("sources") / "synthetic" / "analysis" / "0-22050"
        / ("other-" + hash.substr(0, 16) + "-bbd482c786b895cf-muscriptor-small-v1.json");
    const auto entry = R"({"schemaVersion":1,"analysisVersion":"muscriptor-small-v1","provider":"CPU","stemSha256":")"
        + hash + R"(","modelSha256":"bbd482c786b895cf7d8f44185073d951adae2ebb8a66f82ca84cd1f84569549c","notes":[]})";
    REQUIRE(cache.publish(relative, entry).state == app::PrismCacheWrite::Published);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "note-model.json";
    const auto analyze = [&](app::PrismNoteModel model) {
        return app::analyzePrismStem(cache, manifest, "synthetic", {stem, "other", 0, 22050, model},
                                     {}, app::PrismModelDownload::Refused);
    };
    CHECK(analyze(app::PrismNoteModel::Small).fromCache);
    CHECK(analyze(app::PrismNoteModel::Medium).status == app::PrismNoteAnalysisStatus::ModelUnavailable);
    CHECK(analyze(app::PrismNoteModel::Large).status == app::PrismNoteAnalysisStatus::ModelUnavailable);
    const auto small = analyze(app::PrismNoteModel::Small);
    REQUIRE(small.fromCache);
    CHECK(small.modelPath == cache.root() / "models" / "muscriptor-small" / "model.safetensors");
}

TEST_CASE("MuScriptor Large cancels an active worker and retries offline")
{
    const auto root = juce::SystemStats::getEnvironmentVariable("SOLSTICE_PRISM_OFFLINE_CACHE", {});
    if (root.isEmpty())
        return;
    app::PrismCache cache(std::filesystem::u8path(root.toStdString()));
    const auto stem = cache.root() / "sources" / "synthetic" / "clips" / "0-44100" / "melody.wav";
    writeMelody(stem);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "note-model.json";
    const auto start = static_cast<std::uint64_t>(juce::Time::currentTimeMillis());
    const app::PrismNoteAnalysisInput input { stem, "other", start, start + 44100 };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    const auto stopped = app::analyzePrismStem(cache, manifest, "synthetic", input,
        [&] { return std::chrono::steady_clock::now() >= deadline; }, app::PrismModelDownload::Refused);
    REQUIRE(stopped.status == app::PrismNoteAnalysisStatus::Cancelled);
    CHECK(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(3));
    const auto retry = [&] {
        return app::analyzePrismStem(cache, manifest, "synthetic", input, {}, app::PrismModelDownload::Refused);
    };
    const auto result = retry();
    INFO(result.error);
    REQUIRE(result.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK_FALSE(result.fromCache);
    REQUIRE_FALSE(result.notes.empty());
    CHECK(result.notes.front().startSeconds >= 0);
    CHECK(result.notes.front().endSeconds <= 2);
    CHECK(result.notes.front().endSeconds > result.notes.front().startSeconds);
    CHECK(result.notes.front().frequencyHz == doctest::Approx(440 * std::exp2((result.notes.front().midiNote - 69) / 12.0)));
    const auto reused = retry();
    REQUIRE(reused.fromCache);
    REQUIRE(reused.notes.size() == result.notes.size());
    CHECK(reused.notes.front().midiNote == result.notes.front().midiNote);
    CHECK(reused.notes.front().endSeconds == doctest::Approx(result.notes.front().endSeconds));
}

TEST_CASE("PRISM accepts Cancel at the serialized note cache boundary")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto serialized = std::string {
        "{\"schemaVersion\":1,\"notes\":[]}"
    };
    bool serializedBeforeCancel = false;
    const auto path = std::filesystem::path(
        "sources") / "synthetic" / "analysis" / "0-1" / "notes.json";
    const auto result = cache.publish(
        path, serialized, [&serializedBeforeCancel, &serialized] {
            serializedBeforeCancel = !serialized.empty();
            return true;
        });
    CHECK(serializedBeforeCancel);
    CHECK(result.state == app::PrismCacheWrite::Cancelled);
    CHECK_FALSE(std::filesystem::exists(cache.root() / path));
}

// Opt-in: SOLSTICE_PRISM_OFFLINE_CACHE names a persistent PRISM cache. The first run downloads HTDemucs and MuScriptor
// Large to it. Later runs must work with the network off: spec acceptance 10. The test runs the app flow from a local
// WAV file to separation, the automatic stem choice, notes, a match, and candidate playback.
TEST_CASE("PRISM separates, finds notes, matches, and plays a local file from the cached models")
{
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "SOLSTICE_PRISM_OFFLINE_CACHE") != 0 || value == nullptr) {
        MESSAGE("SOLSTICE_PRISM_OFFLINE_CACHE is not set, so the offline smoke does not run.");
        return;
    }
    const std::filesystem::path cacheRoot(value);
    std::free(value);
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    namespace ui = solstice::ui;
    namespace preset = solstice::preset;
    SmokeDirectory directory;
    const auto song = directory.path() / "song.wav";
    writeMelody(song);
    juce::MemoryBlock songBytes;
    REQUIRE(juce::File(song.wstring().c_str()).loadFileAsData(songBytes));
    const auto tools = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    std::atomic<bool> separatorReturned { false };
    std::atomic<int> analyses { 0 };
    app::PrismSeparator separator = [&, manifest = tools / "separation-model.json"](
                                        app::PrismCache& cache, std::string_view sourceId,
                                        app::PrismSeparationClip clip, const std::function<bool()>& cancelled,
                                        const app::PrismProgress&) {
        const auto result = app::separatePrismClip(cache, manifest, sourceId, clip, cancelled);
        separatorReturned = true;
        return result;
    };
    app::PrismNoteAnalyzer analyzer = [&, manifest = tools / "note-model.json"](
                                          app::PrismCache& cache, std::string_view sourceId,
                                          const app::PrismNoteAnalysisInput& input,
                                          const std::function<bool()>& cancelled) {
        if (!separatorReturned)
            return app::PrismNoteAnalysisResult {};
        ++analyses;
        return app::analyzePrismStem(cache, manifest, sourceId, input, cancelled);
    };
    auto parsed = preset::parse(preset::emitInitMpe("00000000000000000000000000006810"));
    REQUIRE(parsed.valid());
    const auto starting = parsed.document;
    app::PrismPresetSource presetSource = [starting] { return app::PrismStartingPreset { starting, 1 }; };
    std::vector<std::size_t> played;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool) {
        played.push_back(audio.frames);
        status = { true, start };
        return std::string();
    };
    output.stop = [&status] { status = {}; };
    output.status = [&status] { return status; };

    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1200, 800);
    // The offline sandbox has the init preset but no factory preset library.
    app::PrismJointMatchers matchers;
    matchers.field = [](const auto& request, const auto&, const auto& render,
                        const auto& current, const auto& cancelled, const auto&) {
        return app::runPrismFieldMatch(request, render, current, cancelled);
    };
    app::PrismController prism(shell, cacheRoot, {}, {}, separator, analyzer, presetSource,
                               app::renderPrismNotes, {}, output, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    const auto& model = prism.panel().model();
    const auto settle = [&prism, &model](const std::function<bool()>& done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(600);
        do {
            prism.drain();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while (! done() && std::chrono::steady_clock::now() < deadline);
        INFO(model.error);
        REQUIRE(done());
    };

    prism.open();
    prism.act({ ui::PrismActionKind::DropFile, juce::String(song.wstring().c_str()) });
    settle([&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.state == ui::PrismImportState::Idle);
    prism.act({ ui::PrismActionKind::MarkClip, "0-44100" });
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    settle([&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    // The separation selects no stem and finds no notes. The test chooses the stem as PrismHeadless does.
    CHECK(analyses.load() == 0);
    REQUIRE(model.selectedStem.isEmpty());
    REQUIRE(model.stems.size() == 6);
    std::vector<std::filesystem::path> stems;
    for (const auto& row : model.stems)
        for (const auto& entry : std::filesystem::recursive_directory_iterator(cacheRoot / "sources"))
            if (entry.path().stem().string() == row.id.toStdString()
                && entry.path().parent_path().filename().string() == "0-44100")
                stems.push_back(entry.path());
    REQUIRE(stems.size() == 6);
    app::PrismCache cache(cacheRoot);
    const auto choice = app::choosePrismStemForClip(cache, model.sourceId.toStdString(), { 0, 44100 }, stems,
                                                    analyzer, [] { return false; }, app::PrismNoteModel::Large);
    REQUIRE((choice.status == app::PrismStemChoiceStatus::Measured
             || choice.status == app::PrismStemChoiceStatus::Estimate));
    prism.act({ ui::PrismActionKind::SelectStem, model.stems[choice.stem].id });
    settle([&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(analyses.load() == 2);
    REQUIRE(model.canStartMatch);
    prism.act({ ui::PrismActionKind::StartMatch, {} });
    settle([&model] {
        return model.state == ui::PrismImportState::Failed
            || (model.state == ui::PrismImportState::Idle && model.match.state != ui::PrismMatchState::None);
    });
    REQUIRE(model.stems.size() == 6);
    REQUIRE(model.notesState == ui::PrismNotesState::Ready);
    REQUIRE_FALSE(model.notes.empty());
    MESSAGE("Stem " << prism.selectedStemPath().filename().string() << ", " << model.notes.size()
                    << " notes, first MIDI " << model.notes.front().midiNote << ", match "
                    << model.match.beforeScore << " to " << model.match.afterScore);
    CHECK(std::abs(model.notes.front().midiNote - 69) <= 1);
    CHECK((model.match.state == ui::PrismMatchState::Improved
           || model.match.state == ui::PrismMatchState::NoImprovement));

    if (model.match.state == ui::PrismMatchState::Improved) {
        REQUIRE(model.match.canPlay);
        // Mark plays the new clip once. Only A/B counts here.
        played.clear();
        prism.act({ ui::PrismActionKind::PlayReference, {} });
        prism.act({ ui::PrismActionKind::PlayCandidate, {} });
        REQUIRE(played.size() == 2);
        CHECK(played[0] > 0);
        CHECK(played[1] == played[0]);
        prism.act({ ui::PrismActionKind::StopPlayback, {} });
    }
    juce::MemoryBlock songAfter;
    REQUIRE(juce::File(song.wstring().c_str()).loadFileAsData(songAfter));
    CHECK(songAfter == songBytes);
    CHECK(*starting->bytes() == *parsed.document->bytes());
}