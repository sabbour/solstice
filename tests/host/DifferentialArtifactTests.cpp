#include "DifferentialArtifacts.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
solstice::host::RenderResult render()
{
    solstice::host::RenderResult result;
    result.sampleRate = 48000;
    result.channels = 2;
    result.frames = 4;
    result.interleavedSamples = {0.1F, -0.1F, 0.2F, -0.2F, 0.3F, -0.3F, 0.4F, -0.4F};
    return result;
}

std::string text (const juce::File& file)
{
    return file.loadFileAsString().toStdString();
}

std::size_t count (const std::string& text, const std::string& needle)
{
    std::size_t result = 0;
    for (std::size_t start = 0; (start = text.find (needle, start)) != std::string::npos;
         start += needle.size())
        ++result;
    return result;
}
} // namespace

TEST_CASE("differential artifacts keep each render and run")
{
    const auto executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto root = executable.getSiblingFile ("differential-artifact-tests");
    REQUIRE(root.deleteRecursively());
    const auto first = differential::createArtifactRun (root, "matrix");
    const auto second = differential::createArtifactRun (root, "matrix");
    CHECK(first.directory != second.directory);
    const std::vector<solstice::host::RenderResult> renders {render(), render()};
    const auto audio = differential::exportRenderPair (
        first, "case/<value>", renders, {0, 0}, renders, {0, 0}, 0, 4);
    const auto repeated = differential::exportRenderPair (
        first, "case/<value>", renders, {0, 0}, renders, {0, 0}, 0, 4);
    CHECK(audio["equator2"].getArray()->size() == 2);
    CHECK(audio["solstice"].getArray()->size() == 2);
    CHECK(repeated["equator2"].getArray()->size() == 2);
    CHECK(repeated["solstice"].getArray()->size() == 2);
    const auto* runs = audio["runs"].getArray();
    REQUIRE(runs != nullptr);
    REQUIRE(runs->size() == 2);
    for (const auto& run : *runs)
    {
        for (const auto* field : {
                 "equator2WavSha256", "solsticeWavSha256",
                 "equator2TrimmedSha256", "solsticeTrimmedSha256"})
            CHECK(run[field].toString().length() == 64);
    }
    const auto files = first.audioDirectory.findChildFiles (
        juce::File::findFiles, false, "*.wav");
    CHECK(files.size() == 8);
}

TEST_CASE("differential residual compares the aligned analysis range")
{
    auto left = render();
    auto right = render();
    right.frames = 5;
    right.interleavedSamples.insert (right.interleavedSamples.begin(), -1.0F);
    right.interleavedSamples.insert (right.interleavedSamples.begin(), 1.0F);
    const auto aligned = differential::alignedResidualRms (
        left, right, 0, 1, 0, 4);
    REQUIRE(aligned);
    CHECK(*aligned == doctest::Approx (0.0));
    CHECK_FALSE(differential::alignedResidualRms (left, right, -1, 0, 0, 4));
    CHECK_FALSE(differential::alignedResidualRms (left, right, 0, 0, 0, 5));
}

TEST_CASE("differential HTML report names every case, player, metric, and blocker")
{
    const auto executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto root = executable.getSiblingFile ("differential-report-tests");
    REQUIRE(root.deleteRecursively());
    const auto artifacts = differential::createArtifactRun (root, "report");
    const std::vector<solstice::host::RenderResult> renders {render()};
    const auto audio = differential::exportRenderPair (
        artifacts, "rendered", renders, {0}, renders, {0}, 0, 4);
    auto rendered = std::make_unique<juce::DynamicObject>();
    rendered->setProperty ("id", "rendered");
    rendered->setProperty ("status", "metric-pass");
    rendered->setProperty ("audioFiles", audio);
    auto metric = std::make_unique<juce::DynamicObject>();
    metric->setProperty ("outputRmsDb", 0.0);
    rendered->setProperty ("metrics", juce::var (metric.release()));
    auto blocked = std::make_unique<juce::DynamicObject>();
    blocked->setProperty ("id", "blocked");
    blocked->setProperty ("status", "blocked");
    blocked->setProperty ("audioFiles", audio);
    blocked->setProperty ("firstFailureStage", "reference-load");
    blocked->setProperty ("firstFailure", "Exact blocker.");
    REQUIRE(differential::writeHtmlReport (
        artifacts, "Differential report",
        {juce::var (rendered.release()), juce::var (blocked.release())}));
    const auto report = artifacts.directory.getChildFile ("report.html");
    REQUIRE(report.existsAsFile());
    const auto html = text (report);
    CHECK(count (html, "class=\"case-row\"") == 2);
    CHECK(count (html, "<audio controls") == 2);
    CHECK(std::string (html).find ("equator2") != std::string::npos);
    CHECK(std::string (html).find ("solstice") != std::string::npos);
    CHECK(std::string (html).find ("outputRmsDb") != std::string::npos);
    CHECK(std::string (html).find ("reference-load: Exact blocker.") != std::string::npos);
    CHECK(count (html, "No WAV rendered.") == 2);
    REQUIRE(root.deleteRecursively());
}
