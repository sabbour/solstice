#pragma once

#include "PrismNoteAnalysis.h"
#include "../prism/PrismCmaEs.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::preset {
class PresetDocument;
}

namespace solstice::app {

/** Interleaved audio from one offline render. The renderer owns all data. */
struct PrismRenderAudio {
    std::uint32_t sampleRate = 0;
    std::size_t channels = 0;
    std::size_t frames = 0;
    std::vector<float> samples;
    std::string error;

    [[nodiscard]] bool ok() const noexcept {
        return error.empty() && sampleRate != 0 && channels != 0 && frames != 0
            && samples.size() % channels == 0
            && samples.size() / channels == frames;
    }

    /** Any thread can check the complete render. Quiet samples in either channel count as sound. */
    [[nodiscard]] bool silent() const noexcept {
        return std::none_of(samples.begin(), samples.end(), [](float sample) { return sample != 0.0f; });
    }
};

/** A bounded loss and score. Any thread can read the owned values. */
struct PrismAudioScore {
    bool valid = false;
    double loss = 0.0;
    double score = 0.0;
};

/** The matcher calls this on its worker after a complete evaluation, including ties.
 * Arguments are render count, current score and best accepted score. Return promptly without throwing. */
using PrismScoreProgress = std::function<void(std::size_t, double, double)>;
/** The worker lends each accepted improvement's exact renders for this call. The receiver must not throw. */
using PrismPreviewProgress = std::function<void(std::size_t, const std::vector<PrismRenderAudio>&)>;
/** The worker lends each complete trial's audio in clip order. Arguments are generation
 * (zero for the baseline), zero-based draw, render count and audio. Do not throw. */
using PrismTrialProgress = std::function<void(std::size_t, std::size_t, std::size_t,
                                              const std::vector<PrismRenderAudio>&)>;
/** The worker lends the original Factory name when refinement starts. Do not throw. */
using PrismFactorySelection = std::function<void(const std::string&)>;

struct PrismRankedCandidate;
/** The match worker lends the best three distinct sounds in ascending loss order
 * each time the list changes. Return promptly without throwing. Empty disables ranking.
 */
using PrismRankedProgress = std::function<void(const std::vector<PrismRankedCandidate>&)>;

/**
 * Compares complete offline renders at up to four proportional positions with
 * 512, 1024, and 2048-frame spectral magnitude error. It adds bounded
 * 512-frame RMS envelope error. Any thread can call. Invalid metadata or
 * non-finite audio returns an invalid score.
 */
[[nodiscard]] PrismAudioScore scorePrismAudio(
    const PrismRenderAudio& reference,
    const PrismRenderAudio& candidate);

/**
 * Full-clip stereo distance for the new matching pipeline. The caller owns the
 * audio through the call. Any thread can call it. It requires finite, matching
 * 48 kHz stereo lengths, at most prismMaximumMatchFrames. It returns an invalid
 * score on invalid input. It does not fit gain or onset; integration must apply
 * the same bounded alignment to every candidate before calling it. It does not
 * change scorePrismAudio.
 */
[[nodiscard]] PrismAudioScore scorePrismFullClip(
    const PrismRenderAudio& reference,
    const PrismRenderAudio& candidate);

/** Equal-weight full-clip distances. Any thread can own and read the results. */
struct PrismFullClipPairScore {
    std::array<PrismAudioScore, 2> clips;
    PrismAudioScore combined;
};

/**
 * Scores two clips independently and averages their distances before mapping
 * the combined score. The caller owns all audio through the call. Any thread
 * can call it. A failure in either clip makes the combined score invalid.
 * The individual clips keep their own results.
 */
[[nodiscard]] PrismFullClipPairScore scorePrismFullClipPair(
    const PrismRenderAudio& firstReference,
    const PrismRenderAudio& firstCandidate,
    const PrismRenderAudio& secondReference,
    const PrismRenderAudio& secondCandidate);

enum class PrismMatchStepStatus {
    Ready,
    NoImprovement,
    InvalidInput,
    RenderFailed,
    Cancelled,
    Stale
};

/** Inputs for one bounded edit. The caller owns all values through the call. */
struct PrismMatchStepRequest {
    std::uint64_t revision = 0;
    std::shared_ptr<const preset::PresetDocument> document;
    PrismRenderAudio reference;
    std::vector<PrismNote> notes;
    std::string fieldId;
    double candidateValue = 0.0;
    double minimumValue = 0.0;
    double maximumValue = 1.0;
    double beforeLoss = 0.0;
    std::uint32_t seed = 0;
    std::size_t tailFrames = 24000;
    std::size_t maximumFrames = 96000;
};

/** The inputs that turn detected notes into one timed offline render. */
struct PrismRenderRequest {
    std::vector<PrismNote> notes;
    /** Used only by the explicit seeded scratch probe render; zero keeps the normal stream. */
    std::uint32_t seed = 0;
    std::uint32_t sampleRate = 48000;
    std::size_t frames = 0;
    /** MIDI velocity for offline training; the app keeps the default of 100. */
    std::uint8_t velocity = 100;
};

/**
 * Renders one owned candidate in an offline process or native offline engine.
 * The job worker calls it. It must stop at its own safe points and report
 * cancellation through the returned error.
 */
using PrismCandidateRenderer = std::function<PrismRenderAudio(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled)>;

/**
 * One completed or rejected search step. A Ready result owns the candidate
 * document. No stale or cancelled result owns a candidate.
 */
struct PrismMatchStepResult {
    PrismMatchStepStatus status = PrismMatchStepStatus::InvalidInput;
    std::string error;
    double candidateValue = 0.0;
    PrismAudioScore before;
    PrismAudioScore after;
    std::shared_ptr<const preset::PresetDocument> candidateDocument;
};

/**
 * Applies one bounded field step, renders the detected notes, scores the full
 * audio, and commits only a current improvement. A job worker can call this
 * function. Cancellation, stale revisions, render failures, invalid edits, and
 * score failures return no candidate. Each call renders its own inputs.
 */
[[nodiscard]] PrismMatchStepResult runPrismMatchStep(
    const PrismMatchStepRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {});

/** The longest reference that PRISM matches: one four-second clip at 48 kHz. */
inline constexpr std::size_t prismMaximumMatchFrames = 4 * 48000 + 1;

/**
 * Reads one cached stem WAV file as a 48 kHz stereo reference. A mono stem
 * plays on both channels. A stem with more channels uses its first two. A job
 * worker can call it. The file is only read. A missing, unreadable, empty, or
 * longer than four seconds file, or a cancel, returns audio with an error.
 * The error names the failed file-open, WAV header, format, or sample-read stage.
 */
[[nodiscard]] PrismRenderAudio readPrismReference(
    const std::filesystem::path& stem,
    const std::function<bool()>& cancelled = {});

/**
 * Renders the timed notes of one request with the native offline engine at a
 * request velocity on MIDI channel 2. It compiles its own engine and never
 * touches the live audio engine. It keeps the fixed native Noise stream and
 * ignores request.seed. A job worker can call it. It checks cancelled between
 * 512-frame blocks. A compile failure or a cancel returns audio with an error.
 */
[[nodiscard]] PrismRenderAudio renderPrismNotes(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled);

/**
 * Renders as above but applies request.seed to native Noise streams for scratch
 * data generation. Only the offline probe calls it. The caller owns the
 * document through the call. Failure and cancellation match renderPrismNotes.
 */
[[nodiscard]] PrismRenderAudio renderPrismNotesSeeded(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled);

/** The first field that the bounded match considers. */
inline constexpr const char* prismMatchFieldId = "Filter 1 Cutoff";

enum class PrismFieldMatchStatus {
    Improved,
    NoImprovement,
    FieldInactive,
    InvalidInput,
    RenderFailed,
    Cancelled,
    Stale
};

/**
 * Inputs for one bounded match. The default request searches active Filter 1
 * Cutoff and one active Source Level. The notes use seconds from the start of
 * the reference. The caller owns all values through the call.
 */
struct PrismFieldMatchRequest {
    std::shared_ptr<const preset::PresetDocument> document;
    PrismRenderAudio reference;
    std::vector<PrismNote> notes;
    /** Empty starts the active-field search. A non-empty ID is validated strictly. */
    std::string fieldId;
    /** Field IDs that the user set in the open candidate. The search never changes them. */
    std::vector<std::string> pinned;
    /** Desktop Factory matches report the best complete proposal if initialization stops early. */
    bool reportPartialProposal = false;
    PrismScoreProgress scored;
    PrismPreviewProgress preview;
    PrismRankedProgress ranked;
    prism::PrismSearchProgress search;
    PrismTrialProgress trial;
    PrismFactorySelection factorySelected;
};

/**
 * One control that the candidate changes, with raw start and end values.
 * reason tells in one sentence why the new value matches the reference
 * better. clear is true when the clip gives enough evidence for the field:
 * at least prismClearNoteSeconds of notes for a level or tone field, and at
 * least prismClearReleaseTailFrames after the last note for the release.
 * Otherwise the change is an estimate.
 */
struct PrismFieldChange {
    std::string fieldId;
    double startValue = 0.0;
    double value = 0.0;
    std::string reason;
    bool clear = false;
};

/** The shortest total note time that makes a level or tone change clear: 0.2 s. */
inline constexpr double prismClearNoteSeconds = 0.2;

/**
 * The result of one bounded match. An Improved result owns a candidate.
 * A model match can also return its original factory candidate with
 * NoImprovement. before is the score of the starting document. after is
 * the best score. fieldId, startValue, and value give the first change, or
 * the first searched field without a change. changes lists the controls that
 * the candidate changes, in display order. The values are raw field values. renders counts
 * the offline renders, including the render of the starting document.
 */
struct PrismFieldMatchResult {
    PrismFieldMatchStatus status = PrismFieldMatchStatus::InvalidInput;
    std::string error;
    std::string fieldId;
    double startValue = 0.0;
    double value = 0.0;
    std::vector<PrismFieldChange> changes;
    PrismAudioScore before;
    PrismAudioScore after;
    std::size_t renders = 0;
    std::shared_ptr<const preset::PresetDocument> candidateDocument;
    /** The notes, rate, and length of each render of the match. A replay of the candidate uses it. */
    PrismRenderRequest render;
    /** The factory document used as the model candidate's starting point. */
    std::shared_ptr<const preset::PresetDocument> startingDocument;
    /** The native search completed fewer than 150 generations. The candidate remains usable. */
    bool refinementIncomplete = false;
};

/** The most candidate renders of one field search, after the starting render. */
inline constexpr std::size_t prismMaximumCandidateRenders = 8;

/** The release field that the default match searches after Filter 1 Cutoff. */
inline constexpr const char* prismReleaseFieldId = "Amp Envelope Release";

/** The shortest clip after the last note-off that gives evidence for R: 100 ms. */
inline constexpr std::size_t prismMinimumReleaseTailFrames = 4800;

/** The shortest clip after the last note-off that makes a release change clear: 300 ms. */
inline constexpr std::size_t prismClearReleaseTailFrames = 3 * prismMinimumReleaseTailFrames;

/** The error of a match that has no field to search, because the user pinned each one. */
inline constexpr const char* prismAllPinnedError =
    "You set each control that PRISM can change, so PRISM keeps them all.";

/**
 * The most candidate renders of a Cut and R match, after the starting render:
 * Cut, then R, then Cut again, and the Source Level competitor with half of
 * prismMaximumCandidateRenders.
 */
inline constexpr std::size_t prismMaximumCutReleaseCandidateRenders =
    3 * prismMaximumCandidateRenders + prismMaximumCandidateRenders / 2;

/**
 * Renders the starting document once. The default request then searches active
 * Filter 1 Cutoff and one active Source Level. If Filter 1 is active, Amp
 * Envelope Release is editable, and the reference continues for at least
 * prismMinimumReleaseTailFrames after the last note, the default request
 * searches Cutoff and Release. It searches Cutoff, then Release from the best
 * Cutoff, and then Cutoff again only if Release improved, with
 * prismMaximumCandidateRenders for each search. That candidate keeps both
 * edits and never changes Source Level. An active Source Level then searches
 * alone from the starting document with half of prismMaximumCandidateRenders,
 * and it replaces the Cut and R candidate only with a strictly lower loss.
 * An Improved result always has at least one change. Otherwise the Source
 * Level trial is optional. A missing, invalid, or uneditable Source Level does not stop the
 * requested field. It skips inactive fields and keeps the one field with the
 * lowest strict improvement. It shares prismMaximumCandidateRenders across the
 * fields. Each field moves up and down in steps of 20, 10, and 5 percent of
 * its schema range. Each candidate checks cancel and current at the points of
 * runPrismMatchStep. It never
 * changes the input document. The render length is the full reference, so the
 * tail after the last note fills the rest of the clip. A job worker can call
 * it. A request with no active field returns FieldInactive before any render.
 * A cancel or a stale input returns no candidate. A note end after the
 * reference end moves to the end. A missing requested field, no note inside
 * the reference, and render or score failures return an error and no candidate.
 *
 * A pinned field never changes. A pinned Cutoff leaves the Release search, a
 * pinned Release leaves the Cutoff search, and a pinned Source Level has no
 * competitor. If each field that the request can search is pinned, the
 * result is InvalidInput with prismAllPinnedError before any render. Each
 * change gets its reason and its evidence label.
 */
[[nodiscard]] PrismFieldMatchResult runPrismFieldMatch(
    const PrismFieldMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {});

/** One clip of a pair match: its reference stem and its notes in seconds from the clip start. */
struct PrismPairMatchClip {
    PrismRenderAudio reference;
    std::vector<PrismNote> notes;
};

/** Inputs for one pair match. The caller owns all values through the call. */
struct PrismPairMatchRequest {
    std::shared_ptr<const preset::PresetDocument> document;
    std::array<PrismPairMatchClip, 2> clips;
    /** Field IDs that the user set in the open candidate. The search never changes them. */
    std::vector<std::string> pinned;
    /** Desktop Factory matches report the best complete proposal if initialization stops early. */
    bool reportPartialProposal = false;
    PrismScoreProgress scored;
    PrismPreviewProgress preview;
    PrismRankedProgress ranked;
    prism::PrismSearchProgress search;
    PrismTrialProgress trial;
    PrismFactorySelection factorySelected;
};

/** The most renders of a pair match: the start and each Cut and R candidate, once for each clip. */
inline constexpr std::size_t prismMaximumPairRenders =
    2 * (prismMaximumCutReleaseCandidateRenders + 1);

/**
 * The result of one pair match. An Improved result owns a candidate.
 * A model match can also return its original factory candidate with
 * NoImprovement. before and after are the scores of the mean loss of the two
 * clips. clipBefore and clipAfter are the scores of each clip, in request
 * order. fieldId, startValue, value, and changes have the meaning of
 * PrismFieldMatchResult. worseClip is the index of the clip that the best
 * mean candidate makes worse when the result is NoImprovement for that
 * reason, or -1. render has the render request of each clip. renders counts
 * the offline renders, at most prismMaximumPairRenders.
 */
struct PrismPairMatchResult {
    PrismFieldMatchStatus status = PrismFieldMatchStatus::InvalidInput;
    std::string error;
    std::string fieldId;
    double startValue = 0.0;
    double value = 0.0;
    std::vector<PrismFieldChange> changes;
    PrismAudioScore before;
    PrismAudioScore after;
    std::array<PrismAudioScore, 2> clipBefore;
    std::array<PrismAudioScore, 2> clipAfter;
    int worseClip = -1;
    std::size_t renders = 0;
    std::shared_ptr<const preset::PresetDocument> candidateDocument;
    std::array<PrismRenderRequest, 2> render;
    /** The factory document used as the model candidate's starting point. */
    std::shared_ptr<const preset::PresetDocument> startingDocument;
    /** The native search completed fewer than 150 generations. The candidate remains usable. */
    bool refinementIncomplete = false;
};

/** Each entry owns its document and exact, unaligned renders in request order. */
struct PrismRankedCandidate {
    PrismPairMatchResult match;
    std::vector<PrismRenderAudio> audio;
};

/** A complete match snapshot. The worker calls it synchronously; it must return promptly and not call back into the match. */
using PrismMatchProgress = std::function<void(const PrismPairMatchResult&)>;

/**
 * Runs the Cut and R search of runPrismFieldMatch over two clips of one
 * source with one starting document. Each trial renders each clip separately
 * from the same candidate document, and never joins their audio or notes. The
 * trial loss is the mean of the two clip losses, so both clips have equal
 * weight. The search uses the same steps and budgets as the single-clip Cut and
 * R match, and an active Source Level competes alone from the starting
 * document. A candidate is Improved only when its mean loss is strictly lower
 * than the start and no clip has a higher loss than the start. A job worker can
 * call it. It never changes the input document. Filter 1 off returns
 * FieldInactive before any render. A clip without a note or with less than
 * prismMinimumReleaseTailFrames after its last note returns InvalidInput with
 * the clip number before any render. A cancel or a stale input returns no
 * candidate. Pinned fields follow the rules of runPrismFieldMatch, and the
 * evidence label of a change uses the weaker clip.
 */
[[nodiscard]] PrismPairMatchResult runPrismPairMatch(
    const PrismPairMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {});

} // namespace solstice::app
