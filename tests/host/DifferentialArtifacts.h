#pragma once

#include "HostSession.h"
#include "Win.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace differential
{
struct ArtifactRun
{
    juce::File directory;
    juce::File audioDirectory;
};

inline std::string artifactName (std::string text)
{
    for (auto& character : text)
        if (! std::isalnum (static_cast<unsigned char> (character))
            && character != '-' && character != '_')
            character = '_';
    return text;
}

inline ArtifactRun createArtifactRun (const juce::File& root, const std::string& campaign)
{
    if (! root.createDirectory().wasOk())
        throw std::runtime_error ("The differential artifact root could not be created.");
    auto stamp = juce::Time::getCurrentTime().toISO8601 (false).toStdString();
    const auto base = artifactName (campaign) + "-" + artifactName (std::move (stamp));
    auto directory = root.getChildFile (base);
    for (int index = 2; directory.exists(); ++index)
        directory = root.getChildFile (base + "-" + std::to_string (index));
    const auto audio = directory.getChildFile ("audio");
    if (! audio.createDirectory().wasOk())
        throw std::runtime_error ("The differential run directory could not be created.");
    return {directory, audio};
}

inline ArtifactRun openArtifactRun (const std::string& campaign)
{
    const auto root = juce::SystemStats::getEnvironmentVariable (
        "SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT", {});
    const auto directory = root.isNotEmpty()
        ? juce::File (root)
        : juce::File::getSpecialLocation (juce::File::currentExecutableFile)
              .getSiblingFile ("differential-artifacts");
    return createArtifactRun (directory, campaign);
}

inline juce::var emptyAudioEvidence()
{
    auto audio = std::make_unique<juce::DynamicObject>();
    audio->setProperty ("equator2", juce::Array<juce::var> {});
    audio->setProperty ("solstice", juce::Array<juce::var> {});
    audio->setProperty ("equator2Artifacts", juce::Array<juce::var> {});
    audio->setProperty ("solsticeArtifacts", juce::Array<juce::var> {});
    audio->setProperty ("runs", juce::Array<juce::var> {});
    return juce::var (audio.release());
}

inline juce::var exportAlignedRender (
    const ArtifactRun& artifacts, const std::string& caseId, const std::string& engine,
    std::size_t run, const solstice::host::RenderResult& render, int latency,
    std::size_t latencyBaseFrames, std::size_t frames)
{
    const auto start = latencyBaseFrames + static_cast<std::size_t> (std::max (latency, 0));
    if (! render.ok() || render.channels != 2 || start > render.frames
        || frames > render.frames - start
        || render.interleavedSamples.size() != render.frames * 2)
        return {};
    const auto base = artifactName (caseId) + "-" + engine + "-"
        + std::to_string (run + 1);
    auto file = artifacts.audioDirectory.getChildFile (base + ".wav");
    for (int index = 2; file.exists(); ++index)
        file = artifacts.audioDirectory.getChildFile (
            base + "-" + std::to_string (index) + ".wav");
    std::vector<float> left (frames), right (frames);
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        left[frame] = render.interleavedSamples[(start + frame) * 2];
        right[frame] = render.interleavedSamples[(start + frame) * 2 + 1];
    }
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
    auto* output = dynamic_cast<juce::FileOutputStream*> (stream.get());
    if (output == nullptr || ! output->openedOk())
        throw std::runtime_error ("The differential WAV file could not be opened.");
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate (static_cast<double> (render.sampleRate))
        .withNumChannels (2).withBitsPerSample (32);
    std::unique_ptr<juce::AudioFormatWriter> writer (
        juce::WavAudioFormat().createWriterFor (stream, options));
    const float* channels[] {left.data(), right.data()};
    if (! writer
        || ! writer->writeFromFloatArrays (channels, 2, static_cast<int> (frames)))
        throw std::runtime_error ("The differential WAV file could not be written.");
    writer.reset();
    stream.reset();
    const auto fileHash = solstice::win::sha256File (
        file.getFullPathName().toStdString());
    if (! fileHash.status.ok)
        throw std::runtime_error ("The differential WAV file could not be hashed.");
    std::vector<float> interleaved (frames * 2);
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        interleaved[frame * 2] = left[frame];
        interleaved[frame * 2 + 1] = right[frame];
    }
    const auto payloadHash = solstice::win::sha256Bytes (std::string_view (
        reinterpret_cast<const char*> (interleaved.data()),
        interleaved.size() * sizeof (float)));
    if (! payloadHash.status.ok)
        throw std::runtime_error ("The differential WAV payload could not be hashed.");
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty (
        "path", juce::String ("audio/") + file.getFileName());
    evidence->setProperty ("wavSha256", juce::String (fileHash.sha256));
    evidence->setProperty ("trimmedSha256", juce::String (payloadHash.sha256));
    return juce::var (evidence.release());
}

inline juce::var exportRenderPair (
    const ArtifactRun& artifacts, const std::string& caseId,
    const std::vector<solstice::host::RenderResult>& equator2,
    const std::vector<int>& equator2Latency,
    const std::vector<solstice::host::RenderResult>& solstice,
    const std::vector<int>& solsticeLatency,
    std::size_t latencyBaseFrames, std::size_t frames)
{
    auto evidence = std::make_unique<juce::DynamicObject>();
    juce::Array<juce::var> referenceFiles, solsticeFiles;
    juce::Array<juce::var> referenceEvidence, solsticeEvidence;
    for (std::size_t run = 0; run < equator2.size(); ++run)
    {
        const auto file = run < equator2Latency.size()
            ? exportAlignedRender (artifacts, caseId, "equator2", run,
                equator2[run], equator2Latency[run], latencyBaseFrames, frames)
            : juce::var {};
        if (file.isObject())
        {
            referenceFiles.add (file["path"]);
            referenceEvidence.add (file);
        }
    }
    for (std::size_t run = 0; run < solstice.size(); ++run)
    {
        const auto file = run < solsticeLatency.size()
            ? exportAlignedRender (artifacts, caseId, "solstice", run,
                solstice[run], solsticeLatency[run], latencyBaseFrames, frames)
            : juce::var {};
        if (file.isObject())
        {
            solsticeFiles.add (file["path"]);
            solsticeEvidence.add (file);
        }
    }
    juce::Array<juce::var> runs;
    for (int index = 0; index < referenceEvidence.size()
                         && index < solsticeEvidence.size(); ++index)
    {
        const auto& reference = referenceEvidence.getReference (index);
        const auto& native = solsticeEvidence.getReference (index);
        auto run = std::make_unique<juce::DynamicObject>();
        run->setProperty ("run", index + 1);
        run->setProperty ("equator2A", reference["path"]);
        run->setProperty ("solsticeB", native["path"]);
        run->setProperty ("equator2WavSha256", reference["wavSha256"]);
        run->setProperty ("solsticeWavSha256", native["wavSha256"]);
        run->setProperty ("equator2TrimmedSha256", reference["trimmedSha256"]);
        run->setProperty ("solsticeTrimmedSha256", native["trimmedSha256"]);
        runs.add (juce::var (run.release()));
    }
    evidence->setProperty ("equator2", referenceFiles);
    evidence->setProperty ("solstice", solsticeFiles);
    evidence->setProperty ("equator2Artifacts", referenceEvidence);
    evidence->setProperty ("solsticeArtifacts", solsticeEvidence);
    evidence->setProperty ("runs", runs);
    return juce::var (evidence.release());
}

inline std::optional<double> alignedResidualRms (
    const solstice::host::RenderResult& left, const solstice::host::RenderResult& right,
    int leftLatency, int rightLatency, std::size_t latencyBaseFrames,
    std::size_t frames)
{
    const auto leftStart = latencyBaseFrames
        + static_cast<std::size_t> (std::max (leftLatency, 0));
    const auto rightStart = latencyBaseFrames
        + static_cast<std::size_t> (std::max (rightLatency, 0));
    if (leftLatency < 0 || rightLatency < 0
        || left.sampleRate != right.sampleRate || left.channels != 2 || right.channels != 2
        || leftStart > left.frames || rightStart > right.frames
        || frames > left.frames - leftStart || frames > right.frames - rightStart
        || left.interleavedSamples.size() != left.frames * 2
        || right.interleavedSamples.size() != right.frames * 2)
        return std::nullopt;
    double sum = 0.0;
    for (std::size_t sample = 0; sample < frames * 2; ++sample)
    {
        const auto difference =
            static_cast<double> (left.interleavedSamples[leftStart * 2 + sample])
            - right.interleavedSamples[rightStart * 2 + sample];
        sum += difference * difference;
    }
    return frames == 0 ? 0.0 : std::sqrt (sum / static_cast<double> (frames * 2));
}

inline juce::String htmlEscape (juce::String text)
{
    return text.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;")
        .replace ("\"", "&quot;").replace ("'", "&#39;");
}

inline juce::String audioPlayers (const juce::var& row, const char* engine)
{
    if (row["status"].toString() == "blocked")
        return "No WAV rendered.";
    const auto& audio = row["audioFiles"];
    const auto* files = audio[engine].getArray();
    if (files == nullptr || files->isEmpty())
        return "No WAV rendered.";
    juce::String result;
    for (int index = 0; index < files->size(); ++index)
        result += "<audio controls preload=\"metadata\" src=\""
            + htmlEscape ((*files)[index].toString()) + "\"></audio>";
    return result;
}

inline juce::String reportBlocker (const juce::var& row)
{
    if (const auto* failure = row["firstFailure"].getDynamicObject())
        return failure->getProperty ("stage").toString() + ": "
            + failure->getProperty ("message").toString();
    const auto stage = row["firstFailureStage"].toString();
    const auto message = row["firstFailure"].toString();
    if (! stage.isEmpty() || ! message.isEmpty())
        return stage + (stage.isNotEmpty() && message.isNotEmpty() ? ": " : "") + message;
    const auto anchorStage = row["stage"].toString();
    const auto anchorMessage = row["message"].toString();
    if (! anchorStage.isEmpty() || ! anchorMessage.isEmpty())
        return anchorStage
            + (anchorStage.isNotEmpty() && anchorMessage.isNotEmpty() ? ": " : "")
            + anchorMessage;
    return row["error"].toString();
}

inline bool writeHtmlReport (const ArtifactRun& artifacts, const juce::String& title,
                             const juce::Array<juce::var>& rows)
{
    juce::String html =
        "<!doctype html><html><head><meta charset=\"utf-8\"><title>"
        + htmlEscape (title) + "</title><style>"
          "body{font-family:system-ui;margin:2rem}table{border-collapse:collapse;width:100%}"
          "th,td{border:1px solid #bbb;padding:.5rem;text-align:left;vertical-align:top}"
          "audio{display:block;margin:.25rem 0;width:100%}pre{max-width:45rem;white-space:pre-wrap}"
          "</style></head><body><h1>" + htmlEscape (title) + "</h1><table><thead><tr>"
          "<th>Case</th><th>Status</th><th>Equator2</th><th>Solstice</th>"
          "<th>Metrics or blocker</th></tr></thead><tbody>";
    for (const auto& row : rows)
    {
        const auto namedId = row["id"].toString();
        const auto id = namedId.isEmpty() ? row["case"].toString() : namedId;
        const auto blocker = reportBlocker (row);
        const auto metrics = row["metrics"];
        html += "<tr class=\"case-row\"><td>" + htmlEscape (id) + "</td><td>"
            + htmlEscape (row["status"].toString()) + "</td><td>"
            + audioPlayers (row, "equator2") + "</td><td>"
            + audioPlayers (row, "solstice") + "</td><td>";
        if (blocker.isNotEmpty())
            html += "<pre>" + htmlEscape (blocker) + "</pre>";
        if (! metrics.isVoid())
            html += "<pre>" + htmlEscape (juce::JSON::toString (metrics, true)) + "</pre>";
        html += "</td></tr>";
    }
    html += "</tbody></table></body></html>\n";
    return artifacts.directory.getChildFile ("report.html").replaceWithText (html);
}
} // namespace differential
