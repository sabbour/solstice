#pragma once

#include "components/ActionButton.h"
#include "components/Chip.h"
#include "components/IconButton.h"
#include "components/LinkButton.h"
#include "components/ListRow.h"
#include "components/MessageBanner.h"
#include "components/NumberEditor.h"
#include "components/ProgressBar.h"
#include "components/SearchField.h"
#include "components/ScrollPanel.h"
#include "components/SegmentedSelector.h"
#include "components/TextLine.h"
#include "components/Toggle.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/** The state of the PRISM source import. Any thread can read it. It cannot fail. */
enum class PrismImportState
{
    Idle,
    Importing,
    Failed
};

/** One waveform column: the lowest and highest sample in [-1, 1]. A value type. Any thread can copy it. */
struct PrismWaveformPeak
{
    float minimum { 0.0f };
    float maximum { 0.0f };
};

/** One recent source row. A value type. Any thread can copy it. Copy can throw an allocation exception. */
struct PrismSourceRow
{
    juce::String id;
    juce::String name;
    juce::String detail; // for example "0:48, 44.1 kHz, stereo"
};

/**
 * The state of the YouTube section. Unavailable hides the section. Ready
 * shows the search field at once. Any thread can read it. It cannot fail.
 */
enum class PrismYouTubeState
{
    Unavailable,
    Ready
};

/** One YouTube search result or pasted link row. A value type. Any thread can copy it. Copy can throw an allocation exception. */
struct PrismSearchRow
{
    juce::String id; // the video ID
    juce::String title;
    juce::String detail; // for example "Neon Coast, 3:58"
    juce::String source; // the source badge: "YouTube" or "YouTube Music"
    juce::Image thumbnail; // the decoded still. A null image shows an empty placeholder.
};

/**
 * The saved YouTube sign-in of PRISM. Unknown hides the sign-in line while the
 * app reads the saved state. Any thread can read it. It cannot fail.
 */
enum class PrismYouTubeAccountState
{
    Unknown,
    SignedOut,
    SignedIn
};

/**
 * The YouTube part of the PRISM panel model. toolsReady is true when the
 * verified tools are installed. While it is false, the search caption tells
 * the user that the first search or import downloads them. selectedId
 * marks the highlighted row. Each row has its own Import button. message is a
 * caption, for example "No results." account gives the sign-in line below the
 * section title. signInNeeded is true after YouTube asked for a sign-in, so
 * Sign in to YouTube has the primary style. A value type. Any thread can copy
 * it. Copy can throw an allocation exception.
 */
struct PrismYouTubeModel
{
    PrismYouTubeState state { PrismYouTubeState::Unavailable };
    bool toolsReady { false };
    juce::String query;
    std::vector<PrismSearchRow> results;
    juce::String selectedId;
    juce::String message;
    PrismYouTubeAccountState account { PrismYouTubeAccountState::Unknown };
    bool signInNeeded { false };
};

/**
 * One marked clip of the open source. start and end are a half-open range of
 * source frames. Equal values mean a clip slot that the user has not marked
 * yet. A value type. Any thread can copy it. It cannot fail.
 */
struct PrismClipRow
{
    std::uint64_t start { 0 };
    std::uint64_t end { 0 };
};

/**
 * One stem of the marked clip in the PRISM cache. id is the stem file name
 * without its extension, for example "bass" or "ac_guitar". name is the
 * display name, for example "Acoustic guitar". HTDemucs gives 6 stems and
 * DeFormer gives 12. A value type. Any thread can copy it. Copy can
 * throw an allocation exception.
 */
struct PrismStemRow
{
    juce::String id;
    juce::String name;
};

/**
 * One detected note of the selected stem. midiNote is the MIDI note number,
 * frequencyHz is the detected frequency, and startSeconds and endSeconds are
 * positions in the source. A value type. Any thread can copy it. It cannot
 * fail.
 */
struct PrismNoteRow
{
    int midiNote { 0 };
    double frequencyHz { 0.0 };
    double startSeconds { 0.0 };
    double endSeconds { 0.0 };
};

/**
 * The note result of the selected stem. None shows no NOTES section. Running
 * tells the user that the note model looks for the notes. Ready shows the
 * notes, or a warning if the stem has no notes. Stopped tells the user that
 * the analysis stopped before it finished. Failed tells the user that the
 * analysis failed, and the error banner gives the reason. Any thread can read
 * it. It cannot fail.
 */
enum class PrismNotesState
{
    None,
    Running,
    Ready,
    Stopped,
    Failed
};

/**
 * The match result of the selected stem. None shows no MATCH section.
 * Improved shows the better score and the changed control. NoImprovement
 * shows the score of the preset and the unchanged control. FieldOff tells the
 * user that the preset does not use the control, so no render ran. Stopped
 * tells the user that the match stopped. Stale tells the user that the editor
 * preset changed during or after the match, so the result is old. Opened tells
 * the user that the candidate is open in the editor as an unsaved preset. Any
 * thread can read it. It cannot fail.
 */
enum class PrismMatchState
{
    None,
    Improved,
    NoImprovement,
    FieldOff,
    Stopped,
    Stale,
    Opened
};

/**
 * The audio that MATCH plays. None plays nothing. Note plays one note of the
 * candidate. Any thread can read it. It cannot fail.
 */
enum class PrismAuditionState
{
    None,
    Reference,
    Candidate,
    Note
};

/** The semitones above the root note of Root, +3rd, +5th, and +Oct, in that order. */
inline constexpr std::array<int, 4> prismNoteOffsets { 0, 4, 7, 12 };

/** The highest MIDI note that a note action can play. A note above it is unavailable. */
inline constexpr int prismHighestNote = 127;

/**
 * One line of the Changes list: a control that the candidate changes. fieldId
 * is the schema ID that HighlightControl sends. control is the Equator2
 * control name, and before and after are its display values. reason tells why
 * the new value matches the reference better. clear is true when the clip
 * gives enough evidence, else the line shows "estimate". A value type. Any
 * thread can copy it. Copy can throw an allocation exception.
 */
struct PrismChangeRow
{
    juce::String fieldId;
    juce::String control;
    juce::String before;
    juce::String after;
    juce::String reason;
    bool clear { false };
};

/** A trial on the fixed PCA axes. Y increases upward. Values follow the control order.
 * Generation zero is the starting sound. Draw starts at zero. Render zero has no audio.
 * Any thread can copy the owned values. Allocation can fail.
 */
struct PrismSearchPoint
{
    double x {}, y {};
    double loss {};
    std::size_t generation {}, draw {};
    std::vector<double> values;
    std::size_t render {};
};

/** One completed generation. Explained is the fraction of variance on the two axes.
 * The trail contains the search centers. Each heatmap column holds the normalized
 * controls of one generation's winner. Any thread can copy the data. Allocation can fail.
 */
struct PrismSearchGeneration
{
    std::size_t generation {};
    juce::String xLabel, yLabel;
    std::vector<PrismSearchPoint> samples, previous;
    PrismSearchPoint best, center;
    double majorRadius {}, minorRadius {}, angleRadians {};
    double explained {};
    std::vector<PrismSearchPoint> trail;
    std::vector<juce::String> controls;
    std::vector<std::vector<double>> heatmap;
};

/**
 * The bounded match of the selected stem. beforeScore is the score of the
 * editor preset and afterScore is the score of the candidate, both from 0 to
 * 100. control is the Equator2 control name, and before and after are its
 * display values, for example "1.0 kHz". owner names the part that must be on
 * for the control to change the sound, for example "Filter 1". The candidate
 * is not in the editor. changes lists each control that the candidate
 * changes, in display order. An Improved or Opened result shows it as the
 * Changes list. Without changes, the change line shows control.
 * hasCandidate marks a model-selected preset, including one without edits.
 * canSave shows Save As. canOpen shows Load Candidate.
 * savedName is the name of the last saved copy in My presets, or empty.
 * canPlay shows Play Reference, Play Candidate, Stop, and Loop with an
 * candidate. loop is true when playback repeats the clip. rootNote is
 * the MIDI note of the first detected note of the clip, or -1. With canPlay
 * and a root note, Root, +3rd, +5th, and +Oct show, and a note above
 * prismHighestNote is unavailable. playing tells which audio plays.
 * playingOffset gives the semitones of the note while playing is Note.
 * playError has the reason that the last play failed, or is empty. pair is true when the result comes from Match both
 * clips. Then clipBefore and clipAfter give the score of each clip, worseClip gives the index of the clip that the best
 * candidate makes worse, or -1, and A/B plays the selected clip. scratch is true when the From scratch mode made the
 * result. A value type. Any thread can copy it. Copy can throw an allocation exception.
 */
struct PrismMatchModel
{
    struct ScorePoint
    {
        std::size_t renders;
        double seconds;
        int current;
        int best;
    };
    PrismMatchState state { PrismMatchState::None };
    int beforeScore { 0 };
    int afterScore { 0 };
    juce::String control;
    juce::String before;
    juce::String after;
    juce::String owner;
    std::vector<PrismChangeRow> changes;
    bool canSave { false };
    bool canOpen { false };
    juce::String savedName;
    bool canPlay { false };
    PrismAuditionState playing { PrismAuditionState::None };
    bool loop { false };
    int rootNote { -1 };
    int playingOffset { 0 };
    juce::String playError;
    bool pair { false };
    std::array<int, 2> clipBefore { 0, 0 };
    std::array<int, 2> clipAfter { 0, 0 };
    int worseClip { -1 };
    bool hasCandidate { false };
    bool scratch { false };
    juce::String timeLimitNotice;
    std::vector<ScorePoint> scores;
    PrismSearchGeneration search;
    juce::String factoryPreset;
};

/**
 * The audio that the source transport plays. None plays nothing. Source plays
 * the whole source from the playhead. Clip plays the source frames of one
 * clip once. Stem plays the selected stem of the selected clip once. Any
 * thread can read it. It cannot fail.
 */
enum class PrismListenState { None, Source, Clip, Stem };

/**
 * The state of the source transport. canPlay is true when the source audio
 * is ready to play. playing tells which audio plays, and paused is true while
 * Source keeps its place without sound. playhead is the source frame that
 * plays now or plays next. While marking is true, markIn is the source frame
 * of the clip start that Space set, and the next Space sets the clip end.
 * clip is the index of the clip that Clip or Stem plays, or -1. canPlayStem
 * shows Play stem. error has the reason that the last play failed, or is
 * empty. A value type. Any thread can copy it. Copy can throw an allocation
 * exception.
 */
struct PrismListenModel
{
    bool canPlay { false };
    PrismListenState playing { PrismListenState::None };
    bool paused { false };
    std::uint64_t playhead { 0 };
    bool marking { false };
    std::uint64_t markIn { 0 };
    int clip { -1 };
    bool canPlayStem { false };
    juce::String error;
};

/**
 * The view model of the PRISM panel. activity names the job while state is
 * Importing. activityDetail replaces the default detail of the job row.
 * error has the reason while state is Failed. An empty sourceId shows no
 * waveform. sampleRate and frameCount describe the open source. clips lists
 * the clip slots of the source in the order that the user added them, at most
 * PrismPanel::maximumClips. selectedClip is the index of the selected slot in
 * clips, and it is 0 without clips. clipStart and clipEnd are the half-open
 * range of source frames of the selected clip. Equal values mean no marked
 * clip. stems lists the cached stems of the selected clip, at most
 * PrismPanel::maximumStems, and selectedStem
 * has the ID of the selected stem. The user selects it. notesState and notes give the note result
 * of the selected stem, and noteModel names the note model, for example "MuScriptor Large". noteModelSize is the
 * MuScriptor size of the next note analysis: "small", "medium" or "large". With a source, the NOTE MODEL row shows
 * Small, Medium and Large, and it is enabled with canChooseNoteModel. match gives the bounded match of those notes. The
 * stems and notes always belong to the selected clip. match belongs to the selected clip, or to both clips when
 * match.pair is true. canMatchBoth shows Match both clips. canSelectStem keeps
 * the stem chips on while a job runs that a stem chip can replace. With
 * canChooseSeparator, the SEPARATOR row shows HTDemucs and DeFormer, and
 * separator has the ID of the model of the selected clip: "htdemucs" or
 * "deformer". With canChooseMatchMode, the MATCH MODE row shows Factory and
 * From scratch, or Compare both. matchMode is "factory", "scratch" or "both". listen gives the
 * source transport. pendingClips is the number of
 * marked clips without stems for their current range and model. With
 * pendingClips above 0, Separate stems shows. A value type.
 * Any thread can make and copy it. Copy can throw an allocation exception.
 */
struct PrismPanelModel
{
    PrismImportState state { PrismImportState::Idle };
    juce::String activity;
    juce::String activityDetail;
    // The completed fraction of the job from 0 to 1. A negative value means that the job gives no progress.
    double activityProgress { -1.0 };
    juce::String activityElapsed;
    juce::String error;
    juce::String sourceId;
    juce::String sourceName;
    juce::String sourceDetail;
    double durationSeconds { 0.0 };
    double sampleRate { 0.0 };
    std::uint64_t frameCount { 0 };
    std::vector<PrismWaveformPeak> waveform;
    std::vector<PrismClipRow> clips;
    std::size_t selectedClip { 0 };
    std::uint64_t clipStart { 0 };
    std::uint64_t clipEnd { 0 };
    std::vector<PrismStemRow> stems;
    juce::String selectedStem;
    PrismNotesState notesState { PrismNotesState::None };
    juce::String noteModel;
    bool canChooseNoteModel { false };
    juce::String noteModelSize { "large" };
    std::vector<PrismNoteRow> notes;
    PrismMatchModel match;
    bool canMatchBoth { false };
    bool canSelectStem { false };
    bool canChooseSeparator { false };
    juce::String separator { "htdemucs" };
    bool canChooseMatchMode { false };
    juce::String matchMode { "factory" };
    static constexpr int defaultMatchSeconds = 300;
    static constexpr int maximumMatchSeconds = 86400;
    int matchSeconds { defaultMatchSeconds };
    int activeMatchSeconds { 0 };
    std::uint64_t activeMatchRun { 0 };
    static constexpr std::size_t maximumPreviews = 3;
    std::vector<PrismMatchModel::ScorePoint> previews;
    std::size_t playingRender { 0 };
    PrismListenModel listen;
    int pendingClips { 0 };
    std::vector<PrismSourceRow> recent;
    PrismYouTubeModel youtube;
    bool canStartMatch { false };
    bool matchPaused { false };
    bool canPlayReference { false };
    // The result selector changes the displayed match and its ranked previews, not the next match mode.
    bool canSwitchResult { false };
    juce::String resultMode { "factory" };
    // The controller clears this when Small is cached or the user has a token.
    bool needsHuggingFaceToken { false };
};

/** One user action of the PRISM panel. Any thread can read it. It cannot fail. */
enum class PrismActionKind
{
    OpenFile,         // Open file
    OpenHuggingFaceSettings, // Open the PRISM section of Settings.
    DropFile,         // a file drop. value has the full path.
    Cancel,           // Cancel of the running job. An empty value cancels it. The job tray sends the job ID, and another ID does nothing.
    SelectSource,     // a recent source row. value has the source ID.
    Search,           // Search or Return in the search field. value has the text: search words or a YouTube link.
    SelectResult,     // a search result row. value has the video ID.
    ImportResult,     // Import on a result row. value has the video ID of that row.
    MarkClip,         // a clip commit on the waveform for the selected clip. value is "start-end" in source frames.
    SelectClip,       // a clip chip. value has the clip index, for example "1".
    AddClip,          // Add clip. It adds a second clip slot and selects it.
    MatchBothClips,   // Match both clips. It matches one candidate to both clips.
    SelectStem,       // a stem chip. value has the stem ID.
    SelectSeparator,  // a SEPARATOR choice. value is "htdemucs" or "deformer".
    SelectMatchMode,  // a MATCH MODE choice. value is "factory", "scratch" or "both".
    SelectNoteModel,  // a NOTE MODEL choice. value is "small", "medium" or "large".
    SelectResultMode, // View "factory" or "scratch" without changing the search.
    StartMatch,       // Match the notes of the selected stem.
    ContinueMatch,    // Continue the paused run for another minute.
    SetMatchSeconds,  // seconds sets the time limit of the next match.
    ExtendMatch,      // Add one minute to run without restarting it.
    StopAndKeep,      // Finish run with the best completed candidate.
    PreviewImprovement, // Play the accepted render of run, or stop playback when render is zero.
    SaveCandidate,    // Save As in MATCH
    OpenCandidate,    // Load Candidate in MATCH
    DiscardCandidate, // Discard in MATCH while the candidate is open in the editor
    PlayReference,    // Play Reference in MATCH
    PlayCandidate,    // Play Candidate in MATCH
    StopPlayback,     // Stop in MATCH
    SetLoop,          // the Loop switch in MATCH. value is "1" or "0".
    PlayNote,         // Root, +3rd, +5th, or +Oct in MATCH. value has the semitones, for example "7".
    CloseJobs,        // the close button of the job tray
    CloseInterrupted, // the close button of the interrupted row in the job tray. value has the row ID.
    RetryInterrupted, // Retry on the interrupted row in the job tray. value has the row ID.
    SignIn,           // Sign in to YouTube on the sign-in line
    SignOut,          // Sign out on the sign-in line
    PlaySource,       // Play or Pause of the source transport, or P. It plays the source from the playhead or pauses it.
    Seek,             // a click or drag on the time strip, or a click on the waveform. value is the source frame.
    MarkPoint,        // Space. The first press sets the clip start at the playhead, and the second press sets the end.
    CancelMark,       // Escape while a clip start waits for its end
    PlayClip,         // Play clip. value has the clip index. It plays the source frames of that clip once.
    PlayStem,         // Play stem. It plays the selected stem of the selected clip once.
    SeparateClips,    // Separate stems for each marked clip without stems for its range and model.
    HighlightControl, // a line of the Changes list. value has the schema ID of its control.
    RemoveSource      // Remove on a recent source row. value has the source ID. The owner asks before it removes the source.
};

/** One action and its value. A value type. Copy can throw an allocation exception. */
struct PrismAction
{
    PrismActionKind kind { PrismActionKind::OpenFile };
    juce::String value;
    int seconds { 0 };
    std::uint64_t run { 0 };
    std::size_t render { 0 };
};

/**
 * The PRISM page. AppShell shows it as the full page of EditorTab::Prism. It
 * has the title, a drop target with Open file, the job activity with Cancel,
 * an error banner, the YouTube section, the waveform of the open source, the
 * stems of the marked clip, the notes of the selected stem, the match, and
 * the recent sources. Change source expands the import controls. The full
 * waveform sits above setup and notes on the left and results on the right.
 * A narrower page shows one
 * column in the order of the work. Each note line shows the
 * pitch, the frequency in Hz, and the start and end in the source, for
 * example "A4, 440.0 Hz, 0:12.10 to 0:12.90". The lines are static text, so
 * a screen reader reads them. The MATCH section shows the score of the
 * editor preset and of the best candidate, and the control that the
 * candidate changes. The CHANGES list below the score has one row for each
 * changed control: the control and its values, for example "Filter 1 Cutoff
 * 1.0 kHz → 3.2 kHz", the reason, and a clear or estimate badge. A row sends
 * HighlightControl with the schema ID of its control. The
 * candidate stays out of the editor until the user selects Load Candidate,
 * which sends OpenCandidate. Save As beside the score sends SaveCandidate.
 * Both are disabled while a job runs. While the candidate is open in the
 * editor, Discard beside the score sends DiscardCandidate. With a result that can
 * play, Play Reference, Play Candidate, and Stop show below the change line.
 * The audio that plays has the primary style, and Stop is enabled only while
 * audio plays. The panel never starts audio itself. The YouTube section shows the search field at once. Each
 * result row shows the thumbnail, the title, the channel and duration, a source badge, and Import. A row without a
 * thumbnail shows an empty well in its place. Below the YOUTUBE title, the sign-in line shows the saved sign-in with
 * Sign in to YouTube or Sign out. Recent rows that do not fit in their column stay hidden. Each recent row has a
 * Remove button at its right end. It stays enabled during a job and sends RemoveSource with the source ID.
 *
 * A drag across the waveform marks one clip of at most maximumClipSeconds.
 * The waveform shows the clip during the drag and sends MarkClip on release.
 * A click on the waveform without a drag sends Seek with its frame. The time
 * strip at the top of the waveform sends Seek for a click and for each step of
 * a drag, so the playhead follows the pointer. The waveform shows the
 * playhead of listen as a line over its full height, and a clip start that
 * Space set as a second line. With keyboard focus, Left and Right move the
 * clip, Shift with Left and Right changes its end, and Return sends MarkClip.
 * Seek and the playhead work while a job runs, and the clip edits send no
 * action then.
 *
 * Below the waveform, the transport row shows Play or Pause, the playhead
 * time and the duration, Play clip, and Play stem. Play sends PlaySource, and
 * Pause shows while Source plays and is not paused. Play clip sends PlayClip
 * for the selected clip, and it shows with a marked clip. Play stem sends
 * PlayStem, and it shows with canPlayStem. The audio that plays shows Stop in
 * place of its Play text. The transport buttons give the keyboard focus to the
 * waveform after a click, so Space and P keep working. With a source and the
 * keyboard focus on the waveform or on the page, Space sends MarkPoint and P
 * sends PlaySource. Escape sends CancelMark while marking is true. A text field
 * keeps its keys. With pendingClips above 0, Separate stems shows below the settings and
 * sends SeparateClips. The panel never starts audio itself.
 *
 * With clip slots in the model, a row below the clip caption shows one chip
 * for each slot, for example "Clip 1", and the selected chip has the selected
 * style. A chip click sends SelectClip with its index. Add clip shows beside
 * the chip when the model has one marked slot, and it sends AddClip. The
 * waveform shows the other marked clips with an outline and no edge
 * indicators. Drags and keys change only the selected clip. With more than
 * one slot, the clip caption starts with the number of the selected clip.
 * With canMatchBoth, Match both clips shows beside the chips and sends MatchBothClips. With match.pair, MATCH shows
 * the score of each clip below the score line. The chips, Add clip, and Match both clips send no action while a job
 * runs. With canSelectStem, the stem chips stay on during the job.
 *
 * With canChooseSeparator and a source, the SEPARATOR row below the clip
 * chips shows HTDemucs and DeFormer, and the model in separator is selected.
 * A caption below the row gives the download size of DeFormer. A
 * change sends SelectSeparator with "htdemucs" or "deformer". The row sends
 * no action while a job runs.
 *
 * With canChooseMatchMode and a source, the MATCH MODE row below the
 * SEPARATOR row shows Factory, From scratch and Compare both. The mode in matchMode is
 * selected. A caption below the row tells what each mode does. A change sends
 * SelectMatchMode. Start matching sends StartMatch when canStartMatch is true.
 *
 * The STEMS section shows one chip for each stem, at most maximumStems. The
 * chips wrap into more rows when a row is full. A chip click sends SelectStem
 * with the stem ID. The chips send no action while a job runs.
 *
 * While a job runs, a progress bar below the activity row shows
 * activityProgress when it is 0 or more. With elapsed time and no
 * fraction, the bar shows a moving segment.
 *
 * The panel shows the model that the app sends and does not change it. It
 * does no file work and calls no service. A file drop over the panel sends
 * DropFile with the first file. The owner checks the file type.
 *
 * The app owns the panel. Construct and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class PrismPanel final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    static constexpr const char* titleText { "PRISM" };
    static constexpr const char* dropText { "Drop a WAV file here" };
    static constexpr const char* separatorText {
        "The first DeFormer use downloads about 330 MB."
    };
    static constexpr const char* matchModeText {
        "Factory edits a preset copy. From scratch makes a new patch. Compare both runs each mode."
    };
    static constexpr int maximumRecentRows { 5 };
    static constexpr int maximumSearchRows { 6 };
    static constexpr int maximumStems { 12 };
    static constexpr int maximumNoteRows { 6 };
    static constexpr int maximumClips { 2 };
    static constexpr int maximumChangeRows { 4 };
    static constexpr double maximumClipSeconds { 4.0 };

    /** Makes the panel with an empty model. */
    PrismPanel();
    /** Destruction cannot fail. */
    ~PrismPanel() override;

    /** Shows a model. */
    void setModel(PrismPanelModel model);
    /** The message thread copies completed scores into the current graph. Allocation can fail. */
    void setScores(const std::vector<PrismMatchModel::ScorePoint>& scores);
    /**
     * Moves the playhead of the shown model to a source frame and repaints the
     * waveform and the time. It does no layout, so the owner can call it for
     * each step of playback.
     */
    void setPlayhead(std::uint64_t frame);
    /** Returns the last model. */
    const PrismPanelModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(std::function<void(const PrismAction&)> callback);

    /** Returns the Open file button. The panel owns it. */
    ActionButton& openButton() noexcept { return open_; }
    /** The panel owns the shortcut to the PRISM section of Settings. */
    ActionButton& tokenSettingsButton() noexcept { return tokenSettings_; }
    /** Returns the Cancel button. It shows only while state is Importing. The panel owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns the error banner. It shows only while state is Failed. The panel owns it. */
    MessageBanner& errorBanner() noexcept { return error_; }
    /** Returns the recent source row at an index below maximumRecentRows. The panel owns it. */
    ListRow& recentRow(std::size_t index) noexcept { return *recent_[index]; }
    /** Returns the Remove button of the recent source row at an index below maximumRecentRows. The panel owns it. */
    IconButton& recentRemoveButton(std::size_t index) noexcept { return *recentRemove_[index]; }
    /** Returns the waveform view. It shows only with a source. The panel owns it. */
    juce::Component& waveformView() noexcept;
    /** Returns the YouTube search field. It shows only while YouTube is ready. The panel owns it. */
    SearchField& searchField() noexcept { return search_; }
    /** Returns the Search button. The panel owns it. */
    ActionButton& searchButton() noexcept { return searchButton_; }
    /** Returns the search result row at an index below maximumSearchRows. The panel owns it. */
    ListRow& resultRow(std::size_t index) noexcept { return *results_[index]; }
    /** Returns Import of the result row at an index below maximumSearchRows. It shows with its row. The panel owns it. */
    ActionButton& importButton(std::size_t index) noexcept { return *imports_[index]; }
    /** Returns the thumbnail view of the result row at an index below maximumSearchRows. It shows with its row. The panel owns it. */
    juce::Component& thumbnailView(std::size_t index) noexcept;
    /** Returns the image that the thumbnail view at an index below maximumSearchRows shows. A null image shows the empty well. */
    const juce::Image& thumbnailImage(std::size_t index) const noexcept;
    /** Returns the text of the sign-in line. It shows when the account state is known. The panel owns it. */
    TextLine& accountLine() noexcept { return accountLine_; }
    /**
     * Returns Sign in to YouTube or Sign out on the sign-in line. It shows with
     * the line and sends SignIn or SignOut. The panel owns it.
     */
    ActionButton& accountButton() noexcept { return accountButton_; }
    /** Returns the stem chip at an index below maximumStems. It shows only for a stem in the model. The panel owns it. */
    Chip& stemChip(std::size_t index) noexcept { return *stems_[index]; }
    /** Returns the clip chip at an index below maximumClips. It shows only for a clip slot in the model. The panel owns it. */
    Chip& clipChip(std::size_t index) noexcept { return *clipChips_[index]; }
    /** Returns the SEPARATOR selector. It shows with canChooseSeparator and a source. The panel owns it. */
    SegmentedSelector& separatorSelector() noexcept { return separator_; }
    /** Returns the caption below the SEPARATOR selector. It shows with the selector. The panel owns it. */
    TextLine& separatorCaption() noexcept { return separatorCaption_; }
    /** Returns the MATCH MODE selector. It shows with canChooseMatchMode and a source. The panel owns it. */
    SegmentedSelector& matchModeSelector() noexcept { return matchMode_; }
    /** Returns the NOTE MODEL selector. It shows with a source and is enabled with canChooseNoteModel. The panel
     * owns it. */
    SegmentedSelector& noteModelSelector() noexcept { return noteModel_; }
    /** The panel owns the time limit editor. Call on the message thread. It cannot fail. */
    NumberEditor& matchTimeLimit() noexcept { return matchTimeLimit_; }
    /** Returns the caption below the MATCH MODE selector. It shows with the selector. The panel owns it. */
    TextLine& matchModeCaption() noexcept { return matchModeCaption_; }
    /** Updates the elapsed time on the active row without rebuilding the page. Cannot fail. */
    void setActivityElapsed(const juce::String& elapsed);
    /** Returns the progress bar of the activity row. The panel owns it. */
    ProgressBar& activityProgressBar() noexcept { return activityProgress_; }
    /** Returns Add clip. It shows with one marked clip and no second slot. The panel owns it. */
    ActionButton& addClipButton() noexcept { return addClip_; }
    /** Returns Match both clips. It shows with canMatchBoth. The panel owns it. */
    ActionButton& matchBothButton() noexcept { return matchBoth_; }
    /** The panel owns these workflow controls. The message thread can access them without failure. */
    ActionButton& changeSourceButton() noexcept { return changeSource_; }
    ActionButton& startMatchButton() noexcept { return startMatch_; }
    SegmentedSelector& resultModeSelector() noexcept { return resultMode_; }
    /** Returns Separate stems. It shows with pendingClips above 0 and sends SeparateClips. The panel owns it. */
    ActionButton& separateButton() noexcept { return separate_; }
    /** Returns Play or Pause of the transport row. It shows with a source and is enabled with listen.canPlay. The panel owns it. */
    ActionButton& playSourceButton() noexcept { return playSource_; }
    /** Returns Play clip of the transport row. It shows with a marked clip. The panel owns it. */
    ActionButton& playClipButton() noexcept { return playClip_; }
    /** Returns Play stem of the transport row. It shows with listen.canPlayStem. The panel owns it. */
    ActionButton& playStemButton() noexcept { return playStem_; }
    /** Returns the text of the playhead time and the duration, for example "0:12.4 / 3:05.0". */
    juce::String timeText() const;
    /** Handles Space, P, and Escape that come from the waveform or the page. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /**
     * Returns the stage line of the header, for example "STEP 2 OF 4: MARK A CLIP". It always shows. The
     * panel owns it.
     */
    TextLine& stageLine() noexcept { return stageLine_; }
    /** Returns the line of the header with the selected source, clip, and stem. It always shows. The panel owns it. */
    TextLine& selectionLine() noexcept { return selectionLine_; }
    /** Returns the line of the header that tells the next action. It always shows. The panel owns it. */
    TextLine& nextStepLine() noexcept { return nextStep_; }
    /**
     * Returns the line below the match score that tells what the reference, the candidate, and the score are.
     * It shows with the score. The panel owns it.
     */
    TextLine& matchHelpLine() noexcept { return matchHelp_; }
    /** Returns the note line at an index below maximumNoteRows. It shows only with notes. The panel owns it. */
    TextLine& noteLine(std::size_t index) noexcept { return *notes_[index]; }
    /** Returns the caption of the notes. It shows with notes and after a stopped analysis. The panel owns it. */
    TextLine& notesCaption() noexcept { return notesCaption_; }
    /** Returns the warning that the selected stem has no notes. The panel owns it. */
    MessageBanner& noNotesBanner() noexcept { return noNotes_; }
    /** Returns the score line of the match. It shows with a match result. The panel owns it. */
    TextLine& matchScoreLine() noexcept { return matchScore_; }
    /** Returns the change line of the match. It shows a result without a Changes list. The panel owns it. */
    TextLine& matchChangeLine() noexcept { return matchChange_; }
    /**
     * Returns the Changes line at an index below maximumChangeRows. It shows for each change of an Improved or
     * Opened result. A click or Return sends HighlightControl with the schema ID. The panel owns it.
     */
    ListRow& changeRow(std::size_t index) noexcept { return *changes_[index]; }
    /** Returns the line with the score of each clip. It shows with a pair result. The panel owns it. */
    TextLine& matchClipScoresLine() noexcept { return matchClipScores_; }
    /** Returns the caption of the match. It shows with each match state except None. The panel owns it. */
    TextLine& matchCaption() noexcept { return matchCaption_; }
    /** Returns Save As of the match. It shows with an Improved result that can be saved. The panel owns it. */
    ActionButton& saveCandidateButton() noexcept { return saveCandidate_; }
    /** Returns Load Candidate of the match. It shows with an Improved result that can open. The panel owns it. */
    ActionButton& openCandidateButton() noexcept { return openCandidate_; }
    /** Returns Discard of the match. It shows while the candidate is open in the editor. The panel owns it. */
    ActionButton& discardCandidateButton() noexcept { return discardCandidate_; }
    /** Returns Play Reference of the match. It shows with an Improved result that can play. The panel owns it. */
    ActionButton& playReferenceButton() noexcept { return playReference_; }
    /** Returns Play Candidate of the match. It shows with an Improved result that can play. The panel owns it. */
    ActionButton& playCandidateButton() noexcept { return playCandidate_; }
    /** Returns Stop of the match. It shows with Play Reference and is enabled while audio plays. The panel owns it. */
    ActionButton& stopPlaybackButton() noexcept { return stopPlayback_; }
    /** Returns the Loop switch of the match. It shows with Play Reference. The panel owns it. */
    Toggle& loopSwitch() noexcept { return loop_; }
    /**
     * Returns Root, +3rd, +5th, or +Oct of the match, in prismNoteOffsets
     * order. index must be less than 4. They show with Play Reference when the
     * match has a root note. The panel owns them.
     */
    ActionButton& noteButton(std::size_t index) noexcept { return noteButtons_.at(index); }

    /** JUCE calls these methods on the message thread. */
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    class Waveform;
    class SearchMap;
    class Thumbnail;
    struct Content final : juce::Component
    {
        explicit Content(PrismPanel& panel) : owner(panel) { setTitle(titleText); }
        void paint(juce::Graphics& g) override { owner.paintPage(g); }
        void mouseDown(const juce::MouseEvent& event) override { owner.playClosest(event); }
        PrismPanel& owner;
    };

    void send(PrismAction action);
    int layoutPage(int width);
    void paintPage(juce::Graphics&);
    void playClosest(const juce::MouseEvent&);
    juce::Point<float> scorePosition(const PrismMatchModel::ScorePoint& point) const;
    void update();
    void updateYouTube(bool busy);
    void updateNotes(bool shown);
    void updateMatch(bool shown, bool busy);
    void updateStatus(bool busy);
    void layoutStatus(juce::Rectangle<int>& area);
    void layoutSource(juce::Rectangle<int>& area);
    void layoutYouTube(juce::Rectangle<int>& area);
    void layoutWaveform(juce::Rectangle<int>& area);
    void layoutSettings(juce::Rectangle<int>& area);
    void layoutScores(juce::Rectangle<int>& area);
    void layoutStems(juce::Rectangle<int>& area);
    void layoutMatch(juce::Rectangle<int>& area);
    void layoutRecent(juce::Rectangle<int>& area);

    PrismPanelModel model_;
    Content content_ { *this };
    bool choosingSource_ { false };
    ActionButton changeSource_ { "Change source", ActionButton::Variant::Secondary };
    std::function<void(const PrismAction&)> callback_;
    ActionButton open_ { "Open file", ActionButton::Variant::Primary };
    ActionButton tokenSettings_ { "Open Settings", ActionButton::Variant::Secondary };
    MessageBanner tokenNotice_;
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ListRow activity_;
    ProgressBar activityProgress_;
    MessageBanner error_;
    std::unique_ptr<Waveform> waveform_;
    TextLine factoryPreset_ { tokens::type::controlLabel };
    TextLine trial_ { tokens::type::detail };
    ActionButton heatmap_ { "Show heatmap", ActionButton::Variant::Secondary };
    std::unique_ptr<SearchMap> searchMap_;
    std::vector<std::unique_ptr<ListRow>> recent_;
    std::vector<std::unique_ptr<IconButton>> recentRemove_;
    SearchField search_;
    ActionButton searchButton_ { "Search", ActionButton::Variant::Secondary };
    std::vector<std::unique_ptr<ListRow>> results_;
    std::vector<std::unique_ptr<ActionButton>> imports_;
    std::vector<std::unique_ptr<Thumbnail>> thumbnails_;
    TextLine accountLine_ { tokens::type::caption };
    ActionButton accountButton_ { "Sign in to YouTube", ActionButton::Variant::Secondary };
    std::vector<std::unique_ptr<Chip>> stems_;
    std::vector<std::unique_ptr<Chip>> clipChips_;
    ActionButton addClip_ { "Add clip", ActionButton::Variant::Secondary };
    ActionButton matchBoth_ { "Match both clips", ActionButton::Variant::Secondary };
    ActionButton separate_ { "Separate stems", ActionButton::Variant::Primary };
    ActionButton startMatch_ { "Start matching", ActionButton::Variant::Primary };
    ActionButton playSource_ { "Play", ActionButton::Variant::Secondary };
    ActionButton playClip_ { "Play clip", ActionButton::Variant::Secondary };
    ActionButton playStem_ { "Play stem", ActionButton::Variant::Secondary };
    SegmentedSelector separator_;
    TextLine separatorCaption_ { tokens::type::caption };
    SegmentedSelector noteModel_;
    SegmentedSelector matchMode_;
    SegmentedSelector resultMode_;
    NumberEditor matchTimeLimit_;
    ActionButton extendMatch_ { "+60 s", ActionButton::Variant::Secondary };
    ActionButton stopAndKeep_ { "Stop and keep", ActionButton::Variant::Secondary };
    std::array<ActionButton, PrismPanelModel::maximumPreviews> previews_ {
        ActionButton { "Play 1" }, ActionButton { "Play 2" }, ActionButton { "Play 3" }
    };
    ActionButton stopPreview_ { "Stop audio", ActionButton::Variant::Secondary };
    TextLine matchModeCaption_ { tokens::type::caption };
    std::vector<std::unique_ptr<TextLine>> notes_;
    TextLine notesCaption_ { tokens::type::caption };
    MessageBanner noNotes_;
    TextLine stageLine_ { tokens::type::sectionTitle };
    TextLine selectionLine_ { tokens::type::itemTitle };
    TextLine nextStep_ { tokens::type::detail };
    TextLine matchHelp_ { tokens::type::caption };
    TextLine matchScore_ { tokens::type::itemTitle };
    TextLine matchChange_ { tokens::type::detail };
    std::vector<std::unique_ptr<ListRow>> changes_;
    TextLine matchClipScores_ { tokens::type::detail };
    TextLine matchCaption_ { tokens::type::caption };
    ActionButton saveCandidate_ { "Save As", ActionButton::Variant::Secondary };
    ActionButton openCandidate_ { "Load Candidate", ActionButton::Variant::Primary };
    ActionButton discardCandidate_ { "Discard", ActionButton::Variant::Secondary };
    ActionButton playReference_ { "Play Reference", ActionButton::Variant::Secondary };
    ActionButton playCandidate_ { "Play Candidate", ActionButton::Variant::Secondary };
    ActionButton stopPlayback_ { "Stop", ActionButton::Variant::Secondary };
    Toggle loop_;
    std::array<ActionButton, 4> noteButtons_ { ActionButton { "Root", ActionButton::Variant::Secondary },
                                               ActionButton { "+3rd", ActionButton::Variant::Secondary },
                                               ActionButton { "+5th", ActionButton::Variant::Secondary },
                                               ActionButton { "+Oct", ActionButton::Variant::Secondary } };
    // Positions of the painted text, the drop target, and the column divider. resized() sets them for paint().
    juce::Rectangle<int> title_;
    juce::Rectangle<int> subtitle_;
    juce::Rectangle<int> divider_;
    juce::Rectangle<int> drop_;
    juce::Rectangle<int> footer_;
    juce::Rectangle<int> youtubeTitle_;
    juce::Rectangle<int> youtubeMessage_;
    juce::Rectangle<int> waveformTitle_;
    juce::Rectangle<int> scoreGraph_;
    juce::Rectangle<int> emptyWaveform_;
    juce::Rectangle<int> sourceLines_;
    juce::Rectangle<int> axis_;
    juce::Rectangle<int> clipCaption_;
    juce::Rectangle<int> transportTime_;
    juce::Rectangle<int> transportHint_;
    juce::Rectangle<int> stemTitle_;
    juce::Rectangle<int> stemCaption_;
    juce::Rectangle<int> notesTitle_;
    juce::Rectangle<int> matchTitle_;
    juce::Rectangle<int> changesTitle_;
    juce::Rectangle<int> recentTitle_;
    juce::Rectangle<int> emptyRecent_;
    bool dragging_ { false };
    ScrollPanel scroll_ { content_, [this](int width) { return layoutPage(width); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrismPanel)
};
} // namespace solstice::ui
