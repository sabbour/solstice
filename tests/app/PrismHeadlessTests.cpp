#include "PrismHeadless.h"
#include "Preset.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>

#include <windows.h>

namespace
{
namespace app = solstice::app;

class HeadlessDirectory final
{
public:
    HeadlessDirectory()
    {
        for (int attempt = 0; attempt < 10; ++attempt) {
            const auto candidate = std::filesystem::current_path()
                / ("prism-headless-tests-" + juce::Uuid().toString().toStdString());
            std::error_code error;
            if (std::filesystem::create_directory(candidate, error)) {
                path = candidate;
                return;
            }
            if (error && std::filesystem::exists(candidate, error))
                continue;
            REQUIRE_FALSE(error);
        }
        FAIL("The headless test directory was not created.");
    }
    ~HeadlessDirectory()
    {
        std::error_code error;
        if (!path.empty())
            std::filesystem::remove_all(solstice::win::extendedPath(path, true), error);
    }
    std::filesystem::path path;
};

void wav(const std::filesystem::path& path)
{
    auto* output = new juce::FileOutputStream(juce::File(path.wstring().c_str()));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000).withNumChannels(1).withBitsPerSample(16);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer);
    const float values[8] { 0.1F, 0.2F, 0.3F, 0.4F, 0.3F, 0.2F, 0.1F, 0 };
    const float* channels[] { values };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, 8));
}

juce::var json(const app::PrismHeadlessResult& result)
{
    return juce::JSON::parse(juce::String(result.json));
}

std::string bytes(const std::filesystem::path& path)
{
    std::ifstream stream(solstice::win::extendedPath(path), std::ios::binary);
    REQUIRE(stream);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

bool hasStagedOutput(const std::filesystem::path& folder)
{
    for (const auto& entry : std::filesystem::directory_iterator(folder))
        if (entry.path().filename().wstring().rfind(L".solstice-", 0) == 0)
            return true;
    return false;
}

app::PrismHeadlessServices separator()
{
    app::PrismHeadlessServices services;
    services.separate = [](app::PrismCache& cache, std::string_view source, app::PrismSeparationClip clip,
                           const std::function<bool()>& cancel, const app::PrismProgress&) {
        const std::string model(64, 'A');
        const std::vector<std::string> names { "other" };
        const auto prepare = [](const std::function<bool()>&) {
            return app::PrismSeparationResult { app::PrismSeparationStatus::Ready, {}, "model", {} };
        };
        const auto infer = [](const std::filesystem::path&, const app::PrismSeparationInput& input,
                              std::vector<juce::AudioBuffer<float>>& stems, const std::function<bool()>&) {
            for (auto& stem : stems)
                stem.setSize(2, input.audio.getNumSamples(), false, true);
            return app::PrismSeparationResult { app::PrismSeparationStatus::Ready, {}, {}, {} };
        };
        return app::separatePrismClipWith(cache, model, names, source, clip, prepare, infer, cancel);
    };
    return services;
}

app::PrismHeadlessServices matcher()
{
    auto services = separator();
    services.analyze = [](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput&,
                          const std::function<bool()>&) {
        return app::PrismNoteAnalysisResult { app::PrismNoteAnalysisStatus::Ready, {}, {}, {}, {}, {}, {}, 0, true,
            { { 0.0, 0.1, 60, 261.6, 1.0F } } };
    };
    services.model = [](const std::function<bool()>&) { return app::PrismJointModel {}; };
    services.factory = [](const auto&) { return std::vector<std::filesystem::path> { "factory" }; };
    return services;
}

app::PrismPairMatchResult snapshot(const std::shared_ptr<const solstice::preset::PresetDocument>& document,
                                    double loss, bool valid = true)
{
    app::PrismPairMatchResult value;
    value.candidateDocument = document;
    value.before = { true, 2.0, 10.0 };
    value.after = { valid, loss, 100.0 - loss };
    return value;
}

std::shared_ptr<const solstice::preset::PresetDocument> cutoff(
    const std::shared_ptr<const solstice::preset::PresetDocument>& document, const std::string& value)
{
    const auto plan = solstice::preset::planParamValue(*document, "Filter 1 Cutoff", value);
    REQUIRE(plan.valid());
    const auto edited = solstice::preset::apply(*document, plan.plan);
    REQUIRE(edited.valid());
    return edited.document;
}

std::string cutoff(const std::filesystem::path& path)
{
    const auto parsed = solstice::preset::parse(bytes(path));
    REQUIRE(parsed.valid());
    for (const auto& parameter : parsed.document->parameters())
        if (parameter.id == "Filter 1 Cutoff")
            return parameter.value.value;
    FAIL("The saved preset has no cutoff.");
    return {};
}
} // namespace

TEST_CASE("Headless PRISM test directories exclusively own their paths")
{
    HeadlessDirectory first;
    const auto sentinel = first.path / "sentinel";
    std::ofstream(sentinel) << "keep";
    HeadlessDirectory second;
    CHECK(first.path != second.path);
    CHECK(first.path.filename() != "prism-headless-tests");
    CHECK(bytes(sentinel) == "keep");
}

TEST_CASE("Headless PRISM publishes and reopens real deep cache entries without the original WAV")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    auto cleanup = directory.path / std::wstring(65, L'a');
    const auto root = cleanup / std::wstring(65, L'b') / std::wstring(65, L'c') / "Solstice" / "prism";
    app::PrismCache cache(root);
    app::PrismLaunchArguments command;
    command.input = input;
    command.end = 8;
    auto first = app::runPrismHeadless(command, cache, separator());
    INFO(first.json);
    REQUIRE(first.code == 0);
    auto result = json(first);
    CHECK_FALSE(static_cast<bool>(result["cached"]));
    const auto source = result["sourceId"].toString().toStdString();
    const std::filesystem::path stemPath(result["stems"][0]["path"].toString().toWideCharPointer());
    CHECK(stemPath.native().size() > 260);
    CHECK(std::filesystem::is_regular_file(stemPath));
    const auto reference = app::readPrismReference(stemPath);
    INFO(stemPath.filename().u8string());
    CHECK_MESSAGE(reference.ok(), reference.error);
    std::filesystem::remove(input);
    command.input.clear();
    command.sourceId = source;
    const auto second = app::runPrismHeadless(command, cache, separator());
    REQUIRE(second.code == 0);
    CHECK(static_cast<bool>(json(second)["cached"]));
    CHECK(json(second)["sourceId"].toString().toStdString() == source);
    command.end = 9;
    const auto outside = app::runPrismHeadless(command, cache, separator());
    CHECK(outside.code == 1);
    CHECK(json(outside)["stage"].toString() == "clip");
}

TEST_CASE("Headless PRISM refuses output and candidate paths that replace cache content")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    const auto root = directory.path / "cache";
    app::PrismCache cache(root);
    app::PrismLaunchArguments command;
    command.input = input;
    command.end = 8;
    const auto initial = app::runPrismHeadless(command, cache, separator());
    REQUIRE(initial.code == 0);
    command.sourceId = json(initial)["sourceId"].toString().toStdString();
    command.input.clear();
    const auto source = cache.path(std::filesystem::path("sources") / command.sourceId / "audio" / "source.wav");
    const auto stem = std::filesystem::path(json(initial)["stems"][0]["path"].toString().toWideCharPointer());
    const auto record = cache.path(std::filesystem::path("sources") / command.sourceId / "source.json");
    const auto sourceBytes = bytes(source);
    const auto stemBytes = bytes(stem);
    const auto recordBytes = bytes(record);
    for (const auto& target : { source, stem, record, root, root / "sources" / "missing.json",
                                root / ".." / "cache" / "sources" / command.sourceId / "source.json" }) {
        command.output = target;
        command.candidate.clear();
        CHECK(app::prismHeadlessOutputConflicts(command, root));
        const auto invalid = app::runPrismHeadless(command, cache, separator());
        CHECK(invalid.code == 2);
        CHECK(json(invalid)["stage"].toString() == "arguments");
        command.output.clear();
        command.candidate = target;
        CHECK(app::prismHeadlessOutputConflicts(command, root));
        CHECK(app::runPrismHeadless(command, cache, separator()).code == 2);
        command.candidate.clear();
    }
    const auto alias = directory.path / "source-alias.wav";
    std::error_code error;
    std::filesystem::create_hard_link(solstice::win::extendedPath(source), alias, error);
    REQUIRE_FALSE(error);
    command.output = alias;
    CHECK_FALSE(app::prismHeadlessOutputConflicts(command, root));
    CHECK(app::publishPrismHeadless({ 0, "{}\n" }, alias, root) == 1);
    CHECK(bytes(alias) == sourceBytes);
    command.output = source;
    CHECK(app::publishPrismHeadless({ 1, "{}\n" }, source, root) == 2);
    command.error = "Invalid argument.";
    const auto argumentError = app::runPrismHeadless(command, cache, separator());
    CHECK(argumentError.code == 2);
    CHECK(app::publishPrismHeadless(argumentError, source, root) == 2);
    CHECK(bytes(source) == sourceBytes);
    CHECK(bytes(stem) == stemBytes);
    CHECK(bytes(record) == recordBytes);
}

TEST_CASE("Headless PRISM output creates a new file and preserves existing and competing creators")
{
    HeadlessDirectory directory;
    const auto output = directory.path / "output.json";
    REQUIRE(app::publishPrismHeadlessOutput(output, "first").ok);
    CHECK(bytes(output) == "first");
    const auto existing = app::publishPrismHeadlessOutput(output, "second");
    CHECK_FALSE(existing.ok);
    CHECK((existing.error == ERROR_FILE_EXISTS || existing.error == ERROR_ALREADY_EXISTS));
    CHECK(bytes(output) == "first");
    CHECK_FALSE(hasStagedOutput(directory.path));

    const auto race = directory.path / "race.json";
    bool competed = false;
    const auto raced = app::publishPrismHeadlessOutput(race, "ours", [&] {
        CHECK(hasStagedOutput(directory.path));
        std::ofstream(race, std::ios::binary) << "theirs";
        competed = true;
    });
    CHECK(competed);
    CHECK_FALSE(raced.ok);
    CHECK((raced.error == ERROR_FILE_EXISTS || raced.error == ERROR_ALREADY_EXISTS));
    CHECK(bytes(race) == "theirs");
    CHECK_FALSE(hasStagedOutput(directory.path));
}

TEST_CASE("Headless PRISM reports a model boundary and cancellation with deterministic output")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.input = input;
    command.end = 8;
    app::PrismHeadlessServices services;
    services.separate = [](app::PrismCache& cache, std::string_view source, app::PrismSeparationClip clip,
                           const std::function<bool()>& cancelled, const app::PrismProgress&) {
        return app::separatePrismClip(cache, std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools/prism/separation-model.json",
                                      source, clip, cancelled, app::PrismModelDownload::Refused);
    };
    const auto missing = app::runPrismHeadless(command, cache, services);
    CHECK(missing.code == 1);
    CHECK(json(missing)["stage"].toString() == "separation");
    CHECK(json(missing)["status"].toString() == "model_unavailable");
    CHECK_FALSE(json(missing)["error"].toString().isEmpty());
    const auto cancelled = app::runPrismHeadless(command, cache, services, [] { return true; });
    CHECK(cancelled.code == 3);
    CHECK(json(cancelled)["status"].toString() == "cancelled");
    command.error = "Invalid test argument.";
    CHECK(app::runPrismHeadless(command, cache, services).code == 2);
}

TEST_CASE("Headless PRISM reports a match boundary and never invents a matcher")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    auto services = separator();
    services.analyze = [](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput&,
                          const std::function<bool()>&) {
        return app::PrismNoteAnalysisResult { app::PrismNoteAnalysisStatus::Ready, {}, {}, {}, {}, {}, {}, 0, true,
            { { 0.0, 0.1, 60, 261.6, 1.0F } } };
    };
    services.model = [](const std::function<bool()>&) { return app::PrismJointModel { {}, {}, "model missing" }; };
    services.match.field = [](const auto&, const auto&, const auto&, const auto&, const auto&,
                               const app::PrismMatchProgress& progress) {
        CHECK(static_cast<bool>(progress));
        return std::optional<app::PrismFieldMatchResult> {};
    };
    services.factory = [](const auto&) { return std::vector<std::filesystem::path> { "factory" }; };
    const auto missing = app::runPrismHeadless(command, cache, services);
    CHECK(missing.code == 1);
    CHECK(json(missing)["stage"].toString() == "match");
    CHECK(json(missing)["error"].toString() == "model missing");
    services.model = [](const std::function<bool()>&) { return app::PrismJointModel {}; };
    const auto noProposal = app::runPrismHeadless(command, cache, services);
    CHECK(noProposal.code == 1);
    CHECK(json(noProposal)["status"].toString() == "model_unavailable");
    CHECK(json(noProposal)["error"].toString().contains("candidate"));
}

TEST_CASE("Headless PRISM keeps a current matcher snapshot when cancellation follows it")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.candidate = directory.path / "candidate.equatorpreset";
    auto services = separator();
    services.analyze = [](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput&,
                          const std::function<bool()>&) {
        return app::PrismNoteAnalysisResult { app::PrismNoteAnalysisStatus::Ready, {}, {}, {}, {}, {}, {}, 0, true,
            { { 0.0, 0.1, 60, 261.6, 1.0F } } };
    };
    services.model = [](const std::function<bool()>&) { return app::PrismJointModel {}; };
    services.factory = [](const auto&) { return std::vector<std::filesystem::path> { "factory" }; };
    bool cancelled = false;
    services.match.field = [&](const app::PrismFieldMatchRequest& request, const auto&, const auto&,
                               const auto&, const auto&, const app::PrismMatchProgress& progress) {
        REQUIRE(static_cast<bool>(progress));
        app::PrismPairMatchResult snapshot;
        snapshot.candidateDocument = request.document;
        snapshot.before = { true, 1.0, 10.0 };
        snapshot.after = { true, 0.5, 50.0 };
        snapshot.refinementIncomplete = true;
        progress(snapshot);
        cancelled = true;
        return std::optional<app::PrismFieldMatchResult> {};
    };
    const auto result = app::runPrismHeadless(command, cache, services, [&] { return cancelled; });
    CHECK(result.code == 3);
    CHECK(json(result)["status"].toString() == "cancelled");
    CHECK(static_cast<bool>(json(result)["refinementIncomplete"]));
    CHECK(json(result)["score"] == 50.0);
    CHECK(std::filesystem::is_regular_file(command.candidate));
}

TEST_CASE("Headless From scratch never scans Factory and saves a valid initial candidate")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.mode = "scratch";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.candidate = directory.path / "candidate.equatorpreset";
    auto services = separator();
    services.analyze = [](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput&,
                          const std::function<bool()>&) {
        return app::PrismNoteAnalysisResult { app::PrismNoteAnalysisStatus::Ready, {}, {}, {}, {}, {}, {}, 0, true,
            { { 0.0, 0.1, 60, 261.6, 1.0F } } };
    };
    services.scratchModel = [](const std::function<bool()>&) { return app::PrismJointModel {}; };
    services.factory = [](const auto&) { FAIL("Scratch must not scan Factory."); return std::vector<std::filesystem::path> {}; };
    services.match.field = [](const auto&, const auto&, const auto&, const auto&, const auto&, const auto&) {
        FAIL("Scratch must not call Factory.");
        return std::optional<app::PrismFieldMatchResult> {};
    };
    services.scratch = [](const auto& request, const auto&, const auto&, const auto&, const auto&, const auto&) {
        CHECK_FALSE(request.document);
        auto parsed = solstice::preset::parse(solstice::preset::emitInitMpe("00000000000000000000000000000001"));
        REQUIRE(parsed.valid());
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::NoImprovement;
        result.candidateDocument = parsed.document;
        result.before = result.after = {true, 1.0, 50.0};
        return std::optional<app::PrismFieldMatchResult>(result);
    };
    const auto result = app::runPrismHeadless(command, cache, services);
    REQUIRE(result.code == 0);
    CHECK(json(result)["mode"].toString() == "scratch");
    CHECK(std::filesystem::is_regular_file(command.candidate));
}

TEST_CASE("Headless PRISM match deadline saves the best scored snapshot and keeps the output safe")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.matchDeadlineSeconds = 2;
    command.candidate = directory.path / "candidate.equatorpreset";
    command.output = directory.path / "result.json";
    auto services = matcher();
    auto now = std::chrono::steady_clock::time_point {};
    const auto clock = [&] { return now; };
    services.separate = [original = services.separate, &now](auto& cache, auto source, auto clip, const auto& stop,
                                                              const auto& progress) {
        now += std::chrono::seconds(10);
        if (stop)
            CHECK_FALSE(stop());
        return original(cache, source, clip, stop, progress);
    };
    services.match.field = [&](const auto& request, const auto&, const auto&, const auto&,
                               const std::function<bool()>& stop, const auto& progress) {
        CHECK_FALSE(stop());
        progress(snapshot(cutoff(request.document, "0.3"), 0.8));
        auto tied = snapshot(cutoff(request.document, "0.5"), 0.401);
        tied.after.score = 99.6;
        progress(tied);
        progress(snapshot(cutoff(request.document, "0.6"), 0.4));
        progress(snapshot(cutoff(request.document, "0.8"), 0.6));
        progress(snapshot(nullptr, 0.1));
        progress(snapshot(request.document, 0.2, false));
        now += std::chrono::seconds(1);
        CHECK_FALSE(stop());
        now += std::chrono::seconds(1);
        CHECK(stop());
        return std::optional<app::PrismFieldMatchResult> {};
    };
    const auto result = app::runPrismHeadless(command, cache, services, {}, clock);
    REQUIRE(result.code == 3);
    const auto report = json(result);
    CHECK_FALSE(static_cast<bool>(report["ok"]));
    CHECK(report["stage"].toString() == "match");
    CHECK(report["status"].toString() == "deadline_exceeded");
    CHECK(report["error"].toString() == "The PRISM match deadline was reached.");
    CHECK(static_cast<bool>(report["refinementIncomplete"]));
    CHECK(report["scoreVersion"] == 3);
    CHECK(report["beforeLoss"] == 2.0);
    CHECK(report["loss"] == 0.4);
    CHECK(report["score"] == 99.6);
    CHECK(report["candidate"].toString() == juce::String(command.candidate.wstring().c_str()));
    const auto saved = bytes(command.candidate);
    CHECK(solstice::preset::parse(saved).valid());
    CHECK(cutoff(command.candidate) == "0.6");
    REQUIRE(app::publishPrismHeadlessOutput(command.output, result.json).ok);
    CHECK(bytes(command.output) == result.json);
    CHECK_FALSE(app::publishPrismHeadlessOutput(command.output, "replacement").ok);
    CHECK(bytes(command.output) == result.json);
    CHECK(bytes(command.candidate) == saved);
}

TEST_CASE("Headless PRISM deadline saves nothing without a valid scored snapshot")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.matchDeadlineSeconds = 1;
    command.candidate = directory.path / "candidate.equatorpreset";
    auto services = matcher();
    auto now = std::chrono::steady_clock::time_point {};
    services.match.field = [&](const auto& request, const auto&, const auto&, const auto&,
                               const std::function<bool()>& stop, const auto& progress) {
        progress(snapshot(nullptr, 0.1));
        progress(snapshot(request.document, 0.2, false));
        now += std::chrono::seconds(1);
        CHECK(stop());
        return std::optional<app::PrismFieldMatchResult> {};
    };
    const auto result = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    REQUIRE(result.code == 3);
    const auto report = json(result);
    CHECK(report["status"].toString() == "deadline_exceeded");
    CHECK(static_cast<bool>(report["refinementIncomplete"]));
    CHECK_FALSE(report.hasProperty("candidate"));
    CHECK_FALSE(report.hasProperty("score"));
    CHECK_FALSE(std::filesystem::exists(command.candidate));
    command.candidate.clear();
    CHECK(app::runPrismHeadless(command, cache, services, {}, [&] { return now; }).code == 3);
    services.model = [&](const std::function<bool()>& stop) {
        now += std::chrono::seconds(1);
        CHECK(stop());
        return app::PrismJointModel { {}, {}, "The model load stopped." };
    };
    const auto loading = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    CHECK(loading.code == 3);
    CHECK(json(loading)["status"].toString() == "deadline_exceeded");
}

TEST_CASE("Headless PRISM reports final render totals for equal-score cancelled candidates")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.matchDeadlineSeconds = 1;
    auto services = matcher();
    auto now = std::chrono::steady_clock::time_point {};
    services.match.field = [&](const auto& request, const auto&, const auto&, const auto&,
                               const std::function<bool()>& stop, const auto& progress) {
        auto initial = snapshot(request.document, 0.5);
        initial.renders = 3;
        progress(initial);
        now += std::chrono::seconds(1);
        CHECK(stop());
        app::PrismFieldMatchResult final;
        final.status = app::PrismFieldMatchStatus::Cancelled;
        final.candidateDocument = request.document;
        final.before = initial.before;
        final.after = initial.after;
        final.renders = 9;
        return std::optional<app::PrismFieldMatchResult>(final);
    };
    const auto result = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    REQUIRE(result.code == 3);
    const auto report = json(result);
    CHECK(report["status"].toString() == "deadline_exceeded");
    CHECK(report["score"] == 99.5);
    CHECK(report["renders"] == 9);
}

TEST_CASE("Headless PRISM keeps a completed match when time crosses after its last stop check")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.matchDeadlineSeconds = 1;
    command.candidate = directory.path / "candidate.equatorpreset";
    auto services = matcher();
    auto now = std::chrono::steady_clock::time_point {};
    services.match.field = [&](const auto& request, const auto&, const auto&, const auto&,
                               const std::function<bool()>& stop, const auto& progress) {
        CHECK_FALSE(stop());
        auto initial = snapshot(request.document, 0.5);
        initial.renders = 3;
        progress(initial);
        now += std::chrono::seconds(1);
        app::PrismFieldMatchResult final;
        final.status = app::PrismFieldMatchStatus::Improved;
        final.candidateDocument = request.document;
        final.before = initial.before;
        final.after = initial.after;
        final.renders = 9;
        return std::optional<app::PrismFieldMatchResult>(final);
    };
    const auto result = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    REQUIRE(result.code == 0);
    const auto report = json(result);
    CHECK(static_cast<bool>(report["ok"]));
    CHECK(report["status"].toString() == "improved");
    CHECK_FALSE(static_cast<bool>(report["refinementIncomplete"]));
    CHECK(report["renders"] == 9);
    CHECK(std::filesystem::is_regular_file(command.candidate));
}

TEST_CASE("Headless PRISM preserves later render errors and keeps a scored snapshot when possible")
{
    HeadlessDirectory directory;
    const auto input = directory.path / "input.wav";
    wav(input);
    app::PrismCache cache(directory.path / "cache");
    app::PrismLaunchArguments command;
    command.action = "match";
    command.input = input;
    command.end = 8;
    command.stem = "other";
    command.matchDeadlineSeconds = 1;
    command.candidate = directory.path / "candidate.equatorpreset";
    auto services = matcher();
    auto now = std::chrono::steady_clock::time_point {};
    bool observe = false;
    services.match.field = [&](const auto& request, const auto&, const auto&, const auto&,
                               const std::function<bool()>& stop, const auto& progress) {
        progress(snapshot(request.document, 0.5));
        now += std::chrono::seconds(1);
        if (observe)
            CHECK(stop());
        app::PrismFieldMatchResult failed;
        failed.status = app::PrismFieldMatchStatus::RenderFailed;
        failed.error = "The later render failed.";
        return std::optional<app::PrismFieldMatchResult>(failed);
    };
    const auto result = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    REQUIRE(result.code == 1);
    const auto report = json(result);
    CHECK_FALSE(static_cast<bool>(report["ok"]));
    CHECK(report["stage"].toString() == "match");
    CHECK(report["status"].toString() == "render_failed");
    CHECK(report["error"].toString() == "The later render failed.");
    CHECK(static_cast<bool>(report["refinementIncomplete"]));
    CHECK(report["candidate"].toString() == juce::String(command.candidate.wstring().c_str()));
    CHECK(solstice::preset::parse(bytes(command.candidate)).valid());
    command.candidate = directory.path / "second.equatorpreset";
    observe = true;
    const auto observed = app::runPrismHeadless(command, cache, services, {}, [&] { return now; });
    CHECK(observed.code == 1);
    CHECK(json(observed)["status"].toString() == "render_failed");
    CHECK(json(observed)["error"].toString() == "The later render failed.");
    CHECK(std::filesystem::is_regular_file(command.candidate));
    command.candidate = directory.path / "third.equatorpreset";
    services.match.field = [](const auto&, const auto&, const auto&, const auto&, const auto&, const auto&) {
        app::PrismFieldMatchResult failed;
        failed.status = app::PrismFieldMatchStatus::InvalidInput;
        failed.error = "The matcher input is invalid.";
        return std::optional<app::PrismFieldMatchResult>(failed);
    };
    const auto invalid = app::runPrismHeadless(command, cache, services);
    CHECK(invalid.code == 1);
    CHECK(json(invalid)["status"].toString() == "invalid_input");
    CHECK(json(invalid)["error"].toString() == "The matcher input is invalid.");
    CHECK_FALSE(std::filesystem::exists(command.candidate));
}
