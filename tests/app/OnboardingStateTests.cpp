#include "OnboardingState.h"
#include "PackInstaller.h"
#include "SetupService.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <type_traits>

namespace
{
namespace app = solstice::app;
namespace setup = solstice::setup;
namespace ui = solstice::ui;

bool removeTemporaryDirectory(const std::filesystem::path& root)
{
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        std::error_code error;
        std::filesystem::remove_all(root, error);
        if (!error)
            return true;
        if (attempt + 1 < 20)
            Sleep(50);
    }
    return false;
}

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

TEST_CASE("startup without ROLI enters SYNTH while ROLI patch eligibility stays false")
{
    auto missingRoli = report();
    missingRoli.targets[0].state = setup::TargetState::Missing;
    missingRoli.targets[1].state = setup::TargetState::Missing;
    missingRoli.folders[0].state = setup::FolderState::Missing;
    missingRoli.folders[1].state = setup::FolderState::Missing;
    missingRoli.pendingJournal = false;
    missingRoli.journalState = setup::PairJournalState::Missing;
    const auto viewModel = app::makeOnboardingViewModel(missingRoli);

    CHECK(app::startupRoute(setup::PairJournalState::Missing)
          == app::StartupRoute::Synth);
    CHECK_FALSE(app::canEnterEditor(viewModel));
}

TEST_CASE("an interrupted pair journal opens recovery before the editor")
{
    auto interrupted = report();
    interrupted.pendingJournal = true;
    interrupted.journalState = setup::PairJournalState::Present;

    CHECK(app::startupRoute(setup::PairJournalState::Present)
          == app::StartupRoute::Recovery);
    CHECK_FALSE(app::canEnterEditor(app::makeOnboardingViewModel(interrupted)));
}

TEST_CASE("a journal check error blocks startup")
{
    CHECK(app::startupRoute(setup::PairJournalState::Error)
          == app::StartupRoute::Error);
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
TEST_CASE("patched targets that a host has loaded show patched and allow Continue")
{
    const auto root = std::filesystem::temp_directory_path()
        / ("solstice-onboarding-in-use-" + std::to_string(GetCurrentProcessId()));
    removeTemporaryDirectory(root);
    setup::SetupPaths paths;
    paths.targets = { root / "player.exe", root / "player.vst3" };
    paths.userPresets = root / "presets";
    paths.soundpacks = root / "soundpacks";
    paths.journalDirectory = root / "journal";
    paths.journal = paths.journalDirectory / "pair-journal";
    std::filesystem::create_directories(paths.userPresets);
    std::filesystem::create_directories(paths.soundpacks);
    // A copy of this test executable is a real image that the loader can map.
    std::wstring module(MAX_PATH, L'\0');
    module.resize(GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size())));
    REQUIRE_FALSE(module.empty());
    for (const auto& target : paths.targets)
        REQUIRE(CopyFileW(module.c_str(), target.c_str(), FALSE));
    const auto hash = solstice::win::sha256File(paths.targets[0]).sha256;
    REQUIRE_FALSE(hash.empty());
    setup::CompatibilityTable table {};
    table[0] = { "EXE", "original exe", hash, {}, 0 };
    table[1] = { "VST3", "original vst3", hash, {}, 0 };

    // A running EXE and a host that loads the VST3 map the image and keep no file handle.
    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)>
        exe(LoadLibraryExW(paths.targets[0].c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES), &FreeLibrary);
    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)>
        vst3(LoadLibraryExW(paths.targets[1].c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES), &FreeLibrary);
    REQUIRE(exe);
    REQUIRE(vst3);
    const auto viewModel = app::makeOnboardingViewModel(setup::inspect(paths, table));
    exe.reset();
    vst3.reset();

    CHECK(viewModel.exeTarget.state == ui::TargetState::Patched);
    CHECK(viewModel.vst3Target.state == ui::TargetState::Patched);
    CHECK(app::canEnterEditor(viewModel));
    CHECK(removeTemporaryDirectory(root));
}

TEST_CASE("an unreadable target maps to its own state and blocks Continue")
{
    auto source = report();
    source.targets[0].state = setup::TargetState::Patched;
    source.targets[1].state = setup::TargetState::Unreadable;
    source.targets[1].backup = setup::BackupState::ValidOriginal;
    source.folders[1].state = setup::FolderState::Ready;
    source.pendingJournal = false;

    const auto viewModel = app::makeOnboardingViewModel(source);
    CHECK(viewModel.vst3Target.state == ui::TargetState::Unreadable);
    CHECK_FALSE(app::canEnterEditor(viewModel));
    const auto badges = app::makePatchBadges(viewModel);
    CHECK(badges[1].text == "VST3 1.4.1 unreadable");
}

TEST_CASE("the in-use message names the processes that hold a target")
{
    CHECK(app::busyMessage({}) == "A ROLI Studio Player file is in use. Close the app that uses it and retry.");
    CHECK(app::busyMessage({ "Ableton Live 12", "Ableton Live 12" })
          == "Ableton Live 12 uses a ROLI Studio Player file. Close Ableton Live 12 and retry.");
    CHECK(app::busyMessage({ "ROLI Studio Player", "REAPER" })
          == "These apps use ROLI Studio Player files: ROLI Studio Player, REAPER. Close them and retry.");
}