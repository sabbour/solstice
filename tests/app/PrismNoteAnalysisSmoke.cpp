#include "PrismNoteAnalysis.h"
#include "PrismCache.h"
#include "PrismController.h"
#include "PrismLocalImport.h"
#include "PrismStemChoice.h"
#include "PrismAudition.h"
#include "PrismMatch.h"
#include "PrismSeparation.h"
#include "Preset.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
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

const app::PrismNote* noteNear(
    const std::vector<app::PrismNote>& notes, int midi)
{
    return std::find_if(
        notes.begin(), notes.end(),
        [midi](const auto& note) {
            return std::abs(note.midiNote - midi) <= 1;
        }) == notes.end()
        ? nullptr
        : &*std::find_if(
            notes.begin(), notes.end(),
            [midi](const auto& note) {
                return std::abs(note.midiNote - midi) <= 1;
            });
}

} // namespace

TEST_CASE("PRISM runs bounded Basic Pitch CPU analysis on one selected cached stem")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(
        cache.root(), "other", 22050, 55125, { 440.0 }, 1.5);
    const app::PrismNoteAnalysisInput input {
        stem, "other", 22050, 55125
    };
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";

    const auto result = app::analyzePrismStem(
        cache, manifest, "synthetic", input);
    INFO(result.error);
    REQUIRE(result.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(result.provider == "CPU");
    CHECK(result.modelPath.filename() == "nmp.onnx");
    CHECK_FALSE(result.stemSha256.empty());
    CHECK(result.modelSha256
          == "2c3c1d144bfa61ad236e92e169c13535c880469a12a047d4e73451f2c059a0ec");
    CHECK_FALSE(result.fromCache);
    REQUIRE(result.inferenceMilliseconds > 0);
    MESSAGE("Basic Pitch inference took "
            << result.inferenceMilliseconds << " ms.");

    const auto* a4 = noteNear(result.notes, 69);
    REQUIRE(a4 != nullptr);
    CHECK(a4->startSeconds >= 0.0);
    CHECK(a4->startSeconds < 0.35);
    CHECK(a4->endSeconds > 1.0);
    CHECK(a4->endSeconds <= 1.6);
    CHECK(a4->confidence > 0.2F);
    CHECK(a4->frequencyHz == doctest::Approx(440.0));
    CHECK(std::filesystem::is_regular_file(result.cachePath));

    auto oldName = result.cachePath.filename().string();
    oldName.replace(oldName.rfind("-v"), std::string::npos, "-v2.json");
    const auto legacy = result.cachePath.parent_path() / oldName;
    REQUIRE(legacy != result.cachePath);
    std::filesystem::rename(result.cachePath, legacy);
    const auto refreshed = app::analyzePrismStem(cache, manifest, "synthetic", input);
    REQUIRE(refreshed.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK_FALSE(refreshed.fromCache);
    CHECK(std::filesystem::is_regular_file(legacy));

    const auto reused = app::analyzePrismStem(
        cache, manifest, "synthetic", input);
    INFO(reused.error);
    REQUIRE(reused.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(reused.fromCache);
    CHECK(reused.inferenceMilliseconds == 0);
    CHECK(reused.cachePath == result.cachePath);
    CHECK(reused.stemSha256 == result.stemSha256);
    REQUIRE(reused.notes.size() == result.notes.size());
    for (std::size_t index = 0; index < result.notes.size(); ++index) {
        CHECK(reused.notes[index].startSeconds
              == doctest::Approx(result.notes[index].startSeconds));
        CHECK(reused.notes[index].endSeconds
              == doctest::Approx(result.notes[index].endSeconds));
        CHECK(reused.notes[index].midiNote == result.notes[index].midiNote);
        CHECK(reused.notes[index].confidence
              == doctest::Approx(result.notes[index].confidence));
    }

    const auto changedStem = writeCachedStem(
        cache.root(), "piano", 22050, 55125, { 440.0, 523.251 }, 1.5);
    const auto changed = app::analyzePrismStem(
        cache, manifest, "synthetic",
        { changedStem, "piano", 22050, 55125 });
    INFO(changed.error);
    REQUIRE(changed.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(changed.cachePath != result.cachePath);
    CHECK(changed.stemSha256 != result.stemSha256);
    REQUIRE(noteNear(changed.notes, 69) != nullptr);
    REQUIRE(noteNear(changed.notes, 72) != nullptr);
}

TEST_CASE("PRISM keeps a held chord across Basic Pitch windows and preserves quiet attacks and rests")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";
    const auto root = cache.root() / "sources" / "synthetic" / "clips";
    const auto chord = root / "chord.wav";
    writePhrase(chord, { { 0.1, 2.9, 130.812783, 0.2 },
                         { 0.1, 2.9, 164.813778, 0.2 },
                         { 0.1, 2.9, 195.997718, 0.2 } }, 3.0);
    const auto held = app::analyzePrismStem(cache, manifest, "synthetic", { chord, "other", 0, 66150 });
    INFO(held.error);
    REQUIRE(held.status == app::PrismNoteAnalysisStatus::Ready);
    REQUIRE(held.notes.size() == 3);
    for (const int pitch : { 48, 52, 55 }) {
        const auto* note = noteNear(held.notes, pitch);
        REQUIRE(note != nullptr);
        CHECK(note->midiNote == pitch);
        CHECK(note->startSeconds < 0.2);
        CHECK(note->endSeconds > 2.7);
    }

    const auto octave = root / "octave.wav";
    writePhrase(octave, { { 0.1, 2.9, 130.812783, 0.3 },
                          { 0.1, 2.9, 261.625565, 0.3 } }, 3.0);
    const auto pair = app::analyzePrismStem(cache, manifest, "synthetic", { octave, "other", 0, 66150 });
    INFO(pair.error);
    REQUIRE(pair.status == app::PrismNoteAnalysisStatus::Ready);
    REQUIRE(pair.notes.size() == 2);
    for (const int pitch : { 48, 60 }) {
        const auto* note = noteNear(pair.notes, pitch);
        REQUIRE(note != nullptr);
        CHECK(note->midiNote == pitch);
        CHECK(note->endSeconds > 2.7);
    }

    const auto repeats = root / "repeats.wav";
    writePhrase(repeats, { { 0.1, 0.8, 440.0, 0.4 },
                           { 0.8, 1.7, 440.0, 0.2 },
                           { 2.0, 2.9, 440.0, 0.1 } }, 3.0);
    const auto played = app::analyzePrismStem(cache, manifest, "synthetic", { repeats, "other", 0, 66150 });
    INFO(played.error);
    REQUIRE(played.status == app::PrismNoteAnalysisStatus::Ready);
    REQUIRE(played.notes.size() == 3);
    for (const auto& note : played.notes)
        CHECK(note.midiNote == 69);
    CHECK(std::abs(played.notes[1].startSeconds - 0.8) < 0.06);
    CHECK(std::abs(played.notes[1].endSeconds - 1.7) < 0.08);
    CHECK(std::abs(played.notes[2].startSeconds - 2.0) < 0.06);
}

TEST_CASE("PRISM keeps repeated attacks over a steady fundamental")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";
    // The second and third harmonics restart before, at, or after the window boundary.
    for (const double attack : { 1.4, 1.65, 2.7 }) {
        CAPTURE(attack);
        const auto stem = cache.root() / "sources" / "synthetic" / "clips"
            / (std::to_string(attack) + ".wav");
        writePhrase(stem, { { 0.1, 2.95, 220.0, 0.22 },
                            { 0.1, attack - 0.2, 440.0, 0.12 },
                            { 0.1, attack - 0.2, 660.0, 0.09 },
                            { attack, 2.95, 440.0, 0.12 },
                            { attack, 2.95, 660.0, 0.09 } }, 3.0);
        const auto result = app::analyzePrismStem(
            cache, manifest, "synthetic", { stem, "other", 0, 66150 });
        INFO(result.error);
        REQUIRE(result.status == app::PrismNoteAnalysisStatus::Ready);
        REQUIRE(result.notes.size() == 2);
        CHECK(result.notes[0].midiNote == 57);
        CHECK(result.notes[1].midiNote == 57);
        CHECK(std::abs(result.notes[0].endSeconds - attack) < 0.05);
        CHECK(std::abs(result.notes[1].startSeconds - attack) < 0.05);
    }
}

TEST_CASE("PRISM terminates an active Basic Pitch call on Cancel")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(
        cache.root(), "other", 0, 88200, { 440.0 }, 4.0);
    const app::PrismNoteAnalysisInput input {
        stem, "other", 0, 88200
    };
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";
    std::atomic<bool> cancel { false };
    std::atomic<bool> watched { false };
    auto pending = std::async(std::launch::async, [&] {
        const auto worker = std::this_thread::get_id();
        return app::analyzePrismStem(
            cache, manifest, "synthetic", input,
            [&cancel, &watched, worker] {
                if (std::this_thread::get_id() != worker)
                    watched = true;
                return cancel.load();
            });
    });
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!watched && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(watched);
    const auto stoppedAt = std::chrono::steady_clock::now();
    cancel = true;
    const auto result = pending.get();
    const auto stopMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - stoppedAt).count();
    MESSAGE("Basic Pitch stopped " << stopMilliseconds
                                  << " ms after Cancel.");
    CHECK(result.status == app::PrismNoteAnalysisStatus::Cancelled);
    CHECK(stopMilliseconds < 3000);
    CHECK_FALSE(std::filesystem::exists(
        cache.root() / "sources" / "synthetic" / "analysis"));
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

TEST_CASE("PRISM shows real Basic Pitch notes for the selected stem in the panel")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    namespace ui = solstice::ui;
    SmokeDirectory directory;
    const auto song = directory.path() / "song.wav";
    writeTone(song, { 440.0 }, 2.0);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";
    // The separator writes known stems: Other holds A4 and E5, and the other stems are silent.
    app::PrismSeparator separator = [](app::PrismCache& cache, std::string_view sourceId,
                                       app::PrismSeparationClip clip, const std::function<bool()>&, const app::PrismProgress&) {
        app::PrismSeparationResult result;
        result.status = app::PrismSeparationStatus::Ready;
        const auto seconds = static_cast<double>(clip.endFrame - clip.startFrame) / 22050.0;
        result.stems.resize(app::prismStemNames.size());
        for (std::size_t index = 0; index < result.stems.size(); ++index) {
            const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
            result.stems[index] = cache.root() / "sources" / std::string(sourceId) / "clips"
                / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame)) / (name + ".wav");
            writeTone(result.stems[index],
                      name == "other" ? std::vector<double> { 440.0, 659.255 } : std::vector<double> {}, seconds);
        }
        return result;
    };
    app::PrismNoteAnalyzer analyzer = [manifest](app::PrismCache& cache, std::string_view sourceId,
                                                 const app::PrismNoteAnalysisInput& input,
                                                 const std::function<bool()>& cancelled) {
        return app::analyzePrismStem(cache, manifest, sourceId, input, cancelled);
    };
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1200, 800);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, separator, analyzer);
    const auto& model = prism.panel().model();
    const auto settle = [&prism, &model] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        do {
            prism.drain();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while (model.state == ui::PrismImportState::Importing && std::chrono::steady_clock::now() < deadline);
        INFO(model.error);
        REQUIRE(model.state == ui::PrismImportState::Idle);
    };

    prism.open();
    prism.act({ ui::PrismActionKind::DropFile, juce::String(song.wstring().c_str()) });
    settle();
    prism.act({ ui::PrismActionKind::MarkClip, "11025-33075" });
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    settle();
    REQUIRE(model.stems.size() == 6);

    prism.act({ ui::PrismActionKind::SelectStem, "other" });
    settle();
    REQUIRE(model.notesState == ui::PrismNotesState::Ready);
    const auto has = [&model](int midi) {
        return std::any_of(model.notes.begin(), model.notes.end(),
                           [midi](const ui::PrismNoteRow& note) { return note.midiNote == midi; });
    };
    CHECK(has(69));
    CHECK(has(76));
    for (const auto& note : model.notes) {
        CHECK(note.startSeconds >= 0.5);
        CHECK(note.endSeconds <= 1.6);
    }
    REQUIRE(prism.panel().noteLine(0).isVisible());
    MESSAGE("Panel note: " << prism.panel().noteLine(0).getText());
    CHECK(prism.panel().noteLine(0).getText().contains(" Hz, 0:00."));

    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    CHECK(model.notes.empty());
    settle();
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(model.notes.empty());
    CHECK(prism.panel().noNotesBanner().isVisible());
    CHECK_FALSE(prism.panel().noteLine(0).isVisible());

    prism.act({ ui::PrismActionKind::SelectStem, "other" });
    settle();
    CHECK(prism.noteAnalysis().fromCache);
    CHECK(has(69));
}

namespace {

void writeSamples(const std::filesystem::path& path, const std::vector<float>& samples)
{
    std::filesystem::create_directories(path.parent_path());
    std::unique_ptr<juce::OutputStream> stream(new juce::FileOutputStream(juce::File(path.wstring().c_str())));
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(44100.0).withNumChannels(1).withBitsPerSample(32).withSampleFormat(
        juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, static_cast<int>(samples.size())));
}

} // namespace

TEST_CASE("PRISM chooses the quiet on-pitch stem from real Basic Pitch notes of the source mix")
{
    SmokeDirectory directory;
    constexpr std::size_t kFrames = 44100;
    constexpr double kPi = 3.14159265358979323846;
    // Piano holds a quiet A4. Drums has louder noise, and Guitar a louder glide from 150 Hz to 1.2 kHz with no
    // stable pitch. Both distractors are louder, but only Piano has its energy at the stable pitch of the mix.
    std::array<std::vector<float>, 6> stems;
    for (auto& stem : stems)
        stem.assign(kFrames, 0.0F);
    std::uint32_t state = 7;
    for (std::size_t frame = 0; frame < kFrames; ++frame) {
        const auto time = static_cast<double>(frame) / 44100.0;
        state = state * 1664525U + 1013904223U;
        stems[0][frame] = 0.3F * (static_cast<float>(state >> 8) / 8388608.0F - 1.0F);
        stems[4][frame] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 150.0 * (std::pow(8.0, time) - 1.0) / std::log(8.0)));
        stems[5][frame] = static_cast<float>(0.15 * std::sin(2.0 * kPi * 440.0 * time));
    }
    std::vector<float> mix(kFrames, 0.0F);
    for (const auto& stem : stems)
        for (std::size_t frame = 0; frame < kFrames; ++frame)
            mix[frame] += stem[frame];
    writeSamples(directory.path() / "mix.wav", mix);
    app::PrismCache cache(directory.path() / "cache");
    const auto imported = app::importPrismWavFile(cache, directory.path() / "mix.wav", "mix.wav");
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    std::vector<std::filesystem::path> paths = std::vector<std::filesystem::path>(6);
    for (std::size_t index = 0; index < stems.size(); ++index) {
        paths[index] = cache.root() / "sources" / imported.source->sourceId / "clips" / "0-44100"
            / (std::string(app::prismStemNames[index]) + ".wav");
        writeSamples(paths[index], stems[index]);
    }

    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "note-model.json";
    std::vector<app::PrismNote> mixNotes;
    const auto analyze = [&manifest, &mixNotes](app::PrismCache& target, std::string_view sourceId,
                                                const app::PrismNoteAnalysisInput& input,
                                                const std::function<bool()>& cancelled) {
        auto result = app::analyzePrismStem(target, manifest, sourceId, input, cancelled);
        mixNotes = result.notes;
        return result;
    };
    const auto choice = app::choosePrismStemForClip(cache, imported.source->sourceId, { 0, kFrames }, paths, analyze);
    INFO(choice.error);
    for (const auto& note : mixNotes)
        MESSAGE("mix note " << note.midiNote << " " << note.startSeconds << " to " << note.endSeconds);
    MESSAGE("energy drums " << choice.energy[0] << ", guitar " << choice.energy[4] << ", piano " << choice.energy[5]);
    REQUIRE(noteNear(mixNotes, 69) != nullptr);
    CHECK(choice.status == app::PrismStemChoiceStatus::Measured);
    CHECK(choice.stem == 5);
}

// Opt-in: SOLSTICE_PRISM_OFFLINE_CACHE names a persistent PRISM cache. The first run downloads HTDemucs and Basic
// Pitch to it. Later runs must work with the network off: spec acceptance 10. The test runs the app flow from a local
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
    // A C4 with harmonics from 0.5 s to 1.5 s in a 3 s source, so the clip has a tail after the note.
    const auto song = directory.path() / "song.wav";
    writeTone(song, { 261.6256, 523.2511, 784.8767 }, 3.0);
    juce::MemoryBlock songBytes;
    REQUIRE(juce::File(song.wstring().c_str()).loadFileAsData(songBytes));
    const auto tools = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    app::PrismSeparator separator = [manifest = tools / "separation-model.json"](
                                        app::PrismCache& cache, std::string_view sourceId,
                                        app::PrismSeparationClip clip, const std::function<bool()>& cancelled,
                                        const app::PrismProgress&) {
        return app::separatePrismClip(cache, manifest, sourceId, clip, cancelled);
    };
    app::PrismNoteAnalyzer analyzer = [manifest = tools / "note-model.json"](
                                          app::PrismCache& cache, std::string_view sourceId,
                                          const app::PrismNoteAnalysisInput& input,
                                          const std::function<bool()>& cancelled) {
        return app::analyzePrismStem(cache, manifest, sourceId, input, cancelled);
    };
    app::PrismStemChooser chooser = [analyzer](app::PrismCache& cache, std::string_view sourceId,
                                               app::PrismSeparationClip clip,
                                               const std::vector<std::filesystem::path>& stems,
                                               const std::function<bool()>& cancelled) {
        return app::choosePrismStemForClip(cache, sourceId, clip, stems, analyzer, cancelled);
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
    app::PrismController prism(shell, cacheRoot, {}, {}, separator, analyzer, presetSource,
                               app::renderPrismNotes, {}, output, chooser);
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
    prism.act({ ui::PrismActionKind::MarkClip, "0-66150" });
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    settle([&model] { return model.state != ui::PrismImportState::Importing; });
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
    CHECK(std::abs(model.notes.front().midiNote - 60) <= 1);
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