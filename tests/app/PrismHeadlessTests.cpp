#include "PrismHeadless.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <filesystem>
#include <memory>
#include <string>

namespace
{
namespace app = solstice::app;

class HeadlessDirectory final
{
public:
    HeadlessDirectory() : path(std::filesystem::current_path() / "prism-headless-tests")
    {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~HeadlessDirectory()
    {
        std::error_code error;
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
} // namespace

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
    const auto stem = result["stems"][0]["path"].toString().toWideCharPointer();
    const std::filesystem::path stemPath(stem);
    CHECK(stemPath.native().size() > 260);
    CHECK(std::filesystem::is_regular_file(stemPath));
    CHECK(app::readPrismReference(stemPath).ok());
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
    services.match.field = [](const auto&, const auto&, const auto&, const auto&, const auto&) {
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
