#pragma once

#include "DraftStore.h"
#include "PackInstaller.h"
#include "PackagePlan.h"

#include "panels/CoverCropPanel.h"
#include "panels/InstallConfirmation.h"
#include "panels/InstallPage.h"

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace solstice::app
{
/**
 * Runs jobs in order on one owned thread.
 *
 * The owner constructs and destroys the worker on one thread. Any thread can
 * call post. Destruction runs the queued jobs, then joins the thread. A job
 * must not destroy its worker. An exception from a job stops that job only.
 */
class SerialWorker final
{
public:
    /** Starts the thread. Thread creation failure throws std::system_error. */
    SerialWorker();
    /** Runs the remaining jobs and joins the thread. It cannot fail. */
    ~SerialWorker();
    SerialWorker(const SerialWorker&) = delete;
    SerialWorker& operator=(const SerialWorker&) = delete;

    /** Adds one job at the end of the queue. Allocation can throw an exception. */
    void post(std::function<void()> job);

private:
    void run();

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    bool stopping_ { false };
    std::thread thread_;
};

/**
 * Sends one result function to the message thread. The app uses
 * juce::MessageManager::callAsync. A test can queue the function and run it
 * later. A worker thread calls it. The dispatcher must not run the function
 * on the calling worker thread.
 */
using MessageDispatch = std::function<void(std::function<void()>)>;

/** A stop point in one install job. Tests use it to pause the job. */
enum class InstallJobPoint
{
    SnapshotReady, // the job owns the snapshot and has read no asset for staging
    BeforeRelease  // every pack has a result and the job still holds the asset pins
};

/**
 * Receives each install job point on the install worker thread. The snapshot
 * reference is valid during the call. The hook can block the job.
 */
using InstallJobHook = std::function<void(InstallJobPoint, const soundpacks::InstallSnapshot&)>;

/** The native chooser that INSTALL asks the app to open. */
enum class ChooserKind
{
    PresetFiles, // one or more .equatorpreset files for packId
    CoverImage,  // one image for packId
    ImportFolder // one Soundpack folder
};

/** One chooser request. The result goes to the pack that sent the request. */
struct ChooserRequest
{
    ChooserKind kind { ChooserKind::PresetFiles };
    soundpacks::WorkspaceId packId;
};

/** The modal that the controller asks the app to show. None closes the modal. */
enum class SoundpackModal
{
    None,
    Crop,
    Confirmation
};

/**
 * Callbacks from the controller to the app. The controller calls each one on
 * the message thread. A callback must not destroy the controller.
 */
struct SoundpackCallbacks
{
    std::function<void()> changed;                       // send pageModel to the page again
    std::function<void(const ChooserRequest&)> choose;   // open a native chooser
    std::function<void(SoundpackModal)> modal;           // show or close a modal
    std::function<void(const std::string&)> message;     // show an error to the user
    // An install or recovery job ends with at least one installed pack. The app then scans its sample catalogs again.
    std::function<void()> installed;
};

/**
 * Construction values for the controller. The controller copies them.
 * openStore opens the draft workspace on the workspace worker. An empty
 * function opens the default workspace below Local App Data. installFault and
 * jobHook are install test hooks. activePlanStarted reports active-plan work
 * to tests. The related worker calls each hook. coverSeed fixes the random
 * default cover choice for tests. An empty value uses a random seed.
 * openFolder opens a folder for Open ROLI folder on the message thread and
 * returns an empty string or the error text. An empty function uses File
 * Explorer.
 */
struct SoundpackOptions
{
    std::function<soundpacks::DraftStoreOpenResult()> openStore;
    MessageDispatch dispatch;
    soundpacks::InstallFaultHook installFault;
    InstallJobHook jobHook;
    std::function<void()> activePlanStarted;
    std::optional<std::uint32_t> coverSeed;
    std::function<std::string(const std::filesystem::path&)> openFolder;
};

/**
 * Connects the INSTALL page, the crop modal, and the batch confirmation to the
 * Soundpack workspace, the package planner, and the installer.
 *
 * The controller owns two worker threads. The workspace worker owns the
 * DraftStore, all draft writes, preset and image reads, the My presets scan,
 * and batch planning. The install worker owns startup recovery and install
 * jobs. A draft edit can run while an install job runs. Each worker owns and
 * releases the asset pins that it uses.
 *
 * The app owns the controller. Construct it, call each method, and destroy it
 * on the message thread. Each result arrives through MessageDispatch. The
 * controller ignores a result after destruction. Destruction runs the queued
 * worker jobs and waits for them. Disk and format errors go to
 * SoundpackCallbacks::message or to the page model. The controller never
 * calls the setup helper and never reads the pair-patch journal.
 */
class SoundpackController final
{
public:
    /** Copies the options and starts the workers. Thread creation failure throws std::system_error. */
    SoundpackController(SoundpackOptions options, SoundpackCallbacks callbacks);
    /** Releases previews on the workspace worker and joins both workers. It cannot fail. */
    ~SoundpackController();
    SoundpackController(const SoundpackController&) = delete;
    SoundpackController& operator=(const SoundpackController&) = delete;

    /**
     * Opens the workspace, loads the drafts, recovers each interrupted pack at
     * the install root, and scans the My presets folder. Call it once after
     * setup resolves the paths. A second call does nothing.
     */
    void start(const soundpacks::SoundpackInstallPaths& paths, const std::filesystem::path& userPresets);
    /** Scans the My presets folder again. A newer scan replaces the result of an older scan. */
    void refreshPresets();
    /** Sets the error under Target, for example a missing root. Empty text means the root is ready. */
    void setTargetError(const std::string& error);
    /** Sets the read-only patch badges. */
    void setPatchBadges(std::vector<ui::PatchBadge> badges);

    /** Applies one INSTALL page action. */
    void handle(const ui::InstallPageAction& action);
    /** Applies one crop modal event. */
    void handle(const ui::CoverCropEvent& event);
    /** Applies one batch confirmation event. */
    void handle(const ui::ConfirmationEvent& event);

    /** Copies preset files into the pack of the request. An empty list does nothing. */
    void presetFilesChosen(const ChooserRequest& request, const std::vector<std::filesystem::path>& files);
    /** Copies one image into the pack of the request. */
    void imageChosen(const ChooserRequest& request, const std::filesystem::path& file);
    /** Imports one Soundpack folder as a new draft. */
    void importChosen(const std::filesystem::path& folder);
    /** Sets a new My presets folder and scans it. */
    void setUserPresets(const std::filesystem::path& userPresets);

    /** Returns the page models for the current state. Allocation can throw an exception. */
    ui::InstallPageModel pageModel() const;
    /** Returns the crop modal model while the crop modal shows. */
    const std::optional<ui::CoverCropModel>& cropModel() const noexcept { return crop_; }
    /** Returns the confirmation model while the confirmation shows. */
    const std::optional<ui::InstallConfirmationModel>& confirmationModel() const noexcept { return confirmation_; }

    /** Returns the loaded drafts in library order. Rows that did not load have no draft. */
    std::vector<soundpacks::DraftLoadEntry> drafts() const;
    /** Returns true while an install or recovery job runs. */
    bool installing() const noexcept { return installing_; }
    /** Returns true when no worker job waits for its result on the message thread. */
    bool idle() const noexcept { return pendingJobs_ == 0; }

private:
    struct WorkerState;
    struct PreviewStore;
    struct MyPreset
    {
        std::filesystem::path file;
        std::string name;
        std::string uuid;
        soundpacks::PresetType type { soundpacks::PresetType::Mpe };
    };
    struct CoverView
    {
        std::string digest;
        std::optional<soundpacks::CoverCrop> crop;
        juce::Image image;
        juce::String detail;
        bool pending { false };
    };
    struct PlannedRow
    {
        soundpacks::WorkspaceId workspaceId;
        std::uint64_t revision { 0 };
        ui::PlannedAction action { ui::PlannedAction::New };
        std::string installPath;
        std::string installedVersion;
        std::string backupPath;
        std::string errorText;
        soundpacks::TargetIdentity identity;
    };
    struct Preview
    {
        int id { 0 };
        std::vector<std::pair<soundpacks::WorkspaceId, std::uint64_t>> revisions;
        std::vector<soundpacks::PackResult> problems;
        std::vector<PlannedRow> rows;
    };
    struct CopyResult
    {
        std::optional<soundpacks::PackDraft> draft;
        std::vector<std::string> errors;
    };
    struct ActivePlanResult
    {
        soundpacks::WorkspaceId workspaceId;
        std::uint64_t revision { 0 };
        std::filesystem::path relativeTargetPath;
        std::vector<std::string> files;
        std::optional<soundpacks::PackResult> problem;
    };

    template <typename Work, typename Done>
    void workspaceJob(Work work, Done done);
    void dispatch(std::function<void()> result);
    void notify();
    void message(const std::string& text);

    void applyDraft(const soundpacks::PackDraft& draft);
    void applyDraftResult(const soundpacks::WorkspaceResult<soundpacks::PackDraft>& result, bool activate);
    void editDraft(const soundpacks::WorkspaceId& id, std::function<bool(soundpacks::PackDraft&)> change);
    void copyPresets(const soundpacks::WorkspaceId& id,
                     std::vector<std::filesystem::path> files,
                     std::optional<soundpacks::PresetType> type);
    void requestCover(const soundpacks::PackDraft& draft);
    void requestActivePlan();
    void applyActivePlan(ActivePlanResult result);
    void scanPresets();

    void handleLibrary(const ui::LibraryEvent& event);
    void handleDetails(const ui::PackDetailsEvent& event);
    void handlePresets(const ui::PresetListEvent& event);
    void handleTarget(const ui::InstallTargetEvent& event);
    void openCrop(const soundpacks::WorkspaceId& id);
    void requestPreview(const std::vector<soundpacks::WorkspaceId>& ids);
    void applyPreview(Preview preview);
    void releasePreview(int id);
    void startInstall(const Preview& preview, const juce::StringArray& approved);
    void setProgress(const soundpacks::WorkspaceId& id, ui::PackInstallState state, double progress);
    void applyInstallResult(const soundpacks::PackResult& result);
    void runRecovery();

    const soundpacks::PackDraft* findDraft(const soundpacks::WorkspaceId& id) const;
    const soundpacks::PackResult* problemsFor(const soundpacks::WorkspaceId& id) const;
    const soundpacks::PackResult* activePlanProblem() const;
    bool activePlanCurrent() const;
    bool previewCurrent() const;
    ui::PackStatus packStatus(const soundpacks::DraftLoadEntry& entry) const;
    juce::String packName(const soundpacks::WorkspaceId& id, const soundpacks::PackResult* result) const;
    juce::String uniqueName(const juce::String& base) const;

    SoundpackOptions options_;
    SoundpackCallbacks callbacks_;
    std::shared_ptr<bool> alive_;
    std::shared_ptr<WorkerState> worker_;
    std::shared_ptr<PreviewStore> previews_;
    std::mt19937 coverRandom_; // message thread only

    bool started_ { false };
    soundpacks::SoundpackInstallPaths paths_;
    std::filesystem::path userPresets_;
    std::vector<soundpacks::DraftLoadEntry> packs_;
    soundpacks::WorkspaceId active_;
    std::set<soundpacks::WorkspaceId> checked_;
    juce::String search_;
    std::vector<MyPreset> myPresets_;
    std::uint64_t scanGeneration_ { 0 };
    std::map<soundpacks::WorkspaceId, CoverView> covers_;
    std::optional<std::pair<soundpacks::WorkspaceId, std::uint64_t>> activePlanRequest_;
    std::optional<ActivePlanResult> activePlan_;
    int previewSerial_ { 0 };
    std::optional<Preview> preview_;
    std::optional<ui::InstallConfirmationModel> confirmation_;
    std::optional<ui::CoverCropModel> crop_;
    std::vector<ui::PackProgressItem> progress_;
    std::set<soundpacks::WorkspaceId> jobPacks_;
    std::map<soundpacks::WorkspaceId, soundpacks::PackResult> sessionResults_;
    std::map<soundpacks::WorkspaceId, int> pendingEdits_; // edits that wait on the workspace worker
    bool installing_ { false };
    bool packsInstalled_ { false }; // the running job installed a pack
    std::string targetError_;
    std::string workspaceError_;
    std::vector<ui::PatchBadge> patchBadges_;
    int pendingJobs_ { 0 };

    // The workers are the last members, so destruction joins them before the state above goes away.
    SerialWorker workspaceWorker_;
    SerialWorker installWorker_;
};
} // namespace solstice::app
