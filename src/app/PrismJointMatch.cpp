#include "PrismJointMatch.h"

#include "Preset.h"
#include "PrismRefinement.h"
#include "RuntimePreset.h"
#include "Win.h"
#include "schema/ControlCatalog.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace solstice::app
{
namespace
{

constexpr double kSampleRate = 48000.0;
constexpr std::array<double, 3> kRefineSteps { 0.1, 0.05, 0.02 };
constexpr std::size_t kMaximumLabelsBytes = 2 * 1024 * 1024;

std::string text(const juce::var& value);
std::string lower(std::string value);
bool shapeEquals(const juce::var& value, const std::vector<juce::var>& expected);
bool scratchOutputs(const juce::var& metadata);
bool tensorMatches(Ort::Session& session, bool input, std::size_t index, const char* name,
                   ONNXTensorElementDataType type, const std::vector<std::int64_t>& expected,
                   bool requireDynamic = false);

bool hashText(const std::string& value)
{
    return value.size() == 64 && std::all_of(value.begin(), value.end(), [](const char character) {
        return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
    });
}

bool scratchSchemaHash(std::string_view key, const std::string& value)
{
    // The trainer hashes checkout bytes; both LF and Windows CRLF remain supported.
    if (key == "schema_sha256")
        return value == "dfc57be12d6d64747d76d764067cc0a176d2f85f80eb9c24e2bc5291f1a4ed35"
            || value == "7afc88518c311ec357edaf89509c3ade34c1b6edc04d6929e3d481e51b3dd425";
    if (key == "field_schema_sha256")
        return value == "580fe263e3915ebf8ea438f8e12ce255d8e38877fb5eed0e774634d459708c29"
            || value == "f28f4f503f3e195749d995195a144d6d3071c5ed76c754585fd5d9ecd4898bfe";
    if (key == "vocabulary_sha256")
        return value == "abefeb20d1ea73e5dcf25304c1c1e8f224adf518b781eeeb5ec256c3a65fc3c2"
            || value == "e670a22ded073766d9de32add776a66d22d42336110ce1030ebfc535dc22ab49";
    return false;
}

std::string assetIdentity(const std::filesystem::path& path, const std::string& kind)
{
    std::ifstream stream(path, std::ios::binary);
    std::array<char, 40> header {};
    if (!stream.read(header.data(), static_cast<std::streamsize>(header.size()))
        || std::string_view(header.data(), 4) != "ROLI")
        return {};
    const auto id = std::string(header.data() + 8, 32);
    if (!std::all_of(id.begin(), id.end(), [](const char value) {
            return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f')
                || (value >= 'A' && value <= 'F');
        }))
        return {};
    if (kind == "sampler")
        return id.substr(0, 8) + "-" + id.substr(8, 4) + "-" + id.substr(12, 4) + "-"
            + id.substr(16, 4) + "-" + id.substr(20);
    return id;
}

std::unordered_map<std::string, std::string> factoryAssetIds(const std::filesystem::path& root,
                                                             const std::string& kind)
{
    std::unordered_map<std::string, std::string> result;
    const auto folder = root / (kind == "wavetable" ? "Wavetables" : "Samples");
    const auto extension = kind == "wavetable" ? ".equatorwavetable" : ".roliinstrument";
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator iterator(
             folder, std::filesystem::directory_options::skip_permission_denied, error), end;
         iterator != end && !error; iterator.increment(error)) {
        std::error_code fileError;
        if (!iterator->is_regular_file(fileError) || fileError || iterator->path().extension() != extension
            || (kind == "sampler" && std::any_of(iterator->path().begin(), iterator->path().end(),
                [](const auto& part) { return lower(part.u8string()) == "granular"; })))
            continue;
        const auto id = assetIdentity(iterator->path(), kind);
        if (id.empty())
            continue;
        const auto digest = win::sha256Bytes(id);
        if (digest.status.ok)
            result.try_emplace(lower(digest.sha256), id);
    }
    return result;
}

bool stopped(const std::function<bool()>& callback)
{
    return callback && callback();
}

std::optional<std::string> readBytes(const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaximumLabelsBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return stream ? std::optional<std::string>(std::move(bytes)) : std::nullopt;
}

std::optional<std::filesystem::path> environmentPath()
{
#ifdef _WIN32
    constexpr auto name = L"SOLSTICE_PRISM_MATCH_MODEL";
    const auto length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0 || length > 32767)
        return std::nullopt;
    std::vector<wchar_t> buffer(static_cast<std::size_t>(length));
    if (GetEnvironmentVariableW(name, buffer.data(), length) == 0)
        return std::nullopt;
    return std::filesystem::path(buffer.data());
#else
    const auto* value = std::getenv("SOLSTICE_PRISM_MATCH_MODEL");
    return value == nullptr ? std::nullopt
                            : std::optional<std::filesystem::path>(value);
#endif
}

std::string rawValue(const double value)
{
    std::ostringstream output;
    output.precision(17);
    output << value;
    return output.str();
}

const preset::ParameterRecord* storedField(
    const preset::PresetDocument& document, const std::string& fieldId)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if(
        parameters.begin(), parameters.end(),
        [&](const auto& parameter) { return parameter.id == fieldId; });
    return found == parameters.end() ? nullptr : &*found;
}

std::optional<double> number(const preset::PresetDocument& document,
                             const std::string& fieldId)
{
    const auto* field = storedField(document, fieldId);
    if (field == nullptr)
        return std::nullopt;
    char* end = nullptr;
    const auto value = std::strtod(field->value.value.c_str(), &end);
    if (end == field->value.value.c_str() || *end != '\0'
        || ! std::isfinite(value))
        return std::nullopt;
    return value;
}

bool startsWith(const std::string& value, const std::string_view prefix)
{
    return value.size() >= prefix.size()
        && value.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::string& value, const std::string_view suffix)
{
    return value.size() >= suffix.size()
        && value.compare(
               value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::shared_ptr<const preset::PresetDocument> pinDocument(
    const preset::PresetDocument& document,
    const preset::PresetDocument& source,
    const std::vector<std::string>& pinned)
{
    std::shared_ptr<const preset::PresetDocument> current =
        std::shared_ptr<const preset::PresetDocument>(
            &document, [](const preset::PresetDocument*) {});
    for (const auto& field : pinned) {
        const auto value = number(source, field);
        if (! value || storedField(*current, field) == nullptr)
            return {};
        auto planned =
            preset::planParamValue(*current, field, rawValue(*value));
        if (! planned.valid())
            return {};
        auto applied = preset::apply(*current, planned.plan);
        if (! applied.valid())
            return {};
        current = applied.document;
    }
    return current;
}

struct MatchClip
{
    const PrismRenderAudio* reference = nullptr;
    PrismRenderRequest render;
};

bool prepareClip(const PrismPairMatchClip& input, MatchClip& output)
{
    if (! input.reference.ok()
        || input.reference.sampleRate != 48000
        || input.reference.frames > prismMaximumMatchFrames)
        return false;
    const auto lastTime =
        static_cast<double>(input.reference.frames - 1) / kSampleRate;
    std::vector<PrismNote> notes;
    for (auto note : input.notes) {
        note.endSeconds = std::min(note.endSeconds, lastTime);
        if (note.midiNote >= 0 && note.midiNote <= 127
            && std::isfinite(note.startSeconds)
            && std::isfinite(note.endSeconds)
            && note.startSeconds >= 0.0
            && note.endSeconds > note.startSeconds)
            notes.push_back(note);
    }
    if (notes.empty())
        return false;
    output.reference = &input.reference;
    output.render = {
        std::move(notes), 0, 48000, input.reference.frames
    };
    return true;
}

PrismAudioScore meanScore(const std::vector<PrismAudioScore>& scores)
{
    double loss = 0.0;
    for (const auto& score : scores)
        loss += score.loss;
    loss /= static_cast<double>(scores.size());
    return { true, loss, std::floor(100.0 / (1.0 + loss)) };
}

bool improvesAll(
    const std::vector<PrismAudioScore>& candidate,
    const std::vector<PrismAudioScore>& baseline)
{
    if (candidate.size() != baseline.size())
        return false;
    for (std::size_t index = 0; index < candidate.size(); ++index)
        if (candidate[index].loss > baseline[index].loss)
            return false;
    return true;
}

PrismPairMatchResult failure(
    const PrismFieldMatchStatus status, std::string error = {})
{
    PrismPairMatchResult result;
    result.status = status;
    result.error = std::move(error);
    return result;
}

struct ScoredDocument
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::vector<PrismAudioScore> clips;
    PrismAudioScore mean;
    std::vector<PrismFieldChange> changes;
    std::vector<std::string> searchFields;
    std::vector<PrismRenderAudio> audio;
};

class Search
{
public:
    Search(std::vector<MatchClip> clips,
           const PrismCandidateRenderer& renderer,
           const std::function<bool()>& current,
           const std::function<bool()>& cancelled,
           const std::size_t maximumRenders,
           const bool native)
        : clips_(std::move(clips)),
          renderer_(renderer),
          current_(current),
          cancelled_(cancelled),
          maximumRenders_(maximumRenders),
          native_(native)
    {
    }

    std::size_t renders = 0;
    std::optional<std::pair<PrismFieldMatchStatus, std::string>> problem;
    std::optional<std::string> candidateError;

    bool score(const std::shared_ptr<const preset::PresetDocument>& document,
               const std::vector<PrismFieldChange>& changes,
               const std::vector<std::string>& searchFields,
               ScoredDocument& result)
    {
        if (stopped(cancelled_))
            return fail(PrismFieldMatchStatus::Cancelled);
        if (! current_())
            return fail(PrismFieldMatchStatus::Stale);
        if (problem && problem->first == PrismFieldMatchStatus::RenderFailed)
            problem.reset();
        if (renders + clips_.size() > maximumRenders_)
            return false;
        result.document = document;
        result.changes = changes;
        result.searchFields = searchFields;
        result.clips.clear();
        result.audio.clear();
        for (const auto& clip : clips_) {
            const auto audio = renderer_(*document, clip.render, cancelled_);
            ++renders;
            if (stopped(cancelled_))
                return fail(PrismFieldMatchStatus::Cancelled);
            if (! current_())
                return fail(PrismFieldMatchStatus::Stale);
            if (audio.error == "cancelled")
                return fail(PrismFieldMatchStatus::Cancelled);
            if (! audio.ok())
            {
                candidateError = audio.error.empty()
                    ? "The PRISM candidate render is invalid." : audio.error;
                return fail(PrismFieldMatchStatus::RenderFailed, *candidateError);
            }
            const auto score = native_ ? scorePrismRefinementAudio(*clip.reference, audio)
                                       : scorePrismAudio(*clip.reference, audio);
            if (! score.valid)
            {
                candidateError = "The PRISM candidate score is invalid.";
                return fail(PrismFieldMatchStatus::RenderFailed, *candidateError);
            }
            result.clips.push_back(score);
            if (native_)
                result.audio.push_back(audio);
        }
        result.mean = meanScore(result.clips);
        return true;
    }

    std::optional<ScoredDocument> refine(
        const ScoredDocument& selected,
        const std::vector<std::string>& pinned)
    {
        ScoredDocument best = selected;
        for (const auto step : kRefineSteps) {
            for (const auto& field : selected.searchFields) {
                if (std::find(pinned.begin(), pinned.end(), field) != pinned.end())
                    continue;
                const auto* spec = ui::findControl(field);
                const auto value = number(*best.document, field);
                if (spec == nullptr || ! spec->rangeKnown
                    || spec->maximum <= spec->minimum
                    || spec->editability != ui::Editability::Editable
                    || ! value)
                    continue;
                for (const auto direction : { 1.0, -1.0 }) {
                    if (renders + clips_.size() > maximumRenders_)
                        return best;
                    const auto next = std::clamp(
                        *value + direction * step
                            * (spec->maximum - spec->minimum),
                        spec->minimum, spec->maximum);
                    if (next == *value)
                        continue;
                    const auto planned = preset::planParamValue(
                        *best.document, field, rawValue(next));
                    if (! planned.valid())
                        continue;
                    const auto applied =
                        preset::apply(*best.document, planned.plan);
                    if (! applied.valid())
                        continue;
                    ScoredDocument point;
                    if (! score(
                            applied.document, best.changes,
                            best.searchFields, point)) {
                        if (problem && problem->first != PrismFieldMatchStatus::RenderFailed)
                            return std::nullopt;
                        if (renders + clips_.size() > maximumRenders_)
                            return best;
                        continue;
                    }
                    if (point.mean.loss < best.mean.loss
                        && improvesAll(point.clips, best.clips)) {
                        point.changes = best.changes;
                        const auto existing = std::find_if(
                            point.changes.begin(), point.changes.end(),
                            [&](const auto& change) {
                                return change.fieldId == field;
                            });
                        if (existing == point.changes.end()) {
                            point.changes.push_back(
                                { field, *value, next,
                                  "This value scores closer to the reference.",
                                  false });
                        } else {
                            existing->value = next;
                        }
                        best = std::move(point);
                        break;
                    }
                }
            }
        }
        return best;
    }

private:
    bool fail(const PrismFieldMatchStatus status, std::string error = {})
    {
        problem.emplace(status, std::move(error));
        return false;
    }

    std::vector<MatchClip> clips_;
    const PrismCandidateRenderer& renderer_;
    const std::function<bool()>& current_;
    const std::function<bool()>& cancelled_;
    std::size_t maximumRenders_;
    bool native_;
};

std::vector<PrismFieldChange> mergeChanges(std::vector<PrismFieldChange> changes,
                                          const std::vector<PrismFieldChange>& refined)
{
    for (const auto& change : refined) {
        const auto found = std::find_if(changes.begin(), changes.end(),
            [&](const auto& existing) { return existing.fieldId == change.fieldId; });
        if (found == changes.end())
            changes.push_back(change);
        else {
            found->value = change.value;
            found->reason = change.reason;
            found->clear = change.clear;
        }
    }
    return changes;
}

PrismPairMatchResult proposalResult(const ScoredDocument& original, const ScoredDocument& selected,
                                    const std::vector<MatchClip>& clips, const std::size_t renders,
                                    const bool edited)
{
    PrismPairMatchResult result;
    result.before = original.mean;
    result.after = selected.mean;
    result.renders = renders;
    for (std::size_t index = 0; index < clips.size(); ++index) {
        result.clipBefore[index] = original.clips[index];
        result.clipAfter[index] = selected.clips[index];
        result.render[index] = clips[index].render;
    }
    result.status = edited ? PrismFieldMatchStatus::Improved : PrismFieldMatchStatus::NoImprovement;
    result.startingDocument = original.document;
    result.candidateDocument = selected.document;
    result.changes = selected.changes;
    if (! result.changes.empty()) {
        result.fieldId = result.changes.front().fieldId;
        result.startValue = result.changes.front().startValue;
        result.value = result.changes.front().value;
    }
    return result;
}

} // namespace

std::optional<PrismJointModel> findPrismJointModel(
    const std::filesystem::path&)
{
    const auto folder = environmentPath();
    if (! folder)
        return std::nullopt;
    PrismJointModel candidate { *folder / "model.onnx", *folder / "labels.json", {} };
    std::error_code error;
    if (! std::filesystem::is_regular_file(candidate.labels, error))
        candidate.labels = *folder / "factory-match-labels.json";
    if (! std::filesystem::is_regular_file(candidate.onnx, error)
        || ! std::filesystem::is_regular_file(candidate.labels, error))
        return std::nullopt;
    return candidate;
}

PrismJointModel ensurePrismJointModel(
    const std::filesystem::path& manifest,
    const std::function<bool()>& cancelled)
{
    if (stopped(cancelled))
        return { {}, {}, "The PRISM match model load stopped." };
    const auto bytes = readBytes(manifest);
    if (! bytes)
        return { {}, {}, "The PRISM match model manifest is missing or unreadable." };
    const auto json = juce::JSON::parse(
        juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
    if (json.getDynamicObject() == nullptr
        || static_cast<int>(json["schemaVersion"]) != 1
        || text(json["id"]) != "prism-factory-match"
        || text(json["delivery"]) != "bundled"
        || text(json["fileName"]) != "model.onnx"
        || text(json["labels"]) != "factory-match-labels.json"
        || (! json["sizeBytes"].isInt() && ! json["sizeBytes"].isInt64()))
        return { {}, {}, "The PRISM match model manifest is invalid." };
    const auto version = text(json["version"]);
    const auto hash = text(json["sha256"]);
    const auto labelHash = text(json["labels_sha256"]);
    const auto size = static_cast<std::uint64_t>(
        static_cast<juce::int64>(json["sizeBytes"]));
    if (version.empty() || !hashText(hash) || !hashText(labelHash) || size == 0)
        return { {}, {}, "The PRISM match model pin is invalid." };
    const auto labels = manifest.parent_path() / text(json["labels"]);
    const auto model = manifest.parent_path() / text(json["fileName"]);
    std::error_code error;
    if (! std::filesystem::is_regular_file(labels, error))
        return { {}, {}, "The PRISM match model labels are missing." };
    if (! std::filesystem::is_regular_file(model, error))
        return { {}, {}, "The bundled PRISM factory model is missing. Restore the Solstice installation." };
    const auto labelBytes = readBytes(labels);
    if (! labelBytes)
        return { {}, {}, "The PRISM match model labels are unreadable." };
    const auto labelDigest = win::sha256Bytes(*labelBytes);
    if (!labelDigest.status.ok || lower(labelDigest.sha256) != labelHash)
        return { {}, {}, "The PRISM match model labels checksum does not match its pin." };
    const auto labelJson = juce::JSON::parse(
        juce::String::fromUTF8(labelBytes->data(), static_cast<int>(labelBytes->size())));
    if (text(labelJson["model_sha256"]) != hash
        || static_cast<juce::int64>(labelJson["model_size"]) != static_cast<juce::int64>(size)
        || text(labelJson["model_version"]) != version)
        return { {}, {}, "The PRISM match model and labels do not match." };
    if (std::filesystem::file_size(model, error) != size || error)
        return { {}, {}, "The bundled PRISM factory model size does not match its pin. Restore the Solstice installation." };
    const auto digest = win::sha256File(model);
    if (! digest.status.ok || lower(digest.sha256) != hash)
        return { {}, {}, "The bundled PRISM factory model checksum does not match its pin. Restore the Solstice installation." };
    if (stopped(cancelled))
        return { {}, {}, "The PRISM match model load stopped." };
    return { model, labels, {} };
}

PrismJointModel ensurePrismScratchModel(
    const std::filesystem::path& manifest,
    const std::function<bool()>& cancelled)
{
    const auto fail = [](const std::string& reason) {
        return PrismJointModel { {}, {}, "The bundled PRISM From scratch model " + reason
            + ". Restore the Solstice installation." };
    };
    if (stopped(cancelled))
        return { {}, {}, "The PRISM From scratch model load stopped." };
    const auto bytes = readBytes(manifest);
    if (! bytes)
        return fail("manifest is missing or unreadable");
    const auto pin = juce::JSON::parse(
        juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
    if (pin.getDynamicObject() == nullptr
        || static_cast<int>(pin["schemaVersion"]) != 1
        || text(pin["id"]) != "prism-scratch-match"
        || text(pin["delivery"]) != "bundled"
        || text(pin["fileName"]) != "scratch-model.onnx"
        || text(pin["manifest"]) != "scratch-match-manifest.json"
        || (! pin["sizeBytes"].isInt() && ! pin["sizeBytes"].isInt64()))
        return fail("pin is invalid");
    const auto hash = text(pin["sha256"]);
    const auto metadataHash = text(pin["manifest_sha256"]);
    const auto checkpoint = text(pin["checkpoint_sha256"]);
    const auto version = text(pin["version"]);
    const auto size = static_cast<juce::int64>(pin["sizeBytes"]);
    if (version.empty() || !hashText(hash) || !hashText(metadataHash)
        || !hashText(checkpoint) || size <= 0)
        return fail("pin is invalid");
    const auto model = manifest.parent_path() / text(pin["fileName"]);
    const auto metadataPath = manifest.parent_path() / text(pin["manifest"]);
    const auto metadataBytes = readBytes(metadataPath);
    if (! metadataBytes)
        return fail("metadata is missing or unreadable");
    const auto metadataDigest = win::sha256Bytes(*metadataBytes);
    if (! metadataDigest.status.ok || lower(metadataDigest.sha256) != metadataHash)
        return fail("metadata checksum differs");
    const auto metadata = juce::JSON::parse(
        juce::String::fromUTF8(metadataBytes->data(), static_cast<int>(metadataBytes->size())));
    const auto tensors = metadata["model"];
    const auto* outputs = tensors["outputs"].getDynamicObject();
    const auto* positions = tensors["positions"].getDynamicObject();
    if (metadata.getDynamicObject() == nullptr || tensors.getDynamicObject() == nullptr
        || text(metadata["version"]) != version || text(metadata["checkpoint_sha256"]) != checkpoint
        || text(metadata["schema_version"]) != "2.0.11"
        || !scratchSchemaHash("schema_sha256", text(metadata["schema_sha256"]))
        || !scratchSchemaHash("field_schema_sha256", text(metadata["field_schema_sha256"]))
        || !scratchSchemaHash("vocabulary_sha256", text(metadata["vocabulary_sha256"]))
        || version != "prism-scratch-model-v2"
        || static_cast<int>(metadata["feature_frames"]) != 200
        || static_cast<int>(metadata["feature_bands"]) != 128
        || static_cast<int>(metadata["feature_hop"]) != 960
        || static_cast<int>(metadata["feature_window"]) != 2048
        || text(metadata["feature_layout"]) != "frames,mid-side,bands"
        || text(tensors["format"]) != "onnx" || static_cast<int>(tensors["opset"]) != 17
        || text(tensors["file"]) != "model.onnx" || text(tensors["sha256"]) != hash
        || static_cast<juce::int64>(tensors["bytes"]) != size
        || outputs == nullptr || positions == nullptr || positions->getProperties().size() == 0
        || ! tensors["outputs"].hasProperty("continuous") || ! tensors["outputs"].hasProperty("categorical_logits")
        || ! tensors["outputs"].hasProperty("topology_logits") || ! tensors["outputs"].hasProperty("active_logits")
        || ! shapeEquals(tensors["inputs"]["features"], { "batch", 200, 2, 128 })
        || ! shapeEquals(tensors["inputs"]["valid_frames"], { "batch" })
        || ! shapeEquals(tensors["outputs"]["continuous"], { 40 })
        || ! shapeEquals(tensors["outputs"]["categorical_logits"], { 42 })
        || ! shapeEquals(tensors["outputs"]["topology_logits"], { 20 })
        || ! shapeEquals(tensors["outputs"]["active_logits"], { 58 })
        || ! scratchOutputs(metadata))
        return fail("metadata contract differs");
    std::error_code error;
    if (! std::filesystem::is_regular_file(model, error))
        return fail("weights are missing");
    if (std::filesystem::file_size(model, error) != static_cast<std::uint64_t>(size) || error)
        return fail("size differs");
    const auto digest = win::sha256File(model);
    if (! digest.status.ok || lower(digest.sha256) != hash)
        return fail("checksum differs");
    try {
        if (Ort::GetVersionString() != "1.32.0")
            return fail("ONNX Runtime version is incompatible");
        Ort::Env environment(ORT_LOGGING_LEVEL_WARNING, "solstice-prism-scratch");
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(2);
        options.SetInterOpNumThreads(1);
        options.SetExecutionMode(ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
        options.DisableMemPattern();
        Ort::Session session(environment, model.c_str(), options);
        if (session.GetInputCount() != 2 || session.GetOutputCount() != 4
            || ! tensorMatches(session, true, 0, "features", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 200, 2, 128 }, true)
            || ! tensorMatches(session, true, 1, "valid_frames", ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, { -1 }, true)
            || ! tensorMatches(session, false, 0, "continuous", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 40 }, true)
            || ! tensorMatches(session, false, 1, "categorical_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 42 }, true)
            || ! tensorMatches(session, false, 2, "topology_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 20 }, true)
            || ! tensorMatches(session, false, 3, "active_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 58 }, true))
            return fail("ONNX tensor contract differs");
    } catch (const std::exception&) {
        return fail("ONNX tensor contract is unreadable");
    }
    if (stopped(cancelled))
        return { {}, {}, "The PRISM From scratch model load stopped." };
    return { model, metadataPath, {} };
}

PrismPairMatchResult runPrismProposalMatch(
    const PrismProposalMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled,
    const PrismMatchProgress& progress)
{
    if (stopped(cancelled))
        return failure(PrismFieldMatchStatus::Cancelled);
    if (! current || ! current())
        return failure(PrismFieldMatchStatus::Stale);
    if ((! request.document && ! request.pinned.empty()) || ! renderer
        || request.clipCount == 0 || request.clipCount > request.clips.size()
        || request.maximumRenders == 0 || request.proposals.empty())
        return failure(
            PrismFieldMatchStatus::InvalidInput,
            "The PRISM joint match inputs are invalid.");

    std::vector<MatchClip> clips;
    for (std::size_t index = 0; index < request.clipCount; ++index) {
        MatchClip clip;
        if (! prepareClip(request.clips[index], clip))
            return failure(
                PrismFieldMatchStatus::InvalidInput,
                "The PRISM joint match clip is invalid.");
        if (request.refinementGenerations != 0)
            clip.render.seed = static_cast<std::uint32_t>(index);
        clips.push_back(std::move(clip));
    }
    Search search(
        clips, renderer, current, cancelled, request.maximumRenders, request.refinementGenerations != 0);
    std::unordered_map<int, ScoredDocument> originals;
    std::optional<ScoredDocument> selected;
    std::optional<ScoredDocument> selectedOriginal;
    bool edited = false;
    for (const auto& proposal : request.proposals) {
        if (proposal.document == nullptr || proposal.classId < 0)
            continue;
        const auto original = originals.find(proposal.classId);
        if (! proposal.original && original == originals.end())
            continue;
        if (proposal.original && original != originals.end())
            continue;
        const auto pinned = request.pinned.empty()
            ? proposal.document
            : pinDocument(
                  *proposal.document, *request.document, request.pinned);
        if (pinned == nullptr)
            continue;
        auto changes = proposal.changes;
        changes.erase(
            std::remove_if(
                changes.begin(), changes.end(),
                [&](const auto& change) {
                    return std::find(
                        request.pinned.begin(), request.pinned.end(),
                        change.fieldId) != request.pinned.end();
                }),
            changes.end());
        ScoredDocument point;
        if (! search.score(
                pinned, changes, proposal.searchFields, point)) {
            if (search.problem && search.problem->first != PrismFieldMatchStatus::RenderFailed)
                return failure(search.problem->first, search.problem->second);
            if (search.renders + clips.size() > request.maximumRenders)
                break;
            continue;
        }
        if (proposal.original) {
            originals.emplace(proposal.classId, point);
            if (! selected || point.mean.loss < selected->mean.loss) {
                selected = point;
                selectedOriginal = point;
                edited = false;
            }
        } else if (point.mean.loss < original->second.mean.loss
                   && improvesAll(point.clips, original->second.clips)
                   && (! selected || point.mean.loss < selected->mean.loss)) {
            selected = std::move(point);
            selectedOriginal = original->second;
            edited = true;
        }
    }
    if (! selected || ! selectedOriginal) {
        if (search.candidateError)
            return failure(PrismFieldMatchStatus::RenderFailed, *search.candidateError);
        return failure(
            PrismFieldMatchStatus::InvalidInput,
            "PRISM found no usable factory candidate.");
    }
    if (request.refinementGenerations != 0) {
        if (progress)
            progress(proposalResult(*selectedOriginal, *selected, clips, search.renders, edited));
        PrismRefinementRequest refinement;
        refinement.document = selected->document;
        refinement.pinned = request.pinned;
        refinement.generations = request.refinementGenerations;
        refinement.population = 8;
        refinement.initialAudio = selected->audio;
        for (std::size_t index = 0; index < clips.size(); ++index)
            refinement.clips.push_back({std::to_string(index), request.clips[index]});
        const auto snapshot = [&](const PrismRefinementResult& native) {
            if (! native.best.document)
                return proposalResult(*selectedOriginal, *selected, clips, search.renders, edited);
            auto best = *selected;
            best.document = native.best.document;
            best.clips = native.best.scores;
            best.mean = native.best.combined;
            best.changes = mergeChanges(selected->changes, native.changes);
            auto result = proposalResult(*selectedOriginal, best, clips,
                search.renders + native.renders, edited || native.improved);
            for (std::size_t index = 0; index < native.best.requests.size(); ++index)
                result.render[index] = native.best.requests[index];
            result.refinementIncomplete = native.status != PrismRefinementStatus::FieldInactive
                && native.generations < 150;
            return result;
        };
        const auto native = runPrismRefinement(refinement, renderer, current, cancelled,
            [&](const PrismRefinementResult& value) {
                if (progress && value.improved)
                    progress(snapshot(value));
            });
        auto result = snapshot(native);
        result.renders = search.renders + native.renders;
        result.refinementIncomplete = native.status != PrismRefinementStatus::FieldInactive
            && native.generations < 150;
        if (native.status == PrismRefinementStatus::Cancelled)
            result.status = PrismFieldMatchStatus::Cancelled;
        else if (native.status == PrismRefinementStatus::Stale)
            result.status = PrismFieldMatchStatus::Stale;
        else if (native.status == PrismRefinementStatus::EvaluationFailed
                 || native.status == PrismRefinementStatus::InvalidInput) {
            result.status = PrismFieldMatchStatus::RenderFailed;
            result.error = native.error;
        }
        return result;
    }
    const auto refined = search.refine(*selected, request.pinned);
    if (! refined)
        return failure(search.problem->first, search.problem->second);
    edited = edited || refined->mean.loss < selected->mean.loss;
    selected = *refined;

    return proposalResult(*selectedOriginal, *selected, clips, search.renders, edited);
}

namespace
{

struct ClassLabel
{
    int id = 0;
    std::string sha256;
};

struct ModelLabels
{
    int classes = 0;
    std::size_t frames = 0;
    std::size_t bands = 0;
    std::size_t hop = 0;
    std::size_t window = 0;
    std::vector<std::string> controls;
    std::vector<int> categorical { 15, 15, 5, 5 };
    std::unordered_map<int, ClassLabel> presets;
    std::unordered_map<int, std::string> assets;
    std::string modelHash;
    std::uint64_t modelSize = 0;
};

std::string text(const juce::var& value)
{
    return value.isString() ? value.toString().toStdString() : std::string {};
}

bool shapeEquals(const juce::var& value, const std::vector<juce::var>& expected)
{
    const auto* shape = value.getArray();
    return shape != nullptr && shape->size() == static_cast<int>(expected.size())
        && std::equal(shape->begin(), shape->end(), expected.begin(),
            [](const juce::var& left, const juce::var& right) { return left == right; });
}

bool scratchOutputs(const juce::var& metadata)
{
    static constexpr std::array<std::pair<std::string_view, int>, 58> expected {{
        {"Source 1 Wavetable Asset", 6}, {"Source 1 Type", 2}, {"Source 1 Enabled", 2},
        {"Source 2 Type", 2}, {"Source 2 Enabled", 2}, {"Source 1 Wavetable Unison", 5},
        {"Source 1 Coarse", 0}, {"Source 1 Level", 0}, {"Filter 1 Enabled", 2}, {"Filter 1 Type", 15},
        {"Source 1 Wavetable Detune", 0}, {"Source 2 Level", 0}, {"Source 1 Wavetable Position", 0},
        {"Filter 1 Drive", 0}, {"Filter 1 Cutoff", 0}, {"Filter 1 Resonance", 0},
        {"Amp Envelope Attack", 0}, {"Amp Envelope Decay", 0}, {"Amp Envelope Sustain", 0},
        {"Amp Envelope Release", 0}, {"Envelope 2 Decay", 0}, {"LFO 1 Frequency", 0},
        {"Source 1 Wavetable Stereo Spread", 0}, {"route:enabled:Envelope 2:0->Filter 1:0", 2},
        {"Envelope 2:0->Filter 1:0", 0}, {"route:enabled:LFO 1:0->Source 1:2", 2},
        {"LFO 1:0->Source 1:2", 0}, {"route:enabled:LFO 1:0->Filter 1:0", 2},
        {"LFO 1:0->Filter 1:0", 0}, {"route:enabled:LFO 1:0->Source 1:0", 2},
        {"LFO 1:0->Source 1:0", 0}, {"Effect 1 Enabled", 2}, {"Effect 1 Type", 4},
        {"Effect 1 Chorus Dry / Wet", 0}, {"Effect 1 Simple Delay Left Wet", 0},
        {"Effect 1 Simple Delay Right Wet", 0}, {"Effect 1 Delay Left Length", 0},
        {"Effect 1 Delay Right Length", 0}, {"Effect 1 Room Reverb Dry / Wet", 0},
        {"Effect 1 Room Reverb Size", 0}, {"Effect 2 Enabled", 2}, {"Effect 2 Type", 4},
        {"Effect 2 Chorus Dry / Wet", 0}, {"Effect 2 Simple Delay Left Wet", 0},
        {"Effect 2 Simple Delay Right Wet", 0}, {"Effect 2 Delay Left Length", 0},
        {"Effect 2 Delay Right Length", 0}, {"Effect 2 Room Reverb Dry / Wet", 0},
        {"Effect 2 Room Reverb Size", 0}, {"Effect 3 Enabled", 2}, {"Effect 3 Type", 4},
        {"Effect 3 Chorus Dry / Wet", 0}, {"Effect 3 Simple Delay Left Wet", 0},
        {"Effect 3 Simple Delay Right Wet", 0}, {"Effect 3 Delay Left Length", 0},
        {"Effect 3 Delay Right Length", 0}, {"Effect 3 Room Reverb Dry / Wet", 0},
        {"Effect 3 Room Reverb Size", 0}
    }};
    const auto* outputs = metadata["outputs"].getArray();
    const auto positions = metadata["model"]["positions"];
    const auto* positionObject = positions.getDynamicObject();
    if (outputs == nullptr || outputs->size() != static_cast<int>(expected.size())
        || positionObject == nullptr || positionObject->getProperties().size() != expected.size())
        return false;
    int continuous = 0, categorical = 0, topology = 0;
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto [id, width] = expected[index];
        const auto& output = (*outputs)[static_cast<int>(index)];
        const std::string_view kind = width == 0 ? "continuous"
            : (id.find("Enabled") != std::string_view::npos || id.rfind("route:enabled:", 0) == 0
               ? "topology" : "categorical");
        if (text(output["id"]) != std::string(id) || text(output["kind"]) != std::string(kind))
            return false;
        const auto* choices = output["choices"].getArray();
        if (width == 0 ? choices != nullptr : choices == nullptr || choices->size() != width)
            return false;
        if (width > 0) {
            std::vector<std::string> values;
            if (id == "Source 1 Wavetable Asset")
                values = { "sine", "triangle", "square", "pulse", "sawtooth", "scratch-morph" };
            else if (id == "Source 1 Type" || id == "Source 2 Type")
                values = { "0", "2" };
            else if (id == "Source 1 Wavetable Unison")
                values = { "1", "2", "3", "4", "5" };
            else if (id == "Filter 1 Type")
                for (int choice = 0; choice < 15; ++choice) values.push_back(std::to_string(choice));
            else if (width == 4)
                values = { "0", "4", "5", "8" };
            else
                values = { "0", "1" };
            for (int choice = 0; choice < width; ++choice) {
                const auto& item = (*choices)[choice];
                if (id == "Source 1 Wavetable Unison") {
                    if (text(item["id"]) != values[static_cast<std::size_t>(choice)]
                        || static_cast<double>(item["value"]) != choice * 0.25)
                        return false;
                } else if (text(item) != values[static_cast<std::size_t>(choice)])
                    return false;
            }
        }
        const auto position = positions[std::string(id).c_str()];
        const auto offset = width == 0 ? continuous : (kind == "topology" ? topology : categorical);
        if (text(position["kind"]) != std::string(kind) || ! position["active_index"].isInt()
            || ! position["offset"].isInt() || static_cast<int>(position["active_index"]) != static_cast<int>(index)
            || static_cast<int>(position["offset"]) != offset)
            return false;
        if (width == 0) ++continuous;
        else if (kind == "topology") topology += width;
        else categorical += width;
    }
    return continuous == 40 && categorical == 42 && topology == 20;
}

std::optional<ModelLabels> parseLabels(const std::filesystem::path& path)
{
    const auto bytes = readBytes(path);
    if (! bytes)
        return std::nullopt;
    const auto json = juce::JSON::parse(
        juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
    if (json.getDynamicObject() == nullptr
        || ! json["classes"].isInt()
        || ! json["feature_bands"].isInt()
        || ! json["feature_hop"].isInt()
        || ! json["feature_window"].isInt()
        || text(json["feature_mode"]) != "fine"
        || static_cast<int>(json["feature_bands"]) != 128
        || static_cast<int>(json["feature_hop"]) != 960
        || static_cast<int>(json["feature_window"]) != 2048)
        return std::nullopt;
    ModelLabels labels;
    labels.classes = static_cast<int>(json["classes"]);
    labels.bands = static_cast<std::size_t>(static_cast<int>(json["feature_bands"]));
    labels.hop = static_cast<std::size_t>(static_cast<int>(json["feature_hop"]));
    labels.window = static_cast<std::size_t>(static_cast<int>(json["feature_window"]));
    if (labels.classes <= 0 || labels.bands == 0 || labels.hop == 0
        || labels.window == 0)
        return std::nullopt;
    labels.frames = (4 * 48000 + labels.hop - 1) / labels.hop;
    const auto* controls = json["controls"].getArray();
    if (controls == nullptr || controls->isEmpty())
        return std::nullopt;
    for (const auto& control : *controls) {
        if (! control.isString())
            return std::nullopt;
        labels.controls.push_back(control.toString().toStdString());
    }
    const auto* presetObject = json["presets"].getDynamicObject();
    if (presetObject == nullptr)
        return std::nullopt;
    for (const auto& property : presetObject->getProperties()) {
        const auto* row = property.value.getDynamicObject();
        if (row == nullptr)
            return std::nullopt;
        char* end = nullptr;
        const auto key = property.name.toString().toStdString();
        const auto classId = std::strtol(key.c_str(), &end, 10);
        if (end == key.c_str() || *end != '\0'
            || classId < 0 || classId >= labels.classes)
            return std::nullopt;
        ClassLabel label {
            static_cast<int>(classId),
            text(property.value["sha256"])
        };
        if (label.sha256.size() != 64
            || ! std::all_of(label.sha256.begin(), label.sha256.end(),
                [](const char value) {
                    return (value >= '0' && value <= '9')
                        || (value >= 'a' && value <= 'f')
                        || (value >= 'A' && value <= 'F');
                }))
            return std::nullopt;
        labels.presets.emplace(label.id, std::move(label));
    }
    if (json["model_sha256"].isString()) {
        labels.modelHash = text(json["model_sha256"]);
        if (labels.modelHash.size() != 64
            || (! json["model_size"].isInt() && ! json["model_size"].isInt64()))
            return std::nullopt;
        labels.modelSize = static_cast<std::uint64_t>(
            static_cast<juce::int64>(json["model_size"]));
    }
    const auto* assetObject = json["assets"].getDynamicObject();
    if (assetObject == nullptr)
        return std::nullopt;
    for (const auto& property : assetObject->getProperties()) {
        if (! property.value.isInt())
            return std::nullopt;
        const auto index = static_cast<int>(property.value);
        const auto key = property.name.toString().toStdString();
        const auto assetKind = startsWith(key, "wavetable:") || startsWith(key, "sampler:");
        if (index < 0
            || (key != "keep" && (!assetKind || !hashText(key.substr(key.find(':') + 1))))
            || ! labels.assets.emplace(index, key).second)
            return std::nullopt;
    }
    const auto keep = labels.assets.find(0);
    if (keep == labels.assets.end() || keep->second != "keep")
        return std::nullopt;
    for (const auto& asset : labels.assets)
        if (static_cast<std::size_t>(asset.first) >= labels.assets.size())
            return std::nullopt;
    return labels;
}

std::string lower(std::string value)
{
    std::transform(
        value.begin(), value.end(), value.begin(),
        [](const unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });
    return value;
}

bool modelMatches(const PrismJointModel& model, const ModelLabels& labels)
{
    if (labels.modelHash.empty())
        return true;
    std::error_code error;
    if (std::filesystem::file_size(model.onnx, error) != labels.modelSize || error)
        return false;
    const auto digest = win::sha256File(model.onnx);
    return digest.status.ok && lower(digest.sha256) == lower(labels.modelHash);
}

bool tensorMatches(Ort::Session& session, const bool input, const std::size_t index,
                   const char* name, const ONNXTensorElementDataType type,
                   const std::vector<std::int64_t>& expected, const bool requireDynamic)
{
    Ort::AllocatorWithDefaultOptions allocator;
    const auto actualName = input
        ? session.GetInputNameAllocated(index, allocator)
        : session.GetOutputNameAllocated(index, allocator);
    if (std::string(actualName.get()) != name)
        return false;
    const auto typeInfo = input ? session.GetInputTypeInfo(index)
                                : session.GetOutputTypeInfo(index);
    const auto info = typeInfo.GetTensorTypeAndShapeInfo();
    if (info.GetElementType() != type)
        return false;
    const auto dimensions = info.GetShape();
    if (dimensions.size() != expected.size())
        return false;
    for (std::size_t axis = 0; axis < expected.size(); ++axis)
        if (expected[axis] >= 0 ? dimensions[axis] != expected[axis]
                               : requireDynamic && dimensions[axis] >= 0)
            return false;
    return true;
}

bool modelContract(Ort::Session& session, const ModelLabels& labels)
{
    const auto shape = [&](const bool input, const std::size_t index,
                           const char* name, const ONNXTensorElementDataType type,
                           const std::vector<std::int64_t>& expected) {
        return tensorMatches(session, input, index, name, type, expected);
    };
    return session.GetInputCount() == 3 && session.GetOutputCount() == 5
        && shape(true, 0, "features", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                 { -1, static_cast<std::int64_t>(labels.frames), 2,
                   static_cast<std::int64_t>(labels.bands) })
        && shape(true, 1, "notes", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, -1, 128 })
        && shape(true, 2, "proposed_class", ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, { -1 })
        && shape(false, 0, "class_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, labels.classes })
        && shape(false, 1, "slot_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 7 })
        && shape(false, 2, "asset_logits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                 { -1, static_cast<std::int64_t>(labels.assets.size()) })
        && shape(false, 3, "edits", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                 { -1, static_cast<std::int64_t>(labels.controls.size()) })
        && shape(false, 4, "choices", ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, { -1, 4, 15 });
}

std::shared_ptr<const preset::PresetDocument> readPreset(
    const std::filesystem::path& path, const std::string& expectedHash)
{
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return {};
    const std::string bytes {
        std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()
    };
    if (stream.bad())
        return {};
    const auto digest = win::sha256Bytes(bytes);
    if (! digest.status.ok || lower(digest.sha256) != expectedHash)
        return {};
    const auto parsed = preset::parse(bytes);
    if (parsed.valid())
        return parsed.document;
    if (! parsed.document)
        return {};
    const auto& version = parsed.document->version().value;
    if (preset::isEquator1Version(version) || startsWith(version, "1."))
        return {};
    const auto upgraded = preset::upgradeTo2011(*parsed.document);
    return upgraded.valid() ? upgraded.document : nullptr;
}

std::vector<double> melEdges(const std::size_t bands)
{
    const auto hzToMel = [](const double hz) {
        return 2595.0 * std::log10(1.0 + hz / 700.0);
    };
    const auto melToHz = [](const double mel) {
        return 700.0 * (std::pow(10.0, mel / 2595.0) - 1.0);
    };
    std::vector<double> edges(bands + 2);
    const auto low = hzToMel(30.0);
    const auto high = hzToMel(16000.0);
    for (std::size_t index = 0; index < edges.size(); ++index) {
        edges[index] = melToHz(
            low + (high - low) * static_cast<double>(index)
                / static_cast<double>(bands + 1));
    }
    return edges;
}

std::vector<float> logMelFeatures(
    const PrismRenderAudio& audio,
    const ModelLabels& labels)
{
    std::vector<float> features(labels.frames * 2 * labels.bands,
                                std::log(1.0e-5F));
    if (! audio.ok() || audio.channels != 2 || audio.sampleRate != 48000
        || labels.window < 2 || labels.window > 8192)
        return {};
    const auto subHop = labels.hop / 2;
    const auto substeps = std::max<std::size_t>(1, labels.hop / subHop);
    const auto order = static_cast<int>(
        std::ceil(std::log2(static_cast<double>(labels.window))));
    if (order < 4 || order > 14 || (std::size_t {1} << order) != labels.window)
        return {};
    const auto edges = melEdges(labels.bands);
    std::vector<std::complex<double>> buffer(labels.window);
    const auto bitReverse = [&](std::size_t value) {
        std::size_t result = 0;
        for (int bit = 0; bit < order; ++bit) {
            result = (result << 1) | (value & 1U);
            value >>= 1;
        }
        return result;
    };
    const auto transform = [&] {
        for (std::size_t index = 0; index < buffer.size(); ++index) {
            const auto reversed = bitReverse(index);
            if (index < reversed)
                std::swap(buffer[index], buffer[reversed]);
        }
        for (std::size_t size = 2; size <= buffer.size(); size *= 2) {
            const auto step = std::complex<double>(
                std::cos(-juce::MathConstants<double>::twoPi / size),
                std::sin(-juce::MathConstants<double>::twoPi / size));
            for (std::size_t start = 0; start < buffer.size();
                 start += size) {
                std::complex<double> weight(1.0, 0.0);
                for (std::size_t offset = 0; offset < size / 2; ++offset) {
                    const auto even = buffer[start + offset];
                    const auto odd =
                        buffer[start + offset + size / 2] * weight;
                    buffer[start + offset] = even + odd;
                    buffer[start + offset + size / 2] = even - odd;
                    weight *= step;
                }
            }
        }
    };
    for (std::size_t frame = 0; frame < labels.frames; ++frame) {
        for (std::size_t channel = 0; channel < 2; ++channel) {
            std::vector<double> sums(labels.bands, 0.0);
            std::size_t used = 0;
            for (std::size_t step = 0; step < substeps; ++step) {
                const auto start =
                    frame * labels.hop + step * subHop;
                std::fill(buffer.begin(), buffer.end(), std::complex<double>{});
                for (std::size_t sample = 0;
                     sample < labels.window; ++sample) {
                    const auto input = start + sample;
                    if (input >= audio.frames)
                        break;
                    const auto left =
                        static_cast<double>(audio.samples[input * 2]);
                    const auto right =
                        static_cast<double>(audio.samples[input * 2 + 1]);
                    const auto value = channel == 0
                        ? 0.5 * (left + right)
                        : 0.5 * (left - right);
                    const auto hann = 0.5 - 0.5 * std::cos(
                        juce::MathConstants<double>::twoPi
                        * static_cast<double>(sample)
                        / static_cast<double>(labels.window - 1));
                    buffer[sample] = value * hann;
                }
                transform();
                for (std::size_t band = 0; band < labels.bands; ++band) {
                    double power = 0.0;
                    for (std::size_t bin = 0;
                         bin <= labels.window / 2; ++bin) {
                        const auto frequency =
                            static_cast<double>(bin) * kSampleRate
                            / static_cast<double>(labels.window);
                        if (frequency < edges[band]
                            || frequency > edges[band + 2])
                            continue;
                        const auto magnitude = std::abs(buffer[bin]);
                        const auto weight = frequency < edges[band + 1]
                            ? (frequency - edges[band])
                                / std::max(
                                    edges[band + 1] - edges[band], 1.0e-12)
                            : (edges[band + 2] - frequency)
                                / std::max(
                                    edges[band + 2] - edges[band + 1],
                                    1.0e-12);
                        power += magnitude * std::max(0.0, weight);
                    }
                    sums[band] += std::log(power + 1.0e-5);
                }
                ++used;
            }
            for (std::size_t band = 0; band < labels.bands; ++band) {
                features[
                    (frame * 2 + channel) * labels.bands + band] =
                    used == 0 ? std::log(1.0e-5F)
                              : static_cast<float>(sums[band] / used);
            }
        }
    }
    return features;
}

struct ModelPrediction
{
    std::vector<float> classLogits;
    std::vector<float> slotLogits;
    std::vector<float> assetLogits;
    std::vector<float> edits;
    std::vector<float> choices;
};

Ort::Value makeFloatTensor(
    Ort::MemoryInfo& memory,
    std::vector<float>& values,
    const std::vector<std::int64_t>& shape)
{
    return Ort::Value::CreateTensor<float>(
        memory, values.data(), values.size(),
        shape.data(), shape.size());
}

Ort::Value makeIntTensor(
    Ort::MemoryInfo& memory,
    std::int64_t& value)
{
    constexpr std::array<std::int64_t, 1> shape { 1 };
    return Ort::Value::CreateTensor<std::int64_t>(
        memory, &value, 1, shape.data(), shape.size());
}

void copyTensor(const Ort::Value& tensor, std::vector<float>& output,
                const bool masked = false)
{
    const auto count =
        tensor.GetTensorTypeAndShapeInfo().GetElementCount();
    if (! tensor.IsTensor() || count == 0)
        throw Ort::Exception("PRISM returned an empty tensor.", ORT_FAIL);
    const auto* values = tensor.GetTensorData<float>();
    output.assign(values, values + static_cast<std::size_t>(count));
    if (! std::all_of(
            output.begin(), output.end(),
            [masked](const float value) {
                return std::isfinite(value)
                    || (masked && value == -std::numeric_limits<float>::infinity());
            }))
        throw Ort::Exception(
            "PRISM returned a non-finite tensor.", ORT_FAIL);
}

std::optional<ModelPrediction> predictClass(
    Ort::Session& session,
    Ort::MemoryInfo& memory,
    const ModelLabels& labels,
    std::vector<float> features,
    const std::int64_t classId,
    const bool classOnly,
    const std::function<bool()>& cancellation)
{
    if (stopped(cancellation))
        return std::nullopt;
    std::vector<float> notes(40 * 128, 0.0F);
    auto classValue = classId;
    const std::vector<std::int64_t> featureShape {
        1, static_cast<std::int64_t>(labels.frames), 2,
        static_cast<std::int64_t>(labels.bands)
    };
    const std::vector<std::int64_t> noteShape { 1, 40, 128 };
    auto featureTensor = makeFloatTensor(memory, features, featureShape);
    auto noteTensor = makeFloatTensor(memory, notes, noteShape);
    auto classTensor = makeIntTensor(memory, classValue);
    std::array<Ort::Value, 3> inputs {
        std::move(featureTensor), std::move(noteTensor),
        std::move(classTensor)
    };
    const std::array<const char*, 3> inputNames {
        "features", "notes", "proposed_class"
    };
    std::array<const char*, 5> outputNames {
        "class_logits", "slot_logits", "asset_logits", "edits", "choices"
    };
    Ort::RunOptions run;
    auto output = session.Run(
        run, inputNames.data(), inputs.data(), inputs.size(),
        outputNames.data(), classOnly ? 1 : outputNames.size());
    if (output.empty() || ! output.front().IsTensor())
        return std::nullopt;
    ModelPrediction prediction;
    copyTensor(output[0], prediction.classLogits);
    if (! classOnly) {
        if (output.size() != outputNames.size())
            return std::nullopt;
        copyTensor(output[1], prediction.slotLogits);
        copyTensor(output[2], prediction.assetLogits);
        copyTensor(output[3], prediction.edits);
        copyTensor(output[4], prediction.choices, true);
        if (prediction.choices.size() != labels.categorical.size() * 15)
            return std::nullopt;
        for (std::size_t field = 0; field < labels.categorical.size(); ++field) {
            const auto width = static_cast<std::size_t>(labels.categorical[field]);
            for (std::size_t choice = 0; choice < 15; ++choice) {
                const auto value = prediction.choices[field * 15 + choice];
                if (choice < width ? ! std::isfinite(value)
                                   : value != -std::numeric_limits<float>::infinity())
                    return std::nullopt;
            }
        }
    }
    return stopped(cancellation)
        ? std::nullopt
        : std::optional<ModelPrediction>(std::move(prediction));
}

std::shared_ptr<const preset::PresetDocument> applyPlan(
    std::shared_ptr<const preset::PresetDocument> document,
    const preset::PlanResult& planned)
{
    if (! document || ! planned.valid())
        return {};
    const auto applied = preset::apply(*document, planned.plan);
    return applied.valid() ? applied.document : nullptr;
}

std::shared_ptr<const preset::PresetDocument> setParam(
    std::shared_ptr<const preset::PresetDocument> document,
    const std::string& field,
    const double target,
    std::vector<PrismFieldChange>& changes,
    std::vector<std::string>& searchable)
{
    const auto old = number(*document, field);
    if (! old)
        return document;
    const auto* spec = ui::findControl(field);
    if (spec == nullptr || spec->editability != ui::Editability::Editable)
        return document;
    const auto value = spec->rangeKnown
        ? std::clamp(target, spec->minimum, spec->maximum)
        : target;
    if (std::abs(value - *old) < 1.0e-8)
        return document;
    const auto next =
        applyPlan(document, preset::planParamValue(*document, field, rawValue(value)));
    if (! next)
        return document;
    changes.push_back(
        { field, *old, value, "This joint value scores closer to the reference.", false });
    if (std::find(searchable.begin(), searchable.end(), field)
        == searchable.end())
        searchable.push_back(field);
    return next;
}

int effectType(const preset::PresetDocument& document, const std::size_t slot)
{
    const auto field = "Effect " + std::to_string(slot) + " Type";
    const auto value = number(document, field);
    return value ? static_cast<int>(std::lround(*value)) : -1;
}

std::pair<std::string, double> routeValue(
    const preset::PresetDocument& document,
    const std::string& source,
    const std::string& destination)
{
    const auto& connections = document.connections();
    const auto found = std::find_if(
        connections.begin(), connections.end(),
        [&](const auto& connection) {
            return connection.source == source
                && connection.destination == destination;
        });
    if (found == connections.end())
        return { {}, 0.0 };
    char* end = nullptr;
    const auto weight = std::strtod(found->weight.value.c_str(), &end);
    if (end == found->weight.value.c_str() || *end != '\0'
        || ! std::isfinite(weight))
        return { {}, 0.0 };
    return { rawValue(weight), weight };
}

std::shared_ptr<const preset::PresetDocument> setRoute(
    std::shared_ptr<const preset::PresetDocument> document,
    const std::string& source,
    const std::string& destination,
    const double target)
{
    const auto& connections = document->connections();
    const auto found = std::find_if(
        connections.begin(), connections.end(),
        [&](const auto& connection) {
            return connection.source == source
                && connection.destination == destination;
        });
    const auto value = std::clamp(target, -2.0, 2.0);
    return found == connections.end()
        ? applyPlan(
            document,
            preset::planModMatrixAdd(
                *document, source, destination, rawValue(value)))
        : applyPlan(
            document,
            preset::planModMatrixWeight(
                *document,
                static_cast<std::size_t>(
                    std::distance(connections.begin(), found)),
                rawValue(value)));
}

std::vector<std::string> effectMixFields(
    const preset::PresetDocument& document,
    const std::size_t slot)
{
    const auto type = effectType(document, slot);
    const auto prefix = "Effect " + std::to_string(slot) + " ";
    if (type == 4)
        return { prefix + "Chorus Dry / Wet" };
    if (type == 5)
        return {
            prefix + "Simple Delay Left Wet",
            prefix + "Simple Delay Right Wet"
        };
    if (type == 6)
        return { prefix + "Model Delay Dry / Wet" };
    if (type == 8)
        return { prefix + "Room Reverb Dry / Wet" };
    if (type == 9)
        return { prefix + "Big Reverb Dry / Wet" };
    return {};
}

std::optional<preset::EffectType> effectKind(const std::string& kind)
{
    if (kind == "Chorus")
        return preset::EffectType::Chorus;
    if (kind == "Delay")
        return preset::EffectType::SimpleDelay;
    if (kind == "Reverb")
        return preset::EffectType::RoomReverb;
    return std::nullopt;
}

std::shared_ptr<const preset::PresetDocument> applyPrediction(
    std::shared_ptr<const preset::PresetDocument> document,
    const ModelLabels& labels,
    const ModelPrediction& prediction,
    const std::vector<std::string>& pinned,
    const std::vector<PrismFieldChange>&,
    std::vector<std::string>& searchable,
    std::vector<PrismFieldChange>& changes)
{
    const auto skip = [&](const std::string& field) {
        return std::find(pinned.begin(), pinned.end(), field) != pinned.end();
    };
    for (std::size_t index = 0; index < labels.controls.size()
         && index < prediction.edits.size(); ++index) {
        const auto& field = labels.controls[index];
        const auto delta = static_cast<double>(prediction.edits[index]);
        if (std::abs(delta) < 1.0e-7 || skip(field))
            continue;
        if (startsWith(field, "Filter ") && field.find(" Envelope ")
               != std::string::npos) {
            const auto filter = std::stoul(field.substr(7, 1));
            const auto envelope =
                "Envelope " + std::to_string(filter + 1) + ":0";
            const auto destination =
                "Filter " + std::to_string(filter) + ":0";
            const auto old = routeValue(*document, envelope, destination).second;
            const auto current = endsWith(field, " Amount") ? old : number(
                *document,
                "Envelope " + std::to_string(filter + 1) + " "
                    + field.substr(field.find_last_of(' ') + 1));
            if (! current)
                continue;
            if (endsWith(field, " Amount")) {
                const auto target = std::clamp(*current + delta, -2.0, 2.0);
                const auto next =
                    setRoute(document, envelope, destination, target);
                if (next) {
                    document = next;
                    changes.push_back(
                        { field, *current, target,
                          "The joint filter envelope movement scores closer.",
                          false });
                }
            } else {
                const auto actual =
                    "Envelope " + std::to_string(filter + 1) + " "
                    + field.substr(field.find_last_of(' ') + 1);
                document = setParam(
                    document, actual, *current + delta,
                    changes, searchable);
            }
            continue;
        }
        if (startsWith(field, "LFO ")) {
            const auto lfo = std::stoul(field.substr(4, 1));
            if (endsWith(field, " Rate")) {
                const auto actual =
                    "LFO " + std::to_string(lfo) + " Frequency";
                const auto old = number(*document, actual);
                if (old)
                    document = setParam(
                        document, actual, *old + delta,
                        changes, searchable);
                continue;
            }
            if (endsWith(field, " Depth")) {
                const auto source =
                    "LFO " + std::to_string(lfo) + ":0";
                const auto destination = "Source 1:2";
                const auto current = routeValue(
                    *document, source, destination).second;
                const auto target = std::clamp(current + delta, -2.0, 2.0);
                const auto next = setRoute(
                    document, source, destination, target);
                if (next) {
                    document = next;
                    changes.push_back(
                        { field, current, target,
                          "The joint LFO movement scores closer.", false });
                }
                continue;
            }
        }
        if (startsWith(field, "Effect ")) {
            const auto parts = field;
            const auto slotEnd = parts.find(' ', 7);
            if (slotEnd == std::string::npos)
                continue;
            const auto slot = static_cast<std::size_t>(
                std::stoul(parts.substr(7, slotEnd - 7)));
            if (slot < 1 || slot > 12)
                continue;
            const auto kind = parts.substr(slotEnd + 1);
            auto actual = effectMixFields(*document, slot);
            if (actual.empty()) {
                const auto plannedKind = effectKind(kind);
                if (! plannedKind || effectType(*document, slot) != 0)
                    continue;
                document = applyPlan(
                    document,
                    preset::planEffectType(*document, slot, *plannedKind));
                if (! document)
                    return {};
                document = setParam(
                    document, "Effect " + std::to_string(slot) + " Enabled",
                    1.0, changes, searchable);
                actual = effectMixFields(*document, slot);
            }
            for (const auto& mix : actual) {
                const auto old = number(*document, mix);
                if (old)
                    document = setParam(
                        document, mix, *old + delta,
                        changes, searchable);
            }
            continue;
        }
        const auto old = number(*document, field);
        if (old)
            document = setParam(
                document, field, *old + delta,
                changes, searchable);
    }

    constexpr std::array<const char*, 4> categorical {
        "Filter 1 Type", "Filter 2 Type",
        "Source 1 Wavetable Unison", "Source 2 Wavetable Unison"
    };
    for (std::size_t index = 0; index < categorical.size()
         && index * labels.categorical.back()
             < prediction.choices.size(); ++index) {
        const auto field = std::string(categorical[index]);
        if (skip(field) || storedField(*document, field) == nullptr)
            continue;
        const auto width =
            index < labels.categorical.size() ? labels.categorical[index] : 0;
        if (width == 0)
            continue;
        const auto begin = prediction.choices.begin()
            + static_cast<std::ptrdiff_t>(index * 15);
        const auto best = std::max_element(begin, begin + width);
        if (best == begin + width)
            continue;
        auto choice = static_cast<double>(
            std::distance(begin, best));
        if (endsWith(field, " Unison"))
            choice = (choice + 1.0 - 1.0) / 4.0;
        if (number(*document, field))
            document = setParam(document, field, choice, changes, searchable);
    }

    int slot = 0;
    float slotScore = -std::numeric_limits<float>::infinity();
    for (std::size_t index = 1; index < prediction.slotLogits.size()
         && index <= 6; ++index) {
        const auto enabled = number(
            *document, "Source " + std::to_string(index) + " Enabled");
        const auto type = number(
            *document, "Source " + std::to_string(index) + " Type");
        if (enabled && *enabled > 0.5 && type && std::lround(*type) == 0
            && prediction.slotLogits[index] > slotScore) {
            slot = static_cast<int>(index);
            slotScore = prediction.slotLogits[index];
        }
    }
    if (slot > 0) {
        const auto type = number(
            *document, "Source " + std::to_string(slot) + " Type");
        if (type && std::lround(*type) == 0) {
            std::vector<std::pair<float, std::string>> choices;
            for (std::size_t index = 0;
                 index < prediction.assetLogits.size(); ++index) {
                const auto found = labels.assets.find(static_cast<int>(index));
                if (found != labels.assets.end()
                    && startsWith(found->second, "wavetable:"))
                    choices.emplace_back(
                        prediction.assetLogits[index], found->second);
            }
            std::sort(
                choices.begin(), choices.end(),
                [](const auto& left, const auto& right) {
                    return left.first > right.first;
                });
            const auto keep = prediction.assetLogits.empty()
                ? -std::numeric_limits<float>::infinity()
                : prediction.assetLogits.front();
            if (! choices.empty() && keep >= choices.front().first)
                return document;
            const auto root = win::knownFolder(win::KnownFolder::PublicDocuments);
            const auto assets = root.status.ok && !choices.empty()
                ? factoryAssetIds(root.path / "ROLI" / "Equator2" / "Factory Library", "wavetable")
                : std::unordered_map<std::string, std::string> {};
            for (const auto& choice : choices) {
                const auto asset = assets.find(choice.second.substr(10));
                if (asset == assets.end())
                    continue;
                const auto planned = preset::planWavetableChoice(
                    *document, static_cast<std::size_t>(slot),
                    asset->second, std::nullopt);
                const auto next = applyPlan(document, planned);
                if (next) {
                    document = next;
                    changes.push_back(
                        { "Source " + std::to_string(slot) + " Wavetable",
                          0.0, 0.0,
                          "The selected wavetable scores closer to the reference.",
                          false });
                    break;
                }
            }
        }
    }
    return document;
}

std::optional<std::vector<PrismMatchProposal>> propose(
    const std::vector<MatchClip>& clips,
    const std::vector<std::filesystem::path>& factoryPresets,
    const ModelLabels& labels,
    const PrismJointModel& model,
    const std::shared_ptr<const preset::PresetDocument>& current,
    const std::vector<std::string>& pinned,
    const std::function<bool()>& cancellation,
    std::string& error)
{
    try {
        if (! modelMatches(model, labels)) {
            error = "The PRISM match model checksum or size does not match its labels.";
            return std::nullopt;
        }
        const auto factoryIndex =
            indexPrismFactoryPresets(factoryPresets, cancellation);
        if (! factoryIndex || factoryIndex->empty()) {
            error = "PRISM cannot find an editable factory preset. Restore the factory library.";
            return std::nullopt;
        }
        if (Ort::GetVersionString() != "1.32.0") {
            error = "The PRISM ONNX Runtime version is incompatible.";
            return std::nullopt;
        }
        Ort::Env environment(
            ORT_LOGGING_LEVEL_WARNING, "solstice-prism-match");
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(2);
        options.SetInterOpNumThreads(1);
        options.SetExecutionMode(ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(
            GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
        options.DisableMemPattern();
        Ort::Session session(environment, model.onnx.c_str(), options);
        if (! modelContract(session, labels)) {
            error = "The PRISM match model tensor contract is incompatible.";
            return std::nullopt;
        }
        Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(
            OrtArenaAllocator, OrtMemTypeDefault);
        std::vector<float> ranks(
            static_cast<std::size_t>(labels.classes), 0.0F);
        for (const auto& clip : clips) {
            auto features = logMelFeatures(*clip.reference, labels);
            if (features.empty()) {
                error = "The PRISM match model input is invalid.";
                return std::nullopt;
            }
            const auto predicted =
                predictClass(
                    session, memory, labels, std::move(features),
                    0, true, cancellation);
            if (! predicted || predicted->classLogits.size() != ranks.size()) {
                error = "The PRISM match model returned invalid class logits.";
                return std::nullopt;
            }
            for (std::size_t index = 0; index < ranks.size(); ++index)
                ranks[index] += predicted->classLogits[index];
        }
        std::vector<std::pair<float, int>> ranked;
        ranked.reserve(ranks.size());
        for (std::size_t index = 0; index < ranks.size(); ++index) {
            if (labels.presets.find(static_cast<int>(index))
                != labels.presets.end())
                ranked.emplace_back(
                    ranks[index] / static_cast<float>(clips.size()),
                    static_cast<int>(index));
        }
        std::sort(
            ranked.begin(), ranked.end(),
            [](const auto& left, const auto& right) {
                return left.first > right.first;
            });
        std::vector<PrismMatchProposal> proposals;
        std::size_t starts = 0;
        for (const auto& row : ranked) {
            if (starts >= 4)
                break;
            const auto label = labels.presets.find(row.second);
            if (label == labels.presets.end())
                continue;
            const auto path = factoryIndex->find(lower(label->second.sha256));
            if (path == factoryIndex->end()) {
                continue;
            }
            auto document = readPreset(path->second, path->first);
            if (! document)
                continue;
            const auto pinnedDocument = pinned.empty()
                ? document
                : current ? pinDocument(*document, *current, pinned) : nullptr;
            if (! pinnedDocument)
                continue;
            document = pinnedDocument;
            ++starts;
            const auto originalIndex = proposals.size();
            proposals.push_back({
                document, {}, {}, path->second.stem().u8string(), row.second, true
            });
            ModelPrediction average;
            average.slotLogits.resize(7, 0.0F);
            average.assetLogits.resize(
                std::max_element(
                    labels.assets.begin(), labels.assets.end(),
                    [](const auto& left, const auto& right) {
                        return left.first < right.first;
                    })->first + 1,
                0.0F);
            average.edits.resize(labels.controls.size(), 0.0F);
            average.choices.resize(4 * 15, 0.0F);
            for (const auto& clip : clips) {
                auto features = logMelFeatures(*clip.reference, labels);
                const auto predicted = predictClass(
                    session, memory, labels, std::move(features),
                    row.second, false, cancellation);
                if (! predicted
                    || predicted->slotLogits.size() != average.slotLogits.size()
                    || predicted->assetLogits.size() != average.assetLogits.size()
                    || predicted->edits.size() != average.edits.size()
                    || predicted->choices.size() != average.choices.size()) {
                    error = "The PRISM match model returned an invalid prediction.";
                    return std::nullopt;
                }
                for (std::size_t index = 0;
                     index < average.slotLogits.size(); ++index)
                    average.slotLogits[index] += predicted->slotLogits[index];
                for (std::size_t index = 0;
                     index < average.assetLogits.size(); ++index)
                    average.assetLogits[index] += predicted->assetLogits[index];
                for (std::size_t index = 0;
                     index < average.edits.size(); ++index)
                    average.edits[index] += predicted->edits[index];
                for (std::size_t index = 0;
                     index < average.choices.size(); ++index)
                    average.choices[index] += predicted->choices[index];
            }
            const auto divisor = static_cast<float>(clips.size());
            for (auto& value : average.slotLogits)
                value /= divisor;
            for (auto& value : average.assetLogits)
                value /= divisor;
            for (auto& value : average.edits)
                value /= divisor;
            for (auto& value : average.choices)
                value /= divisor;
            std::vector<std::string> searchable;
            std::vector<PrismFieldChange> changes;
            auto predictedDocument = applyPrediction(
                document, labels, average, pinned, {}, searchable, changes);
            if (! predictedDocument)
                continue;
            proposals[originalIndex].searchFields = searchable;
            if (! pinned.empty() && current)
                predictedDocument = pinDocument(
                    *predictedDocument, *current, pinned);
            if (predictedDocument) {
                proposals.push_back(
                    { predictedDocument, searchable, changes,
                      path->second.stem().u8string(), row.second, false });
            }
        }
        if (proposals.empty()) {
            error = "PRISM cannot find an editable factory preset. Choose an Equator2 preset that Solstice can edit.";
            return std::nullopt;
        }
        return std::move(proposals);
    } catch (const Ort::Exception& exception) {
        error = std::string("The PRISM match model failed: ") + exception.what();
        return std::nullopt;
    }
}

PrismFieldMatchResult fieldResult(const PrismPairMatchResult& pair)
{
    PrismFieldMatchResult result;
    result.status = pair.status;
    result.error = pair.error;
    result.fieldId = pair.fieldId;
    result.startValue = pair.startValue;
    result.value = pair.value;
    result.changes = pair.changes;
    result.before = pair.before;
    result.after = pair.after;
    result.renders = pair.renders;
    result.candidateDocument = pair.candidateDocument;
    result.render = pair.render.front();
    result.startingDocument = pair.startingDocument;
    result.refinementIncomplete = pair.refinementIncomplete;
    return result;
}

} // namespace

std::optional<std::string> resolvePrismFactoryAsset(const std::filesystem::path& root,
                                                   const std::string& kind,
                                                   const std::string& digest)
{
    if ((kind != "wavetable" && kind != "sampler") || !hashText(digest))
        return std::nullopt;
    const auto assets = factoryAssetIds(root, kind);
    const auto found = assets.find(digest);
    return found == assets.end() ? std::nullopt : std::optional<std::string>(found->second);
}

std::optional<std::map<std::string, std::filesystem::path>>
indexPrismFactoryPresets(
    const std::vector<std::filesystem::path>& paths,
    const std::function<bool()>& cancelled)
{
    std::map<std::string, std::filesystem::path> index;
    for (const auto& path : paths) {
        if (stopped(cancelled))
            return std::nullopt;
        const auto digest = win::sha256File(path);
        if (digest.status.ok)
            index.emplace(lower(digest.sha256), path);
    }
    if (stopped(cancelled))
        return std::nullopt;
    return index;
}

std::optional<PrismJointModelProbeResult> probePrismJointModel(
    const PrismJointModel& model,
    const PrismRenderAudio& audio)
{
    const auto labels = parseLabels(model.labels);
    if (! labels)
        return std::nullopt;
    if (! modelMatches(model, *labels))
        return std::nullopt;
    auto features = logMelFeatures(audio, *labels);
    if (features.empty())
        return std::nullopt;
    try {
        if (Ort::GetVersionString() != "1.32.0")
            return std::nullopt;
        Ort::Env environment(
            ORT_LOGGING_LEVEL_WARNING, "solstice-prism-model-probe");
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(2);
        options.SetInterOpNumThreads(1);
        options.SetExecutionMode(ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(
            GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
        options.DisableMemPattern();
        Ort::Session session(environment, model.onnx.c_str(), options);
        if (! modelContract(session, *labels))
            return std::nullopt;
        Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(
            OrtArenaAllocator, OrtMemTypeDefault);
        const auto extracted = features;
        const auto predicted = predictClass(
            session, memory, *labels, std::move(features), 0, false, {});
        if (! predicted
            || predicted->classLogits.size()
                != static_cast<std::size_t>(labels->classes))
            return std::nullopt;
        return PrismJointModelProbeResult {
            extracted, predicted->classLogits
        };
    } catch (const Ort::Exception&) {
        return std::nullopt;
    }
}

std::optional<PrismFieldMatchResult> runPrismJointFieldMatch(
    const PrismFieldMatchRequest& request,
    const std::vector<std::filesystem::path>& factoryPresets,
    const PrismJointModel& model,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled,
    const PrismMatchProgress& progress)
{
    if (! model.error.empty()) {
        PrismFieldMatchResult failed;
        failed.status = PrismFieldMatchStatus::InvalidInput;
        failed.error = model.error;
        return failed;
    }
    const auto labels = parseLabels(model.labels);
    if (! labels || ! request.reference.ok()) {
        PrismFieldMatchResult failed;
        failed.status = PrismFieldMatchStatus::InvalidInput;
        failed.error = ! labels ? "The PRISM match model labels are invalid."
                                : "The PRISM match reference is invalid.";
        return failed;
    }
    PrismProposalMatchRequest search;
    search.document = request.document;
    search.clips[0] = { request.reference, request.notes };
    search.pinned = request.pinned;
    search.clipCount = 1;
    search.refinementGenerations = 150;
    std::vector<MatchClip> prepared;
    MatchClip clip;
    if (! prepareClip(search.clips[0], clip))
        return std::nullopt;
    prepared.push_back(std::move(clip));
    std::string error;
    const auto proposals = propose(
        prepared, factoryPresets, *labels, model,
        request.document, request.pinned, cancelled, error);
    if (! proposals) {
        if (stopped(cancelled))
            return std::nullopt;
        PrismFieldMatchResult failed;
        failed.status = PrismFieldMatchStatus::InvalidInput;
        failed.error = error.empty() ? "PRISM cannot find a usable factory preset." : error;
        return failed;
    }
    search.proposals = *proposals;
    return fieldResult(runPrismProposalMatch(
        search, renderer, current, cancelled, progress));
}

std::optional<PrismPairMatchResult> runPrismJointPairMatch(
    const PrismPairMatchRequest& request,
    const std::vector<std::filesystem::path>& factoryPresets,
    const PrismJointModel& model,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled,
    const PrismMatchProgress& progress)
{
    if (! model.error.empty())
        return failure(PrismFieldMatchStatus::InvalidInput, model.error);
    const auto labels = parseLabels(model.labels);
    if (! labels)
        return failure(PrismFieldMatchStatus::InvalidInput,
                       "The PRISM match model labels are invalid.");
    PrismProposalMatchRequest search;
    search.document = request.document;
    search.clips = request.clips;
    search.clipCount = 2;
    search.pinned = request.pinned;
    search.maximumRenders = 88;
    search.refinementGenerations = 150;
    std::vector<MatchClip> prepared;
    for (const auto& input : request.clips) {
        MatchClip clip;
        if (! prepareClip(input, clip))
            return std::nullopt;
        prepared.push_back(std::move(clip));
    }
    std::string error;
    const auto proposals = propose(
        prepared, factoryPresets, *labels, model,
        request.document, request.pinned, cancelled, error);
    if (! proposals) {
        if (stopped(cancelled))
            return std::nullopt;
        return failure(PrismFieldMatchStatus::InvalidInput,
                       error.empty() ? "PRISM cannot find a usable factory preset." : error);
    }
    search.proposals = *proposals;
    return runPrismProposalMatch(
        search, renderer, current, cancelled, progress);
}

} // namespace solstice::app
