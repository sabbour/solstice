#include "AppDiagnostics.h"
#include "CrashCapture.h"
#include "EditorViewState.h"
#include "HostService.h"
#include "InstrumentCatalog.h"
#include "LiveOutputView.h"
#include "MainWindowSetup.h"
#include "OnboardingState.h"
#include "PackInstaller.h"
#include "PresetDocumentModel.h"
#include "SetupService.h"
#include "SoundpackController.h"
#include "PresetWiring.h"
#include "WavetableCatalog.h"
#include "Win.h"
#include "RuntimeLog.h"
#include "SolsticeVersion.h"
#include "editor/EditorRegistration.h"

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

#include <chrono>
#include <filesystem>
#include <optional>
#include <thread>
#include <utility>

namespace
{
namespace app = solstice::app;
namespace host = solstice::host;
namespace win = solstice::win;
namespace preset = solstice::preset;
namespace setup = solstice::setup;
namespace soundpacks = solstice::soundpacks;
namespace ui = solstice::ui;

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
    case app::PresetAccess::ReadOnly: return "read-only";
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
    context.access = accessName(app::presetAccess(*document, session.source()));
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

class MainWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    explicit MainWindow(win::RuntimeLog& log)
        : juce::DocumentWindow("Solstice",
                               ui::colour(ui::tokens::colour::chrome),
                               juce::DocumentWindow::minimiseButton
                                   | juce::DocumentWindow::closeButton),
          service_(executableSibling("solstice-setup-helper.exe")),
          log_(&log),
          session_(&log),
          hostService_(settings_, &log)
    {
        configureSettings();
        editorParts_.log = log_;
        editorParts_.confirm = [this](std::string message, std::function<void()> accept) { confirm(message, std::move(accept)); };
        presetWiring_.setWavetables(app::discoverWavetables());
        presetWiring_.setInstruments(app::discoverInstruments());
        // The editor shows one fixed canvas. The shell help and tooltip are canvas children, so they scale with it.
        shell_.setFixedCanvas(true);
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
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        // The job reads a copy, because the settings object belongs to the message thread.
        juce::PropertySet stored;
        stored.addAllPropertiesFrom(*settings_.getUserSettings());
        setBusy("Inspecting ROLI Studio Player.");
        auto* logger = log_;

        // Disk work stays in the job. State updates return to the JUCE message thread.
        // A one-job pool serializes startup and follow-up setup operations.
        threadPool_.addJob([this, safe, stored, logger]
        {
            auto resolved = service_.resolvePaths();
            if (resolved.ok)
                resolved.paths = app::applyStoredFolders(resolved.paths, stored);
            if (logger != nullptr)
                logger->write("setup_inspect", {{ "outcome", "start" }});

            const auto report = resolved.ok ? service_.inspect(resolved.paths) : setup::SetupReport {};
            juce::MessageManager::callAsync(
                [safe, resolved, report]
                {
                    if (safe == nullptr)
                        return;

                    // SafePointer prevents a completed job from updating a closed window.
                    if (!resolved.ok)
                    {
                        safe->viewModel_ = {};
                        safe->viewModel_.errorText = resolved.message;
                        safe->onboarding_.setViewModel(safe->viewModel_);
                        safe->showOnboarding();
                        return;
                    }

                    safe->paths_ = resolved.paths;
                    safe->configureLibrary();
                    // Soundpack recovery runs with normal access and never waits for the setup helper.
                    safe->soundpacks_.start(soundpacks::installPaths(resolved.paths.soundpacks),
                                            resolved.paths.userPresets);
                    safe->completeInspection(report, true, {});
                });
        });
    }

    void closeButtonPressed() override
    {
        continueAfterUnsaved(
            []
            {
                juce::JUCEApplication::getInstance()
                    ->systemRequestedQuit();
            });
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
        onboarding_.setViewModel(viewModel_);
        showOnboarding();
    }

    void showOnboarding()
    {
        // Onboarding hides the tabs and GLOBAL, so no editor page shows before the setup is ready.
        shell_.setNavigationVisible(false);
        stopTimer();
        shell_.setPage(&onboarding_, ui::OnboardingView::pageName);
    }

    // The app owns navigation. The shell only reports the tab that the user selects.
    void connectEditor()
    {
        hostService_.setStatusCallback(
            [this](const ui::HostStatusModel& status)
            { shell_.setHostStatus(status); });
        shell_.setSelectPluginCallback([this] { hostService_.selectPlugin(); });
        shell_.setDocumentCallback(
            [this](ui::DocumentCommand command)
            { handleDocumentCommand(command); });
        shell_.setTabCallback([this](ui::EditorTab tab) { showEditorPage(tab); });
        shell_.setGlobalCallback([this] { shell_.showModal(&globalPanel_, &shell_.globalButton()); });
        globalPanel_.setCloseCallback([this] { shell_.closeModal(); });

        const auto control = [this](const ui::ControlEvent& event)
        {
            if (const auto result = presetWiring_.control(event);
                result.changed)
                updateEditorPages();
            else if (! result.ok())
            {
                showMessage(result.error);
                updateEditorPages();
            }
        };
        routingPage_.setControlCallback(control);
        effectsPage_.setControlCallback(control);
        globalPanel_.setControlCallback(control);
        workspace_.setMacroCallback(
            [this](const ui::MacroAction& action)
            {
                const auto result = presetWiring_.macro(action);
                if (! result.ok())
                    showMessage(result.error);
                workspace_.setLiveMacros(hostService_.liveMacros());
            });
        workspace_.setPianoCallback(
            [this](const ui::PianoGestureAction& action)
            {
                static_cast<void>(
                    hostService_.pianoGesture(action));
            });
        installPage_.setActionCallback([this](const ui::InstallPageAction& action)
                                       { soundpacks_.handle(action); });
        cropPanel_.setEventCallback([this](const ui::CoverCropEvent& event)
                                    { soundpacks_.handle(event); });
        confirmPanel_.setEventCallback([this](const ui::ConfirmationEvent& event)
                                       { soundpacks_.handle(event); });

        editorParts_.saveDocument = [this](std::function<void()> after) { saveDocument(std::move(after)); };
        editorParts_.browser = &presetBrowser_;
        editorParts_.saveAs = &saveAsPanel_;
        editorParts_.userPresets = [this] { return paths_.userPresets; };
        editorParts_.library = &presetLibrary_;
        editorParts_.collections = presetCollections_.get();
        editorParts_.refreshLibrary = [this] { scanLibrary(); };

        // Each Equator2 replica slice connects its views in its own registration, in this fixed order.
        app::editor::registerPanelState(editorParts_);
        app::editor::registerTopBar(editorParts_);
        app::editor::registerSynth(editorParts_);
        app::editor::registerRouting(editorParts_);
        app::editor::registerEffects(editorParts_);
        app::editor::registerWorkspace(editorParts_);
        app::editor::registerGlobal(editorParts_);
        app::editor::registerModulationPopup(editorParts_);
        app::editor::registerGestures(editorParts_);
        app::editor::registerUnsaved(editorParts_);
        app::editor::registerPresetBrowser(editorParts_);
        app::editor::registerSaveAs(editorParts_);
        app::editor::registerHelp(editorParts_);

        updateEditorPages();
        updateInstallPage();
    }

    void updateInstallPage()
    {
        installPage_.setModel(soundpacks_.pageModel());
    }

    // A new Soundpack can add wavetables and sample instruments, so the content selectors scan the catalogs again.
    void refreshCatalogs()
    {
        presetWiring_.setWavetables(app::discoverWavetables());
        presetWiring_.setInstruments(app::discoverInstruments());
        updateEditorPages();
    }

    void configureLibrary()
    {
        const auto local = win::knownFolder(win::KnownFolder::LocalAppData);
        const auto documents = win::knownFolder(win::KnownFolder::Documents);
        if (local.status.ok && documents.status.ok)
        {
            presetCollections_ = std::make_unique<app::PresetCollections>(
                local.path / "Solstice" / "favorites.json",
                session_.factoryRoot(),
                documents.path / "ROLI" / "Equator2" / "Playlists");
            editorParts_.collections = presetCollections_.get();
        }
    }

    void scanLibrary()
    {
        if (paths_.userPresets.empty())
            return;
        presetLibrary_.scan(session_.factoryRoot() / "Presets", paths_.userPresets);
    }

    void libraryChanged()
    {
        if (editorParts_.updateBrowserModel)
            editorParts_.updateBrowserModel();
        if (editorParts_.updateTopBar)
            editorParts_.updateTopBar();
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

    void updateEditorPages()
    {
        const auto live = hostService_.liveMacros();
        const auto pianoReady = hostService_.pianoReady();
        const auto hostState = shell_.hostStatus().state;
        const juce::String pianoStatus = pianoReady ? juce::String()
            : (hostState == ui::HostState::Error ? juce::String("VST3 unavailable") : juce::String("Waiting for VST3..."));
        synthPage_.setModel({ editorState_.values, editorState_.synth, true });
        workspace_.setModel({ editorState_.values, editorState_.synth, true, live, pianoReady, pianoStatus });
        routingPage_.setModel({ editorState_.values, true });
        effectsPage_.setModel({ editorState_.values, true, session_.editable() });
        globalPanel_.setModel({ editorState_.values, true });
        updateDocumentModel();
        for (const auto& update : editorParts_.modelUpdates)
            update();
    }

    void updateDocumentModel()
    {
        const auto pathName = session_.path()
            ? session_.path()->stem().wstring()
            : std::wstring(L"init MPE");
        shell_.setDocument(app::documentModel(session_, juce::String(pathName.c_str())));
    }

    juce::Component* editorPage(ui::EditorTab tab)
    {
        switch (tab)
        {
            case ui::EditorTab::Synth: return &synthPage_;
            case ui::EditorTab::Routing: return &routingPage_;
            case ui::EditorTab::Effects: return &effectsPage_;
            case ui::EditorTab::Install: return &installPage_;
        }
        return &synthPage_;
    }

    // Call it only after canEnterEditor passes. It is the one way to show an editor page.
    void showEditorPage(ui::EditorTab tab)
    {
        if (!editorEntered_ && log_ != nullptr)
            log_->write("onboarding", {{ "outcome", "editor-entered" }});
        editorEntered_ = true;
        shell_.setSelectedTab(tab);
        shell_.setNavigationVisible(true);
        // SYNTH, ROUTING, and EFFECTS share one lower workspace. INSTALL keeps its own layout.
        const auto withWorkspace = tab != ui::EditorTab::Install;
        shell_.setPage(editorPage(tab), ui::editorTabName(tab), withWorkspace ? &workspace_ : nullptr);
        // INSTALL lists the My presets files, so a preset that the editor saved shows there.
        if (tab == ui::EditorTab::Install)
            soundpacks_.refreshPresets();
                hostService_.setPresetContext(hostPresetContext(session_));
        const auto document = hostService_.setDocument(
            session_.document());
        if (! document.ok())
            showMessage(document.error);
        hostService_.start(paths_.targets[1]);
        // The lower workspace shows live feedback on each editor page. INSTALL needs no feedback tick.
        if (withWorkspace)
        {
            // Notes released while another page showed must not show a new Lift on the first tick.
            if (! isTimerRunning())
                pianoFeedback_.resume([this] { return hostService_.feedback(); });
            startTimerHz(30);
        }
        else
        {
            stopTimer();
            synthPage_.setLiveOutput({});
        }
        if (!libraryOpened_)
        {
            libraryOpened_ = true;
            scanLibrary();
        }
        layoutHiddenPagesOnce();
    }

    // A page lays out when its bounds change. The first ROUTING layout takes about 28 ms in Release under x64 emulation.
    // The hidden pages get the page bounds once after the editor opens, so the first switch to them does less work.
    void layoutHiddenPagesOnce()
    {
        if (hiddenPagesLaidOut_)
            return;
        hiddenPagesLaidOut_ = true;
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        juce::Timer::callAfterDelay(1000, [safe]
        {
            if (safe == nullptr)
                return;
            for (auto* page : std::initializer_list<juce::Component*> {
                     &safe->synthPage_, &safe->routingPage_, &safe->effectsPage_ })
                if (page->getParentComponent() == nullptr)
                    page->setBounds(safe->shell_.pageBounds(true));
            if (safe->installPage_.getParentComponent() == nullptr)
                safe->installPage_.setBounds(safe->shell_.pageBounds());
        });
    }

    void completeInspection(const setup::SetupReport& report,
                            bool startup,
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

        // Startup enters SYNTH only when both targets are patched and both folders are ready.
        if (startup && app::canEnterEditor(viewModel_))
            showEditorPage(ui::EditorTab::Synth);
        else
            onboarding_.setViewModel(viewModel_);
        resized();
    }

    void inspectAgain(const juce::String& progress)
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto paths = paths_;
        setBusy(progress);
        // Reinspect on the same background worker, then publish the report to the message thread.
        threadPool_.addJob([this, safe, paths]
        {
            const auto report = service_.inspect(paths);
            juce::MessageManager::callAsync(
                [safe, report]
                {
                    if (safe != nullptr)
                        safe->completeInspection(report, false, {});
                });
        });
    }

    void runHelper(setup::HelperOperation operation, const juce::String& progress)
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto paths = paths_;
        auto* logger = log_;
        setBusy(progress);
        threadPool_.addJob([this, safe, paths, operation, logger]
        {
            // Inspect after the helper exits so the page shows the new disk state, not the request.
            const auto helper = service_.runHelper(operation, paths);
            const auto report = service_.inspect(paths);
            if (logger != nullptr)
                logger->write("setup_helper", {
                    { "operation", operation == setup::HelperOperation::ApplyPair
                        ? "patch" : "recover" },
                    { "outcome", helper.ok ? "success" : "error" }
                });
            juce::MessageManager::callAsync(
                [safe, helper, report]
                {
                    if (safe == nullptr)
                        return;

                    const auto error = helper.ok ? std::string() : helper.message;
                    safe->completeInspection(report, false, error);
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
                        safe->completeInspection(report, false, {});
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
                safe->soundpacks_.setUserPresets(safe->paths_.userPresets);
                safe->scanLibrary();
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
            case ui::OnboardingAction::Continue:
                // The control gate prevents SYNTH while either binary or folder is incomplete.
                if (app::canEnterEditor(viewModel_))
                    showEditorPage(ui::EditorTab::Synth);
                break;
        }
    }

    void timerCallback() override
    {
        if (! shell_.isNavigationVisible())
            return;
        // Each setter returns at once when the value did not change, so an idle tick does no UI work.
        workspace_.setPianoFeedback(
            pianoFeedback_.map(
                hostService_.feedback(),
                host::HostMidiRouter::pitchBendRange()));
        if (shell_.hostStatus().state == ui::HostState::Ready)
            workspace_.setLiveMacros(hostService_.liveMacros());
        // Only the SYNTH page draws the live output. Another page clears it, so SYNTH never shows an old trace.
        synthPage_.setLiveOutput(shell_.selectedTab() == ui::EditorTab::Synth
            ? liveOutput_.map(hostService_.outputSnapshot())
            : ui::AnalyzerSnapshot {});
    }

    void showMessage(const std::string& message)
    {
        if (message.empty())
            return;
        juce::NativeMessageBox::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon,
            "Solstice", juce::String(message));
    }

    // Asks the user to accept a change. The accept action runs on the message thread after OK.
    void confirm(const std::string& message, std::function<void()> accept)
    {
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel(
            juce::MessageBoxIconType::WarningIcon, "Solstice", juce::String(message), "Change", "Cancel", this);
        juce::NativeMessageBox::showAsync(options, [accept = std::move(accept)](int result)
        {
            if (result == 1 && accept)
                accept();
        });
    }

    void reportSessionResult(
        const app::PresetSessionResult& result)
    {
        if (result.ok)
        {
            presetWiring_.sync();
            updateEditorPages();
            return;
        }
        if (! result.error.empty())
            showMessage(result.error);
        else if (! result.diagnostics.empty())
            showMessage(result.diagnostics.front().message);
    }

    void choosePreset(
        const juce::String& title,
        std::function<void(const std::filesystem::path&)> complete)
    {
        auto start = juce::File(
            juce::String(paths_.userPresets.wstring().c_str()));
        const auto fileFlags =
            juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles;
        fileChooser_ = std::make_unique<juce::FileChooser>(
            title, start, "*.equatorpreset", true);
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        fileChooser_->launchAsync(
            fileFlags,
            [safe, complete = std::move(complete)]
            (const juce::FileChooser& chooser)
            {
                if (safe == nullptr)
                    return;
                const auto file = chooser.getResult();
                if (file != juce::File())
                    complete(std::filesystem::path(
                        file.getFullPathName().toWideCharPointer()));
            });
    }

    void saveDocument(std::function<void()> after = {})
    {
        if (session_.path())
        {
            const auto result = session_.save();
            reportSessionResult(result);
            if (result.ok)
            {
                scanLibrary();
                if (after)
                    after();
            }
            return;
        }
        if (editorParts_.openSaveAs)
            editorParts_.openSaveAs(std::move(after));
    }

    void continueAfterUnsaved(std::function<void()> action)
    {
        if (editorParts_.continueAfterUnsaved)
            editorParts_.continueAfterUnsaved(std::move(action));
        else
            action();
    }

    void handleDocumentCommand(const ui::DocumentCommand command)
    {
        switch (command)
        {
        case ui::DocumentCommand::New:
            continueAfterUnsaved(
                [this]
                {
                    const auto result = session_.newDocument();
                    reportSessionResult(result);
                    if (! result.ok)
                        return;
                    presetWiring_.documentReplaced();
                    pianoFeedback_.clear();
                });
            break;
        case ui::DocumentCommand::Open:
            continueAfterUnsaved(
                [this]
                {
                    choosePreset(
                        "Open preset",
                        [this](const std::filesystem::path& path)
                        {
                            const auto result = session_.open(path);
                            reportSessionResult(result);
                            if (result.ok)
                            {
                                presetWiring_.documentReplaced();
                                pianoFeedback_.clear();
                            }
                        });
                });
            break;
        case ui::DocumentCommand::Save:
            saveDocument();
            break;
        case ui::DocumentCommand::SaveAs:
            if (editorParts_.openSaveAs)
            {
                editorParts_.openSaveAs({});
                break;
            }
            break;
        }
    }

    juce::ApplicationProperties settings_;
    MainWindowBoundsConstrainer constrainer_;
    app::SetupService service_;
    win::RuntimeLog* log_;
    ui::AppShell shell_;
    ui::OnboardingView onboarding_;
    app::PresetSession session_;
    app::EditorViewState editorState_ { app::makeEditorViewState() };
    ui::SynthPage synthPage_;
    ui::RoutingPage routingPage_;
    ui::EffectsPage effectsPage_;
    ui::LowerWorkspace workspace_;
    ui::InstallPage installPage_;
    bool hiddenPagesLaidOut_ { false };
    bool limitsCheckPending_ { false };
    ui::GlobalPanel globalPanel_;
    ui::UnsavedDialog unsavedDialog_;
    ui::PresetBrowserPage presetBrowser_;
    ui::SaveAsPanel saveAsPanel_;
    ui::CoverCropPanel cropPanel_;
    ui::InstallConfirmation confirmPanel_;
    ui::OnboardingViewModel viewModel_;
    setup::SetupPaths paths_;
    std::unique_ptr<juce::FileChooser> folderChooser_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::ThreadPool threadPool_ { 1 };
    app::HostService hostService_;
    app::PresetLibrary presetLibrary_ {
        { {}, {}, [this] { libraryChanged(); }, log_ }
    };
    app::PresetWiring presetWiring_ {
        session_, editorState_,
        {
            [this](
                std::shared_ptr<const preset::PresetDocument> document,
                std::vector<host::PresetReadbackField> fields,
                bool preserve)
            {
                    hostService_.setPresetContext(hostPresetContext(session_));
                const auto result = hostService_.reloadDocument(
                    std::move(document), std::move(fields), preserve);
                if (! result.ok())
                    showMessage(result.error);
            },
            [this](int macro, double value)
            { return hostService_.setMacroValue(macro, value); },
            [this] { return hostService_.generation(); }
        }
    };
    app::PianoFeedbackMapper pianoFeedback_;
    app::LiveOutputMapper liveOutput_;
    app::editor::EditorParts editorParts_ {
        shell_, synthPage_, routingPage_, effectsPage_, workspace_, globalPanel_, unsavedDialog_,
        session_, editorState_, presetWiring_, hostService_, {},
        [this] { updateEditorPages(); },
        [this](const std::string& message) { showMessage(message); }
    };
    std::unique_ptr<app::PresetCollections> presetCollections_;
    bool libraryOpened_ { false };
    bool editorEntered_ { false };
    std::unique_ptr<juce::FileChooser> soundpackChooser_;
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

    void initialise(const juce::String& commandLine) override
    {
        const auto arguments = juce::StringArray::fromTokens(commandLine, " \t", "\"");
        const auto versionIndex = arguments.indexOf("--version-file");
        if (versionIndex >= 0)
        {
            if (versionIndex + 1 >= arguments.size())
            {
                setApplicationReturnValue(1);
                systemRequestedQuit();
                return;
            }

            const auto result = juce::File(arguments[versionIndex + 1].unquoted())
                .replaceWithText(solstice::nativeVersion);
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
};

START_JUCE_APPLICATION(SolsticeApplication)
