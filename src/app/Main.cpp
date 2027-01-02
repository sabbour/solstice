#include "AppDiagnostics.h"
#include "CrashCapture.h"
#include "DesktopAudioSettings.h"
#include "DesktopEditorEngine.h"
#include "EditorController.h"
#include "EditorView.h"
#include "HostService.h"
#include "LaunchArguments.h"
#include "LiveOutputView.h"
#include "MainWindowSetup.h"
#include "OnboardingState.h"
#include "PackInstaller.h"
#include "PresetDocumentModel.h"
#include "PresetSession.h"
#include "PrismController.h"
#include "PrismDeFormer.h"
#include "PrismHeadless.h"
#include "SetupService.h"
#include "SoundpackController.h"
#include "UpdateCheck.h"
#include "registrations/EditorRegistration.h"
#include "Win.h"
#include "RuntimeLog.h"
#include "SolsticeCommit.h"
#include "SolsticeVersion.h"

#include "panels/CoverCropPanel.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/InstallConfirmation.h"
#include "panels/InstallPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/OnboardingView.h"
#include "panels/PresetBrowserPage.h"
#include "panels/RoutingPage.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif

namespace
{
namespace app = solstice::app;
namespace editor = solstice::editor;
namespace host = solstice::host;
namespace win = solstice::win;
namespace preset = solstice::preset;
namespace setup = solstice::setup;
namespace soundpacks = solstice::soundpacks;
namespace ui = solstice::ui;

std::atomic<bool> headlessCancelled { false };

#ifdef _WIN32
BOOL WINAPI headlessConsoleControl(DWORD control)
{
    if (control != CTRL_C_EVENT && control != CTRL_BREAK_EVENT && control != CTRL_CLOSE_EVENT
        && control != CTRL_LOGOFF_EVENT && control != CTRL_SHUTDOWN_EVENT)
        return FALSE;
    headlessCancelled.store(true);
    return TRUE;
}
#else
void headlessSignalHandler(int) noexcept
{
    headlessCancelled.store(true);
}
#endif

// PRISM keeps its local source cache in LocalAppData\Solstice\prism. An unknown folder gives an empty root.
std::filesystem::path prismCacheRoot()
{
    const auto local = win::knownFolder(win::KnownFolder::LocalAppData);
    return local.status.ok ? local.path / "Solstice" / "prism" : std::filesystem::path();
}

// The build and the installer put the tracked YouTube tool list in the prism folder next to Solstice.exe.
std::filesystem::path prismToolManifest()
{
    const auto app = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    return std::filesystem::path(app.getChildFile("prism").getChildFile("youtube-tools.json").getFullPathName().toWideCharPointer());
}

// The build and the installer put the pinned separation model list next to the YouTube tool list. The model
// itself downloads to the PRISM cache on first use.
app::PrismSeparator prismSeparator(app::PrismModelDownload download = app::PrismModelDownload::Allowed)
{
    const auto manifest = prismToolManifest().parent_path() / "separation-model.json";
    return [manifest, download](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>& cancelled, const app::PrismProgress& progress) {
        return app::separatePrismClip(cache, manifest, sourceId, clip, cancelled, download, progress);
    };
}

// DeFormer downloads its pinned runtime on first use and runs the worker script that ships beside its manifest.
app::PrismSeparator prismDeFormerSeparator(app::PrismModelDownload download = app::PrismModelDownload::Allowed)
{
    const auto folder = prismToolManifest().parent_path();
    return [manifest = folder / "deformer-runtime.json", worker = folder / "deformer_worker.py", download](
               app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
               const std::function<bool()>& cancelled, const app::PrismProgress& progress) {
        return app::separatePrismClipWithDeFormer(
            cache, manifest, worker, sourceId, clip, cancelled, download, {}, progress);
    };
}

app::PrismNoteAnalyzer prismNoteAnalyzer(app::PrismModelDownload download = app::PrismModelDownload::Allowed)
{
    const auto manifest = prismToolManifest().parent_path() / "note-model.json";
    return [manifest, download](app::PrismCache& cache, std::string_view sourceId,
                      const app::PrismNoteAnalysisInput& input,
                      const std::function<bool()>& cancelled) {
        return app::analyzePrismStem(
            cache, manifest, sourceId, input, cancelled, download);
    };
}

// The stem choice finds the pitches of the clip mix with the same note analyzer.
app::PrismStemChooser prismStemChooser(app::PrismModelDownload download = app::PrismModelDownload::Allowed)
{
    return [analyze = prismNoteAnalyzer(download)](app::PrismCache& cache, std::string_view sourceId,
                                           app::PrismSeparationClip clip,
                                           const std::vector<std::filesystem::path>& stems,
                                           const std::function<bool()>& cancelled, app::PrismNoteModel model) {
        return app::choosePrismStemForClip(cache, sourceId, clip, stems, analyze, cancelled, model);
    };
}

app::PrismJointMatchers prismJointMatchers()
{
    const auto manifest = prismToolManifest().parent_path() / "factory-match-model.json";
    const auto scratch = prismToolManifest().parent_path() / "scratch-match-model.json";
    return {
        [manifest](const app::PrismFieldMatchRequest& request, const std::vector<std::filesystem::path>& factory,
                   const app::PrismCandidateRenderer& renderer, const std::function<bool()>& current,
                   const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
            const auto model = app::ensurePrismJointModel(manifest, cancelled);
            return app::runPrismJointFieldMatch(request, factory, model, renderer, current, cancelled, progress);
        },
        [manifest](const app::PrismPairMatchRequest& request, const std::vector<std::filesystem::path>& factory,
                   const app::PrismCandidateRenderer& renderer, const std::function<bool()>& current,
                   const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
            const auto model = app::ensurePrismJointModel(manifest, cancelled);
            return app::runPrismJointPairMatch(request, factory, model, renderer, current, cancelled, progress);
        },
        [scratch](const app::PrismFieldMatchRequest& request, const std::vector<std::filesystem::path>&,
                  const app::PrismCandidateRenderer& renderer, const std::function<bool()>& current,
                  const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
            const auto model = app::ensurePrismScratchModel(scratch, cancelled);
            return app::runPrismScratchFieldMatch(request, model, renderer, current, cancelled, progress);
        },
        [scratch](const app::PrismPairMatchRequest& request, const std::vector<std::filesystem::path>&,
                  const app::PrismCandidateRenderer& renderer, const std::function<bool()>& current,
                  const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
            const auto model = app::ensurePrismScratchModel(scratch, cancelled);
            return app::runPrismScratchPairMatch(request, model, renderer, current, cancelled, progress);
        }
    };
}

app::PrismHeadlessServices prismHeadlessServices(const app::PrismLaunchArguments& command)
{
    const auto download = command.offline ? app::PrismModelDownload::Refused : app::PrismModelDownload::Allowed;
    const auto manifest = prismToolManifest().parent_path() / "factory-match-model.json";
    const auto scratchManifest = (command.scratchModel.empty() ? prismToolManifest().parent_path() : command.scratchModel)
        / "scratch-match-model.json";
    return {
        command.separator == "deformer" ? prismDeFormerSeparator(download) : prismSeparator(download),
        prismNoteAnalyzer(download), prismStemChooser(download), prismJointMatchers(),
        [manifest](const std::function<bool()>& cancelled) { return app::ensurePrismJointModel(manifest, cancelled); },
        app::prismHeadlessFactory,
        [scratchManifest](const std::function<bool()>& cancelled) { return app::ensurePrismScratchModel(scratchManifest, cancelled); },
        app::runPrismScratchFieldMatch
    };
}

class MainWindowBoundsConstrainer final : public juce::ComponentBoundsConstrainer
{
public:
    void setLimits(const app::MainWindowLimits& limits, const juce::BorderSize<int>& frame)
    {
        limits_ = limits;
        frame_ = frame;
        setSizeLimits(limits.minimumWidth, limits.minimumHeight, limits.maximumWidth, limits.maximumHeight);
        setFixedAspectRatio(limits.fixedRatio ? app::editorCanvasAspectRatio : 0.0);
    }

    const app::MainWindowLimits& limits() const noexcept
    {
        return limits_;
    }

    void checkBounds(
        juce::Rectangle<int>& bounds,
        const juce::Rectangle<int>& previousBounds,
        const juce::Rectangle<int>&,
        bool isStretchingTop,
        bool isStretchingLeft,
        bool isStretchingBottom,
        bool isStretchingRight) override
    {
        bounds = app::constrainMainWindowResize(
            bounds, previousBounds, frame_, limits_,
            isStretchingTop, isStretchingLeft, isStretchingBottom, isStretchingRight);
    }

private:
    app::MainWindowLimits limits_;
    juce::BorderSize<int> frame_;
};

std::filesystem::path executableSibling(const juce::String& fileName)
{
    return std::filesystem::path(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile(fileName)
            .getFullPathName()
            .toWideCharPointer());
}

std::string accessName(const app::PresetAccess access)
{
    switch (access)
    {
    case app::PresetAccess::Editable: return "editable";
    case app::PresetAccess::PlayOnly: return "play-only";
    case app::PresetAccess::Unreadable: return "unreadable";
    }
    return "unknown";
}

app::HostPresetContext hostPresetContext(const app::PresetSession& session)
{
    app::HostPresetContext context;
    if (session.path())
        context.basename = session.path()->filename().u8string();
    context.basename = context.basename.empty() ? "new" : context.basename;
    const auto& document = session.document();
    context.version = document->version().value;
    context.access = accessName(app::presetAccess(*document));
    return context;
}

#if SOLSTICE_TEST_HOOKS
// Test builds only. SOLSTICE_SOUNDPACK_STOP_AT=AfterBackupMove holds the install worker at that
// point, so a tester can end the process there and check restart recovery.
soundpacks::InstallFaultHook installStopHook()
{
    const auto value = juce::SystemStats::getEnvironmentVariable("SOLSTICE_SOUNDPACK_STOP_AT", {});
    const std::pair<const char*, soundpacks::InstallFault> points[] {
        { "BeforeBackupMove", soundpacks::InstallFault::BeforeBackupMove },
        { "AfterBackupMove", soundpacks::InstallFault::AfterBackupMove },
        { "BeforePublishMove", soundpacks::InstallFault::BeforePublishMove },
        { "AfterPublishMove", soundpacks::InstallFault::AfterPublishMove }
    };
    for (const auto& [name, point] : points)
        if (value == name)
            return [stop = point](soundpacks::InstallFault reached)
            {
                while (reached == stop)
                    std::this_thread::sleep_for(std::chrono::hours(1));
                return false;
            };
    return {};
}
#else
soundpacks::InstallFaultHook installStopHook()
{
    return {};
}
#endif

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow(win::RuntimeLog& log)
        : juce::DocumentWindow("Solstice",
                               ui::colour(ui::tokens::colour::chrome),
                               juce::DocumentWindow::minimiseButton
                                   | juce::DocumentWindow::closeButton),
          service_(executableSibling("solstice-setup-helper.exe")),
          log_(&log),
          hostService_(settings_, &log),
          editorController_(editorEngine_, makePlatform(), &log)
    {
        configureSettings();
        prism_.useTokenSettings([this] {
            audioSettings_.show(&prism_);
            audioSettings_.panel().showPrismSettings();
        });
        if (auto* settings = settings_.getUserSettings())
            prism_.useMatchSettings(*settings);
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setContentNonOwned(&shell_, true);
        onboarding_.setActionCallback([this](const ui::OnboardingActionEvent& event)
                                      { handleAction(event); });
        connectEditor();
    }

    void showLargestFit()
    {
        setSize(1024, 768);
        setVisible(true);
        setConstrainer(&constrainer_);
        const auto limits = updateCanvasLimits();
        if (! limits.launch.isEmpty())
            setBounds(limits.launch);
    }

    // The limits come from the work area of the monitor that holds the window and the frame at its DPI.
    app::MainWindowLimits updateCanvasLimits()
    {
        const auto* display = juce::Desktop::getInstance().getDisplays()
                                  .getDisplayForRect(getScreenBounds());
        auto* peer = getPeer();
        if (display == nullptr || peer == nullptr)
            return constrainer_.limits();

        const auto optionalFrame = peer->getFrameSizeIfPresent();
        const auto frame = optionalFrame ? *optionalFrame : juce::BorderSize<int>();
        const auto limits = app::makeMainWindowLimits(display->userArea, frame);
        if (limits.launch.isEmpty())
            return constrainer_.limits();

        constrainer_.setLimits(limits, frame);
        shell_.setMinimumCanvasScale(limits.minimumScale);
        return limits;
    }

    // A move to another monitor changes the work area and can change the frame size. The check waits until the
    // drag ends, because a resize during the drag fights the pointer.
    void moved() override
    {
        juce::DocumentWindow::moved();
        if (getPeer() != nullptr)
            scheduleCanvasLimits();
    }

    void scheduleCanvasLimits()
    {
        if (limitsCheckPending_)
            return;
        limitsCheckPending_ = true;
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        juce::Timer::callAfterDelay(250, [safe]
        {
            if (safe != nullptr)
                safe->applyCanvasLimits();
        });
    }

    // A window from a larger monitor can be larger than the new work area. It then gets the launch size there.
    void applyCanvasLimits()
    {
        limitsCheckPending_ = false;
        if (juce::Component::isMouseButtonDownAnywhere())
        {
            scheduleCanvasLimits();
            return;
        }

        const auto limits = updateCanvasLimits();
        const auto client = getBounds();
        const auto outside = [](int value, int minimum, int maximum) { return value < minimum - 1 || value > maximum + 1; };
        if (! limits.launch.isEmpty()
            && (outside(client.getWidth(), limits.minimumWidth, limits.maximumWidth)
                || outside(client.getHeight(), limits.minimumHeight, limits.maximumHeight)))
            setBounds(limits.launch);
    }

    void start()
    {
        const auto journal = service_.inspectPairJournal();
        switch (app::startupRoute(journal.state))
        {
            case app::StartupRoute::Synth:
                showStandaloneEditor();
                return;
            case app::StartupRoute::Recovery:
                startupRecovery_ = true;
                setBusy("Inspecting the interrupted ROLI setup.");
                inspectRoliSetup(true);
                return;
            case app::StartupRoute::Error:
                viewModel_ = {};
                viewModel_.journalCheckFailed = true;
                viewModel_.errorText = journal.message;
                onboarding_.setViewModel(viewModel_);
                showOnboarding();
                return;
        }
    }

    void closeButtonPressed() override
    {
        editorController_.continueAfterUnsaved(
            []
            {
                juce::JUCEApplication::getInstance()
                    ->systemRequestedQuit();
            });
    }

    // Explorer and a second Solstice start send a preset file here. Before the editor shows, the file waits.
    void openPresetFile(std::filesystem::path path)
    {
        bringToFront();
        if (!editorEntered_)
        {
            pendingPreset_ = std::move(path);
            return;
        }
        editorController_.openPresetFile(std::move(path));
    }

    void bringToFront()
    {
        if (isMinimised())
            setMinimised(false);
        toFront(true);
    }

private:
    void configureSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "Solstice";
        options.filenameSuffix = ".settings";
        options.folderName = "Solstice";
        options.commonToAllUsers = false;
        settings_.setStorageParameters(options);
    }

    void setBusy(juce::String text)
    {
        viewModel_.busy = true;
        viewModel_.progress = 0.0;
        viewModel_.progressText = text.toStdString();
        viewModel_.errorText.clear();
        viewModel_.journalCheckFailed = false;
        onboarding_.setViewModel(viewModel_);
        showOnboarding();
    }

    void showOnboarding()
    {
        // Onboarding hides the tabs and GLOBAL, so no editor page shows before the setup is ready.
        shell_.setNavigationVisible(false);
        shell_.setPage(&onboarding_, ui::OnboardingView::pageName);
    }

    editor::EditorPlatform makePlatform()
    {
        editor::EditorPlatform platform;
        platform.openDeviceSettings = [this] { audioSettings_.show(&prism_); };
        platform.openInstall = [this] { showEditorPage(ui::EditorTab::Install); };
        platform.openRoliSetup = [this] { showRoliSetup(); };
        platform.editorShown = [this] { startEditorHost(); scheduleUpdateCheck(); };
        platform.content = editor::standardContentRoots();
        // Only Stable and Dev release builds check GitHub. A local build has no update rows.
        if (installedBuild().channel != app::UpdateChannel::Local)
        {
            platform.updateMenu = [this] { return updates_.menu(); };
            platform.updateCommand = [this](editor::UpdateCommand command)
            {
                if (command == editor::UpdateCommand::Check)
                    updates_.checkNow();
                else
                    updates_.viewRelease();
            };
        }
        return platform;
    }

    static app::InstalledBuild installedBuild()
    {
        return { app::updateChannel(solstice::buildChannel), solstice::nativeVersion, solstice::buildCommitFull };
    }

    // The automatic check runs one time, a short time after the editor first shows.
    void scheduleUpdateCheck()
    {
        if (updateCheckScheduled_ || installedBuild().channel == app::UpdateChannel::Local)
            return;
        updateCheckScheduled_ = true;
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        juce::Timer::callAfterDelay(10000, [safe]
        {
            if (safe != nullptr)
                safe->updates_.checkInBackground();
        });
    }

    void updateMenuChanged()
    {
        if (auto* parts = editorController_.parts(); parts != nullptr && parts->updateTopBar)
            parts->updateTopBar();
    }

    // The shared editor controller connects the editor pages. The app adds onboarding, INSTALL, and the VST3 host.
    void connectEditor()
    {
        hostService_.setStatusCallback(
            [this](const ui::HostStatusModel& status)
            { shell_.setHostStatus(status); });
        installPage_.setActionCallback([this](const ui::InstallPageAction& action)
        {
            if (const auto* target = std::get_if<ui::InstallTargetEvent>(&action))
                if (target->action == ui::InstallAction::OpenRoliSetup)
                {
                    showRoliSetup();
                    return;
                }
            soundpacks_.handle(action);
        });
        cropPanel_.setEventCallback([this](const ui::CoverCropEvent& event)
                                    { soundpacks_.handle(event); });
        confirmPanel_.setEventCallback([this](const ui::ConfirmationEvent& event)
                                       { soundpacks_.handle(event); });

        editorController_.attach(view_);
        // The desktop chooses the Equator2 plug-in file. The shared editor only tries the engine again.
        shell_.setSelectPluginCallback([this] { hostService_.selectPlugin(); });
        updateInstallPage();
    }

    void updateInstallPage()
    {
        installPage_.setModel(soundpacks_.pageModel());
    }

    // A new Soundpack can add wavetables and sample instruments, so the content selectors scan the catalogs again.
    void refreshCatalogs()
    {
        editorController_.scanContent();
    }

    void configureLibrary()
    {
        // A missing folder keeps its path, so the browser can make it when the user asks.
        editorController_.setPaths(editor::standardEditorPaths(
            userPresetsReady_ || userPresetsMissing_ ? paths_.userPresets : std::filesystem::path()));
    }

    void showSoundpackModal(app::SoundpackModal modal)
    {
        switch (modal)
        {
            case app::SoundpackModal::Crop:
                if (const auto& model = soundpacks_.cropModel())
                {
                    cropPanel_.setModel(*model);
                    shell_.showModal(&cropPanel_, nullptr);
                }
                return;
            case app::SoundpackModal::Confirmation:
                if (const auto& model = soundpacks_.confirmationModel())
                {
                    confirmPanel_.setModel(*model);
                    // An approval keeps the open modal and its opener.
                    if (shell_.modal() != &confirmPanel_)
                        shell_.showModal(&confirmPanel_, nullptr);
                }
                return;
            case app::SoundpackModal::None:
                if (shell_.modal() == &cropPanel_ || shell_.modal() == &confirmPanel_)
                    shell_.closeModal();
                return;
        }
    }

    // The chooser result goes to the pack that opened the chooser, also after the user selects another pack.
    void chooseSoundpackFiles(const app::ChooserRequest& request)
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        switch (request.kind)
        {
            case app::ChooserKind::PresetFiles:
                soundpackChooser_ = std::make_unique<juce::FileChooser>(
                    "Add presets", juce::File(juce::String(paths_.userPresets.wstring().c_str())),
                    "*.equatorpreset", true);
                soundpackChooser_->launchAsync(
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::canSelectMultipleItems,
                    [safe, request](const juce::FileChooser& chooser)
                    {
                        if (safe == nullptr)
                            return;
                        std::vector<std::filesystem::path> files;
                        for (const auto& file : chooser.getResults())
                            files.emplace_back(file.getFullPathName().toWideCharPointer());
                        safe->soundpacks_.presetFilesChosen(request, files);
                    });
                return;
            case app::ChooserKind::CoverImage:
                soundpackChooser_ = std::make_unique<juce::FileChooser>(
                    "Select cover image", juce::File(), "*.jpg;*.jpeg;*.png;*.bmp", true);
                soundpackChooser_->launchAsync(
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe, request](const juce::FileChooser& chooser)
                    {
                        const auto file = chooser.getResult();
                        if (safe != nullptr && file != juce::File())
                            safe->soundpacks_.imageChosen(
                                request, std::filesystem::path(file.getFullPathName().toWideCharPointer()));
                    });
                return;
            case app::ChooserKind::ImportFolder:
                soundpackChooser_ = std::make_unique<juce::FileChooser>(
                    "Import Soundpack", juce::File(), "*", true);
                soundpackChooser_->launchAsync(
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                    [safe](const juce::FileChooser& chooser)
                    {
                        const auto folder = chooser.getResult();
                        if (safe != nullptr && folder != juce::File())
                            safe->soundpacks_.importChosen(
                                std::filesystem::path(folder.getFullPathName().toWideCharPointer()));
                    });
                return;
        }
    }

    // The first journal decision controls entry. Later navigation uses this one route.
    void showEditorPage(ui::EditorTab tab)
    {
        if (setupVisible())
            returnToEditorTab_ = tab;
        if (tab == ui::EditorTab::Prism)
        {
            // The editor starts its host and timers on SYNTH, and then PRISM replaces the page.
            editorController_.showPage(ui::EditorTab::Synth);
            prism_.open();
            return;
        }
        if (tab != ui::EditorTab::Install)
        {
            editorController_.showPage(tab);
            return;
        }

        shell_.setSelectedTab(tab);
        shell_.setNavigationVisible(true);
        // INSTALL keeps its own layout without the lower workspace.
        shell_.setPage(&installPage_, ui::editorTabName(tab), nullptr);
        // INSTALL lists the My presets files, so a preset that the editor saved shows there.
        soundpacks_.refreshPresets();
        inspectRoliSetup(false);
        startEditorHost();
        view_.synth().setLiveOutput({});
        view_.synth().setLiveSources({});
    }

    bool setupVisible() const noexcept
    {
        return shell_.page() == &onboarding_;
    }

    void showStandaloneEditor()
    {
        startupRecovery_ = false;
        showEditorPage(returnToEditorTab_);
        juce::PropertySet stored;
        stored.addAllPropertiesFrom(*settings_.getUserSettings());
        startContentSetup(std::move(stored));
    }

    void showRoliSetup()
    {
        if (setupVisible())
            return;
        returnToEditorTab_ = shell_.selectedTab();
        startupRecovery_ = false;
        setBusy("Inspecting ROLI Setup.");
        inspectRoliSetup(true);
    }

    // Each editor page sends the current preset to the VST3 host and starts it.
    void startEditorHost()
    {
        if (!editorEntered_ && log_ != nullptr)
            log_->write("onboarding", {{ "outcome", "editor-entered" }});
        editorEntered_ = true;
        hostService_.setPresetContext(hostPresetContext(session_));
        const auto document = hostService_.setDocument(session_.document());
        if (! document.ok())
            showMessage(document.error);
        hostService_.start(paths_.targets[1]);
        if (pendingPreset_)
        {
            // The open runs after the page switch that called this function ends.
            auto path = std::move(*pendingPreset_);
            pendingPreset_.reset();
            const auto safe = juce::Component::SafePointer<MainWindow>(this);
            juce::MessageManager::callAsync([safe, path = std::move(path)]
            {
                if (safe != nullptr)
                    safe->editorController_.openPresetFile(path);
            });
        }
    }

    void applyResolvedPaths(const setup::SetupPaths& paths,
                            const setup::FolderReport& userFolder,
                            const setup::FolderReport& soundpackFolder,
                            const std::string& soundpackError)
    {
        paths_ = paths;
        userPresetsReady_ = userFolder.state == setup::FolderState::Ready;
        userPresetsMissing_ = userFolder.state == setup::FolderState::Missing;
        configureLibrary();
        if (soundpackFolder.path.empty())
            soundpacks_.setTargetError(soundpackError);
        else
        {
            if (!soundpacksStarted_)
            {
                soundpacks_.start(
                    soundpacks::installPaths(soundpackFolder.path),
                    userPresetsReady_ ? paths_.userPresets : std::filesystem::path());
                soundpacksStarted_ = true;
            }
            else
                soundpacks_.setUserPresets(
                    userPresetsReady_ ? paths_.userPresets : std::filesystem::path());

            soundpacks_.setTargetError(
                soundpackError.empty() && soundpackFolder.state == setup::FolderState::Ready
                    ? std::string()
                    : !soundpackError.empty()
                          ? soundpackError
                          : soundpackFolder.state == setup::FolderState::Missing
                                ? std::string("The Soundpacks folder does not exist. Open ROLI Setup and select Create Folders.")
                                : std::string("Solstice cannot use the Soundpacks folder. Open ROLI Setup."));
        }
        updateInstallPage();
    }

    void startContentSetup(juce::PropertySet stored)
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        threadPool_.addJob([this, safe, stored = std::move(stored)]
        {
            auto paths = setup::SetupPaths {};
            if (const auto protectedPaths = service_.resolveProtectedPaths(); protectedPaths.ok)
                paths = protectedPaths.paths;

            const auto savedPresets = stored.getValue("setup.userPresets");
            const auto userPath = savedPresets.isNotEmpty()
                ? setup::SetupPathResult { true, {}, std::filesystem::path(savedPresets.toWideCharPointer()) }
                : service_.resolveUserPresetsPath();
            setup::FolderReport userFolder { userPath.path, setup::FolderState::Unreadable };
            if (userPath.ok)
            {
                paths.userPresets = userPath.path;
                userFolder = service_.ensureFolder(paths.userPresets);
            }

            const auto soundpackPath = service_.resolveSoundpacksPath();
            setup::FolderReport soundpackFolder { soundpackPath.path, setup::FolderState::Unreadable };
            if (soundpackPath.ok)
            {
                paths.soundpacks = soundpackPath.path;
                soundpackFolder = setup::inspectFolder(paths.soundpacks);
            }

            juce::MessageManager::callAsync(
                [safe, paths = std::move(paths), userFolder = std::move(userFolder),
                 soundpackFolder = std::move(soundpackFolder),
                 soundpackError = soundpackPath.message]
                {
                    if (safe != nullptr)
                        safe->applyResolvedPaths(
                            paths, userFolder, soundpackFolder, soundpackError);
                });
        });
    }

    void completeInspection(const setup::SetupReport& report,
                            const std::string& operationError)
    {
        viewModel_ = app::makeOnboardingViewModel(report);
        if (log_ != nullptr)
            log_->write("setup_inspect", {
                { "outcome", "finish" },
                { "ready", app::canEnterEditor(viewModel_) ? "true" : "false" }
            });
        if (!operationError.empty())
            viewModel_.errorText = operationError;
        // INSTALL shows the same Soundpacks root state and the read-only patch state as onboarding.
        soundpacks_.setTargetError(app::soundpackRootError(viewModel_));
        soundpacks_.setPatchBadges(app::makePatchBadges(viewModel_));

        if (startupRecovery_
            && report.journalState == setup::PairJournalState::Missing)
        {
            showStandaloneEditor();
            return;
        }
        onboarding_.setViewModel(viewModel_);
        resized();
    }

    void inspectRoliSetup(const bool show)
    {
        if (show && !setupVisible())
            showOnboarding();
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto revision = ++setupInspectionRevision_;
        juce::PropertySet stored;
        stored.addAllPropertiesFrom(*settings_.getUserSettings());
        auto* logger = log_;
        if (logger != nullptr)
            logger->write("setup_inspect", {{ "outcome", "start" }});

        threadPool_.addJob([this, safe, revision, stored = std::move(stored)]
        {
            auto paths = setup::SetupPaths {};
            std::string pathError;
            if (const auto protectedPaths = service_.resolveProtectedPaths(); protectedPaths.ok)
                paths = protectedPaths.paths;
            else
                pathError = protectedPaths.message;

            const auto savedPresets = stored.getValue("setup.userPresets");
            const auto userPath = savedPresets.isNotEmpty()
                ? setup::SetupPathResult { true, {}, std::filesystem::path(savedPresets.toWideCharPointer()) }
                : service_.resolveUserPresetsPath();
            if (userPath.ok)
                paths.userPresets = userPath.path;
            else if (pathError.empty())
                pathError = userPath.message;

            const auto soundpackPath = service_.resolveSoundpacksPath();
            if (soundpackPath.ok)
                paths.soundpacks = soundpackPath.path;
            else if (pathError.empty())
                pathError = soundpackPath.message;

            auto report = paths.journal.empty()
                ? setup::SetupReport {}
                : service_.inspect(paths);
            if (paths.journal.empty())
            {
                const auto journal = service_.inspectPairJournal();
                report.journalState = journal.state;
                report.pendingJournal = journal.state == setup::PairJournalState::Present;
                report.journalError = journal.message;
            }
            if (!pathError.empty())
            {
                report.ok = false;
                report.message = pathError;
            }

            juce::MessageManager::callAsync(
                [safe, revision, paths = std::move(paths), report,
                 soundpackError = soundpackPath.message]
                {
                    if (safe == nullptr || revision != safe->setupInspectionRevision_)
                        return;
                    safe->paths_ = paths;
                    safe->userPresetsReady_ =
                        report.folders[0].state == setup::FolderState::Ready;
                    safe->userPresetsMissing_ =
                        report.folders[0].state == setup::FolderState::Missing;
                    safe->configureLibrary();
                    if (!paths.soundpacks.empty())
                    {
                        if (!safe->soundpacksStarted_)
                        {
                            safe->soundpacks_.start(
                                soundpacks::installPaths(paths.soundpacks),
                                safe->userPresetsReady_
                                    ? paths.userPresets : std::filesystem::path());
                            safe->soundpacksStarted_ = true;
                        }
                        else
                            safe->soundpacks_.setUserPresets(
                                safe->userPresetsReady_
                                    ? paths.userPresets : std::filesystem::path());
                    }
                    if (!soundpackError.empty())
                        safe->soundpacks_.setTargetError(soundpackError);
                    safe->completeInspection(report, {});
                });
        });
    }

    void inspectAgain(const juce::String& progress)
    {
        setBusy(progress);
        inspectRoliSetup(true);
    }

    void runHelper(setup::HelperOperation operation, const juce::String& progress)
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto paths = paths_;
        const auto revision = ++setupInspectionRevision_;
        auto* logger = log_;
        setBusy(progress);
        threadPool_.addJob([this, safe, paths, operation, logger, revision]
        {
            // Inspect after the helper exits so the page shows the new disk state, not the request.
            const auto helper = service_.runHelper(operation, paths);
            auto report = service_.inspect(paths);
            const auto journal = service_.inspectPairJournal();
            report.journalState = journal.state;
            report.pendingJournal = journal.state == setup::PairJournalState::Present;
            report.journalError = journal.message;
            if (journal.state == setup::PairJournalState::Error)
            {
                report.ok = false;
                report.message = journal.message;
            }
            if (logger != nullptr)
                logger->write("setup_helper", {
                    { "operation", operation == setup::HelperOperation::ApplyPair
                        ? "patch" : "recover" },
                    { "outcome", helper.ok ? "success" : "error" }
                });
            juce::MessageManager::callAsync(
                [safe, helper, report, revision]
                {
                    if (safe == nullptr || revision != safe->setupInspectionRevision_)
                        return;

                    const auto error = !helper.ok
                        ? helper.message
                        : report.pendingJournal
                              ? std::string("The setup operation stopped. Recover the pending pair patch.")
                              : std::string();
                    safe->completeInspection(report, error);
                });
        });
    }

    void createFolders()
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto paths = paths_;
        setBusy("Creating setup folders.");
        threadPool_.addJob([this, safe, paths]
        {
            const auto report = service_.ensureFolders(paths);
            juce::MessageManager::callAsync(
                [safe, report]
                {
                    if (safe != nullptr)
                    {
                        safe->userPresetsReady_ =
                            report.folders[0].state == setup::FolderState::Ready;
                        safe->userPresetsMissing_ =
                            report.folders[0].state == setup::FolderState::Missing;
                        safe->configureLibrary();
                        safe->soundpacks_.setUserPresets(
                            safe->userPresetsReady_
                                ? safe->paths_.userPresets : std::filesystem::path());
                        safe->completeInspection(report, {});
                    }
                });
        });
    }

    // Only the preset row offers Change. Solstice resolves the Soundpacks root and saves no path for it.
    void changeFolder(std::size_t index)
    {
        if (index >= viewModel_.folders.size() || !viewModel_.folders[index].canChange)
            return;

        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto start = juce::File(viewModel_.folders[index].path);
        folderChooser_ = std::make_unique<juce::FileChooser>(
            "Select setup folder", start, "*", true);
        folderChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser)
            {
                if (safe == nullptr)
                    return;

                const auto result = chooser.getResult();
                if (result == juce::File())
                    return;

                safe->paths_.userPresets = std::filesystem::path(result.getFullPathName().toWideCharPointer());
                safe->settings_.getUserSettings()->setValue("setup.userPresets",
                                                            result.getFullPathName());
                safe->settings_.getUserSettings()->saveIfNeeded();
                safe->userPresetsReady_ = false;
                safe->userPresetsMissing_ = false;
                safe->soundpacks_.setUserPresets({});
                safe->configureLibrary();
                safe->inspectAgain("Inspecting setup folders.");
            });
    }

    void handleAction(const ui::OnboardingActionEvent& event)
    {
        switch (event.action)
        {
            case ui::OnboardingAction::PatchPair:
                runHelper(setup::HelperOperation::ApplyPair, "Patching ROLI Studio Player.");
                break;
            case ui::OnboardingAction::RecoverPair:
                runHelper(setup::HelperOperation::Recover, "Recovering the original files.");
                break;
            case ui::OnboardingAction::ChangeFolder:
                changeFolder(event.folderIndex);
                break;
            case ui::OnboardingAction::CreateFolders:
                createFolders();
                break;
            case ui::OnboardingAction::RetryInspection:
                start();
                break;
            case ui::OnboardingAction::Continue:
                if (ui::deriveControls(viewModel_).continueEnabled)
                    showEditorPage(returnToEditorTab_);
                break;
        }
    }

    void showMessage(const std::string& message)
    {
        if (message.empty())
            return;
        juce::NativeMessageBox::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon,
            "Solstice", juce::String(message));
    }

    juce::ApplicationProperties settings_;
    MainWindowBoundsConstrainer constrainer_;
    app::SetupService service_;
    win::RuntimeLog* log_;
    editor::EditorView view_;
    ui::AppShell& shell_ { view_.shell() };
    ui::OnboardingView onboarding_;
    ui::InstallPage installPage_;
    bool limitsCheckPending_ { false };
    ui::CoverCropPanel cropPanel_;
    ui::InstallConfirmation confirmPanel_;
    ui::OnboardingViewModel viewModel_;
    setup::SetupPaths paths_;
    bool userPresetsReady_ { false };
    bool userPresetsMissing_ { false };
    bool soundpacksStarted_ { false };
    bool startupRecovery_ { false };
    std::uint64_t setupInspectionRevision_ { 0 };
    ui::EditorTab returnToEditorTab_ { ui::EditorTab::Synth };
    std::unique_ptr<juce::FileChooser> folderChooser_;
    juce::ThreadPool threadPool_ { 1 };
    app::HostService hostService_;
    app::DesktopEditorEngine editorEngine_ {
        hostService_,
        [this](const std::string& message) { showMessage(message); }
    };
    app::DesktopAudioSettings audioSettings_ {
        shell_, hostService_, [this](const std::string& message) { showMessage(message); }
    };
    editor::EditorController editorController_;
    editor::PresetSession& session_ { editorController_.session() };
    bool editorEntered_ { false };
    std::optional<std::filesystem::path> pendingPreset_;
    // The PRISM workers stop before the shell and the editor go away.
    app::PrismController prism_ {
        shell_, prismCacheRoot(), prismToolManifest(), {}, prismSeparator(),
        prismNoteAnalyzer(),
        [this] { return app::PrismStartingPreset { session_.document(), session_.documentGeneration() }; },
        app::renderPrismNotes,
        [this](app::CandidateSaveAs request) {
            if (auto* parts = editorController_.parts(); parts != nullptr && parts->openCandidateSaveAs)
                parts->openCandidateSaveAs(std::move(request));
        },
        app::makePrismAuditionOutput(hostService_),
        {
            [this](std::shared_ptr<const preset::PresetDocument> document)
            { return editorController_.openCandidate(std::move(document)); },
            [this](std::uint64_t attachment) { return editorController_.candidateOpen(attachment); },
            [this](std::uint64_t attachment) { editorController_.discardCandidate(attachment); },
            [this](std::uint64_t attachment, std::vector<editor::CandidateMark> marks)
            { editorController_.markCandidate(attachment, std::move(marks)); },
            [this](std::uint64_t attachment, std::shared_ptr<const preset::PresetDocument> document,
                   std::vector<editor::CandidateMark> marks)
            { return editorController_.updateCandidate(attachment, std::move(document), std::move(marks)); },
            [this] { return editorController_.pinnedFields(); },
            [this](const std::string& fieldId) { editorController_.focusControl(fieldId); }
        },
        {},
        [manifest = prismToolManifest().parent_path() / "separation-model.json"]
        { return app::prismSeparationModelId(manifest); },
        {},
        app::openPrismWebView2Session,
        prismDeFormerSeparator(),
        [manifest = prismToolManifest().parent_path() / "deformer-runtime.json"]
        { return app::prismDeFormerModelId(manifest); },
        [this] {
            ui::PresetQuery query;
            query.locations = { ui::PresetLocation::Factory };
            std::vector<std::filesystem::path> paths;
            for (const auto& row : editorController_.library().visibleRows(query))
                paths.emplace_back(std::filesystem::u8path(row.id));
            return paths;
        },
        prismJointMatchers()
    };
    std::unique_ptr<juce::FileChooser> soundpackChooser_;
    bool updateCheckScheduled_ { false };
    // The worker cancels and joins a running check before the controller and the editor go away.
    app::UpdateController updates_ { {
        [this](app::UpdateWorker::Done done) { return updateWorker_.start(std::move(done)); },
        [](const std::string& url) { juce::URL(juce::String(url)).launchInDefaultBrowser(); },
        [](const std::string& message)
        {
            juce::NativeMessageBox::showMessageBoxAsync(
                juce::MessageBoxIconType::InfoIcon, "Solstice Updates", juce::String::fromUTF8(message.c_str()));
        },
        [this] { updateMenuChanged(); } } };
    app::UpdateWorker updateWorker_ {
        installedBuild(),
        [] { return app::makeGitHubApi(std::string("Solstice/") + solstice::nativeVersion); },
        [](std::function<void()> result) { juce::MessageManager::callAsync(std::move(result)); }
    };
    // The last member, so its workers stop before the pages and panels that its results update go away.
    app::SoundpackController soundpacks_ {
        { {},
          [](std::function<void()> result) { juce::MessageManager::callAsync(std::move(result)); },
          installStopHook(),
          {} },
        { [this] { updateInstallPage(); },
          [this](const app::ChooserRequest& request) { chooseSoundpackFiles(request); },
          [this](app::SoundpackModal modal) { showSoundpackModal(modal); },
          [this](const std::string& message) { showMessage(message); },
          [this] { refreshCatalogs(); } }
    };
};
} // namespace

class SolsticeApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override
    {
        return "Solstice";
    }

    const juce::String getApplicationVersion() override
    {
        return solstice::nativeVersion;
    }

    // One Solstice window owns the session. A later start sends its command line to that window and stops.
    // The version and stamp runs only write a file, so they can run beside an open window.
    bool moreThanOneInstanceAllowed() override
    {
        if (app::parseLaunchArguments(getCommandLineParameters()).utility)
            return true;
        app::allowForegroundHandoff();
        return false;
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        if (window_ == nullptr)
            return;
        const auto launch = app::parseLaunchArguments(commandLine);
        if (launch.preset)
            window_->openPresetFile(*launch.preset);
        else
            window_->bringToFront();
    }

    void initialise(const juce::String& commandLine) override
    {
        const auto launch = app::parseLaunchArguments(commandLine);
        if (launch.prism) {
            const auto command = *launch.prism;
            if (!command.cacheRoot.empty())
                headlessCache_ = app::PrismCache(command.cacheRoot);
            if (app::prismHeadlessOutputConflicts(command, headlessCache_.root())) {
                auto safe = command;
                safe.error = "The output and candidate must not replace an input or PRISM cache content.";
                safe.candidate.clear();
                const auto output = app::prismHeadlessOutputConflicts(safe, headlessCache_.root())
                    ? std::filesystem::path() : command.output;
                safe.output.clear();
                const auto result = app::runPrismHeadless(safe, headlessCache_, {});
                setApplicationReturnValue(app::publishPrismHeadless(result, output, headlessCache_.root()));
                systemRequestedQuit();
                return;
            }
            if (!command.error.empty() || command.help) {
                if (command.help) {
                    const app::PrismHeadlessResult result { 0, app::prismHeadlessHelp() };
                    setApplicationReturnValue(app::publishPrismHeadless(result, command.output, headlessCache_.root()));
                } else {
                    const auto result = app::runPrismHeadless(command, headlessCache_, {});
                    setApplicationReturnValue(app::publishPrismHeadless(result, command.output, headlessCache_.root()));
                }
                systemRequestedQuit();
                return;
            }
#ifdef _WIN32
            headlessConsole_ = SetConsoleCtrlHandler(headlessConsoleControl, TRUE) != 0;
#else
            std::signal(SIGINT, headlessSignalHandler);
            std::signal(SIGTERM, headlessSignalHandler);
            headlessConsole_ = true;
#endif
            const auto services = prismHeadlessServices(command);
            headlessWorker_ = std::thread([this, command, services] {
                const auto result = app::runPrismHeadless(command, headlessCache_, services,
                    [] { return headlessCancelled.load(); });
                juce::MessageManager::callAsync([this, result] {
                    setApplicationReturnValue(app::publishPrismHeadless(result, headlessOutput_, headlessCache_.root()));
                    systemRequestedQuit();
                });
            });
            headlessOutput_ = command.output;
            return;
        }
        const auto arguments = app::launchTokens(commandLine);
        const auto versionIndex = arguments.indexOf("--version-file");
        if (versionIndex >= 0)
        {
            if (versionIndex + 1 >= arguments.size())
            {
                setApplicationReturnValue(1);
                systemRequestedQuit();
                return;
            }

            const auto result = juce::File(arguments[versionIndex + 1])
                .replaceWithText(solstice::nativeVersion);
            setApplicationReturnValue(result ? 0 : 1);
            systemRequestedQuit();
            return;
        }

        const auto stampIndex = arguments.indexOf("--build-stamp-file");
        if (stampIndex >= 0)
        {
            if (stampIndex + 1 >= arguments.size())
            {
                setApplicationReturnValue(1);
                systemRequestedQuit();
                return;
            }

            const auto stamp = juce::String("{\"channel\":\"")
                + solstice::buildChannel
                + "\",\"version\":\""
                + solstice::nativeVersion
                + "\",\"commit\":\""
                + solstice::buildCommitFull
                + "\"}";
            const auto result = juce::File(arguments[stampIndex + 1])
                .replaceWithText(stamp);
            setApplicationReturnValue(result ? 0 : 1);
            systemRequestedQuit();
            return;
        }

        log_ = win::RuntimeLog::forApplication();
        log_->write("startup", {
            { "version", getApplicationVersion().toStdString() },
            { "outcome", "start" }
        });
        crashMonitor_ = std::make_unique<win::CrashMonitor>(
            executableSibling("solstice-crash-helper.exe"),
            win::diagnosticsDirectory(), *log_);
        window_ = std::make_unique<MainWindow>(*log_);
        window_->showLargestFit();
        window_->start();
        if (launch.preset)
            window_->openPresetFile(*launch.preset);
    }

    void unhandledException(
        const std::exception* exception,
        const juce::String& sourceFilename,
        const int lineNumber) override
    {
        if (log_ != nullptr)
            app::logJuceException(
                *log_, exception, sourceFilename, lineNumber);
    }

    void shutdown() override
    {
        if (headlessWorker_.joinable())
            headlessWorker_.join();
        if (headlessConsole_)
#ifdef _WIN32
            SetConsoleCtrlHandler(headlessConsoleControl, FALSE);
#else
        {
            std::signal(SIGINT, SIG_DFL);
            std::signal(SIGTERM, SIG_DFL);
        }
#endif
        window_.reset();
        if (crashMonitor_ != nullptr)
            crashMonitor_->stop();
        crashMonitor_.reset();
        if (log_ != nullptr)
            log_->write("startup", {{ "outcome", "stop" }});
        log_.reset();
    }

private:
    std::unique_ptr<win::RuntimeLog> log_;
    std::unique_ptr<win::CrashMonitor> crashMonitor_;
    std::unique_ptr<MainWindow> window_;
    app::PrismCache headlessCache_ { prismCacheRoot() };
    std::filesystem::path headlessOutput_;
    std::thread headlessWorker_;
    bool headlessConsole_ = false;
};

START_JUCE_APPLICATION(SolsticeApplication)
