#include "EditorViewState.h"
#include "HostService.h"
#include "OnboardingState.h"
#include "SetupService.h"

#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/InstallPage.h"
#include "panels/OnboardingView.h"
#include "panels/RoutingPage.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <filesystem>
#include <optional>
#include <utility>

namespace
{
namespace app = solstice::app;
namespace setup = solstice::setup;
namespace ui = solstice::ui;

std::filesystem::path executableSibling(const juce::String& fileName)
{
    return std::filesystem::path(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile(fileName)
            .getFullPathName()
            .toWideCharPointer());
}

class MainWindow final : public juce::DocumentWindow
{
public:
    MainWindow()
        : juce::DocumentWindow("Solstice",
                               ui::colour(ui::tokens::colour::chrome),
                               juce::DocumentWindow::allButtons),
          service_(executableSibling("solstice-setup-helper.exe"))
    {
        configureSettings();
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 700);
        setUsingNativeTitleBar(true);
        setContentNonOwned(&shell_, true);
        onboarding_.setActionCallback([this](const ui::OnboardingActionEvent& event)
                                      { handleAction(event); });
        connectEditor();
        // The window can get as narrow as the minimum editor page. A narrower page would scroll sideways.
        setResizeLimits(ui::tokens::size::editorMinWidth, 640, 1600, 1200);
    }

    void start()
    {
        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto storedPresets = storedFolder("setup.userPresets");
        const auto storedSoundpacks = storedFolder("setup.soundpacks");
        setBusy("Inspecting ROLI Studio Player.");

        // Disk work stays in the job. State updates return to the JUCE message thread.
        // A one-job pool serializes startup and follow-up setup operations.
        threadPool_.addJob([this, safe, storedPresets, storedSoundpacks]
        {
            auto resolved = service_.resolvePaths();
            if (resolved.ok)
            {
                // Saved folder choices replace Known Folder defaults before inspection.
                if (storedPresets)
                    resolved.paths.userPresets = *storedPresets;
                if (storedSoundpacks)
                    resolved.paths.soundpacks = *storedSoundpacks;
            }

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
                    safe->completeInspection(report, true, {});
                });
        });
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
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

    std::optional<std::filesystem::path> storedFolder(const char* key)
    {
        const auto value = settings_.getUserSettings()->getValue(key);
        if (value.isEmpty())
            return {};
        return std::filesystem::path(value.toWideCharPointer());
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
        shell_.setPage(&onboarding_, ui::OnboardingView::pageName);
    }

    // The app owns navigation. The shell only reports the tab that the user selects.
    void connectEditor()
    {
        hostService_.setStatusCallback(
            [this](const ui::HostStatusModel& status)
            { shell_.setHostStatus(status); });
        shell_.setSelectPluginCallback([this] { hostService_.selectPlugin(); });
        shell_.setTabCallback([this](ui::EditorTab tab) { showEditorPage(tab); });
        shell_.setGlobalCallback([this] { shell_.showModal(&globalPanel_, &shell_.globalButton()); });
        globalPanel_.setCloseCallback([this] { shell_.closeModal(); });

        // Phase 2 edits change only the fixture state. No preset file and no plugin get the change.
        const auto control = [this](const ui::ControlEvent& event)
        {
            if (app::applyControl(editorState_, event) == app::EditResult::Changed)
                updateEditorPages();
        };
        routingPage_.setControlCallback(control);
        effectsPage_.setControlCallback(control);
        globalPanel_.setControlCallback(control);
        synthPage_.setActionCallback([this](const ui::SynthPageAction& action)
        {
            if (app::applySynthAction(editorState_, action) == app::EditResult::Changed)
                updateEditorPages();
        });
        // An ignored action also gets a new model. A blank rename then shows the stored name again.
        installPage_.setActionCallback([this](const ui::InstallPageAction& action)
        {
            app::applyInstallAction(editorState_, action);
            installPage_.setModel(ui::makeInstallPageModel(editorState_.workspace));
        });

        updateEditorPages();
        installPage_.setModel(ui::makeInstallPageModel(editorState_.workspace));
    }

    void updateEditorPages()
    {
        synthPage_.setModel({ editorState_.values, editorState_.synth, true });
        routingPage_.setModel({ editorState_.values, true });
        effectsPage_.setModel({ editorState_.values, true });
        globalPanel_.setModel({ editorState_.values, true });
        shell_.setUnsaved(editorState_.unsaved);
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
        shell_.setSelectedTab(tab);
        shell_.setNavigationVisible(true);
        shell_.setPage(editorPage(tab), ui::editorTabName(tab));
        hostService_.start(paths_.targets[1]);
    }

    void completeInspection(const setup::SetupReport& report,
                            bool startup,
                            const std::string& operationError)
    {
        viewModel_ = app::makeOnboardingViewModel(report);
        if (!operationError.empty())
            viewModel_.errorText = operationError;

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
        setBusy(progress);
        threadPool_.addJob([this, safe, paths, operation]
        {
            // Inspect after the helper exits so the page shows the new disk state, not the request.
            const auto helper = service_.runHelper(operation);
            const auto report = service_.inspect(paths);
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

    void changeFolder(std::size_t index)
    {
        if (index >= viewModel_.folders.size())
            return;

        const auto safe = juce::Component::SafePointer<MainWindow>(this);
        const auto start = juce::File(viewModel_.folders[index].path);
        folderChooser_ = std::make_unique<juce::FileChooser>(
            "Select setup folder", start, "*", true);
        folderChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe, index](const juce::FileChooser& chooser)
            {
                if (safe == nullptr)
                    return;

                const auto result = chooser.getResult();
                if (result == juce::File())
                    return;

                auto& paths = safe->paths_;
                // The setup view and path report use display order, not report index order.
                if (index == 0)
                {
                    paths.soundpacks = std::filesystem::path(result.getFullPathName().toWideCharPointer());
                    safe->settings_.getUserSettings()->setValue("setup.soundpacks",
                                                                result.getFullPathName());
                }
                else
                {
                    paths.userPresets = std::filesystem::path(result.getFullPathName().toWideCharPointer());
                    safe->settings_.getUserSettings()->setValue("setup.userPresets",
                                                                result.getFullPathName());
                }
                safe->settings_.getUserSettings()->saveIfNeeded();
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

    juce::ApplicationProperties settings_;
    app::SetupService service_;
    ui::AppShell shell_;
    ui::OnboardingView onboarding_;
    app::EditorViewState editorState_ { app::makeEditorViewState() };
    ui::SynthPage synthPage_;
    ui::RoutingPage routingPage_;
    ui::EffectsPage effectsPage_;
    ui::InstallPage installPage_;
    ui::GlobalPanel globalPanel_;
    ui::OnboardingViewModel viewModel_;
    setup::SetupPaths paths_;
    std::unique_ptr<juce::FileChooser> folderChooser_;
    juce::ThreadPool threadPool_ { 1 };
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;
    app::HostService hostService_ { settings_ };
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
        return "0.1.0";
    }

    void initialise(const juce::String&) override
    {
        window_ = std::make_unique<MainWindow>();
        window_->centreWithSize(1024, 768);
        window_->setVisible(true);
        window_->start();
    }

    void shutdown() override
    {
        window_.reset();
    }

private:
    std::unique_ptr<MainWindow> window_;
};

START_JUCE_APPLICATION(SolsticeApplication)
