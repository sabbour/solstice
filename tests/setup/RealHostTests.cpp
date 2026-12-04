#include "Setup.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <iostream>
#include <string>

TEST_CASE("real ROLI backups patch to the compatibility hashes")
{
    namespace setup = solstice::setup;
    namespace win = solstice::win;

    const auto defaults = setup::defaultSetupPaths();
    REQUIRE(defaults.ok);

    wchar_t tempBase[MAX_PATH] {};
    REQUIRE(GetTempPathW(MAX_PATH, tempBase) != 0);
    const auto root = std::filesystem::path(tempBase) /
                      (L"solstice-setup-realhost-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(root);
    REQUIRE(std::filesystem::create_directories(root));

    setup::SetupPaths paths;
    paths.targets = {
        root / "ROLI Studio Player.exe",
        root / "ROLI Studio Player.vst3"
    };
    paths.userPresets = root / "presets";
    paths.soundpacks = root / "soundpacks";
    paths.journalDirectory = root / "journal";
    paths.journal = paths.journalDirectory / "pair-journal";

    for (std::size_t index = 0; index < paths.targets.size(); ++index) {
        const auto source = setup::backupPath(defaults.paths.targets[index]);
        CAPTURE(source);
        REQUIRE(CopyFileW(source.c_str(), paths.targets[index].c_str(), FALSE));
    }

    const auto result = setup::applyPair(paths, setup::kCompatibilityTable);
    REQUIRE(result.ok);
    for (std::size_t index = 0; index < paths.targets.size(); ++index) {
        const auto hash = win::sha256File(paths.targets[index]);
        REQUIRE(hash.status.ok);
        CHECK(hash.sha256 == setup::kCompatibilityTable[index].patchedHash);
        CHECK(std::filesystem::exists(setup::backupPath(paths.targets[index])));
        std::cout << setup::kCompatibilityTable[index].name << ": " << hash.sha256 << '\n';
    }
    std::filesystem::remove_all(root);
}
