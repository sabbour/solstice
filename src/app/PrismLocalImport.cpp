#include "PrismLocalImport.h"

#include "Win.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>

namespace solstice::app {
namespace {

constexpr std::size_t kWaveformBuckets = 1024;
constexpr std::size_t kDecodeBlockFrames = 4096;
constexpr std::uint64_t kMaxSourceBytes = 1024ULL * 1024ULL * 1024ULL;
constexpr unsigned int kMaxChannels = 8;
constexpr int kCacheVersion = 1;

class StagedCacheFile final
{
public:
    explicit StagedCacheFile(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~StagedCacheFile()
    {
        if (! path_.empty())
            win::removeCreatedTemp(path_);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    void release() noexcept { path_.clear(); }

private:
    std::filesystem::path path_;
};

std::string bytesAsText(const std::vector<std::byte>& bytes)
{
    if (bytes.empty())
        return {};
    return {
        reinterpret_cast<const char*>(bytes.data()), bytes.size()
    };
}

bool numericValue(const juce::var& value)
{
    return value.isDouble() || value.isInt() || value.isInt64();
}

bool validSourceId(std::string_view id)
{
    if (id.size() != 64)
        return false;
    return std::all_of(id.begin(), id.end(), [](const char value) {
        return (value >= '0' && value <= '9')
            || (value >= 'A' && value <= 'F');
    });
}

bool wavExtension(const std::filesystem::path& path)
{
    auto extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](const unsigned char value) {
                       return static_cast<char>(std::tolower(value));
                   });
    return extension == ".wav";
}

std::filesystem::path sourceDirectory(std::string_view sourceId)
{
    return std::filesystem::path("sources") / std::string(sourceId);
}

std::filesystem::path audioKey(std::string_view sourceId)
{
    return sourceDirectory(sourceId) / "audio" / "source.wav";
}

std::filesystem::path sourceKey(std::string_view sourceId)
{
    return sourceDirectory(sourceId) / "source.json";
}

std::uint64_t waitForJobId(const std::atomic<std::uint64_t>& id)
{
    while (id.load(std::memory_order_acquire) == 0)
        std::this_thread::yield();
    return id.load(std::memory_order_acquire);
}

PrismLocalImportResult readSourceRecord(
    PrismCache& cache,
    std::string_view sourceId)
{
    if (! validSourceId(sourceId))
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The PRISM source ID is invalid.", {} };

    const auto key = sourceKey(sourceId);
    const auto cached = cache.read(key);
    if (cached.error)
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source record cannot be read.", {} };
    if (! cached.found)
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source is not cached.", {} };

    const auto text = bytesAsText(cached.bytes);
    const auto value = juce::JSON::parse(
        juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    const auto* object = value.getDynamicObject();
    const auto* minimums = value["waveformMinimum"].getArray();
    const auto* maximums = value["waveformMaximum"].getArray();
    if (object == nullptr
        || ! value.hasProperty("version") || ! value["version"].isInt()
        || static_cast<int>(value["version"]) != kCacheVersion
        || ! value["sourceId"].isString()
        || value["sourceId"].toString().toStdString() != sourceId
        || ! value["displayName"].isString()
        || ! numericValue(value["sampleRate"])
        || ! value["channels"].isInt()
        || ! numericValue(value["frameCount"])
        || minimums == nullptr || maximums == nullptr
        || minimums->size() != static_cast<int>(kWaveformBuckets)
        || maximums->size() != static_cast<int>(kWaveformBuckets)) {
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source record is invalid.", {} };
    }

    const auto sampleRate = static_cast<double>(value["sampleRate"]);
    const auto channels = static_cast<int>(value["channels"]);
    const auto frameCount = static_cast<std::int64_t>(value["frameCount"]);
    if (! std::isfinite(sampleRate) || sampleRate <= 0.0
        || channels < 1 || channels > static_cast<int>(kMaxChannels)
        || frameCount <= 0) {
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source metadata is invalid.", {} };
    }

    auto source = std::make_unique<PrismLocalSource>();
    source->sourceId = std::string(sourceId);
    source->displayName = value["displayName"].toString().toStdString();
    source->audioPath = cache.root() / audioKey(sourceId);
    source->sampleRate = sampleRate;
    source->channels = static_cast<std::uint32_t>(channels);
    source->frameCount = static_cast<std::uint64_t>(frameCount);
    source->waveform.reserve(kWaveformBuckets);
    for (std::size_t index = 0; index < kWaveformBuckets; ++index) {
        const auto minimumValue = (*minimums)[static_cast<int>(index)];
        const auto maximumValue = (*maximums)[static_cast<int>(index)];
        if (! numericValue(minimumValue) || ! numericValue(maximumValue))
            return { 0, PrismLocalImportStatus::IoError,
                     "The PRISM waveform data is invalid.", {} };
        const auto minimum = static_cast<float>(minimumValue);
        const auto maximum = static_cast<float>(maximumValue);
        if (! std::isfinite(minimum) || ! std::isfinite(maximum) || minimum > maximum) {
            return { 0, PrismLocalImportStatus::IoError,
                     "The PRISM waveform data is invalid.", {} };
        }
        source->waveform.push_back({ minimum, maximum });
    }

    std::error_code error;
    if (! std::filesystem::is_regular_file(source->audioPath, error) || error)
        return { 0, PrismLocalImportStatus::IoError,
                 "The cached PRISM audio file is missing.", {} };
    return { 0, PrismLocalImportStatus::Ready, {}, std::move(source) };
}

std::string sourceRecordJson(const PrismLocalSource& source)
{
    juce::Array<juce::var> minimums;
    juce::Array<juce::var> maximums;
    for (const auto& point : source.waveform) {
        minimums.add(point.minimum);
        maximums.add(point.maximum);
    }

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("version", kCacheVersion);
    object->setProperty("sourceId", juce::String(source.sourceId));
    object->setProperty("displayName", juce::String(source.displayName));
    object->setProperty("audioKey", juce::String(audioKey(source.sourceId).generic_u8string()));
    object->setProperty("sampleRate", source.sampleRate);
    object->setProperty("channels", static_cast<int>(source.channels));
    object->setProperty(
        "frameCount", static_cast<juce::int64>(source.frameCount));
    object->setProperty("waveformMinimum", minimums);
    object->setProperty("waveformMaximum", maximums);
    return (juce::JSON::toString(juce::var(object.get()), false) + "\n").toStdString();
}

PrismLocalImportResult decodeWav(
    const std::filesystem::path& path,
    std::string sourceId,
    std::string displayName,
    const std::function<bool()>& cancellation)
{
    const auto pathText = path.u8string();
    juce::File file(juce::String::fromUTF8(pathText.c_str()));
    auto* stream = new juce::FileInputStream(file);
    std::unique_ptr<juce::InputStream> ownedStream(stream);
    if (! stream->openedOk())
        return { 0, PrismLocalImportStatus::IoError,
                 "The cached WAV file cannot open.", {} };

    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(ownedStream.release(), true));
    if (! reader)
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The local file is not a valid WAV file.", {} };
    if (reader->numChannels < 1
        || reader->numChannels > static_cast<unsigned int>(kMaxChannels)
        || reader->lengthInSamples <= 0
        || ! std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0) {
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The WAV format is outside the PRISM limits.", {} };
    }

    auto source = std::make_unique<PrismLocalSource>();
    source->sourceId = std::move(sourceId);
    source->displayName = std::move(displayName);
    source->audioPath = path;
    source->sampleRate = reader->sampleRate;
    source->channels = reader->numChannels;
    source->frameCount = static_cast<std::uint64_t>(reader->lengthInSamples);
    source->waveform.assign(kWaveformBuckets, { 0.0F, 0.0F });
    std::vector<bool> initialized(kWaveformBuckets, false);
    juce::AudioBuffer<float> buffer(
        static_cast<int>(source->channels),
        static_cast<int>(kDecodeBlockFrames));

    std::uint64_t position = 0;
    while (position < source->frameCount) {
        if (cancellation && cancellation())
            return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
        const auto count = static_cast<int>(
            std::min<std::uint64_t>(kDecodeBlockFrames, source->frameCount - position));
        if (! reader->read(&buffer, 0, count,
                           static_cast<juce::int64>(position), true, true))
            return { 0, PrismLocalImportStatus::IoError,
                     "The WAV samples cannot be decoded.", {} };

        for (int frame = 0; frame < count; ++frame) {
            const auto absoluteFrame = position + static_cast<std::uint64_t>(frame);
            const auto bucket = std::min<std::size_t>(
                kWaveformBuckets - 1,
                static_cast<std::size_t>(
                    absoluteFrame * kWaveformBuckets / source->frameCount));
            auto& point = source->waveform[bucket];
            for (int channel = 0; channel < static_cast<int>(source->channels); ++channel) {
                const auto sample = buffer.getSample(channel, frame);
                if (! std::isfinite(sample))
                    return { 0, PrismLocalImportStatus::InvalidInput,
                             "The WAV contains a non-finite sample.", {} };
                if (! initialized[bucket]) {
                    point.minimum = sample;
                    point.maximum = sample;
                    initialized[bucket] = true;
                } else {
                    point.minimum = std::min(point.minimum, sample);
                    point.maximum = std::max(point.maximum, sample);
                }
            }
        }
        position += static_cast<std::uint64_t>(count);
    }

    return { 0, PrismLocalImportStatus::Ready, {}, std::move(source) };
}

PrismLocalImportResult importSource(
    PrismCache& cache,
    const std::filesystem::path& path,
    std::string displayName,
    const std::function<bool()>& cancellation)
{
    if (! wavExtension(path))
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The local source must be a WAV file.", {} };
    std::error_code error;
    if (! std::filesystem::is_regular_file(path, error) || error)
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The local source is not a regular file.", {} };
    const auto size = std::filesystem::file_size(path, error);
    if (error)
        return { 0, PrismLocalImportStatus::IoError,
                 "The local source size cannot be read.", {} };
    if (size == 0 || size > kMaxSourceBytes)
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The local source exceeds the PRISM size limits.", {} };
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };

    const auto hash = win::sha256File(path);
    if (! hash.status.ok)
        return { 0, PrismLocalImportStatus::IoError,
                 "The local source cannot be hashed.", {} };
    const auto sourceId = hash.sha256;
    if (! validSourceId(sourceId))
        return { 0, PrismLocalImportStatus::IoError,
                 "The local source hash is invalid.", {} };

    auto cached = readSourceRecord(cache, sourceId);
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
    if (cached.status == PrismLocalImportStatus::Ready)
        return cached;

    const auto relativeAudio = audioKey(sourceId);
    const auto targetAudio = cache.root() / relativeAudio;
    std::filesystem::create_directories(targetAudio.parent_path(), error);
    if (error)
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source cache directory cannot be created: "
                 + error.message(), {} };

    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
    const auto stagedResult = win::copyFileToTemp(path, targetAudio);
    if (! stagedResult.status.ok)
        return { 0, PrismLocalImportStatus::IoError,
                 "The local source cannot be staged in the cache: "
                 + stagedResult.status.message, {} };
    StagedCacheFile staged(stagedResult.path);

    const auto stagedHash = win::sha256File(staged.path());
    if (! stagedHash.status.ok || stagedHash.sha256 != sourceId)
        return { 0, PrismLocalImportStatus::InvalidInput,
                 "The local source changed during import.", {} };
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
    auto decoded = decodeWav(
        staged.path(), sourceId, std::move(displayName), cancellation);
    if (decoded.status != PrismLocalImportStatus::Ready)
        return decoded;
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };

    const auto publishedAudio = win::publishNewFile(staged.path(), targetAudio);
    if (publishedAudio.ok) {
        staged.release();
    } else if (publishedAudio.error == ERROR_FILE_EXISTS
               || publishedAudio.error == ERROR_ALREADY_EXISTS) {
        const auto winnerHash = win::sha256File(targetAudio);
        if (! winnerHash.status.ok || winnerHash.sha256 != sourceId)
            return { 0, PrismLocalImportStatus::IoError,
                     "The cached PRISM audio does not match its content hash.", {} };
    } else {
        return { 0, PrismLocalImportStatus::IoError,
                 "The staged PRISM audio cannot be published: "
                 + publishedAudio.message, {} };
    }
    decoded.source->audioPath = targetAudio;

    const auto record = sourceRecordJson(*decoded.source);
    const auto published = cache.publish(sourceKey(sourceId), record);
    if (published.state == PrismCacheWrite::Existing) {
        auto reopened = readSourceRecord(cache, sourceId);
        if (reopened.status == PrismLocalImportStatus::Ready)
            return reopened;
        return { 0, PrismLocalImportStatus::IoError,
                 "The cached PRISM source record is invalid.", {} };
    }
    if (published.state != PrismCacheWrite::Published) {
        return { 0, PrismLocalImportStatus::IoError,
                 "The PRISM source record cannot be published: "
                 + published.error, {} };
    }
    return decoded;
}

} // namespace

PrismLocalImportResult importPrismWavFile(
    PrismCache& cache,
    const std::filesystem::path& source,
    std::string displayName,
    const std::function<bool()>& cancellation)
{
    return importSource(cache, source, std::move(displayName), cancellation);
}

PrismLocalImportResult readPrismCachedSource(
    PrismCache& cache,
    std::string_view sourceId,
    const std::function<bool()>& cancellation)
{
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
    auto result = readSourceRecord(cache, sourceId);
    if (cancellation && cancellation())
        return { 0, PrismLocalImportStatus::Cancelled, {}, {} };
    return result;
}

struct PrismLocalImporter::State {
    State(PrismCache& cacheRef, PrismJobRunner& runnerRef)
        : cache(cacheRef), runner(runnerRef)
    {
    }

    bool begin(std::uint64_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (stopping || active.count(id) == 0)
            return false;
        ++workers;
        return true;
    }

    void finish(std::uint64_t id, PrismLocalImportResult result)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (workers > 0)
            --workers;
        if (! stopping && active.erase(id) != 0)
            results.push_back(std::move(result));
        wake.notify_all();
    }

    void stop()
    {
        std::vector<std::uint64_t> ids;
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            ids.assign(active.begin(), active.end());
            active.clear();
        }
        for (const auto id : ids)
            runner.cancel(id);
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait(lock, [&] { return workers == 0; });
    }

    PrismCache& cache;
    PrismJobRunner& runner;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<PrismLocalImportResult> results;
    std::unordered_set<std::uint64_t> active;
    std::size_t workers = 0;
    bool stopping = false;
};

PrismLocalImporter::PrismLocalImporter(PrismCache& cache, PrismJobRunner& runner)
    : state_(std::make_shared<State>(cache, runner))
{
}

PrismLocalImporter::~PrismLocalImporter()
{
    state_->stop();
}

std::uint64_t PrismLocalImporter::import(const std::filesystem::path& source)
{
    auto state = state_;
    const auto workPath = source;
    const auto jobId = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::uint64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->stopping)
            return 0;
        id = state->runner.submit(
            PrismJobClass::Normal,
            [state, workPath, jobId](const PrismJobCancellation& cancellation) {
                const auto idValue = waitForJobId(*jobId);
                if (! state->begin(idValue))
                    return;
                PrismLocalImportResult result;
                try {
                    result = importPrismWavFile(
                        state->cache,
                        workPath,
                        workPath.filename().u8string(),
                        [&] { return cancellation.requested(); });
                } catch (const std::exception& exception) {
                    result.status = PrismLocalImportStatus::IoError;
                    result.error = exception.what();
                } catch (...) {
                    result.status = PrismLocalImportStatus::IoError;
                    result.error = "The PRISM local import stopped with an unknown error.";
                }
                result.jobId = idValue;
                state->finish(idValue, std::move(result));
            });
        if (id != 0) {
            jobId->store(id, std::memory_order_release);
            state->active.insert(id);
        }
    }
    return id;
}

std::uint64_t PrismLocalImporter::reopen(std::string_view sourceId)
{
    auto state = state_;
    const std::string idText(sourceId);
    const auto idValue = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::uint64_t jobId = 0;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->stopping)
            return 0;
        jobId = state->runner.submit(
            PrismJobClass::Normal,
            [state, idText, idValue](const PrismJobCancellation& cancellation) {
                const auto currentId = waitForJobId(*idValue);
                if (! state->begin(currentId))
                    return;
                PrismLocalImportResult result;
                try {
                    if (cancellation.requested())
                        result.status = PrismLocalImportStatus::Cancelled;
                    else
                        result = readPrismCachedSource(
                            state->cache, idText,
                            [&] { return cancellation.requested(); });
                } catch (const std::exception& exception) {
                    result.status = PrismLocalImportStatus::IoError;
                    result.error = exception.what();
                } catch (...) {
                    result.status = PrismLocalImportStatus::IoError;
                    result.error = "The PRISM cache reopen stopped with an unknown error.";
                }
                result.jobId = currentId;
                state->finish(currentId, std::move(result));
            });
        if (jobId != 0) {
            idValue->store(jobId, std::memory_order_release);
            state->active.insert(jobId);
        }
    }
    return jobId;
}

void PrismLocalImporter::cancel(std::uint64_t jobId)
{
    bool cancelled = false;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->active.erase(jobId) != 0) {
            state_->results.emplace_back(
                PrismLocalImportResult { jobId, PrismLocalImportStatus::Cancelled, {}, {} });
            cancelled = true;
        }
    }
    if (cancelled)
        state_->runner.cancel(jobId);
}

std::vector<PrismLocalImportResult> PrismLocalImporter::drainResults(std::size_t limit)
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    const auto count = std::min(limit, state_->results.size());
    std::vector<PrismLocalImportResult> result;
    result.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        result.push_back(std::move(state_->results.front()));
        state_->results.pop_front();
    }
    return result;
}

} // namespace solstice::app
