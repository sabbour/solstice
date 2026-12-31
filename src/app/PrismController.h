#pragma once

#include "PrismAudition.h"
#include "PrismCache.h"
#include "PrismJobRecords.h"
#include "PrismJobRunner.h"
#include "PrismJointMatch.h"
#include "PrismLocalImport.h"
#include "PrismMatch.h"
#include "PrismNoteAnalysis.h"
#include "PrismSeparation.h"
#include "PrismStemChoice.h"
#include "PrismYouTubeAuth.h"
#include "PrismYouTubeBrowser.h"
#include "PrismYouTubeImport.h"
#include "PrismYouTubeSearch.h"
#include "PresetSave.h"

#include "panels/PrismJobTray.h"
#include "panels/PrismPanel.h"
#include "panels/YouTubeSignInPage.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace solstice::app {

/**
 * Separates one marked clip of a cached source into stems. A job worker calls
 * it with the cache of the controller, the cancellation of the job, and a
 * progress receiver that the panel and the job tray show. The function must
 * return soon after the cancellation turns true. Tests can give a fake. The
 * app gives separatePrismClip with the shipped model manifest.
 */
using PrismSeparator = std::function<PrismSeparationResult(
    PrismCache&, std::string_view sourceId, PrismSeparationClip, const std::function<bool()>& cancelled,
    const PrismProgress& progress)>;

/**
 * Returns the SHA-256 of the pinned separation model in lowercase hex, or an
 * empty string. A job worker calls it before a separation writes its record
 * and before a retry. It must not read the model file. The app gives
 * prismSeparationModelId with the shipped model manifest.
 */
using PrismSeparationModelId = std::function<std::string()>;

/**
 * Finds notes in one selected cached stem. A job worker calls it with the
 * controller cache and job cancellation. Tests can give a fake. The app gives
 * analyzePrismStem with the shipped model manifest.
 */
using PrismNoteAnalyzer = std::function<PrismNoteAnalysisResult(
    PrismCache&, std::string_view sourceId, const PrismNoteAnalysisInput&,
    const std::function<bool()>& cancelled)>;

/**
 * Chooses the stem of one separated clip. A job worker calls it with the
 * controller cache, the clip, its stems in model order, and the job
 * cancellation. Tests can give a fake. The app gives
 * choosePrismStemForClip with the note analyzer.
 */
using PrismStemChooser = std::function<PrismStemChoice(
    PrismCache&, std::string_view sourceId, PrismSeparationClip, const std::vector<std::filesystem::path>& stems,
    const std::function<bool()>& cancelled, PrismNoteModel model)>;

/**
 * One snapshot of the editor preset. generation changes with each edit and
 * each new document, so a match can find out that its starting preset is old.
 * The snapshot shares the document and never changes it.
 */
struct PrismStartingPreset
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::uint64_t generation = 0;
};

/**
 * Returns the current editor preset. The controller calls it on the message
 * thread when a match starts and while it runs. The app gives the preset
 * session. An empty function, or a null document, starts no match.
 */
using PrismPresetSource = std::function<PrismStartingPreset()>;

/** Gives the worker a value-owned snapshot of Factory Library preset paths. */
using PrismFactoryPresetSource =
    std::function<std::vector<std::filesystem::path>()>;

/**
 * Local-model match entry points.
 *
 * A null optional result reports a model or proposal error. The callbacks own
 * their model state and run on workers. Compare both calls one Factory matcher
 * and one From scratch matcher at the same time. progress receives complete
 * candidates synchronously and must return promptly. field and pair run the
 * Factory mode. scratchField and scratchPair run the From scratch mode and get
 * an empty factory list. An empty scratchField hides the MATCH MODE row.
 */
struct PrismJointMatchers
{
    std::function<std::optional<PrismFieldMatchResult>(
        const PrismFieldMatchRequest&,
        const std::vector<std::filesystem::path>&,
        const PrismCandidateRenderer&,
        const std::function<bool()>&,
        const std::function<bool()>&,
        const PrismMatchProgress&)> field;
    std::function<std::optional<PrismPairMatchResult>(
        const PrismPairMatchRequest&,
        const std::vector<std::filesystem::path>&,
        const PrismCandidateRenderer&,
        const std::function<bool()>&,
        const std::function<bool()>&,
        const PrismMatchProgress&)> pair;
    decltype(field) scratchField;
    decltype(pair) scratchPair;
};

/**
 * Opens Save As for a candidate document. The controller calls it on the
 * message thread when the user selects Save As in MATCH. The app gives the
 * candidate Save As of the editor, which writes a new preset to My presets and
 * leaves the editor preset unchanged. An empty function hides Save As.
 */
using PrismCandidateSaver = std::function<void(CandidateSaveAs)>;

/**
 * Asks the user to confirm the removal of a source. The controller calls it on
 * the message thread with the prompt text. The function calls accept on the
 * message thread only when the user confirms. A decline calls nothing. Tests
 * can give a fake. Without one, the controller shows a native OK and Cancel
 * box over the shell, as the editor does before it discards a candidate.
 */
using PrismRemovePrompt = std::function<void(const juce::String& message, std::function<void()> accept)>;

/**
 * Opens a candidate in the editor and leaves it again. The controller calls
 * each function on the message thread. open puts the candidate in the editor
 * as an unsaved draft and keeps the earlier editor preset. It returns an
 * attachment number, or zero when the editor refused it. owns returns true
 * while the candidate of that attachment is the editor preset. discard
 * restores the earlier preset when the candidate of that attachment is still
 * the editor preset, and asks first when the user edited it. Another
 * attachment changes nothing. The app gives EditorController. Empty functions
 * hide Open Candidate.
 */
struct PrismCandidateEditor
{
    std::function<std::uint64_t(std::shared_ptr<const preset::PresetDocument>)> open;
    std::function<bool(std::uint64_t)> owns;
    std::function<void(std::uint64_t)> discard;
    /** Puts the PRISM marks on the changed controls of the open candidate of that attachment. Empty: no marks. */
    std::function<void(std::uint64_t, std::vector<CandidateMark>)> mark;
    /**
     * Replaces the open candidate of that attachment with a candidate of a match that started from it, and keeps
     * the pins. It returns false when the editor refused it. Empty: Open Candidate refuses while a candidate is open.
     */
    std::function<bool(std::uint64_t, std::shared_ptr<const preset::PresetDocument>, std::vector<CandidateMark>)> update;
    /** Returns the field IDs that the user set in the open candidate, or nothing. Empty: no pins. */
    std::function<std::vector<std::string>()> pinned;
    /** Shows a control on its editor page and gives it the focus. Empty: a Changes line does nothing. */
    std::function<void(const std::string&)> focus;
};

/**
 * Connects the PRISM panel to the local WAV importer, the YouTube source,
 * stem separation, note analysis, and the bounded match.
 *
 * The app owns the controller. The shell must outlive it. Construct, call,
 * and destroy it on the JUCE message thread. The controller sets the PRISM
 * and page callbacks of the shell and shows its panel as the PRISM page. It sends imports, cache
 * reopens, tool checks, tool downloads, YouTube searches, YouTube imports, and
 * clip separations and note analysis to the job runner and drains their
 * results with a timer,
 * so the message thread never waits for file, process, model, or network
 * work. One job at a time can use the panel activity row. The controller
 * applies the results of that job. Errors show in the panel.
 * Destruction removes the page, cancels pending work, and waits for the active
 * worker. A separation stops its inference call when it is cancelled.
 *
 * With a browser, the YOUTUBE section shows the saved sign-in. Sign in to
 * YouTube shows the sign-in page in the shell with a browser session. When a
 * cookie read has an active YouTube sign-in, a worker saves it encrypted, the
 * PRISM page shows again, and an import that YouTube refused for a missing
 * sign-in runs again. Cancel, or another page, ends the sign-in and saves
 * nothing. When PRISM first opens with a sign-in from the page, a hidden
 * session loads YouTube once and saves fresh cookies. Sign out deletes the
 * saved sign-in on a worker and the cookies of the browser profile. Each
 * import gets the saved sign-in through PrismYouTubeAccount.
 *
 * After a separation, the controller runs the stem chooser on a heavy worker
 * with the same activity row, token, and Cancel. It selects the chosen stem,
 * shows the choice as measured or as an estimate, and starts the note
 * analysis. A chip selects another stem from the same cached stems, and that
 * choice replaces the automatic one. If the chooser is missing, fails, or is
 * cancelled, no stem is selected and the user selects one. A failure shows
 * its reason. Each clip slot keeps its own choice.
 *
 * When the selected stem has notes, Start matching starts a local-model match
 * on a heavy worker. A missing model or unusable proposal shows an error. The
 * match does not change the editor preset, the stem, or the source. An edit of
 * the editor preset during the match makes its result stale. The timer checks
 * the preset generation while a result shows.
 * At the deadline the worker waits for Continue, Stop and keep, or Cancel.
 * A replacement job retires the paused run before it starts. Save As keeps
 * the run. Opening the candidate in the editor ends it.
 *
 * MATCH MODE selects Factory, From scratch or Compare both for the next match.
 * A mode change cancels a running match and rejects late results. Compare both
 * calls the two matchers concurrently with the same input and time limit.
 * Each matcher owns its result. A failure in one leaves the other available.
 * SelectResultMode changes playback and Save As without a new search.
 *
 * Save As in MATCH sends the candidate of an Improved result to the saver.
 * The controller checks that the editor preset generation and the selected
 * stem are still those of the match when the user selects Save As and again
 * before the write. An old candidate is not saved, and the panel shows the
 * result as old. The editor preset and the candidate do not change.
 *
 * Open Candidate in MATCH sends the candidate of a current Improved result to
 * the editor, which opens it as an unsaved draft. The panel then shows the
 * Opened state with Discard and gets no more updates for that result. Discard
 * sends the attachment of that open to the editor. When the editor no longer
 * shows that candidate, the panel shows the result as old.
 *
 * MATCH lists each change with its reason and evidence label. A Changes line
 * sends the field ID to the focus function of the editor. After an open, the
 * controller sends the marks of the changes to the editor. Each match asks the
 * editor for the pinned fields and leaves them out of the search. The same stem
 * runs the match again from an open candidate. While the editor still owns the
 * last candidate that PRISM opened, Open Candidate replaces it through update.
 *
 * After an Improved match, the match job renders the candidate once more and
 * sets it and the reference stem to the same level. Play Reference and Play
 * Candidate send that audio to the audition output in place of the live
 * output. Nothing plays until the user selects one. A switch between them
 * keeps the playback position. Loop makes the audio repeat the clip until
 * Stop. A change of Loop during playback keeps the sound and its position.
 * Stop, a clip or stem change, a new source, a
 * stale result, Save As, leaving the PRISM page, and destruction stop the audio.
 *
 * Root, +3rd, +5th, and +Oct render one note of the candidate on a heavy
 * worker with the same activity row, token, and Cancel. The note is 0, 4, 7,
 * or 12 semitones above the first detected note of the match, and a note above
 * MIDI 127 is unavailable. The render uses the candidate document of the
 * shown result. The note plays once from its start, also with Loop on. A note
 * that interrupts A/B keeps the A/B position, and the next Play Reference or
 * Play Candidate continues there. Stop, Cancel, and each rule that stops the
 * audio also drop a note that is still rendering, so it never plays late.
 * When the output cannot play, the panel shows the reason and plays nothing.
 *
 * One source can keep two clip slots. Add clip adds the second slot after the
 * first clip is marked, and a clip chip selects a slot. MarkClip marks the
 * selected slot and refuses a range that overlaps or touches the other clip,
 * so two passages never form one input. A mark starts no separation. It clears
 * the stems of the slot, and the new clip plays once when the source audio is
 * ready. SeparateClips separates each marked slot without stems, one after
 * another on heavy workers, with the selected slot last. Only the selected slot
 * goes on to the stem choice. Another slot chooses its stem when the user
 * selects it. A separator change of a separated slot clears its stems, so the
 * next SeparateClips separates only that slot. Each slot keeps its own stems, notes,
 * match, candidate, and audio. A switch needs an idle panel, stops the audio,
 * and shows the saved results of the selected slot without a new job. A
 * saved result that started from an older editor preset shows as old.
 *
 * When a source opens and the audition output is ready, a worker reads the
 * whole cached WAV with readPrismSourceAudio. The transport then plays it.
 * PlaySource plays it from the playhead or pauses it in place with the pause
 * function of the output. Seek moves the playhead, and while the source plays
 * it moves the output with its seek function. Without seek or pause, the
 * controller plays the source again from the new frame. MarkPoint sets a clip
 * start at the playhead, and the next MarkPoint marks the clip from that start
 * to the playhead, at most four seconds long. PlayClip plays a copy of the
 * source frames of a clip once, and PlayStem reads the selected stem on a
 * worker and plays it once. The timer moves the playhead with the output
 * status. The transport and A/B share the output, so each stops the other.
 * Leaving the page, a new source, and destruction stop the transport.
 *
 * Match both clips runs runPrismPairMatch on a heavy worker with the same activity row, token, and Cancel. It needs
 * two marked clips of the open source that each have a selected stem, notes, and at least 0.1 s after the last note.
 * It reads both stems and one snapshot of the editor preset, and it never joins their audio or notes. The automatic
 * match of each clip and its saved result stay as they are. The pair result keeps the source, the preset generation,
 * and the revision, range, and stem of each clip. A clip revision changes with each mark, stem, and note result. A
 * change of any of them makes a running pair match stale, and a shown pair result goes away. An Improved pair result
 * shows in MATCH with the score of each clip. A/B plays the clip that was selected when the match started, and Save
 * As checks the pair again before the write. The pair result has no Open Candidate and no note buttons. A clip
 * switch, a mark, a stem change, and a new source show the result of the selected clip again. Cancel, a stale
 * pair match, or a pair result that is not better for both clips leaves the result of each clip in place.
 *
 * While another page shows, the shell job tray shows the active job and the
 * result of the last active job that ended, and the top bar badge counts the
 * active job. Leaving and opening the PRISM page do not cancel a job, except a
 * note render, which stops with the audio. Cancel in the tray sends the ID of
 * its job, and the controller cancels only the job with that ID, so a late
 * click never cancels a newer job. Only the outcome of the current job sets
 * the last result. The tray close button hides the tray until the next job
 * starts or ends. The last result stays in memory and is lost at exit.
 *
 * Each clip separation keeps a record file below cacheRoot/jobs while it
 * runs. The separation worker writes it before the separation starts. After
 * the controller applies the end of that separation, the record thread
 * removes it. On destruction, the record of a separation that has not ended
 * in the controller stays. Construction queues one read of the records. When
 * it finds a separation record of a process that exited, the tray shows the
 * newest one as Interrupted, also before PRISM opens. That row has no
 * Cancel and does not count as a running job. Nothing starts on its own.
 * Its close button removes only that record. The controller never removes
 * the record of another running process.
 *
 * With the model identity, the worker writes a version 2 record with the
 * source ID, the clip range, the model, and the recipe, and the row shows
 * Retry. Retry runs on a heavy worker with the activity row, Cancel, and a
 * new job ID. The worker reads the source record, checks that the clip fits
 * in the source and is at most four seconds long, and checks the model and
 * the recipe. It holds the cached WAV against writes and compares its hash
 * with the source ID. If a check fails, nothing starts, the record stays, and
 * the row comes back without Retry. Then the worker claims the record with
 * PrismJobRecords::claim under a new record name. If the claim fails because
 * another process took the record, nothing starts and the row goes away.
 * Otherwise the worker calls the separator with the recorded clip and keeps
 * the WAV held until the separator returns. A retry changes no source, clip
 * slot, stem, note result, match, or editor preset. The stems stay in the
 * cache for the next mark of the clip.
 *
 * Remove on a recent source row asks through the remove prompt, which names
 * the source. A decline changes nothing. On confirm, the row goes away, and an
 * Interrupted row of that source loses Retry at once. The controller cancels
 * the active job when it belongs to the source: a reopen, a separation, a
 * stem choice, a note analysis, a match, a pair match, a note render, or a
 * retry. If the source is open, the page closes it: the audio stops, and the
 * clips, the waiting separations, the stems, the notes, the match, and the
 * pair result go away. A candidate that is open in the editor stays there as
 * an unsaved draft. When the job of the source, the source and stem reads,
 * each catalog read, and each import have stopped, the controller removes the
 * Interrupted row and the exited records of the source, and a worker removes
 * the cached source folder with PrismCache::removeSource. A job of the source
 * that ends after the removal shows as Stopped and changes nothing on the
 * page. An import that gives the source while it is removed does not open it.
 * If the folder cannot be removed, the error banner names the source, the row
 * comes back, and the cache keeps the whole source. The controller never
 * touches the original file, a preset, a model, or another source.
 */
class PrismController final : private juce::Timer
{
public:
    /**
     * Construction performs no I/O. With an empty cache root, the panel shows an
     * error for each import or reopen, and the controller does no file work.
     * toolManifest is the tracked YouTube tool list that ships next to the
     * app. An empty path or an empty cache root hides the YouTube section.
     * Otherwise the search field shows at once. The first search or YouTube
     * import downloads the pinned tools below cacheRoot/tools as a Tools job
     * with Cancel, then runs that same request. Cancel or a failed download
     * drops the request. Conversions stage below cacheRoot/staging. Tests can
     * give a process runner and an HTTPS transport, so no real process starts
     * and no network request occurs. An empty runner uses the safe Windows
     * process wrapper, and an empty transport uses WinHTTP. The same transport
     * loads the result thumbnails. An empty
     * separator makes each marked clip show an error. An empty analyzer leaves
     * a selected stem unchanged. An empty preset source or renderer starts no
     * match. The app gives the preset session and renderPrismNotes. An
     * empty saver hides Save As in MATCH. An audition output that is not
     * ready hides Play Reference and Play Candidate. An empty chooser selects
     * no stem after a separation. An empty candidate editor hides Open
     * Candidate. owner names the process that owns the job records of this
     * controller. An unknown owner uses the current process. Tests can give a
     * process that exited. An empty separation model writes version 1 records
     * and shows no Retry. browser opens the YouTube sign-in sessions. The
     * saved sign-in stays below cacheRoot. An empty browser hides the sign-in
     * line. deformerSeparator and deformerModel give the DeFormer separator and
     * its model ID in the form of separator and separationModel. Without
     * deformerSeparator, the panel shows no SEPARATOR row, and each clip uses
     * separator. A Retry uses the separator whose model ID matches the record.
     */
    PrismController(ui::AppShell& shell, std::filesystem::path cacheRoot,
                    std::filesystem::path toolManifest = {}, PrismProcessRunner processRunner = {},
                    PrismSeparator separator = {}, PrismNoteAnalyzer analyzer = {},
                    PrismPresetSource presetSource = {}, PrismCandidateRenderer renderer = {},
                    PrismCandidateSaver saver = {}, PrismAuditionOutput audition = {},
                    PrismStemChooser chooser = {}, PrismCandidateEditor editor = {},
                    PrismJobOwner owner = {}, PrismSeparationModelId separationModel = {},
                    PrismYouTubeHttpsTransport httpsTransport = {}, PrismYouTubeBrowser browser = {},
                    PrismSeparator deformerSeparator = {}, PrismSeparationModelId deformerModel = {},
                    PrismFactoryPresetSource factoryPresets = {},
                    PrismJointMatchers jointMatchers = {});
    ~PrismController() override;

    PrismController(const PrismController&) = delete;
    PrismController& operator=(const PrismController&) = delete;

    /**
     * Selects EditorTab::Prism and shows the panel as the PRISM page. The PRISM
     * button calls it. The first show lists the cached sources. If the page
     * shows, it does nothing.
     */
    void open();
    /** Reads the desktop match limit and writes later changes to settings. The caller owns settings
     * through controller destruction. Call on the message thread. Invalid values use the default. */
    void useMatchSettings(juce::PropertySet& settings);
    /** Settings reads these values on the message thread. A job locks the size through stem analysis. */
    PrismNoteModel noteModel() const noexcept { return noteModel_; }
    bool noteModelLocked() const noexcept { return busy(); }
    /** On the message thread, save the size and reset both clips. Ignore changes during a job or outside the menu. */
    void selectNoteModel(int index);
    /** The desktop owns the callback target through controller destruction.
     * Call on the message thread. An empty callback hides the settings link. */
    void useTokenSettings(std::function<void()> openSettings, PrismTokenStore tokens = {});
    /** Refresh the first-use link on the message thread after a token change.
     * If Windows cannot read the credential, treat it as absent. */
    void refreshTokenSettings();
    /** Handles one panel action. The panel callback calls it. Tests can call it. */
    void act(const ui::PrismAction& action);
    /** Drains the finished jobs and updates the panel. The timer calls it. Tests can call it. */
    void drain();
    /** Returns the job runner. The controller owns it. Tests can fill its workers to hold a job in the queue. */
    PrismJobRunner& runner() noexcept { return runner_; }
    /** Returns the panel. The controller owns it. */
    ui::PrismPanel& panel() noexcept { return panel_; }
    /** Returns the YouTube sign-in page. The controller owns it and shows it while a sign-in runs. */
    ui::YouTubeSignInPage& signInPage() noexcept { return signInPage_; }
    /** Returns the job tray. The controller owns it. The shell shows it while another page shows. */
    ui::PrismJobTray& jobTray() noexcept { return tray_; }
    /** Returns the cached file of the selected stem, or an empty path. The path stays valid until the source is removed. */
    std::filesystem::path selectedStemPath() const;
    /** The controller owns the latest selected-stem note result. The message thread can read it. */
    const PrismNoteAnalysisResult& noteAnalysis() const noexcept { return noteAnalysis_; }
    /**
     * The controller owns the latest match result of the selected stem. Its
     * candidate document stays out of the editor. The message thread can read it.
     */
    const PrismFieldMatchResult& matchResult() const noexcept { return match_; }
    /** The controller owns the last pair result that the panel shows. The message thread can read it. */
    const PrismPairMatchResult& pairMatchResult() const noexcept { return pair_; }
    /** Replaces the remove prompt. Call it on the message thread. An empty prompt uses the native box. */
    void setRemovePrompt(PrismRemovePrompt prompt) { removePrompt_ = std::move(prompt); }

private:
    enum class JobKind
    {
        None,
        Local,
        Tools,
        Search,
        YouTube,
        Separate,
        Choose,
        Analyze,
        Match,
        Pair,
        Note,
        Retry
    };
    struct Inbox;
    struct Outcome;
    struct MatchRun;
    // The saved results of one clip slot while another slot is selected. The selected slot keeps its live state in
    // the members below, and stash() copies it here before a switch.
    struct ClipState
    {
        std::uint64_t start = 0;
        std::uint64_t end = 0;
        // The clip separates with DeFormer, not with HTDemucs.
        bool deformer = false;
        std::vector<std::filesystem::path> stems;
        juce::String selectedStem;
        ui::PrismStemChoiceState stemChoice = ui::PrismStemChoiceState::None;
        PrismNoteAnalysisResult noteAnalysis;
        ui::PrismNotesState notesState = ui::PrismNotesState::None;
        PrismFieldMatchResult match;
        PrismStartingPreset matchStart;
        std::filesystem::path matchStem;
        std::shared_ptr<const PrismRenderAudio> referenceAudio;
        std::shared_ptr<const PrismRenderAudio> candidateAudio;
        ui::PrismMatchModel matchModel;
        std::shared_ptr<MatchRun> run;
        juce::String resultMode;
        std::uint64_t opened = 0;
        // Changes with each mark, stem, and note result of the clip. The selected slot keeps it current too.
        std::uint64_t revision = 0;
    };
    // The identity of one pair match: the source, the preset, each clip, and the clip that was selected at its start.
    struct PairClip
    {
        std::uint64_t revision = 0;
        std::uint64_t start = 0;
        std::uint64_t end = 0;
        std::filesystem::path stem;
    };
    struct PairStart
    {
        juce::String sourceId;
        PrismStartingPreset preset;
        std::array<PairClip, 2> clips;
        std::size_t launch = 0;
    };

    // A YouTube request that waits for the tool download. An empty video ID means a search for query.
    struct PendingYouTube
    {
        juce::String query;
        std::string videoId;
        std::string displayName;
    };

    void timerCallback() override;
    void selectClip(const juce::String& index);
    void addClip();
    void stash();
    void restore(std::size_t index);
    void startImport(const std::filesystem::path& path);
    void checkTools();
    void startTools(PendingYouTube pending);
    void startSearch(const juce::String& query);
    void runSearch(const juce::String& text);
    void startYouTubeImport(const juce::String& videoId);
    void runYouTubeImport(const std::string& videoId, const std::string& displayName);
    void showResults();
    void requestThumbnails();
    void checkAccount();
    void startSignIn();
    void signInCookies(std::vector<win::BrowserCookie> cookies);
    void closeSignIn(bool completed);
    void startSignOut();
    void retire(std::unique_ptr<PrismBrowserSession>& session);
    void markClip(const juce::String& range);
    void separateClips();
    void runSeparation();
    bool clipPending(std::size_t index) const;
    int pendingClips() const;
    void loadSourceAudio(const std::filesystem::path& path);
    void playSource();
    void seekSource(const juce::String& value);
    void markPoint();
    void playClip(const juce::String& value);
    void playStem();
    void startListening(ui::PrismListenState state, std::shared_ptr<const PrismRenderAudio> audio, std::size_t start,
                        std::uint64_t offset, double scale, int clip);
    void stopListening();
    std::uint64_t listenPosition();
    void selectSeparator(const juce::String& id);
    void selectMatchMode(const juce::String& id);
    void startRetry(const juce::String& name);
    void startStemChoice();
    void selectStem(const juce::String& id);
    void startNoteAnalysis();
    void startMatch();
    void startPairMatch();
    void launchMatch(bool pair);
    void readMatch(bool switching = false);
    bool canMatchBoth() const;
    PairStart pairSnapshot() const;
    bool pairCurrent() const;
    bool pairCurrent(const PairStart& start) const;
    void showPair(PrismPairMatchResult result, std::shared_ptr<const PrismRenderAudio> reference,
                  std::shared_ptr<const PrismRenderAudio> candidate);
    void leavePair();
    void touchClip();
    std::filesystem::path stemPathOf(std::size_t index) const;
    const PrismNoteAnalysisResult& notesOf(std::size_t index) const;
    void clearMatch();
    void saveCandidate();
    void openCandidate();
    // The marks of the shown match: each change with the reason that the editor shows.
    std::vector<CandidateMark> candidateMarks() const;
    void setLoop(bool on);
    void play(ui::PrismAuditionState which, bool restart = false);
    void playNote(const juce::String& semitones);
    void stopAudition();
    void dropStaleMatch();
    bool candidateCurrent() const;
    bool runCurrent() const;
    bool matchCurrent(const PrismStartingPreset& start) const;
    void showMatch(const PrismStartingPreset& start);
    bool showsMatchResult() const noexcept;
    void showNotes(ui::PrismNotesState state);
    void finishJob(ui::PrismJobState state, const juce::String& detail);
    void updateTray();
    void pageChanged();
    std::uint64_t submit(JobKind kind, std::function<Outcome(const std::function<bool()>&)> work,
                         PrismJobClass jobClass = PrismJobClass::Normal);
    void begin(JobKind kind, const juce::String& activity, const juce::String& detail);
    void applyOutcome(Outcome outcome);
    bool busy() const noexcept { return activeJob_ != 0; }
    void retirePausedMatch();
    void startReopen(const juce::String& sourceId, const juce::String& name);
    bool refuseWithoutCache();
    void listCachedSources();
    void apply(PrismLocalImportResult result);
    void remember(const PrismLocalSource& source, bool front);
    void show(const PrismLocalSource& source);
    // Stops the audio and drops the clips, stems, notes, match, and pair result of the open source.
    void clearSourceWork();
    void askRemove(const juce::String& sourceId);
    void removeSource(const juce::String& sourceId);
    void finishRemovals();
    bool removing(const std::string& sourceId) const;
    void publish();

    ui::AppShell& shell_;
    ui::PrismPanel panel_;
    ui::PrismJobTray tray_;
    PrismCache cache_;
    // The records outlive the runner, so a separation worker can write its record until the runner joins it.
    PrismJobRecords records_;
    PrismJobRunner runner_;
    PrismLocalImporter importer_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::filesystem::path manifest_;
    PrismProcessRunner process_;
    PrismSeparator separator_;
    PrismNoteAnalyzer analyzer_;
    PrismPresetSource presetSource_;
    PrismCandidateRenderer renderer_;
    PrismCandidateSaver saver_;
    PrismAuditionOutput audition_;
    PrismStemChooser stemChooser_;
    PrismCandidateEditor editor_;
    PrismSeparationModelId separationModel_;
    PrismSeparator deformerSeparator_;
    PrismSeparationModelId deformerModel_;
    PrismFactoryPresetSource factoryPresets_;
    PrismJointMatchers jointMatchers_;
    // The editor attachment of the candidate that Open Candidate opened for the selected clip, or zero.
    std::uint64_t opened_ = 0;
    // The editor attachment of the last candidate that PRISM opened. A new match keeps it, so Open Candidate can
    // replace a candidate that the editor still owns.
    std::uint64_t editorCandidate_ = 0;
    // The leveled 48 kHz audio of the shown Improved match. Both are null without a playable result.
    std::shared_ptr<const PrismRenderAudio> referenceAudio_;
    std::shared_ptr<const PrismRenderAudio> candidateAudio_;
    // Loop stays on for every result and clip until the user turns it off.
    bool loop_ = false;
    // The token of the note render that plays when it finishes. Zero means that no note waits to play.
    std::uint64_t noteToken_ = 0;
    // The A/B frame that a note interrupted. The next Play Reference or Play Candidate continues there.
    std::optional<std::size_t> abCursor_;
    // The audio of the open source at its own rate, or null until the load job ends. The transport plays it.
    std::shared_ptr<const PrismRenderAudio> sourceAudio_;
    // The source frame of frame 0 of the audio that the transport plays, and the source frames for each of its frames.
    std::uint64_t listenOffset_ = 0;
    double listenScale_ = 1.0;
    // The outcome tokens of the source load and of the stem read for Play stem. Zero means that no job waits.
    std::uint64_t sourceToken_ = 0;
    std::uint64_t stemToken_ = 0;
    // The clips that Separate still has to separate, in order. The selected clip comes last.
    std::vector<std::size_t> separationQueue_;
    // The saver callbacks hold a weak copy, so they do nothing after the controller goes away.
    std::shared_ptr<char> life_ { std::make_shared<char>() };
    std::shared_ptr<Inbox> inbox_;
    std::uint64_t activeJob_ = 0;
    JobKind activeKind_ = JobKind::None;
    std::uint64_t activeToken_ = 0;
    std::uint64_t checkToken_ = 0;
    std::uint64_t nextToken_ = 0;
    std::vector<PrismYouTubeCombinedSearchItem> results_;
    PrismYouTubeHttpsTransport httpsTransport_;
    // Decoded result thumbnails by video ID, oldest first in thumbnailOrder_. The cache keeps at most 48 and lives in memory.
    std::map<std::string, juce::Image> thumbnailCache_;
    std::vector<std::string> thumbnailOrder_;
    // Outcome token to video ID, for each thumbnail download that has not ended.
    std::map<std::uint64_t, std::string> thumbnailJobs_;
    // The search or import that runs after the current tool download.
    std::optional<PendingYouTube> pendingYouTube_;
    // The saved YouTube sign-in. Workers read and write it, so the message thread never waits on its files.
    std::shared_ptr<const PrismYouTubeAccount> account_;
    PrismYouTubeBrowser browser_;
    ui::YouTubeSignInPage signInPage_;
    std::unique_ptr<PrismBrowserSession> signInSession_;
    std::unique_ptr<PrismBrowserSession> refreshSession_;
    std::unique_ptr<PrismBrowserSession> clearSession_;
    // A session can end in its own callback, so the next drain destroys it.
    std::vector<std::unique_ptr<PrismBrowserSession>> retiredSessions_;
    // Outcome tokens of the account status, save, and sign-out jobs.
    std::uint64_t accountToken_ = 0;
    std::uint64_t saveToken_ = 0;
    std::uint64_t signOutToken_ = 0;
    bool accountRefreshed_ = false;
    // The import that YouTube refused without a sign-in. A completed sign-in runs it again.
    std::optional<PendingYouTube> signInImport_;
    // The video and name of the running or last YouTube import.
    std::optional<PendingYouTube> importing_;
    // Runner job ID to outcome token, for each submitted job without a terminal runner update.
    std::map<std::uint64_t, std::uint64_t> jobTokens_;
    std::set<std::uint64_t> catalogJobs_;
    std::vector<PrismLocalSource> recent_;
    // The clip slots of the open source, at most PrismPanel::maximumClips. Only unselected slots hold current data.
    std::vector<ClipState> clips_;
    std::size_t selectedClip_ = 0;
    // The cached stem files of the selected clip in model order. An empty list means no stems.
    std::vector<std::filesystem::path> stems_;
    // The progress of the running separation. Its worker writes it, and drain shows it.
    struct Progress;
    std::shared_ptr<Progress> progress_;
    std::shared_ptr<MatchRun> matchRun_;
    std::shared_ptr<MatchRun> previousPairRun_;
    PrismNoteAnalysisResult noteAnalysis_;
    PrismFieldMatchResult match_;
    // The preset snapshot of the running or last match.
    PrismStartingPreset matchStart_;
    // The stem file of the running or last match.
    std::filesystem::path matchStem_;
    // The match worker compares its revision with this value at each safe point. Any newer value makes it stale.
    std::shared_ptr<std::atomic<std::uint64_t>> matchRevision_ { std::make_shared<std::atomic<std::uint64_t>>(0) };
    // The pair result that the panel shows in place of the result of the selected clip, and its identity. While
    // pairShown_ is true, match_, matchStart_, matchStem_, and the A/B audio hold the pair result, and the slot of the
    // selected clip holds its own result.
    PrismPairMatchResult pair_;
    PairStart pairStart_;
    PairStart runningPairStart_;
    bool pairShown_ = false;
    bool pairKeepPrevious_ = false;
    std::uint64_t clipRevision_ = 0;
    // The pair worker compares its revision with this value at each safe point.
    std::shared_ptr<std::atomic<std::uint64_t>> pairRevision_ { std::make_shared<std::atomic<std::uint64_t>>(0) };
    ui::PrismPanelModel model_;
    juce::PropertySet* matchSettings_ = nullptr;
    PrismNoteModel noteModel_ = PrismNoteModel::Large;
    std::function<void()> openTokenSettings_;
    PrismTokenStore tokens_;
    bool listed_ = false;
    // True while the shell shows the PRISM page. The page callback compares it to see that the page left.
    bool shown_ = false;
    // The title and detail of the active job for the job tray, and whether the user asked it to stop.
    juce::String jobTitle_;
    juce::String jobDetail_;
    std::optional<std::chrono::steady_clock::time_point> modelJobStart_;
    bool jobCancelling_ = false;
    // A stem chip that the user selected during the stem choice, the note analysis, or the match. The job stops,
    // and this stem then replaces it.
    juce::String pendingStem_;
    // A mode change cancelled the running match. Its late result never shows.
    bool rejectMatch_ { false };
    bool stemJob() const noexcept
    {
        return activeKind_ == JobKind::Choose || activeKind_ == JobKind::Analyze || activeKind_ == JobKind::Match;
    }
    // The result of the last active job that ended. Only the outcome of the current token sets it.
    std::optional<ui::PrismJobRow> lastJob_;
    // The close button of the tray hides it until the next job starts or ends.
    bool trayClosed_ = false;
    std::uint64_t trayJob_ = 0;
    // The record of the active separation, or empty.
    std::string separationRecord_;
    // The interrupted separation that the tray shows until the user closes its row. Its ID is the record name.
    std::optional<ui::PrismJobRow> interrupted_;
    // The inputs of the shown row when it can retry, and the row while its retry runs.
    std::optional<PrismSeparationRetry> interruptedRetry_;
    std::optional<ui::PrismJobRow> retryingRow_;
    bool scanning_ = false;
    // The source of the active job, or empty when the job belongs to no source, as an import or a search.
    std::string activeSource_;
    // A source that the user removed. Its folder goes away when the jobs that can use it have stopped.
    struct Removal
    {
        PrismLocalSource source;
        // The active job of the source when the user removed it, or zero.
        std::uint64_t job = 0;
        // The outcome tokens of the source and stem reads that must stop first.
        std::vector<std::uint64_t> reads;
        // The outcome token of the folder removal, or zero until it starts.
        std::uint64_t token = 0;
    };
    std::vector<Removal> removals_;
    PrismRemovePrompt removePrompt_;
    // The source ID of the Interrupted row or of its running retry, or empty for a version 1 record.
    std::string interruptedSource_;
};

} // namespace solstice::app
