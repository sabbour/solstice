#include "PrismController.h"

#include "CoverImage.h"
#include "PrismYouTubeImport.h"
#include "Win.h"
#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <future>
#include <limits>
#include <mutex>
#include <optional>
#include <system_error>
#include <type_traits>
#include <utility>

namespace solstice::app {
namespace {

constexpr int kDrainIntervalMs = 33;
constexpr auto kMatchSecondsKey = "prism.matchSeconds";
constexpr auto kNoteModelKey = "prism.noteModel";
constexpr std::size_t kDrainLimit = 8;
const juce::String kNoCacheError { "PRISM cannot find the LocalAppData folder, so it cannot store sources." };
const juce::String kToolsChanged { "The YouTube tools are missing or changed. Search or import again to download them again." };
const juce::String kImportDetail { "Copying the file and reading the waveform." };
const juce::String kJobDone { "Open PRISM to see the result." };
const juce::String kJobCancelled { "The job stopped before it finished." };
const juce::String kJobStale { "The editor preset changed. Open PRISM to match again." };
constexpr int kMaximumTitleLength = 200;
constexpr std::size_t kThumbnailCacheLimit = 48;
// Each drain reads at most this many runner updates. The runner posts at most four updates for each job.
constexpr std::size_t kUpdateDrainLimit = 64;
// The active job ID when the runner refuses a job. The runner never gives this ID.
constexpr std::uint64_t kRefusedJob = std::numeric_limits<std::uint64_t>::max();
const juce::String kJobStopped { "The PRISM job stopped because of an error. Try again." };
const juce::String kJobInterrupted { "Solstice closed before this job ended." };
const juce::String kRetryDone { "The stems are saved. Mark the clip again to use them." };
const juce::String kRetryNoSource { "The source of this clip is not in the Solstice data folder." };
const juce::String kRetryRange { "The clip does not fit in its source." };
const juce::String kRetryModel { "The separation model changed. Open the source and mark the clip again." };
const juce::String kRetryAudio { "The audio of this source changed. Open the source and mark the clip again." };
const juce::String kRetryTaken { "Another Solstice process took this job." };
const juce::String kRetryRecord { "Solstice cannot take the record of this job." };
const juce::String kSourceRemoved { "You removed the source of this job." };
const juce::String kMatchModelUnavailable {
    "PRISM cannot use its match model or find a usable factory preset. Restore the model and factory library."
};
const juce::String kScratchModelUnavailable {
    "PRISM cannot use its From scratch model or make a usable patch. Restore the Solstice installation."
};

juce::String fromUtf8(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size()));
}

double durationSeconds(const PrismLocalSource& source)
{
    return source.sampleRate > 0.0 ? static_cast<double>(source.frameCount) / source.sampleRate : 0.0;
}

juce::String clockText(double seconds)
{
    const auto total = std::max(0, static_cast<int>(std::lround(seconds)));
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

// yt-dlp titles can have line breaks. The cache accepts a single line of text.
std::string displayTitle(const std::string& title)
{
    auto text = fromUtf8(title);
    juce::String clean;
    for (auto character : text)
        clean << (character < 0x20 || character == 0x7F ? juce::juce_wchar(' ') : character);
    return clean.trim().substring(0, kMaximumTitleLength).toStdString();
}

juce::String provisionError(const PrismYouTubeToolProvisionResult& result)
{
    switch (result.status) {
    case PrismYouTubeToolProvisionStatus::InvalidManifest:
        return "PRISM cannot read its YouTube tool list. Install Solstice again.";
    case PrismYouTubeToolProvisionStatus::InvalidBundle:
        return "A downloaded YouTube tool is not the expected file. Try again.";
    case PrismYouTubeToolProvisionStatus::TimedOut:
        return "The YouTube tool download took too long. Try again.";
    case PrismYouTubeToolProvisionStatus::DownloadError:
        return "The YouTube tools did not download. Make sure that you are online, then try again.";
    case PrismYouTubeToolProvisionStatus::InvalidRequest:
    case PrismYouTubeToolProvisionStatus::IoError:
        return "PRISM cannot write the YouTube tools to the Solstice data folder.";
    case PrismYouTubeToolProvisionStatus::Ready:
    case PrismYouTubeToolProvisionStatus::Cancelled:
        break;
    }
    return kJobStopped;
}

// A pasted link has no title before the download, so the row and the cache name use the video ID.
juce::String linkTitle(const std::string& videoId)
{
    return "YouTube video " + fromUtf8(videoId);
}

// Text that starts like a web address is a link. It never goes to YouTube as search words.
bool looksLikeLink(const juce::String& text)
{
    const auto lower = text.toLowerCase();
    return lower.startsWith("http:") || lower.startsWith("https:") || lower.startsWith("www.")
        || lower.startsWith("youtu.be/") || lower.startsWith("youtube.com/") || lower.startsWith("music.youtube.com/");
}

std::vector<ui::PrismSearchRow> searchRows(const std::vector<PrismYouTubeCombinedSearchItem>& items)
{
    std::vector<ui::PrismSearchRow> rows;
    for (const auto& item : items) {
        juce::String detail;
        if (item.title == linkTitle(item.videoId).toStdString()) {
            detail = "Pasted link";
        } else {
            detail = item.channel.empty() ? juce::String("Unknown channel") : fromUtf8(item.channel);
            if (item.durationSeconds > 0.0)
                detail += ", " + clockText(item.durationSeconds);
        }
        rows.push_back({ fromUtf8(item.videoId), fromUtf8(item.title), detail,
                         item.youtubeMusic ? juce::String("YouTube Music") : juce::String("YouTube") });
    }
    return rows;
}

juce::String detailText(const PrismLocalSource& source)
{
    const auto channels = source.channels == 1 ? juce::String("mono")
        : source.channels == 2                 ? juce::String("stereo")
                                               : juce::String(static_cast<int>(source.channels)) + " channels";
    return clockText(durationSeconds(source)) + ", "
        + juce::String(source.sampleRate / 1000.0, 1) + " kHz, " + channels;
}

// A position with tenths of a second, for example "1:02.4".
juce::String tenthsText(double seconds)
{
    const auto tenths = std::max(0, static_cast<int>(std::lround(seconds * 10.0)));
    return juce::String(tenths / 600) + ":" + juce::String((tenths / 10) % 60).paddedLeft('0', 2) + "." + juce::String(tenths % 10);
}

juce::String separationError(const PrismSeparationResult& result)
{
    switch (result.status) {
    case PrismSeparationStatus::InvalidManifest:
        return "PRISM cannot read its separation model list. Install Solstice again.";
    case PrismSeparationStatus::ModelUnavailable:
        return ("The separation model did not download. " + fromUtf8(result.error)).trimEnd()
            + " Select Separate stems to try again.";
    case PrismSeparationStatus::ModelHashMismatch:
        return "The downloaded separation model is not the expected file. Mark the clip again to download it again.";
    case PrismSeparationStatus::RuntimeError:
        return ("Stem separation failed. " + fromUtf8(result.error)).trimEnd();
    case PrismSeparationStatus::InvalidInput:
        return result.error.empty() ? juce::String("PRISM cannot separate this clip. Mark a different clip.") : fromUtf8(result.error);
    case PrismSeparationStatus::IoError:
        return ("PRISM cannot write the stems to the Solstice data folder. " + fromUtf8(result.error)).trimEnd();
    case PrismSeparationStatus::Ready:
    case PrismSeparationStatus::Cancelled:
        break;
    }
    return kJobStopped;
}

juce::String noteAnalysisError(const PrismNoteAnalysisResult& result)
{
    switch (result.status) {
    case PrismNoteAnalysisStatus::InvalidManifest:
        return "PRISM cannot read its note model list. Install Solstice again.";
    case PrismNoteAnalysisStatus::ModelUnavailable:
        return result.error.empty() ? juce::String("MuScriptor is unavailable. Select the stem again.")
                                    : fromUtf8(result.error);
    case PrismNoteAnalysisStatus::ModelHashMismatch:
        return "The downloaded note model is not the expected file. Select the stem again to download it again.";
    case PrismNoteAnalysisStatus::RuntimeError:
        return ("Note analysis failed. " + fromUtf8(result.error)).trimEnd();
    case PrismNoteAnalysisStatus::InvalidInput:
        return result.error.empty()
            ? juce::String("PRISM cannot analyze this stem.")
            : fromUtf8(result.error);
    case PrismNoteAnalysisStatus::IoError:
        return ("PRISM cannot save the note analysis. " + fromUtf8(result.error)).trimEnd();
    case PrismNoteAnalysisStatus::Ready:
    case PrismNoteAnalysisStatus::Cancelled:
        break;
    }
    return kJobStopped;
}

juce::String noteModelName(PrismNoteModel model)
{
    switch (model) {
    case PrismNoteModel::Small:
        return "MuScriptor Small";
    case PrismNoteModel::Medium:
        return "MuScriptor Medium";
    default:
        return "MuScriptor Large";
    }
}

// The sizes match the pinned checkpoints in PrismNoteAnalysis.cpp.
juce::String noteModelDownload(PrismNoteModel model)
{
    switch (model) {
    case PrismNoteModel::Small:
        return "412 MB";
    case PrismNoteModel::Medium:
        return "1.23 GB";
    default:
        return "5.47 GB";
    }
}

// The ID of a stem is its file name without the extension, for example "ac_guitar".
juce::String stemId(const std::filesystem::path& stem)
{
    return juce::String(stem.stem().u8string());
}

std::vector<ui::PrismStemRow> stemRows(const std::vector<std::filesystem::path>& stems)
{
    std::vector<ui::PrismStemRow> rows;
    if (stems.empty() || std::any_of(stems.begin(), stems.end(), [](const auto& path) { return path.empty(); }))
        return rows;
    for (const auto& stem : stems) {
        const auto id = stemId(stem);
        rows.push_back({ id, fromUtf8(prismStemDisplayName(id.toStdString())) });
    }
    return rows;
}

PrismFieldMatchResult singleClip(const PrismPairMatchResult& snapshot)
{
    return { snapshot.status, snapshot.error, snapshot.fieldId, snapshot.startValue, snapshot.value,
             snapshot.changes, snapshot.before, snapshot.after, snapshot.renders, snapshot.candidateDocument,
             snapshot.render.front(), snapshot.startingDocument, snapshot.refinementIncomplete };
}

// Positive values count active search seconds. Only the hard ceiling ends a run automatically.
constexpr int kExpired = 0;
constexpr int kKeep = -1;
constexpr int kFinished = -2;

struct MatchClock
{
    using Clock = std::chrono::steady_clock;
    explicit MatchClock(int seconds) : limit(seconds) {}

    std::mutex mutex;
    std::condition_variable wake;
    int limit;
    Clock::time_point start;
    std::optional<Clock::time_point> paused;

    void begin()
    {
        const std::lock_guard lock(mutex);
        start = Clock::now();
    }

    double elapsed()
    {
        const std::lock_guard lock(mutex);
        if (start == Clock::time_point {})
            return 0.0;
        return std::chrono::duration<double>(paused.value_or(Clock::now()) - start).count();
    }

    std::pair<int, bool> status()
    {
        const std::lock_guard lock(mutex);
        return { limit, paused.has_value() };
    }

    bool stop(const std::function<bool()>& cancelled, const std::function<bool()>& current)
    {
        std::unique_lock lock(mutex);
        while (limit > 0 && !cancelled() && current()) {
            if (!paused) {
                const auto now = Clock::now();
                if (now - start < std::chrono::seconds(limit))
                    return false;
                if (limit == ui::PrismPanelModel::maximumMatchSeconds) {
                    limit = kExpired;
                    return true;
                }
                paused = now;
            }
            // Runner shutdown and revision changes do not signal this condition.
            wake.wait_for(lock, std::chrono::milliseconds(kDrainIntervalMs));
        }
        return true;
    }

    bool change(ui::PrismActionKind action)
    {
        const std::lock_guard lock(mutex);
        if (limit <= 0)
            return false;
        if (action == ui::PrismActionKind::StopAndKeep) {
            limit = kKeep;
        } else {
            if (paused.has_value() != (action == ui::PrismActionKind::ContinueMatch))
                return false;
            if (paused)
                start += Clock::now() - *paused;
            limit = std::min(limit + 60, ui::PrismPanelModel::maximumMatchSeconds);
        }
        paused.reset();
        wake.notify_all();
        return true;
    }

    int finish()
    {
        const std::lock_guard lock(mutex);
        paused.reset();
        wake.notify_all();
        return std::exchange(limit, kFinished);
    }
};

// The matcher can poll from parallel renders. Progress reports complete candidates on the calling worker.
template<class Matcher, class Request>
auto timedMatch(const Matcher& matcher, const Request& request, const std::vector<std::filesystem::path>& factory,
                const PrismCandidateRenderer& renderer, const std::function<bool()>& current,
                const std::function<bool()>& cancelled, MatchClock& clock, bool& timedOut, bool& kept,
                const PrismMatchProgress& report)
{
    const auto stop = [&] { return clock.stop(cancelled, current); };
    const auto scored = [](const auto& result) {
        return result.candidateDocument && result.candidateDocument->valid() && result.after.valid
            && std::isfinite(result.after.loss) && std::isfinite(result.after.score);
    };
    std::optional<PrismPairMatchResult> best;
    auto result = matcher(request, factory, renderer, current, stop, [&](const PrismPairMatchResult& candidate) {
        if (scored(candidate) && (!best || candidate.after.loss < best->after.loss)) {
            best = candidate;
            report(candidate);
        }
    });
    const auto reason = clock.status().first;
    if (cancelled() || !current())
        return result;
    timedOut = reason == kExpired;
    kept = reason == kKeep;
    if (!timedOut && !kept)
        return result;
    if (!result || !scored(*result) || (best && best->after.loss < result->after.loss)) {
        if (!best)
            return decltype(result) {};
        if constexpr (std::is_same_v<Request, PrismFieldMatchRequest>)
            result = singleClip(*best);
        else
            result = std::move(best);
    }
    result->refinementIncomplete = true;
    if (result->status == PrismFieldMatchStatus::Cancelled)
        result->status = result->after.loss < result->before.loss
            ? PrismFieldMatchStatus::Improved : PrismFieldMatchStatus::NoImprovement;
    return result;
}

} // namespace

// Each job gets a new receiver before submit, so a fast first report survives begin().
struct PrismController::Progress
{
    using Clock = std::chrono::steady_clock;
    std::mutex mutex;
    PrismProgressUpdate latest;
    Clock::time_point sampled, lastByte, nextDisplay;
    std::uint64_t baseline = 0;
    double speed = 0.0;
    bool changed = false;

    static PrismProgress receiver(std::shared_ptr<Progress>& owner)
    {
        owner = std::make_shared<Progress>();
        return [state = owner](PrismProgressUpdate update) { state->push(std::move(update)); };
    }

    void push(PrismProgressUpdate update)
    {
        const std::lock_guard lock(mutex);
        const auto now = Clock::now();
        const auto& bytes = update.transfer;
        const auto& old = latest.transfer;
        if (!bytes || !old || latest.stage != update.stage || bytes->received < old->received) {
            nextDisplay = now;
            sampled = lastByte = now;
            baseline = bytes ? bytes->received : 0;
            speed = 0.0;
        } else if (bytes->received > old->received) {
            lastByte = now;
            const auto seconds = std::chrono::duration<double>(now - sampled).count();
            if (seconds >= 0.5) {
                speed = static_cast<double>(bytes->received - baseline) / seconds;
                sampled = now;
                baseline = bytes->received;
            }
        }
        latest = std::move(update);
        changed = true;
    }

    static juce::String size(double bytes)
    {
        if (bytes >= 1e9) return juce::String(bytes / 1e9, 2) + " GB";
        if (bytes >= 1e6) return juce::String(bytes / 1e6, 2) + " MB";
        if (bytes >= 1e3) return juce::String(bytes / 1e3, 1) + " kB";
        return juce::String(bytes, 0) + " B";
    }

    bool read(juce::String& title, juce::String& detail, double& fraction, const juce::String& context)
    {
        const std::lock_guard lock(mutex);
        const auto now = Clock::now();
        if (speed > 0 && now - lastByte >= std::chrono::seconds(2)) {
            speed = 0;
            changed = true;
        }
        if (!changed || now < nextDisplay)
            return false;
        changed = false;
        nextDisplay = now + std::chrono::milliseconds(200);
        title = fromUtf8(latest.stage);
        fraction = latest.fraction;
        detail = context;
        if (const auto& bytes = latest.transfer) {
            const auto received = static_cast<double>(bytes->received);
            detail = size(received);
            if (bytes->total) {
                const auto total = static_cast<double>(bytes->total);
                fraction = received / total;
                detail += " / " + size(total) + "   " + juce::String(static_cast<int>(100 * fraction)) + "%";
            } else {
                detail += " received";
            }
            if (speed > 0)
                detail += "   " + size(speed) + "/s";
        }
        return true;
    }
};

// The worker result of one tool, import, separation, or note-analysis job.
struct PrismController::Outcome
{
    std::uint64_t token = 0;
    bool ready = false;
    bool cancelled = false;
    bool timedOut = false;
    bool kept = false;
    bool toolsMissing = false;
    // A retry that renamed its record to this process, or that lost the record to another process.
    bool claimed = false;
    bool claimLost = false;
    juce::String error;
    std::vector<PrismYouTubeCombinedSearchItem> items;
    std::unique_ptr<PrismLocalSource> source;
    std::vector<std::filesystem::path> stems;
    PrismNoteAnalysisResult noteAnalysis;
    PrismNoteModel noteModel = PrismNoteModel::Large;
    PrismFieldMatchResult match;
    PrismPairMatchResult pair;
    std::optional<PrismPairMatchResult> snapshot;
    std::shared_ptr<const PrismRenderAudio> referenceAudio;
    std::shared_ptr<const PrismRenderAudio> candidateAudio;
    std::shared_ptr<const PrismRenderAudio> noteAudio;
    std::shared_ptr<const preset::PresetDocument> noteDocument;
    juce::Image thumbnail;
    // The account jobs: the saved sign-in state and whether the sign-in page saved it.
    bool signedIn = false;
    bool fromBrowser = false;
    // YouTube asked for a sign-in during an import.
    bool signInRequired = false;
    int noteOffset = 0;
    bool stale = false;
};

// Workers post outcomes here. The message thread drains them.
struct PrismController::Inbox
{
    std::mutex mutex;
    std::deque<Outcome> outcomes;
};

struct PrismController::MatchRun
{
    MatchRun(std::uint64_t id, int seconds, bool compare, bool paired)
        : token(id), clock(seconds), both(compare), pair(paired) {}

    const std::uint64_t token;
    MatchClock clock;
    const bool both;
    const bool pair;
    bool previousScratch = false;
    std::mutex mutex;
    std::shared_ptr<const PrismRenderAudio> reference;
    struct Preview
    {
        ui::PrismMatchModel::ScorePoint point;
        std::shared_ptr<const PrismRenderAudio> audio;
    };
    struct Trial
    {
        std::size_t generation, draw, render;
        std::shared_ptr<const PrismRenderAudio> audio;
    };
    struct Result
    {
        std::vector<ui::PrismMatchModel::ScorePoint> scores;
        std::vector<Preview> previews;
        std::vector<Trial> trials;
        juce::String factoryPreset;
        ui::PrismSearchGeneration search;
        Outcome latest;
        bool changed = false;
        bool scoresChanged = false;
        juce::String savedName;
    };
    std::array<Result, 2> results;

    template<class Request>
    void observe(Request& request, Result& result, std::size_t launch, std::vector<Trial>& pending)
    {
        request.factorySelected = [this, &result](const std::string& name) {
            const std::lock_guard lock(mutex);
            result.factoryPreset = fromUtf8(name);
            result.changed = true;
        };
        request.scored = [this, &result](std::size_t renders, double score, double best) {
            const auto elapsed = clock.elapsed();
            const std::lock_guard lock(mutex);
            auto& points = result.scores;
            if (!renders || (!points.empty() && renders <= points.back().renders))
                return;
            if (points.size() == 256) {
                for (std::size_t i = 1; i < points.size() / 2; ++i)
                    points[i] = points[i * 2];
                points.resize(points.size() / 2);
            }
            points.push_back({ renders, elapsed, static_cast<int>(score), static_cast<int>(best) });
            result.scoresChanged = true;
        };
        request.search = [this, &result, &pending](const prism::PrismSearchGeneration& value) {
            ui::PrismSearchGeneration plot;
            plot.generation = value.generation;
            plot.xLabel = fromUtf8(value.xLabel);
            plot.yLabel = fromUtf8(value.yLabel);
            plot.explained = value.explained;
            for (const auto& control : value.controls)
                plot.controls.push_back(fromUtf8(control));
            const auto point = [](const prism::PrismSearchPoint& p) {
                return ui::PrismSearchPoint { p.x, p.y, p.loss, p.generation, p.draw, p.values, 0 };
            };
            for (const auto& center : value.trail)
                plot.trail.push_back(point(center));
            plot.center = point(value.center);
            plot.majorRadius = value.majorRadius;
            plot.minorRadius = value.minorRadius;
            plot.angleRadians = value.angleRadians;
            const std::lock_guard lock(mutex);
            // Keep the last complete plot playable until all draws of its successor arrive.
            auto& trials = result.trials;
            trials.insert(trials.end(), pending.begin(), pending.end());
            pending.clear();
            trials.erase(std::remove_if(trials.begin(), trials.end(), [&](const Trial& trial) {
                return (trial.generation == 0 || trial.generation + 1 < value.generation)
                    && !(trial.generation == value.best.generation && trial.draw == value.best.draw);
            }), trials.end());
            const auto playable = [&](const prism::PrismSearchPoint& p) {
                auto sample = point(p);
                for (const auto& trial : trials)
                    if (trial.generation == p.generation && trial.draw == p.draw)
                        sample.render = trial.render;
                return sample;
            };
            for (const auto& sample : value.samples)
                plot.samples.push_back(playable(sample));
            for (const auto& sample : value.previous)
                plot.previous.push_back(playable(sample));
            plot.best = playable(value.best);
            plot.heatmap = std::move(result.search.heatmap);
            if (!value.winner.empty())
                plot.heatmap.push_back(value.winner);
            result.search = std::move(plot);
            result.changed = true;
        };
        if (!reference)
            return;
        const auto prepare = [this, launch](const std::vector<PrismRenderAudio>& audio) {
            if (launch >= audio.size() || !audio[launch].ok() || audio[launch].frames != reference->frames)
                return std::shared_ptr<PrismRenderAudio> {};
            auto source = *reference;
            auto clip = std::make_shared<PrismRenderAudio>(audio[launch]);
            levelPrismAudition(source, *clip);
            return clip;
        };
        request.trial = [&pending, prepare](std::size_t generation, std::size_t draw, std::size_t render,
                                           const std::vector<PrismRenderAudio>& audio) {
            // A search without a projection does not publish generations.
            if (!pending.empty() && pending.back().generation != 0 && pending.back().generation != generation)
                pending.clear();
            if (!render || draw >= 64)
                return;
            if (auto clip = prepare(audio))
                pending.push_back({ generation, draw, render, std::move(clip) });
        };
        request.ranked = [this, &result, prepare](const std::vector<PrismRankedCandidate>& ranked) {
            std::vector<Preview> previews;
            for (const auto& candidate : ranked) {
                auto audio = prepare(candidate.audio);
                if (!audio || !candidate.match.renders)
                    continue;
                const auto score = static_cast<int>(candidate.match.after.score);
                previews.push_back({ { candidate.match.renders, clock.elapsed(), score, score }, std::move(audio) });
                if (previews.size() == ui::PrismPanelModel::maximumPreviews)
                    break;
            }
            const std::lock_guard lock(mutex);
            result.previews = std::move(previews);
            result.changed = true;
        };
    }

    template<class Request, class Matcher>
    void search(Request request, const Matcher& matcher, bool scratch, std::size_t launch,
                const std::vector<std::filesystem::path>& factory, const PrismCandidateRenderer& renderer,
                const std::function<bool()>& current, const std::function<bool()>& cancelled)
    {
        auto& result = results[scratch];
        Outcome outcome;
        const auto run = [&] {
            if (!matcher) {
                outcome.error = scratch ? kScratchModelUnavailable : kMatchModelUnavailable;
                return;
            }
            std::vector<Trial> pending;
            observe(request, result, launch, pending);
            auto proposed = timedMatch(matcher, request, factory, renderer, current, cancelled, clock,
                outcome.timedOut, outcome.kept, [&](const PrismPairMatchResult& snapshot) {
                    const std::lock_guard lock(mutex);
                    result.latest.snapshot = snapshot;
                    result.changed = true;
                });
            if (!current()) {
                outcome.stale = true;
                return;
            }
            if ((cancelled() || outcome.timedOut || outcome.kept) && (!proposed || !proposed->candidateDocument)) {
                outcome.cancelled = true;
                return;
            }
            if (!proposed) {
                outcome.error = scratch ? kScratchModelUnavailable : kMatchModelUnavailable;
                return;
            }
            auto& match = *proposed;
            switch (match.status) {
            case PrismFieldMatchStatus::Improved:
            case PrismFieldMatchStatus::NoImprovement:
            case PrismFieldMatchStatus::FieldInactive:
                outcome.ready = true;
                break;
            case PrismFieldMatchStatus::Cancelled:
                outcome.cancelled = true;
                outcome.ready = match.candidateDocument != nullptr;
                break;
            case PrismFieldMatchStatus::Stale:
                outcome.stale = true;
                break;
            case PrismFieldMatchStatus::InvalidInput:
            case PrismFieldMatchStatus::RenderFailed:
                outcome.error = (juce::String(pair ? "PRISM cannot match both clips. " : "PRISM cannot match this stem. ")
                                 + fromUtf8(match.error)).trimEnd();
                break;
            }
            if constexpr (std::is_same_v<Request, PrismFieldMatchRequest>)
                outcome.match = std::move(match);
            else
                outcome.pair = std::move(match);
            const auto& document = pair ? outcome.pair.candidateDocument : outcome.match.candidateDocument;
            if (reference && outcome.ready && document && !outcome.cancelled) {
                const auto& render = pair ? outcome.pair.render[launch] : outcome.match.render;
                auto candidate = renderer(*document, render, cancelled);
                if (candidate.ok() && candidate.frames == reference->frames) {
                    auto source = *reference;
                    levelPrismAudition(source, candidate);
                    outcome.referenceAudio = std::make_shared<const PrismRenderAudio>(std::move(source));
                    outcome.candidateAudio = std::make_shared<const PrismRenderAudio>(std::move(candidate));
                }
            }
        };
        try {
            run();
        } catch (...) {
            outcome.error = kJobStopped;
        }
        const std::lock_guard lock(mutex);
        result.latest = std::move(outcome);
        result.changed = true;
    }
};

PrismController::PrismController(ui::AppShell& shell, std::filesystem::path cacheRoot,
                                 std::filesystem::path toolManifest, PrismProcessRunner processRunner,
                                 PrismSeparator separator, PrismNoteAnalyzer analyzer,
                                 PrismPresetSource presetSource, PrismCandidateRenderer renderer,
                                 PrismCandidateSaver saver, PrismAuditionOutput audition,
                                 PrismCandidateEditor editor, PrismJobOwner owner,
                                 PrismSeparationModelId separationModel, PrismYouTubeHttpsTransport httpsTransport,
                                 PrismYouTubeBrowser browser, PrismSeparator deformerSeparator,
                                 PrismSeparationModelId deformerModel,
                                 PrismFactoryPresetSource factoryPresets,
                                 PrismJointMatchers jointMatchers)
    : shell_(shell),
      cache_(std::move(cacheRoot)),
      records_(cache_.root(), owner.known() ? owner : currentPrismJobOwner()),
      runner_(static_cast<std::uint32_t>(juce::SystemStats::getNumCpus())),
      importer_(cache_, runner_),
      manifest_(std::move(toolManifest)),
      process_(std::move(processRunner)),
      separator_(std::move(separator)),
      analyzer_(std::move(analyzer)),
      presetSource_(std::move(presetSource)),
      renderer_(std::move(renderer)),
      saver_(std::move(saver)),
      audition_(std::move(audition)),
      editor_(std::move(editor)),
      separationModel_(std::move(separationModel)),
      deformerSeparator_(std::move(deformerSeparator)),
      deformerModel_(std::move(deformerModel)),
      factoryPresets_(std::move(factoryPresets)),
      jointMatchers_(std::move(jointMatchers)),
      inbox_(std::make_shared<Inbox>()),
      httpsTransport_(std::move(httpsTransport)),
      account_(std::make_shared<const PrismYouTubeAccount>(cache_.root())),
      browser_(std::move(browser))
{
    signInPage_.onCancel = [this] { closeSignIn(false); };
    panel_.setActionCallback([this](const ui::PrismAction& action) { act(action); });
    tray_.setActionCallback([this](const ui::PrismAction& action) { act(action); });
    model_.canChooseSeparator = static_cast<bool>(deformerSeparator_);
    model_.canChooseMatchMode = static_cast<bool>(jointMatchers_.scratchField);
    if (jointMatchers_.field && jointMatchers_.scratchField)
        model_.matchMode = "both";
    shell_.setPrismCallback([this] { open(); });
    shell_.setPageCallback([this] { pageChanged(); });
    // The record thread reads the folder, so the tray can show an interrupted separation before PRISM opens.
    if (!cache_.root().empty()) {
        records_.scan();
        scanning_ = true;
        startTimer(kDrainIntervalMs);
    }
}

PrismController::~PrismController()
{
    stopTimer();
    if (matchRun_ && matchRun_->token == activeToken_) {
        runner_.cancel(activeJob_);
        matchRun_->clock.finish();
    }
    stopAudition();
    stopListening();
    shell_.setPrismCallback({});
    shell_.setPageCallback({});
    shell_.setJobTray(nullptr);
    shell_.setPrismJobCount(0);
    signInPage_.setBrowser(nullptr);
    signInSession_.reset();
    refreshSession_.reset();
    clearSession_.reset();
    retiredSessions_.clear();
    if (shell_.page() == &panel_ || shell_.page() == &signInPage_)
        shell_.setPage(nullptr, {});
}

void PrismController::open()
{
    if (shell_.page() == &panel_)
        return;
    refreshTokenSettings();
    if (!listed_)
    {
        listCachedSources();
        checkTools();
        checkAccount();
    }
    shell_.setSelectedTab(ui::EditorTab::Prism);
    shell_.setPage(&panel_, ui::editorTabName(ui::EditorTab::Prism));
}

// Each page change in the shell comes here. The editor tabs, INSTALL, and PRESETS all replace the PRISM page through
// AppShell::setPage, so this one check sees every way to leave it.
void PrismController::pageChanged()
{
    // Another page replaces the sign-in page, as Cancel does.
    if (signInSession_ != nullptr && shell_.page() != &signInPage_)
        closeSignIn(false);
    const auto shown = shell_.page() == &panel_;
    if (shown_ && !shown) {
        // The audio and a pending note render stop with the page. The other jobs continue, and the tray shows them.
        stopAudition();
        stopListening();
        model_.listen.marking = false;
        publish();
    }
    shown_ = shown;
    updateTray();
}

void PrismController::useTokenSettings(std::function<void()> openSettings, PrismTokenStore tokens)
{
    openTokenSettings_ = std::move(openSettings);
    tokens_ = std::move(tokens);
    refreshTokenSettings();
}

void PrismController::refreshTokenSettings()
{
    const bool needsToken = openTokenSettings_ && tokens_.needed(cache_, noteModel_);
    if (model_.needsHuggingFaceToken != needsToken) {
        model_.needsHuggingFaceToken = needsToken;
        publish();
    }
}

void PrismController::useMatchSettings(juce::PropertySet& settings)
{
    matchSettings_ = &settings;
    const auto size = settings.getValue(kNoteModelKey);
    selectNoteModel(size == "0" ? 0 : size == "1" ? 1 : 2);
    const auto seconds = settings.getIntValue(kMatchSecondsKey);
    model_.matchSeconds = seconds > 0 && seconds <= ui::PrismPanelModel::maximumMatchSeconds
        ? seconds : ui::PrismPanelModel::defaultMatchSeconds;
    publish();
}

void PrismController::selectNoteModel(int index)
{
    if (noteModelLocked() || !juce::isPositiveAndBelow(index, 3) || index == static_cast<int>(noteModel_))
        return;
    noteModel_ = static_cast<PrismNoteModel>(index);
    if (matchSettings_)
        matchSettings_->setValue(kNoteModelKey, index);
    // Notes and matches came from the previous model. Each clip keeps its range, stems, and selected stem.
    const auto dropNotes = [this](ClipState& clip) {
        ClipState kept;
        kept.start = clip.start;
        kept.end = clip.end;
        kept.deformer = clip.deformer;
        kept.stems = std::move(clip.stems);
        kept.selectedStem = clip.selectedStem;
        kept.revision = ++clipRevision_;
        clip = std::move(kept);
    };
    if (busy()) {
        // The notes or match job of the selected stem stops. The finish selects the stem again with the new model.
        for (std::size_t index = 0; index < clips_.size(); ++index)
            if (index != selectedClip_)
                dropNotes(clips_[index]);
        noteAnalysis_ = {};
        if (pendingStem_.isEmpty())
            pendingStem_ = model_.selectedStem;
        if (!jobCancelling_) {
            runner_.cancel(activeJob_);
            jobCancelling_ = true;
            model_.activity = "Cancelling";
        }
        refreshTokenSettings();
        publish();
        return;
    }
    if (!clips_.empty()) {
        leavePair();
        stopListening();
        clearMatch();
        stash();
        for (auto& clip : clips_)
            dropNotes(clip);
        restore(selectedClip_);
    }
    refreshTokenSettings();
    publish();
    if (!clips_.empty() && !selectedStemPath().empty())
        startNoteAnalysis();
}

bool PrismController::noteModelLocked() const noexcept
{
    return busy() && !(stemJob() && (!jobCancelling_ || pendingStem_.isNotEmpty()));
}

// A new job can use the slot as soon as the old worker wakes. Its late results carry the retired token.
void PrismController::retirePausedMatch()
{
    if (!model_.matchPaused || !matchRun_)
        return;
    runner_.cancel(activeJob_);
    matchRun_->clock.finish();
    stopAudition();
    matchRun_.reset();
    previousPairRun_.reset();
    runningPairStart_ = {};
    pairKeepPrevious_ = false;
    activeJob_ = activeToken_ = 0;
    activeKind_ = JobKind::None;
    activeSource_.clear();
    model_.state = ui::PrismImportState::Idle;
    model_.match.timeLimitNotice.clear();
    model_.activity.clear();
    model_.activityDetail.clear();
    finishJob(ui::PrismJobState::Stopped, kJobCancelled);
    publish();
}

void PrismController::act(const ui::PrismAction& action)
{
    if (model_.matchPaused) {
        switch (action.kind) {
        case ui::PrismActionKind::RetryInterrupted:
        case ui::PrismActionKind::Search:
        case ui::PrismActionKind::ImportResult:
        case ui::PrismActionKind::MarkClip:
        case ui::PrismActionKind::MarkPoint:
        case ui::PrismActionKind::SelectClip:
        case ui::PrismActionKind::AddClip:
        case ui::PrismActionKind::SelectSeparator:
        case ui::PrismActionKind::SeparateClips:
        case ui::PrismActionKind::MatchBothClips:
        case ui::PrismActionKind::SignIn:
        case ui::PrismActionKind::SignOut:
            retirePausedMatch();
            break;
        default:
            break;
        }
    }
    switch (action.kind) {
    case ui::PrismActionKind::OpenHuggingFaceSettings:
        if (openTokenSettings_)
            openTokenSettings_();
        return;
    case ui::PrismActionKind::OpenFile: {
        chooser_ = std::make_unique<juce::FileChooser>("Open a WAV file", juce::File(), "*.wav");
        const auto safe = juce::Component::SafePointer<ui::PrismPanel>(&panel_);
        chooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, safe](const juce::FileChooser& chooser) {
                const auto file = chooser.getResult();
                if (safe != nullptr && file != juce::File())
                    startImport(std::filesystem::u8path(file.getFullPathName().toStdString()));
            });
        return;
    }
    case ui::PrismActionKind::DropFile:
        startImport(std::filesystem::u8path(action.value.toStdString()));
        return;
    case ui::PrismActionKind::Cancel:
        // The job tray names its job, so a late click cannot cancel the job that started after it.
        if (activeJob_ != 0 && (action.value.isEmpty() || action.value == juce::String(activeJob_))) {
            pendingStem_.clear();
            if (activeKind_ == JobKind::Note)
                noteToken_ = 0;
            if (activeKind_ == JobKind::Local)
                importer_.cancel(activeJob_);
            else
                runner_.cancel(activeJob_);
            jobCancelling_ = true;
            model_.activity = "Cancelling";
            publish();
        }
        return;
    case ui::PrismActionKind::CloseJobs:
        trayClosed_ = true;
        updateTray();
        return;
    case ui::PrismActionKind::CloseInterrupted:
        if (interrupted_ && action.value == interrupted_->id) {
            records_.clear(interrupted_->id.toStdString());
            interrupted_.reset();
            interruptedRetry_.reset();
            interruptedSource_.clear();
            updateTray();
        }
        return;
    case ui::PrismActionKind::RemoveSource:
        askRemove(action.value);
        return;
    case ui::PrismActionKind::RetryInterrupted:
        startRetry(action.value);
        return;
    case ui::PrismActionKind::SelectSource: {
        const auto found = std::find_if(recent_.begin(), recent_.end(), [&action](const PrismLocalSource& source) {
            return fromUtf8(source.sourceId) == action.value;
        });
        if (found != recent_.end())
            startReopen(action.value, fromUtf8(found->displayName));
        return;
    }
    case ui::PrismActionKind::Search:
        startSearch(action.value);
        return;
    case ui::PrismActionKind::SelectResult:
        if (busy() || model_.youtube.state != ui::PrismYouTubeState::Ready)
            return;
        if (std::any_of(results_.begin(), results_.end(), [&action](const PrismYouTubeCombinedSearchItem& item) {
                return fromUtf8(item.videoId) == action.value;
            })) {
            model_.youtube.selectedId = action.value;
            model_.youtube.message.clear();
            publish();
        }
        return;
    case ui::PrismActionKind::ImportResult:
        startYouTubeImport(action.value);
        return;
    case ui::PrismActionKind::MarkClip:
        markClip(action.value);
        return;
    case ui::PrismActionKind::SeparateClips:
        separateClips();
        return;
    case ui::PrismActionKind::PlaySource:
        playSource();
        return;
    case ui::PrismActionKind::Seek:
        seekSource(action.value);
        return;
    case ui::PrismActionKind::MarkPoint:
        markPoint();
        return;
    case ui::PrismActionKind::CancelMark:
        if (model_.listen.marking) {
            model_.listen.marking = false;
            publish();
        }
        return;
    case ui::PrismActionKind::PlayClip:
        playClip(action.value);
        return;
    case ui::PrismActionKind::PlayStem:
        playStem();
        return;
    case ui::PrismActionKind::SelectClip:
        selectClip(action.value);
        return;
    case ui::PrismActionKind::AddClip:
        addClip();
        return;
    case ui::PrismActionKind::MatchBothClips:
        startPairMatch();
        return;
    case ui::PrismActionKind::StartMatch:
        if (model_.canStartMatch)
            startMatch();
        return;
    case ui::PrismActionKind::SelectResultMode:
        if (model_.canSwitchResult && action.value != model_.resultMode
            && (action.value == "factory" || action.value == "scratch")) {
            if (!runCurrent()) {
                dropStaleMatch();
                publish();
                return;
            }
            stopAudition();
            matchRun_->results[model_.resultMode == "scratch"].savedName = model_.match.savedName;
            model_.resultMode = action.value;
            readMatch(true);
        }
        return;
    case ui::PrismActionKind::SelectSeparator:
        selectSeparator(action.value);
        return;
    case ui::PrismActionKind::SelectMatchMode:
        selectMatchMode(action.value);
        return;
    case ui::PrismActionKind::SelectNoteModel:
        if (action.value == "small" || action.value == "medium" || action.value == "large")
            selectNoteModel(action.value == "small" ? 0 : action.value == "medium" ? 1 : 2);
        return;
    case ui::PrismActionKind::SetMatchSeconds:
        if (action.seconds > 0 && action.seconds <= ui::PrismPanelModel::maximumMatchSeconds
            && action.seconds != model_.matchSeconds) {
            model_.matchSeconds = action.seconds;
            if (matchSettings_)
                matchSettings_->setValue(kMatchSecondsKey, action.seconds);
            publish();
        }
        return;
    case ui::PrismActionKind::PreviewImprovement:
        if (matchRun_ && model_.canPlayReference && action.run == model_.activeMatchRun
            && (action.value.isEmpty() || action.value == model_.resultMode)
            && runCurrent()) {
            if (!action.render) {
                stopAudition();
            } else {
                std::shared_ptr<const PrismRenderAudio> audio;
                {
                    const std::lock_guard lock(matchRun_->mutex);
                    const auto& result = matchRun_->results[model_.resultMode == "scratch"];
                    for (const auto& preview : result.previews)
                        if (preview.point.renders == action.render)
                            audio = preview.audio;
                    for (const auto& trial : result.trials)
                        if (trial.render == action.render)
                            audio = trial.audio;
                }
                if (!audio)
                    return;
                stopListening();
                stopAudition();
                const auto error = audition_.play(*audio, 0, false);
                model_.match.playError = fromUtf8(error);
                if (error.empty())
                    model_.playingRender = action.render;
                startTimer(kDrainIntervalMs);
            }
            publish();
        }
        return;
    case ui::PrismActionKind::ExtendMatch:
    case ui::PrismActionKind::ContinueMatch:
    case ui::PrismActionKind::StopAndKeep:
        if (matchRun_ && action.run == activeToken_ && action.run == matchRun_->token && !jobCancelling_
            && !rejectMatch_ && (activeKind_ == JobKind::Pair ? pairCurrent(runningPairStart_) : matchCurrent(matchStart_))) {
            if (matchRun_->clock.change(action.kind)) {
                if (action.kind == ui::PrismActionKind::StopAndKeep)
                    model_.activity = "Keeping the best completed candidate";
                else
                    model_.activity = jobTitle_;
                publish();
            }
        }
        return;
    case ui::PrismActionKind::SelectStem:
        selectStem(action.value);
        return;
    case ui::PrismActionKind::SaveCandidate:
        saveCandidate();
        return;
    case ui::PrismActionKind::OpenCandidate:
        openCandidate();
        return;
    case ui::PrismActionKind::HighlightControl:
        if (editor_.focus && action.value.isNotEmpty())
            editor_.focus(action.value.toStdString());
        return;
    case ui::PrismActionKind::DiscardCandidate:
        // The editor ignores an attachment that no longer owns it, so a late click leaves a newer preset alone.
        if (model_.match.state == ui::PrismMatchState::Opened && editor_.discard)
            editor_.discard(opened_);
        if (model_.match.state == ui::PrismMatchState::Opened && editor_.owns && !editor_.owns(opened_)) {
            dropStaleMatch();
            publish();
        }
        return;
    case ui::PrismActionKind::PlayReference:
        if (matchRun_ && model_.canPlayReference && (busy() || !model_.match.canPlay) && runCurrent()) {
            stopListening();
            stopAudition();
            const auto error = audition_.play(*matchRun_->reference, 0, loop_);
            model_.match.playError = fromUtf8(error);
            if (error.empty())
                model_.match.playing = ui::PrismAuditionState::Reference;
            startTimer(kDrainIntervalMs);
            publish();
            return;
        }
        play(ui::PrismAuditionState::Reference);
        return;
    case ui::PrismActionKind::PlayCandidate:
        play(ui::PrismAuditionState::Candidate);
        return;
    case ui::PrismActionKind::StopPlayback:
        stopAudition();
        publish();
        return;
    case ui::PrismActionKind::SetLoop:
        setLoop(action.value == "1");
        return;
    case ui::PrismActionKind::SignIn:
        startSignIn();
        return;
    case ui::PrismActionKind::SignOut:
        startSignOut();
        return;
    case ui::PrismActionKind::PlayNote:
        playNote(action.value);
        return;
    }
}

std::uint64_t PrismController::submit(JobKind kind, std::function<Outcome(const std::function<bool()>&)> work,
                                      PrismJobClass jobClass)
{
    const auto token = ++nextToken_;
    auto inbox = inbox_;
    const auto id = runner_.submit(jobClass,
                                   [token, inbox, work = std::move(work)](const PrismJobCancellation& cancellation) {
                                       auto outcome = work([&cancellation] { return cancellation.requested(); });
                                       outcome.token = token;
                                       const std::lock_guard lock(inbox->mutex);
                                       inbox->outcomes.push_back(std::move(outcome));
                                   });
    if (id == 0) {
        // The runner stops only during shutdown. The next drain shows the failure, so the panel never waits.
        Outcome refused;
        refused.token = token;
        refused.error = kJobStopped;
        const std::lock_guard lock(inbox_->mutex);
        inbox_->outcomes.push_back(std::move(refused));
    } else {
        jobTokens_.emplace(id, token);
    }
    if (kind != JobKind::None) {
        activeJob_ = id == 0 ? kRefusedJob : id;
        activeKind_ = kind;
        activeToken_ = token;
        const bool sourceJob = kind == JobKind::Separate || kind == JobKind::Analyze
            || kind == JobKind::Match || kind == JobKind::Pair || kind == JobKind::Note;
        activeSource_ = sourceJob ? model_.sourceId.toStdString() : std::string();
    }
    startTimer(kDrainIntervalMs);
    return token;
}

void PrismController::begin(JobKind kind, const juce::String& activity, const juce::String& detail)
{
    if (kind == JobKind::Separate || kind == JobKind::Retry || kind == JobKind::Analyze
        || kind == JobKind::Tools || kind == JobKind::YouTube)
        modelJobStart_ = std::chrono::steady_clock::now();
    if (kind == JobKind::Match || kind == JobKind::Pair) {
        model_.match.timeLimitNotice.clear();
        model_.match.scores.clear();
    }
    jobTitle_ = activity;
    jobDetail_ = detail;
    jobCancelling_ = false;
    model_.state = ui::PrismImportState::Importing;
    model_.activity = activity;
    model_.activityDetail = detail;
    model_.activityProgress = -1.0;
    model_.error.clear();
    publish();
}

void PrismController::checkTools()
{
    if (manifest_.empty() || cache_.root().empty())
        return;
    // The search shows at once. The check only changes the caption, and the first request downloads missing tools.
    model_.youtube.state = ui::PrismYouTubeState::Ready;
    publish();
    const auto manifest = manifest_;
    const auto tools = cache_.path("tools");
    checkToken_ = submit(JobKind::None, [manifest, tools](const std::function<bool()>&) {
        Outcome outcome;
        outcome.ready = loadActivePrismYouTubeToolManifest(manifest, tools).status
            == PrismYouTubeToolManifestStatus::Ready;
        return outcome;
    });
}

void PrismController::startTools(PendingYouTube pending)
{
    pendingYouTube_ = std::move(pending);
    const auto manifest = manifest_;
    const auto tools = cache_.path("tools");
    const auto transport = httpsTransport_;
    submit(JobKind::Tools, [manifest, tools, transport, report = Progress::receiver(progress_)](const std::function<bool()>& cancelled) {
        Outcome outcome;
        const auto result = provisionPrismYouTubeToolsFromNetwork(manifest, tools, cancelled, transport, report);
        outcome.ready = result.status == PrismYouTubeToolProvisionStatus::Ready;
        outcome.cancelled = result.status == PrismYouTubeToolProvisionStatus::Cancelled;
        if (!outcome.ready && !outcome.cancelled)
            outcome.error = provisionError(result);
        return outcome;
    });
    begin(JobKind::Tools, "Downloading the YouTube tools", "yt-dlp, Deno, and FFmpeg download once. PRISM checks each file.");
}

void PrismController::startSearch(const juce::String& query)
{
    const auto text = query.trim();
    if (busy() || text.isEmpty() || model_.youtube.state != ui::PrismYouTubeState::Ready)
        return;
    auto& youtube = model_.youtube;
    youtube.query = text;
    youtube.results.clear();
    youtube.selectedId.clear();
    youtube.message.clear();
    results_.clear();

    // A clean link names one video, so it shows as one row without a search and without the tools.
    const auto videoId = parsePrismYouTubeUrl(text.toStdString());
    if (!videoId.empty()) {
        PrismYouTubeCombinedSearchItem item;
        item.videoId = videoId;
        item.title = linkTitle(videoId).toStdString();
        item.youtubeMusic = text.containsIgnoreCase("music.youtube.com");
        item.youtube = !item.youtubeMusic;
        item.thumbnailUrl = prismYouTubeThumbnailUrl(videoId);
        results_.push_back(std::move(item));
        showResults();
        youtube.selectedId = fromUtf8(videoId);
        publish();
        return;
    }
    if (looksLikeLink(text)) {
        youtube.message = "Paste a link to one YouTube or YouTube Music video.";
        publish();
        return;
    }
    if (!youtube.toolsReady) {
        startTools({ text, {}, {} });
        return;
    }
    runSearch(text);
}

void PrismController::showResults()
{
    auto rows = searchRows(results_);
    for (auto& row : rows) {
        const auto cached = thumbnailCache_.find(row.id.toStdString());
        if (cached != thumbnailCache_.end())
            row.thumbnail = cached->second;
    }
    model_.youtube.results = std::move(rows);
    requestThumbnails();
}

void PrismController::requestThumbnails()
{
    const auto transport = httpsTransport_;
    for (const auto& item : results_) {
        if (item.thumbnailUrl.empty() || thumbnailCache_.count(item.videoId) != 0
            || std::any_of(thumbnailJobs_.begin(), thumbnailJobs_.end(),
                           [&item](const auto& job) { return job.second == item.videoId; }))
            continue;
        // A thumbnail is not a user job, so it has no activity row, no tray entry, and no effect on busy().
        const auto token = submit(JobKind::None, [url = item.thumbnailUrl, transport](const std::function<bool()>& cancelled) {
            Outcome outcome;
            const auto fetched = fetchPrismYouTubeThumbnail(url, cancelled, transport);
            if (fetched.status != PrismYouTubeHttpsStatus::Ready)
                return outcome;
            // Two times the row size keeps the still sharp at 200 percent scale.
            auto decoded = decodeImageBytes(fetched.bytes, ui::tokens::canvas::prism::thumbnailWidth * 2);
            outcome.ready = decoded.ok;
            outcome.thumbnail = std::move(decoded.image);
            return outcome;
        });
        // submit gives a nonzero token also when the runner refuses the job. The failed outcome then removes this entry.
        if (token != 0)
            thumbnailJobs_.emplace(token, item.videoId);
    }
}

void PrismController::checkAccount()
{
    if (!browser_ || cache_.root().empty() || accountToken_ != 0)
        return;
    const auto account = account_;
    accountToken_ = submit(JobKind::None, [account](const std::function<bool()>&) {
        Outcome outcome;
        outcome.signedIn = account->status().signedIn;
        outcome.fromBrowser = outcome.signedIn && account->savedFromBrowser();
        outcome.ready = true;
        return outcome;
    });
}

// The sign-in page shows the Google sign-in in a browser view with its own profile, as the sign-in window of Mizan
// does. Each cookie read checks for an active YouTube sign-in. The first one is saved, and the page closes.
void PrismController::startSignIn()
{
    if (!browser_ || cache_.root().empty() || signInSession_ != nullptr || busy())
        return;
    signInPage_.setStatus(ui::YouTubeSignInPage::startText);
    signInSession_ = browser_(account_->browserProfile(), PrismBrowserMode::SignIn,
                              { [this](std::vector<win::BrowserCookie> cookies) { signInCookies(std::move(cookies)); },
                                [this](bool started) {
                                    if (!started && signInSession_ != nullptr)
                                        signInPage_.setStatus("The sign-in page cannot start. Select Cancel and try again.");
                                } });
    if (signInSession_ == nullptr)
        return;
    signInPage_.setBrowser(signInSession_->view());
    shell_.setPage(&signInPage_, ui::editorTabName(ui::EditorTab::Prism));
}

void PrismController::signInCookies(std::vector<win::BrowserCookie> cookies)
{
    if (signInSession_ == nullptr || saveToken_ != 0
        || !prismYouTubeSessionReady(cookies, juce::Time::currentTimeMillis() / 1000))
        return;
    signInPage_.setStatus("Saving your YouTube sign-in.");
    const auto account = account_;
    saveToken_ = submit(JobKind::None, [account, cookies = std::move(cookies)](const std::function<bool()>&) {
        Outcome outcome;
        outcome.ready = account->save(cookies).ok;
        return outcome;
    });
}

void PrismController::closeSignIn(bool completed)
{
    signInPage_.setBrowser(nullptr);
    retire(signInSession_);
    saveToken_ = 0;
    auto& youtube = model_.youtube;
    auto retry = std::exchange(signInImport_, std::nullopt);
    if (completed) {
        youtube.signInNeeded = false;
        youtube.message.clear();
        if (model_.state == ui::PrismImportState::Failed) {
            model_.state = ui::PrismImportState::Idle;
            model_.error.clear();
        }
    } else {
        youtube.message = "The YouTube sign-in was not completed.";
        retry.reset();
    }
    if (shell_.page() == &signInPage_)
        open();
    publish();
    // As Mizan does after a sign-in, the import that asked for it runs again.
    if (retry && !busy() && youtube.toolsReady)
        runYouTubeImport(retry->videoId, retry->displayName);
}

// Sign out deletes the saved sign-in, then the cookies of the sign-in profile, as Mizan does.
void PrismController::startSignOut()
{
    if (cache_.root().empty() || signOutToken_ != 0 || busy())
        return;
    const auto account = account_;
    signOutToken_ = submit(JobKind::None, [account](const std::function<bool()>&) {
        Outcome outcome;
        outcome.ready = account->signOut().ok;
        return outcome;
    });
    model_.youtube.signInNeeded = false;
    retire(refreshSession_);
    if (browser_ && clearSession_ == nullptr)
        clearSession_ = browser_(account_->browserProfile(), PrismBrowserMode::Clear,
                                 { {}, [this](bool) { retire(clearSession_); } });
}

void PrismController::retire(std::unique_ptr<PrismBrowserSession>& session)
{
    if (session == nullptr)
        return;
    retiredSessions_.push_back(std::move(session));
    startTimer(kDrainIntervalMs);
}

void PrismController::runSearch(const juce::String& text)
{
    const auto manifest = manifest_;
    const auto tools = cache_.path("tools");
    const auto process = process_;
    submit(JobKind::Search, [manifest, tools, process, query = text.toStdString()](const std::function<bool()>& cancelled) {
        Outcome outcome;
        const auto active = loadActivePrismYouTubeToolManifest(manifest, tools);
        if (active.status != PrismYouTubeToolManifestStatus::Ready) {
            outcome.toolsMissing = true;
            return outcome;
        }
        auto result = searchPrismYouTubeAndMusic(active.tools, query, cancelled, process);
        outcome.ready = result.status == PrismYouTubeSearchStatus::Ready;
        outcome.cancelled = result.status == PrismYouTubeSearchStatus::Cancelled;
        if (result.status == PrismYouTubeSearchStatus::InvalidQuery)
            outcome.error = "Type a shorter search on one line.";
        else if (!outcome.ready && !outcome.cancelled)
            outcome.error = "YouTube search failed. Make sure that you are online, then search again.";
        outcome.items = std::move(result.items);
        return outcome;
    });
    begin(JobKind::Search, "Searching YouTube for \"" + text + "\"", "Only the search text goes to YouTube and YouTube Music.");
}

void PrismController::startYouTubeImport(const juce::String& videoId)
{
    if (busy() || cache_.root().empty() || model_.youtube.state != ui::PrismYouTubeState::Ready)
        return;
    const auto found = std::find_if(results_.begin(), results_.end(), [&videoId](const PrismYouTubeCombinedSearchItem& item) {
        return fromUtf8(item.videoId) == videoId;
    });
    if (found == results_.end())
        return;
    auto& youtube = model_.youtube;
    youtube.selectedId = videoId;
    youtube.message.clear();
    const auto name = displayTitle(found->title);
    if (!youtube.toolsReady) {
        startTools({ {}, found->videoId, name });
        return;
    }
    runYouTubeImport(found->videoId, name);
}

void PrismController::runYouTubeImport(const std::string& videoId, const std::string& displayName)
{
    const PrismYouTubeImportRequest request { videoId, displayName, true };
    const auto manifest = manifest_;
    const auto tools = cache_.path("tools");
    const auto staging = cache_.path("staging");
    const auto process = process_;
    auto* cache = &cache_;
    const auto account = account_;
    importing_ = PendingYouTube { {}, videoId, displayName };
    submit(JobKind::YouTube, [manifest, tools, staging, process, request, cache, account,
                              report = Progress::receiver(progress_)](const std::function<bool()>& cancelled) {
        Outcome outcome;
        const auto active = loadActivePrismYouTubeToolManifest(manifest, tools);
        if (active.status != PrismYouTubeToolManifestStatus::Ready) {
            outcome.toolsMissing = true;
            return outcome;
        }
        auto result = importPrismYouTubeWav(*cache, staging, request, active.tools, cancelled, process, account.get(), report);
        outcome.ready = result.status == PrismYouTubeImportStatus::Ready && result.source != nullptr;
        outcome.cancelled = result.status == PrismYouTubeImportStatus::Cancelled;
        outcome.signInRequired = result.status == PrismYouTubeImportStatus::SignInRequired;
        if (!outcome.ready && !outcome.cancelled)
            outcome.error = result.status == PrismYouTubeImportStatus::ProcessError
                ? juce::String("The download failed. YouTube can refuse a recording, or it can be longer than 10 minutes.")
                : fromUtf8(result.error);
        outcome.source = std::move(result.source);
        return outcome;
    });
    begin(JobKind::YouTube, "Importing " + fromUtf8(request.displayName), "Downloading the audio and converting it to WAV.");
}

// A mark changes only the clip. Separate starts the separation, so the user can listen and change the clips first.
void PrismController::markClip(const juce::String& range)
{
    model_.listen.marking = false;
    if (busy() || model_.sourceId.isEmpty() || cache_.root().empty())
        return;
    const auto dash = range.indexOfChar('-');
    if (dash <= 0)
        return;
    const auto start = static_cast<std::uint64_t>(range.substring(0, dash).getLargeIntValue());
    const auto end = static_cast<std::uint64_t>(range.substring(dash + 1).getLargeIntValue());
    const auto limit = static_cast<std::uint64_t>(model_.sampleRate * ui::PrismPanel::maximumClipSeconds);
    if (start >= end || end > model_.frameCount || end - start > limit)
        return;
    // Each clip is a separate input. A clip that overlaps or touches another clip would join two passages.
    for (std::size_t index = 0; index < clips_.size(); ++index) {
        const auto& other = clips_[index];
        if (index == selectedClip_ || other.start == other.end || start > other.end || end < other.start)
            continue;
        model_.state = ui::PrismImportState::Failed;
        model_.error = "Clip " + juce::String(static_cast<int>(selectedClip_ + 1)) + " touches clip "
            + juce::String(static_cast<int>(index + 1)) + ". Leave a gap between the clips, then mark it again.";
        publish();
        return;
    }
    leavePair();
    if (clips_.empty()) {
        clips_.emplace_back();
        selectedClip_ = 0;
    }
    const bool deformer = model_.separator == "deformer" && deformerSeparator_;
    clips_[selectedClip_].start = start;
    clips_[selectedClip_].end = end;
    clips_[selectedClip_].deformer = deformer;
    touchClip();

    model_.clipStart = start;
    model_.clipEnd = end;
    model_.stems.clear();
    model_.selectedStem.clear();
    stems_ = {};
    noteAnalysis_ = {};
    clearMatch();
    showNotes(ui::PrismNotesState::None);
    if (model_.state == ui::PrismImportState::Failed) {
        model_.state = ui::PrismImportState::Idle;
        model_.error.clear();
    }
    // The new clip plays once, so the user hears what the mark holds.
    if (sourceAudio_ != nullptr && audition_.ready()) {
        stopListening();
        playClip(juce::String(static_cast<int>(selectedClip_)));
    } else {
        publish();
    }
}

// Separate runs the marked clips that have no stems for their range and model, one after another. The selected clip
// goes last, so the page ends on the clip that the user looked at, and its stem choice, notes, and match follow.
void PrismController::separateClips()
{
    if (busy() || model_.sourceId.isEmpty() || cache_.root().empty())
        return;
    separationQueue_.clear();
    for (std::size_t index = 0; index < clips_.size(); ++index)
        if (index != selectedClip_ && clipPending(index))
            separationQueue_.push_back(index);
    if (selectedClip_ < clips_.size() && clipPending(selectedClip_))
        separationQueue_.push_back(selectedClip_);
    if (separationQueue_.empty())
        return;
    const auto next = separationQueue_.front();
    separationQueue_.erase(separationQueue_.begin());
    if (next != selectedClip_) {
        stopAudition();
        leavePair();
        stash();
        selectedClip_ = next;
        restore(next);
    }
    runSeparation();
}

bool PrismController::clipPending(std::size_t index) const
{
    if (index >= clips_.size() || clips_[index].start >= clips_[index].end)
        return false;
    return index == selectedClip_ ? stems_.empty() : clips_[index].stems.empty();
}

int PrismController::pendingClips() const
{
    int count = 0;
    for (std::size_t index = 0; index < clips_.size(); ++index)
        count += clipPending(index) ? 1 : 0;
    return count;
}

void PrismController::runSeparation()
{
    if (busy() || selectedClip_ >= clips_.size())
        return;
    const auto start = clips_[selectedClip_].start;
    const auto end = clips_[selectedClip_].end;
    const bool deformer = model_.separator == "deformer" && deformerSeparator_;
    clips_[selectedClip_].deformer = deformer;
    if (!(deformer ? deformerSeparator_ : separator_)) {
        separationQueue_.clear();
        model_.state = ui::PrismImportState::Failed;
        model_.error = "Stem separation is not available in this build of Solstice.";
        publish();
        return;
    }

    auto* cache = &cache_;
    auto* records = &records_;
    const auto separator = deformer ? deformerSeparator_ : separator_;
    const auto sourceId = model_.sourceId.toStdString();
    const PrismSeparationClip clip { start, end };
    separationRecord_ = records_.reserveSeparation();
    submit(
        JobKind::Separate,
        [cache, records, record = separationRecord_, separator, sourceId, clip, report = Progress::receiver(progress_),
         modelId = deformer ? deformerModel_ : separationModel_](const std::function<bool()>& cancelled) {
            // A missing record only hides the Interrupted row after a quit, so a failed write does not stop the job.
            std::optional<PrismSeparationRetry> retry;
            if (modelId)
                retry = PrismSeparationRetry { sourceId, clip.startFrame, clip.endFrame, modelId(),
                                               std::string(prismSeparationRecipe) };
            records->write(record, retry);
            Outcome outcome;
            auto result = separator(*cache, sourceId, clip, cancelled, report);
            outcome.cancelled = result.status == PrismSeparationStatus::Cancelled;
            outcome.ready = result.status == PrismSeparationStatus::Ready && !result.stems.empty()
                && std::none_of(result.stems.begin(), result.stems.end(), [](const auto& path) { return path.empty(); });
            if (!outcome.ready && !outcome.cancelled)
                outcome.error = result.status == PrismSeparationStatus::Ready ? kJobStopped : separationError(result);
            outcome.stems = std::move(result.stems);
            return outcome;
        },
        PrismJobClass::Heavy);
    begin(JobKind::Separate,
          "Separating " + tenthsText(static_cast<double>(start) / model_.sampleRate) + " to "
              + tenthsText(static_cast<double>(end) / model_.sampleRate)
              + (!deformerSeparator_ ? juce::String() : " with "
              + (deformer ? juce::String("DeFormer") : juce::String("HTDemucs"))),
          deformer ? "The first DeFormer separation downloads about 330 MB."
                   : "The first separation downloads a 136 MB model.");
}

// A mode change stops a running match, and the drain runs it again in the new mode.
void PrismController::selectMatchMode(const juce::String& id)
{
    if (!jointMatchers_.scratchField || (id != "factory" && id != "scratch" && id != "both") || id == model_.matchMode)
        return;
    model_.matchMode = id;
    if (activeKind_ == JobKind::Match || activeKind_ == JobKind::Pair) {
        rejectMatch_ = true;
        runner_.cancel(activeJob_);
        jobCancelling_ = true;
        model_.activity = "Cancelling";
    }
    publish();
}

// A model change makes a marked clip wait for Separate again. The separator returns the saved stems of a model at once.
void PrismController::selectSeparator(const juce::String& id)
{
    if (busy() || !deformerSeparator_ || (id != "htdemucs" && id != "deformer") || id == model_.separator)
        return;
    model_.separator = id;
    if (selectedClip_ < clips_.size()) {
        auto& clip = clips_[selectedClip_];
        clip.deformer = id == "deformer";
        if (clip.start < clip.end && !stems_.empty()) {
            leavePair();
            touchClip();
            model_.stems.clear();
            model_.selectedStem.clear();
            stems_ = {};
            noteAnalysis_ = {};
            clearMatch();
            showNotes(ui::PrismNotesState::None);
        }
    }
    publish();
}

// Retry runs the recorded clip of an interrupted separation. It checks the inputs, then claims the record, then
// separates. It changes no panel selection, so the stems wait in the cache for the next mark of the clip.
void PrismController::startRetry(const juce::String& name)
{
    if (busy() || !interrupted_ || name != interrupted_->id || !interruptedRetry_ || !(separator_ || deformerSeparator_)
        || cache_.root().empty())
        return;
    auto to = records_.reserveSeparation();
    if (to.empty())
        return;
    auto* cache = &cache_;
    auto* records = &records_;
    const auto separator = separator_;
    const auto modelId = separationModel_;
    const auto deformerSeparator = deformerSeparator_;
    const auto deformerModel = deformerModel_;
    const auto from = interrupted_->id.toStdString();
    const auto retry = *interruptedRetry_;
    const auto maximumSeconds = static_cast<double>(ui::PrismPanel::maximumClipSeconds);
    retryingRow_ = std::exchange(interrupted_, std::nullopt);
    interruptedRetry_.reset();
    separationRecord_ = to;
    submit(
        JobKind::Retry,
        [cache, records, separator, modelId, deformerSeparator, deformerModel, from, to, retry,
         maximumSeconds, report = Progress::receiver(progress_)](const std::function<bool()>& cancelled) {
            Outcome outcome;
            const auto source = readPrismCachedSource(*cache, retry.sourceId, cancelled);
            if (source.status == PrismLocalImportStatus::Cancelled) {
                outcome.cancelled = true;
                return outcome;
            }
            if (source.status != PrismLocalImportStatus::Ready || source.source == nullptr) {
                outcome.error = kRetryNoSource;
                return outcome;
            }
            const auto& metadata = *source.source;
            const auto limit = static_cast<std::uint64_t>(metadata.sampleRate * maximumSeconds);
            if (retry.end > metadata.frameCount || retry.end - retry.start > limit) {
                outcome.error = kRetryRange;
                return outcome;
            }
            // The record names the model of the separation, so a DeFormer clip retries with DeFormer.
            const bool deformer = deformerSeparator && deformerModel && deformerModel() == retry.model;
            const auto& retrySeparator = deformer ? deformerSeparator : separator;
            if (!retrySeparator || (!deformer && (!modelId || modelId() != retry.model))
                || retry.recipe != prismSeparationRecipe) {
                outcome.error = kRetryModel;
                return outcome;
            }
            // The handle denies writes until the separator returns, so the separator reads the audio that the hash checked.
            const win::HeldReadFile audio(metadata.audioPath);
            const auto hash = audio.sha256();
            if (!hash.status.ok || hash.sha256 != retry.sourceId) {
                outcome.error = kRetryAudio;
                return outcome;
            }
            if (cancelled()) {
                outcome.cancelled = true;
                return outcome;
            }
            if (!records->claim(from, to)) {
                std::error_code error;
                outcome.claimLost = !std::filesystem::exists(cache->path(std::filesystem::path("jobs") / from), error) && !error;
                outcome.error = outcome.claimLost ? kRetryTaken : kRetryRecord;
                return outcome;
            }
            outcome.claimed = true;
            auto result = retrySeparator(*cache, retry.sourceId, { retry.start, retry.end }, cancelled, report);
            outcome.cancelled = result.status == PrismSeparationStatus::Cancelled;
            outcome.ready = result.status == PrismSeparationStatus::Ready && !result.stems.empty()
                && std::none_of(result.stems.begin(), result.stems.end(), [](const auto& path) { return path.empty(); });
            if (!outcome.ready && !outcome.cancelled)
                outcome.error = result.status == PrismSeparationStatus::Ready ? kJobStopped : separationError(result);
            return outcome;
        },
        PrismJobClass::Heavy);
    activeSource_ = retry.sourceId;
    begin(JobKind::Retry, juce::String(std::string(PrismJobRecords::separationLabel)),
          "Retrying the separation that stopped when Solstice closed.");
}

void PrismController::selectStem(const juce::String& id)
{
    const auto listed = std::any_of(model_.stems.begin(), model_.stems.end(),
                                    [&id](const ui::PrismStemRow& stem) { return stem.id == id; });
    if (listed && model_.matchPaused && id != model_.selectedStem)
        retirePausedMatch();
    if (busy()) {
        // The user can replace the stem while PRISM works on its notes or match. That job stops first.
        if (listed && stemJob() && (!jobCancelling_ || pendingStem_.isNotEmpty())
            && (id != model_.selectedStem || pendingStem_.isNotEmpty())) {
            pendingStem_ = id;
            if (!jobCancelling_) {
                runner_.cancel(activeJob_);
                jobCancelling_ = true;
                model_.activity = "Cancelling";
            }
            publish();
        }
        return;
    }
    leavePair();
    if (listed) {
        if (model_.selectedStem == id && noteAnalysis_.status == PrismNoteAnalysisStatus::Ready)
            return;
        if (model_.listen.playing == ui::PrismListenState::Stem)
            stopListening();
        model_.selectedStem = id;
        touchClip();
        noteAnalysis_ = {};
        clearMatch();
        showNotes(ui::PrismNotesState::None);
        publish();
        startNoteAnalysis();
    }
}

void PrismController::selectClip(const juce::String& value)
{
    const auto index = static_cast<std::size_t>(value.getIntValue());
    if (busy() || value.isEmpty() || !value.containsOnly("0123456789") || index >= clips_.size() || index == selectedClip_)
        return;
    stopAudition();
    leavePair();
    stash();
    selectedClip_ = index;
    restore(index);
    publish();
}

// The second slot starts empty. The next MarkClip marks it, and the first clip keeps its results.
void PrismController::addClip()
{
    if (busy() || clips_.size() != 1 || clips_.front().start == clips_.front().end
        || clips_.size() >= static_cast<std::size_t>(ui::PrismPanel::maximumClips))
        return;
    stopAudition();
    stash();
    clips_.emplace_back();
    clips_.back().deformer = model_.separator == "deformer";
    selectedClip_ = clips_.size() - 1;
    restore(selectedClip_);
    publish();
}

void PrismController::stash()
{
    if (selectedClip_ >= clips_.size())
        return;
    auto& clip = clips_[selectedClip_];
    clip.deformer = model_.separator == "deformer";
    clip.stems = stems_;
    clip.selectedStem = model_.selectedStem;
    clip.noteAnalysis = noteAnalysis_;
    clip.notesState = model_.notesState;
    clip.match = match_;
    clip.matchStart = matchStart_;
    clip.matchStem = matchStem_;
    clip.referenceAudio = referenceAudio_;
    clip.candidateAudio = candidateAudio_;
    clip.matchModel = model_.match;
    clip.run = matchRun_;
    clip.resultMode = model_.resultMode;
    clip.matchModel.playing = ui::PrismAuditionState::None;
    clip.matchModel.playError.clear();
    clip.opened = opened_;
}

// Shows the saved results of one clip. No job runs, because a switch needs an idle panel.
void PrismController::restore(std::size_t index)
{
    const auto& clip = clips_[index];
    if (model_.state == ui::PrismImportState::Failed) {
        model_.state = ui::PrismImportState::Idle;
        model_.error.clear();
    }
    model_.clipStart = clip.start;
    model_.clipEnd = clip.end;
    model_.separator = clip.deformer ? "deformer" : "htdemucs";
    stems_ = clip.stems;
    model_.stems = stemRows(stems_);
    model_.selectedStem = clip.selectedStem;
    noteAnalysis_ = clip.noteAnalysis;
    showNotes(clip.notesState);
    match_ = clip.match;
    matchStart_ = clip.matchStart;
    matchStem_ = clip.matchStem;
    referenceAudio_ = clip.referenceAudio;
    candidateAudio_ = clip.candidateAudio;
    model_.match = clip.matchModel;
    matchRun_ = clip.run;
    model_.resultMode = clip.resultMode.isEmpty() ? juce::String("factory") : clip.resultMode;
    opened_ = clip.opened;
    if (model_.match.state == ui::PrismMatchState::Opened)
        startTimer(kDrainIntervalMs);
    else if (showsMatchResult()) {
        // A preset edit while the clip was not selected makes its result old.
        if (presetSource_ && presetSource_().generation != matchStart_.generation)
            dropStaleMatch();
        else
            startTimer(kDrainIntervalMs);
    }
}

void PrismController::clearMatch()
{
    stopAudition();
    matchRun_.reset();
    previousPairRun_.reset();
    matchRevision_->fetch_add(1);
    match_ = {};
    matchStart_ = {};
    matchStem_.clear();
    referenceAudio_.reset();
    candidateAudio_.reset();
    model_.match = {};
    opened_ = 0;
}

// Drops a result whose starting preset or stem changed. The panel asks the user to match again.
void PrismController::dropStaleMatch()
{
    // An old pair result goes away, and the selected clip shows its own result again.
    if (pairShown_) {
        leavePair();
        return;
    }
    stopAudition();
    matchRun_.reset();
    match_ = {};
    referenceAudio_.reset();
    candidateAudio_.reset();
    model_.match = {};
    model_.match.state = ui::PrismMatchState::Stale;
    opened_ = 0;
}

void PrismController::stopAudition()
{
    abCursor_.reset();
    if (activeKind_ == JobKind::Note && noteToken_ != 0) {
        noteToken_ = 0;
        jobCancelling_ = true;
        runner_.cancel(activeJob_);
    }
    if (model_.match.playing == ui::PrismAuditionState::None && !model_.playingRender)
        return;
    if (audition_.ready())
        audition_.stop();
    model_.match.playing = ui::PrismAuditionState::None;
    model_.playingRender = 0;
}

// Reads the whole source on a worker, so Play starts at once later. A newer source drops an older load.
void PrismController::loadSourceAudio(const std::filesystem::path& path)
{
    sourceAudio_.reset();
    sourceToken_ = 0;
    if (path.empty() || !audition_.ready())
        return;
    sourceToken_ = submit(JobKind::None, [path](const std::function<bool()>& cancelled) {
        Outcome outcome;
        auto audio = std::make_shared<PrismRenderAudio>(readPrismSourceAudio(path, cancelled));
        outcome.ready = audio->ok();
        outcome.cancelled = cancelled();
        if (outcome.ready)
            outcome.referenceAudio = std::move(audio);
        else
            outcome.error = fromUtf8(audio->error);
        return outcome;
    });
}

std::uint64_t PrismController::listenPosition()
{
    auto& listen = model_.listen;
    if (listen.playing == ui::PrismListenState::None || !audition_.ready())
        return listen.playhead;
    const auto status = audition_.status();
    if (!status.playing)
        return listen.playhead;
    return std::min<std::uint64_t>(model_.frameCount,
                                   listenOffset_ + static_cast<std::uint64_t>(std::llround(static_cast<double>(status.frame) * listenScale_)));
}

void PrismController::startListening(ui::PrismListenState state, std::shared_ptr<const PrismRenderAudio> audio,
                                     std::size_t start, std::uint64_t offset, double scale, int clip)
{
    auto& listen = model_.listen;
    if (audio == nullptr || !audio->ok() || !audition_.ready())
        return;
    // The transport and A/B share one output, so the A/B audio and a waiting note stop first.
    stopAudition();
    const auto error = audition_.play(*audio, std::min(start, audio->frames - 1), false);
    listen.error = fromUtf8(error);
    if (!error.empty()) {
        if (listen.playing != ui::PrismListenState::None)
            audition_.stop();
        listen.playing = ui::PrismListenState::None;
        listen.paused = false;
        publish();
        return;
    }
    listenOffset_ = offset;
    listenScale_ = scale;
    listen.playing = state;
    listen.paused = false;
    listen.clip = clip;
    listen.playhead = offset + static_cast<std::uint64_t>(std::llround(static_cast<double>(start) * scale));
    startTimer(kDrainIntervalMs);
    publish();
}

void PrismController::stopListening()
{
    auto& listen = model_.listen;
    stemToken_ = 0;
    if (listen.playing == ui::PrismListenState::None)
        return;
    listen.playhead = listenPosition();
    if (audition_.ready())
        audition_.stop();
    listen.playing = ui::PrismListenState::None;
    listen.paused = false;
    listen.clip = -1;
}

// Play continues the source from the playhead, and Pause keeps the playhead. A clip or a stem gives way to the source.
void PrismController::playSource()
{
    auto& listen = model_.listen;
    if (sourceAudio_ == nullptr || !audition_.ready())
        return;
    if (listen.playing == ui::PrismListenState::Source) {
        if (!listen.paused) {
            listen.playhead = listenPosition();
            if (audition_.pause) {
                audition_.pause(true);
                listen.paused = true;
            } else {
                stopListening();
            }
            publish();
            return;
        }
        if (audition_.pause && audition_.status().playing) {
            audition_.pause(false);
            listen.paused = false;
            startTimer(kDrainIntervalMs);
            publish();
            return;
        }
    }
    stopListening();
    // A playhead at the end starts the source again from its first frame.
    const auto start = listen.playhead + 1 >= sourceAudio_->frames ? std::uint64_t { 0 } : listen.playhead;
    startListening(ui::PrismListenState::Source, sourceAudio_, static_cast<std::size_t>(start), 0, 1.0, -1);
}

void PrismController::seekSource(const juce::String& value)
{
    auto& listen = model_.listen;
    if (model_.sourceId.isEmpty() || model_.frameCount == 0 || value.isEmpty() || !value.containsOnly("0123456789"))
        return;
    const auto frame = std::min<std::uint64_t>(static_cast<std::uint64_t>(value.getLargeIntValue()), model_.frameCount - 1);
    if (listen.playing == ui::PrismListenState::Source) {
        if (audition_.seek) {
            audition_.seek(static_cast<std::size_t>(frame));
        } else {
            const auto paused = listen.paused;
            stopListening();
            listen.playhead = frame;
            if (!paused)
                startListening(ui::PrismListenState::Source, sourceAudio_, static_cast<std::size_t>(frame), 0, 1.0, -1);
            else
                publish();
            return;
        }
    } else if (listen.playing != ui::PrismListenState::None) {
        // A seek during a clip or a stem ends it, and the next Play starts the source at the new playhead.
        stopListening();
        listen.playhead = frame;
        publish();
        return;
    }
    listen.playhead = frame;
    panel_.setPlayhead(frame);
}

// The first Space sets the clip start at the playhead, and the second Space sets the end and marks the clip.
void PrismController::markPoint()
{
    auto& listen = model_.listen;
    if (model_.sourceId.isEmpty() || model_.frameCount == 0)
        return;
    if (busy()) {
        listen.error = "Wait for the job to end, then mark the clip.";
        publish();
        return;
    }
    const auto frame = listenPosition();
    listen.error.clear();
    if (!listen.marking) {
        listen.marking = true;
        listen.markIn = frame;
        listen.playhead = frame;
        publish();
        return;
    }
    if (frame == listen.markIn)
        return;
    auto start = std::min(frame, listen.markIn);
    auto end = std::max(frame, listen.markIn);
    // A clip longer than the limit keeps the part next to the start that Space set first.
    const auto limit = static_cast<std::uint64_t>(model_.sampleRate * ui::PrismPanel::maximumClipSeconds);
    if (end - start > limit) {
        if (frame > listen.markIn)
            end = start + limit;
        else
            start = end - limit;
    }
    listen.marking = false;
    markClip(juce::String(start) + "-" + juce::String(end));
}

void PrismController::playClip(const juce::String& value)
{
    auto& listen = model_.listen;
    const auto index = static_cast<std::size_t>(value.getIntValue());
    if (value.isEmpty() || !value.containsOnly("0123456789") || index >= clips_.size() || sourceAudio_ == nullptr)
        return;
    const auto& clip = clips_[index];
    if (clip.start >= clip.end || clip.end > sourceAudio_->frames)
        return;
    if (listen.playing == ui::PrismListenState::Clip && listen.clip == static_cast<int>(index)) {
        stopListening();
        publish();
        return;
    }
    stopListening();
    auto audio = std::make_shared<PrismRenderAudio>();
    audio->sampleRate = sourceAudio_->sampleRate;
    audio->channels = sourceAudio_->channels;
    audio->frames = static_cast<std::size_t>(clip.end - clip.start);
    const auto first = sourceAudio_->samples.begin() + static_cast<std::ptrdiff_t>(clip.start * sourceAudio_->channels);
    audio->samples.assign(first, first + static_cast<std::ptrdiff_t>(audio->frames * audio->channels));
    startListening(ui::PrismListenState::Clip, std::move(audio), 0, clip.start, 1.0, static_cast<int>(index));
}

// The stem file is short, but a worker reads it, so the page never waits on the disk.
void PrismController::playStem()
{
    auto& listen = model_.listen;
    if (listen.playing == ui::PrismListenState::Stem) {
        stopListening();
        publish();
        return;
    }
    const auto path = selectedStemPath();
    if (path.empty() || !audition_.ready())
        return;
    stemToken_ = submit(JobKind::None, [path](const std::function<bool()>& cancelled) {
        Outcome outcome;
        auto audio = std::make_shared<PrismRenderAudio>(readPrismReference(path, cancelled));
        outcome.ready = audio->ok();
        if (outcome.ready)
            outcome.referenceAudio = std::move(audio);
        else
            outcome.error = fromUtf8(audio->error);
        outcome.stems = { path };
        return outcome;
    });
}

void PrismController::setLoop(bool on)
{
    if (loop_ == on)
        return;
    loop_ = on;
    // The audio that plays starts again at its position with the new mode, so the user hears no jump. A note
    // always plays once.
    if (model_.match.playing == ui::PrismAuditionState::Reference
        || model_.match.playing == ui::PrismAuditionState::Candidate)
        play(model_.match.playing, true);
    else
        publish();
}

void PrismController::play(ui::PrismAuditionState which, bool restart)
{
    if ((busy() && !model_.matchPaused) || !model_.match.canPlay || (model_.match.playing == which && !restart) || referenceAudio_ == nullptr
        || candidateAudio_ == nullptr || !audition_.ready())
        return;
    if (model_.playingRender)
        stopAudition();
    if (!candidateCurrent()) {
        dropStaleMatch();
        publish();
        return;
    }
    // A switch keeps the playback position, so the user hears the same note in both sounds.
    std::size_t start = 0;
    if (model_.match.playing == ui::PrismAuditionState::Note
        || (model_.match.playing == ui::PrismAuditionState::None && abCursor_)) {
        // A note does not move the A/B position.
        start = abCursor_.value_or(0);
        abCursor_.reset();
    } else if (model_.match.playing != ui::PrismAuditionState::None) {
        const auto status = audition_.status();
        if (status.playing) {
            start = status.frame;
        } else if (restart) {
            model_.match.playing = ui::PrismAuditionState::None;
            publish();
            return;
        }
    }
    const auto& audio = which == ui::PrismAuditionState::Reference ? *referenceAudio_ : *candidateAudio_;
    if (start >= audio.frames)
        start = 0;
    // A/B replaces the transport audio on the shared output.
    if (model_.listen.playing != ui::PrismListenState::None) {
        model_.listen.playhead = listenPosition();
        model_.listen.playing = ui::PrismListenState::None;
        model_.listen.paused = false;
    }
    const auto error = audition_.play(audio, start, loop_);
    // A refused play leaves the earlier sound playing, and a loop never ends, so stop it before the panel hides Stop.
    if (!error.empty() && model_.match.playing != ui::PrismAuditionState::None)
        audition_.stop();
    model_.match.playError = fromUtf8(error);
    model_.match.playing = error.empty() ? which : ui::PrismAuditionState::None;
    if (error.empty())
        startTimer(kDrainIntervalMs);
    publish();
}

void PrismController::playNote(const juce::String& semitones)
{
    const auto offset = semitones.getIntValue();
    const auto& offsets = ui::prismNoteOffsets;
    if (busy() || semitones.isEmpty() || !semitones.containsOnly("0123456789")
        || std::find(offsets.begin(), offsets.end(), offset) == offsets.end() || !model_.match.canPlay
        || model_.match.rootNote < 0 || model_.match.rootNote + offset > ui::prismHighestNote || !renderer_
        || !audition_.ready())
        return;
    if (!candidateCurrent()) {
        dropStaleMatch();
        publish();
        return;
    }
    const auto request = makePrismNoteRequest(match_.render, offset);
    if (request.frames == 0)
        return;
    const auto document = match_.candidateDocument;
    const auto renderer = renderer_;
    model_.match.playError.clear();
    noteToken_ = submit(
        JobKind::Note,
        [document, renderer, request, offset](const std::function<bool()>& cancelled) {
            Outcome outcome;
            auto audio = renderer(*document, request, cancelled);
            if (cancelled()) {
                outcome.cancelled = true;
                return outcome;
            }
            if (!audio.ok()) {
                outcome.error = ("PRISM cannot play this note. " + fromUtf8(audio.error)).trimEnd();
                return outcome;
            }
            auto loudest = 0.0F;
            for (const auto sample : audio.samples)
                loudest = std::max(loudest, std::abs(sample));
            if (loudest > 0.98F)
                for (auto& sample : audio.samples)
                    sample *= 0.98F / loudest;
            outcome.ready = true;
            outcome.noteAudio = std::make_shared<const PrismRenderAudio>(std::move(audio));
            outcome.noteDocument = document;
            outcome.noteOffset = offset;
            return outcome;
        },
        PrismJobClass::Heavy);
    begin(JobKind::Note, "Rendering one note",
          "Solstice plays the note offline with the candidate. The editor preset does not change.");
}

bool PrismController::candidateCurrent() const
{
    return (match_.status == PrismFieldMatchStatus::Improved
            || match_.status == PrismFieldMatchStatus::NoImprovement)
        && match_.candidateDocument != nullptr
        && (model_.match.state == ui::PrismMatchState::Improved
            || model_.match.state == ui::PrismMatchState::NoImprovement) && presetSource_
        && presetSource_().generation == matchStart_.generation && !matchStem_.empty()
        && selectedStemPath() == matchStem_ && (!pairShown_ || pairCurrent());
}

bool PrismController::matchCurrent(const PrismStartingPreset& start) const
{
    return start.document != nullptr && presetSource_ && presetSource_().generation == start.generation
        && !matchStem_.empty() && selectedStemPath() == matchStem_ && pendingStem_.isEmpty();
}

bool PrismController::runCurrent() const
{
    return matchRun_ && (matchRun_->pair ? pairCurrent(busy() ? runningPairStart_ : pairStart_)
                                         : matchCurrent(matchStart_));
}

void PrismController::saveCandidate()
{
    if (!saver_ || (model_.match.state != ui::PrismMatchState::Improved
                    && model_.match.state != ui::PrismMatchState::NoImprovement))
        return;
    if (!candidateCurrent()) {
        dropStaleMatch();
        publish();
        return;
    }
    // Save As opens another panel, so the audio stops before it opens.
    stopAudition();
    publish();
    const std::weak_ptr<char> alive = life_;
    const auto document = match_.candidateDocument;
    CandidateSaveAs request;
    request.document = document;
    request.nameSuffix = " PRISM";
    request.current = [this, alive, document] {
        return !alive.expired() && match_.candidateDocument == document && candidateCurrent();
    };
    request.saved = [this, alive, document](const std::filesystem::path& file) {
        if (alive.expired())
            return;
        const auto name = fromUtf8(file.stem().u8string());
        if (match_.candidateDocument == document) {
            model_.match.savedName = name;
            publish();
            return;
        }
        // The user selected another clip while Save As was open. The name goes to the clip of the candidate.
        for (std::size_t index = 0; index < clips_.size(); ++index)
            if (index != selectedClip_ && clips_[index].match.candidateDocument == document)
                clips_[index].matchModel.savedName = name;
    };
    saver_(std::move(request));
}

void PrismController::openCandidate()
{
    // A pair result never opens in the editor in this step.
    if (!editor_.open || (busy() && !model_.matchPaused) || pairShown_
        || (model_.match.state != ui::PrismMatchState::Improved
            && model_.match.state != ui::PrismMatchState::NoImprovement))
        return;
    if (!candidateCurrent()) {
        dropStaleMatch();
        publish();
        return;
    }
    stopAudition();
    // A new factory candidate replaces the current PRISM candidate and keeps its pins.
    std::uint64_t attachment = 0;
    if (editorCandidate_ != 0 && editor_.owns && editor_.owns(editorCandidate_) && editor_.update) {
        if (!editor_.update(editorCandidate_, match_.candidateDocument, candidateMarks())) {
            model_.state = ui::PrismImportState::Failed;
            model_.error = "Save or discard your candidate edits before replacing it.";
            publish();
            return;
        }
        attachment = editorCandidate_;
    } else {
        attachment = editor_.open(match_.candidateDocument);
        if (attachment != 0 && editor_.mark)
            editor_.mark(attachment, candidateMarks());
    }
    if (attachment == 0) {
        publish();
        return;
    }
    // The editor now holds the candidate. The result gets no more updates, and A/B and Save As leave the panel.
    retirePausedMatch();
    matchRun_.reset();
    opened_ = attachment;
    editorCandidate_ = attachment;
    referenceAudio_.reset();
    candidateAudio_.reset();
    model_.match.state = ui::PrismMatchState::Opened;
    model_.match.canSave = false;
    model_.match.canOpen = false;
    model_.match.canPlay = false;
    model_.match.playError.clear();
    publish();
    startTimer(kDrainIntervalMs);
}

std::vector<CandidateMark> PrismController::candidateMarks() const
{
    std::vector<CandidateMark> marks;
    for (const auto& row : model_.match.changes) {
        const auto reason = "PRISM changed this from " + row.before + " to " + row.after + ". " + row.reason
            + (row.clear ? " The evidence is clear." : " This is an estimate.");
        marks.push_back({ row.fieldId.toStdString(), reason.toStdString() });
    }
    return marks;
}

void PrismController::startMatch()
{
    if (busy() || !presetSource_ || !renderer_ || noteAnalysis_.status != PrismNoteAnalysisStatus::Ready
        || noteAnalysis_.notes.empty())
        return;
    const auto stemPath = selectedStemPath();
    auto start = presetSource_();
    if (stemPath.empty() || start.document == nullptr)
        return;
    leavePair();
    clearMatch();
    matchStart_ = start;
    matchStem_ = stemPath;
    launchMatch(false);
}

void PrismController::touchClip()
{
    if (selectedClip_ < clips_.size())
        clips_[selectedClip_].revision = ++clipRevision_;
}

std::filesystem::path PrismController::stemPathOf(std::size_t index) const
{
    if (index == selectedClip_)
        return selectedStemPath();
    const auto& clip = clips_[index];
    for (const auto& stem : clip.stems)
        if (stemId(stem) == clip.selectedStem)
            return stem;
    return {};
}

const PrismNoteAnalysisResult& PrismController::notesOf(std::size_t index) const
{
    return index == selectedClip_ ? noteAnalysis_ : clips_[index].noteAnalysis;
}

bool PrismController::canMatchBoth() const
{
    if (busy() || !presetSource_ || !renderer_ || model_.sourceId.isEmpty() || clips_.size() != 2)
        return false;
    for (std::size_t index = 0; index < clips_.size(); ++index) {
        const auto& notes = notesOf(index);
        if (clips_[index].start >= clips_[index].end || stemPathOf(index).empty()
            || notes.status != PrismNoteAnalysisStatus::Ready || notes.notes.empty())
            return false;
    }
    return true;
}

PrismController::PairStart PrismController::pairSnapshot() const
{
    PairStart start;
    start.sourceId = model_.sourceId;
    start.launch = selectedClip_;
    if (presetSource_)
        start.preset = presetSource_();
    for (std::size_t index = 0; index < clips_.size() && index < start.clips.size(); ++index)
        start.clips[index] = { clips_[index].revision, clips_[index].start, clips_[index].end, stemPathOf(index) };
    return start;
}

bool PrismController::pairCurrent() const
{
    return pairCurrent(pairStart_);
}

bool PrismController::pairCurrent(const PairStart& start) const
{
    if (clips_.size() != 2 || start.preset.document == nullptr)
        return false;
    const auto now = pairSnapshot();
    if (now.sourceId != start.sourceId || now.preset.generation != start.preset.generation)
        return false;
    for (std::size_t index = 0; index < now.clips.size(); ++index) {
        const auto& a = now.clips[index];
        const auto& b = start.clips[index];
        if (a.revision != b.revision || a.start != b.start || a.end != b.end || a.stem != b.stem)
            return false;
    }
    return true;
}

void PrismController::startPairMatch()
{
    if (!canMatchBoth())
        return;
    // The pair searches Cut and R, so each clip needs a tail after its last note.
    for (std::size_t index = 0; index < clips_.size(); ++index) {
        double lastEnd = 0.0;
        for (const auto& note : notesOf(index).notes)
            lastEnd = std::max(lastEnd, note.endSeconds);
        const auto length = static_cast<double>(clips_[index].end - clips_[index].start) / model_.sampleRate;
        if (length - lastEnd < static_cast<double>(prismMinimumReleaseTailFrames) / 48000.0) {
            model_.state = ui::PrismImportState::Failed;
            model_.error = "Clip " + juce::String(static_cast<int>(index + 1))
                + " ends less than 0.1 s after its last note. Mark each clip with at least 0.1 s after the last note, "
                  "then match both clips again.";
            publish();
            return;
        }
    }
    auto start = pairSnapshot();
    if (start.preset.document == nullptr)
        return;
    stopAudition();
    // The slot of the selected clip keeps its own result while the pair result shows.
    if (!pairShown_)
        stash();
    pairKeepPrevious_ = pairShown_;
    runningPairStart_ = start;
    launchMatch(true);
}

void PrismController::launchMatch(bool pair)
{
    const bool scratch = model_.matchMode == "scratch";
    const bool both = model_.matchMode == "both";
    auto factory = factoryPresets_ && !scratch ? factoryPresets_() : std::vector<std::filesystem::path> {};
    auto shared = pair ? pairRevision_ : matchRevision_;
    const auto revision = shared->fetch_add(1) + 1;
    const auto launch = pair ? selectedClip_ : 0;
    PrismPairMatchRequest request;
    request.reportPartialProposal = true;
    request.document = pair ? runningPairStart_.preset.document : matchStart_.document;
    if (editor_.pinned)
        request.pinned = editor_.pinned();
    std::array<std::filesystem::path, 2> stems;
    for (std::size_t i = 0; i < (pair ? 2u : 1u); ++i) {
        stems[i] = pair ? runningPairStart_.clips[i].stem : matchStem_;
        request.clips[i].notes = pair ? notesOf(i).notes : noteAnalysis_.notes;
    }
    previousPairRun_ = pairKeepPrevious_ ? matchRun_ : nullptr;
    if (previousPairRun_) {
        previousPairRun_->previousScratch = model_.resultMode == "scratch";
        previousPairRun_->results[previousPairRun_->previousScratch].savedName = model_.match.savedName;
    }
    matchRun_ = std::make_shared<MatchRun>(nextToken_ + 1, model_.matchSeconds, both, pair);
    model_.resultMode = scratch ? "scratch" : "factory";
    model_.previews.clear();
    model_.match.search = {};
    model_.match.factoryPreset.clear();
    const auto kind = pair ? JobKind::Pair : JobKind::Match;
    submit(kind, [run = matchRun_, shared, revision, launch, scratch, stems, request = std::move(request),
                  factory = std::move(factory), renderer = renderer_, listen = audition_.ready(), matchers = jointMatchers_]
                 (const std::function<bool()>& cancelled) mutable {
        Outcome outcome;
        const auto current = [shared, revision] { return shared->load() == revision; };
        for (std::size_t i = 0; i < (run->pair ? 2u : 1u); ++i) {
            auto& reference = request.clips[i].reference;
            reference = readPrismReference(stems[i], cancelled);
            if (cancelled()) {
                outcome.cancelled = true;
                return outcome;
            }
            if (!reference.ok()) {
                if (run->pair)
                    outcome.error = "Clip " + juce::String(static_cast<int>(i + 1)) + ": ";
                outcome.error += fromUtf8(reference.error);
                return outcome;
            }
        }
        if (listen) {
            const std::lock_guard lock(run->mutex);
            run->reference = std::make_shared<const PrismRenderAudio>(request.clips[launch].reference);
            for (auto& result : run->results)
                result.changed = true;
        }
        // A wrapper disables the native function-pointer opt-in to two more render workers per search.
        if (run->both)
            renderer = [render = renderer](const auto& document, const auto& input, const auto& stop) {
                return render(document, input, stop);
            };
        const std::vector<std::filesystem::path> empty;
        const auto search = [&](bool fromScratch) {
            const auto& presets = fromScratch ? empty : factory;
            if (run->pair) {
                run->search(request, fromScratch ? matchers.scratchPair : matchers.pair, fromScratch,
                            launch, presets, renderer, current, cancelled);
            } else {
                PrismFieldMatchRequest field;
                field.document = request.document;
                field.pinned = request.pinned;
                field.notes = request.clips[0].notes;
                field.reference = request.clips[0].reference;
                field.reportPartialProposal = true;
                run->search(std::move(field), fromScratch ? matchers.scratchField : matchers.field, fromScratch,
                            launch, presets, renderer, current, cancelled);
            }
        };
        run->clock.begin();
        std::future<void> second;
        if (run->both) {
            try {
                second = std::async(std::launch::async, search, true);
            } catch (const std::system_error&) {
                const std::lock_guard lock(run->mutex);
                run->results[1].latest.error = kJobStopped;
            }
        }
        search(scratch);
        if (second.valid())
            second.get();
        const auto reason = run->clock.finish();
        outcome.timedOut = reason == kExpired;
        outcome.kept = reason == kKeep;
        outcome.stale = !current();
        outcome.cancelled = cancelled();
        return outcome;
    }, PrismJobClass::Heavy);
    begin(kind, pair ? "Matching both clips" : "Matching active controls",
          "Solstice plays the notes offline. The editor preset does not change.");
}

void PrismController::readMatch(bool switching)
{
    auto& run = *matchRun_;
    const bool scratch = model_.resultMode == "scratch";
    const bool active = run.token == activeToken_;
    const bool paused = active && run.clock.status().second;
    std::unique_lock lock(run.mutex);
    auto& result = run.results[scratch];
    const bool scores = std::exchange(result.scoresChanged, false);
    if (scores || switching || !active)
        model_.match.scores = result.scores;
    if (!std::exchange(result.changed, false) && !switching && active && model_.matchPaused == paused) {
        lock.unlock();
        if (scores)
            panel_.setScores(model_.match.scores);
        return;
    }
    auto& latest = result.latest;
    const auto snapshot = latest.snapshot;
    const bool ready = latest.ready;
    const auto error = latest.error;
    auto field = latest.match;
    auto pair = latest.pair;
    auto source = latest.referenceAudio;
    auto candidate = latest.candidateAudio;
    auto plot = result.search;
    auto factoryPreset = result.factoryPreset;
    if (active && error.isNotEmpty())
        model_.error = error;
    if (switching) {
        auto points = std::move(model_.match.scores);
        auto notice = std::move(model_.match.timeLimitNotice);
        model_.match = {};
        model_.match.scores = std::move(points);
        model_.match.timeLimitNotice = std::move(notice);
        model_.match.savedName = result.savedName;
        model_.error = error;
        if (!active)
            model_.state = error.isEmpty() ? ui::PrismImportState::Idle : ui::PrismImportState::Failed;
        match_ = {};
        pair_ = {};
        referenceAudio_.reset();
        candidateAudio_.reset();
    }
    lock.unlock();
    if ((switching || active) && (snapshot || (ready && (switching || run.both))) && (!pairKeepPrevious_ || run.both)) {
        if (run.pair) {
            showPair(snapshot ? *snapshot : std::move(pair), std::move(source), std::move(candidate));
        } else {
            match_ = snapshot ? singleClip(*snapshot) : std::move(field);
            referenceAudio_ = std::move(source);
            candidateAudio_ = std::move(candidate);
            showMatch(matchStart_);
        }
    }
    model_.match.search = std::move(plot);
    model_.match.factoryPreset = std::move(factoryPreset);
    if (active || switching)
        publish();
}

// Shows a pair result in MATCH in place of the result of the selected clip, which stays in its slot.
void PrismController::showPair(PrismPairMatchResult result, std::shared_ptr<const PrismRenderAudio> reference,
                               std::shared_ptr<const PrismRenderAudio> candidate)
{
    if (activeKind_ != JobKind::Pair)
        stopAudition();
    pair_ = std::move(result);
    if (runningPairStart_.preset.document)
        pairStart_ = runningPairStart_;
    pairShown_ = true;
    const auto launch = pairStart_.launch;
    match_ = {};
    match_.status = pair_.status;
    match_.fieldId = pair_.fieldId;
    match_.startValue = pair_.startValue;
    match_.value = pair_.value;
    match_.changes = pair_.changes;
    match_.before = pair_.before;
    match_.after = pair_.after;
    match_.renders = pair_.renders;
    match_.candidateDocument = pair_.candidateDocument;
    match_.render = pair_.render[launch];
    match_.startingDocument = pair_.startingDocument;
    match_.refinementIncomplete = pair_.refinementIncomplete;
    matchStart_ = pairStart_.preset;
    matchStem_ = pairStart_.clips[launch].stem;
    referenceAudio_ = std::move(reference);
    candidateAudio_ = std::move(candidate);
    opened_ = 0;
    auto scores = std::move(model_.match.scores);
    const auto playing = model_.match.playing;
    auto savedName = std::move(model_.match.savedName);
    auto notice = std::move(model_.match.timeLimitNotice);
    model_.match = {};
    model_.match.playing = playing;
    model_.match.savedName = std::move(savedName);
    model_.match.timeLimitNotice = std::move(notice);
    model_.match.scores = std::move(scores);
    showMatch(matchStart_);
    auto& model = model_.match;
    model.pair = true;
    model.canOpen = false;
    model.rootNote = -1;
    for (std::size_t index = 0; index < model.clipBefore.size(); ++index) {
        model.clipBefore[index] = static_cast<int>(pair_.clipBefore[index].score);
        model.clipAfter[index] = static_cast<int>(pair_.clipAfter[index].score);
    }
    model.worseClip = pair_.worseClip;
    startTimer(kDrainIntervalMs);
}

// Shows the result of the selected clip again. The pair result goes away.
void PrismController::leavePair()
{
    if (!pairShown_)
        return;
    stopAudition();
    pairShown_ = false;
    pairStart_ = {};
    pair_ = {};
    restore(selectedClip_);
}

// Fills the panel from match_. The before value comes from the starting preset, and the after value from the
// candidate.
void PrismController::showMatch(const PrismStartingPreset& start)
{
    auto& match = model_.match;
    const auto* spec = ui::findControl(match_.fieldId);
    if (start.document == nullptr)
        return;
    match.state = match_.status == PrismFieldMatchStatus::Improved        ? ui::PrismMatchState::Improved
                  : match_.status == PrismFieldMatchStatus::FieldInactive ? ui::PrismMatchState::FieldOff
                                                                          : ui::PrismMatchState::NoImprovement;
    match.beforeScore = static_cast<int>(match_.before.score);
    match.afterScore = static_cast<int>(match_.after.score);
    const auto& before = match_.startingDocument != nullptr
        ? *match_.startingDocument : *start.document;
    const auto& after = match_.candidateDocument != nullptr ? *match_.candidateDocument : *start.document;
    match.control.clear();
    match.owner.clear();
    match.before.clear();
    match.after.clear();
    if (spec != nullptr) {
        match.control = fromUtf8(std::string(spec->schemaId));
        match.owner = match.control.upToLastOccurrenceOf(" ", false, false);
        match.before = fromUtf8(ui::formatDisplayValue(before, *spec, match_.startValue));
        match.after = fromUtf8(ui::formatDisplayValue(after, *spec, match_.value));
    }
    match.changes.clear();
    for (const auto& change : match_.changes)
    {
        const auto* changeSpec = ui::findControl(change.fieldId);
        if (changeSpec == nullptr)
            continue;
        ui::PrismChangeRow row;
        row.fieldId = fromUtf8(change.fieldId);
        row.control = fromUtf8(std::string(changeSpec->schemaId));
        row.before = fromUtf8(ui::formatDisplayValue(before, *changeSpec, change.startValue));
        row.after = fromUtf8(ui::formatDisplayValue(after, *changeSpec, change.value));
        row.reason = fromUtf8(change.reason);
        row.clear = change.clear;
        match.changes.push_back(std::move(row));
    }
    match.hasCandidate = match_.candidateDocument != nullptr;
    match.scratch = model_.resultMode == "scratch";
    match.canSave = saver_ && match_.candidateDocument != nullptr;
    match.canOpen = editor_.open && match_.candidateDocument != nullptr;
    match.canPlay = audition_.ready() && match_.candidateDocument != nullptr && referenceAudio_ != nullptr
        && candidateAudio_ != nullptr;
    match.rootNote = match.canPlay && renderer_ ? prismRootNote(match_.render) : -1;
}

void PrismController::startNoteAnalysis()
{
    if (busy() || ! analyzer_ || model_.sourceId.isEmpty()
        || model_.clipStart >= model_.clipEnd)
        return;
    const auto stemPath = selectedStemPath();
    if (stemPath.empty())
        return;
    auto* cache = &cache_;
    const auto analyzer = analyzer_;
    const auto sourceId = model_.sourceId.toStdString();
    const PrismNoteAnalysisInput input {
        stemPath,
        model_.selectedStem.toStdString(),
        model_.clipStart,
        model_.clipEnd,
        noteModel_,
        Progress::receiver(progress_)
    };
    submit(
        JobKind::Analyze,
        [cache, analyzer, sourceId, input](const std::function<bool()>& cancelled) {
            Outcome outcome;
            outcome.stems = { input.stemPath };
            outcome.noteModel = input.model;
            outcome.noteAnalysis =
                analyzer(*cache, sourceId, input, cancelled);
            outcome.cancelled =
                outcome.noteAnalysis.status == PrismNoteAnalysisStatus::Cancelled;
            outcome.ready =
                outcome.noteAnalysis.status == PrismNoteAnalysisStatus::Ready;
            if (! outcome.ready && ! outcome.cancelled)
                outcome.error = noteAnalysisError(outcome.noteAnalysis);
            return outcome;
        },
        PrismJobClass::Heavy);
    showNotes(ui::PrismNotesState::Running);
    begin(
        JobKind::Analyze,
        "Preparing " + noteModelName(noteModel_) + " for " + model_.selectedStem.toUpperCase(),
        "The first use of " + noteModelName(noteModel_) + " downloads " + noteModelDownload(noteModel_)
            + " and the CPU runtime.");
}

std::filesystem::path PrismController::selectedStemPath() const
{
    for (std::size_t index = 0; index < model_.stems.size() && index < stems_.size(); ++index)
        if (model_.stems[index].id == model_.selectedStem)
            return stems_[index];
    return {};
}

void PrismController::startImport(const std::filesystem::path& path)
{
    retirePausedMatch();
    if (activeJob_ != 0 || refuseWithoutCache())
        return;
    activeJob_ = importer_.import(path);
    activeKind_ = JobKind::Local;
    activeSource_.clear();
    model_.activityDetail.clear();
    model_.state = ui::PrismImportState::Importing;
    model_.activity = "Importing " + juce::String(path.filename().wstring().c_str());
    jobTitle_ = model_.activity;
    jobDetail_ = kImportDetail;
    jobCancelling_ = false;
    model_.error.clear();
    publish();
    startTimer(kDrainIntervalMs);
}

void PrismController::startReopen(const juce::String& sourceId, const juce::String& name)
{
    retirePausedMatch();
    if (activeJob_ != 0 || refuseWithoutCache())
        return;
    activeJob_ = importer_.reopen(sourceId.toStdString());
    activeKind_ = JobKind::Local;
    activeSource_ = sourceId.toStdString();
    model_.activityDetail.clear();
    model_.state = ui::PrismImportState::Importing;
    model_.activity = "Opening " + name;
    jobTitle_ = model_.activity;
    jobDetail_ = kImportDetail;
    jobCancelling_ = false;
    model_.error.clear();
    publish();
    startTimer(kDrainIntervalMs);
}

// An empty root would make the cache paths relative to the working folder.
bool PrismController::refuseWithoutCache()
{
    if (!cache_.root().empty())
        return false;
    model_.state = ui::PrismImportState::Failed;
    model_.activity.clear();
    model_.error = kNoCacheError;
    publish();
    return true;
}

void PrismController::listCachedSources()
{
    listed_ = true;
    std::error_code error;
    const auto root = cache_.path("sources");
    if (cache_.root().empty() || !std::filesystem::is_directory(root, error))
        return;

    // The newest folders come first. Each reopen reads its record on a worker.
    std::vector<std::pair<std::filesystem::file_time_type, std::string>> folders;
    for (std::filesystem::directory_iterator it(win::extendedPath(root, true), error), end;
         !error && it != end; it.increment(error)) {
        std::error_code entryError;
        if (it->is_directory(entryError))
            folders.emplace_back(it->last_write_time(entryError), it->path().filename().u8string());
    }
    std::sort(folders.begin(), folders.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (folders.size() > static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows))
        folders.resize(static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows));
    for (const auto& folder : folders)
        catalogJobs_.insert(importer_.reopen(folder.second));
    if (!catalogJobs_.empty())
        startTimer(kDrainIntervalMs);
}

void PrismController::timerCallback()
{
    drain();
}

void PrismController::drain()
{
    retiredSessions_.clear();
    if (scanning_) {
        if (auto scan = records_.takeScan()) {
            scanning_ = false;
            // A record of a source that the user removes goes away with the source, so it shows no row.
            if (*scan && !((*scan)->retry && removing((*scan)->retry->sourceId))) {
                interrupted_ = ui::PrismJobRow { juce::String((*scan)->name), juce::String(std::string(PrismJobRecords::separationLabel)),
                                                 kJobInterrupted, ui::PrismJobState::Interrupted };
                interruptedRetry_ = separationModel_ || deformerModel_ ? (*scan)->retry : std::nullopt;
                interruptedSource_ = (*scan)->retry ? (*scan)->retry->sourceId : std::string();
                updateTray();
            }
        }
    }
    if (progress_ && activeJob_ != 0 && !jobCancelling_
        && progress_->read(model_.activity, jobDetail_, model_.activityProgress,
                           activeKind_ == JobKind::Tools ? juce::String("YouTube tools")
                           : activeKind_ == JobKind::Analyze ? model_.sourceName : jobTitle_)) {
        model_.activityDetail = jobDetail_;
        publish();
    }
    // An edit of the editor preset makes the running match stale. The worker sees it at its next safe point.
    if (activeKind_ == JobKind::Match && !matchCurrent(matchStart_)) {
        matchRevision_->fetch_add(1);
        if (showsMatchResult()) {
            dropStaleMatch();
            publish();
        }
    }
    if (activeKind_ == JobKind::Pair && !pairCurrent(runningPairStart_))
        pairRevision_->fetch_add(1);
    if (pairShown_ && !pairCurrent()) {
        leavePair();
        publish();
    }
    if (model_.playingRender && !audition_.status().playing) {
        stopAudition();
        publish();
    }
    if (matchRun_ && matchRun_->token == activeToken_ && !jobCancelling_ && !rejectMatch_
        && (activeKind_ == JobKind::Pair ? pairCurrent(runningPairStart_) : matchCurrent(matchStart_)))
        readMatch();
    if (model_.activityElapsed.isNotEmpty() && (modelJobStart_ || matchRun_)) {
        const auto elapsed = modelJobStart_
            ? std::chrono::duration<double>(std::chrono::steady_clock::now() - *modelJobStart_).count()
            : matchRun_->clock.elapsed();
        const auto text = clockText(std::floor(elapsed)) + " elapsed";
        if (model_.activityElapsed != text) {
            model_.activityElapsed = text;
            panel_.setActivityElapsed(text);
            updateTray();
        }
    }
    // A shown result describes the preset that it started from, so a later edit makes it old.
    if (activeKind_ != JobKind::Match && showsMatchResult() && presetSource_
        && presetSource_().generation != matchStart_.generation) {
        dropStaleMatch();
        publish();
    }
    // An open candidate shows as Opened while it is the editor preset. Save As, Discard, or a navigation ends that.
    if (model_.match.state == ui::PrismMatchState::Opened && !(editor_.owns && editor_.owns(opened_))) {
        dropStaleMatch();
        publish();
    }
    // The audio stops by itself at its end, or when the output device closes or changes its rate.
    if (model_.match.playing != ui::PrismAuditionState::None && audition_.ready() && !audition_.status().playing) {
        model_.match.playing = ui::PrismAuditionState::None;
        publish();
    }
    // The playhead follows the transport audio. A clip, a stem, or the source that reached its end stops.
    if (model_.listen.playing != ui::PrismListenState::None && audition_.ready()) {
        auto& listen = model_.listen;
        if (!audition_.status().playing) {
            if (listen.playing == ui::PrismListenState::Source)
                listen.playhead = model_.frameCount;
            else if (listen.clip >= 0 && static_cast<std::size_t>(listen.clip) < clips_.size())
                listen.playhead = clips_[static_cast<std::size_t>(listen.clip)].end;
            listen.playing = ui::PrismListenState::None;
            listen.paused = false;
            listen.clip = -1;
            publish();
        } else {
            listen.playhead = listenPosition();
            panel_.setPlayhead(listen.playhead);
        }
    }
    for (auto& result : importer_.drainResults(kDrainLimit))
        apply(std::move(result));
    std::vector<Outcome> outcomes;
    {
        const std::lock_guard lock(inbox_->mutex);
        while (!inbox_->outcomes.empty() && outcomes.size() < kDrainLimit) {
            outcomes.push_back(std::move(inbox_->outcomes.front()));
            inbox_->outcomes.pop_front();
        }
    }
    for (auto& outcome : outcomes)
        applyOutcome(std::move(outcome));

    // A job posts its outcome before the runner posts its terminal update. The runner does not call a job that
    // was cancelled in the queue, and it catches a thrown failure. For those jobs, the update gives the outcome.
    for (const auto& update : runner_.drainUpdates(kUpdateDrainLimit)) {
        if (update.status != PrismJobStatus::Completed && update.status != PrismJobStatus::Cancelled
            && update.status != PrismJobStatus::Failed)
            continue;
        const auto found = jobTokens_.find(update.id);
        if (found == jobTokens_.end())
            continue;
        const auto token = found->second;
        jobTokens_.erase(found);
        std::optional<Outcome> posted;
        {
            const std::lock_guard lock(inbox_->mutex);
            const auto entry = std::find_if(inbox_->outcomes.begin(), inbox_->outcomes.end(),
                                            [token](const Outcome& outcome) { return outcome.token == token; });
            if (entry != inbox_->outcomes.end()) {
                posted = std::move(*entry);
                inbox_->outcomes.erase(entry);
            }
        }
        if (posted) {
            applyOutcome(std::move(*posted));
            continue;
        }
        // An outcome that drained before has the same token. applyOutcome ignores a token that is not current.
        Outcome terminal;
        terminal.token = token;
        terminal.cancelled = update.status == PrismJobStatus::Cancelled;
        if (!terminal.cancelled)
            terminal.error = kJobStopped;
        applyOutcome(std::move(terminal));
    }
    finishRemovals();
    if (!scanning_ && activeJob_ == 0 && catalogJobs_.empty() && checkToken_ == 0 && jobTokens_.empty() && !showsMatchResult()
        && removals_.empty() && model_.match.state != ui::PrismMatchState::Opened
        && model_.listen.playing == ui::PrismListenState::None)
        stopTimer();
}

bool PrismController::showsMatchResult() const noexcept
{
    const auto state = model_.match.state;
    return state == ui::PrismMatchState::Improved || state == ui::PrismMatchState::NoImprovement
        || state == ui::PrismMatchState::FieldOff;
}

void PrismController::applyOutcome(Outcome outcome)
{
    auto& youtube = model_.youtube;
    if (const auto job = thumbnailJobs_.find(outcome.token); job != thumbnailJobs_.end()) {
        const auto videoId = job->second;
        thumbnailJobs_.erase(job);
        // A failed thumbnail keeps the empty well. The next search of the same video tries again.
        if (!outcome.ready || !outcome.thumbnail.isValid())
            return;
        if (thumbnailCache_.size() >= kThumbnailCacheLimit && !thumbnailOrder_.empty()) {
            thumbnailCache_.erase(thumbnailOrder_.front());
            thumbnailOrder_.erase(thumbnailOrder_.begin());
        }
        thumbnailCache_[videoId] = outcome.thumbnail;
        thumbnailOrder_.push_back(videoId);
        const auto id = fromUtf8(videoId);
        for (auto& row : youtube.results)
            if (row.id == id)
                row.thumbnail = outcome.thumbnail;
        publish();
        return;
    }
    if (outcome.token != 0 && outcome.token == accountToken_) {
        accountToken_ = 0;
        youtube.account = outcome.signedIn ? ui::PrismYouTubeAccountState::SignedIn : ui::PrismYouTubeAccountState::SignedOut;
        publish();
        // As Mizan does at start, a sign-in from the sign-in page gets fresh cookies once in a hidden view.
        if (outcome.signedIn && outcome.fromBrowser && browser_ && !accountRefreshed_ && refreshSession_ == nullptr) {
            accountRefreshed_ = true;
            refreshSession_ = browser_(account_->browserProfile(), PrismBrowserMode::Refresh,
                                       { [this](std::vector<win::BrowserCookie> cookies) {
                                            // A session that is not active anymore keeps the saved file.
                                            if (!prismYouTubeSessionReady(cookies, juce::Time::currentTimeMillis() / 1000))
                                                return;
                                            const auto account = account_;
                                            submit(JobKind::None, [account, cookies = std::move(cookies)](const std::function<bool()>&) {
                                                Outcome saved;
                                                saved.ready = account->status().signedIn && account->savedFromBrowser()
                                                    && account->save(cookies).ok;
                                                return saved;
                                            });
                                        },
                                        [this](bool) { retire(refreshSession_); } });
        }
        return;
    }
    if (outcome.token != 0 && outcome.token == saveToken_) {
        saveToken_ = 0;
        if (!outcome.ready) {
            signInPage_.setStatus("Solstice cannot save your sign-in. Select Cancel and try again.");
            return;
        }
        youtube.account = ui::PrismYouTubeAccountState::SignedIn;
        closeSignIn(true);
        return;
    }
    if (outcome.token != 0 && outcome.token == signOutToken_) {
        signOutToken_ = 0;
        youtube.account = outcome.ready ? ui::PrismYouTubeAccountState::SignedOut : ui::PrismYouTubeAccountState::SignedIn;
        if (!outcome.ready) {
            model_.state = ui::PrismImportState::Failed;
            model_.error = "Solstice cannot delete the saved YouTube sign-in. Try again.";
        }
        publish();
        return;
    }
    if (outcome.token != 0 && outcome.token == sourceToken_) {
        sourceToken_ = 0;
        if (outcome.ready && outcome.referenceAudio != nullptr) {
            sourceAudio_ = std::move(outcome.referenceAudio);
            model_.listen.error.clear();
        } else if (!outcome.cancelled) {
            model_.listen.error = "PRISM cannot play this source. " + outcome.error;
        }
        publish();
        return;
    }
    if (outcome.token != 0 && outcome.token == stemToken_) {
        stemToken_ = 0;
        // A stem that is not selected anymore does not play.
        if (outcome.ready && outcome.referenceAudio != nullptr && outcome.stems.size() == 1
            && outcome.stems.front() == selectedStemPath()) {
            const auto scale = model_.sampleRate / static_cast<double>(outcome.referenceAudio->sampleRate);
            stopListening();
            startListening(ui::PrismListenState::Stem, std::move(outcome.referenceAudio), 0, model_.clipStart, scale,
                           static_cast<int>(selectedClip_));
        } else if (!outcome.ready && !outcome.cancelled) {
            model_.listen.error = "PRISM cannot play this stem. " + outcome.error;
            publish();
        }
        return;
    }
    if (outcome.token == checkToken_) {
        checkToken_ = 0;
        // A finished download can arrive first. A late check never hides tools that are ready.
        youtube.toolsReady = youtube.toolsReady || outcome.ready;
        publish();
        return;
    }
    if (const auto removal = std::find_if(removals_.begin(), removals_.end(),
                                          [&outcome](const Removal& entry) { return entry.token != 0 && entry.token == outcome.token; });
        removal != removals_.end()) {
        if (!outcome.ready) {
            // The rename failed, so the cache still holds the whole source, and its row comes back.
            remember(removal->source, false);
            // A running job of another source keeps its activity row.
            if (!busy())
                model_.state = ui::PrismImportState::Failed;
            model_.error = "Solstice cannot remove " + fromUtf8(removal->source.displayName)
                + ". Another program uses its files. Close that program, then remove the source again.";
        } else {
            // The source is gone, so its job records and its Interrupted row go too.
            const auto& id = removal->source.sourceId;
            records_.clearSource(id);
            if (interrupted_ && interruptedSource_ == id) {
                interrupted_.reset();
                interruptedRetry_.reset();
                interruptedSource_.clear();
            }
        }
        removals_.erase(removal);
        publish();
        return;
    }
    if (outcome.token != activeToken_ || activeJob_ == 0)
        return;

    const auto kind = activeKind_;
    const bool matchJob = kind == JobKind::Match || kind == JobKind::Pair;
    if (matchJob && matchRun_ && matchRun_->token == outcome.token && outcome.error.isEmpty()) {
        bool scratch = model_.resultMode == "scratch";
        if (matchRun_->both && !matchRun_->results[scratch].latest.ready && matchRun_->results[!scratch].latest.ready) {
            scratch = !scratch;
            model_.resultMode = scratch ? "scratch" : "factory";
            model_.error.clear();
        }
        const auto& result = matchRun_->results[scratch].latest;
        outcome.ready = result.ready;
        outcome.cancelled |= result.cancelled;
        outcome.stale |= result.stale;
        outcome.error = result.error;
        outcome.match = result.match;
        outcome.pair = result.pair;
        outcome.referenceAudio = result.referenceAudio;
        outcome.candidateAudio = result.candidateAudio;
    }
    if (matchJob && (model_.playingRender || model_.match.playing != ui::PrismAuditionState::None))
        stopAudition();
    const bool rejected = std::exchange(rejectMatch_, false) && matchJob;
    if (rejected) {
        if (kind == JobKind::Match) {
            match_ = {};
            model_.match = {};
        }
        outcome.ready = false;
        outcome.stale = false;
        outcome.cancelled = true;
        outcome.error.clear();
    }
    // The controller accepted the end of this separation, so a restart must not show it as interrupted.
    if (kind == JobKind::Separate || (kind == JobKind::Retry && outcome.claimed))
        records_.clear(std::exchange(separationRecord_, {}));
    const bool removed = removing(activeSource_)
        || (kind == JobKind::YouTube && outcome.source != nullptr && removing(outcome.source->sourceId));
    if (kind == JobKind::Retry) {
        separationRecord_.clear();
        // A retry that did not claim its record leaves the record, so its row comes back without Retry.
        if (!outcome.claimed && !outcome.claimLost && !removed)
            interrupted_ = retryingRow_;
        retryingRow_.reset();
    }
    // The user removed the source of this job. Its result never reaches the page, and the removal can go on.
    if (removed) {
        if (matchJob)
            matchRun_.reset();
        activeJob_ = 0;
        activeKind_ = JobKind::None;
        activeToken_ = 0;
        activeSource_.clear();
        noteToken_ = 0;
        pendingStem_.clear();
        separationQueue_.clear();
        model_.activity.clear();
        model_.activityDetail.clear();
        model_.state = ui::PrismImportState::Idle;
        finishJob(ui::PrismJobState::Stopped, kSourceRemoved);
        publish();
        return;
    }
    // The tray result uses the outcome after the stop rules below, so a dropped note shows as Stopped.
    juce::String failure;
    activeJob_ = 0;
    activeKind_ = JobKind::None;
    activeToken_ = 0;
    model_.activity.clear();
    model_.activityDetail.clear();
    model_.state = ui::PrismImportState::Idle;
    if (kind == JobKind::Pair) {
        // A Cancel that came after the worker posted its result still wins, so a late pair result never shows.
        if (jobCancelling_ && !outcome.cancelled) {
            outcome.ready = false;
            outcome.stale = false;
            outcome.cancelled = true;
            outcome.error.clear();
        }
        // A late change can come after the worker made its last check, so the message thread checks the pair again.
        if (outcome.stale || !pairCurrent(runningPairStart_)) {
            outcome.ready = false;
            outcome.stale = true;
            if (pairShown_ && !pairCurrent())
                leavePair();
        } else if (outcome.cancelled) {
            if (!outcome.ready || pairKeepPrevious_)
                outcome.ready = false;
            else if (outcome.pair.status == PrismFieldMatchStatus::Cancelled)
                outcome.pair.status = outcome.pair.after.loss < outcome.pair.before.loss
                    ? PrismFieldMatchStatus::Improved : PrismFieldMatchStatus::NoImprovement;
        }
        if (outcome.ready) {
            showPair(std::move(outcome.pair), std::move(outcome.referenceAudio), std::move(outcome.candidateAudio));
        }
        runningPairStart_ = {};
        pairKeepPrevious_ = false;
    }
    if (kind == JobKind::Analyze) {
        // A result for a stem that is no longer selected, or from the previous note model, never shows.
        if (outcome.stems.size() != 1 || outcome.stems.front() != selectedStemPath()) {
            outcome.ready = false;
            outcome.cancelled = true;
            outcome.error.clear();
        } else if (outcome.noteModel != noteModel_) {
            outcome.ready = false;
            outcome.cancelled = true;
            outcome.error.clear();
            noteAnalysis_ = {};
            showNotes(ui::PrismNotesState::None);
        } else {
            touchClip();
            noteAnalysis_ = std::move(outcome.noteAnalysis);
            if (outcome.cancelled)
                noteAnalysis_.status = PrismNoteAnalysisStatus::Cancelled;
            showNotes(outcome.ready ? ui::PrismNotesState::Ready
                                    : outcome.cancelled ? ui::PrismNotesState::Stopped : ui::PrismNotesState::Failed);
        }
    }
    if (kind == JobKind::Match) {
        const auto start = matchStart_;
        // A late edit can come after the worker made its last check, so the message thread checks again.
        if (outcome.stale || ((outcome.ready || outcome.match.candidateDocument || match_.candidateDocument)
                              && !matchCurrent(start))) {
            outcome.ready = false;
            outcome.stale = true;
            dropStaleMatch();
        } else if (outcome.cancelled) {
            if (outcome.ready && outcome.match.candidateDocument) {
                if (outcome.match.status == PrismFieldMatchStatus::Cancelled)
                    outcome.match.status = outcome.match.after.loss < outcome.match.before.loss
                        ? PrismFieldMatchStatus::Improved : PrismFieldMatchStatus::NoImprovement;
                match_ = std::move(outcome.match);
                referenceAudio_ = std::move(outcome.referenceAudio);
                candidateAudio_ = std::move(outcome.candidateAudio);
                showMatch(start);
                if (match_.refinementIncomplete) {
                    model_.state = ui::PrismImportState::Failed;
                    model_.error = "Matching stopped before 150 generations. The best completed candidate stays.";
                }
            } else if (!match_.candidateDocument) {
                model_.match = {};
                model_.match.state = ui::PrismMatchState::Stopped;
            }
        } else if (outcome.ready) {
            match_ = std::move(outcome.match);
            referenceAudio_ = std::move(outcome.referenceAudio);
            candidateAudio_ = std::move(outcome.candidateAudio);
            showMatch(start);
        }
    }
    if (kind == JobKind::Note) {
        // A note that the user stopped is dropped, also when its result was already waiting in the inbox.
        if (outcome.token != noteToken_) {
            outcome.ready = false;
            outcome.cancelled = true;
        }
        noteToken_ = 0;
        if (!outcome.ready && !outcome.cancelled) {
            model_.match.playError = outcome.error;
            failure = outcome.error.isNotEmpty() ? outcome.error : kJobStopped;
            outcome.cancelled = true;
        } else if (outcome.ready) {
            if (outcome.noteDocument != match_.candidateDocument || !candidateCurrent()) {
                dropStaleMatch();
            } else {
                const auto playing = model_.match.playing;
                if (playing == ui::PrismAuditionState::Reference || playing == ui::PrismAuditionState::Candidate) {
                    const auto status = audition_.status();
                    if (status.playing)
                        abCursor_ = status.frame;
                }
                if (model_.listen.playing != ui::PrismListenState::None) {
                    model_.listen.playhead = listenPosition();
                    model_.listen.playing = ui::PrismListenState::None;
                    model_.listen.paused = false;
                }
                const auto error = audition_.play(*outcome.noteAudio, 0, false);
                if (!error.empty() && playing != ui::PrismAuditionState::None)
                    audition_.stop();
                model_.match.playError = fromUtf8(error);
                model_.match.playing = error.empty() ? ui::PrismAuditionState::Note : ui::PrismAuditionState::None;
                model_.match.playingOffset = outcome.noteOffset;
            }
        }
    }
    if (outcome.toolsMissing) {
        youtube.toolsReady = false;
        model_.state = ui::PrismImportState::Failed;
        model_.error = kToolsChanged;
    } else if (!outcome.ready && !outcome.cancelled && !outcome.stale) {
        model_.state = ui::PrismImportState::Failed;
        model_.error = outcome.error;
        // The sign-in line asks for a sign-in, and a completed sign-in runs this import again.
        if (kind == JobKind::YouTube && outcome.signInRequired && browser_) {
            youtube.signInNeeded = true;
            signInImport_ = importing_;
        }
    } else if (outcome.ready && kind == JobKind::Tools) {
        youtube.toolsReady = true;
        youtube.message.clear();
    } else if (outcome.ready && kind == JobKind::Search) {
        results_ = std::move(outcome.items);
        if (results_.size() > static_cast<std::size_t>(ui::PrismPanel::maximumSearchRows))
            results_.resize(static_cast<std::size_t>(ui::PrismPanel::maximumSearchRows));
        showResults();
        youtube.message = results_.empty() ? juce::String("YouTube found no results. Try other words.") : juce::String();
    } else if (outcome.ready && kind == JobKind::YouTube && outcome.source != nullptr) {
        youtube.signInNeeded = false;
        remember(*outcome.source, true);
        show(*outcome.source);
        results_.clear();
        youtube.results.clear();
        youtube.selectedId.clear();
    } else if (outcome.ready && kind == JobKind::Separate) {
        touchClip();
        stems_ = std::move(outcome.stems);
        model_.stems = stemRows(stems_);
    }
    if (matchJob) {
        if (rejected || outcome.stale || !outcome.ready) {
            if (kind == JobKind::Pair && pairShown_ && previousPairRun_ && !outcome.stale) {
                matchRun_ = previousPairRun_;
                model_.resultMode = matchRun_->previousScratch ? "scratch" : "factory";
                const auto error = model_.error;
                const auto state = model_.state;
                readMatch(true);
                model_.error = error;
                model_.state = state;
            } else if (kind == JobKind::Pair && !pairShown_ && selectedClip_ < clips_.size() && !outcome.stale)
                matchRun_ = clips_[selectedClip_].run;
            else
                matchRun_.reset();
            model_.resultMode = model_.match.scratch ? "scratch" : "factory";
        }
        previousPairRun_.reset();
        if (matchRun_)
            readMatch();
    }
    if (failure.isEmpty() && !outcome.ready && !outcome.cancelled && !outcome.stale)
        failure = outcome.error.isNotEmpty() ? outcome.error : kJobStopped;
    if (outcome.toolsMissing)
        finishJob(ui::PrismJobState::Failed, kToolsChanged);
    else if (failure.isNotEmpty())
        finishJob(ui::PrismJobState::Failed, failure);
    else if (outcome.stale)
        finishJob(ui::PrismJobState::Stopped, kJobStale);
    else if (outcome.kept && !jobCancelling_ && !rejected) {
        model_.match.timeLimitNotice = outcome.ready
            ? "Match stopped. PRISM kept the best completed candidate."
            : "Match stopped before a candidate was ready.";
        finishJob(ui::PrismJobState::Stopped, model_.match.timeLimitNotice);
    }
    else if (outcome.timedOut && !jobCancelling_ && !rejected) {
        model_.match.timeLimitNotice = outcome.ready
            ? "Time limit reached. PRISM kept the best completed candidate."
            : "Time limit reached before a candidate was ready. Increase the limit and try again.";
        finishJob(ui::PrismJobState::Stopped, model_.match.timeLimitNotice);
    }
    else if (outcome.cancelled || !outcome.ready)
        finishJob(ui::PrismJobState::Stopped, kJobCancelled);
    else
        finishJob(ui::PrismJobState::Done, kind == JobKind::Retry ? kRetryDone : kJobDone);
    publish();
    if (kind == JobKind::Separate && !outcome.ready)
        separationQueue_.clear();
    if (kind == JobKind::Separate && outcome.ready && !separationQueue_.empty()) {
        // The next clip of Separate starts. The user selects the stem of each clip.
        const auto next = separationQueue_.front();
        separationQueue_.erase(separationQueue_.begin());
        stopAudition();
        leavePair();
        stash();
        selectedClip_ = next;
        restore(next);
        runSeparation();
    }
    if (const auto pending = std::exchange(pendingStem_, {}); pending.isNotEmpty())
        selectStem(pending);
    // The search or import that waited for the tools runs now. Cancel or a failed download drops it.
    if (kind == JobKind::Tools) {
        const auto pending = std::exchange(pendingYouTube_, std::nullopt);
        if (outcome.ready && pending) {
            if (pending->videoId.empty())
                runSearch(pending->query);
            else if (youtube.selectedId == fromUtf8(pending->videoId))
                runYouTubeImport(pending->videoId, pending->displayName);
        }
    }
}

void PrismController::apply(PrismLocalImportResult result)
{
    if (catalogJobs_.erase(result.jobId) != 0) {
        // A cached source that cannot open stays out of the list, and so does a source that the user removes.
        if (result.status == PrismLocalImportStatus::Ready && result.source != nullptr && !removing(result.source->sourceId))
            remember(*result.source, false);
        publish();
        return;
    }
    if (activeKind_ != JobKind::Local || result.jobId != activeJob_)
        return;

    activeJob_ = 0;
    activeKind_ = JobKind::None;
    model_.activity.clear();
    model_.activityDetail.clear();
    // An import or a reopen that gives a source while the user removes it does not open it.
    const bool removed = removing(activeSource_)
        || (result.status == PrismLocalImportStatus::Ready && result.source != nullptr && removing(result.source->sourceId));
    activeSource_.clear();
    if (removed) {
        model_.state = ui::PrismImportState::Idle;
        finishJob(ui::PrismJobState::Stopped, kSourceRemoved);
        publish();
        return;
    }
    switch (result.status) {
    case PrismLocalImportStatus::Ready:
        model_.state = ui::PrismImportState::Idle;
        if (result.source != nullptr) {
            remember(*result.source, true);
            show(*result.source);
        }
        finishJob(ui::PrismJobState::Done, kJobDone);
        break;
    case PrismLocalImportStatus::Cancelled:
        model_.state = ui::PrismImportState::Idle;
        finishJob(ui::PrismJobState::Stopped, kJobCancelled);
        break;
    case PrismLocalImportStatus::InvalidInput:
    case PrismLocalImportStatus::IoError:
        model_.state = ui::PrismImportState::Failed;
        model_.error = fromUtf8(result.error);
        finishJob(ui::PrismJobState::Failed, model_.error);
        break;
    }
    publish();
}

// Keeps the result of the job that just ended for the job tray, which shows it again if the user closed the tray.
void PrismController::finishJob(ui::PrismJobState state, const juce::String& detail)
{
    lastJob_ = ui::PrismJobRow { {}, jobTitle_, detail, state };
    jobCancelling_ = false;
    modelJobStart_.reset();
    progress_.reset();
    model_.activityProgress = -1.0;
    trayClosed_ = false;
}

// The tray, its Cancel, and the top bar badge read the same active job as the panel activity row.
void PrismController::updateTray()
{
    ui::PrismJobTrayModel tray;
    if (activeJob_ != 0) {
        tray.current = ui::PrismJobRow { juce::String(activeJob_), progress_ ? model_.activity : jobTitle_,
                                         model_.matchPaused ? model_.match.timeLimitNotice : jobDetail_,
                                         jobCancelling_ ? ui::PrismJobState::Cancelling : ui::PrismJobState::Running,
                                         model_.activityProgress, model_.activityElapsed };
        if (activeJob_ != trayJob_) {
            trayJob_ = activeJob_;
            trayClosed_ = false;
        }
    }
    tray.last = lastJob_;
    tray.interrupted = interrupted_;
    tray.interruptedRetry = interrupted_.has_value() && interruptedRetry_.has_value();
    const auto shows = shell_.page() != &panel_ && !trayClosed_ && (tray.current || tray.last || tray.interrupted);
    tray_.setModel(std::move(tray));
    shell_.setJobTray(shows ? &tray_ : nullptr);
    shell_.setPrismJobCount(activeJob_ != 0 ? 1 : 0);
}

void PrismController::remember(const PrismLocalSource& source, bool front)
{
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&source](const PrismLocalSource& entry) {
        return entry.sourceId == source.sourceId;
    });
    if (found != recent_.end()) {
        if (!front)
            return;
        recent_.erase(found);
    }
    if (front)
        recent_.insert(recent_.begin(), source);
    else
        recent_.push_back(source);
    if (recent_.size() > static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows))
        recent_.resize(static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows));
}

void PrismController::show(const PrismLocalSource& source)
{
    clearSourceWork();
    model_.sourceId = fromUtf8(source.sourceId);
    model_.sourceName = fromUtf8(source.displayName);
    model_.sourceDetail = detailText(source);
    model_.durationSeconds = durationSeconds(source);
    model_.sampleRate = source.sampleRate;
    model_.frameCount = source.frameCount;
    loadSourceAudio(source.audioPath);
    model_.waveform.reserve(source.waveform.size());
    for (const auto& point : source.waveform)
        model_.waveform.push_back({ point.minimum, point.maximum });
}

void PrismController::clearSourceWork()
{
    stopAudition();
    stopListening();
    model_.listen = {};
    separationQueue_.clear();
    sourceAudio_.reset();
    sourceToken_ = 0;
    model_.sourceId.clear();
    model_.sourceName.clear();
    model_.sourceDetail.clear();
    model_.durationSeconds = 0.0;
    model_.sampleRate = 0.0;
    model_.frameCount = 0;
    model_.clipStart = 0;
    model_.clipEnd = 0;
    pairShown_ = false;
    pairStart_ = {};
    runningPairStart_ = {};
    pair_ = {};
    pairRevision_->fetch_add(1);
    clips_.clear();
    selectedClip_ = 0;
    model_.stems.clear();
    model_.selectedStem.clear();
    stems_ = {};
    noteAnalysis_ = {};
    clearMatch();
    showNotes(ui::PrismNotesState::None);
    model_.waveform.clear();
}

void PrismController::askRemove(const juce::String& sourceId)
{
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&sourceId](const PrismLocalSource& source) {
        return fromUtf8(source.sourceId) == sourceId;
    });
    if (found == recent_.end())
        return;
    const auto message = "Remove " + fromUtf8(found->displayName)
        + " from PRISM? Solstice stops its jobs and deletes its cached audio, stems, and notes. The original file "
          "and your saved presets stay.";
    // The prompt can answer after the controller goes away, so the accept function holds a weak copy of its life.
    auto accept = [this, life = std::weak_ptr<char>(life_), sourceId] {
        if (life.lock() != nullptr)
            removeSource(sourceId);
    };
    if (removePrompt_) {
        removePrompt_(message, std::move(accept));
        return;
    }
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::WarningIcon, "Solstice",
                                                                 message, "Remove", "Cancel", &shell_);
    juce::NativeMessageBox::showAsync(options, [accept = std::move(accept)](int result) {
        if (result == 1)
            accept();
    });
}

// The row goes away and Retry turns off at once. The folder goes away in finishRemovals when no job can use it.
void PrismController::removeSource(const juce::String& sourceId)
{
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&sourceId](const PrismLocalSource& source) {
        return fromUtf8(source.sourceId) == sourceId;
    });
    if (found == recent_.end() || removing(found->sourceId))
        return;
    Removal removal { *found };
    recent_.erase(found);
    const auto& id = removal.source.sourceId;
    if (interruptedSource_ == id)
        interruptedRetry_.reset();
    if (activeJob_ != 0 && activeSource_ == id) {
        removal.job = activeJob_;
        pendingStem_.clear();
        noteToken_ = 0;
        if (activeKind_ == JobKind::Local)
            importer_.cancel(activeJob_);
        else
            runner_.cancel(activeJob_);
        jobCancelling_ = true;
        model_.activity = "Cancelling";
    }
    if (model_.sourceId == sourceId) {
        // The source and stem reads hold the files open, so the folder waits until they stop.
        for (const auto token : { sourceToken_, stemToken_ }) {
            if (token == 0)
                continue;
            removal.reads.push_back(token);
            for (const auto& [job, jobToken] : jobTokens_)
                if (jobToken == token)
                    runner_.cancel(job);
        }
        clearSourceWork();
    }
    removals_.push_back(std::move(removal));
    finishRemovals();
    publish();
    startTimer(kDrainIntervalMs);
}

// Each removal waits for the job of its source, its reads, the catalog reads, and each import, because each of them
// can hold or write a file in the source folder.
void PrismController::finishRemovals()
{
    for (auto& removal : removals_) {
        if (removal.token != 0)
            continue;
        if (activeJob_ != 0
            && (activeJob_ == removal.job || activeKind_ == JobKind::Local || activeKind_ == JobKind::YouTube))
            continue;
        if (!catalogJobs_.empty())
            continue;
        if (std::any_of(jobTokens_.begin(), jobTokens_.end(), [&removal](const auto& entry) {
                return std::find(removal.reads.begin(), removal.reads.end(), entry.second) != removal.reads.end();
            }))
            continue;
        auto* cache = &cache_;
        removal.token = submit(JobKind::None, [cache, id = removal.source.sourceId](const std::function<bool()>&) {
            Outcome outcome;
            const auto result = cache->removeSource(id);
            outcome.ready = result == PrismCacheRemove::Removed || result == PrismCacheRemove::Missing;
            return outcome;
        });
    }
}

bool PrismController::removing(const std::string& sourceId) const
{
    return !sourceId.empty() && std::any_of(removals_.begin(), removals_.end(), [&sourceId](const Removal& removal) {
        return removal.source.sourceId == sourceId;
    });
}

// The model notes come only from noteAnalysis_, so a cleared or stale result shows no notes.
void PrismController::showNotes(ui::PrismNotesState state)
{
    model_.notesState = state;
    model_.notes.clear();
    if (state != ui::PrismNotesState::Ready || model_.sampleRate <= 0.0)
        return;
    const auto clipStart = static_cast<double>(model_.clipStart) / model_.sampleRate;
    model_.notes.reserve(noteAnalysis_.notes.size());
    for (const auto& note : noteAnalysis_.notes)
        model_.notes.push_back({ note.midiNote, note.frequencyHz, clipStart + note.startSeconds, clipStart + note.endSeconds });
}

void PrismController::publish()
{
    const bool running = matchRun_ && matchRun_->token == activeToken_ && !jobCancelling_ && !rejectMatch_;
    const auto [seconds, paused] = running ? matchRun_->clock.status() : std::pair { 0, false };
    model_.activeMatchSeconds = std::max(0, seconds);
    model_.noteModel = noteModelName(noteModel_);
    model_.noteModelSize = noteModel_ == PrismNoteModel::Small ? "small" : noteModel_ == PrismNoteModel::Medium ? "medium" : "large";
    model_.canChooseNoteModel = model_.sourceId.isNotEmpty() && !noteModelLocked();
    model_.activeMatchRun = seconds > 0 ? activeToken_ : 0;
    if (paused != model_.matchPaused && busy()) {
        model_.state = paused ? ui::PrismImportState::Idle : ui::PrismImportState::Importing;
        model_.match.timeLimitNotice = paused
            ? "Time limit reached. Select Continue +60 s to resume." : "";
        if (paused && match_.candidateDocument)
            match_.refinementIncomplete = true;
    }
    model_.matchPaused = paused;
    if (jobCancelling_ && progress_) {
        model_.activityProgress = -1.0;
        model_.activityDetail = jobDetail_ = "Stopping the job.";
    }
    if (jobCancelling_ || paused || (!modelJobStart_ && !running))
        model_.activityElapsed.clear();
    else if (model_.activityElapsed.isEmpty())
        model_.activityElapsed = clockText(running ? std::floor(matchRun_->clock.elapsed()) : 0.0) + " elapsed";
    model_.canStartMatch = !busy() && presetSource_ && renderer_ && !selectedStemPath().empty()
        && noteAnalysis_.status == PrismNoteAnalysisStatus::Ready && !noteAnalysis_.notes.empty();
    model_.canSwitchResult = matchRun_ && matchRun_->both && (running || !busy());
    model_.canPlayReference = false;
    model_.previews.clear();
    if (matchRun_ && (running || !busy())) {
        const std::lock_guard lock(matchRun_->mutex);
        model_.canPlayReference = audition_.ready() && matchRun_->reference != nullptr;
        for (const auto& preview : matchRun_->results[model_.resultMode == "scratch"].previews)
            model_.previews.push_back(preview.point);
    } else if (model_.playingRender) {
        stopAudition();
    }
    model_.clips.clear();
    for (const auto& clip : clips_)
        model_.clips.push_back({ clip.start, clip.end });
    model_.selectedClip = selectedClip_;
    model_.canMatchBoth = canMatchBoth();
    model_.canSelectStem = stemJob() && (!jobCancelling_ || pendingStem_.isNotEmpty());
    model_.match.loop = loop_;
    model_.pendingClips = activeKind_ == JobKind::Separate ? 0 : pendingClips();
    model_.listen.canPlay = sourceAudio_ != nullptr && audition_.ready();
    model_.listen.canPlayStem = audition_.ready() && !selectedStemPath().empty();
    model_.recent.clear();
    for (const auto& source : recent_)
        model_.recent.push_back({ fromUtf8(source.sourceId), fromUtf8(source.displayName), detailText(source) + ", cached" });
    panel_.setModel(model_);
    updateTray();
}

} // namespace solstice::app
