#include "OnboardingState.h"
#include "PackInstaller.h"

#include <doctest/doctest.h>

namespace
{
namespace app = solstice::app;
namespace setup = solstice::setup;
namespace ui = solstice::ui;

setup::SetupReport report()
{
    setup::SetupReport result;
    result.ok = true;
    result.targets[0] = {
        "C:\\Program Files\\ROLI\\ROLI Studio Player\\ROLI Studio Player.exe",
        {},
        setup::TargetState::Patched,
        setup::BackupState::ValidOriginal,
        "ABCDEF1234567890"
    };
    result.targets[1] = {
        "C:\\Program Files\\Common Files\\VST3\\ROLI Studio Player.vst3\\Contents"
        "\\x86_64-win\\ROLI Studio Player.vst3",
        {},
        setup::TargetState::Original,
        setup::BackupState::None,
        "0123456789ABCDEF"
    };
    result.folders[0] = {
        "C:\\Users\\Solstice\\Documents\\ROLI\\Equator2\\Presets",
        setup::FolderState::Ready
    };
    result.folders[1] = {
        "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks",
        setup::FolderState::Missing
    };
    result.pendingJournal = true;
    return result;
}
} // namespace

TEST_CASE("setup report maps to onboarding rows")
{
    const auto result = app::makeOnboardingViewModel(report());

    CHECK(result.exeTarget.label == "ROLI Studio Player.exe");
    CHECK(result.exeTarget.path
          == "C:\\Program Files\\ROLI\\ROLI Studio Player");
    CHECK(result.exeTarget.version == "1.4.1");
    CHECK(result.exeTarget.state == ui::TargetState::Patched);
    CHECK(result.exeTarget.backupState == ui::BackupState::ValidOriginal);
    CHECK(result.exeTarget.shortHash == "ABCDEF12");

    CHECK(result.vst3Target.state == ui::TargetState::Original);
    CHECK(result.vst3Target.backupState == ui::BackupState::None);
    CHECK(result.vst3Target.shortHash == "01234567");

    CHECK(result.folders[0].label == "Soundpacks");
    CHECK(result.folders[0].path
          == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(result.folders[0].state == ui::FolderState::Missing);
    // Solstice resolves the Soundpacks root, so only the preset folder offers Change.
    CHECK_FALSE(result.folders[0].canChange);
    CHECK(result.folders[1].label == "Equator2 presets");
    CHECK(result.folders[1].state == ui::FolderState::Ready);
    CHECK(result.folders[1].canChange);
    CHECK(result.pendingRecovery);
}

TEST_CASE("setup report maps failure and folder states")
{
    auto source = report();
    source.ok = false;
    source.message = "Solstice did not inspect the files.";
    source.targets[0].state = setup::TargetState::Busy;
    source.targets[1].state = setup::TargetState::Unsupported;
    source.targets[1].backup = setup::BackupState::Mismatch;
    source.folders[0].state = setup::FolderState::ReparsePoint;
    source.folders[1].state = setup::FolderState::Unreadable;

    const auto result = app::makeOnboardingViewModel(source);
    CHECK(result.errorText == source.message);
    CHECK(result.exeTarget.state == ui::TargetState::Busy);
    CHECK(result.vst3Target.state == ui::TargetState::Unsupported);
    CHECK(result.vst3Target.backupState == ui::BackupState::Mismatch);
    CHECK(result.folders[0].state == ui::FolderState::Invalid);
    CHECK(result.folders[1].state == ui::FolderState::Invalid);
}

TEST_CASE("setup report maps to the INSTALL patch badges and Soundpacks root error")
{
    auto result = app::makeOnboardingViewModel(report());
    const auto badges = app::makePatchBadges(result);
    REQUIRE(badges.size() == 2);
    CHECK(badges[0].text == "Studio Player EXE 1.4.1 patched");
    CHECK(badges[0].tone == ui::StatusTone::Success);
    CHECK(badges[1].text == "VST3 1.4.1 not patched");
    CHECK(badges[1].tone == ui::StatusTone::Warning);

    CHECK_FALSE(app::soundpackRootError(result).empty());
    result.folders[0].state = ui::FolderState::Ready;
    CHECK(app::soundpackRootError(result).empty());
}
TEST_CASE("startup paths keep the resolved Soundpacks root and use the saved preset folder")
{
    setup::SetupPaths resolved;
    resolved.userPresets = "C:\\Users\\Solstice\\Documents\\ROLI\\Equator2\\Presets";
    resolved.soundpacks = "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks";
    juce::PropertySet settings;
    settings.setValue("setup.userPresets", "D:\\Presets");
    // An older version saved this value. Solstice must not install there.
    settings.setValue("setup.soundpacks", "D:\\Old Soundpacks");

    const auto paths = app::applyStoredFolders(resolved, settings);
    CHECK(paths.userPresets == std::filesystem::path("D:\\Presets"));
    CHECK(paths.soundpacks == resolved.soundpacks);
    CHECK(solstice::soundpacks::installPaths(paths.soundpacks).installRoot == resolved.soundpacks);
    CHECK(app::applyStoredFolders(resolved, juce::PropertySet {}).userPresets == resolved.userPresets);
}