#include "PrismSeparation.h"
#include "PrismSeparationOutput.h"

#include "Win.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <windows.h>
#include <winhttp.h>

namespace solstice::app {
namespace {

constexpr int kReadBlockFrames = 4096;
constexpr std::uintmax_t kMaximumManifestBytes = 64 * 1024;
constexpr std::uint64_t kExpectedModelBytes = 136428532;
constexpr std::uint64_t kModelSamples = 343980;
constexpr int kModelSampleRate = 44100;
constexpr std::array<std::string_view, 6> kStemNames {
    "drums", "bass", "other", "vocals", "guitar", "piano"
};

struct ModelPin
{
    std::string id;
    std::string version;
    std::string fileName;
    std::string url;
    std::string sha256;
    std::uint64_t sizeBytes = 0;
    std::string inputName;
    std::string outputName;
};

class BufferAudioSource final : public juce::AudioSource
{
public:
    explicit BufferAudioSource(const juce::AudioBuffer<float>& input)
        : input_(input)
    {
    }

    void prepareToPlay(int, double) override {}
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        const auto available = position_ < input_.getNumSamples()
            ? std::min(
                info.numSamples, input_.getNumSamples() - position_)
            : 0;
        for (int channel = 0; channel < 2; ++channel) {
            if (available > 0)
                info.buffer->copyFrom(
                    channel, info.startSample, input_,
                    channel, position_, available);
            if (available < info.numSamples)
                info.buffer->clear(
                    channel, info.startSample + available,
                    info.numSamples - available);
        }
        position_ += available;
    }

private:
    const juce::AudioBuffer<float>& input_;
    int position_ = 0;
};

std::optional<std::string> readManifest(const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaximumManifestBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return stream ? std::optional<std::string>(std::move(bytes)) : std::nullopt;
}

std::string textProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    return property.isString() ? property.toString().toStdString() : std::string {};
}

bool validDigest(std::string_view digest)
{
    return digest.size() == 64
        && std::all_of(digest.begin(), digest.end(), [](const char value) {
            return (value >= '0' && value <= '9')
                || (value >= 'A' && value <= 'F')
                || (value >= 'a' && value <= 'f');
        });
}

bool validLeaf(std::string_view value)
{
    return ! value.empty() && value != "." && value != ".."
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos
        && value.find(':') == std::string_view::npos;
}

std::optional<ModelPin> parseModelPin(const std::filesystem::path& path)
{
    const auto bytes = readManifest(path);
    if (! bytes)
        return std::nullopt;
    const auto value = juce::JSON::parse(
        juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
    if (value.getDynamicObject() == nullptr
        || ! value["schemaVersion"].isInt()
        || static_cast<int>(value["schemaVersion"]) != 1
        || (! value["sizeBytes"].isInt() && ! value["sizeBytes"].isInt64())
        || ! value["samples"].isInt()
        || ! value["sampleRate"].isInt()
        || static_cast<int>(value["samples"]) != kModelSamples
        || static_cast<int>(value["sampleRate"]) != kModelSampleRate
        || textProperty(value, "license") != "MIT")
        return std::nullopt;

    const auto* stems = value["stems"].getArray();
    if (stems == nullptr || stems->size() != static_cast<int>(kStemNames.size()))
        return std::nullopt;
    for (std::size_t index = 0; index < kStemNames.size(); ++index) {
        if (! (*stems)[static_cast<int>(index)].isString()
            || (*stems)[static_cast<int>(index)].toString().toStdString()
                != kStemNames[index])
            return std::nullopt;
    }

    ModelPin pin {
        textProperty(value, "id"),
        textProperty(value, "version"),
        textProperty(value, "fileName"),
        textProperty(value, "url"),
        textProperty(value, "sha256"),
        static_cast<std::uint64_t>(static_cast<juce::int64>(value["sizeBytes"])),
        textProperty(value, "inputName"),
        textProperty(value, "outputName")
    };
    if (pin.id != "htdemucs-6s-fp16weights"
        || pin.version != "49df9b6989cf2150840ea65b0bef77a2e471b678"
        || pin.fileName != "htdemucs_6s_fp16weights.onnx"
        || pin.url != "https://huggingface.co/StemSplitio/htdemucs-6s-onnx/"
                      "resolve/49df9b6989cf2150840ea65b0bef77a2e471b678/"
                      "htdemucs_6s_fp16weights.onnx"
        || ! validDigest(pin.sha256)
        || pin.sha256 != "7ce55792e2231c93fbf92de95f5fd5b3a5e6c89f7db690dfd693e8f1dce56869"
        || pin.sizeBytes != kExpectedModelBytes
        || ! validLeaf(pin.id) || ! validLeaf(pin.version)
        || ! validLeaf(pin.fileName)
        || pin.inputName != "mix" || pin.outputName != "stems"
        || textProperty(value, "licenseUrl").rfind("https://", 0) != 0
        || textProperty(value, "sourceUrl").rfind("https://", 0) != 0)
        return std::nullopt;
    return pin;
}

std::filesystem::path modelPath(const PrismCache& cache, const ModelPin& pin)
{
    return cache.root() / "models" / pin.id / pin.version / pin.fileName;
}

std::filesystem::path temporaryPath(const std::filesystem::path& target)
{
    return target.parent_path()
        / (target.filename().u8string() + ".partial");
}

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

std::string upperDigest(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) {
                       return static_cast<char>(std::toupper(part));
                   });
    return value;
}

bool verifiedModel(const ModelPin& pin, const std::filesystem::path& path)
{
    std::error_code error;
    if (! std::filesystem::is_regular_file(path, error)
        || error
        || std::filesystem::file_size(path, error) != pin.sizeBytes
        || error)
        return false;
    const auto digest = win::sha256File(path);
    return digest.status.ok && digest.sha256 == upperDigest(pin.sha256);
}

bool downloadModel(
    const ModelPin& pin,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    std::string& errorText)
{
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    std::array<wchar_t, 256> host {};
    std::array<wchar_t, 8192> path {};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    const juce::String urlText(pin.url);
    if (! WinHttpCrackUrl(urlText.toWideCharPointer(), 0, 0, &parts)
        || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        errorText = "The PRISM separation model URL is invalid.";
        return false;
    }

    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> session(
            WinHttpOpen(
                L"Solstice PRISM", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
            &WinHttpCloseHandle);
    if (! session) {
        errorText = "The PRISM model HTTPS session cannot start ("
            + std::to_string(GetLastError()) + ").";
        return false;
    }
    WinHttpSetTimeouts(session.get(), 30000, 30000, 30000, 30000);
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> connection(
            WinHttpConnect(session.get(), parts.lpszHostName, parts.nPort, 0),
            &WinHttpCloseHandle);
    if (! connection) {
        errorText = "The PRISM model host cannot be reached ("
            + std::to_string(GetLastError()) + ").";
        return false;
    }
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> request(
            WinHttpOpenRequest(
                connection.get(), L"GET", parts.lpszUrlPath, nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                WINHTTP_FLAG_SECURE),
            &WinHttpCloseHandle);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    if (! request
        || ! WinHttpSetOption(
            request.get(), WINHTTP_OPTION_REDIRECT_POLICY,
            &redirectPolicy, sizeof(redirectPolicy))
        || ! WinHttpSendRequest(
            request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || ! WinHttpReceiveResponse(request.get(), nullptr)) {
        errorText = "The PRISM model request cannot complete ("
            + std::to_string(GetLastError()) + ").";
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (! WinHttpQueryHeaders(
            request.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
            WINHTTP_NO_HEADER_INDEX)
        || status != 200) {
        errorText = status == 0
            ? "The PRISM model HTTP status cannot be read."
            : "The PRISM model server returned HTTP "
                + std::to_string(status) + ".";
        return false;
    }

    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        errorText = "The PRISM model cache directory cannot be created: "
            + error.message();
        return false;
    }
    std::filesystem::remove(target, error);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (! output) {
        errorText = "The staged PRISM model file cannot be created.";
        return false;
    }

    std::array<std::byte, 256 * 1024> buffer {};
    std::uint64_t written = 0;
    for (;;) {
        if (cancelled(cancellation)) {
            output.close();
            std::filesystem::remove(target, error);
            return false;
        }
        DWORD available = 0;
        if (! WinHttpQueryDataAvailable(request.get(), &available)) {
            errorText = "The PRISM model response cannot be read ("
                + std::to_string(GetLastError()) + ").";
            return false;
        }
        if (available == 0)
            break;
        if (written + available > pin.sizeBytes)
            return false;
        DWORD read = 0;
        if (! WinHttpReadData(
                request.get(), buffer.data(),
                static_cast<DWORD>(std::min<std::size_t>(
                    available, buffer.size())), &read)
            || read == 0) {
            errorText = "A PRISM model download block cannot be read ("
                + std::to_string(GetLastError()) + ").";
            return false;
        }
        output.write(
            reinterpret_cast<const char*>(buffer.data()),
            static_cast<std::streamsize>(read));
        if (! output) {
            errorText = "The staged PRISM model file cannot be written.";
            return false;
        }
        written += read;
    }
    output.close();
    if (! output.good() || written != pin.sizeBytes) {
        errorText = "The PRISM model download is incomplete.";
        return false;
    }
    return true;
}

PrismSeparationResult failure(
    PrismSeparationStatus status, std::string error = {})
{
    return { status, std::move(error), {}, {} };
}

// Polls the job cancellation on a helper thread while one inference call runs.
class TerminateOnCancel final
{
public:
    TerminateOnCancel(Ort::RunOptions& run, const std::function<bool()>& cancellation)
    {
        if (! cancellation)
            return;
        thread_ = std::thread([this, &run, &cancellation] {
            std::unique_lock lock(mutex_);
            while (! done_) {
                if (cancellation()) {
                    run.SetTerminate();
                    terminated_ = true;
                    return;
                }
                wake_.wait_for(lock, std::chrono::milliseconds(10));
            }
        });
    }

    ~TerminateOnCancel() { stop(); }

    TerminateOnCancel(const TerminateOnCancel&) = delete;
    TerminateOnCancel& operator=(const TerminateOnCancel&) = delete;

    // Ends the watcher. Returns true if the job was cancelled before the end.
    bool stop()
    {
        {
            const std::lock_guard lock(mutex_);
            done_ = true;
        }
        wake_.notify_all();
        if (thread_.joinable())
            thread_.join();
        return terminated_;
    }

private:
    std::mutex mutex_;
    std::condition_variable wake_;
    bool done_ = false;
    bool terminated_ = false;
    std::thread thread_;
};

juce::AudioBuffer<float> restoreRate(
    const juce::AudioBuffer<float>& modelStem,
    double sourceSampleRate)
{
    BufferAudioSource source(modelStem);
    juce::ResamplingAudioSource resampler(&source, false, 2);
    resampler.setResamplingRatio(kModelSampleRate / sourceSampleRate);
    resampler.prepareToPlay(kReadBlockFrames, sourceSampleRate);
    const auto outputFrames = static_cast<int>(std::ceil(
        static_cast<long double>(modelStem.getNumSamples())
        * sourceSampleRate / kModelSampleRate));
    juce::AudioBuffer<float> output(2, outputFrames);
    int position = 0;
    while (position < outputFrames) {
        const auto count = std::min(kReadBlockFrames, outputFrames - position);
        juce::AudioSourceChannelInfo block(&output, position, count);
        resampler.getNextAudioBlock(block);
        position += count;
    }
    resampler.releaseResources();
    return output;
}

std::string wavBytes(
    const juce::AudioBuffer<float>& source,
    double sampleRate,
    std::uint32_t channelCount,
    std::uint64_t firstFrame,
    std::uint64_t frameCount)
{
    constexpr std::uint16_t kBitsPerSample = 32;
    const auto blockAlign = static_cast<std::uint16_t>(
        channelCount * kBitsPerSample / 8);
    const auto dataBytes =
        static_cast<std::uint64_t>(frameCount) * blockAlign;
    if (dataBytes > std::numeric_limits<std::uint32_t>::max()
        || firstFrame + frameCount > static_cast<std::uint64_t>(
            source.getNumSamples()))
        return {};

    const auto integerSampleRate = static_cast<std::uint32_t>(
        std::llround(sampleRate));
    std::string bytes;
    bytes.reserve(56 + static_cast<std::size_t>(dataBytes));
    auto append16 = [&bytes](std::uint16_t value) {
        bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    auto append32 = [&bytes](std::uint32_t value) {
        bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    bytes.append("RIFF", 4);
    append32(48 + static_cast<std::uint32_t>(dataBytes));
    bytes.append("WAVEfmt ", 8);
    append32(18);
    append16(3);
    append16(static_cast<std::uint16_t>(channelCount));
    append32(integerSampleRate);
    append32(integerSampleRate * blockAlign);
    append16(blockAlign);
    append16(kBitsPerSample);
    append16(0);
    bytes.append("fact", 4);
    append32(4);
    append32(static_cast<std::uint32_t>(frameCount));
    bytes.append("data", 4);
    append32(static_cast<std::uint32_t>(dataBytes));
    for (std::uint64_t frame = 0; frame < frameCount; ++frame) {
        const auto index = static_cast<int>(firstFrame + frame);
        const float mono =
            (source.getSample(0, index) + source.getSample(1, index)) * 0.5F;
        for (std::uint32_t channel = 0; channel < channelCount; ++channel) {
            const auto sample =
                channelCount == 1 ? mono : source.getSample(static_cast<int>(channel), index);
            bytes.append(
                reinterpret_cast<const char*>(&sample), sizeof(sample));
        }
    }
    return bytes;
}

std::filesystem::path relativeStemPath(
    std::string_view sourceId,
    const PrismSeparationClip& clip,
    std::string_view modelSha256,
    std::string_view stem)
{
    return std::filesystem::path("sources") / std::string(sourceId)
        / "clips"
        / (std::to_string(clip.startFrame) + "-"
           + std::to_string(clip.endFrame) + "-"
           + std::string(modelSha256.substr(0, 12)) + "-" + std::string(prismSeparationRecipe))
        / (std::string(stem) + ".wav");
}

std::filesystem::path completedPath(
    const std::filesystem::path& firstStem)
{
    return firstStem.parent_path() / "complete.json";
}

std::vector<std::filesystem::path> absolutePaths(
    const PrismCache& cache,
    const std::vector<std::filesystem::path>& relative)
{
    std::vector<std::filesystem::path> absolute;
    for (const auto& path : relative)
        absolute.push_back(cache.root() / path);
    return absolute;
}

// Reads only the WAV header of one cached stem. It must have the format that wavBytes writes for this clip.
bool stemMatches(const std::filesystem::path& path, const PrismSeparationInput& input, std::uint64_t frames)
{
    std::error_code error;
    if (! std::filesystem::is_regular_file(path, error) || error)
        return false;
    auto stream = juce::File(path.wstring().c_str()).createInputStream();
    if (stream == nullptr)
        return false;
    const std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(stream.release(), true));
    return reader != nullptr
        && reader->sampleRate == static_cast<double>(std::llround(input.sourceSampleRate))
        && reader->numChannels == 2
        && reader->lengthInSamples == static_cast<juce::int64>(frames)
        && reader->bitsPerSample == 32 && reader->usesFloatingPointData;
}

std::string outputMetadata(
    std::string_view modelSha256,
    const PrismSeparationInput& input,
    const PrismSeparationClip& clip)
{
    return "{\"model\":\"" + std::string(modelSha256)
        + "\",\"start\":" + std::to_string(clip.startFrame)
        + ",\"end\":" + std::to_string(clip.endFrame)
        + ",\"sampleRate\":" + std::to_string(input.sourceSampleRate)
        + ",\"frames\":"
        + std::to_string(input.sourceClipEndFrame - input.sourceClipStartFrame)
        + "}";
}

} // namespace

std::string prismStemDisplayName(std::string_view id)
{
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> names { {
        { "ac_guitar", "Acoustic guitar" },
        { "e_guitar", "Electric guitar" },
        { "pitched_perc", "Pitched percussion" },
        { "sfx", "Effects" },
    } };
    for (const auto& [key, name] : names)
        if (key == id)
            return std::string(name);
    std::string name(id);
    if (! name.empty())
        name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    return name;
}

std::string prismSeparationModelId(const std::filesystem::path& manifestPath)
{
    const auto pin = parseModelPin(manifestPath);
    if (! pin)
        return {};
    std::string id = pin->sha256;
    std::transform(id.begin(), id.end(), id.begin(), [](const unsigned char part) {
        return static_cast<char>(std::tolower(part));
    });
    return id;
}

PrismSeparationResult ensurePrismSeparationModel(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation,
    PrismModelDownload download)
{
    if (cancelled(cancellation))
        return failure(PrismSeparationStatus::Cancelled);
    const auto pin = parseModelPin(manifestPath);
    if (! pin)
        return failure(
            PrismSeparationStatus::InvalidManifest,
            "The PRISM separation model manifest is invalid.");
    const auto target = modelPath(cache, *pin);
    if (verifiedModel(*pin, target))
        return { PrismSeparationStatus::Ready, {}, target, {} };
    if (download == PrismModelDownload::Refused)
        return failure(
            PrismSeparationStatus::ModelUnavailable,
            "The PRISM separation model is not in the cache, and the download is refused.");

    const auto staged = temporaryPath(target);
    std::error_code error;
    std::filesystem::remove(target, error);
    std::string downloadError;
    if (! downloadModel(*pin, staged, cancellation, downloadError)) {
        error.clear();
        std::filesystem::remove(staged, error);
        return failure(
            cancelled(cancellation)
                ? PrismSeparationStatus::Cancelled
                : PrismSeparationStatus::ModelUnavailable,
            cancelled(cancellation)
                ? std::string {}
                : downloadError);
    }
    if (cancelled(cancellation)) {
        error.clear();
        std::filesystem::remove(staged, error);
        return failure(PrismSeparationStatus::Cancelled);
    }
    if (! verifiedModel(*pin, staged)) {
        std::error_code cleanupError;
        std::filesystem::remove(staged, cleanupError);
        return failure(
            PrismSeparationStatus::ModelHashMismatch,
            "The PRISM separation model checksum does not match the manifest.");
    }
    std::filesystem::create_directories(target.parent_path(), error);
    if (error)
        return failure(PrismSeparationStatus::IoError, error.message());
    std::filesystem::rename(staged, target, error);
    if (error) {
        if (error == std::errc::file_exists && verifiedModel(*pin, target)) {
            std::filesystem::remove(staged, error);
            return { PrismSeparationStatus::Ready, {}, target, {} };
        }
        return failure(
            PrismSeparationStatus::IoError,
            "The verified PRISM separation model cannot be activated.");
    }
    return { PrismSeparationStatus::Ready, {}, target, {} };
}

PrismSeparationResult separatePrismClipWith(
    PrismCache& cache,
    std::string_view modelSha256,
    const std::vector<std::string>& stemIds,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const PrismModelPreparation& prepare,
    const PrismClipInference& infer,
    const std::function<bool()>& cancellation)
{
    const auto validId = [](const std::string& id) {
        return ! id.empty() && std::all_of(id.begin(), id.end(), [](const char part) {
            return (part >= 'a' && part <= 'z') || (part >= '0' && part <= '9') || part == '_';
        });
    };
    if (! validDigest(modelSha256) || ! prepare || ! infer || stemIds.empty()
        || ! std::all_of(stemIds.begin(), stemIds.end(), validId))
        return failure(
            PrismSeparationStatus::InvalidManifest,
            "The PRISM separation model is invalid.");

    auto prepared = preparePrismSeparationInput(
        cache, sourceId, clip, cancellation);
    if (prepared.status == PrismSeparationInputStatus::Cancelled)
        return failure(PrismSeparationStatus::Cancelled);
    if (prepared.status == PrismSeparationInputStatus::InvalidInput)
        return failure(PrismSeparationStatus::InvalidInput, prepared.error);
    if (prepared.status != PrismSeparationInputStatus::Ready || ! prepared.input)
        return failure(PrismSeparationStatus::IoError, prepared.error);
    const auto& input = *prepared.input;

    std::vector<std::filesystem::path> outputs;
    for (const auto& id : stemIds)
        outputs.push_back(relativeStemPath(sourceId, clip, modelSha256, id));
    const auto completed = completedPath(outputs.front());
    const auto metadata = outputMetadata(modelSha256, input, clip);
    // A complete entry needs no model, so it returns before the model is hashed, loaded, or downloaded.
    const auto existing = cache.read(completed);
    if (existing.error)
        return failure(PrismSeparationStatus::IoError, "The saved stems of this clip cannot be read.");
    if (existing.found) {
        const bool exact = existing.bytes.size() == metadata.size()
            && std::equal(metadata.begin(), metadata.end(), existing.bytes.begin(),
                          [](const char expected, const std::byte actual) {
                              return static_cast<unsigned char>(expected) == std::to_integer<unsigned char>(actual);
                          });
        const auto frames = input.sourceClipEndFrame - input.sourceClipStartFrame;
        const bool allFound = exact
            && std::all_of(
                outputs.begin(), outputs.end(), [&](const auto& path) {
                    return stemMatches(cache.root() / path, input, frames);
                });
        if (! exact || ! allFound)
            return failure(
                PrismSeparationStatus::InvalidInput,
                "The saved stems of this clip are incomplete or changed. Solstice keeps them as they are.");
        return { PrismSeparationStatus::Ready, {}, {}, absolutePaths(cache, outputs) };
    }

    const auto model = prepare(cancellation);
    if (model.status != PrismSeparationStatus::Ready)
        return model;
    std::vector<juce::AudioBuffer<float>> stemBuffers(stemIds.size());
    const auto inferred = infer(model.modelPath, input, stemBuffers, cancellation);
    if (inferred.status != PrismSeparationStatus::Ready)
        return inferred;
    if (stemBuffers.size() != stemIds.size())
        return failure(
            PrismSeparationStatus::RuntimeError,
            "The separation model returned an unexpected number of stems.");
    for (const auto& stem : stemBuffers)
        if (stem.getNumChannels() != 2 || stem.getNumSamples() != input.audio.getNumSamples())
            return failure(
                PrismSeparationStatus::RuntimeError,
                "The separation model returned stems of an unexpected size.");

    if (cancelled(cancellation))
        return failure(PrismSeparationStatus::Cancelled);

    const auto expectedFrames =
        input.sourceClipEndFrame - input.sourceClipStartFrame;
    const auto sourceOffset =
        input.sourceClipStartFrame - input.sourceReadStartFrame;
    const auto output = publishPrismSeparationOutput(
        cache, outputs, completed, metadata,
        [&](std::size_t stem) {
            const auto restored = restoreRate(
                stemBuffers[stem], input.sourceSampleRate);
            return wavBytes(
                restored, input.sourceSampleRate, 2,
                sourceOffset, expectedFrames);
        },
        cancellation);
    if (output.status == PrismSeparationOutputStatus::Cancelled)
        return failure(PrismSeparationStatus::Cancelled);
    if (output.status != PrismSeparationOutputStatus::Ready)
        return failure(PrismSeparationStatus::IoError, output.error);
    return { PrismSeparationStatus::Ready, {}, model.modelPath,
             absolutePaths(cache, outputs) };
}

PrismSeparationResult separatePrismClip(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation,
    PrismModelDownload download)
{
    auto pin = parseModelPin(manifestPath);
    if (! pin)
        return failure(
            PrismSeparationStatus::InvalidManifest,
            "The PRISM separation model manifest is invalid.");
    const auto prepare = [&](const std::function<bool()>& cancel) {
        return ensurePrismSeparationModel(cache, manifestPath, cancel, download);
    };
    const auto infer = [&](const std::filesystem::path& modelFile, const PrismSeparationInput& input,
                           std::vector<juce::AudioBuffer<float>>& stemBuffers,
                           const std::function<bool()>& cancel) -> PrismSeparationResult {
        if (input.audio.getNumSamples() > static_cast<int>(kModelSamples))
            return failure(
                PrismSeparationStatus::InvalidInput,
                "The prepared PRISM clip is longer than one HTDemucs window.");
        std::vector<float> mixInput(
            2 * static_cast<std::size_t>(kModelSamples), 0.0F);
        for (int channel = 0; channel < 2; ++channel) {
            std::copy_n(
                input.audio.getReadPointer(channel),
                input.audio.getNumSamples(),
                mixInput.begin()
                    + static_cast<std::size_t>(channel * kModelSamples));
        }
        try {
            if (Ort::GetVersionString() != "1.32.0")
                return failure(
                    PrismSeparationStatus::RuntimeError,
                    "The loaded ONNX Runtime version does not match the pinned runtime.");
            Ort::Env environment(
                ORT_LOGGING_LEVEL_WARNING, "solstice-prism-separation");
            Ort::SessionOptions options;
            options.SetIntraOpNumThreads(std::min(
                2u, std::max(1u, std::thread::hardware_concurrency())));
            options.SetExecutionMode(ORT_SEQUENTIAL);
            options.SetGraphOptimizationLevel(
                GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
            options.DisableMemPattern();
            Ort::Session session(
                environment, modelFile.c_str(), options);
            if (cancelled(cancel))
                return failure(PrismSeparationStatus::Cancelled);
            Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(
                OrtArenaAllocator, OrtMemTypeDefault);
            const std::array<std::int64_t, 3> dimensions {
                1, 2, static_cast<std::int64_t>(kModelSamples)
            };
            auto tensor = Ort::Value::CreateTensor<float>(
                memory, mixInput.data(), mixInput.size(),
                dimensions.data(), dimensions.size());
            std::array<const char*, 1> inputNames { pin->inputName.c_str() };
            std::array<const char*, 1> outputNames { pin->outputName.c_str() };
            Ort::RunOptions run;
            std::vector<Ort::Value> values;
            {
                // One inference call takes seconds. A watcher asks ONNX Runtime to stop the call when the job is cancelled.
                TerminateOnCancel watcher(run, cancel);
                try {
                    values = session.Run(
                        run, inputNames.data(), &tensor, 1,
                        outputNames.data(), 1);
                } catch (const Ort::Exception&) {
                    if (watcher.stop())
                        return failure(PrismSeparationStatus::Cancelled);
                    throw;
                }
                if (watcher.stop())
                    return failure(PrismSeparationStatus::Cancelled);
            }
            if (values.size() != 1 || ! values.front().IsTensor())
                return failure(
                    PrismSeparationStatus::RuntimeError,
                    "HTDemucs did not return one stem tensor.");
            const auto shape =
                values.front().GetTensorTypeAndShapeInfo().GetShape();
            if (shape.size() != 4
                || shape[0] != 1
                || shape[1] != 6
                || shape[2] != 2
                || shape[3] != static_cast<std::int64_t>(kModelSamples))
                return failure(
                    PrismSeparationStatus::RuntimeError,
                    "HTDemucs returned an unexpected stem tensor.");
            const auto* separated = values.front().GetTensorData<float>();
            for (std::size_t stem = 0; stem < stemBuffers.size(); ++stem) {
                stemBuffers[stem].setSize(
                    2, input.audio.getNumSamples());
                for (int channel = 0; channel < 2; ++channel) {
                    const auto offset =
                        (stem * 2 + static_cast<std::size_t>(channel))
                        * kModelSamples;
                    if (! std::all_of(
                            separated + offset,
                            separated + offset + input.audio.getNumSamples(),
                            [](const float sample) {
                                return std::isfinite(sample);
                            }))
                        return failure(
                            PrismSeparationStatus::RuntimeError,
                            "HTDemucs returned a non-finite stem sample.");
                    std::copy_n(
                        separated + offset, input.audio.getNumSamples(),
                        stemBuffers[stem].getWritePointer(channel));
                }
            }
        } catch (const Ort::Exception& exception) {
            return failure(
                PrismSeparationStatus::RuntimeError,
                std::string("HTDemucs inference failed: ") + exception.what());
        }
        return { PrismSeparationStatus::Ready, {}, {}, {} };
    };
    const std::vector<std::string> stemIds(kStemNames.begin(), kStemNames.end());
    return separatePrismClipWith(
        cache, pin->sha256, stemIds, sourceId, clip, prepare, infer, cancellation);
}

} // namespace solstice::app