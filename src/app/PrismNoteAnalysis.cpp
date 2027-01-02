#include "PrismNoteAnalysis.h"

#include "PrismDeFormer.h"
#include "SafeProcess.h"
#include "Win.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <wincred.h>
#else
#include <cstdlib>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace solstice::app {
namespace {

constexpr double kMaximumClipSeconds = 4.0;
struct NotePin
{
    const char* variant;
    const char* version;
    const char* hash;
    std::uint64_t bytes;
    std::uint64_t memoryLimit;
};

NotePin notePin(PrismNoteModel model)
{
    // During load, the worker holds the checkpoint and the CPU model at the same time.
    switch (model) {
    default:
        return { "large", "muscriptor-large-v1", "ac4eb6ea87dfc26b6ca6b954c6b967ab87ad4c7d08e078b25214f13ed051f397",
                 5465642136ULL, 24ULL << 30 };
    case PrismNoteModel::Medium:
        return { "medium", "muscriptor-medium-v1", "ac80adbdf85d87231735fd948af7013441c0afced316c4e9067fd5d8a7fb97ec",
                 1228144472ULL, 8ULL << 30 };
    case PrismNoteModel::Small:
        return { "small", "muscriptor-small-v1", "bbd482c786b895cf7d8f44185073d951adae2ebb8a66f82ca84cd1f84569549c",
                 411888600ULL, 4ULL << 30 };
    }
}

std::filesystem::path checkpoint(const PrismCache& cache, const NotePin& pin)
{
    return cache.path(std::filesystem::path("models") / (std::string("muscriptor-") + pin.variant) / "model.safetensors");
}

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

std::string textProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    return property.isString() ? property.toString().toStdString() : std::string {};
}

PrismNoteAnalysisResult failure(
    PrismNoteAnalysisStatus status, std::string error = {})
{
    return { status, std::move(error), {}, {}, {}, {}, {}, 0, false, {} };
}

bool validLeaf(std::string_view value)
{
    return ! value.empty() && value != "." && value != ".."
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos
        && value.find(':') == std::string_view::npos;
}

bool belowRoot(
    const std::filesystem::path& root, const std::filesystem::path& path)
{
    std::error_code error;
    const auto canonicalRoot = std::filesystem::weakly_canonical(root, error);
    if (error)
        return false;
    const auto canonicalPath = std::filesystem::canonical(path, error);
    if (error)
        return false;
    const auto relative = canonicalPath.lexically_relative(canonicalRoot);
    if (relative.empty() || relative.is_absolute())
        return false;
    return std::all_of(relative.begin(), relative.end(), [](const auto& part) {
        return part != L"..";
    });
}

std::string stemDigest(const std::filesystem::path& path)
{
    const auto digest = win::sha256File(path);
    return digest.status.ok ? digest.sha256 : std::string {};
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) {
                       return static_cast<char>(std::tolower(part));
                   });
    return value;
}

std::filesystem::path analysisPath(
    std::string_view sourceId,
    const PrismNoteAnalysisInput& input,
    const std::string& stemHash,
    const NotePin& pin)
{
    return std::filesystem::path("sources") / std::string(sourceId)
        / "analysis"
        / (std::to_string(input.clipStartFrame) + "-"
           + std::to_string(input.clipEndFrame))
        / (input.stemId + "-"
           + lower(stemHash).substr(0, 16) + "-"
           + std::string(pin.hash, 16) + "-" + pin.version + ".json");
}

std::optional<std::vector<PrismNote>> readCachedNotes(
    const PrismCache& cache,
    const std::filesystem::path& path,
    const std::string& stemHash,
    const NotePin& pin)
{
    const auto cached = cache.read(path);
    if (cached.error || ! cached.found)
        return std::nullopt;
    std::string text;
    text.reserve(cached.bytes.size());
    for (const auto part : cached.bytes)
        text.push_back(static_cast<char>(part));
    const auto value = juce::JSON::parse(
        juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    if (value.getDynamicObject() == nullptr
        || static_cast<int>(value["schemaVersion"]) != 1
        || textProperty(value, "analysisVersion") != pin.version
        || lower(textProperty(value, "stemSha256")) != lower(stemHash)
        || lower(textProperty(value, "modelSha256")) != pin.hash
        || textProperty(value, "provider") != "CPU")
        return std::nullopt;
    const auto* rows = value["notes"].getArray();
    if (rows == nullptr)
        return std::nullopt;

    std::vector<PrismNote> notes;
    notes.reserve(static_cast<std::size_t>(rows->size()));
    for (const auto& row : *rows) {
        if (row.getDynamicObject() == nullptr)
            return std::nullopt;
        PrismNote note {
            static_cast<double>(row["startSeconds"]),
            static_cast<double>(row["endSeconds"]),
            static_cast<int>(row["midiNote"]),
            static_cast<double>(row["frequencyHz"]),
            static_cast<float>(row["confidence"])
        };
        if (! std::isfinite(note.startSeconds)
            || ! std::isfinite(note.endSeconds)
            || ! std::isfinite(note.frequencyHz)
            || ! std::isfinite(note.confidence)
            || note.startSeconds < 0.0 || note.endSeconds <= note.startSeconds
            || note.endSeconds > kMaximumClipSeconds + 0.001
            || note.midiNote < 0 || note.midiNote > 127 || note.frequencyHz <= 0
            || note.confidence < 0.0F
            || note.confidence > 1.0F)
            return std::nullopt;
        notes.push_back(note);
    }
    return notes;
}

std::string cacheJson(
    const std::string& stemHash,
    const NotePin& pin,
    const std::vector<PrismNote>& notes)
{
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("schemaVersion", 1);
    object->setProperty(
        "analysisVersion", juce::String(pin.version));
    object->setProperty("stemSha256", juce::String(stemHash));
    object->setProperty("modelSha256", juce::String(pin.hash));
    object->setProperty("provider", "CPU");
    juce::Array<juce::var> rows;
    for (const auto& note : notes) {
        juce::DynamicObject::Ptr row = new juce::DynamicObject();
        row->setProperty("startSeconds", note.startSeconds);
        row->setProperty("endSeconds", note.endSeconds);
        row->setProperty("midiNote", note.midiNote);
        row->setProperty("frequencyHz", note.frequencyHz);
        row->setProperty("confidence", note.confidence);
        rows.add(juce::var(row));
    }
    object->setProperty("notes", rows);
    return juce::JSON::toString(juce::var(object), true).toStdString();
}

double frequency(std::size_t midiNote)
{
    return 440.0 * std::pow(
        2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
}

} // namespace

std::string prismNoteTerms(PrismNoteModel model)
{
    return std::string("https://huggingface.co/MuScriptor/muscriptor-") + notePin(model).variant;
}

#ifdef _WIN32
bool PrismTokenStore::present() const
{
    PCREDENTIALW record = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &record))
        return false;
    const bool present = record->CredentialBlobSize != 0;
    SecureZeroMemory(record->CredentialBlob, record->CredentialBlobSize);
    CredFree(record);
    return present;
}

bool PrismTokenStore::save(std::string_view token) const
{
    if (token.empty() || token.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE
        || !std::all_of(token.begin(), token.end(), [](unsigned char c) { return c > 32 && c < 127; }))
        return false;
    CREDENTIALW record {};
    record.Type = CRED_TYPE_GENERIC;
    record.TargetName = const_cast<wchar_t*>(target.c_str());
    record.Persist = CRED_PERSIST_LOCAL_MACHINE;
    record.CredentialBlobSize = static_cast<DWORD>(token.size());
    record.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(token.data()));
    return CredWriteW(&record, 0) != FALSE;
}

bool PrismTokenStore::remove() const
{
    return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
#else
namespace {
std::filesystem::path linuxTokenFile()
{
    const auto local = win::knownFolder(win::KnownFolder::LocalAppData);
    return local.status.ok ? local.path / "Solstice" / "prism" / "hf-token" : std::filesystem::path {};
}

bool fileHasToken(const std::filesystem::path& path)
{
    if (path.empty())
        return false;
    std::ifstream in(path);
    std::string value;
    if (!std::getline(in, value))
        return false;
    return value.find_first_not_of(" \t\r\n") != std::string::npos;
}
} // namespace

bool PrismTokenStore::present() const
{
    if (fileHasToken(linuxTokenFile()))
        return true;
    if (const char* env = std::getenv("HF_TOKEN"); env != nullptr && *env != '\0')
        return true;
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0')
        return fileHasToken(std::filesystem::path(home) / ".cache" / "huggingface" / "token");
    return false;
}

bool PrismTokenStore::save(std::string_view token) const
{
    if (token.empty() || token.size() > 4096
        || !std::all_of(token.begin(), token.end(), [](unsigned char c) { return c > 32 && c < 127; }))
        return false;
    const auto file = linuxTokenFile();
    if (file.empty())
        return false;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec)
        return false;
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(token.data(), static_cast<std::streamsize>(token.size()));
    out.close();
    return out.good() && ::chmod(file.c_str(), 0600) == 0;
}

bool PrismTokenStore::remove() const
{
    const auto file = linuxTokenFile();
    if (file.empty())
        return true;
    return ::unlink(file.c_str()) == 0 || errno == ENOENT;
}
#endif

bool PrismTokenStore::needed(const PrismCache& cache, PrismNoteModel model) const
{
    // Leave the full hash check to the worker, not the message thread.
    std::error_code error;
    const auto pin = notePin(model);
    return std::filesystem::file_size(checkpoint(cache, pin), error) != pin.bytes && !present();
}

PrismNoteAnalysisResult analyzePrismStem(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    std::string_view sourceId,
    const PrismNoteAnalysisInput& input,
    const std::function<bool()>& cancellation,
    PrismModelDownload download)
{
    if (cancelled(cancellation))
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (! validLeaf(sourceId)
        || ! validLeaf(input.stemId)
        || input.clipStartFrame >= input.clipEndFrame
        || cache.root().empty()
        || ! belowRoot(
            cache.path(std::filesystem::path("sources") / std::string(sourceId)),
            input.stemPath))
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem is invalid.");
    const auto stemHash = stemDigest(input.stemPath);
    if (stemHash.empty())
        return failure(
            PrismNoteAnalysisStatus::IoError,
            "The selected PRISM stem cannot be hashed.");
    const auto pin = notePin(input.model);
    const auto weights = checkpoint(cache, pin);
    const auto relative = analysisPath(
        sourceId, input, stemHash, pin);
    const auto cached = readCachedNotes(
        cache, relative, stemHash, pin);
    if (cached) {
        return {
            PrismNoteAnalysisStatus::Ready,
            {},
            weights,
            cache.path(relative),
            stemHash,
            pin.hash,
            "CPU",
            0,
            true,
            *cached
        };
    }
    if (const auto existing = cache.read(relative);
        existing.error || existing.found) {
        return failure(
            PrismNoteAnalysisStatus::IoError,
            "The cached PRISM note analysis is invalid.");
    }

    juce::File stemFile(input.stemPath.wstring().c_str());
    std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(
            stemFile.createInputStream().release(), true));
    if (reader == nullptr || reader->sampleRate < 8000.0 || reader->sampleRate > 384000.0
        || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples <= 0
        || reader->lengthInSamples > kMaximumClipSeconds * reader->sampleRate + 2) {
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "Select up to four seconds of mono or stereo WAV audio.");
    }
    const auto duration = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    constexpr auto needToken = "Accept the selected MuScriptor license and save a Hugging Face read token in Settings.";
    if (download == PrismModelDownload::Allowed && PrismTokenStore{}.needed(cache, input.model))
        return failure(PrismNoteAnalysisStatus::ModelUnavailable, needToken);
    const auto runtime = ensurePrismNoteRuntime(cache, manifestPath, cancellation, download, input.progress);
    if (runtime.status == PrismSeparationStatus::Cancelled || cancelled(cancellation))
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (runtime.status != PrismSeparationStatus::Ready)
        return failure(PrismNoteAnalysisStatus::ModelUnavailable, runtime.error);

    win::ProcessRequest request;
#ifdef _WIN32
    request.executable = runtime.modelPath / "python" / "python.exe";
    request.arguments = { L"-I", L"-B", (manifestPath.parent_path() / "muscriptor_worker.py").wstring(),
                          weights.wstring(), input.stemPath.wstring(),
                          download == PrismModelDownload::Allowed ? L"download" : L"offline",
                          juce::String(pin.variant).toWideCharPointer() };
#else
    request.executable = runtime.modelPath / "python" / "python3";
    request.arguments = { L"-B", (manifestPath.parent_path() / "muscriptor_worker.py").wstring(),
                          weights.wstring(), input.stemPath.wstring(),
                          download == PrismModelDownload::Allowed ? L"download" : L"offline",
                          juce::String(pin.variant).toWideCharPointer() };
#endif
    request.belowNormalPriority = true;
    request.memoryLimitBytes = pin.memoryLimit;
    request.timeout = std::chrono::minutes(60);
    if (input.progress) {
        const auto variant = juce::String(pin.variant);
        const auto model = "MuScriptor " + (variant.substring(0, 1).toUpperCase() + variant.substring(1)).toStdString();
        input.progress({ "Checking " + model });
        request.onLine = [&, model](std::string_view line) {
            if (line == "PRISM verify")
                input.progress({ "Verifying " + model });
            else if (line == "PRISM infer")
                input.progress({ "Finding notes in " + juce::String(input.stemId).toUpperCase().toStdString() + " with " + model });
            else if (const auto bytes = prismTransferLine(line); bytes && bytes->total == pin.bytes)
                input.progress({ "Downloading " + model, -1.0, bytes });
        };
    }
    const auto start = std::chrono::steady_clock::now();
    const auto result = win::runProcess(request, cancellation);
    const auto elapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count());
    if (result.status == win::ProcessStatus::Cancelled || cancelled(cancellation))
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (result.status == win::ProcessStatus::Completed && result.exitCode == 2)
        return failure(PrismNoteAnalysisStatus::ModelUnavailable, needToken);
    if (result.status == win::ProcessStatus::Completed && result.exitCode == 3)
        return failure(PrismNoteAnalysisStatus::ModelUnavailable,
                       "PRISM needs the selected MuScriptor weights. Connect to the network and retry.");
    if (result.status == win::ProcessStatus::Completed
        && (result.exitCode == 4 || result.exitCode == 0xc0000017 || result.exitCode == 0xc000012d))
        return failure(PrismNoteAnalysisStatus::RuntimeError,
                       "MuScriptor ran out of memory. Close other apps or select a smaller note model in Settings.");
    if (result.status != win::ProcessStatus::Completed || result.exitCode != 0)
        return failure(PrismNoteAnalysisStatus::RuntimeError, "MuScriptor stopped. Select the stem again.");

    const auto data = juce::JSON::parse(juce::String::fromUTF8(result.output.c_str()));
    const auto* rows = data.getArray();
    if (!rows)
        return failure(PrismNoteAnalysisStatus::RuntimeError, "MuScriptor returned invalid notes.");
    std::vector<PrismNote> notes;
    for (const auto& row : *rows) {
        if (!row.isArray() || row.size() != 3 || !row[0].isDouble() || !row[1].isDouble() || !row[2].isInt())
            return failure(PrismNoteAnalysisStatus::RuntimeError, "MuScriptor returned an invalid note.");
        const double onset = row[0], end = row[1];
        const int midi = row[2];
        if (!(0.0 <= onset && onset < end && end <= duration + 1.0e-6) || midi < 0 || midi > 127)
            return failure(PrismNoteAnalysisStatus::RuntimeError, "MuScriptor returned a note outside the clip.");
        notes.push_back({ onset, end, midi, frequency(static_cast<std::size_t>(midi)), 0.4F });
    }
    if (stemDigest(input.stemPath) != stemHash)
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem changed during note analysis.");
    const auto serialized = cacheJson(
        stemHash, pin, notes);
    const auto written = cache.publish(
        relative, serialized, cancellation);
    if (written.state == PrismCacheWrite::Cancelled)
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (written.state != PrismCacheWrite::Published
        && written.state != PrismCacheWrite::Existing)
        return failure(PrismNoteAnalysisStatus::IoError, written.error);
    if (written.state == PrismCacheWrite::Existing) {
        const auto raced = readCachedNotes(
            cache, relative, stemHash, pin);
        if (! raced)
            return failure(
                PrismNoteAnalysisStatus::IoError,
                "The published PRISM note analysis is invalid.");
        notes = *raced;
    }
    return {
        PrismNoteAnalysisStatus::Ready,
        {},
        weights,
        written.path,
        stemHash,
        pin.hash,
        "CPU",
        elapsed,
        written.state == PrismCacheWrite::Existing,
        std::move(notes)
    };
}

} // namespace solstice::app
