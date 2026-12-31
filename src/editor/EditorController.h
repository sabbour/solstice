#pragma once

#include "EditorEngine.h"
#include "EditorPlatform.h"
#include "LiveCurveMarkers.h"
#include "LiveOutputView.h"
#include "PresetCollections.h"
#include "PresetHistory.h"
#include "PresetLibrary.h"
#include "PresetSave.h"
#include "PresetSession.h"
#include "PresetWiring.h"
#include "SourcePreviews.h"
#include "StandaloneClock.h"

#include "panels/AudioMidiSettings.h"
#include "panels/ContentBrowserModel.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "shell/AppShell.h"

#include <juce_events/juce_events.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace solstice::editor
{
class EditorView;
struct EditorParts;

/**
 * Owns the production session and edit wiring for one editor instance.
 *
 * The product keeps the engine and controller alive in message-thread storage.
 * The controller borrows the engine. It owns the platform value, session,
 * state, history, wiring, preset library, and collections, so they stay when
 * the window closes. attach connects one EditorView. detach disconnects it.
 * Constructor allocation can throw. Each method runs on the JUCE message
 * thread.
 */
class EditorController final : private juce::Timer
{
public:
    EditorController(
        EditorEngine& engine,
        EditorPlatform platform,
        solstice::win::RuntimeLog* log = nullptr);
    ~EditorController() override;

    EditorController(const EditorController&) = delete;
    EditorController& operator=(const EditorController&) = delete;

    [[nodiscard]] PresetSession& session() noexcept { return session_; }
    [[nodiscard]] const PresetSession& session() const noexcept { return session_; }
    [[nodiscard]] PresetHistory& history() noexcept { return history_; }
    [[nodiscard]] EditorViewState& state() noexcept { return state_; }
    [[nodiscard]] const EditorViewState& state() const noexcept { return state_; }
    [[nodiscard]] PresetWiring& wiring() noexcept { return wiring_; }
    [[nodiscard]] const EditorPlatform& platform() const noexcept { return platform_; }
    [[nodiscard]] PresetLibrary& library() noexcept { return library_; }

    /**
     * Connects one view: it runs every editor registration, sets the shell
     * callbacks, and sends the first models. A second attach detaches the
     * first view. The view must stay alive until detach. The view does not
     * show a page; the product calls showPage. Allocation can throw.
     */
    void attach(EditorView& view);
    /**
     * Disconnects the view. It stops the feedback timer and clears the engine
     * status callback. The session, the history, and the library stay. An
     * open file chooser stays open, and its result still applies to the
     * session. Call it before the view is destroyed. It cannot fail.
     */
    void detach() noexcept;
    /**
     * Ends the open performance gestures and releases the editor piano notes
     * through the engine. A product window calls it before detach, because a
     * drag or a held key cannot end after its view is gone. The document and
     * the history stay. It cannot fail.
     */
    void releaseInput() noexcept { engine_.releaseInput(); }
    /** Sends native performance settings without editing the preset. Invalid input leaves the engine unchanged. */
    CommitResult setPerformanceConfig(const synth::PerformanceConfig& config);
    /** Copies the current native performance settings from the engine. */
    [[nodiscard]] synth::PerformanceConfig performanceConfig() const;
    /** Returns true while a view is attached. It cannot fail. */
    [[nodiscard]] bool attached() const noexcept { return attachment_ != nullptr; }
    /** Returns the registration parts of the attached view, or null. */
    [[nodiscard]] EditorParts* parts() noexcept;

    /**
     * Shows SYNTH, ROUTING, or EFFECTS with the lower workspace and starts the
     * feedback timer. INSTALL calls platform.openInstall. The first call scans
     * the preset library. Without an attached view, it does nothing.
     */
    void showPage(ui::EditorTab tab);
    /**
     * Shows the PERFORM view in place of the SEABOARD instrument. The SEABOARD tab stays selected, and the switch on
     * each view returns to the other. Without an attached view, it does nothing.
     */
    void showPerform();
    /** Returns true while the PERFORM view shows. It cannot fail. */
    [[nodiscard]] bool performShown() const noexcept { return performShown_; }
    /** Returns the last page that showPage showed, or SYNTH. It cannot fail. */
    [[nodiscard]] ui::EditorTab page() const noexcept { return page_; }
    /** Sends new models to every view of the attached view. Without a view, it does nothing. */
    void refresh();
    /** Runs the action now, or after the unsaved dialog when the preset has edits. */
    void continueAfterUnsaved(std::function<void()> action);
    /**
     * Stores new file locations. A non-empty favorites path makes the
     * collections. A new My presets folder starts a new library scan after the
     * first editor page showed.
     */
    void setPaths(EditorPaths paths);
    /** Starts a background library scan of the factory presets and My presets. */
    void scanLibrary();
    /**
     * Tells the editor that the product replaced the session document, for
     * example after a host state restore. The views get the new document and
     * the history starts again.
     */
    void documentReplaced();
    /**
     * Opens a preset file that came from outside the editor, for example from
     * Explorer. It uses the same unsaved check and the same load as Open. A
     * file that cannot open shows its reason and keeps the open preset. The
     * file is only read.
     */
    void openPresetFile(std::filesystem::path path);
    /** Shows one error to the user. Empty text shows nothing. */
    void showMessage(const std::string& message);
    /**
     * Opens a candidate document, for example from PRISM, as an unsaved pathless draft through PresetCandidate. The
     * earlier document and its file state stay in memory. Returns the attachment number, or zero after a failure,
     * which shows its reason and keeps the open preset.
     */
    std::uint64_t openCandidate(std::shared_ptr<const preset::PresetDocument> document);
    /** Returns true while the candidate of this attachment owns the editor. It cannot fail. */
    [[nodiscard]] bool candidateOpen(std::uint64_t attachment) const noexcept;
    /**
     * Restores the preset from before the candidate when the candidate of this attachment owns the editor. An edited
     * candidate asks the user first, and the check runs again after OK. Another attachment, or a newer document,
     * changes nothing.
     */
    void discardCandidate(std::uint64_t attachment);
    /**
     * Puts the PRISM marks on the controls of the open candidate of this attachment, and sends new models to the
     * views. Each marked control shows a marker, and its tooltip and Help strip give the reason. Another attachment
     * changes nothing.
     */
    void markCandidate(std::uint64_t attachment, std::vector<CandidateMark> marks);
    /**
     * Replaces the open candidate of this attachment with a candidate of a new match that started from it. The pins,
     * the attachment, and the preset from before the first open stay. Returns false and shows the reason when the
     * candidate of this attachment does not own the editor or the document cannot open.
     */
    bool updateCandidate(std::uint64_t attachment, std::shared_ptr<const preset::PresetDocument> document,
                         std::vector<CandidateMark> marks);
    /** Returns the sorted field IDs that the user set in the open candidate, or nothing. It cannot fail. */
    [[nodiscard]] std::vector<std::string> pinnedFields() const;
    /**
     * Shows the control with this schema ID on its editor page and gives it the keyboard focus. It first selects the
     * source or the envelope of the field, then shows the page that has the control, and scrolls the control into
     * view. A control of the lower workspace keeps the shown editor page, or shows SYNTH. Returns the control, or
     * null when no editor page has it or no view is attached.
     */
    juce::Component* focusControl(const std::string& fieldId);
    /**
     * Scans the content catalogs of platform.content on a worker thread. The result goes to PresetWiring on the
     * message thread, and the views refresh. Without platform.content it does nothing. A scan error shows a message.
     */
    void scanContent();
    /**
     * Runs one content browser action: a refresh scans the catalogs again, an import adds the files to the user
     * folder on a worker thread and loads the first new item into the source, a reveal opens the file or folder in
     * File Explorer, and a content choice loads the item. Errors show a message.
     */
    void contentBrowserAction(const ui::ContentBrowserAction& action);

private:
    void changeClock(const ui::GlobalClockEvent& event);
    struct Attachment;

    void timerCallback() override;
    void handleDocumentCommand(ui::DocumentCommand command);
    void saveDocument(std::function<void()> after);
    void reportSessionResult(const PresetSessionResult& result);
    void choosePreset(std::function<void(const std::filesystem::path&)> complete);
    void routeCurveFile(const ui::RouteCurveFileAction& action);
    void expressionCurveFile(const ui::ExpressionCurveFileAction& action);
    void multiModFile(ui::MultiModFileAction action);
    void chooseFile(FileRequest request, std::function<void(const std::filesystem::path&)> complete);
    void effectChainFile(ui::EffectChainFileAction action);
    void effectPresetFile(const ui::EffectPresetFileAction& action);
    void openPath(const std::filesystem::path& path);
    void confirm(const std::string& message, std::function<void()> accept, const char* acceptLabel = "Change");
    void restoreEarlierPreset();
    void startContentJob(std::optional<ui::ContentImport> request);
    void updateSourcePreviews();
    void libraryChanged();
    void updateDocumentModel();
    // Moves the live marker of the Filter 1 Cutoff knob on SYNTH.
    void showLiveDestination(const EngineFeedback& feedback);
    // Hides the marker and rearms the gate while SYNTH does not show.
    void clearLiveDestination();

    EditorEngine& engine_;
    EditorPlatform platform_;
    solstice::win::RuntimeLog* log_;
    PresetSession session_;
    PresetCandidate candidate_;
    EditorViewState state_;
    PresetHistory history_;
    PresetWiring wiring_;
    StandaloneClock clock_;
    PianoFeedbackMapper pianoFeedback_;
    LiveOutputMapper liveOutput_;
    LiveSourceMapper liveSources_;
    // The source traces hold 48 KB, so the controller keeps one copy on the heap for the timer.
    std::unique_ptr<synth::LiveSourceSnapshot> sourceSnapshot_ { std::make_unique<synth::LiveSourceSnapshot>() };
    LiveDestinationGate liveDestination_;
    std::unique_ptr<PresetCollections> collections_;
    bool libraryOpened_ { false };
    bool contentScanned_ { false };
    bool previewRunning_ { false };
    std::uint64_t previewGeneration_ { 0 };
    std::shared_ptr<synth::LocalAssetCatalog> previewCatalog_;
    std::optional<PreviewSources> previewSources_;
    std::vector<std::vector<ui::GraphPoint>> previewTraces_;
    ui::EditorTab page_ { ui::EditorTab::Synth };
    bool performShown_ { false };
    // What the piano and the Seaboard Block show for the native tuning: the +50 cent targets or the Maqam key labels.
    // Settings is the stored tuning for the Tuning button, with available false while hosted Studio Player plays.
    struct KeyTuning
    {
        bool quarterToneKeys { false };
        std::array<int, 12> keyCents {};
        ui::TuningModel settings;
        bool operator!=(const KeyTuning& other) const noexcept
        {
            return quarterToneKeys != other.quarterToneKeys || keyCents != other.keyCents
                || settings.mode != other.settings.mode || settings.profile != other.settings.profile
                || settings.tonic != other.settings.tonic || settings.available != other.settings.available;
        }
    };
    KeyTuning keyTuning() const;
    KeyTuning keyTuning_;
    std::unique_ptr<Attachment> attachment_;
    // File chooser results hold a weak reference. The destructor resets it before it destroys the chooser.
    std::shared_ptr<bool> alive_ { std::make_shared<bool>(true) };
    std::unique_ptr<juce::FileChooser> chooser_;
    // The last member, so its scan worker stops before the members that its result callback reads.
    PresetLibrary library_;
};
} // namespace solstice::editor
