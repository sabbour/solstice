#include "PrismHeadless.h"

#include "Preset.h"
#include "PresetSave.h"
#include "PresetLibrary.h"
#include "Win.h"

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace solstice::app
{
namespace
{
using Object = juce::DynamicObject;

juce::String text(const std::string& value)
{
    return juce::String::fromUTF8(value.c_str());
}

juce::String pathText(const std::filesystem::path& path)
{
    return juce::String(path.wstring().c_str());
}

void set(Object& object, const char* key, const juce::var& value)
{
    object.setProperty(key, value);
}

juce::Array<juce::var> array()
{
    return juce::Array<juce::var>();
}

void add(juce::Array<juce::var>& value, const juce::var& item)
{
    value.add(item);
}

std::string encode(Object& object)
{
    return juce::JSON::toString(juce::var(&object)).toStdString() + "\n";
}

std::string statusName(PrismSeparationStatus status)
{
    switch (status) {
        case PrismSeparationStatus::Ready: return "ready";
        case PrismSeparationStatus::InvalidManifest: return "invalid_manifest";
        case PrismSeparationStatus::InvalidInput: return "invalid_input";
        case PrismSeparationStatus::ModelUnavailable: return "model_unavailable";
        case PrismSeparationStatus::ModelHashMismatch: return "model_hash_mismatch";
        case PrismSeparationStatus::RuntimeError: return "runtime_error";
        case PrismSeparationStatus::IoError: return "io_error";
        case PrismSeparationStatus::Cancelled: return "cancelled";
    }
    return "io_error";
}

std::string statusName(PrismNoteAnalysisStatus status)
{
    switch (status) {
        case PrismNoteAnalysisStatus::Ready: return "ready";
        case PrismNoteAnalysisStatus::InvalidManifest: return "invalid_manifest";
        case PrismNoteAnalysisStatus::InvalidInput: return "invalid_input";
        case PrismNoteAnalysisStatus::ModelUnavailable: return "model_unavailable";
        case PrismNoteAnalysisStatus::ModelHashMismatch: return "model_hash_mismatch";
        case PrismNoteAnalysisStatus::RuntimeError: return "runtime_error";
        case PrismNoteAnalysisStatus::IoError: return "io_error";
        case PrismNoteAnalysisStatus::Cancelled: return "cancelled";
    }
    return "io_error";
}

std::string statusName(PrismFieldMatchStatus status)
{
    switch (status) {
        case PrismFieldMatchStatus::Improved: return "improved";
        case PrismFieldMatchStatus::NoImprovement: return "no_improvement";
        case PrismFieldMatchStatus::FieldInactive: return "field_inactive";
        case PrismFieldMatchStatus::InvalidInput: return "invalid_input";
        case PrismFieldMatchStatus::RenderFailed: return "render_failed";
        case PrismFieldMatchStatus::Cancelled: return "cancelled";
        case PrismFieldMatchStatus::Stale: return "stale";
    }
    return "invalid_input";
}

bool cancelledNow(const std::function<bool()>& cancelled)
{
    return cancelled && cancelled();
}

bool scored(const std::shared_ptr<const preset::PresetDocument>& document, const PrismAudioScore& score)
{
    return document && document->valid() && score.valid && std::isfinite(score.loss) && std::isfinite(score.score);
}

bool better(const PrismAudioScore& score, const std::optional<PrismPairMatchResult>& latest)
{
    return !latest || score.loss < latest->after.loss;
}

PrismFieldMatchResult fromSnapshot(const PrismPairMatchResult& snapshot)
{
    PrismFieldMatchResult result;
    result.status = PrismFieldMatchStatus::Cancelled;
    result.fieldId = snapshot.fieldId;
    result.startValue = snapshot.startValue;
    result.value = snapshot.value;
    result.changes = snapshot.changes;
    result.before = snapshot.before;
    result.after = snapshot.after;
    result.renders = snapshot.renders;
    result.candidateDocument = snapshot.candidateDocument;
    result.render = snapshot.render[0];
    result.startingDocument = snapshot.startingDocument;
    result.refinementIncomplete = snapshot.refinementIncomplete;
    return result;
}

PrismHeadlessResult failure(Object& object, const std::string& stage, const std::string& status,
                            const std::string& error, int code = 1)
{
    set(object, "ok", false);
    set(object, "stage", text(stage));
    set(object, "status", text(status));
    set(object, "error", text(error));
    return { code, encode(object) };
}

std::shared_ptr<const preset::PresetDocument> readPreset(const std::filesystem::path& path, std::string& error)
{
    if (path.empty())
        return preset::parse(preset::emitInitMpe("00000000000000000000000000000000")).document;
    std::ifstream stream(solstice::win::extendedPath(path), std::ios::binary);
    if (!stream) {
        error = "The PRISM starting preset cannot be read.";
        return {};
    }
    std::string bytes { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
    if (stream.bad()) {
        error = "The PRISM starting preset cannot be read.";
        return {};
    }
    auto parsed = preset::parse(std::move(bytes));
    if (!parsed.valid()) {
        error = "The PRISM starting preset is invalid.";
        return {};
    }
    return parsed.document;
}

std::filesystem::path resolvedPath(const std::filesystem::path& path, unsigned depth = 0)
{
    if (path.empty() || depth > 40)
        return {};
    std::error_code error;
    auto current = std::filesystem::absolute(path, error);
    if (error)
        return {};
    current = current.lexically_normal();
    std::vector<std::filesystem::path> suffix;
    while (!current.empty()) {
        const auto native = solstice::win::extendedPath(current);
        const auto status = std::filesystem::symlink_status(native, error);
        if (!error && std::filesystem::is_symlink(status)) {
            auto target = std::filesystem::read_symlink(native, error);
            if (!error) {
                if (target.is_relative())
                    target = current.parent_path() / target;
                auto resolved = resolvedPath(target, depth + 1);
                if (!resolved.empty()) {
                    for (auto part = suffix.rbegin(); part != suffix.rend(); ++part)
                        resolved /= *part;
                    return resolved.lexically_normal();
                }
            }
        }
        const auto final = solstice::win::resolveFinalPath(native);
        if (final.status.ok) {
            auto resolved = final.path;
            for (auto part = suffix.rbegin(); part != suffix.rend(); ++part)
                resolved /= *part;
            return resolved.lexically_normal();
        }
        const auto parent = current.parent_path();
        if (parent == current)
            break;
        suffix.push_back(current.filename());
        current = parent;
    }
    std::error_code finalError;
    return std::filesystem::absolute(path, finalError).lexically_normal();
}

bool sameFile(const std::filesystem::path& left, const std::filesystem::path& right)
{
    const auto first = resolvedPath(left);
    const auto second = resolvedPath(right);
    if (first.empty() || second.empty())
        return false;
    if (juce::String(first.wstring().c_str()).compareIgnoreCase(juce::String(second.wstring().c_str())) == 0)
        return true;
    std::error_code error;
    return std::filesystem::equivalent(solstice::win::extendedPath(first),
                                       solstice::win::extendedPath(second), error) && !error;
}

bool inside(const std::filesystem::path& root, const std::filesystem::path& path)
{
    if (root.empty() || path.empty())
        return false;
    auto base = root.begin();
    auto part = path.begin();
    for (; base != root.end() && part != path.end(); ++base, ++part)
        if (juce::String(base->wstring().c_str()).compareIgnoreCase(juce::String(part->wstring().c_str())) != 0)
            return false;
    return base == root.end();
}

bool inCache(const std::filesystem::path& path, const std::filesystem::path& root)
{
    if (path.empty() || root.empty())
        return false;
    return inside(resolvedPath(root), resolvedPath(path));
}

std::filesystem::path cacheRoot(const std::filesystem::path& explicitRoot)
{
    if (!explicitRoot.empty())
        return explicitRoot;
    const auto local = solstice::win::knownFolder(solstice::win::KnownFolder::LocalAppData);
    return local.status.ok ? local.path / "Solstice" / "prism" : std::filesystem::path();
}

juce::var notesJson(const std::vector<PrismNote>& notes)
{
    auto result = array();
    for (const auto& note : notes) {
        Object::Ptr object = new Object();
        object->setProperty("start", note.startSeconds);
        object->setProperty("end", note.endSeconds);
        object->setProperty("midi", note.midiNote);
        object->setProperty("frequencyHz", note.frequencyHz);
        object->setProperty("confidence", note.confidence);
        add(result, juce::var(object.get()));
    }
    return juce::var(result);
}

juce::var changesJson(const std::vector<PrismFieldChange>& changes)
{
    auto result = array();
    for (const auto& change : changes) {
        Object::Ptr object = new Object();
        object->setProperty("field", text(change.fieldId));
        object->setProperty("before", change.startValue);
        object->setProperty("after", change.value);
        object->setProperty("reason", text(change.reason));
        object->setProperty("clear", change.clear);
        add(result, juce::var(object.get()));
    }
    return juce::var(result);
}
} // namespace

std::string prismHeadlessHelp()
{
    return "Solstice.exe --prism separate|match --input <wav> --clip <start>:<end> [options]\n"
           "  --source-id <id>        Reopen a cached source instead of --input.\n"
           "  --separator htdemucs|deformer  Default: htdemucs.\n"
           "  --stem <id>             Override the automatic stem choice.\n"
           "  --mode factory|scratch  Match mode; default: factory. from-scratch also selects scratch.\n"
           "  --scratch-model <folder> Bundled From scratch model folder override for local evaluation.\n"
           "  --preset <file>         Preset that supplies pinned values; not a starting sound.\n"
           "  --pin <field>           Keep one field from the preset; repeat for more fields.\n"
           "  --factory-root <folder> Factory Library root for match.\n"
           "  --cache-root <folder>   PRISM cache root; default: Windows LocalAppData.\n"
           "  --candidate <file>      Write an improved match to a new preset.\n"
           "  --match-deadline-seconds <n>  Positive whole seconds of cooperative matching; default: no deadline.\n"
           "  --output <file>         Write JSON to a new file; existing files stay unchanged.\n"
           "  --offline               Refuse model downloads; reuse a complete cache.\n"
           "Exit: 0 success, 1 workflow error, 2 arguments, 3 cancellation or match deadline.\n";
}

bool prismHeadlessOutputConflicts(const PrismLaunchArguments& command, const std::filesystem::path& root)
{
    const auto base = cacheRoot(root.empty() ? command.cacheRoot : root);
    return inCache(command.output, base) || inCache(command.candidate, base)
        || sameFile(command.output, command.input) || sameFile(command.output, command.preset)
        || sameFile(command.output, command.candidate) || sameFile(command.candidate, command.input)
        || sameFile(command.candidate, command.preset);
}

PrismHeadlessResult runPrismHeadless(
    const PrismLaunchArguments& command, PrismCache& cache, const PrismHeadlessServices& services,
    const std::function<bool()>& cancelled, const std::function<std::chrono::steady_clock::time_point()>& clock)
{
    Object::Ptr owned = new Object();
    auto& object = *owned;
    set(object, "action", text(command.action));
    set(object, "separator", text(command.separator));
    set(object, "mode", text(command.mode));
    set(object, "start", static_cast<juce::int64>(command.start));
    set(object, "end", static_cast<juce::int64>(command.end));
    set(object, "cacheRoot", pathText(cache.root()));
    if (!command.error.empty())
        return failure(object, "arguments", "invalid_arguments", command.error, 2);
    if (prismHeadlessOutputConflicts(command, cache.root()))
        return failure(object, "arguments", "invalid_arguments",
                       "The output and candidate must not replace an input or PRISM cache content.", 2);
    if (command.help)
        return { 0, prismHeadlessHelp() };
    bool deadlineHit = false;
    const auto stopped = [&](bool deadline = false) {
        if (deadline) {
            set(object, "refinementIncomplete", true);
            return failure(object, "match", "deadline_exceeded", "The PRISM match deadline was reached.", 3);
        }
        return failure(object, "cancelled", "cancelled", "The PRISM command was cancelled.", 3);
    };
    if (cancelledNow(cancelled))
        return stopped();
    if (cache.root().empty())
        return failure(object, "cache", "io_error", "The PRISM cache folder is unavailable.");
    const auto source = command.input.empty()
        ? readPrismCachedSource(cache, command.sourceId, cancelled)
        : importPrismWavFile(cache, command.input, command.input.filename().u8string(), cancelled);
    if (cancelledNow(cancelled) || source.status == PrismLocalImportStatus::Cancelled)
        return stopped();
    if (source.status != PrismLocalImportStatus::Ready || !source.source)
        return failure(object, "source", source.status == PrismLocalImportStatus::InvalidInput ? "invalid_input" : "io_error",
                       source.error);
    set(object, "sourceId", text(source.source->sourceId));
    set(object, "sampleRate", source.source->sampleRate);
    set(object, "channels", static_cast<int>(source.source->channels));
    set(object, "frames", static_cast<juce::int64>(source.source->frameCount));
    set(object, "sourcePath", pathText(source.source->audioPath));
    if (command.end > source.source->frameCount
        || (command.end - command.start) > static_cast<std::uint64_t>(source.source->sampleRate * 4.0))
        return failure(object, "clip", "invalid_input", "The clip must fit the source and cover at most four seconds.");
    if (!services.separate)
        return failure(object, "separation", "runtime_error", "The PRISM separator is unavailable.");
    const PrismSeparationClip clip { command.start, command.end };
    const auto stems = services.separate(cache, source.source->sourceId, clip, cancelled, {});
    if (cancelledNow(cancelled) || stems.status == PrismSeparationStatus::Cancelled)
        return stopped();
    if (stems.status != PrismSeparationStatus::Ready)
        return failure(object, "separation", statusName(stems.status), stems.error);
    set(object, "cached", stems.modelPath.empty());
    auto paths = array();
    if (stems.stems.empty())
        return failure(object, "separation", "runtime_error", "The PRISM separator returned no stems.");
    for (const auto& path : stems.stems) {
        if (path.empty())
            return failure(object, "separation", "runtime_error", "The PRISM separator returned an empty stem.");
        Object::Ptr row = new Object();
        row->setProperty("id", text(path.stem().u8string()));
        row->setProperty("path", pathText(path));
        add(paths, juce::var(row.get()));
    }
    set(object, "stems", juce::var(paths));
    if (command.action == "separate") {
        set(object, "ok", true);
        set(object, "stage", "separation");
        set(object, "status", "ready");
        return { 0, encode(object) };
    }
    if (!command.candidate.empty()) {
        std::error_code error;
        if (std::filesystem::exists(command.candidate, error) || error)
            return failure(object, "candidate", "invalid_input", "The candidate destination exists or cannot be read.", 2);
    }
    std::size_t stem = 0;
    if (command.stem.empty()) {
        if (!services.choose)
            return failure(object, "stem", "runtime_error", "The PRISM stem chooser is unavailable.");
        const auto choice = services.choose(cache, source.source->sourceId, clip, stems.stems, cancelled, PrismNoteModel::Large);
        if (choice.status == PrismStemChoiceStatus::Cancelled || cancelledNow(cancelled))
            return stopped();
        if (choice.status != PrismStemChoiceStatus::Measured && choice.status != PrismStemChoiceStatus::Estimate)
            return failure(object, "stem", "runtime_error", choice.error);
        stem = choice.stem;
        set(object, "stemChoice", choice.status == PrismStemChoiceStatus::Measured ? "measured" : "estimate");
    } else {
        const auto found = std::find_if(stems.stems.begin(), stems.stems.end(), [&](const auto& path) {
            return path.stem().u8string() == command.stem;
        });
        if (found == stems.stems.end())
            return failure(object, "stem", "invalid_input", "The selected stem is not in this separation.");
        stem = static_cast<std::size_t>(std::distance(stems.stems.begin(), found));
        set(object, "stemChoice", "explicit");
    }
    if (stem >= stems.stems.size())
        return failure(object, "stem", "runtime_error", "The PRISM stem choice is outside the separation.");
    const auto& stemPath = stems.stems[stem];
    set(object, "selectedStem", text(stemPath.stem().u8string()));
    if (!services.analyze)
        return failure(object, "notes", "runtime_error", "The PRISM note analyzer is unavailable.");
    const auto notes = services.analyze(cache, source.source->sourceId,
        { stemPath, stemPath.stem().u8string(), command.start, command.end }, cancelled);
    if (notes.status == PrismNoteAnalysisStatus::Cancelled || cancelledNow(cancelled))
        return stopped();
    if (notes.status != PrismNoteAnalysisStatus::Ready)
        return failure(object, "notes", statusName(notes.status), notes.error);
    set(object, "notesCached", notes.fromCache);
    set(object, "notes", notesJson(notes.notes));
    if (notes.notes.empty())
        return failure(object, "notes", "invalid_input", "PRISM found no notes. Choose another stem or clip.");
    std::string presetError;
    auto document = command.mode == "scratch" && command.preset.empty() && command.pins.empty()
        ? nullptr : readPreset(command.preset, presetError);
    if (!document && !presetError.empty())
        return failure(object, "preset", "invalid_input", presetError);
    const auto started = command.matchDeadlineSeconds != 0 ? (clock ? clock() : std::chrono::steady_clock::now())
                                                           : std::chrono::steady_clock::time_point {};
    const auto deadline = [&] {
        if (command.matchDeadlineSeconds == 0)
            return false;
        if (!deadlineHit) {
            const auto now = clock ? clock() : std::chrono::steady_clock::now();
            if (now >= started) {
                const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - started);
                deadlineHit = static_cast<std::uint64_t>(elapsed.count()) >= command.matchDeadlineSeconds;
            }
        }
        return deadlineHit;
    };
    const auto stop = [&] { return cancelledNow(cancelled) || deadline(); };
    const auto scratch = command.mode == "scratch";
    if (scratch ? !services.scratchModel || !services.scratch : !services.model || !services.match.field || !services.factory)
        return failure(object, "match", "runtime_error", scratch ? "The PRISM From scratch matcher is unavailable."
                                                                 : "The PRISM factory matcher is unavailable.");
    if (stop())
        return stopped(deadline() && !cancelledNow(cancelled));
    const auto model = (scratch ? services.scratchModel : services.model)(stop);
    if (cancelledNow(cancelled))
        return stopped();
    if (deadline())
        return stopped(true);
    if (!model.error.empty())
        return failure(object, "match", "model_unavailable", model.error);
    const auto factory = scratch ? std::vector<std::filesystem::path> {} : services.factory(command.factoryRoot);
    if (stop())
        return stopped(deadline() && !cancelledNow(cancelled));
    if (!scratch && factory.empty())
        return failure(object, "match", "model_unavailable", "PRISM cannot find a usable factory preset. Restore the Factory Library.");
    PrismFieldMatchRequest request;
    request.document = std::move(document);
    request.notes = notes.notes;
    request.pinned = command.pins;
    request.reference = readPrismReference(stemPath, stop);
    if (cancelledNow(cancelled))
        return stopped();
    if (deadline())
        return stopped(true);
    if (!request.reference.ok())
        return failure(object, "reference", "invalid_input", request.reference.error);
    const auto current = [] { return true; };
    std::optional<PrismPairMatchResult> latest;
    const PrismMatchProgress update = [&](const PrismPairMatchResult& snapshot) {
        if (scored(snapshot.candidateDocument, snapshot.after) && better(snapshot.after, latest))
            latest = snapshot;
    };
    auto match = scratch ? services.scratch(request, model, renderPrismNotes, current, stop, update)
                         : services.match.field(request, factory, renderPrismNotes, current, stop, update);
    const bool failed = match && (match->status == PrismFieldMatchStatus::InvalidInput
        || match->status == PrismFieldMatchStatus::RenderFailed || match->status == PrismFieldMatchStatus::Stale
        || match->status == PrismFieldMatchStatus::FieldInactive);
    if (match && scored(match->candidateDocument, match->after) && better(match->after, latest)) {
        latest = PrismPairMatchResult {};
        auto& snapshot = *latest;
        snapshot.fieldId = match->fieldId;
        snapshot.startValue = match->startValue;
        snapshot.value = match->value;
        snapshot.changes = match->changes;
        snapshot.before = match->before;
        snapshot.after = match->after;
        snapshot.renders = match->renders;
        snapshot.candidateDocument = match->candidateDocument;
        snapshot.render[0] = match->render;
        snapshot.startingDocument = match->startingDocument;
        snapshot.refinementIncomplete = match->refinementIncomplete;
    }
    if (failed) {
        if (latest && match->status == PrismFieldMatchStatus::RenderFailed) {
            set(object, "refinementIncomplete", true);
            if (!command.candidate.empty()) {
                const auto saved = solstice::editor::saveCandidateAs(
                    latest->candidateDocument, command.factoryRoot, command.candidate, {}, nullptr);
                if (saved.ok)
                    set(object, "candidate", pathText(command.candidate));
            }
        }
        return failure(object, "match", statusName(match->status), match->error);
    }
    const bool external = cancelledNow(cancelled);
    // A clock read after the matcher returns cannot interrupt a completed match.
    const bool interrupted = external || deadlineHit || (match && match->status == PrismFieldMatchStatus::Cancelled);
    if (interrupted && latest) {
        auto fallback = fromSnapshot(*latest);
        if (match && match->renders != 0)
            fallback.renders = match->renders;
        fallback.status = PrismFieldMatchStatus::Cancelled;
        fallback.refinementIncomplete = true;
        match = std::move(fallback);
    }
    if (interrupted && (!match || !scored(match->candidateDocument, match->after)))
        return stopped(deadlineHit && !external);
    if (!match)
        return failure(object, "match", "model_unavailable", scratch ? "PRISM cannot create a usable From scratch candidate."
                                                                   : "PRISM cannot find a usable factory candidate.");
    if (match->status == PrismFieldMatchStatus::Improved && !scored(match->candidateDocument, match->after))
        return failure(object, "match", "invalid_input", "The PRISM matcher returned no valid candidate score.");
    set(object, "stage", "match");
    const bool timedOut = interrupted && deadlineHit && !external;
    set(object, "status", text(timedOut ? "deadline_exceeded" : statusName(interrupted ? PrismFieldMatchStatus::Cancelled : match->status)));
    set(object, "scoreVersion", 3);
    set(object, "beforeLoss", match->before.loss);
    set(object, "loss", match->after.loss);
    set(object, "beforeScore", match->before.score);
    set(object, "score", match->after.score);
    set(object, "renders", static_cast<juce::int64>(match->renders));
    set(object, "changes", changesJson(match->changes));
    set(object, "refinementIncomplete", match->refinementIncomplete);
    if (!command.candidate.empty() && scored(match->candidateDocument, match->after)
        && (match->status == PrismFieldMatchStatus::Improved || interrupted
            || (scratch && match->status == PrismFieldMatchStatus::NoImprovement))) {
        const auto saved = solstice::editor::saveCandidateAs(
            match->candidateDocument, command.factoryRoot, command.candidate, {}, nullptr);
        if (!saved.ok)
            return failure(object, "candidate", "io_error", saved.error);
        set(object, "candidate", pathText(command.candidate));
    }
    set(object, "ok", !interrupted);
    if (interrupted)
        set(object, "error", timedOut ? "The PRISM match deadline was reached." : "The PRISM command was cancelled.");
    return { interrupted ? 3 : 0, encode(object) };
}

std::vector<std::filesystem::path> prismHeadlessFactory(const std::filesystem::path& root)
{
    const auto folder = root.empty() ? solstice::editor::PresetSession().factoryRoot() : root;
    if (folder.empty())
        return {};
    auto rows = solstice::editor::scanLibrary(folder / "Presets", {}).rows;
    std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) {
        return text(left.name).compareNatural(text(right.name)) < 0;
    });
    std::vector<std::filesystem::path> paths;
    for (const auto& row : rows)
        if (row.location == ui::PresetLocation::Factory)
            paths.push_back(std::filesystem::u8path(row.id));
    return paths;
}

int publishPrismHeadless(const PrismHeadlessResult& result, const std::filesystem::path& output,
                         const std::filesystem::path& root)
{
    auto json = result.json;
    auto code = result.code;
    const bool protectedOutput = inCache(output, cacheRoot(root));
    if (protectedOutput) {
        Object::Ptr object = new Object();
        set(*object, "ok", false);
        set(*object, "stage", "output");
        set(*object, "status", "invalid_arguments");
        set(*object, "error", "The output must not replace PRISM cache content.");
        json = encode(*object);
        code = 2;
    }
    if (!output.empty() && !protectedOutput) {
        const auto written = publishPrismHeadlessOutput(output, result.json);
        if (!written.ok) {
            code = 1;
            Object::Ptr object = new Object();
            set(*object, "ok", false);
            set(*object, "stage", "output");
            const bool exists = written.exists();
            set(*object, "status", exists ? "output_exists" : "io_error");
            set(*object, "error", exists ? "The PRISM output file exists. Choose a new path."
                                         : "The PRISM output file cannot be written.");
            json = encode(*object);
        }
    }
#ifdef _WIN32
    auto* handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS))
            handle = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        const auto bytes = static_cast<DWORD>(json.size());
        if ((!WriteFile(handle, json.data(), bytes, &written, nullptr) || written != bytes) && output.empty())
            return 1;
    }
#else
    if ((std::fwrite(json.data(), 1, json.size(), stdout) != json.size() || std::fflush(stdout) != 0)
        && output.empty())
        return 1;
#endif
    return code;
}

win::WinResult publishPrismHeadlessOutput(
    const std::filesystem::path& output, std::string_view bytes,
    const std::function<void()>& beforePublish)
{
    const auto target = solstice::win::extendedPath(output);
    std::error_code error;
    if (!target.parent_path().empty())
        std::filesystem::create_directories(target.parent_path(), error);
    if (error)
        return { false, static_cast<unsigned long>(error.value()), error.message() };
    std::vector<std::byte> data;
    data.reserve(bytes.size());
    for (const char value : bytes)
        data.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    const auto staged = solstice::win::writeTempFile(target, data);
    if (!staged.status.ok)
        return staged.status;
    if (beforePublish) {
        try {
            beforePublish();
        } catch (...) {
            solstice::win::removeCreatedTemp(staged.path);
            throw;
        }
    }
    const auto published = solstice::win::publishNewFile(staged.path, target);
    if (!published.ok)
        solstice::win::removeCreatedTemp(staged.path);
    return published;
}
} // namespace solstice::app
