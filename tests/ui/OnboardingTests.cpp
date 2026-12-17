#include <doctest/doctest.h>

#include "panels/OnboardingControls.h"
#include "panels/OnboardingView.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <array>
#include <optional>
#include <vector>

namespace
{
using namespace solstice::ui;

OnboardingViewModel readyViewModel()
{
    return {
        { "ROLI Studio Player.exe",
          "C:\\Program Files\\ROLI\\ROLI Studio Player\\",
          "1.4.1",
          TargetState::Patched,
          "a1b2c3d4",
          BackupState::ValidOriginal },
        { "ROLI Studio Player.vst3",
          "C:\\Program Files\\Common Files\\VST3\\ROLI Studio Player.vst3\\",
          "1.4.1",
          TargetState::Patched,
          "e5f6a7b8",
          BackupState::ValidOriginal },
        { { { "Soundpacks", "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks", FolderState::Ready },
            { "Equator2 presets", "C:\\Users\\you\\Documents\\ROLI\\Equator2\\Presets", FolderState::Ready, true } } },
        false,
        false,
        0.0,
        {},
        {}
    };
}

OnboardingViewModel originalViewModel()
{
    auto viewModel = readyViewModel();
    viewModel.exeTarget.state = TargetState::Original;
    viewModel.vst3Target.state = TargetState::Original;
    return viewModel;
}

juce::Component* findById(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            return child;

        if (auto* match = findById(*child, id))
            return match;
    }

    return nullptr;
}

juce::Button& buttonWithId(juce::Component& parent, const juce::String& id)
{
    auto* button = dynamic_cast<juce::Button*>(findById(parent, id));
    REQUIRE(button != nullptr);
    return *button;
}
} // namespace

TEST_CASE("Onboarding return stays available without a complete ROLI setup")
{
    auto viewModel = readyViewModel();
    auto controls = deriveControls(viewModel);

    CHECK(controls.continueEnabled);
    CHECK(controls.continueHint.empty());
    CHECK_FALSE(controls.patchEnabled);
    REQUIRE(controls.primaryAction.has_value());
    CHECK(*controls.primaryAction == OnboardingAction::Continue);

    viewModel.folders[1].state = FolderState::Missing;
    controls = deriveControls(viewModel);
    CHECK(controls.continueEnabled);
    CHECK(controls.continueHint.empty());
    CHECK(controls.createFoldersShown);
    CHECK(controls.createFoldersEnabled);
    REQUIRE(controls.primaryAction.has_value());
    CHECK(*controls.primaryAction == OnboardingAction::CreateFolders);

    viewModel = readyViewModel();
    viewModel.folders[0].state = FolderState::Invalid;
    CHECK(deriveControls(viewModel).continueEnabled);
}

TEST_CASE("Onboarding controls enable patch for one original target")
{
    auto viewModel = readyViewModel();
    viewModel.exeTarget.state = TargetState::Original;
    const auto controls = deriveControls(viewModel);

    CHECK(controls.patchEnabled);
    CHECK(controls.continueEnabled);
    CHECK(controls.continueHint.empty());
    REQUIRE(controls.primaryAction.has_value());
    CHECK(*controls.primaryAction == OnboardingAction::PatchPair);
}

TEST_CASE("Onboarding controls block patch for invalid target states")
{
    const std::array states { TargetState::Missing, TargetState::Unsupported, TargetState::Busy, TargetState::Unreadable };

    for (const auto state : states)
    {
        CAPTURE(state);

        auto exeViewModel = readyViewModel();
        exeViewModel.exeTarget.state = TargetState::Original;
        exeViewModel.vst3Target.state = state;
        CHECK_FALSE(deriveControls(exeViewModel).patchEnabled);

        auto vst3ViewModel = readyViewModel();
        vst3ViewModel.vst3Target.state = TargetState::Original;
        vst3ViewModel.exeTarget.state = state;
        CHECK_FALSE(deriveControls(vst3ViewModel).patchEnabled);
    }
}

TEST_CASE("Onboarding controls require trusted backups before patch")
{
    auto viewModel = readyViewModel();
    viewModel.exeTarget.state = TargetState::Original;
    viewModel.exeTarget.backupState = BackupState::Mismatch;
    CHECK_FALSE(deriveControls(viewModel).patchEnabled);

    viewModel.exeTarget.backupState = BackupState::None;
    viewModel.vst3Target.backupState = BackupState::Mismatch;
    CHECK_FALSE(deriveControls(viewModel).patchEnabled);
}

TEST_CASE("Onboarding controls prioritize pending recovery")
{
    auto viewModel = originalViewModel();
    viewModel.pendingRecovery = true;
    auto controls = deriveControls(viewModel);

    CHECK(controls.recoverShown);
    CHECK(controls.recoverEnabled);
    CHECK_FALSE(controls.patchEnabled);
    CHECK_FALSE(controls.continueEnabled);
    CHECK(controls.continueHint == "Available after recovery is complete.");
    REQUIRE(controls.primaryAction.has_value());
    CHECK(*controls.primaryAction == OnboardingAction::RecoverPair);

    viewModel.busy = true;
    controls = deriveControls(viewModel);
    CHECK(controls.recoverShown);
    CHECK_FALSE(controls.recoverEnabled);
    CHECK_FALSE(controls.primaryAction.has_value());
}

TEST_CASE("A failed pair journal check blocks patch, recovery, and editor return")
{
    auto viewModel = originalViewModel();
    viewModel.journalCheckFailed = true;
    const auto controls = deriveControls(viewModel);

    CHECK(controls.retryShown);
    CHECK(controls.retryEnabled);
    CHECK_FALSE(controls.patchEnabled);
    CHECK_FALSE(controls.continueEnabled);
    CHECK(controls.continueHint == "Check the setup recovery journal before returning.");
    REQUIRE(controls.primaryAction.has_value());
    CHECK(*controls.primaryAction == OnboardingAction::RetryInspection);
}

TEST_CASE("Onboarding controls disable actions while busy")
{
    auto viewModel = originalViewModel();
    viewModel.folders[0].state = FolderState::Missing;
    viewModel.busy = true;
    const auto controls = deriveControls(viewModel);

    CHECK_FALSE(controls.patchEnabled);
    CHECK_FALSE(controls.recoverEnabled);
    CHECK_FALSE(controls.changeFolderEnabled);
    CHECK(controls.createFoldersShown);
    CHECK_FALSE(controls.createFoldersEnabled);
    CHECK_FALSE(controls.continueEnabled);
    CHECK_FALSE(controls.primaryAction.has_value());
}

TEST_CASE("Onboarding target status shows the version and state")
{
    auto target = originalViewModel().exeTarget;
    auto status = presentTarget(target);
    CHECK(status.label == "Version 1.4.1 \xC2\xB7 original \xC2\xB7 ready to patch");
    CHECK(status.tone == StatusTone::Warning);

    target.backupState = BackupState::Mismatch;
    status = presentTarget(target);
    CHECK(status.label == "Version 1.4.1 \xC2\xB7 original \xC2\xB7 backup does not match");
    CHECK(status.tone == StatusTone::Error);

    target = readyViewModel().exeTarget;
    CHECK(presentTarget(target).label == "Version 1.4.1 \xC2\xB7 patched");
    CHECK(presentTarget(target).tone == StatusTone::Success);

    target.version.clear();
    target.state = TargetState::Unsupported;
    CHECK(presentTarget(target).label == "Not supported");
    target.state = TargetState::Missing;
    CHECK(presentTarget(target).label == "Not found");

    // Closing another app cannot fix an ACL that denies the read, so the row does not ask for it.
    target = readyViewModel().exeTarget;
    target.state = TargetState::Unreadable;
    CHECK(presentTarget(target).label == "Version 1.4.1 \xC2\xB7 cannot read \xC2\xB7 check the file permissions");
    CHECK(presentTarget(target).tone == StatusTone::Error);
}

TEST_CASE("Onboarding page emits typed actions")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    OnboardingView view;
    std::optional<OnboardingActionEvent> emitted;
    view.setActionCallback([&emitted](const OnboardingActionEvent& event) { emitted = event; });
    view.setViewModel(originalViewModel());

    auto& patchButton = buttonWithId(view, "Patch (administrator needed)");
    CHECK(patchButton.getButtonText() == "Patch (administrator needed)");
    REQUIRE(patchButton.isEnabled());
    patchButton.onClick();
    REQUIRE(emitted.has_value());
    CHECK(emitted->action == OnboardingAction::PatchPair);

    auto& changeButton = buttonWithId(view, "changeFolder1");
    CHECK(changeButton.getTitle() == "Change Equator2 presets folder");
    REQUIRE(changeButton.isEnabled());
    changeButton.onClick();
    REQUIRE(emitted.has_value());
    CHECK(emitted->action == OnboardingAction::ChangeFolder);
    CHECK(emitted->folderIndex == 1);

    auto& returnButton = buttonWithId(view, "Return to Editor");
    REQUIRE(returnButton.isEnabled());
    returnButton.onClick();
    REQUIRE(emitted.has_value());
    CHECK(emitted->action == OnboardingAction::Continue);
}

TEST_CASE("Onboarding offers Change for presets and Create for a missing Soundpacks root")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    OnboardingView view;
    std::vector<OnboardingActionEvent> emitted;
    view.setActionCallback([&emitted](const OnboardingActionEvent& event) { emitted.push_back(event); });
    auto viewModel = originalViewModel();
    viewModel.folders[0].state = FolderState::Missing;
    view.setViewModel(viewModel);

    // The Soundpacks row shows the resolved root as read-only text and emits no Change.
    auto& soundpacksChange = buttonWithId(view, "changeFolder0");
    CHECK_FALSE(soundpacksChange.isVisible());
    CHECK_FALSE(soundpacksChange.isEnabled());
    soundpacksChange.onClick();
    CHECK(emitted.empty());

    auto& presetsChange = buttonWithId(view, "changeFolder1");
    CHECK(presetsChange.isVisible());
    REQUIRE(presetsChange.isEnabled());
    presetsChange.onClick();
    REQUIRE(emitted.size() == 1);
    CHECK(emitted[0].action == OnboardingAction::ChangeFolder);
    CHECK(emitted[0].folderIndex == 1);

    auto& create = buttonWithId(view, "Create Folders");
    CHECK(create.isVisible());
    REQUIRE(create.isEnabled());
    create.onClick();
    REQUIRE(emitted.size() == 2);
    CHECK(emitted[1].action == OnboardingAction::CreateFolders);

    // A ready root hides Create, and the Soundpacks row still has no Change.
    view.setViewModel(originalViewModel());
    CHECK_FALSE(create.isVisible());
    CHECK_FALSE(soundpacksChange.isVisible());
}
TEST_CASE("Theme fonts use the embedded Red Hat Display face for each type role")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    struct Expected
    {
        const char* name;
        const tokens::TypeRole& role;
        const char* style;
    };

    const std::array roles {
        Expected { "wordmark", tokens::type::wordmark, "Bold" },
        Expected { "pageName", tokens::type::pageName, "Regular" },
        Expected { "pageTitle", tokens::type::pageTitle, "SemiBold" },
        Expected { "pageSubtitle", tokens::type::pageSubtitle, "Regular" },
        Expected { "sectionTitle", tokens::type::sectionTitle, "SemiBold" },
        Expected { "itemTitle", tokens::type::itemTitle, "Medium" },
        Expected { "controlLabel", tokens::type::controlLabel, "Medium" },
        Expected { "controlValue", tokens::type::controlValue, "Medium" },
        Expected { "detail", tokens::type::detail, "Regular" },
        Expected { "caption", tokens::type::caption, "Regular" },
        Expected { "status", tokens::type::status, "SemiBold" },
        Expected { "button", tokens::type::button, "Medium" },
        Expected { "compactButton", tokens::type::compactButton, "Medium" },
    };

    for (const auto& expected : roles)
    {
        CAPTURE(expected.name);
        const auto face = font(expected.role).getTypefacePtr();
        REQUIRE(face != nullptr);
        CHECK(face->getName() == "Red Hat Display");
        CHECK(face->getStyle() == expected.style);
    }
}

TEST_CASE("Onboarding page renders inside the app shell into the build directory")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    OnboardingView view;
    shell.setPage(&view, OnboardingView::pageName);

    const auto outputDirectory =
        juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();

    auto busy = originalViewModel();
    busy.busy = true;
    busy.progress = 0.4;
    busy.progressText = "Patching ROLI Studio Player.exe";
    auto recovery = originalViewModel();
    recovery.pendingRecovery = true;
    auto failed = originalViewModel();
    failed.errorText = "Windows did not give Administrator approval. The files did not change.";
    failed.vst3Target.state = TargetState::Busy;
    failed.folders[1].state = FolderState::Missing;

    struct Render
    {
        const char* name;
        OnboardingViewModel viewModel;
        int width;
        int height;
        float scale;
    };

    const std::array renders {
        Render { "onboarding-1536x1024.png", originalViewModel(), 1024, 683, 1.5f },
        Render { "onboarding-ready-1536x1024.png", readyViewModel(), 1024, 683, 1.5f },
        Render { "onboarding-1152x768.png", originalViewModel(), 1152, 768, 1.0f },
        Render { "onboarding-900x640.png", originalViewModel(), 900, 640, 1.0f },
        Render { "onboarding-busy-1536x1024.png", busy, 1024, 683, 1.5f },
        Render { "onboarding-recovery-1536x1024.png", recovery, 1024, 683, 1.5f },
        Render { "onboarding-error-1536x1024.png", failed, 1024, 683, 1.5f },
    };

    for (const auto& render : renders)
    {
        CAPTURE(render.name);
        view.setViewModel(render.viewModel);
        shell.setSize(render.width, render.height);
        CHECK(view.getBounds() == shell.pageBounds());

        auto& continueButton = buttonWithId(view, "Return to Editor");
        CHECK(continueButton.isEnabled() == deriveControls(render.viewModel).continueEnabled);
        CHECK(view.getLocalBounds().contains(continueButton.getBoundsInParent()));

        const auto image = shell.createComponentSnapshot(shell.getLocalBounds(), true, render.scale);
        REQUIRE_FALSE(image.isNull());

        const auto output = outputDirectory.getChildFile(render.name);
        output.deleteFile();
        juce::FileOutputStream stream(output);
        REQUIRE(stream.openedOk());
        juce::PNGImageFormat format;
        REQUIRE(format.writeImageToStream(image, stream));
    }
}
