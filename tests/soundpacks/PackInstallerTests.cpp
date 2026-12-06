#include "PackInstaller.h"
#include "Win.h"

#include <Windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using solstice::soundpacks::CollisionPolicy;
using solstice::soundpacks::FrozenFile;
using solstice::soundpacks::FrozenPackPlan;
using solstice::soundpacks::InstallFault;
using solstice::soundpacks::InstallSnapshot;
using solstice::soundpacks::PackResult;
using solstice::soundpacks::PackStatus;
using solstice::soundpacks::ReplacementApproval;
using solstice::soundpacks::SoundpackInstallPaths;

struct TestDirectory {
    std::filesystem::path path = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "build"
        / "soundpack-install-tests"
        / std::to_string(GetTickCount64()) / std::to_string(GetCurrentThreadId());

    TestDirectory() { std::filesystem::create_directories(path); }
    ~TestDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> bytes(std::string_view text)
{
    std::vector<std::byte> result(text.size());
    for (std::size_t index = 0; index < text.size(); ++index)
        result[index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
    return result;
}

void write(const std::filesystem::path& file, std::string_view text)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    REQUIRE(output.good());
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(output.good());
}

std::string read(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    REQUIRE(input.good());
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

std::string digest(const std::filesystem::path& root, std::string_view text)
{
    const auto source = root / "digests" /
        (std::to_string(GetTickCount64()) + "-" + std::to_string(reinterpret_cast<std::uintptr_t>(&text)));
    write(source, text);
    const auto result = solstice::win::sha256File(source);
    REQUIRE(result.status.ok);
    return result.sha256;
}

FrozenFile generatedFile(const std::filesystem::path& root,
                         std::filesystem::path relative, std::string content)
{
    return {
        relative.generic_u8string(),
        digest(root, content),
        bytes(content),
        {}
    };
}

SoundpackInstallPaths paths(const TestDirectory& test)
{
    return solstice::soundpacks::installPaths(test.path / "ROLI" / "Soundpacks");
}

FrozenPackPlan newPlan(const SoundpackInstallPaths& install,
                       const TestDirectory& test, std::string workspace,
                       std::filesystem::path target, std::string content)
{
    FrozenPackPlan plan;
    plan.workspaceId = std::move(workspace);
    plan.revision = 4;
    plan.files = {
        generatedFile(test.path, "Pack.manifest", std::string("manifest-") + content),
        generatedFile(test.path, "Equator2/Presets/MPE/Lead.equatorpreset", content)
    };
    plan.relativeTargetPath = std::move(target);
    (void)install;
    return plan;
}

FrozenPackPlan replacementPlan(const SoundpackInstallPaths& install,
                               const TestDirectory& test,
                               std::string workspace, std::string content,
                               std::string backupName)
{
    auto plan = newPlan(install, test, std::move(workspace), "Old Pack", std::move(content));
    plan.collisionPolicy = CollisionPolicy::Replace;
    const auto identity = solstice::soundpacks::inspectTreeIdentity(
        install.installRoot / plan.relativeTargetPath);
    REQUIRE(identity.ok);
    REQUIRE(identity.identity.has_value());
    plan.expectedTargetIdentity = identity.identity;
    plan.plannedBackupPath = install.holdingRoot / "backups" / std::move(backupName);
    return plan;
}

void approve(InstallSnapshot& snapshot, const FrozenPackPlan& plan)
{
    REQUIRE(plan.expectedTargetIdentity.has_value());
    snapshot.replacementApprovals.push_back({
        plan.workspaceId,
        plan.revision,
        *plan.expectedTargetIdentity,
        true
    });
}

std::map<std::filesystem::path, std::string> tree(const std::filesystem::path& root)
{
    std::map<std::filesystem::path, std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
        if (entry.is_regular_file())
            files[std::filesystem::relative(entry.path(), root)] = read(entry.path());
    }
    return files;
}

std::vector<std::filesystem::path> journals(const SoundpackInstallPaths& paths)
{
    std::vector<std::filesystem::path> found;
    const auto directory = paths.holdingRoot / "journals";
    if (!std::filesystem::exists(directory))
        return found;
    for (const auto& entry : std::filesystem::directory_iterator(directory))
        if (entry.path().extension() == ".journal")
            found.push_back(entry.path());
    return found;
}

std::map<std::filesystem::path, std::string> expectedNewTree(std::string content)
{
    return {
        { "Pack.manifest", "manifest-" + content },
        { std::filesystem::path("Equator2") / "Presets" / "MPE" / "Lead.equatorpreset",
          std::move(content) }
    };
}

std::vector<PackResult> install(const SoundpackInstallPaths& paths, InstallSnapshot snapshot,
                                const solstice::soundpacks::InstallFaultHook& hook = {})
{
    auto results = solstice::soundpacks::installSoundpacks(paths, std::move(snapshot), hook);
    REQUIRE(results.size() == 1);
    return results;
}

void oldPack(const SoundpackInstallPaths& paths)
{
    write(paths.installRoot / "Old Pack" / "Pack.manifest", "old-manifest");
    write(paths.installRoot / "Old Pack" / "Equator2" / "Presets" / "MPE" / "Old.equatorpreset",
          "old-preset");
}

bool setDirectoryAcl(const std::filesystem::path& directory, const wchar_t* sddl)
{
    PSECURITY_DESCRIPTOR security = nullptr;
    ULONG length = 0;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl, SDDL_REVISION_1, &security, &length))
        return false;
    PACL acl = nullptr;
    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    DWORD result = ERROR_INVALID_SECURITY_DESCR;
    if (GetSecurityDescriptorDacl(security, &present, &acl, &defaulted))
        result = SetNamedSecurityInfoW(const_cast<LPWSTR>(directory.c_str()),
            SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            nullptr, nullptr, acl, nullptr);
    LocalFree(security);
    return result == ERROR_SUCCESS;
}

} // namespace

TEST_CASE("Soundpack install publishes a complete frozen tree")
{
    TestDirectory test;
    const auto install = paths(test);
    auto plan = newPlan(install, test, "new-pack", "New Pack", "new-preset");
    auto results = installSoundpacks(
        install, InstallSnapshot { { std::move(plan) }, {}, {} });
    REQUIRE(results.size() == 1);
    const auto failure = results[0].details.empty()
        ? std::string("no detail")
        : results[0].details[0].code + ": " + results[0].details[0].message;
    CHECK_MESSAGE(results[0].status == PackStatus::Installed, failure);
    CHECK(read(install.installRoot / "New Pack" / "Pack.manifest") == "manifest-new-preset");
    CHECK(read(install.installRoot / "New Pack" / "Equator2" / "Presets" / "MPE"
               / "Lead.equatorpreset") == "new-preset");
    CHECK(journals(install).empty());
}

TEST_CASE("Soundpack replacement recovers before and after every destructive move")
{
    const std::array<InstallFault, 4> faults {
        InstallFault::BeforeBackupMove,
        InstallFault::AfterBackupMove,
        InstallFault::BeforePublishMove,
        InstallFault::AfterPublishMove
    };
    for (const auto fault : faults) {
        TestDirectory test;
        const auto install = paths(test);
        oldPack(install);
        const auto original = tree(install.installRoot / "Old Pack");
        auto plan = replacementPlan(
            install, test, "replace", "new-preset", "Old Pack backup");
        InstallSnapshot snapshot;
        snapshot.plans.push_back(std::move(plan));
        approve(snapshot, snapshot.plans.front());
        const auto stopped = installSoundpacks(install, snapshot,
            [fault](InstallFault current) { return current == fault; });
        REQUIRE(stopped.size() == 1);
        CHECK(stopped[0].status == PackStatus::StageError);

        const auto recovered = recoverSoundpacks(install);
        REQUIRE(recovered.size() == 1);
        if (fault == InstallFault::AfterPublishMove) {
            CHECK(recovered[0].status == PackStatus::Installed);
            CHECK(tree(install.installRoot / "Old Pack") ==
                  expectedNewTree("new-preset"));
            CHECK(tree(install.holdingRoot / "backups" / "Old Pack backup") == original);
        } else {
            CHECK(recovered[0].status == PackStatus::RolledBack);
            CHECK(tree(install.installRoot / "Old Pack") == original);
        }
        CHECK(journals(install).empty());
        CHECK(recoverSoundpacks(install).empty());
    }
}

TEST_CASE("New Soundpack publication recovers before and after its move")
{
    for (const auto fault : {
             InstallFault::BeforePublishMove,
             InstallFault::AfterPublishMove
         }) {
        TestDirectory test;
        const auto install = paths(test);
        auto plan = newPlan(install, test, "publish-new", "New Pack", "new-data");
        const auto stopped = installSoundpacks(
            install, InstallSnapshot { { plan }, {}, {} },
            [fault](InstallFault current) { return current == fault; });
        REQUIRE(stopped.size() == 1);
        CHECK(stopped.front().status == PackStatus::StageError);

        const auto recovered = recoverSoundpacks(install);
        REQUIRE(recovered.size() == 1);
        if (fault == InstallFault::BeforePublishMove) {
            CHECK(recovered.front().status == PackStatus::StageError);
            CHECK(!std::filesystem::exists(install.installRoot / "New Pack"));
        } else {
            CHECK(recovered.front().status == PackStatus::Installed);
            CHECK(tree(install.installRoot / "New Pack") ==
                  expectedNewTree("new-data"));
        }
        CHECK(journals(install).empty());
    }
}

TEST_CASE("Soundpack cleanup resumes after a partial tombstone delete")
{
    enum class State { BackupIntent, RestoreIntent, NewPublishIntent };
    for (const auto state : { State::BackupIntent, State::RestoreIntent,
                              State::NewPublishIntent }) {
        TestDirectory test;
        const auto install = paths(test);
        InstallSnapshot snapshot;
        if (state == State::NewPublishIntent) {
            auto plan = newPlan(install, test, "cleanup-new", "New Pack", "new-data");
            snapshot.plans.push_back(std::move(plan));
            installSoundpacks(install, snapshot,
                [](InstallFault fault) { return fault == InstallFault::BeforePublishMove; });
        } else {
            oldPack(install);
            auto plan = replacementPlan(
                install, test, "cleanup-old", "new-preset", "Old Pack cleanup");
            snapshot.plans.push_back(std::move(plan));
            approve(snapshot, snapshot.plans.front());
            installSoundpacks(install, snapshot,
                [state](InstallFault fault) {
                    return state == State::BackupIntent
                        ? fault == InstallFault::BeforeBackupMove
                        : fault == InstallFault::AfterBackupMove;
                });
        }

        const auto interrupted = recoverSoundpacks(install,
            [](InstallFault fault) {
                return fault == InstallFault::AfterStageCleanupMove;
            });
        REQUIRE(interrupted.size() == 1);
        CHECK(interrupted.front().status == PackStatus::RecoveryRequired);
        REQUIRE(journals(install).size() == 1);

        std::filesystem::path tombstone;
        for (const auto& entry :
             std::filesystem::directory_iterator(install.holdingRoot / "stages"))
            if (entry.path().extension() == ".cleanup")
                tombstone = entry.path();
        REQUIRE(!tombstone.empty());
        for (const auto& entry : std::filesystem::recursive_directory_iterator(tombstone)) {
            if (entry.is_regular_file()) {
                std::filesystem::remove(entry.path());
                break;
            }
        }

        const auto recovered = recoverSoundpacks(install);
        REQUIRE(recovered.size() == 1);
        CHECK(recovered.front().status ==
              (state == State::NewPublishIntent
                   ? PackStatus::StageError
                   : PackStatus::RolledBack));
        CHECK(journals(install).empty());
        CHECK(recoverSoundpacks(install).empty());
    }
}

TEST_CASE("Soundpack restore recovery can stop twice and resume")
{
    TestDirectory test;
    const auto install = paths(test);
    oldPack(install);
    const auto original = tree(install.installRoot / "Old Pack");
    auto plan = replacementPlan(install, test, "twice", "new-preset", "Old Pack twice");
    InstallSnapshot snapshot;
    snapshot.plans.push_back(std::move(plan));
    approve(snapshot, snapshot.plans.front());
    installSoundpacks(install, snapshot,
        [](InstallFault fault) { return fault == InstallFault::AfterBackupMove; });

    auto first = recoverSoundpacks(install,
        [](InstallFault fault) { return fault == InstallFault::BeforeRestoreMove; });
    REQUIRE(first.size() == 1);
    CHECK(first[0].status == PackStatus::RecoveryRequired);

    auto second = recoverSoundpacks(install,
        [](InstallFault fault) { return fault == InstallFault::AfterRestoreMove; });
    REQUIRE(second.size() == 1);
    CHECK(second[0].status == PackStatus::RecoveryRequired);
    CHECK(tree(install.installRoot / "Old Pack") == original);

    auto third = recoverSoundpacks(install);
    REQUIRE(third.size() == 1);
    CHECK(third[0].status == PackStatus::RolledBack);
    CHECK(tree(install.installRoot / "Old Pack") == original);
}

TEST_CASE("Soundpack validation rejects aliases changes and backup collisions")
{
    TestDirectory test;
    const auto install = paths(test);

    auto alias = newPlan(install, test, "alias", "Safe Pack", "data");
    alias.files.front().relativePath = "folder/../Pack.manifest";
    auto aliasResult = installSoundpacks(install, InstallSnapshot { { alias }, {}, {} });
    REQUIRE(aliasResult.size() == 1);
    CHECK(aliasResult.front().status == PackStatus::InvalidInput);

    auto caseAlias = newPlan(install, test, "case-alias", "Case Pack", "case-data");
    caseAlias.files.push_back(generatedFile(
        test.path, "equator2/Presets/MPE/Other.equatorpreset", "other"));
    auto caseAliasResult = installSoundpacks(
        install, InstallSnapshot { { caseAlias }, {}, {} });
    REQUIRE(caseAliasResult.size() == 1);
    CHECK(caseAliasResult.front().status == PackStatus::InvalidInput);

    auto unicodeAlias = newPlan(
        install, test, "unicode-alias", "Unicode Pack", "unicode-data");
    unicodeAlias.files.push_back(generatedFile(
        test.path, L"Presets/\u00C9t\u00E9.equatorpreset", "first"));
    unicodeAlias.files.push_back(generatedFile(
        test.path, L"Presets/\u00E9t\u00E9.equatorpreset", "second"));
    auto unicodeResult = installSoundpacks(
        install, InstallSnapshot { { unicodeAlias }, {}, {} });
    REQUIRE(unicodeResult.size() == 1);
    CHECK(unicodeResult.front().status == PackStatus::InvalidInput);

    oldPack(install);
    auto changed = replacementPlan(
        install, test, "changed", "new-preset", "Changed backup");
    write(install.installRoot / "Old Pack" / "extra", "changed");
    InstallSnapshot changedSnapshot;
    changedSnapshot.plans.push_back(changed);
    approve(changedSnapshot, changed);
    auto changedResult = installSoundpacks(install, changedSnapshot);
    REQUIRE(changedResult.size() == 1);
    CHECK(changedResult.front().status == PackStatus::PreviewChanged);

    std::filesystem::remove(install.installRoot / "Old Pack" / "extra");
    auto collision = replacementPlan(
        install, test, "collision", "new-preset", "Existing backup");
    std::filesystem::create_directories(collision.plannedBackupPath->parent_path());
    std::filesystem::create_directories(*collision.plannedBackupPath);
    InstallSnapshot collisionSnapshot;
    collisionSnapshot.plans.push_back(collision);
    approve(collisionSnapshot, collisionSnapshot.plans.front());
    auto collisionResult = installSoundpacks(install, collisionSnapshot);
    REQUIRE(collisionResult.size() == 1);
    CHECK(collisionResult.front().status == PackStatus::PreviewChanged);
    CHECK(std::filesystem::exists(install.installRoot / "Old Pack" / "Pack.manifest"));
}

TEST_CASE("Soundpack install leaves setup data alone and continues other packs")
{
    TestDirectory test;
    const auto install = paths(test);
    const auto setupJournal = test.path / "setup" / "pair.journal";
    write(setupJournal, "setup-state");

    auto invalid = newPlan(install, test, "invalid", "Bad Pack", "bad");
    invalid.files.front().digest = std::string(64, '0');
    auto valid = newPlan(install, test, "valid", "Good Pack", "good");
    auto results = installSoundpacks(
        install, InstallSnapshot { { std::move(invalid), std::move(valid) }, {}, {} });
    REQUIRE(results.size() == 2);
    CHECK(results[0].status == PackStatus::StageError);
    CHECK(results[1].status == PackStatus::Installed);
    CHECK(read(setupJournal) == "setup-state");
    CHECK(read(install.installRoot / "Good Pack" / "Equator2" / "Presets" / "MPE"
               / "Lead.equatorpreset") == "good");
}

TEST_CASE("Soundpack batch targets use Windows case rules")
{
    TestDirectory test;
    const auto install = paths(test);
    auto first = newPlan(install, test, "first", L"\u00C9t\u00E9 Pack", "first");
    auto second = newPlan(install, test, "second", L"\u00E9t\u00E9 pack", "second");
    auto results = installSoundpacks(
        install, InstallSnapshot { { std::move(first), std::move(second) }, {}, {} });
    REQUIRE(results.size() == 2);
    CHECK(results[0].status == PackStatus::Installed);
    CHECK(results[1].status == PackStatus::InvalidInput);
}

TEST_CASE("Soundpack busy target keeps the old pack")
{
    TestDirectory test;
    const auto install = paths(test);
    oldPack(install);
    const auto original = tree(install.installRoot / "Old Pack");
    auto plan = replacementPlan(install, test, "busy", "new-preset", "Busy backup");
    InstallSnapshot snapshot;
    snapshot.plans.push_back(plan);
    approve(snapshot, plan);

    const auto heldPath = install.installRoot / "Old Pack" / "Pack.manifest";
    HANDLE held = CreateFileW(heldPath.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    auto results = installSoundpacks(install, snapshot);
    CloseHandle(held);

    REQUIRE(results.size() == 1);
    CHECK(results[0].status == PackStatus::StageError);
    CHECK(tree(install.installRoot / "Old Pack") == original);
    CHECK(recoverSoundpacks(install).empty());
}

TEST_CASE("Soundpack access denial does not move the installed pack")
{
    TestDirectory test;
    const auto install = paths(test);
    oldPack(install);
    const auto original = tree(install.installRoot / "Old Pack");
    auto plan = replacementPlan(install, test, "denied", "new-preset", "Denied backup");
    InstallSnapshot snapshot;
    snapshot.plans.push_back(plan);
    approve(snapshot, plan);

    bool denied = false;
    auto results = installSoundpacks(install, snapshot,
        [&](InstallFault fault) {
            if (fault == InstallFault::BeforeBackupMove)
                denied = setDirectoryAcl(install.holdingRoot / "backups", L"D:P");
            return false;
        });
    REQUIRE(denied);
    REQUIRE(setDirectoryAcl(install.holdingRoot / "backups",
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;BU)"));

    REQUIRE(results.size() == 1);
    CHECK(results[0].status == PackStatus::StageError);
    CHECK(tree(install.installRoot / "Old Pack") == original);
    CHECK(recoverSoundpacks(install).empty());
}
