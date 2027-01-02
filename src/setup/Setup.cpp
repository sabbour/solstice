#include "Setup.h"

#include "Win.h"

#ifdef _WIN32
#include <Windows.h>
#include <AclAPI.h>
#include <Sddl.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <system_error>
#include <utility>

namespace solstice::setup {
namespace {

using std::filesystem::path;

#ifdef _WIN32
struct FileHandle {
    HANDLE value = nullptr;
    ~FileHandle() { if (value != nullptr && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    [[nodiscard]] bool valid() const noexcept { return value != nullptr && value != INVALID_HANDLE_VALUE; }
};
#else
struct FileHandle {
    int value = -1;
    ~FileHandle() { if (value >= 0) ::close(value); }
    [[nodiscard]] bool valid() const noexcept { return value >= 0; }
};
#endif

std::uint16_t uint16(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::uint16_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

std::uint32_t uint32(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

PeOffsetResult peError(PeError error, std::string message)
{
    return { false, error, 0, std::move(message) };
}

bool inBounds(const std::vector<std::byte>& bytes, std::size_t offset, std::size_t length)
{
    return offset <= bytes.size() && length <= bytes.size() - offset;
}

std::vector<std::byte> readFile(const path& file, bool& ok)
{
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream) {
        ok = false;
        return {};
    }
    const auto size = stream.tellg();
    if (size < 0 || static_cast<unsigned long long>(size) >
                        static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max())) {
        ok = false;
        return {};
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ok = static_cast<std::size_t>(stream.gcount()) == bytes.size();
    return bytes;
}

std::vector<std::byte> bytes(std::string_view text)
{
    std::vector<std::byte> result(text.size());
    std::memcpy(result.data(), text.data(), text.size());
    return result;
}

std::string utf8Path(const path& value)
{
    return value.lexically_normal().u8string();
}

#ifdef _WIN32
bool isSharingError(DWORD error)
{
    return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
}

// Returns the Windows error of an exclusive write open, or ERROR_SUCCESS.
DWORD writeProbe(const path& file)
{
    // A read open succeeds while a running EXE or a loaded DLL maps the image, because the
    // loader keeps no file handle. A write open fails for an open handle and for an image map.
    // The probe writes no bytes.
    FileHandle handle {
        CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr)
    };
    return handle.value == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
}

FolderReport inspectFolderState(const path& folder)
{
    if (folder.empty())
        return { folder, FolderState::Unreadable };
    const auto reparse = win::hasReparsePoint(folder);
    if (!reparse.status.ok)
        return { folder, FolderState::Unreadable };
    if (reparse.present)
        return { folder, FolderState::ReparsePoint };

    const DWORD attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        return { folder, error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                             ? FolderState::Missing : FolderState::Unreadable };
    }
    return { folder, (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0
                         ? FolderState::Ready : FolderState::NotDirectory };
}

BackupState inspectBackup(const path& backup, std::string_view originalHash)
{
    const DWORD attributes = GetFileAttributesW(backup.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                   ? BackupState::None : BackupState::Mismatch;
    }
    // A reparse point can redirect recovery outside the target directory, so reject it before hashing.
    const auto reparse = win::hasReparsePoint(backup);
    if (!reparse.status.ok || reparse.present)
        return BackupState::Mismatch;
    const auto hash = win::sha256File(backup);
    if (!hash.status.ok || hash.sha256 != originalHash)
        return BackupState::Mismatch;
    return BackupState::ValidOriginal;
}

TargetReport inspectTarget(const path& target, const TargetSpec& spec)
{
    TargetReport report;
    report.path = target;
    report.backupPath = backupPath(target);
    report.backup = inspectBackup(report.backupPath, spec.originalHash);

    const DWORD attributes = GetFileAttributesW(target.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        report.state = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                           ? TargetState::Missing : TargetState::Unsupported;
        return report;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        report.state = TargetState::Unsupported;
        return report;
    }
    // A supported hash has value only after the whole path passes the reparse-point check.
    const auto reparse = win::hasReparsePoint(target);
    if (!reparse.status.ok || reparse.present) {
        report.state = TargetState::Unsupported;
        return report;
    }
    // The hash read shares read, write, and delete access, so a running EXE or a loaded VST3 still hashes.
    // Busy means that another process locks the file against this read, and the patch state is not known.
    // Access denied comes from the file ACL. Closing an app cannot fix it, so it is not Busy.
    const auto hash = win::sha256File(target);
    if (!hash.status.ok) {
        if (isSharingError(hash.status.error))
            report.state = TargetState::Busy;
        else if (hash.status.error == ERROR_ACCESS_DENIED)
            report.state = TargetState::Unreadable;
        else
            report.state = TargetState::Unsupported;
        return report;
    }
    report.sha256 = hash.sha256;
    // Only the exact original and patched hashes enter the patch transaction.
    if (report.sha256 == spec.originalHash)
        report.state = TargetState::Original;
    else if (report.sha256 == spec.patchedHash)
        report.state = TargetState::Patched;
    else
        report.state = TargetState::Unsupported;
    return report;
}

SetupResult makeResult(SetupError error, std::string message)
{
    return { error == SetupError::None, error, std::move(message) };
}

SetupResult unreadableResult()
{
    return makeResult(SetupError::Io,
                      "Solstice cannot read a ROLI Studio Player file. Check the file permissions.");
}

SetupResult requireWritable(const path& target)
{
    const DWORD error = writeProbe(target);
    if (error == ERROR_SUCCESS)
        return makeResult(SetupError::None, {});
    if (isSharingError(error))
        return makeResult(SetupError::Busy, "ROLI Studio Player is in use. Close it and retry.");
    return makeResult(SetupError::Io, "Solstice cannot write a ROLI Studio Player file.");
}

bool removeFile(const path& file)
{
    if (DeleteFileW(file.c_str()))
        return true;
    return GetLastError() == ERROR_FILE_NOT_FOUND;
}

bool removeTemp(const path& file)
{
    return file.empty() || win::removeCreatedTemp(file).ok;
}

bool createSecureJournalDirectory(const path& directory, bool secure)
{
    std::error_code error;
    if (!std::filesystem::create_directories(directory, error) &&
        error != std::error_code()) {
        return false;
    }
    if (!secure)
        return true;

    PSECURITY_DESCRIPTOR security = nullptr;
    ULONG length = 0;
    constexpr const wchar_t* kSddl =
        L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FR;;;BU)";
    // The protected journal accepts elevated writes and gives Users read access.
    // The inherited ACL must not add write access.
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            kSddl, SDDL_REVISION_1, &security, &length)) {
        return false;
    }
    PACL acl = nullptr;
    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    const BOOL readAcl = GetSecurityDescriptorDacl(security, &present, &acl, &defaulted);
    DWORD apply = ERROR_INVALID_SECURITY_DESCR;
    if (readAcl)
        apply = SetNamedSecurityInfoW(const_cast<LPWSTR>(directory.c_str()),
                                      SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      nullptr, nullptr, acl, nullptr);
    LocalFree(security);
    return apply == ERROR_SUCCESS;
}

FileHandle acquireLock(const path& directory)
{
    const path lockPath = directory / L"pair.lock";
    // The helper opens the lock without sharing. This serializes apply and recovery.
    return { CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
}
#else
bool isSharingError(unsigned long error)
{
    return error == EAGAIN || error == EWOULDBLOCK || error == EBUSY || error == ETXTBSY;
}

unsigned long writeProbe(const path& file)
{
    FileHandle handle { ::open(file.c_str(), O_WRONLY | O_CLOEXEC) };
    if (!handle.valid())
        return static_cast<unsigned long>(errno);
    if (::flock(handle.value, LOCK_EX | LOCK_NB) != 0)
        return static_cast<unsigned long>(errno);
    return 0;
}

bool pathExistsOrMissing(const path& target, bool& isDir, int& errOut)
{
    struct stat st {};
    if (::lstat(target.c_str(), &st) != 0) {
        errOut = errno;
        return false;
    }
    isDir = S_ISDIR(st.st_mode);
    errOut = 0;
    return true;
}

FolderReport inspectFolderState(const path& folder)
{
    if (folder.empty())
        return { folder, FolderState::Unreadable };
    const auto reparse = win::hasReparsePoint(folder);
    if (!reparse.status.ok)
        return { folder, FolderState::Unreadable };
    if (reparse.present)
        return { folder, FolderState::ReparsePoint };

    bool isDir = false;
    int err = 0;
    if (!pathExistsOrMissing(folder, isDir, err))
        return { folder, (err == ENOENT || err == ENOTDIR) ? FolderState::Missing : FolderState::Unreadable };
    return { folder, isDir ? FolderState::Ready : FolderState::NotDirectory };
}

BackupState inspectBackup(const path& backup, std::string_view originalHash)
{
    bool isDir = false;
    int err = 0;
    if (!pathExistsOrMissing(backup, isDir, err))
        return (err == ENOENT || err == ENOTDIR) ? BackupState::None : BackupState::Mismatch;
    const auto reparse = win::hasReparsePoint(backup);
    if (!reparse.status.ok || reparse.present)
        return BackupState::Mismatch;
    const auto hash = win::sha256File(backup);
    if (!hash.status.ok || hash.sha256 != originalHash)
        return BackupState::Mismatch;
    return BackupState::ValidOriginal;
}

TargetReport inspectTarget(const path& target, const TargetSpec& spec)
{
    TargetReport report;
    report.path = target;
    report.backupPath = backupPath(target);
    report.backup = inspectBackup(report.backupPath, spec.originalHash);

    bool isDir = false;
    int err = 0;
    if (!pathExistsOrMissing(target, isDir, err)) {
        report.state = (err == ENOENT || err == ENOTDIR) ? TargetState::Missing : TargetState::Unsupported;
        return report;
    }
    if (isDir) {
        report.state = TargetState::Unsupported;
        return report;
    }
    const auto reparse = win::hasReparsePoint(target);
    if (!reparse.status.ok || reparse.present) {
        report.state = TargetState::Unsupported;
        return report;
    }
    const auto hash = win::sha256File(target);
    if (!hash.status.ok) {
        if (isSharingError(hash.status.error))
            report.state = TargetState::Busy;
        else if (hash.status.error == EACCES)
            report.state = TargetState::Unreadable;
        else
            report.state = TargetState::Unsupported;
        return report;
    }
    report.sha256 = hash.sha256;
    if (report.sha256 == spec.originalHash)
        report.state = TargetState::Original;
    else if (report.sha256 == spec.patchedHash)
        report.state = TargetState::Patched;
    else
        report.state = TargetState::Unsupported;
    return report;
}

SetupResult makeResult(SetupError error, std::string message)
{
    return { error == SetupError::None, error, std::move(message) };
}

SetupResult unreadableResult()
{
    return makeResult(SetupError::Io,
                      "Solstice cannot read a ROLI Studio Player file. Check the file permissions.");
}

SetupResult requireWritable(const path& target)
{
    const auto error = writeProbe(target);
    if (error == 0)
        return makeResult(SetupError::None, {});
    if (isSharingError(error))
        return makeResult(SetupError::Busy, "ROLI Studio Player is in use. Close it and retry.");
    return makeResult(SetupError::Io, "Solstice cannot write a ROLI Studio Player file.");
}

bool removeFile(const path& file)
{
    return ::unlink(file.c_str()) == 0 || errno == ENOENT;
}

bool removeTemp(const path& file)
{
    return file.empty() || win::removeCreatedTemp(file).ok;
}

bool createSecureJournalDirectory(const path& directory, bool secure)
{
    std::error_code error;
    if (!std::filesystem::create_directories(directory, error) && error)
        return false;
    if (!secure)
        return true;
    return ::chmod(directory.c_str(), 0755) == 0;
}

FileHandle acquireLock(const path& directory)
{
    const path lockPath = directory / "pair.lock";
    const int fd = ::open(lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0)
        return { -1 };
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return { -1 };
    }
    return { fd };
}
#endif

std::string journalText(const SetupPaths& paths, std::string_view phase)
{
    // The line format stays small enough for a process restart and a manual review.
    std::ostringstream stream;
    stream << "version=1\n"
           << "phase=" << phase << '\n'
           << "exe=" << utf8Path(paths.targets[0]) << '\n'
           << "vst3=" << utf8Path(paths.targets[1]) << '\n';
    return stream.str();
}

SetupResult writeJournal(const SetupPaths& paths, std::string_view phase)
{
    // Publish each phase atomically so a restart reads the last completed step.
    auto temp = win::writeTempFile(paths.journal, bytes(journalText(paths, phase)));
    if (!temp.status.ok)
        return makeResult(SetupError::Io, "Solstice did not write the setup journal.");
    const auto replaced = win::replaceFile(temp.path, paths.journal);
    if (!replaced.ok) {
        removeTemp(temp.path);
        return makeResult(SetupError::Io, "Solstice did not save the setup journal.");
    }
    return makeResult(SetupError::None, {});
}

bool parseJournal(const SetupPaths& paths, std::string& phase)
{
    bool read = false;
    const auto bytesRead = readFile(paths.journal, read);
    if (!read)
        return false;
    std::string text(bytesRead.size(), '\0');
    for (std::size_t index = 0; index < bytesRead.size(); ++index)
        text[index] = static_cast<char>(bytesRead[index]);

    std::map<std::string, std::string> values;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto equals = line.find('=');
        if (equals == std::string::npos)
            return false;
        values[line.substr(0, equals)] = line.substr(equals + 1);
    }
    if (values["version"] != "1" ||
        values["exe"] != utf8Path(paths.targets[0]) ||
        values["vst3"] != utf8Path(paths.targets[1]))
        return false;
    // Recovery accepts only phases written by this pair path and this journal version.
    phase = values["phase"];
    return phase == "prepared" || phase == "exe-patched" || phase == "both-patched";
}

SetupResult ensureBackup(const path& target, const TargetSpec& spec)
{
    const path backup = backupPath(target);
    const BackupState existing = inspectBackup(backup, spec.originalHash);
    // A verified backup remains untouched. A mismatch never becomes a patch input.
    if (existing == BackupState::ValidOriginal)
        return makeResult(SetupError::None, {});
    if (existing == BackupState::Mismatch)
        return makeResult(SetupError::BackupMismatch, "A backup hash does not match the original file.");

    auto temp = win::copyFileToTemp(target, backup);
    if (!temp.status.ok)
        return makeResult(SetupError::Io, "Solstice did not copy a backup.");
    const auto tempHash = win::sha256File(temp.path);
    // Verify the flushed sibling copy before it can become the recovery backup.
    if (!tempHash.status.ok || tempHash.sha256 != spec.originalHash) {
        removeTemp(temp.path);
        return makeResult(SetupError::BackupMismatch, "The backup copy does not match the original file.");
    }
    // Publish without replacement so a concurrent backup creation cannot overwrite
    // an existing original.
    const auto published = win::publishNewFile(temp.path, backup);
    if (!published.ok) {
        removeTemp(temp.path);
        if (inspectBackup(backup, spec.originalHash) == BackupState::ValidOriginal)
            return makeResult(SetupError::None, {});
        return makeResult(SetupError::Io, "Solstice did not save the backup.");
    }
    if (inspectBackup(backup, spec.originalHash) != BackupState::ValidOriginal)
        return makeResult(SetupError::BackupMismatch, "The saved backup does not match the original file.");
    return makeResult(SetupError::None, {});
}

SetupResult patchTarget(const path& target, const TargetSpec& spec)
{
    bool read = false;
    auto patched = readFile(target, read);
    if (!read)
        return makeResult(SetupError::Io, "Solstice did not read the target file.");

    for (std::size_t index = 0; index < spec.patchCount; ++index) {
        const auto& patch = spec.patches[index];
        // Equal lengths keep the PE layout and every later RVA stable.
        if (patch.beforeLength != patch.afterLength)
            return makeResult(SetupError::PatchMismatch, "The patch lengths do not match.");
        const auto offset = fileOffset(patched, patch.rva, patch.beforeLength);
        // Check the original bytes before the in-memory image receives any replacement.
        if (!offset.ok ||
            !std::equal(patch.before.begin(), patch.before.begin() + patch.beforeLength,
                        patched.begin() + static_cast<std::ptrdiff_t>(offset.offset))) {
            return makeResult(SetupError::PatchMismatch, "The source bytes do not match the patch table.");
        }
        std::copy_n(patch.after.begin(), patch.afterLength,
                    patched.begin() + static_cast<std::ptrdiff_t>(offset.offset));
    }

    auto temp = win::writeTempFile(target, patched);
    if (!temp.status.ok)
        return makeResult(SetupError::Io, "Solstice did not stage the patched file.");
    const auto tempHash = win::sha256File(temp.path);
    // The expected patched hash proves that the full staged image matches the table.
    if (!tempHash.status.ok || tempHash.sha256 != spec.patchedHash) {
        removeTemp(temp.path);
        return makeResult(SetupError::PatchMismatch, "The patched file hash does not match the patch table.");
    }
    const auto replaced = win::replaceFile(temp.path, target);
    if (!replaced.ok) {
        removeTemp(temp.path);
        return makeResult(replaced.busy() ? SetupError::Busy : SetupError::Io,
                          "Solstice did not replace the target file.");
    }
    const auto finalHash = win::sha256File(target);
    if (!finalHash.status.ok || finalHash.sha256 != spec.patchedHash)
        return makeResult(SetupError::PatchMismatch, "The saved file hash does not match the patch table.");
    return makeResult(SetupError::None, {});
}

SetupResult restoreTarget(const path& target, const TargetSpec& spec)
{
    const path backup = backupPath(target);
    const auto backupHash = inspectBackup(backup, spec.originalHash);
    if (backupHash != BackupState::ValidOriginal)
        return makeResult(SetupError::BackupMismatch, "The original backup is missing or invalid.");

    std::error_code existsError;
    if (std::filesystem::exists(std::filesystem::symlink_status(target, existsError))
        && !existsError) {
        const auto current = win::sha256File(target);
        if (!current.status.ok)
            return makeResult(current.status.busy() ? SetupError::Busy : SetupError::Io,
                              "Solstice did not read the target for rollback.");
        if (current.sha256 == spec.originalHash)
            return makeResult(SetupError::None, {});
        // Recovery replaces only a recognized patched image. Every other hash stays untouched.
        if (current.sha256 != spec.patchedHash)
            return makeResult(SetupError::Unsupported,
                              "The target changed during setup. No file was replaced.");
    }

    auto temp = win::copyFileToTemp(backup, target);
    if (!temp.status.ok)
        return makeResult(SetupError::Io, "Solstice did not stage the original file.");
    const auto tempHash = win::sha256File(temp.path);
    // Hash the staged backup before replacement because rollback must be byte-exact.
    if (!tempHash.status.ok || tempHash.sha256 != spec.originalHash) {
        removeTemp(temp.path);
        return makeResult(SetupError::BackupMismatch, "The staged backup does not match the original file.");
    }
    const auto replaced = win::replaceFile(temp.path, target);
    if (!replaced.ok) {
        removeTemp(temp.path);
        return makeResult(replaced.busy() ? SetupError::Busy : SetupError::Io,
                          "Solstice did not restore the original file.");
    }
    const auto finalHash = win::sha256File(target);
    if (!finalHash.status.ok || finalHash.sha256 != spec.originalHash)
        return makeResult(SetupError::RollbackFailed, "The restored file hash does not match the original file.");
    return makeResult(SetupError::None, {});
}

SetupResult restorePair(const SetupPaths& paths, const CompatibilityTable& table)
{
    // Restore in target order. A later error leaves the first target at its safe original state.
    for (std::size_t index = 0; index < 2; ++index) {
        auto restored = restoreTarget(paths.targets[index], table[index]);
        if (!restored.ok)
            return restored;
    }
    for (std::size_t index = 0; index < 2; ++index) {
        // Remove no journal until both live targets match their original hashes.
        const auto hash = win::sha256File(paths.targets[index]);
        if (!hash.status.ok || hash.sha256 != table[index].originalHash)
            return makeResult(SetupError::RollbackFailed, "Solstice did not restore the original pair.");
    }
    return makeResult(SetupError::None, {});
}

bool fault(const FaultHook& hook, Step step)
{
    return hook && hook(step);
}

SetupResult deleteJournal(const SetupPaths& paths)
{
    if (!removeFile(paths.journal))
        return makeResult(SetupError::Io, "Solstice did not remove the completed setup journal.");
    return makeResult(SetupError::None, {});
}

} // namespace

PeOffsetResult fileOffset(const std::vector<std::byte>& bytes,
                          std::uint32_t rva,
                          std::size_t length)
{
    try {
        // e_lfanew is usable only after the DOS header and its four-byte field exist.
        if (bytes.size() < 64 || uint16(bytes, 0) != 0x5A4D || !inBounds(bytes, 0x3C, 4))
            return peError(PeError::InvalidImage, "The file is not a valid PE image.");
        const std::size_t pe = uint32(bytes, 0x3C);
        // The PE signature and fixed optional-header fields must fit before table offsets are read.
        if (!inBounds(bytes, pe, 24) || uint32(bytes, pe) != 0x00004550)
            return peError(PeError::InvalidImage, "The file is not a valid PE image.");
        const std::size_t sectionCount = uint16(bytes, pe + 6);
        const std::size_t optionalSize = uint16(bytes, pe + 20);
        // Bound the multiplication and addition before indexing the section table.
        const std::size_t sectionTable = pe + 24 + optionalSize;
        if (sectionCount > (std::numeric_limits<std::size_t>::max() - sectionTable) / 40 ||
            !inBounds(bytes, sectionTable, sectionCount * 40))
            return peError(PeError::InvalidSectionTable, "The PE section table is invalid.");

        for (std::size_t index = 0; index < sectionCount; ++index) {
            const std::size_t section = sectionTable + index * 40;
            const std::uint64_t virtualSize = uint32(bytes, section + 8);
            const std::uint64_t virtualAddress = uint32(bytes, section + 12);
            const std::uint64_t rawSize = uint32(bytes, section + 16);
            const std::uint64_t rawAddress = uint32(bytes, section + 20);
            // The mapped section can include virtual padding.
            const std::uint64_t mappedSize = std::max(virtualSize, rawSize);
            if (static_cast<std::uint64_t>(rva) >= virtualAddress &&
                static_cast<std::uint64_t>(rva) - virtualAddress < mappedSize) {
                const std::uint64_t relative = static_cast<std::uint64_t>(rva) - virtualAddress;
                // Virtual bytes have no file offset. The full patch must fit in raw bytes.
                if (relative > rawSize || static_cast<std::uint64_t>(length) > rawSize - relative)
                    return peError(PeError::RvaHasNoFileBytes,
                                   "The RVA has no file-backed bytes.");
                const std::uint64_t offset = rawAddress + relative;
                // Reject host-size overflow and file-tail truncation before returning a span.
                if (offset > std::numeric_limits<std::size_t>::max() ||
                    !inBounds(bytes, static_cast<std::size_t>(offset), length))
                    return peError(PeError::RvaOutsideFile, "The RVA is outside the file.");
                return { true, PeError::None, static_cast<std::size_t>(offset), {} };
            }
        }
        return peError(PeError::RvaOutsideSections, "The RVA is outside the PE sections.");
    } catch (...) {
        return peError(PeError::InvalidImage, "The file is not a valid PE image.");
    }
}

std::filesystem::path backupPath(const std::filesystem::path& target)
{
    return target.wstring() + L".before-equator2-presets.bak";
}

SetupPathsResult defaultSetupPaths()
{
    auto result = protectedSetupPaths();
    if (!result.ok)
        return result;
    const auto documents = win::knownFolder(win::KnownFolder::Documents);
    const auto publicDocuments = win::knownFolder(win::KnownFolder::PublicDocuments);
    for (const auto* folder : { &documents, &publicDocuments }) {
        if (!folder->status.ok)
            return { false, "The system did not resolve a required content folder.", {} };
    }
    result.paths.userPresets = documents.path / L"ROLI" / L"Equator2" / L"Presets";
    result.paths.soundpacks = publicDocuments.path / L"ROLI" / L"Soundpacks";
    return result;
}

SetupPathsResult protectedSetupPaths()
{
    const auto programData = win::knownFolder(win::KnownFolder::ProgramData);
    const auto programFiles = win::knownFolder(win::KnownFolder::ProgramFiles);
    const auto commonFiles = win::knownFolder(win::KnownFolder::ProgramFilesCommon);
    for (const auto* result : { &programData, &programFiles, &commonFiles }) {
        if (!result->status.ok)
            return { false, "The system did not resolve a required ROLI setup folder.", {} };
    }

    SetupPaths paths;
    paths.targets[0] = programFiles.path / L"ROLI" / L"ROLI Studio Player" /
                       L"ROLI Studio Player.exe";
    paths.targets[1] = commonFiles.path / L"VST3" / L"ROLI Studio Player.vst3" /
                       L"Contents" / L"x86_64-win" / L"ROLI Studio Player.vst3";
    paths.journalDirectory = programData.path / L"Solstice" / L"setup";
    paths.journal = paths.journalDirectory / L"pair-journal";
    return { true, {}, std::move(paths) };
}

SetupPathResult defaultUserPresetsPath()
{
    const auto documents = win::knownFolder(win::KnownFolder::Documents);
    if (!documents.status.ok)
        return { false, "Windows did not resolve Documents.", {} };
    return { true, {}, documents.path / L"ROLI" / L"Equator2" / L"Presets" };
}

SetupPathResult defaultSoundpacksPath()
{
    const auto publicDocuments = win::knownFolder(win::KnownFolder::PublicDocuments);
    if (!publicDocuments.status.ok)
        return { false, "Windows did not resolve Public Documents.", {} };
    return { true, {}, publicDocuments.path / L"ROLI" / L"Soundpacks" };
}

PairJournalReport inspectPairJournal(const path& journal)
{
    PairJournalReport report;
    report.path = journal;
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(journal.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        report.state = PairJournalState::Present;
        return report;
    }

    const DWORD error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
        report.message = "Solstice cannot inspect the setup recovery journal.";
        return report;
    }

    for (auto parent = journal.parent_path(); !parent.empty(); parent = parent.parent_path()) {
        const DWORD parentAttributes = GetFileAttributesW(parent.c_str());
        if (parentAttributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD parentError = GetLastError();
            if (parentError == ERROR_FILE_NOT_FOUND || parentError == ERROR_PATH_NOT_FOUND)
                continue;
            report.message = "Solstice cannot inspect the setup recovery journal.";
            return report;
        }
        if ((parentAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            report.message = "The setup recovery journal path is not a folder.";
            return report;
        }
        report.state = PairJournalState::Missing;
        return report;
    }
    report.state = PairJournalState::Missing;
    return report;
#else
    bool isDir = false;
    int err = 0;
    if (pathExistsOrMissing(journal, isDir, err)) {
        report.state = PairJournalState::Present;
        return report;
    }
    if (err != ENOENT && err != ENOTDIR) {
        report.message = "Solstice cannot inspect the setup recovery journal.";
        return report;
    }
    for (auto parent = journal.parent_path(); !parent.empty(); parent = parent.parent_path()) {
        if (!pathExistsOrMissing(parent, isDir, err)) {
            if (err == ENOENT || err == ENOTDIR)
                continue;
            report.message = "Solstice cannot inspect the setup recovery journal.";
            return report;
        }
        if (!isDir) {
            report.message = "The setup recovery journal path is not a folder.";
            return report;
        }
        report.state = PairJournalState::Missing;
        return report;
    }
    report.state = PairJournalState::Missing;
    return report;
#endif
}

PairJournalReport inspectPairJournal()
{
    const auto programData = win::knownFolder(win::KnownFolder::ProgramData);
    if (!programData.status.ok)
        return { PairJournalState::Error,
                 "Windows did not resolve the setup recovery journal folder.", {} };
    const auto journal = programData.path / L"Solstice" / L"setup" / L"pair-journal";
    return inspectPairJournal(journal);
}

FolderReport inspectFolder(const path& folder)
{
    return inspectFolderState(folder);
}

FolderReport ensureFolder(const path& folder)
{
    auto report = inspectFolderState(folder);
    if (report.state != FolderState::Missing)
        return report;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    return inspectFolderState(folder);
}

static SetupReport inspectPair(const SetupPaths& paths, const CompatibilityTable& table)
{
    SetupReport report;
    try {
        for (std::size_t index = 0; index < 2; ++index)
            report.targets[index] = inspectTarget(paths.targets[index], table[index]);
        const auto journal = inspectPairJournal(paths.journal);
        report.journalState = journal.state;
        report.journalError = journal.message;
        report.pendingJournal = journal.state == PairJournalState::Present;
        report.ok = journal.state != PairJournalState::Error;
        if (!report.ok)
            report.message = journal.message;
    } catch (...) {
        report.ok = false;
        report.message = "Solstice did not inspect the files.";
    }
    return report;
}

SetupReport inspect(const SetupPaths& paths, const CompatibilityTable& table)
{
    auto report = inspectPair(paths, table);
    if (!report.ok)
        return report;

    try {
        report.folders[0] = inspectFolderState(paths.userPresets);
        report.folders[1] = inspectFolderState(paths.soundpacks);
    } catch (...) {
        report.ok = false;
        report.message = "Solstice did not inspect the files.";
    }
    return report;
}

SetupReport ensureFolders(const SetupPaths& paths, const CompatibilityTable& table)
{
    try {
        for (const path* folder : { &paths.userPresets, &paths.soundpacks }) {
            auto state = inspectFolderState(*folder);
            if (state.state == FolderState::Missing) {
                // Existing invalid folders remain unchanged and report their actual state.
                std::error_code error;
                std::filesystem::create_directories(*folder, error);
                if (error)
                    return inspect(paths, table);
            }
        }
    } catch (...) {
        auto report = inspect(paths, table);
        report.ok = false;
        report.message = "Solstice did not create the preset folders.";
        return report;
    }
    return inspect(paths, table);
}

SetupResult applyPair(const SetupPaths& paths,
                      const CompatibilityTable& table,
                      const SetupOptions& options,
                      const FaultHook& faultHook)
{
    bool journalWritten = false;
    try {
        // The elevated helper owns the protected directory before it creates recovery state.
        if (!createSecureJournalDirectory(paths.journalDirectory, options.secureJournalDirectory))
            return makeResult(SetupError::Io, "Solstice did not create the setup directory.");
        auto lock = acquireLock(paths.journalDirectory);
        if (!lock.valid())
            return makeResult(SetupError::Locked, "Another setup operation holds the setup lock.");
        if (fault(faultHook, Step::LockAcquired))
            return makeResult(SetupError::FaultInjected, "The patch stopped.");

        const auto journalState = inspectPairJournal(paths.journal);
        if (journalState.state == PairJournalState::Present)
            return makeResult(SetupError::Io, "Recover the pending setup operation before patching.");
        if (journalState.state == PairJournalState::Error)
            return makeResult(SetupError::Io, journalState.message);

        const auto report = inspectPair(paths, table);
        if (!report.ok)
            return makeResult(SetupError::Io, report.message);
        bool allPatched = true;
        for (const auto& target : report.targets) {
            // Refuse every uncertain or live target before the helper writes one byte.
            if (target.state == TargetState::Busy)
                return makeResult(SetupError::Busy, "ROLI Studio Player is in use. Close it and retry.");
            if (target.state == TargetState::Unreadable)
                return unreadableResult();
            if (target.state == TargetState::Missing)
                return makeResult(SetupError::Missing, "A ROLI Studio Player file is missing.");
            if (target.state == TargetState::Unsupported)
                return makeResult(SetupError::Unsupported, "A ROLI Studio Player file is unsupported.");
            if (target.backup == BackupState::Mismatch)
                return makeResult(SetupError::BackupMismatch, "A backup hash does not match the original file.");
            allPatched = allPatched && target.state == TargetState::Patched;
        }
        if (allPatched)
            return makeResult(SetupError::None, {});

        // A rollback can replace either target, so both files must be free before the first backup or journal write.
        for (const auto& target : report.targets) {
            const auto writable = requireWritable(target.path);
            if (!writable.ok)
                return writable;
        }

        for (std::size_t index = 0; index < 2; ++index) {
            // Patched inputs reuse their original backups. Original inputs create one new backup.
            if (report.targets[index].state == TargetState::Original) {
                const auto backup = ensureBackup(paths.targets[index], table[index]);
                if (!backup.ok)
                    return backup;
            } else if (report.targets[index].backup != BackupState::ValidOriginal) {
                return makeResult(SetupError::BackupMissing,
                                  "Both original backups are required to patch the pair.");
            }
            if (fault(faultHook, index == 0 ? Step::ExeBackupReady : Step::Vst3BackupReady))
                return makeResult(SetupError::FaultInjected, "The patch stopped.");
        }

        // Both verified backups exist before setup writes either target.
        const auto journal = writeJournal(paths, "prepared");
        if (!journal.ok)
            return journal;
        journalWritten = true;
        if (fault(faultHook, Step::JournalWritten))
            return makeResult(SetupError::FaultInjected, "The patch stopped.");

        const auto failWithRollback = [&](const SetupResult& failure) -> SetupResult {
            // Return both targets to originals before this operation reports its failure.
            const auto rollback = restorePair(paths, table);
            if (!rollback.ok)
                return makeResult(SetupError::RollbackFailed,
                                  "The patch failed and rollback failed.");
            const auto completed = deleteJournal(paths);
            if (!completed.ok)
                return completed;
            return failure;
        };

        for (std::size_t index = 0; index < 2; ++index) {
            if (report.targets[index].state == TargetState::Original) {
                const auto patched = patchTarget(paths.targets[index], table[index]);
                if (!patched.ok)
                    return failWithRollback(patched);
            }
            // Advance the journal only after the current target verifies as patched.
            const auto journalUpdate =
                writeJournal(paths, index == 0 ? "exe-patched" : "both-patched");
            if (!journalUpdate.ok)
                return failWithRollback(journalUpdate);
            // A crash at this boundary leaves a journal for recovery during the next launch.
            if (fault(faultHook, index == 0 ? Step::ExePatched : Step::Vst3Patched))
                return makeResult(SetupError::FaultInjected, "The patch stopped.");
        }
        // Delete the journal only after both target replacements and hashes completed.
        return deleteJournal(paths);
    } catch (...) {
        // A process can resume through the journal after an uncaught failure.
        if (journalWritten) {
            const auto rollback = restorePair(paths, table);
            if (rollback.ok)
                deleteJournal(paths);
        }
        return makeResult(SetupError::Io, "The patch operation failed.");
    }
}

SetupResult recoverPair(const SetupPaths& paths, const CompatibilityTable& table)
{
    try {
        // No journal means no interrupted pair transaction needs repair.
        const auto journalState = inspectPairJournal(paths.journal);
        if (journalState.state == PairJournalState::Missing)
            return makeResult(SetupError::None, {});
        if (journalState.state == PairJournalState::Error)
            return makeResult(SetupError::Io, journalState.message);
        auto lock = acquireLock(paths.journalDirectory);
        if (!lock.valid())
            return makeResult(SetupError::Locked,
                              "Another setup operation holds the setup lock.");
        std::string phase;
        if (!parseJournal(paths, phase))
            return makeResult(SetupError::JournalInvalid, "The setup journal is invalid.");

        bool bothPatched = true;
        std::array<TargetState, 2> states {};
        for (std::size_t index = 0; index < 2; ++index) {
            // Inspect each target again. Recovery never trusts the saved journal phase alone.
            const auto target = inspectTarget(paths.targets[index], table[index]);
            if (target.state == TargetState::Busy)
                return makeResult(SetupError::Busy, "ROLI Studio Player is in use. Close it and retry.");
            if (target.state == TargetState::Unreadable)
                return unreadableResult();
            if (target.state == TargetState::Unsupported)
                return makeResult(SetupError::Unsupported, "A target changed during setup. No file was replaced.");
            states[index] = target.state;
            bothPatched = bothPatched && target.state == TargetState::Patched;
        }
        // A completed pair finishes by removing the now-redundant journal.
        if (bothPatched)
            return deleteJournal(paths);

        // The restore replaces only patched targets. Check them before the first write.
        for (std::size_t index = 0; index < 2; ++index) {
            if (states[index] != TargetState::Patched)
                continue;
            const auto writable = requireWritable(paths.targets[index]);
            if (!writable.ok)
                return writable;
        }

        // A partial pair always returns both files to originals before journal removal.
        const auto restored = restorePair(paths, table);
        if (!restored.ok)
            return restored;
        return deleteJournal(paths);
    } catch (...) {
        return makeResult(SetupError::Io, "Solstice did not recover the setup operation.");
    }
}

} // namespace solstice::setup
