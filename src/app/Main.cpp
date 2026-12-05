#include "OnboardingState.h"
#include "SetupService.h"

#include "components/PageLayout.h"
#include "panels/OnboardingView.h"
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

class EditorPlaceholder final : public juce::Component
{
public:
    EditorPlaceholder() : header_("Synth editor", "The setup is complete.")
    {
        addAndMakeVisible(header_);
    }

    void resized() override
    {
        header_.setBounds(ui::pageBodyBounds(getLocalBounds()).removeFromTop(ui::PageHeader::preferredHeight()));
    }

private:
    ui::PageHeader header_;
};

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
        setUsingNativeTitleBar(true);
        setContentNonOwned(&shell_, true);
        onboarding_.setActionCallback([this](const ui::OnboardingActionEvent& event)
                                      { handleAction(event); });
        setResizeLimits(900, 640, 1600, 1200);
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
        shell_.setPage(&onboarding_, ui::OnboardingView::pageName);
    }

    void completeInspection(const setup::SetupReport& report,
                            bool startup,
                            const std::string& operationError)
    {
        viewModel_ = app::makeOnboardingViewModel(report);
        if (!operationError.empty())
            viewModel_.errorText = operationError;

        // Startup enters SYNTH only when both targets are patched and both folders are ready.
        if (startup && ui::deriveControls(viewModel_).continueEnabled)
            shell_.setPage(&editorPlaceholder_, "SYNTH");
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
                if (ui::deriveControls(viewModel_).continueEnabled)
                    shell_.setPage(&editorPlaceholder_, "SYNTH");
                break;
        }
    }

    juce::ApplicationProperties settings_;
    app::SetupService service_;
    ui::AppShell shell_;
    ui::OnboardingView onboarding_;
    EditorPlaceholder editorPlaceholder_;
    ui::OnboardingViewModel viewModel_;
    setup::SetupPaths paths_;
    std::unique_ptr<juce::FileChooser> folderChooser_;
    juce::ThreadPool threadPool_ { 1 };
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
