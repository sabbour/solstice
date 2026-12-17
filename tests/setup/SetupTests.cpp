#include "Setup.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <Windows.h>
#include <sddl.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace setup = solstice::setup;
namespace win = solstice::win;

constexpr std::size_t kCleanupAttempts = 20;
constexpr auto kCleanupDelay = std::chrono::milliseconds(50);

struct CleanupResult {
    std::size_t attempts = 0;
    std::error_code error;
};

bool isRetryableCleanupError(const std::error_code& error)
{
    return error == std::errc::permission_denied
           || error == std::error_code(ERROR_ACCESS_DENIED, std::system_category())
           || error == std::error_code(ERROR_SHARING_VIOLATION, std::system_category())
           || error == std::error_code(ERROR_LOCK_VIOLATION, std::system_category());
}

template <typename Remove, typename Wait>
CleanupResult removeAllWithRetry(const std::filesystem::path& path,
                                 std::size_t attempts,
                                 Remove remove,
                                 Wait wait)
{
    CleanupResult result;
    for (std::size_t attempt = 0; attempt < attempts; ++attempt) {
        result.attempts = attempt + 1;
        result.error.clear();
        remove(path, result.error);
        if (!result.error || !isRetryableCleanupError(result.error) || result.attempts == attempts)
            return result;
        wait();
    }
    return result;
}

CleanupResult removeAllWithRetry(const std::filesystem::path& path)
{
    return removeAllWithRetry(
        path,
        kCleanupAttempts,
        [](const auto& candidate, auto& error) {
            std::filesystem::remove_all(candidate, error);
        },
        [] { std::this_thread::sleep_for(kCleanupDelay); });
}

std::filesystem::path temporaryDirectory(const char* name)
{
    wchar_t base[MAX_PATH] {};
    REQUIRE(GetTempPathW(MAX_PATH, base) != 0);
    const auto path = std::filesystem::path(base) /
                       (std::string("solstice-setup-") + name + "-" +
                        std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(path);
    REQUIRE(std::filesystem::create_directories(path));
    return path;
}

void writeFile(const std::filesystem::path& path, const std::vector<std::byte>& bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(static_cast<bool>(stream));
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    REQUIRE(static_cast<bool>(stream));
}

void put16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value)
{
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

void put32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

std::vector<std::byte> syntheticPe(std::array<std::byte, 4> source)
{
    std::vector<std::byte> bytes(0x300, std::byte { 0 });
    put16(bytes, 0, 0x5A4D);
    put32(bytes, 0x3C, 0x80);
    put32(bytes, 0x80, 0x00004550);
    put16(bytes, 0x84, 0x8664);
    put16(bytes, 0x86, 1);
    put16(bytes, 0x94, 0);
    constexpr std::size_t section = 0x98;
    put32(bytes, section + 8, 0x100);
    put32(bytes, section + 12, 0x1000);
    put32(bytes, section + 16, 0x100);
    put32(bytes, section + 20, 0x200);
    std::copy(source.begin(), source.end(), bytes.begin() + 0x204);
    return bytes;
}

std::string hashFile(const std::filesystem::path& path)
{
    const auto result = win::sha256File(path);
    REQUIRE(result.status.ok);
    return result.sha256;
}

setup::PatchSpec patch(std::uint32_t rva,
                       std::array<std::byte, 4> before,
                       std::array<std::byte, 4> after)
{
    setup::PatchSpec result;
    result.rva = rva;
    result.beforeLength = before.size();
    result.afterLength = after.size();
    std::copy(before.begin(), before.end(), result.before.begin());
    std::copy(after.begin(), after.end(), result.after.begin());
    return result;
}

// The bytes of this test executable. The loader can map them as an image.
std::vector<std::byte> ownImage()
{
    std::wstring module(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    REQUIRE(length > 0);
    REQUIRE(length < module.size());
    module.resize(length);
    std::ifstream stream(std::filesystem::path(module), std::ios::binary);
    REQUIRE(static_cast<bool>(stream));
    std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    std::memcpy(bytes.data(), raw.data(), raw.size());
    return bytes;
}

std::uint32_t get32(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

std::uint16_t get16(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::uint16_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

struct PatchSite {
    std::uint32_t rva = 0;
    std::size_t offset = 0;
};

// Picks four bytes in the first section of a real PE. The loader does not check them.
PatchSite firstSectionSite(const std::vector<std::byte>& bytes)
{
    const auto header = get32(bytes, 0x3C);
    const auto optionalSize = get16(bytes, header + 20);
    const auto section = header + 24 + optionalSize;
    REQUIRE(get32(bytes, section + 16) >= 0x20);
    return { get32(bytes, section + 12) + 0x10, get32(bytes, section + 20) + 0x10 };
}

enum class Image { Synthetic, Loadable };

struct Fixture {
    std::filesystem::path root;
    setup::SetupPaths paths;
    std::array<std::vector<std::byte>, 2> original;
    std::array<std::vector<std::byte>, 2> patched;
    std::array<std::string, 4> hashes;
    setup::CompatibilityTable table {};

    explicit Fixture(const char* name, Image image = Image::Synthetic) : root(temporaryDirectory(name))
    {
        paths.targets = { root / "player.exe", root / "player.vst3" };
        paths.userPresets = root / "presets";
        paths.soundpacks = root / "soundpacks";
        paths.journalDirectory = root / "journal";
        paths.journal = paths.journalDirectory / "pair-journal";
        std::filesystem::create_directories(paths.userPresets);
        std::filesystem::create_directories(paths.soundpacks);

        std::array<std::byte, 4> before { setup::B(1), setup::B(2), setup::B(3), setup::B(4) };
        PatchSite site { 0x1004, 0x204 };
        if (image == Image::Loadable) {
            original[0] = ownImage();
            site = firstSectionSite(original[0]);
            std::copy_n(original[0].begin() + site.offset, before.size(), before.begin());
        } else {
            original[0] = syntheticPe(before);
        }
        original[1] = original[0];
        patched[0] = original[0];
        patched[1] = original[1];
        std::array<std::byte, 4> exeAfter {};
        std::array<std::byte, 4> vstAfter {};
        for (std::size_t index = 0; index < before.size(); ++index) {
            exeAfter[index] = before[index] ^ std::byte { 0x5A };
            vstAfter[index] = before[index] ^ std::byte { 0xA5 };
        }
        std::copy(exeAfter.begin(), exeAfter.end(), patched[0].begin() + site.offset);
        std::copy(vstAfter.begin(), vstAfter.end(), patched[1].begin() + site.offset);
        for (std::size_t index = 0; index < 2; ++index) {
            writeFile(paths.targets[index], original[index]);
            hashes[index] = hashFile(paths.targets[index]);
            const auto staged = root / ("patched-" + std::to_string(index));
            writeFile(staged, patched[index]);
            hashes[index + 2] = hashFile(staged);
            std::filesystem::remove(staged);
        }

        table[0] = { "EXE", hashes[0], hashes[2],
                     {{ patch(site.rva, before, exeAfter) }}, 1 };
        table[1] = { "VST3", hashes[1], hashes[3],
                     {{ patch(site.rva, before, vstAfter) }}, 1 };
    }

    ~Fixture()
    {
        const auto result = removeAllWithRetry(root);
        CHECK_MESSAGE(!result.error,
                      "Could not remove fixture directory after "
                          << result.attempts << " attempts: " << result.error.message());
    }
};

void requireNoTempFiles(const std::filesystem::path& root)
{
    if (!std::filesystem::exists(root))
        return;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
        CHECK(entry.path().filename().wstring().find(L".solstice-") != 0);
}

std::array<std::string, 2> targetHashes(const setup::SetupPaths& paths)
{
    return { hashFile(paths.targets[0]), hashFile(paths.targets[1]) };
}

std::vector<std::byte> byteList(std::string_view text)
{
    std::vector<std::byte> result;
    for (char value : text)
        result.push_back(static_cast<std::byte>(value));
    return result;
}

} // namespace

TEST_CASE("fixture cleanup retries transient file locks and keeps final failure evidence")
{
    std::array<std::error_code, 2> transient {{
        std::error_code(ERROR_ACCESS_DENIED, std::system_category()),
        std::error_code(ERROR_SHARING_VIOLATION, std::system_category())
    }};

    for (const auto& error : transient) {
        const auto path = temporaryDirectory(error.value() == ERROR_ACCESS_DENIED
                                                 ? "cleanup-access-denied"
                                                 : "cleanup-sharing-violation");
        std::size_t attempts = 0;
        std::size_t waits = 0;
        const auto result = removeAllWithRetry(
            path,
            5,
            [&attempts, &error](const auto& candidate, auto& current) {
                ++attempts;
                current = attempts < 3 ? error : std::error_code {};
                if (!current)
                    std::filesystem::remove_all(candidate, current);
            },
            [&waits] { ++waits; });

        CHECK(attempts == 3);
        CHECK(waits == 2);
        CHECK(result.attempts == 3);
        CHECK_FALSE(result.error);
        CHECK_FALSE(std::filesystem::exists(path));
    }

    const auto path = temporaryDirectory("cleanup-failure");
    std::size_t waits = 0;
    const auto expected =
        std::error_code(ERROR_SHARING_VIOLATION, std::system_category());
    const auto result = removeAllWithRetry(
        path,
        3,
        [&expected](const auto&, auto& error) { error = expected; },
        [&waits] { ++waits; });

    CHECK(result.attempts == 3);
    CHECK(waits == 2);
    CHECK(result.error == expected);
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
}

TEST_CASE("setup detects missing, unsupported, and locked targets")
{
    Fixture missing("missing");
    std::filesystem::remove(missing.paths.targets[1]);
    auto report = setup::inspect(missing.paths, missing.table);
    CHECK(report.ok);
    CHECK(report.targets[0].state == setup::TargetState::Original);
    CHECK(report.targets[1].state == setup::TargetState::Missing);

    Fixture unsupported("unsupported");
    writeFile(unsupported.paths.targets[0], byteList("not supported"));
    report = setup::inspect(unsupported.paths, unsupported.table);
    CHECK(report.targets[0].state == setup::TargetState::Unsupported);

    // A handle that denies all sharing blocks even the share-friendly hash read.
    Fixture busy("busy");
    HANDLE handle = CreateFileW(busy.paths.targets[0].c_str(), GENERIC_READ, 0, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(handle != INVALID_HANDLE_VALUE);
    report = setup::inspect(busy.paths, busy.table);
    CHECK(report.targets[0].state == setup::TargetState::Busy);
    CloseHandle(handle);
}

TEST_CASE("pair journal inspection distinguishes absence, presence, and an invalid parent")
{
    Fixture fixture("journal-check");
    CHECK(setup::inspectPairJournal(fixture.paths.journal).state
          == setup::PairJournalState::Missing);

    writeFile(fixture.paths.journal, byteList("version=1\n"));
    CHECK(setup::inspectPairJournal(fixture.paths.journal).state
          == setup::PairJournalState::Present);

    std::filesystem::remove(fixture.paths.journal);
    std::filesystem::remove_all(fixture.paths.journalDirectory);
    writeFile(fixture.paths.journalDirectory, byteList("not a folder"));
    const auto invalid = setup::inspectPairJournal(fixture.paths.journal);
    CHECK(invalid.state == setup::PairJournalState::Error);
    CHECK_FALSE(invalid.message.empty());
}

TEST_CASE("a pending pair journal blocks a second patch before writes")
{
    Fixture fixture("pending-journal");
    writeFile(fixture.paths.journal, byteList("unfinished\n"));
    const auto before = targetHashes(fixture.paths);

    const auto result = setup::applyPair(fixture.paths, fixture.table);
    CHECK_FALSE(result.ok);
    CHECK(targetHashes(fixture.paths) == before);
    CHECK(std::filesystem::exists(fixture.paths.journal));
    CHECK_FALSE(std::filesystem::exists(setup::backupPath(fixture.paths.targets[0])));
}

namespace {

// A host loads the VST3 with LoadLibrary, and a running EXE maps its own image. The loader
// keeps no file handle, so only the image map blocks a write. On ARM64, the x64 emulation
// cache service also opens each x64 image that loads for execution. An image resource load
// makes the same image map without that service, so the in-use tests act the same on each machine.
constexpr DWORD kHostLoad = DONT_RESOLVE_DLL_REFERENCES;
constexpr DWORD kImageMapOnly = LOAD_LIBRARY_AS_IMAGE_RESOURCE;

struct LoadedImage {
    HMODULE module = nullptr;

    LoadedImage(const std::filesystem::path& file, DWORD flags)
        : module(LoadLibraryExW(file.c_str(), nullptr, flags))
    {
        REQUIRE(module != nullptr);
    }
    ~LoadedImage() { release(); }
    LoadedImage(const LoadedImage&) = delete;
    LoadedImage& operator=(const LoadedImage&) = delete;

    void release()
    {
        if (module != nullptr)
            FreeLibrary(module);
        module = nullptr;
    }
};

// Sets a protected DACL from SDDL. "D:P" grants no access. The owner can still change the DACL.
void setDacl(const std::filesystem::path& file, const wchar_t* sddl)
{
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    REQUIRE(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr));
    const auto applied = SetFileSecurityW(file.c_str(), DACL_SECURITY_INFORMATION, descriptor);
    LocalFree(descriptor);
    REQUIRE(applied);
}

} // namespace

TEST_CASE("a loaded image allows the share-none read that the old in-use check used")
{
    Fixture fixture("loaded-image", Image::Loadable);
    LoadedImage image(fixture.paths.targets[1], kImageMapOnly);

    // This is the reason that the in-use check must open the file for write.
    HANDLE read = CreateFileW(fixture.paths.targets[1].c_str(), GENERIC_READ, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(read != INVALID_HANDLE_VALUE);
    if (read != INVALID_HANDLE_VALUE)
        CloseHandle(read);
    HANDLE write = CreateFileW(fixture.paths.targets[1].c_str(), GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(write == INVALID_HANDLE_VALUE);
    if (write != INVALID_HANDLE_VALUE)
        CloseHandle(write);
}

TEST_CASE("patched targets stay patched while a host has the VST3 loaded")
{
    Fixture fixture("patched-in-use", Image::Loadable);
    REQUIRE(setup::applyPair(fixture.paths, fixture.table).ok);
    LoadedImage image(fixture.paths.targets[1], kHostLoad);

    const auto report = setup::inspect(fixture.paths, fixture.table);
    CHECK(report.targets[0].state == setup::TargetState::Patched);
    CHECK(report.targets[1].state == setup::TargetState::Patched);
    // A patched pair needs no write, so the loaded image does not matter.
    CHECK(setup::applyPair(fixture.paths, fixture.table).ok);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[3]);
}

TEST_CASE("a loaded original target reports busy only when the patch must write it")
{
    Fixture fixture("original-in-use", Image::Loadable);
    LoadedImage image(fixture.paths.targets[1], kImageMapOnly);

    const auto report = setup::inspect(fixture.paths, fixture.table);
    CHECK(report.targets[0].state == setup::TargetState::Original);
    CHECK(report.targets[1].state == setup::TargetState::Original);

    // The refusal comes before the first backup or journal write, so no rollback is necessary.
    const auto before = targetHashes(fixture.paths);
    const auto refused = setup::applyPair(fixture.paths, fixture.table);
    CHECK(refused.error == setup::SetupError::Busy);
    CHECK(targetHashes(fixture.paths) == before);
    CHECK_FALSE(std::filesystem::exists(setup::backupPath(fixture.paths.targets[0])));
    CHECK_FALSE(std::filesystem::exists(setup::backupPath(fixture.paths.targets[1])));
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
    image.release();

    REQUIRE(setup::applyPair(fixture.paths, fixture.table).ok);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[2]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[3]);
}

TEST_CASE("recovery checks for a loaded image only on a target that it must restore")
{
    Fixture fixture("recovery-in-use", Image::Loadable);
    const auto stopped = setup::applyPair(
        fixture.paths,
        fixture.table,
        {},
        [](setup::Step step) { return step == setup::Step::ExePatched; });
    REQUIRE_FALSE(stopped.ok);
    REQUIRE(std::filesystem::exists(fixture.paths.journal));

    // The patched EXE must be restored, so a running copy stops recovery before a write.
    {
        LoadedImage exe(fixture.paths.targets[0], kImageMapOnly);
        const auto refused = setup::recoverPair(fixture.paths, fixture.table);
        CHECK(refused.error == setup::SetupError::Busy);
        CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[2]);
        CHECK(std::filesystem::exists(fixture.paths.journal));
    }

    // The VST3 is still original, so recovery does not write it and the loaded image does not matter.
    LoadedImage vst3(fixture.paths.targets[1], kHostLoad);
    const auto recovered = setup::recoverPair(fixture.paths, fixture.table);
    CHECK(recovered.ok);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[0]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[1]);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
}

TEST_CASE("a target whose ACL denies the read is unreadable, not busy")
{
    Fixture fixture("unreadable");
    setDacl(fixture.paths.targets[0], L"D:P");

    const auto report = setup::inspect(fixture.paths, fixture.table);
    CHECK(report.targets[0].state == setup::TargetState::Unreadable);
    CHECK(report.targets[1].state == setup::TargetState::Original);

    const auto refused = setup::applyPair(fixture.paths, fixture.table);
    CHECK(refused.error == setup::SetupError::Io);
    CHECK(refused.message.find("permissions") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(setup::backupPath(fixture.paths.targets[1])));
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));

    setDacl(fixture.paths.targets[0], L"D:NO_ACCESS_CONTROL");
}

TEST_CASE("a mismatched backup is refused before either target changes")
{
    Fixture fixture("backup-mismatch");
    writeFile(setup::backupPath(fixture.paths.targets[0]), byteList("wrong backup"));
    const auto before = targetHashes(fixture.paths);
    const auto result = setup::applyPair(fixture.paths, fixture.table);
    CHECK_FALSE(result.ok);
    CHECK(result.error == setup::SetupError::BackupMismatch);
    CHECK(targetHashes(fixture.paths) == before);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
}

TEST_CASE("a pair patch creates both backups and verifies both outputs")
{
    Fixture fixture("pair-success");
    const auto result = setup::applyPair(fixture.paths, fixture.table);
    REQUIRE(result.ok);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[2]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[3]);
    CHECK(hashFile(setup::backupPath(fixture.paths.targets[0])) == fixture.hashes[0]);
    CHECK(hashFile(setup::backupPath(fixture.paths.targets[1])) == fixture.hashes[1]);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
    requireNoTempFiles(fixture.root);
}

TEST_CASE("folder states do not affect a pair patch")
{
    Fixture fixture("invalid-folders");
    fixture.paths.userPresets = fixture.paths.targets[0];
    fixture.paths.soundpacks = fixture.paths.targets[1];

    const auto report = setup::inspect(fixture.paths, fixture.table);
    CHECK(report.folders[0].state == setup::FolderState::NotDirectory);
    CHECK(report.folders[1].state == setup::FolderState::NotDirectory);

    const auto result = setup::applyPair(fixture.paths, fixture.table);
    REQUIRE(result.ok);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[2]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[3]);
}

TEST_CASE("folder states do not affect pair recovery")
{
    Fixture fixture("recovery-invalid-folders");
    fixture.paths.userPresets = fixture.paths.targets[0];
    fixture.paths.soundpacks = fixture.paths.targets[1];
    const auto stopped = setup::applyPair(
        fixture.paths,
        fixture.table,
        {},
        [](setup::Step step) { return step == setup::Step::ExePatched; });
    CHECK_FALSE(stopped.ok);
    CHECK(std::filesystem::exists(fixture.paths.journal));

    const auto recovered = setup::recoverPair(fixture.paths, fixture.table);
    REQUIRE(recovered.ok);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[0]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[1]);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
}

TEST_CASE("second target failure restores the first target")
{
    Fixture fixture("second-failure");
    std::string badHash(64, '0');
    auto changed = fixture.table;
    changed[1].patchedHash = badHash;
    const auto result = setup::applyPair(fixture.paths, changed);
    CHECK_FALSE(result.ok);
    CHECK(result.error == setup::SetupError::PatchMismatch);
    CHECK(targetHashes(fixture.paths)[0] == fixture.hashes[0]);
    CHECK(targetHashes(fixture.paths)[1] == fixture.hashes[1]);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
    requireNoTempFiles(fixture.root);
}

TEST_CASE("faults at every step leave recoverable pair state")
{
    const std::array<setup::Step, 6> steps {{
        setup::Step::LockAcquired,
        setup::Step::ExeBackupReady,
        setup::Step::Vst3BackupReady,
        setup::Step::JournalWritten,
        setup::Step::ExePatched,
        setup::Step::Vst3Patched
    }};

    for (std::size_t index = 0; index < steps.size(); ++index) {
        Fixture fixture(("fault-" + std::to_string(index)).c_str());
        const auto injected = setup::applyPair(
            fixture.paths, fixture.table, {},
            [expected = steps[index]](setup::Step actual) { return actual == expected; });
        CAPTURE(index);
        CHECK(injected.error == setup::SetupError::FaultInjected);
        const auto recovered = setup::recoverPair(fixture.paths, fixture.table);
        CHECK(recovered.ok);
        const auto hashes = targetHashes(fixture.paths);
        if (steps[index] == setup::Step::Vst3Patched) {
            CHECK(hashes[0] == fixture.hashes[2]);
            CHECK(hashes[1] == fixture.hashes[3]);
        } else {
            CHECK(hashes[0] == fixture.hashes[0]);
            CHECK(hashes[1] == fixture.hashes[1]);
        }
        CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
        requireNoTempFiles(fixture.root);
    }
}

TEST_CASE("an already patched pair is a no-op")
{
    Fixture fixture("patched-noop");
    writeFile(fixture.paths.targets[0], fixture.patched[0]);
    writeFile(fixture.paths.targets[1], fixture.patched[1]);
    const auto result = setup::applyPair(fixture.paths, fixture.table);
    CHECK(result.ok);
    CHECK_FALSE(std::filesystem::exists(fixture.paths.journal));
    CHECK_FALSE(std::filesystem::exists(setup::backupPath(fixture.paths.targets[0])));
}

TEST_CASE("folder inspection and creation use path state")
{
    Fixture fixture("folders");
    std::filesystem::remove_all(fixture.paths.userPresets);
    writeFile(fixture.paths.soundpacks / "file", byteList("x"));
    std::filesystem::remove_all(fixture.paths.soundpacks);
    writeFile(fixture.paths.soundpacks, byteList("not a directory"));
    auto report = setup::inspect(fixture.paths, fixture.table);
    CHECK(report.folders[0].state == setup::FolderState::Missing);
    CHECK(report.folders[1].state == setup::FolderState::NotDirectory);

    std::filesystem::remove(fixture.paths.soundpacks);
    report = setup::ensureFolders(fixture.paths, fixture.table);
    CHECK(report.folders[0].state == setup::FolderState::Ready);
    CHECK(report.folders[1].state == setup::FolderState::Ready);
}

TEST_CASE("PE mapping mirrors bounds checks")
{
    const auto bytes = syntheticPe({ setup::B(1), setup::B(2), setup::B(3), setup::B(4) });
    const auto valid = setup::fileOffset(bytes, 0x1004, 4);
    REQUIRE(valid.ok);
    CHECK(valid.offset == 0x204);
    CHECK(setup::fileOffset(bytes, 0x2000, 1).error ==
          setup::PeError::RvaOutsideSections);

    auto unbacked = bytes;
    put32(unbacked, 0x98 + 8, 0x200);
    put32(unbacked, 0x98 + 16, 2);
    CHECK(setup::fileOffset(unbacked, 0x1004, 4).error ==
          setup::PeError::RvaHasNoFileBytes);

    auto malformed = bytes;
    put16(malformed, 0x86, 100);
    CHECK(setup::fileOffset(malformed, 0x1004, 4).error ==
          setup::PeError::InvalidSectionTable);
}

TEST_CASE("recovery refuses to overwrite a drifted target")
{
    Fixture fixture("recovery-drift");
    REQUIRE(setup::applyPair(
        fixture.paths, fixture.table, {},
        [](setup::Step step) { return step == setup::Step::ExePatched; })
            .error == setup::SetupError::FaultInjected);
    writeFile(fixture.paths.targets[0], byteList("unexpected drift"));
    const auto driftHash = hashFile(fixture.paths.targets[0]);
    const auto result = setup::recoverPair(fixture.paths, fixture.table);
    CHECK_FALSE(result.ok);
    CHECK(result.error == setup::SetupError::Unsupported);
    CHECK(hashFile(fixture.paths.targets[0]) == driftHash);
}
