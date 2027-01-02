#include "PackInstaller.h"
#include "SoundpackPaths.h"

#include "Win.h"

#ifdef _WIN32
#include <Windows.h>
#include <bcrypt.h>
#include <Objbase.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cwctype>
#include <cstring>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace solstice::soundpacks {
namespace {

using std::filesystem::path;
using solstice::win::WinResult;

constexpr int journalVersion = 1;
constexpr std::wstring_view journalExtension = L".journal";

#ifdef _WIN32
struct FileHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FileHandle()
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    [[nodiscard]] bool valid() const noexcept { return value != INVALID_HANDLE_VALUE; }
};
#else
struct FileHandle {
    int value = -1;
    ~FileHandle()
    {
        if (value >= 0)
            ::close(value);
    }
    [[nodiscard]] bool valid() const noexcept { return value >= 0; }
};

using DWORD = unsigned long;
constexpr DWORD ERROR_INVALID_NAME = EINVAL;
constexpr DWORD ERROR_REPARSE_POINT_ENCOUNTERED = ELOOP;
constexpr DWORD ERROR_NOT_SUPPORTED = ENOTSUP;
constexpr DWORD ERROR_FUNCTION_FAILED = EIO;
#endif

struct Journal {
    WorkspaceId workspaceId;
    std::uint64_t revision = 0;
    CollisionPolicy collisionPolicy = CollisionPolicy::Reject;
    path relativeTargetPath;
    path stagePath;
    std::string stageDirectoryId;
    std::string stageIdentity;
    std::string oldIdentity;
    std::string backupIdentity;
    std::optional<path> backupPath;
    std::string state;
    std::optional<path> cleanupPath;
    std::string cleanupOutcome;
    path journalPath;
};

WinResult winFailure(DWORD error, std::string message = {})
{
    if (!message.empty())
        return { false, error, std::move(message) };
    return {
        false,
        error,
#ifdef _WIN32
        std::system_category().message(static_cast<int>(error))
#else
        std::generic_category().message(static_cast<int>(error))
#endif
    };
}

PackErrorDetail errorDetail(std::string code, std::string message,
                            path location = {}, std::string field = {})
{
    return { std::move(code), std::move(message), std::move(location), std::move(field) };
}

PackResult makeResult(const FrozenPackPlan& plan, PackStatus status,
                      std::vector<PackErrorDetail> details = {})
{
    return { plan.workspaceId, plan.revision, status, std::move(details) };
}

PackResult makeJournalResult(const Journal& journal, PackStatus status,
                             std::vector<PackErrorDetail> details = {})
{
    return { journal.workspaceId, journal.revision, status, std::move(details) };
}

std::vector<std::byte> bytes(std::string_view text)
{
    std::vector<std::byte> result(text.size());
    if (!text.empty())
        std::memcpy(result.data(), text.data(), text.size());
    return result;
}

std::string hex(std::string_view text)
{
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string output;
    output.reserve(text.size() * 2);
    for (const unsigned char character : text) {
        output.push_back(digits[character >> 4]);
        output.push_back(digits[character & 15]);
    }
    return output;
}

bool decodeHex(std::string_view text, std::string& output)
{
    if ((text.size() & 1U) != 0)
        return false;
    auto digit = [](char value) -> int {
        if (value >= '0' && value <= '9')
            return value - '0';
        if (value >= 'A' && value <= 'F')
            return value - 'A' + 10;
        return -1;
    };
    output.clear();
    output.reserve(text.size() / 2);
    for (std::size_t index = 0; index < text.size(); index += 2) {
        const int high = digit(text[index]);
        const int low = digit(text[index + 1]);
        if (high < 0 || low < 0)
            return false;
        output.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::string pathText(const path& value)
{
    return value.u8string();
}

std::string encodedPath(const path& value)
{
    return hex(pathText(value));
}

bool decodedPath(std::string_view text, path& output)
{
    std::string raw;
    if (!decodeHex(text, raw))
        return false;
    output = std::filesystem::u8path(raw);
    return true;
}

bool equalDigest(std::string left, std::string right)
{
    std::transform(left.begin(), left.end(), left.begin(),
                   [](unsigned char character) { return static_cast<char>(std::toupper(character)); });
    std::transform(right.begin(), right.end(), right.begin(),
                   [](unsigned char character) { return static_cast<char>(std::toupper(character)); });
    return left == right;
}

std::string newUuid()
{
#ifdef _WIN32
    GUID guid {};
    const HRESULT hr = CoCreateGuid(&guid);
    if (FAILED(hr))
        return {};
    std::array<wchar_t, 64> buffer {};
    const int length = StringFromGUID2(guid, buffer.data(), static_cast<int>(buffer.size()));
    std::string output;
    if (length > 2) {
        for (int index = 1; index < length - 2; ++index)
            output.push_back(static_cast<char>(buffer[static_cast<std::size_t>(index)]));
    }
    return output;
#else
    std::array<unsigned char, 16> bytes {};
    const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return {};
    std::size_t got = 0;
    while (got < bytes.size()) {
        const ssize_t n = ::read(fd, bytes.data() + got, bytes.size() - got);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            ::close(fd);
            return {};
        }
        if (n == 0) {
            ::close(fd);
            return {};
        }
        got += static_cast<std::size_t>(n);
    }
    ::close(fd);
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0fu) | 0x40u);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3fu) | 0x80u);
    std::ostringstream out;
    out << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out << '-';
        out << std::setw(2) << static_cast<unsigned>(bytes[i]);
    }
    return out.str();
#endif
}

std::optional<std::uint64_t> parseUnsigned(std::string_view text)
{
    if (text.empty())
        return std::nullopt;
    std::uint64_t value = 0;
    for (const char character : text) {
        if (!std::isdigit(static_cast<unsigned char>(character)))
            return std::nullopt;
        const unsigned digit = static_cast<unsigned>(character - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
            return std::nullopt;
        value = value * 10 + digit;
    }
    return value;
}

bool safeRelativePath(const path& value)
{
    if (value.empty() || value.is_absolute() || value.has_root_name() || value.has_root_directory())
        return false;
    for (const auto& component : value)
        if (!detail::safeWindowsFileNameComponent(component.wstring())
            || component == "." || component == "..")
            return false;
    return true;
}

bool flatSafePath(const path& value)
{
    return safeRelativePath(value) && std::distance(value.begin(), value.end()) == 1;
}

TreeIdentityResult treeIdentity(const path& directory);

bool identityMatches(const path& directory, const std::string& expected)
{
    const auto identity = treeIdentity(directory);
    return identity.ok && identity.identity && identity.identity->value == expected;
}

bool identityErrorIsBusy(const TreeIdentityResult& identity)
{
#ifdef _WIN32
    return identity.error == ERROR_SHARING_VIOLATION ||
           identity.error == ERROR_LOCK_VIOLATION ||
           identity.error == ERROR_ACCESS_DENIED;
#else
    return identity.error == EAGAIN ||
           identity.error == EWOULDBLOCK ||
           identity.error == EBUSY ||
           identity.error == EACCES;
#endif
}

std::optional<std::string> directoryFileId(const path& directory)
{
#ifdef _WIN32
    const HANDLE handle = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return std::nullopt;

    FILE_ID_INFO fileId {};
    const bool read = GetFileInformationByHandleEx(handle, FileIdInfo, &fileId, sizeof(fileId)) != FALSE;
    CloseHandle(handle);
    if (!read)
        return std::nullopt;

    std::ostringstream text;
    text << std::hex << std::uppercase << std::setw(16) << std::setfill('0')
         << fileId.VolumeSerialNumber << ':';
    for (const BYTE byte : fileId.FileId.Identifier)
        text << std::setw(2) << static_cast<unsigned>(byte);
    return text.str();
#else
    struct stat st {};
    if (::stat(directory.c_str(), &st) != 0)
        return std::nullopt;
    std::ostringstream text;
    text << std::hex << std::uppercase << std::setw(16) << std::setfill('0')
         << static_cast<unsigned long long>(st.st_dev) << ':'
         << std::setw(16) << static_cast<unsigned long long>(st.st_ino);
    return text.str();
#endif
}

#ifdef _WIN32
struct Sha256 {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<unsigned char, 32> digest {};
    long status = 0;

    Sha256()
    {
        status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        if (status >= 0)
            status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    }

    ~Sha256()
    {
        if (hash)
            BCryptDestroyHash(hash);
        if (algorithm)
            BCryptCloseAlgorithmProvider(algorithm, 0);
    }

    void add(const void* data, std::size_t size)
    {
        if (status < 0 || size == 0)
            return;
        status = BCryptHashData(hash, const_cast<UCHAR*>(static_cast<const UCHAR*>(data)),
                                static_cast<ULONG>(size), 0);
    }

    std::optional<std::string> finish()
    {
        if (status >= 0)
            status = BCryptFinishHash(hash, digest.data(),
                                      static_cast<ULONG>(digest.size()), 0);
        if (status < 0)
            return std::nullopt;
        static constexpr char digits[] = "0123456789ABCDEF";
        std::string value;
        for (const auto byte : digest) {
            value.push_back(digits[byte >> 4]);
            value.push_back(digits[byte & 15]);
        }
        return value;
    }
};
#else
struct Sha256 {
    std::string buffer;

    void add(const void* data, std::size_t size)
    {
        if (size > 0)
            buffer.append(static_cast<const char*>(data), size);
    }

    std::optional<std::string> finish()
    {
        const auto result = solstice::win::sha256Bytes(buffer);
        if (!result.status.ok)
            return std::nullopt;
        return result.sha256;
    }
};
#endif

TreeIdentityResult treeIdentity(const path& directory)
{
    const auto id = directoryFileId(directory);
    if (!id)
#ifdef _WIN32
        return { false, GetLastError(), "Solstice did not identify the pack directory.", std::nullopt };
#else
        return { false, static_cast<unsigned long>(errno), "Solstice did not identify the pack directory.", std::nullopt };
#endif

    const auto reparse = solstice::win::hasReparsePoint(directory);
    if (!reparse.status.ok)
        return { false, reparse.status.error, reparse.status.message, std::nullopt };
    if (reparse.present)
        return { false, ERROR_REPARSE_POINT_ENCOUNTERED,
                 "A pack directory contains a reparse point.", std::nullopt };

    std::error_code error;
    std::vector<path> files;
    for (std::filesystem::recursive_directory_iterator iterator(directory, error), end;
         iterator != end; iterator.increment(error)) {
        if (error)
            return { false, static_cast<unsigned long>(error.value()), error.message(), std::nullopt };
        const auto status = iterator->symlink_status(error);
        if (error)
            return { false, static_cast<unsigned long>(error.value()), error.message(), std::nullopt };
        if (std::filesystem::is_symlink(status))
            return { false, ERROR_REPARSE_POINT_ENCOUNTERED,
                     "A pack directory contains a symbolic link.", std::nullopt };
        if (std::filesystem::is_regular_file(status))
            files.push_back(iterator->path());
        else if (!std::filesystem::is_directory(status))
            return { false, ERROR_NOT_SUPPORTED,
                     "A pack directory contains an unsupported file.", std::nullopt };
    }
    if (error)
        return { false, static_cast<unsigned long>(error.value()), error.message(), std::nullopt };
    std::sort(files.begin(), files.end(),
              [](const path& left, const path& right) {
                  return detail::soundpackPathKey(left) < detail::soundpackPathKey(right);
              });

    Sha256 hash;
    for (const auto& file : files) {
        const auto relative = std::filesystem::relative(file, directory, error);
        if (error)
            return { false, static_cast<unsigned long>(error.value()), error.message(), std::nullopt };
        const std::wstring name = relative.generic_wstring();
        hash.add(name.data(), name.size() * sizeof(wchar_t));
        hash.add(L"\0", sizeof(wchar_t));
        const auto fileHash = solstice::win::sha256File(file);
        if (!fileHash.status.ok)
            return { false, fileHash.status.error, fileHash.status.message, std::nullopt };
        hash.add(fileHash.sha256.data(), fileHash.sha256.size());
    }
    const auto digest = hash.finish();
    if (!digest)
        return { false, ERROR_FUNCTION_FAILED, "Solstice did not hash the pack tree.", std::nullopt };
    return { true, 0, {}, TargetIdentity { *id + ";" + *digest } };
}

std::optional<std::size_t> regularFileCount(const path& directory)
{
    std::error_code error;
    std::size_t count = 0;
    for (std::filesystem::recursive_directory_iterator iterator(directory, error), end;
         iterator != end; iterator.increment(error)) {
        if (error)
            return std::nullopt;
        if (iterator->is_regular_file(error) && !error)
            ++count;
        if (error)
            return std::nullopt;
    }
    return error ? std::optional<std::size_t>{} : count;
}

std::optional<std::string> fileDigest(const path& file)
{
    const auto result = solstice::win::sha256File(file);
    if (!result.status.ok)
        return std::nullopt;
    return result.sha256;
}

bool directoryExists(const path& directory)
{
    std::error_code error;
    return std::filesystem::is_directory(directory, error);
}

bool pathExists(const path& value)
{
    std::error_code error;
    return std::filesystem::exists(value, error);
}

WinResult createDirectories(const path& directory)
{
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error)
        return winFailure(static_cast<DWORD>(error.value()), error.message());
    return { true, 0, {} };
}

WinResult flushDirectory(const path& directory)
{
#ifdef _WIN32
    FileHandle handle;
    handle.value = CreateFileW(directory.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle.value == INVALID_HANDLE_VALUE)
        return winFailure(GetLastError());
    if (!FlushFileBuffers(handle.value))
        return winFailure(GetLastError());
    return { true, 0, {} };
#else
    FileHandle handle;
    handle.value = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (!handle.valid())
        return winFailure(static_cast<DWORD>(errno));
    if (::fsync(handle.value) != 0)
        return winFailure(static_cast<DWORD>(errno));
    return { true, 0, {} };
#endif
}

FileHandle openDirectory(const path& directory)
{
    FileHandle handle;
#ifdef _WIN32
    handle.value = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
#else
    handle.value = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
#endif
    return handle;
}

WinResult moveDirectory(const path& source, const path& destination)
{
    auto sourceParent = openDirectory(source.parent_path());
    auto destinationParent = openDirectory(destination.parent_path());
    if (!sourceParent.valid() || !destinationParent.valid())
#ifdef _WIN32
        return winFailure(GetLastError());
    if (MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
        return { true, 0, {} };
    return winFailure(GetLastError());
#else
        return winFailure(static_cast<DWORD>(errno));
#ifdef __APPLE__
    if (::renamex_np(source.c_str(), destination.c_str(), RENAME_EXCL) == 0) {
#else
    if (::renameat2(AT_FDCWD, source.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE) == 0) {
#endif
        flushDirectory(source.parent_path());
        flushDirectory(destination.parent_path());
        return { true, 0, {} };
    }
    return winFailure(static_cast<DWORD>(errno));
#endif
}

WinResult removeJournal(const Journal& journal)
{
#ifdef _WIN32
    if (DeleteFileW(journal.journalPath.c_str()))
        return flushDirectory(journal.journalPath.parent_path());
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return { true, 0, {} };
    return winFailure(error);
#else
    if (::unlink(journal.journalPath.c_str()) == 0)
        return flushDirectory(journal.journalPath.parent_path());
    if (errno == ENOENT || errno == ENOTDIR)
        return { true, 0, {} };
    return winFailure(static_cast<DWORD>(errno));
#endif
}

std::string journalText(const Journal& journal)
{
    auto policy = [](CollisionPolicy value) {
        switch (value) {
        case CollisionPolicy::Replace: return "replace";
        case CollisionPolicy::Skip: return "skip";
        case CollisionPolicy::Reject: return "reject";
        }
        return "reject";
    };
    std::ostringstream output;
    output << "format=" << journalVersion << '\n'
           << "workspace=" << hex(journal.workspaceId) << '\n'
           << "revision=" << journal.revision << '\n'
           << "policy=" << policy(journal.collisionPolicy) << '\n'
           << "target=" << encodedPath(journal.relativeTargetPath) << '\n'
           << "stage=" << encodedPath(journal.stagePath) << '\n'
           << "stage-directory-id=" << journal.stageDirectoryId << '\n'
           << "stage-identity=" << journal.stageIdentity << '\n'
           << "old-identity=" << journal.oldIdentity << '\n'
           << "backup-identity=" << journal.backupIdentity << '\n'
           << "state=" << journal.state << '\n';
    if (journal.cleanupPath)
        output << "cleanup=" << encodedPath(*journal.cleanupPath) << '\n'
               << "cleanup-outcome=" << journal.cleanupOutcome << '\n';
    if (journal.backupPath)
        output << "backup=" << encodedPath(*journal.backupPath) << '\n';
    return output.str();
}

WinResult writeJournal(Journal& journal)
{
    return solstice::win::writeFileDurable(journal.journalPath, bytes(journalText(journal)));
}

bool readAll(const path& file, std::string& text)
{
#ifdef _WIN32
    const HANDLE input = CreateFileW(file.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (input == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER length {};
    if (!GetFileSizeEx(input, &length) || length.QuadPart < 0 ||
        length.QuadPart > static_cast<LONGLONG>(std::numeric_limits<std::uint32_t>::max())) {
        CloseHandle(input);
        return false;
    }
    text.resize(static_cast<std::size_t>(length.QuadPart));
    std::size_t offset = 0;
    while (offset < text.size()) {
        DWORD read = 0;
        const DWORD wanted = static_cast<DWORD>(std::min<std::size_t>(
            text.size() - offset, std::numeric_limits<DWORD>::max()));
        if (!ReadFile(input, text.data() + offset, wanted, &read, nullptr) || read == 0) {
            CloseHandle(input);
            return false;
        }
        offset += read;
    }
    CloseHandle(input);
    return true;
#else
    const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || st.st_size < 0
        || static_cast<unsigned long long>(st.st_size) > std::numeric_limits<std::uint32_t>::max()) {
        ::close(fd);
        return false;
    }
    text.resize(static_cast<std::size_t>(st.st_size));
    std::size_t offset = 0;
    while (offset < text.size()) {
        const ssize_t n = ::read(fd, text.data() + offset, text.size() - offset);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            ::close(fd);
            return false;
        }
        if (n == 0) {
            ::close(fd);
            return false;
        }
        offset += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return true;
#endif
}

bool parseJournal(const path& file, Journal& journal)
{
    const auto reparse = solstice::win::hasReparsePoint(file);
    if (!reparse.status.ok || reparse.present)
        return false;
    std::string text;
    if (!readAll(file, text))
        return false;
    std::map<std::string, std::string> values;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto separator = line.find('=');
        if (separator == std::string::npos ||
            !values.emplace(line.substr(0, separator), line.substr(separator + 1)).second)
            return false;
    }
    const auto format = parseUnsigned(values["format"]);
    const auto revision = parseUnsigned(values["revision"]);
    if (!format || *format != journalVersion || !revision)
        return false;
    if (!decodeHex(values["workspace"], journal.workspaceId) || journal.workspaceId.empty())
        return false;
    journal.revision = *revision;
    if (values["policy"] == "replace")
        journal.collisionPolicy = CollisionPolicy::Replace;
    else if (values["policy"] == "skip")
        journal.collisionPolicy = CollisionPolicy::Skip;
    else if (values["policy"] == "reject")
        journal.collisionPolicy = CollisionPolicy::Reject;
    else
        return false;
    if (!decodedPath(values["target"], journal.relativeTargetPath) ||
        !flatSafePath(journal.relativeTargetPath) ||
        !decodedPath(values["stage"], journal.stagePath))
        return false;
    journal.stageDirectoryId = values["stage-directory-id"];
    journal.stageIdentity = values["stage-identity"];
    journal.oldIdentity = values["old-identity"];
    journal.backupIdentity = values["backup-identity"];
    journal.state = values["state"];
    if (values.count("backup") != 0) {
        path backup;
        if (!decodedPath(values["backup"], backup))
            return false;
        journal.backupPath = std::move(backup);
    }
    if (values.count("cleanup") != 0) {
        path cleanup;
        if (!decodedPath(values["cleanup"], cleanup))
            return false;
        journal.cleanupPath = std::move(cleanup);
        journal.cleanupOutcome = values["cleanup-outcome"];
        if (journal.cleanupOutcome != "stage-error" &&
            journal.cleanupOutcome != "rolled-back")
            return false;
    }
    if (journal.stageDirectoryId.empty() ||
        (journal.state != "staging" && journal.state != "backup-intent" &&
         journal.state != "publish-intent" && journal.state != "committed" &&
         journal.state != "restore-intent" && journal.state != "cleanup-intent" &&
         journal.state != "cleanup"))
        return false;
    if ((journal.state == "cleanup-intent" || journal.state == "cleanup") !=
        journal.cleanupPath.has_value())
        return false;
    journal.journalPath = file;
    return true;
}

bool inside(const path& child, const path& parent)
{
    const std::wstring childPath = detail::soundpackPathKey(child);
    const std::wstring parentPath = detail::soundpackPathKey(parent);
    if (childPath.size() <= parentPath.size() || childPath.compare(0, parentPath.size(), parentPath) != 0)
        return false;
    return childPath[parentPath.size()] == L'\\';
}

bool validRootPaths(const SoundpackInstallPaths& paths)
{
    return !paths.installRoot.empty() && !paths.holdingRoot.empty() &&
           !paths.installRoot.is_relative() && !paths.holdingRoot.is_relative() &&
           detail::sameSoundpackPath(
               paths.holdingRoot, paths.installRoot.parent_path() / ".solstice-soundpacks") &&
           !detail::sameSoundpackPath(paths.installRoot, paths.holdingRoot);
}

FileHandle acquireLock(const SoundpackInstallPaths& paths)
{
    FileHandle lock;
#ifdef _WIN32
    lock.value = CreateFileW((paths.holdingRoot / "install.lock").c_str(),
        GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
#else
    const int fd = ::open((paths.holdingRoot / "install.lock").c_str(),
                          O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) {
        if (::flock(fd, LOCK_EX | LOCK_NB) == 0)
            lock.value = fd;
        else
            ::close(fd);
    }
#endif
    return lock;
}

WinResult prepareRoots(const SoundpackInstallPaths& paths)
{
    if (!validRootPaths(paths))
        return winFailure(ERROR_INVALID_NAME, "The Soundpack roots are invalid.");
    for (const path directory : {
             paths.installRoot, paths.holdingRoot,
             paths.holdingRoot / "stages",
             paths.holdingRoot / "journals",
             paths.holdingRoot / "backups" }) {
        const auto beforeCreate = solstice::win::hasReparsePoint(directory);
        if (!beforeCreate.status.ok)
            return beforeCreate.status;
        if (beforeCreate.present)
            return winFailure(ERROR_REPARSE_POINT_ENCOUNTERED,
                              "A Soundpack root contains a reparse point.");
        const auto created = createDirectories(directory);
        if (!created.ok)
            return created;
        const auto reparse = solstice::win::hasReparsePoint(directory);
        if (!reparse.status.ok)
            return reparse.status;
        if (reparse.present)
            return winFailure(ERROR_REPARSE_POINT_ENCOUNTERED,
                              "A Soundpack root contains a reparse point.");
    }
    return { true, 0, {} };
}

path newStagePath(const SoundpackInstallPaths& paths)
{
    return paths.holdingRoot / "stages" / newUuid();
}

path newJournalPath(const SoundpackInstallPaths& paths)
{
    return paths.holdingRoot / "journals" / (newUuid() + ".journal");
}

bool journalPathsValid(const Journal& journal, const SoundpackInstallPaths& paths)
{
    return flatSafePath(journal.relativeTargetPath) &&
           inside(journal.stagePath, paths.holdingRoot / "stages") &&
           flatSafePath(journal.stagePath.filename()) &&
           (!journal.backupPath ||
            (inside(*journal.backupPath, paths.holdingRoot / "backups") &&
             flatSafePath(journal.backupPath->filename()))) &&
           (!journal.cleanupPath ||
            (inside(*journal.cleanupPath, paths.holdingRoot / "stages") &&
             flatSafePath(journal.cleanupPath->filename())));
}

bool validFrozenFile(const FrozenFile& file)
{
    if (!safeRelativePath(std::filesystem::u8path(file.relativePath)) ||
        file.relativePath.find('\\') != std::string::npos || file.digest.empty())
        return false;
    return file.generatedBytes.has_value() != file.pinnedAsset.valid();
}

std::optional<path> resolvedBackupPath(const SoundpackInstallPaths& paths,
                                       const FrozenPackPlan& plan)
{
    if (!plan.plannedBackupPath)
        return std::nullopt;
    path backup = *plan.plannedBackupPath;
    if (backup.is_relative())
        backup = paths.holdingRoot / "backups" / backup;
    backup = backup.lexically_normal();
    if (!inside(backup, paths.holdingRoot / "backups") || !flatSafePath(backup.filename()))
        return std::nullopt;
    return backup;
}

PackResult validatePlan(const SoundpackInstallPaths& paths, const FrozenPackPlan& plan,
                        const std::vector<ReplacementApproval>& approvals)
{
    if (plan.workspaceId.empty() || plan.files.empty() || !flatSafePath(plan.relativeTargetPath))
        return makeResult(plan, PackStatus::InvalidInput, {
            errorDetail("invalid-plan", "The frozen pack plan is not valid.",
                   plan.relativeTargetPath)
        });

    std::set<std::wstring> names;
    std::map<std::wstring, std::wstring> componentSpellings;
    for (const auto& file : plan.files) {
        if (!validFrozenFile(file)) {
            return makeResult(plan, PackStatus::InvalidInput, {
                errorDetail("invalid-file", "A frozen file is not valid.",
                            std::filesystem::u8path(file.relativePath),
                       file.relativePath)
            });
        }
        const auto relativePath = std::filesystem::u8path(file.relativePath);
        const auto key = detail::foldWindowsText(relativePath.generic_wstring());
        if (!key || !names.insert(*key).second)
            return makeResult(plan, PackStatus::InvalidInput, {
                errorDetail("path-alias", "Two frozen files use the same Windows path.",
                       relativePath, file.relativePath)
            });
        path componentPath;
        for (const auto& component : relativePath) {
            componentPath /= component;
            const std::wstring spelling = componentPath.generic_wstring();
            const auto canonical = detail::foldWindowsText(spelling);
            if (!canonical)
                return makeResult(plan, PackStatus::InvalidInput, {
                    errorDetail("path-fold", "Solstice did not compare the frozen path.",
                                componentPath, file.relativePath)
                });
            const auto existing = componentSpellings.find(*canonical);
            if (existing != componentSpellings.end() && existing->second != spelling)
                return makeResult(plan, PackStatus::InvalidInput, {
                    errorDetail("path-alias",
                                "Frozen paths use different case for one Windows component.",
                                componentPath, file.relativePath)
                });
            componentSpellings.emplace(*canonical, spelling);
        }
    }

    if (plan.expectedTargetIdentity) {
        if (plan.collisionPolicy != CollisionPolicy::Replace ||
            !resolvedBackupPath(paths, plan))
            return makeResult(plan, PackStatus::InvalidInput, {
                errorDetail("invalid-replacement", "The replacement backup plan is not valid.")
            });
        const auto approval = std::find_if(approvals.begin(), approvals.end(),
            [&](const ReplacementApproval& value) {
                return value.workspaceId == plan.workspaceId && value.revision == plan.revision;
            });
        if (approval == approvals.end() || !approval->approved ||
            approval->targetIdentity.value != plan.expectedTargetIdentity->value)
            return makeResult(plan, PackStatus::InvalidInput, {
                errorDetail("replacement-not-approved", "The replacement was not approved.")
            });
    } else if (plan.plannedBackupPath) {
        return makeResult(plan, PackStatus::InvalidInput, {
            errorDetail("invalid-backup", "A new pack cannot reserve a backup path.")
        });
    }
    return { plan.workspaceId, plan.revision, PackStatus::InvalidInput, {} };
}

bool fault(const InstallFaultHook& hook, InstallFault point)
{
    return hook && hook(point);
}

PackResult stagePack(const FrozenPackPlan& plan,
                     Journal& journal)
{
    std::error_code error;
    std::filesystem::create_directory(journal.stagePath, error);
    if (error)
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("stage-create", error.message(), journal.stagePath)
        });
    const auto id = directoryFileId(journal.stagePath);
    if (!id)
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("stage-identity", "Solstice did not identify the stage directory.",
                   journal.stagePath)
        });
    journal.stageDirectoryId = *id;
    journal.state = "staging";
    if (!writeJournal(journal).ok)
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("journal-write", "Solstice did not save the staging journal.",
                   journal.journalPath)
        });

    for (const auto& file : plan.files) {
        const path destination = journal.stagePath /
            std::filesystem::u8path(file.relativePath);
        const auto parents = createDirectories(destination.parent_path());
        if (!parents.ok)
            return makeResult(plan, PackStatus::StageError, {
                errorDetail("stage-directory", parents.message, destination.parent_path())
            });
        const auto written = file.generatedBytes
            ? solstice::win::writeFileDurable(destination, *file.generatedBytes)
            : solstice::win::copyFileDurable(file.pinnedAsset.path(), destination);
        if (!written.ok)
            return makeResult(plan, PackStatus::StageError, {
                errorDetail(written.busy() ? "busy" : "stage-write",
                       "Solstice did not stage a pack file.", destination)
            });
        const auto digest = fileDigest(destination);
        if (!digest || !equalDigest(*digest, file.digest))
            return makeResult(plan, PackStatus::StageError, {
                errorDetail("digest-changed", "A staged file differs from the frozen plan.",
                       destination)
            });
    }
    const auto stage = flushDirectory(journal.stagePath);
    if (!stage.ok)
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("stage-flush", "Solstice did not flush the staged pack.", journal.stagePath)
        });
    const auto identity = treeIdentity(journal.stagePath);
    if (!identity.ok || !identity.identity)
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("stage-identity", identity.message, journal.stagePath)
        });
    const auto fileCount = regularFileCount(journal.stagePath);
    if (!fileCount || *fileCount != plan.files.size())
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("stage-count", "The staged file count differs from the frozen plan.",
                   journal.stagePath)
        });
    journal.stageIdentity = identity.identity->value;
    return {};
}

enum class CleanupResult {
    Complete,
    Interrupted,
    Failed
};

CleanupResult prepareStageCleanup(Journal& journal,
                                  PackStatus outcome, const InstallFaultHook& hook)
{
    if (journal.state != "cleanup-intent" && journal.state != "cleanup") {
        if (!pathExists(journal.stagePath))
            return CleanupResult::Complete;
        const auto currentId = directoryFileId(journal.stagePath);
        if (!currentId || *currentId != journal.stageDirectoryId)
            return CleanupResult::Failed;
        if (!journal.stageIdentity.empty() &&
            !identityMatches(journal.stagePath, journal.stageIdentity))
            return CleanupResult::Failed;
        journal.cleanupPath = journal.stagePath.parent_path() /
            (journal.stagePath.filename().wstring() + L".cleanup");
        journal.cleanupOutcome = outcome == PackStatus::RolledBack
            ? "rolled-back" : "stage-error";
        journal.state = "cleanup-intent";
        if (!writeJournal(journal).ok)
            return CleanupResult::Failed;
    }

    if (!journal.cleanupPath)
        return CleanupResult::Failed;
    if (journal.state == "cleanup-intent") {
        const bool stagePresent = pathExists(journal.stagePath);
        const bool cleanupPresent = pathExists(*journal.cleanupPath);
        if (stagePresent && cleanupPresent)
            return CleanupResult::Failed;
        if (stagePresent) {
            const auto currentId = directoryFileId(journal.stagePath);
            if (!currentId || *currentId != journal.stageDirectoryId ||
                (!journal.stageIdentity.empty() &&
                 !identityMatches(journal.stagePath, journal.stageIdentity)))
                return CleanupResult::Failed;
            if (!moveDirectory(journal.stagePath, *journal.cleanupPath).ok)
                return CleanupResult::Failed;
        }
        if (cleanupPresent || pathExists(*journal.cleanupPath)) {
            const auto cleanupId = directoryFileId(*journal.cleanupPath);
            if (!cleanupId || *cleanupId != journal.stageDirectoryId)
                return CleanupResult::Failed;
        }
        journal.state = "cleanup";
        if (!writeJournal(journal).ok)
            return CleanupResult::Failed;
    }

    if (fault(hook, InstallFault::AfterStageCleanupMove))
        return CleanupResult::Interrupted;
    if (pathExists(*journal.cleanupPath)) {
        const auto cleanupId = directoryFileId(*journal.cleanupPath);
        if (!cleanupId || *cleanupId != journal.stageDirectoryId)
            return CleanupResult::Failed;
        std::error_code error;
        std::filesystem::remove_all(*journal.cleanupPath, error);
        if (error)
            return CleanupResult::Failed;
    }
    return CleanupResult::Complete;
}

PackResult finishStageCleanup(Journal& journal, PackStatus outcome,
                              const InstallFaultHook& hook)
{
    const auto cleanup = prepareStageCleanup(journal, outcome, hook);
    if (cleanup != CleanupResult::Complete)
        return makeJournalResult(journal, PackStatus::RecoveryRequired, {
            errorDetail(cleanup == CleanupResult::Interrupted ? "cleanup-fault" : "cleanup",
                        "The staged pack cleanup did not finish.",
                        journal.cleanupPath ? *journal.cleanupPath : journal.stagePath)
        });
    const auto removed = removeJournal(journal);
    return removed.ok
        ? makeJournalResult(journal, outcome)
        : makeJournalResult(journal, PackStatus::RecoveryRequired, {
            errorDetail("journal-remove", "Solstice did not clear the pack journal.",
                        journal.journalPath)
        });
}

PackResult cleanUnmoved(const FrozenPackPlan& plan, Journal& journal, PackStatus status,
                        const InstallFaultHook& hook,
                        std::vector<PackErrorDetail> details = {})
{
    const auto cleanup = prepareStageCleanup(journal, status, hook);
    if (cleanup != CleanupResult::Complete)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail(cleanup == CleanupResult::Interrupted ? "cleanup-fault" : "cleanup",
                        "The staged pack cleanup did not finish.",
                        journal.cleanupPath ? *journal.cleanupPath : journal.stagePath)
        });
    const auto removed = removeJournal(journal);
    if (!removed.ok)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("journal-remove", "Solstice did not clear the pack journal.",
                   journal.journalPath)
        });
    return makeResult(plan, status, std::move(details));
}

PackResult restoreAfterFailure(const FrozenPackPlan& plan, Journal& journal,
                               const path& target,
                               const InstallFaultHook& hook)
{
    journal.state = "restore-intent";
    if (!writeJournal(journal).ok)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("restore-journal", "Solstice did not save restore intent.",
                   journal.journalPath)
        });
    if (fault(hook, InstallFault::BeforeRestoreMove))
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("fault", "The restore stopped before its move.", target)
        });

    if (!journal.backupPath || pathExists(target))
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("restore-state", "The backup or target state is unexpected.",
                   journal.backupPath ? *journal.backupPath : journal.stagePath)
        });
    const auto restored = moveDirectory(*journal.backupPath, target);
    if (!restored.ok)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail(restored.busy() ? "busy" : "restore", "Solstice did not restore the old pack.",
                   *journal.backupPath)
        });
    if (fault(hook, InstallFault::AfterRestoreMove))
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("fault", "The restore stopped after its move.", target)
        });
    if (!identityMatches(target, journal.backupIdentity))
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("restore-identity", "The restored pack does not match its journal.",
                   target)
        });
    return cleanUnmoved(plan, journal, PackStatus::RolledBack, hook);
}

PackResult installOne(const SoundpackInstallPaths& paths, const FrozenPackPlan& plan,
                      const std::vector<ReplacementApproval>& approvals,
                      const InstallFaultHook& hook)
{
    const auto invalid = validatePlan(paths, plan, approvals);
    if (!invalid.details.empty())
        return invalid;

    const path target = paths.installRoot / plan.relativeTargetPath;
    const bool targetPresent = pathExists(target);
    if (plan.expectedTargetIdentity) {
        if (!targetPresent)
            return makeResult(plan, PackStatus::PreviewChanged, {
                errorDetail("target-changed", "The install target changed after approval.", target)
            });
        const auto currentIdentity = treeIdentity(target);
        if (!currentIdentity.ok || !currentIdentity.identity)
            return makeResult(plan, identityErrorIsBusy(currentIdentity)
                ? PackStatus::StageError : PackStatus::PreviewChanged, {
                errorDetail(identityErrorIsBusy(currentIdentity) ? "busy" : "target-read",
                            identityErrorIsBusy(currentIdentity)
                                ? "The install target is busy."
                                : "Solstice did not inspect the install target.",
                            target)
            });
        if (currentIdentity.identity->value != plan.expectedTargetIdentity->value)
            return makeResult(plan, PackStatus::PreviewChanged, {
                errorDetail("target-changed", "The install target changed after approval.", target)
            });
    } else if (targetPresent) {
        if (plan.collisionPolicy == CollisionPolicy::Skip)
            return makeResult(plan, PackStatus::Skipped, {});
        return makeResult(plan, PackStatus::PreviewChanged, {
            errorDetail("target-created", "The install target appeared after approval.", target)
        });
    }

    Journal journal;
    journal.workspaceId = plan.workspaceId;
    journal.revision = plan.revision;
    journal.collisionPolicy = plan.collisionPolicy;
    journal.relativeTargetPath = plan.relativeTargetPath;
    journal.stagePath = newStagePath(paths);
    journal.journalPath = newJournalPath(paths);
    journal.backupPath = resolvedBackupPath(paths, plan);
    if (journal.stagePath.filename().empty() || journal.journalPath.filename().empty())
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("name-create", "Solstice did not create transaction names.", paths.holdingRoot)
        });
    if (journal.backupPath && pathExists(*journal.backupPath))
        return makeResult(plan, PackStatus::PreviewChanged, {
            errorDetail("backup-exists", "The planned backup path already exists.",
                   *journal.backupPath)
        });

    const auto stageFailure = stagePack(plan, journal);
    if (!stageFailure.details.empty())
        return cleanUnmoved(plan, journal, stageFailure.status, hook, stageFailure.details);

    if (plan.expectedTargetIdentity) {
        if (!identityMatches(target, plan.expectedTargetIdentity->value))
            return cleanUnmoved(plan, journal, PackStatus::PreviewChanged, hook, {
                errorDetail("target-changed", "The install target changed during staging.",
                            target)
            });
        journal.state = "backup-intent";
        journal.oldIdentity = plan.expectedTargetIdentity->value;
        if (!writeJournal(journal).ok)
            return cleanUnmoved(plan, journal, PackStatus::StageError, hook);
        if (fault(hook, InstallFault::BeforeBackupMove))
            return makeResult(plan, PackStatus::StageError, {
                errorDetail("fault", "The install stopped before the backup move.", target)
            });
        const auto backedUp = moveDirectory(target, *journal.backupPath);
        if (!backedUp.ok)
            return cleanUnmoved(plan, journal, PackStatus::StageError, hook, {
                errorDetail(backedUp.busy() ? "busy" : "backup",
                            "Solstice did not move the old pack to backup.", target)
            });
        const auto backupIdentity = treeIdentity(*journal.backupPath);
        if (!backupIdentity.ok || !backupIdentity.identity ||
            backupIdentity.identity->value != journal.oldIdentity) {
            journal.state = "restore-intent";
            writeJournal(journal);
            return makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("backup-identity", "The backup does not match the approved pack.",
                       *journal.backupPath)
            });
        }
        journal.backupIdentity = backupIdentity.identity->value;
        if (!writeJournal(journal).ok)
            return makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("journal-write", "Solstice did not save the backup state.",
                       journal.journalPath)
            });
        if (fault(hook, InstallFault::AfterBackupMove))
            return makeResult(plan, PackStatus::StageError, {
                errorDetail("fault", "The install stopped after the backup move.",
                       *journal.backupPath)
            });
    }

    journal.state = "publish-intent";
    if (!writeJournal(journal).ok) {
        if (journal.backupPath)
            return restoreAfterFailure(plan, journal, target, hook);
        return cleanUnmoved(plan, journal, PackStatus::StageError, hook, {
            errorDetail("journal-write", "Solstice did not save publish intent.",
                        journal.journalPath)
        });
    }
    if (pathExists(target) || !identityMatches(journal.stagePath, journal.stageIdentity)) {
        if (journal.backupPath)
            return restoreAfterFailure(plan, journal, target, hook);
        return cleanUnmoved(plan, journal, PackStatus::PreviewChanged, hook, {
            errorDetail("target-created", "The target changed before publication.", target)
        });
    }
    if (fault(hook, InstallFault::BeforePublishMove))
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("fault", "The install stopped before the publish move.", target)
        });
    const auto published = moveDirectory(journal.stagePath, target);
    if (!published.ok) {
        if (journal.backupPath)
            return restoreAfterFailure(plan, journal, target, hook);
        return cleanUnmoved(plan, journal, PackStatus::StageError, hook, {
            errorDetail(published.busy() ? "busy" : "publish",
                        "Solstice did not publish the staged pack.", target)
        });
    }
    if (fault(hook, InstallFault::AfterPublishMove))
        return makeResult(plan, PackStatus::StageError, {
            errorDetail("fault", "The install stopped after the publish move.", target)
        });
    if (!identityMatches(target, journal.stageIdentity))
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("published-tree", "The published pack does not match the staged pack.", target)
        });
    journal.state = "committed";
    if (!writeJournal(journal).ok)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("journal-write", "Solstice did not commit the pack journal.",
                   journal.journalPath)
        });
    const auto cleared = removeJournal(journal);
    if (!cleared.ok)
        return makeResult(plan, PackStatus::RecoveryRequired, {
            errorDetail("journal-remove", "Solstice did not clear the pack journal.",
                   journal.journalPath)
        });
    return makeResult(plan, PackStatus::Installed, {});
}

PackResult recoverJournal(const SoundpackInstallPaths& paths, Journal journal,
                          const InstallFaultHook& hook)
{
    if (!journalPathsValid(journal, paths))
        return makeJournalResult(journal, PackStatus::RecoveryRequired, {
            errorDetail("journal-path", "The Soundpack journal contains an unsafe path.",
                   journal.journalPath)
        });
    const path target = paths.installRoot / journal.relativeTargetPath;
    const bool targetPresent = directoryExists(target);
    const bool stagePresent = directoryExists(journal.stagePath);
    const bool backupPresent = journal.backupPath && directoryExists(*journal.backupPath);

    if (journal.state == "cleanup-intent" || journal.state == "cleanup") {
        const PackStatus outcome = journal.cleanupOutcome == "rolled-back"
            ? PackStatus::RolledBack : PackStatus::StageError;
        return finishStageCleanup(journal, outcome, hook);
    }

    if (journal.state == "staging") {
        return finishStageCleanup(journal, PackStatus::StageError, hook);
    }

    if (journal.state == "backup-intent") {
        if (targetPresent && !backupPresent &&
            identityMatches(target, journal.oldIdentity)) {
            return finishStageCleanup(journal, PackStatus::RolledBack, hook);
        }
        if (!targetPresent && backupPresent &&
            identityMatches(*journal.backupPath, journal.oldIdentity)) {
            journal.state = "restore-intent";
            journal.backupIdentity = journal.oldIdentity;
            if (!writeJournal(journal).ok)
                return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                    errorDetail("restore-journal", "Solstice did not save restore intent.",
                           journal.journalPath)
                });
            return recoverJournal(paths, std::move(journal), hook);
        }
        return makeJournalResult(journal, PackStatus::RecoveryRequired, {
            errorDetail("unexpected-state", "The backup state does not match its journal.", target)
        });
    }

    if (journal.state == "publish-intent" || journal.state == "committed") {
        if (!journal.stageIdentity.empty() && targetPresent &&
            identityMatches(target, journal.stageIdentity)) {
            if (journal.state != "committed") {
                journal.state = "committed";
                if (!writeJournal(journal).ok)
                    return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                        errorDetail("journal-write", "Solstice did not commit recovered publication.",
                               journal.journalPath)
                    });
            }
            const auto cleared = removeJournal(journal);
            return cleared.ok
                ? makeJournalResult(journal, PackStatus::Installed)
                : makeJournalResult(journal, PackStatus::RecoveryRequired, {
                    errorDetail("journal-remove", "Solstice did not clear the pack journal.",
                           journal.journalPath)
                });
        }

        if (journal.state == "committed")
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail("committed-tree-changed",
                            "The committed pack no longer matches its journal.", target)
            });

        if (journal.backupPath && !targetPresent && backupPresent &&
            identityMatches(*journal.backupPath, journal.oldIdentity)) {
            journal.state = "restore-intent";
            journal.backupIdentity = journal.oldIdentity;
            if (!writeJournal(journal).ok)
                return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                    errorDetail("restore-journal", "Solstice did not save restore intent.",
                           journal.journalPath)
                });
            return recoverJournal(paths, std::move(journal), hook);
        }

        if (!journal.backupPath && !targetPresent && stagePresent &&
            identityMatches(journal.stagePath, journal.stageIdentity)) {
            return finishStageCleanup(journal, PackStatus::StageError, hook);
        }
        return makeJournalResult(journal, PackStatus::RecoveryRequired, {
            errorDetail("unexpected-state", "The published or backup tree is unexpected.", target)
        });
    }

    if (journal.state == "restore-intent") {
        if (targetPresent && !backupPresent &&
            identityMatches(target, journal.backupIdentity)) {
            return finishStageCleanup(journal, PackStatus::RolledBack, hook);
        }
        if (targetPresent || !backupPresent || !journal.backupPath ||
            !identityMatches(*journal.backupPath, journal.backupIdentity))
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail("unexpected-state", "The restore state does not match its journal.", target)
            });
        if (fault(hook, InstallFault::BeforeRestoreMove))
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail("fault", "Recovery stopped before the restore move.", *journal.backupPath)
            });
        const auto restored = moveDirectory(*journal.backupPath, target);
        if (!restored.ok)
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail(restored.busy() ? "busy" : "restore",
                       "Solstice did not restore the old pack.", *journal.backupPath)
            });
        if (fault(hook, InstallFault::AfterRestoreMove))
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail("fault", "Recovery stopped after the restore move.", target)
            });
        if (!identityMatches(target, journal.backupIdentity))
            return makeJournalResult(journal, PackStatus::RecoveryRequired, {
                errorDetail("restore-identity", "The restored pack differs from its journal.", target)
            });
        return finishStageCleanup(journal, PackStatus::RolledBack, hook);
    }

    return makeJournalResult(journal, PackStatus::RecoveryRequired, {
        errorDetail("journal-state", "The Soundpack journal state is not valid.", journal.journalPath)
    });
}

struct JournalFilesResult {
    std::vector<path> files;
    std::error_code error;
};

JournalFilesResult journalFiles(const path& directory)
{
    JournalFilesResult result;
    for (std::filesystem::directory_iterator iterator(directory, result.error), end;
         iterator != end; iterator.increment(result.error)) {
        if (result.error)
            return result;
        if (iterator->path().extension() == journalExtension)
            result.files.push_back(iterator->path());
    }
    std::sort(result.files.begin(), result.files.end());
    return result;
}

} // namespace

SoundpackInstallPathsResult defaultInstallPaths()
{
    const auto publicDocuments = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!publicDocuments.status.ok)
        return { false, publicDocuments.status.message, {} };
    return { true, {}, installPaths(publicDocuments.path / "ROLI" / "Soundpacks") };
}

SoundpackInstallPaths installPaths(const path& installRoot)
{
    return { installRoot, installRoot.parent_path() / ".solstice-soundpacks" };
}

TreeIdentityResult inspectTreeIdentity(const path& directory)
{
    return treeIdentity(directory);
}

std::vector<PackResult> installSoundpacks(const SoundpackInstallPaths& paths,
                                          const InstallSnapshot& snapshot,
                                          const InstallFaultHook& faultHook)
{
    std::vector<PackResult> results;
    const auto roots = prepareRoots(paths);
    if (!roots.ok) {
        for (const auto& plan : snapshot.plans)
            results.push_back(makeResult(plan, PackStatus::StageError, {
                errorDetail("roots", roots.message, paths.holdingRoot)
            }));
        return results;
    }
    auto lock = acquireLock(paths);
    if (!lock.valid()) {
        for (const auto& plan : snapshot.plans)
            results.push_back(makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("locked", "Another Soundpack operation holds the install lock.",
                       paths.holdingRoot / "install.lock")
            }));
        return results;
    }

    std::set<std::wstring> plannedTargets;
    std::map<std::wstring, std::filesystem::path> pendingTargets;
    bool invalidJournal = false;
    const auto journals = journalFiles(paths.holdingRoot / "journals");
    if (journals.error) {
        for (const auto& plan : snapshot.plans)
            results.push_back(makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("journal-read", journals.error.message(),
                            paths.holdingRoot / "journals")
            }));
        return results;
    }
    for (const auto& file : journals.files) {
        Journal journal;
        if (!parseJournal(file, journal)) {
            invalidJournal = true;
            break;
        }
        pendingTargets[
            detail::soundpackPathKey(paths.installRoot / journal.relativeTargetPath)] = file;
    }
    if (invalidJournal) {
        for (const auto& plan : snapshot.plans)
            results.push_back(makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("journal-invalid", "A Soundpack journal cannot be read.",
                       paths.holdingRoot / "journals")
            }));
        return results;
    }

    for (const auto& plan : snapshot.plans) {
        const auto targetKey =
            detail::soundpackPathKey(paths.installRoot / plan.relativeTargetPath);
        if (!plannedTargets.insert(targetKey).second) {
            results.push_back(makeResult(plan, PackStatus::InvalidInput, {
                errorDetail("batch-target", "Two frozen packs use the same target.",
                       paths.installRoot / plan.relativeTargetPath)
            }));
            continue;
        }
        if (pendingTargets.count(targetKey) != 0) {
            results.push_back(makeResult(plan, PackStatus::RecoveryRequired, {
                errorDetail("recovery-pending", "The target has an unfinished Soundpack journal.",
                       pendingTargets[targetKey])
            }));
            continue;
        }
        results.push_back(installOne(paths, plan, snapshot.replacementApprovals, faultHook));
    }
    return results;
}

std::vector<PackResult> recoverSoundpacks(const SoundpackInstallPaths& paths,
                                          const InstallFaultHook& faultHook)
{
    const auto roots = prepareRoots(paths);
    if (!roots.ok)
        return { { {}, 0, PackStatus::RecoveryRequired, {
            errorDetail("roots", roots.message, paths.holdingRoot)
        } } };
    auto lock = acquireLock(paths);
    if (!lock.valid())
        return { { {}, 0, PackStatus::RecoveryRequired, {
            errorDetail("locked", "Another Soundpack operation holds the install lock.",
                   paths.holdingRoot / "install.lock")
        } } };

    std::vector<PackResult> results;
    const auto files = journalFiles(paths.holdingRoot / "journals");
    if (files.error)
        return { { {}, 0, PackStatus::RecoveryRequired, {
            errorDetail("journal-read", files.error.message(),
                        paths.holdingRoot / "journals")
        } } };
    for (const auto& file : files.files) {
        Journal journal;
        if (!parseJournal(file, journal)) {
            results.push_back({ {}, 0, PackStatus::RecoveryRequired, {
                errorDetail("journal-invalid", "A Soundpack journal cannot be read.", file)
            } });
            continue;
        }
        results.push_back(recoverJournal(paths, std::move(journal), faultHook));
    }
    return results;
}

} // namespace solstice::soundpacks
