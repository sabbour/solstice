// Offline render probe for PRISM synthesis research. It reads one JSON request
// per stdin line, builds a preset from the init MPE baseline and the listed
// edits, or opens an installed preset, renders notes, and writes interleaved
// stereo float32 samples to the requested file. It prints "ok" or "err: ..."
// for each line. Installed presets are read only when explicitly requested.
#include "PrismMatch.h"
#include "Preset.h"
#ifndef SOLSTICE_PRISM_RENDER_ONLY
#include "PrismCache.h"
#include "PrismLocalImport.h"
#include "PrismSeparation.h"
#endif

#include <juce_core/juce_core.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <cstdint>

namespace {

using solstice::preset::PresetDocument;

std::string applyPlan(std::shared_ptr<const PresetDocument>& document,
                  const solstice::preset::PlanResult& planned)
{
    if (! planned.valid())
        return planned.diagnostics.empty() ? "plan" : planned.diagnostics.front().message;
    const auto applied = solstice::preset::apply(*document, planned.plan);
    if (! applied.valid())
        return applied.diagnostics.empty() ? "apply" : applied.diagnostics.front().message;
    document = applied.document;
    return {};
}

solstice::preset::EffectType effectType(const juce::String& name)
{
    using solstice::preset::EffectType;
    static const std::pair<const char*, EffectType> names[] {
        {"Empty", EffectType::Empty}, {"Bitcrusher", EffectType::Bitcrusher},
        {"SimpleDist", EffectType::SimpleDist}, {"Eq", EffectType::Eq},
        {"Chorus", EffectType::Chorus}, {"SimpleDelay", EffectType::SimpleDelay},
        {"ModelDelay", EffectType::ModelDelay}, {"GrainDelay", EffectType::GrainDelay},
        {"RoomReverb", EffectType::RoomReverb}, {"BigReverb", EffectType::BigReverb},
        {"Filter", EffectType::Filter}, {"Compressor", EffectType::Compressor},
        {"ModelDist", EffectType::ModelDist}, {"Flanger", EffectType::Flanger},
        {"Phaser", EffectType::Phaser}, {"NoiseGate", EffectType::NoiseGate},
        {"UtilityGain", EffectType::UtilityGain}};
    for (const auto& [text, type] : names)
        if (name == text)
            return type;
    return EffectType::Empty;
}

#ifndef SOLSTICE_PRISM_RENDER_ONLY
// Separates one WAV file with the app's HTDemucs path and prints the stem folder.
std::string separate(const juce::var& request, std::string& stemFolder)
{
    solstice::app::PrismCache cache(request["cache"].toString().toStdString());
    const auto imported = solstice::app::importPrismWavFile(
        cache, request["wav"].toString().toStdString(), "probe");
    if (! imported.source)
        return "import: " + imported.error;
    const auto result = solstice::app::separatePrismClip(
        cache, request["manifest"].toString().toStdString(), imported.source->sourceId,
        {0, imported.source->frameCount}, {}, solstice::app::PrismModelDownload::Refused);
    if (result.status != solstice::app::PrismSeparationStatus::Ready)
        return "separate: " + result.error;
    if (result.stems.empty())
        return "separate: no stems";
    stemFolder = result.stems[0].parent_path().string();
    return {};
}

// Finds the notes of one stem with the app's MuScriptor Small path and prints them as JSON.
std::string notes(const juce::var& request, std::string& json)
{
    solstice::app::PrismCache cache(request["cache"].toString().toStdString());
    solstice::app::PrismNoteAnalysisInput input;
    input.stemPath = request["stem"].toString().toStdString();
    input.stemId = request["stemId"].toString().toStdString();
    input.clipStartFrame = static_cast<std::uint64_t>(static_cast<juce::int64>(request["start"]));
    input.clipEndFrame = static_cast<std::uint64_t>(static_cast<juce::int64>(request["end"]));
    const auto result = solstice::app::analyzePrismStem(
        cache, request["manifest"].toString().toStdString(),
        request["source"].toString().toStdString(), input);
    if (result.status != solstice::app::PrismNoteAnalysisStatus::Ready)
        return "notes: " + result.error;
    juce::Array<juce::var> list;
    for (const auto& note : result.notes)
        list.add(juce::Array<juce::var> {note.midiNote, note.startSeconds, note.endSeconds});
    json = juce::JSON::toString(juce::var(list), true).toStdString();
    return {};
}
#endif

std::string handle(const juce::var& request)
{
    const auto path = request["preset"].toString();
    std::string bytes;
    if (path.isNotEmpty()) {
        std::ifstream input(path.toStdString(), std::ios::binary);
        if (! input)
            return "preset: open failed";
        bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        if (input.bad())
            return "preset: read failed";
    } else {
        bytes = solstice::preset::emitInitMpe("0123456789abcdef0123456789abcdef");
    }
    auto parsed = solstice::preset::parse(std::move(bytes));
    auto document = parsed.document;
    if (! parsed.valid()) {
        if (path.isEmpty() || ! document || ! solstice::preset::playable(*document))
            return path.isNotEmpty() ? "preset: parse failed" : "init MPE does not parse";
        if (solstice::preset::canUpgradeTo2011(*document)) {
            const auto upgraded = solstice::preset::upgradeTo2011(*document);
            if (! upgraded.valid())
                return "preset: upgrade failed";
            document = upgraded.document;
        }
    }
    if (const auto* ops = request["ops"].getArray()) {
        for (const auto& op : *ops) {
            const auto kind = op[0].toString();
            std::string error;
            if (kind == "param") {
                error = applyPlan(document, solstice::preset::planParamValue(
                    *document, op[1].toString().toStdString(), op[2].toString().toStdString()));
            } else if (kind == "source") {
                const auto type = op[2].toString();
                error = applyPlan(document, solstice::preset::planSourceType(
                    *document, static_cast<std::size_t>(static_cast<int>(op[1])),
                    type == "Noise" ? solstice::preset::SourceType::Noise
                                    : solstice::preset::SourceType::Wavetable));
            } else if (kind == "wavetable") {
                error = applyPlan(document, solstice::preset::planWavetableChoice(
                    *document, static_cast<std::size_t>(static_cast<int>(op[1])),
                    op[2].toString().toStdString(), std::nullopt));
            } else if (kind == "sampler") {
                error = applyPlan(document, solstice::preset::planSamplerInstrumentChoice(
                    *document, static_cast<std::size_t>(static_cast<int>(op[1])),
                    op[2].toString().toStdString(), op[3].toString().toStdString()));
            } else if (kind == "effect") {
                error = applyPlan(document, solstice::preset::planEffectType(
                    *document, static_cast<std::size_t>(static_cast<int>(op[1])),
                    effectType(op[2].toString())));
            } else if (kind == "route") {
                const auto source = op[1].toString().toStdString();
                const auto destination = op[2].toString().toStdString();
                const auto weight = op[3].toString().toStdString();
                bool found = false;
                for (std::size_t i = 0; i < document->connections().size(); ++i) {
                    const auto& route = document->connections()[i];
                    if (route.source == source && route.destination == destination) {
                        error = applyPlan(document, solstice::preset::planModMatrixWeight(*document, i, weight));
                        found = true;
                        break;
                    }
                }
                if (! found)
                    error = applyPlan(document, solstice::preset::planModMatrixAdd(
                        *document, source, destination, weight));
            } else {
                error = "unknown op";
            }
            if (! error.empty())
                return (kind + " " + op[1].toString()).toStdString() + ": " + error;
        }
    }
    const auto save = request["save"].toString();
    solstice::app::PrismRenderRequest render;
    render.frames = static_cast<std::size_t>(static_cast<juce::int64>(request["frames"]));
    if (request.hasProperty("velocity"))
        render.velocity = static_cast<juce::uint8>(static_cast<int>(request["velocity"]));
    if (request.hasProperty("seed")) {
        const auto seed = static_cast<juce::int64>(request["seed"]);
        if (seed < 0 || seed > 4294967295LL)
            return "seed must be between 0 and 4294967295";
        render.seed = static_cast<std::uint32_t>(seed);
    }
    if (render.frames == 0 || render.frames > 192000)
        return "frames must be between 1 and 192000";
    if (const auto* notes = request["notes"].getArray())
        for (const auto& note : *notes)
        {
            solstice::app::PrismNote prismNote;
            prismNote.midiNote = static_cast<int>(note[0]);
            prismNote.startSeconds = static_cast<double>(note[1]);
            prismNote.endSeconds = static_cast<double>(note[2]);
            render.notes.push_back(prismNote);
        }
    const auto audio = solstice::app::renderPrismNotesSeeded(*document, render, {});
    if (! audio.ok())
        return "render: " + audio.error;
    if (save.isNotEmpty() && ! juce::File(save).replaceWithData(document->bytes()->data(), document->bytes()->size()))
        return "save failed";
    std::ofstream out(request["out"].toString().toStdString(), std::ios::binary);
    out.write(reinterpret_cast<const char*>(audio.samples.data()),
              static_cast<std::streamsize>(audio.samples.size() * sizeof(float)));
    return out ? std::string {} : "write failed";
}

} // namespace

int main()
{
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty())
            continue;
        std::string error;
        try {
            const auto request = juce::JSON::parse(juce::String(line));
            if (request.hasProperty("capabilities")) {
                std::cout << "ok {\"seed\":true,\"version\":1}" << std::endl;
                continue;
            }
#ifndef SOLSTICE_PRISM_RENDER_ONLY
            if (request["stem"].toString().isNotEmpty()) {
                std::string json;
                error = notes(request, json);
                if (error.empty()) {
                    std::cout << "ok " << json << std::endl;
                    continue;
                }
            } else if (request["wav"].toString().isNotEmpty()) {
                std::string folder;
                error = separate(request, folder);
                if (error.empty()) {
                    std::cout << "ok " << folder << std::endl;
                    continue;
                }
            } else {
                error = handle(request);
            }
#else
            error = handle(request);
#endif
        } catch (const std::exception& exception) {
            error = exception.what();
        }
        std::cout << (error.empty() ? std::string("ok") : "err: " + error) << std::endl;
    }
    return 0;
}
