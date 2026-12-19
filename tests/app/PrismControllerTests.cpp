#include "PrismController.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace ui = solstice::ui;

class TestDirectory final
{
public:
    TestDirectory() : path_(std::filesystem::current_path() / "prism-controller-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void writeWav(const std::filesystem::path& path)
{
    std::vector<float> samples(4800);
    for (std::size_t index = 0; index < samples.size(); ++index)
        samples[index] = 0.5F * static_cast<float>(std::sin(static_cast<double>(index) * 0.05));
    auto* output = new juce::FileOutputStream(juce::File(juce::String::fromUTF8(path.u8string().c_str())));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000.0).withNumChannels(1).withBitsPerSample(24);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, static_cast<int>(samples.size())));
}

void waitFor(app::PrismController& prism, const std::function<bool()>& done)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done() && std::chrono::steady_clock::now() < deadline)
    {
        prism.drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(done());
}

void prepare(ui::AppShell& shell)
{
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1200, 800);
}
} // namespace

TEST_CASE("PRISM imports a dropped WAV and reopens it from the cache after a restart")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto cacheRoot = directory.path() / "cache";
    juce::String sourceId;

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot);
        CHECK(shell.prismButton().isVisible());
        prism.toggle();
        REQUIRE(shell.sidePanel() == &prism.panel());

        prism.act({ ui::PrismActionKind::DropFile, juce::String(source.wstring().c_str()) });
        const auto& model = prism.panel().model();
        CHECK(model.state == ui::PrismImportState::Importing);
        CHECK(model.activity == "Importing lead.wav");
        CHECK(prism.panel().cancelButton().isVisible());
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });

        INFO(model.error);
        REQUIRE(model.state == ui::PrismImportState::Idle);
        CHECK(model.sourceName == "lead.wav");
        CHECK(model.sourceDetail == "0:00, 48.0 kHz, mono");
        CHECK(model.waveform.size() == 1024);
        CHECK(prism.panel().waveformView().isVisible());
        REQUIRE(model.recent.size() == 1);
        sourceId = model.sourceId;
        CHECK(model.recent.front().id == sourceId);

        prism.toggle();
        CHECK(shell.sidePanel() == nullptr);
    }

    // The original file is gone, so only the cache can supply the source.
    std::filesystem::remove(source);
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot);
    prism.toggle();
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return !model.recent.empty(); });
    CHECK(model.recent.front().id == sourceId);
    CHECK(model.sourceId.isEmpty());

    prism.act({ ui::PrismActionKind::SelectSource, sourceId });
    CHECK(model.activity == "Opening lead.wav");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(model.sourceId == sourceId);
    CHECK(model.waveform.size() == 1024);
}

TEST_CASE("PRISM shows the importer error for a file that is not a WAV")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto text = directory.path() / "notes.txt";
    std::ofstream(text) << "not audio";

    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache");
    prism.toggle();
    prism.act({ ui::PrismActionKind::DropFile, juce::String(text.wstring().c_str()) });
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "The local source must be a WAV file.");
    CHECK(prism.panel().errorBanner().isVisible());
    CHECK(model.recent.empty());
}

TEST_CASE("PRISM refuses import and reopen without a cache root and writes no relative cache files")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto previous = std::filesystem::current_path();
    std::filesystem::current_path(directory.path());

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, {});
        prism.toggle();
        const auto& model = prism.panel().model();
        CHECK(model.recent.empty());

        prism.act({ ui::PrismActionKind::DropFile, juce::String(source.wstring().c_str()) });
        CHECK(model.state == ui::PrismImportState::Failed);
        CHECK(model.error == "PRISM cannot find the LocalAppData folder, so it cannot store sources.");
        CHECK(prism.panel().errorBanner().isVisible());

        prism.act({ ui::PrismActionKind::SelectSource, "missing" });
        prism.drain();
        CHECK(model.state == ui::PrismImportState::Failed);
    }

    std::filesystem::current_path(previous);
    CHECK_FALSE(std::filesystem::exists(directory.path() / "sources"));
}