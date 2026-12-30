#include "PrismNoteAnalysis.h"

#include "PrismModelCache.h"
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
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace solstice::app {
namespace {

constexpr int kModelSampleRate = 22050;
constexpr int kModelSamples = 43844;
constexpr int kModelFrames = 172;
constexpr int kNoteBins = 88;
constexpr int kContourBins = 264;
constexpr int kFftHop = 256;
constexpr int kOverlapFrames = 30;
constexpr int kOverlapSamples = 7680;
constexpr int kMinimumNoteFrames = 11;
constexpr int kEnergyTolerance = 11;
constexpr float kOnsetThreshold = 0.5F;
constexpr float kFrameThreshold = 0.3F;
constexpr double kMaximumClipSeconds = 4.0;
constexpr std::uintmax_t kMaximumManifestBytes = 64 * 1024;
constexpr std::string_view kAnalysisVersion = "v3";
constexpr int kReadBlockFrames = 4096;

struct ModelPin
{
    PrismModelPin file;
    std::string inputName;
    std::string noteOutputName;
    std::string onsetOutputName;
    std::string contourOutputName;
};

struct Prediction
{
    std::vector<float> notes;
    std::vector<float> onsets;
    std::vector<float> contours;
    std::size_t frames = 0;
};

class MonoAudioSource final : public juce::AudioSource
{
public:
    explicit MonoAudioSource(const juce::AudioBuffer<float>& input)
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
        if (available > 0)
            info.buffer->copyFrom(
                0, info.startSample, input_, 0, position_, available);
        if (available < info.numSamples)
            info.buffer->clear(
                0, info.startSample + available, info.numSamples - available);
        position_ += available;
    }

private:
    const juce::AudioBuffer<float>& input_;
    int position_ = 0;
};

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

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

std::optional<ModelPin> parseModelPin(const std::filesystem::path& path)
{
    const auto bytes = readManifest(path);
    if (! bytes)
        return std::nullopt;
    const auto value = juce::JSON::parse(
        juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
    if (value.getDynamicObject() == nullptr
        || static_cast<int>(value["schemaVersion"]) != 1
        || (! value["sizeBytes"].isInt() && ! value["sizeBytes"].isInt64())
        || static_cast<int>(value["sampleRate"]) != kModelSampleRate
        || static_cast<int>(value["samples"]) != kModelSamples
        || static_cast<int>(value["frames"]) != kModelFrames
        || static_cast<int>(value["noteBins"]) != kNoteBins
        || static_cast<int>(value["contourBins"]) != kContourBins
        || static_cast<int>(value["overlapFrames"]) != kOverlapFrames
        || textProperty(value, "license") != "Apache-2.0")
        return std::nullopt;

    ModelPin pin {
        {
            textProperty(value, "id"),
            textProperty(value, "version"),
            textProperty(value, "fileName"),
            textProperty(value, "url"),
            textProperty(value, "sha256"),
            static_cast<std::uint64_t>(static_cast<juce::int64>(value["sizeBytes"]))
        },
        textProperty(value, "inputName"),
        textProperty(value, "noteOutputName"),
        textProperty(value, "onsetOutputName"),
        textProperty(value, "contourOutputName")
    };
    if (pin.file.id != "basic-pitch-nmp"
        || pin.file.version != "v0.4.0"
        || pin.file.fileName != "nmp.onnx"
        || pin.file.url
            != "https://raw.githubusercontent.com/spotify/basic-pitch/"
               "v0.4.0/basic_pitch/saved_models/icassp_2022/nmp.onnx"
        || ! validDigest(pin.file.sha256)
        || pin.file.sha256
            != "2c3c1d144bfa61ad236e92e169c13535c880469a12a047d4e73451f2c059a0ec"
        || pin.file.sizeBytes != 230444
        || pin.inputName != "serving_default_input_2:0"
        || pin.noteOutputName != "StatefulPartitionedCall:1"
        || pin.onsetOutputName != "StatefulPartitionedCall:2"
        || pin.contourOutputName != "StatefulPartitionedCall:0"
        || textProperty(value, "licenseUrl").rfind("https://", 0) != 0
        || textProperty(value, "sourceUrl").rfind("https://", 0) != 0)
        return std::nullopt;
    return pin;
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
    const std::string& modelHash)
{
    return std::filesystem::path("sources") / std::string(sourceId)
        / "analysis"
        / (std::to_string(input.clipStartFrame) + "-"
           + std::to_string(input.clipEndFrame))
        / (input.stemId + "-"
           + lower(stemHash).substr(0, 16) + "-"
           + lower(modelHash).substr(0, 16) + "-"
           + std::string(kAnalysisVersion) + ".json");
}

std::optional<std::vector<PrismNote>> readCachedNotes(
    const PrismCache& cache,
    const std::filesystem::path& path,
    const std::string& stemHash,
    const std::string& modelHash)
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
        || textProperty(value, "analysisVersion") != std::string(kAnalysisVersion)
        || lower(textProperty(value, "stemSha256")) != lower(stemHash)
        || lower(textProperty(value, "modelSha256")) != lower(modelHash)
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
            || note.endSeconds < note.startSeconds
            || note.midiNote < 21
            || note.midiNote > 108
            || note.confidence < 0.0F
            || note.confidence > 1.0F)
            return std::nullopt;
        notes.push_back(note);
    }
    return notes;
}

std::string cacheJson(
    const std::string& stemHash,
    const std::string& modelHash,
    const std::vector<PrismNote>& notes)
{
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("schemaVersion", 1);
    object->setProperty(
        "analysisVersion", juce::String(std::string(kAnalysisVersion)));
    object->setProperty("stemSha256", juce::String(stemHash));
    object->setProperty("modelSha256", juce::String(modelHash));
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

std::optional<juce::AudioBuffer<float>> readMonoStem(
    const std::filesystem::path& path)
{
    juce::File file(path.wstring().c_str());
    std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(
            file.createInputStream().release(), true));
    if (reader == nullptr
        || reader->sampleRate <= 0.0
        || reader->lengthInSamples <= 0
        || reader->numChannels < 1
        || reader->numChannels > 2
        || reader->lengthInSamples
            > static_cast<juce::int64>(
                kMaximumClipSeconds * reader->sampleRate + 2.0))
        return std::nullopt;
    if (reader->lengthInSamples > std::numeric_limits<int>::max())
        return std::nullopt;

    const auto frames = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> channels(
        static_cast<int>(reader->numChannels), frames);
    if (! reader->read(
            &channels, 0, frames, 0, true, true))
        return std::nullopt;
    juce::AudioBuffer<float> mono(1, frames);
    mono.clear();
    for (int channel = 0; channel < channels.getNumChannels(); ++channel)
        mono.addFrom(
            0, 0, channels, channel, 0, frames,
            1.0F / static_cast<float>(channels.getNumChannels()));
    return mono;
}

std::optional<juce::AudioBuffer<float>> resampleMono(
    const juce::AudioBuffer<float>& input, double sampleRate)
{
    MonoAudioSource source(input);
    juce::ResamplingAudioSource resampler(&source, false, 1);
    resampler.setResamplingRatio(sampleRate / kModelSampleRate);
    resampler.prepareToPlay(kReadBlockFrames, kModelSampleRate);
    const auto outputFrames = static_cast<std::int64_t>(std::ceil(
        static_cast<long double>(input.getNumSamples())
        * kModelSampleRate / sampleRate));
    if (outputFrames <= 0 || outputFrames > std::numeric_limits<int>::max())
        return std::nullopt;
    juce::AudioBuffer<float> output(1, static_cast<int>(outputFrames));
    int position = 0;
    while (position < output.getNumSamples()) {
        const auto count =
            std::min(kReadBlockFrames, output.getNumSamples() - position);
        juce::AudioSourceChannelInfo block(&output, position, count);
        resampler.getNextAudioBlock(block);
        position += count;
    }
    resampler.releaseResources();
    return output;
}

class TerminateOnCancel final
{
public:
    TerminateOnCancel(
        Ort::RunOptions& run, const std::function<bool()>& cancellation)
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

void appendOutput(
    const Ort::Value& value,
    std::int64_t bins,
    std::vector<float>& destination)
{
    const auto shape = value.GetTensorTypeAndShapeInfo().GetShape();
    if (shape.size() != 3
        || shape[0] != 1
        || shape[1] != kModelFrames
        || shape[2] != bins)
        throw Ort::Exception(
            "Basic Pitch returned an unexpected output shape.",
            ORT_INVALID_GRAPH);
    const auto* data = value.GetTensorData<float>();
    for (int frame = kOverlapFrames / 2;
         frame < kModelFrames - kOverlapFrames / 2;
         ++frame) {
        const auto offset =
            static_cast<std::size_t>(frame) * static_cast<std::size_t>(bins);
        if (! std::all_of(
                data + offset, data + offset + static_cast<std::size_t>(bins),
                [](const float sample) { return std::isfinite(sample); }))
            throw Ort::Exception(
                "Basic Pitch returned a non-finite activation.",
                ORT_FAIL);
        destination.insert(
            destination.end(),
            data + offset, data + offset + static_cast<std::size_t>(bins));
    }
}

std::optional<Prediction> predict(
    const juce::AudioBuffer<float>& audio,
    const ModelPin& pin,
    const std::filesystem::path& modelPath,
    const std::function<bool()>& cancellation,
    std::uint64_t& elapsedMilliseconds,
    std::string& errorText)
{
    try {
        if (Ort::GetVersionString() != "1.32.0") {
            errorText =
                "The loaded ONNX Runtime version does not match the pinned runtime.";
            return std::nullopt;
        }
        Ort::Env environment(
            ORT_LOGGING_LEVEL_WARNING, "solstice-prism-note-analysis");
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(std::min(
            2u, std::max(1u, std::thread::hardware_concurrency())));
        options.SetExecutionMode(ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(
            GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
        options.DisableMemPattern();
        Ort::Session session(environment, modelPath.c_str(), options);
        if (cancelled(cancellation))
            return std::nullopt;
        Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(
            OrtArenaAllocator, OrtMemTypeDefault);

        const auto expectedFrames = static_cast<std::size_t>(
            static_cast<long double>(audio.getNumSamples()) / kFftHop);
        Prediction prediction;
        prediction.notes.reserve(expectedFrames * kNoteBins);
        prediction.onsets.reserve(expectedFrames * kNoteBins);
        prediction.contours.reserve(expectedFrames * kContourBins);
        std::vector<float> window(static_cast<std::size_t>(kModelSamples), 0.0F);
        const auto* samples = audio.getReadPointer(0);
        const auto paddedFrames =
            audio.getNumSamples() + kOverlapSamples / 2;
        const auto hop = kModelSamples - kOverlapSamples;
        const auto clockStart = std::chrono::steady_clock::now();
        for (int position = 0; position < paddedFrames; position += hop) {
            if (cancelled(cancellation))
                return std::nullopt;
            std::fill(window.begin(), window.end(), 0.0F);
            for (int index = 0; index < kModelSamples; ++index) {
                const auto sourceIndex =
                    position + index - kOverlapSamples / 2;
                if (sourceIndex >= 0 && sourceIndex < audio.getNumSamples())
                    window[static_cast<std::size_t>(index)] =
                        samples[sourceIndex];
            }

            const std::array<std::int64_t, 3> dimensions {
                1, kModelSamples, 1
            };
            auto tensor = Ort::Value::CreateTensor<float>(
                memory, window.data(), window.size(),
                dimensions.data(), dimensions.size());
            std::array<const char*, 1> inputNames {
                pin.inputName.c_str()
            };
            std::array<const char*, 3> outputNames {
                pin.noteOutputName.c_str(),
                pin.onsetOutputName.c_str(),
                pin.contourOutputName.c_str()
            };
            Ort::RunOptions run;
            std::vector<Ort::Value> values;
            {
                TerminateOnCancel watcher(run, cancellation);
                try {
                    values = session.Run(
                        run, inputNames.data(), &tensor, 1,
                        outputNames.data(), outputNames.size());
                } catch (const Ort::Exception&) {
                    if (watcher.stop())
                        return std::nullopt;
                    throw;
                }
                if (watcher.stop())
                    return std::nullopt;
            }
            if (values.size() != 3
                || ! values[0].IsTensor()
                || ! values[1].IsTensor()
                || ! values[2].IsTensor()) {
                errorText = "Basic Pitch did not return its three tensors.";
                return std::nullopt;
            }
            appendOutput(values[0], kNoteBins, prediction.notes);
            appendOutput(values[1], kNoteBins, prediction.onsets);
            appendOutput(values[2], kContourBins, prediction.contours);
        }
        elapsedMilliseconds = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - clockStart).count());
        prediction.frames =
            std::min(expectedFrames, prediction.notes.size() / kNoteBins);
        const auto noteValues = prediction.frames * kNoteBins;
        const auto contourValues = prediction.frames * kContourBins;
        prediction.notes.resize(noteValues);
        prediction.onsets.resize(noteValues);
        prediction.contours.resize(contourValues);
        if (prediction.frames == 0) {
            errorText = "The selected stem is too short to analyze.";
            return std::nullopt;
        }
        return prediction;
    } catch (const Ort::Exception& exception) {
        errorText = std::string("Basic Pitch inference failed: ")
            + exception.what();
        return std::nullopt;
    }
}

std::size_t offset(std::size_t frame, std::size_t bin, std::size_t bins)
{
    return frame * bins + bin;
}

void inferOnsets(
    std::vector<float>& onsets, const std::vector<float>& frames,
    std::size_t frameCount)
{
    std::vector<float> difference(frames.size(), 0.0F);
    for (std::size_t frame = 2; frame < frameCount; ++frame) {
        for (std::size_t bin = 0; bin < kNoteBins; ++bin) {
            const auto current = offset(frame, bin, kNoteBins);
            const auto one = frames[current]
                - frames[offset(frame - 1, bin, kNoteBins)];
            const auto two = frames[current]
                - frames[offset(frame - 2, bin, kNoteBins)];
            difference[current] = std::max(0.0F, std::min(one, two));
        }
    }
    const auto onsetMax = onsets.empty()
        ? 0.0F : *std::max_element(onsets.begin(), onsets.end());
    const auto differenceMax = difference.empty()
        ? 0.0F : *std::max_element(difference.begin(), difference.end());
    for (std::size_t index = 0; index < onsets.size(); ++index) {
        if (differenceMax > 0.0F)
            difference[index] *= onsetMax / differenceMax;
        onsets[index] = std::max(onsets[index], difference[index]);
    }
}

bool isLocalMaximum(
    const std::vector<float>& values,
    std::size_t frame,
    std::size_t bin,
    std::size_t frameCount)
{
    const auto current = values[offset(frame, bin, kNoteBins)];
    if (frame > 0 && current <= values[offset(frame - 1, bin, kNoteBins)])
        return false;
    if (frame + 1 < frameCount
        && current <= values[offset(frame + 1, bin, kNoteBins)])
        return false;
    return current >= kOnsetThreshold;
}

double frameSeconds(std::size_t frame)
{
    constexpr double kWindowOffset =
        (static_cast<double>(kFftHop) / kModelSampleRate)
            * (kModelFrames
               - static_cast<double>(kModelSamples) / kFftHop)
        + 0.0018;
    return static_cast<double>(frame) * kFftHop / kModelSampleRate
        - static_cast<double>(frame / kModelFrames) * kWindowOffset;
}

double frequency(std::size_t midiNote)
{
    return 440.0 * std::pow(
        2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
}

bool isHeldSplit(const juce::AudioBuffer<float>& audio, const Prediction& prediction,
                 std::size_t frame, std::size_t end, std::size_t bin, double hz)
{
    // Only a model window boundary or a short release fragment can explain a split.
    constexpr std::size_t stride = kModelFrames - kOverlapFrames;
    constexpr std::size_t radiusFrames = 4;
    if (frame < radiusFrames || frame + radiusFrames >= prediction.frames)
        return false;
    const bool shortFragment = end - frame <= kOverlapFrames;
    bool seam = frame % stride == 0;
    if (seam) {
        // A real attack can change the overtones while the fundamental stays flat.
        for (auto i = frame - radiusFrames; i <= frame + radiusFrames; ++i) {
            if (prediction.onsets[offset(i, bin, kNoteBins)] >= kOnsetThreshold) {
                seam = false;
                break;
            }
        }
    }
    if (! seam && ! shortFragment)
        return false;

    constexpr int halfWindow = 3 * kFftHop;
    constexpr int radius = static_cast<int>(radiusFrames) * kFftHop;
    constexpr double oneDbPower = 1.258925;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    const auto center = static_cast<int>(std::lround(frameSeconds(frame) * kModelSampleRate));
    if (center < radius + halfWindow || center + radius + halfWindow > audio.getNumSamples())
        return false;

    const auto coefficient = 2.0 * std::cos(twoPi * hz / kModelSampleRate);
    auto minimum = std::numeric_limits<double>::infinity();
    double maximum = 0.0;
    double minimumBefore = 0.0;
    double power = 0.0;
    for (int shift = -radius; shift <= radius; shift += kFftHop) {
        const auto* samples = audio.getReadPointer(0, center + shift - halfWindow);
        double previous = 0.0;
        double older = 0.0;
        for (int i = 0; i < 2 * halfWindow; ++i) {
            const auto window = 0.5 - 0.5 * std::cos(twoPi * i / (2 * halfWindow - 1));
            const auto next = window * samples[i] + coefficient * previous - older;
            older = previous;
            previous = next;
        }
        power = previous * previous + older * older - coefficient * previous * older;
        if (power > minimum * oneDbPower)
            return false;
        minimum = std::min(minimum, power);
        maximum = std::max(maximum, power);
        if (shift == 0) {
            // A dip before the split can mark the end of the previous note.
            if (minimum <= 0.0 || maximum > minimum * oneDbPower)
                return false;
            minimumBefore = minimum;
        }
    }
    return seam || (shortFragment && power * oneDbPower < minimumBefore);
}

std::vector<PrismNote> decodeNotes(
    const Prediction& prediction,
    const juce::AudioBuffer<float>& audio,
    const std::function<bool()>& cancellation)
{
    const auto frames = prediction.frames;
    auto onsets = prediction.onsets;
    const auto& values = prediction.notes;
    inferOnsets(onsets, values, frames);
    std::vector<float> remaining = values;
    struct FrameNote
    {
        std::size_t start = 0;
        std::size_t end = 0;
        std::size_t bin = 0;
    };
    std::vector<FrameNote> events;
    auto clearBand = [&](std::size_t frame, std::size_t bin) {
        remaining[offset(frame, bin, kNoteBins)] = 0.0F;
        if (bin > 0)
            remaining[offset(frame, bin - 1, kNoteBins)] = 0.0F;
        if (bin + 1 < kNoteBins)
            remaining[offset(frame, bin + 1, kNoteBins)] = 0.0F;
    };

    for (std::size_t frameIndex = frames; frameIndex-- > 0;) {
        if (cancelled(cancellation))
            return {};
        for (std::size_t binIndex = kNoteBins; binIndex-- > 0;) {
            if (! isLocalMaximum(onsets, frameIndex, binIndex, frames)
                || frameIndex >= frames - 1)
                continue;
            std::size_t frame = frameIndex + 1;
            int quietFrames = 0;
            while (frame + 1 < frames && quietFrames < kEnergyTolerance) {
                if (remaining[offset(frame, binIndex, kNoteBins)]
                    < kFrameThreshold)
                    ++quietFrames;
                else
                    quietFrames = 0;
                ++frame;
            }
            const auto end = frame >= static_cast<std::size_t>(quietFrames)
                ? frame - static_cast<std::size_t>(quietFrames)
                : frameIndex;
            if (end <= frameIndex + kMinimumNoteFrames)
                continue;
            for (std::size_t active = frameIndex; active < end; ++active)
                clearBand(active, binIndex);
            events.push_back({ frameIndex, end, binIndex });
        }
    }

    while (! remaining.empty() && ! cancelled(cancellation)) {
        const auto maximum =
            std::max_element(remaining.begin(), remaining.end());
        if (*maximum <= kFrameThreshold)
            break;
        const auto flat = static_cast<std::size_t>(
            std::distance(remaining.begin(), maximum));
        const auto middle = flat / kNoteBins;
        const auto bin = flat % kNoteBins;
        remaining[flat] = 0.0F;

        std::size_t end = middle + 1;
        int quiet = 0;
        while (end < frames && quiet < kEnergyTolerance) {
            if (remaining[offset(end, bin, kNoteBins)] < kFrameThreshold)
                ++quiet;
            else
                quiet = 0;
            clearBand(end, bin);
            ++end;
        }
        const auto noteEnd = end > static_cast<std::size_t>(1 + quiet)
            ? end - 1 - static_cast<std::size_t>(quiet)
            : middle;

        std::size_t start = middle;
        quiet = 0;
        while (start > 0 && quiet < kEnergyTolerance) {
            --start;
            if (remaining[offset(start, bin, kNoteBins)] < kFrameThreshold)
                ++quiet;
            else
                quiet = 0;
            clearBand(start, bin);
        }
        const auto noteStart =
            start + 1 + static_cast<std::size_t>(quiet);
        if (noteEnd <= noteStart + kMinimumNoteFrames)
            continue;
        events.push_back({ noteStart, noteEnd, bin });
    }

    std::sort(events.begin(), events.end(), [](const auto& a, const auto& b) {
        return a.bin == b.bin ? a.start < b.start : a.bin < b.bin;
    });
    std::vector<PrismNote> notes;
    notes.reserve(events.size());
    for (std::size_t i = 0; i < events.size();) {
        auto event = events[i++];
        const auto midi = static_cast<std::size_t>(21) + event.bin;
        const auto hz = frequency(midi);
        // The residual pass leaves one frame at the edge of a claimed band.
        while (i < events.size() && events[i].bin == event.bin
               && events[i].start >= event.end && events[i].start <= event.end + 1) {
            if (cancelled(cancellation))
                return {};
            if (! isHeldSplit(audio, prediction, events[i].start, events[i].end, event.bin, hz))
                break;
            event.end = events[i++].end;
        }
        float sum = 0.0F;
        for (auto frame = event.start; frame < event.end; ++frame)
            sum += values[offset(frame, event.bin, kNoteBins)];
        notes.push_back({
            frameSeconds(event.start),
            frameSeconds(event.end),
            static_cast<int>(midi),
            hz,
            std::clamp(sum / static_cast<float>(event.end - event.start), 0.0F, 1.0F)
        });
    }
    std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) {
        return a.startSeconds == b.startSeconds
            ? a.midiNote < b.midiNote
            : a.startSeconds < b.startSeconds;
    });
    return notes;
}

} // namespace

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
    const auto pin = parseModelPin(manifestPath);
    if (! pin)
        return failure(
            PrismNoteAnalysisStatus::InvalidManifest,
            "The PRISM note model manifest is invalid.");

    const auto stemHash = stemDigest(input.stemPath);
    if (stemHash.empty())
        return failure(
            PrismNoteAnalysisStatus::IoError,
            "The selected PRISM stem cannot be hashed.");
    const auto model = ensurePrismModel(cache, pin->file, cancellation, download);
    switch (model.status) {
    case PrismModelInstallStatus::Ready:
        break;
    case PrismModelInstallStatus::Cancelled:
        return failure(PrismNoteAnalysisStatus::Cancelled);
    case PrismModelInstallStatus::InvalidPin:
        return failure(PrismNoteAnalysisStatus::InvalidManifest, model.error);
    case PrismModelInstallStatus::Unavailable:
        return failure(PrismNoteAnalysisStatus::ModelUnavailable, model.error);
    case PrismModelInstallStatus::HashMismatch:
        return failure(PrismNoteAnalysisStatus::ModelHashMismatch, model.error);
    case PrismModelInstallStatus::IoError:
        return failure(PrismNoteAnalysisStatus::IoError, model.error);
    }

    const auto relative = analysisPath(
        sourceId, input, stemHash, pin->file.sha256);
    const auto cached = readCachedNotes(
        cache, relative, stemHash, pin->file.sha256);
    if (cached) {
        return {
            PrismNoteAnalysisStatus::Ready,
            {},
            model.path,
            cache.path(relative),
            stemHash,
            pin->file.sha256,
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
    if (reader == nullptr || reader->sampleRate <= 0.0) {
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem is not a readable WAV file.");
    }
    const auto stemRate = reader->sampleRate;
    auto mono = readMonoStem(input.stemPath);
    if (! mono)
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem must contain at most four seconds of mono or stereo audio.");
    auto audio = resampleMono(*mono, stemRate);
    if (! audio)
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem cannot be resampled for Basic Pitch.");
    if (cancelled(cancellation))
        return failure(PrismNoteAnalysisStatus::Cancelled);

    std::uint64_t elapsed = 0;
    std::string runtimeError;
    auto prediction = predict(
        *audio, *pin, model.path, cancellation, elapsed, runtimeError);
    if (! prediction) {
        if (cancelled(cancellation))
            return failure(PrismNoteAnalysisStatus::Cancelled);
        return failure(
            PrismNoteAnalysisStatus::RuntimeError, runtimeError);
    }
    auto notes = decodeNotes(*prediction, *audio, cancellation);
    if (cancelled(cancellation))
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (stemDigest(input.stemPath) != stemHash)
        return failure(
            PrismNoteAnalysisStatus::InvalidInput,
            "The selected PRISM stem changed during note analysis.");
    const auto serialized = cacheJson(
        stemHash, pin->file.sha256, notes);
    const auto written = cache.publish(
        relative, serialized, cancellation);
    if (written.state == PrismCacheWrite::Cancelled)
        return failure(PrismNoteAnalysisStatus::Cancelled);
    if (written.state != PrismCacheWrite::Published
        && written.state != PrismCacheWrite::Existing)
        return failure(PrismNoteAnalysisStatus::IoError, written.error);
    if (written.state == PrismCacheWrite::Existing) {
        const auto raced = readCachedNotes(
            cache, relative, stemHash, pin->file.sha256);
        if (! raced)
            return failure(
                PrismNoteAnalysisStatus::IoError,
                "The published PRISM note analysis is invalid.");
        notes = *raced;
    }
    return {
        PrismNoteAnalysisStatus::Ready,
        {},
        model.path,
        written.path,
        stemHash,
        pin->file.sha256,
        "CPU",
        elapsed,
        written.state == PrismCacheWrite::Existing,
        std::move(notes)
    };
}

} // namespace solstice::app
