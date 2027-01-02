#include "Win.h"
#include "FileWrite.h"

#ifdef _WIN32

#include <Windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <KnownFolders.h>
#include <ShlObj.h>
#include <Objbase.h>
#include <RestartManager.h>
#include <shellapi.h>

#include <array>
#include <algorithm>
#include <limits>
#include <memory>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#pragma comment(lib, "bcrypt.lib")

namespace solstice::win {
namespace {

constexpr DWORD kNoCreateShare = 0;

std::filesystem::path nativePath(const std::filesystem::path& path, bool force = false)
{
    const auto& name = path.native();
    if (name.empty() || name.rfind(L"\\\\?\\", 0) == 0 || name.rfind(L"\\\\.\\", 0) == 0)
        return path;
    std::error_code error;
    const auto absolute = path.is_absolute() ? path : std::filesystem::absolute(path, error);
    if (error || (!force && absolute.native().size() < MAX_PATH))
        return path;
    const auto normalized = absolute.lexically_normal();
    const auto root = normalized.root_name().native();
    if (root.size() >= 2 && root[0] == L'\\' && root[1] == L'\\')
        return L"\\\\?\\UNC\\" + normalized.native().substr(2);
    if (root.size() == 2 && root[1] == L':')
        return L"\\\\?\\" + normalized.native();
    return path;
}

WinResult resultFromError(DWORD error)
{
    if (error == 0)
        return { true, 0, {} };

    return { false, error, std::system_category().message(static_cast<int>(error)) };
}

WinResult failedMessage(DWORD error, std::string message)
{
    if (!message.empty())
        return { false, error, std::move(message) };
    return resultFromError(error);
}

WinResult tempFileFailure(std::string_view operation, const std::filesystem::path& path, DWORD error)
{
    auto result = resultFromError(error);
    result.message = std::string(operation) + " failed (Windows " + std::to_string(error) + "): "
        + result.message + " Path (" + std::to_string(path.native().size()) + "): " + path.u8string();
    return result;
}

DWORD writeFileChunk(HANDLE file, const void* bytes, DWORD length, DWORD& written)
{
    if (WriteFile(file, bytes, length, &written, nullptr))
        return ERROR_SUCCESS;
    const auto error = GetLastError();
    return error == ERROR_SUCCESS ? ERROR_WRITE_FAULT : error;
}

PathResult newTempPath(const std::filesystem::path& target)
{
    GUID guid {};
    const HRESULT hr = CoCreateGuid(&guid);
    if (FAILED(hr))
        return { tempFileFailure("CoCreateGuid", target, static_cast<DWORD>(hr)), {} };

    std::wstringstream stream;
    stream << std::hex << guid.Data1 << L'-' << guid.Data2 << L'-' << guid.Data3;
    // A sibling path keeps the final rename on one Windows volume.
    const std::filesystem::path temp =
        target.parent_path() / (L".solstice-" + stream.str() + L".tmp");
    return { { true, 0, {} }, temp };
}

PathResult writeHandleToTemp(const std::filesystem::path& target, HANDLE source, DWORD sourceLength)
{
    auto pathResult = newTempPath(target);
    if (!pathResult.status.ok)
        return pathResult;

    const auto native = nativePath(pathResult.path);
    const HANDLE output = CreateFileW(native.c_str(), GENERIC_WRITE, kNoCreateShare,
                                      nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE)
        return { resultFromError(GetLastError()), {} };

    DWORD total = 0;
    std::array<std::byte, 64 * 1024> buffer {};
    WinResult status { true, 0, {} };
    while (total < sourceLength) {
        const DWORD wanted = static_cast<DWORD>(
            std::min<std::size_t>(buffer.size(), static_cast<std::size_t>(sourceLength - total)));
        DWORD read = 0;
        if (!ReadFile(source, buffer.data(), wanted, &read, nullptr) || read == 0) {
            status = resultFromError(read == 0 ? ERROR_READ_FAULT : GetLastError());
            break;
        }

        const auto error = detail::writeFileChunks(read, [&](std::size_t offset, DWORD length, DWORD& written) {
            return writeFileChunk(output, buffer.data() + offset, length, written);
        });
        if (error != ERROR_SUCCESS) {
            status = resultFromError(error);
            break;
        }
        total += read;
    }

    if (status.ok && !FlushFileBuffers(output))
        status = resultFromError(GetLastError());
    if (!CloseHandle(output) && status.ok)
        status = resultFromError(GetLastError());

    if (!status.ok) {
        DeleteFileW(native.c_str());
        return { status, {} };
    }
    return pathResult;
}

const KNOWNFOLDERID& knownFolderId(KnownFolder folder)
{
    switch (folder) {
    case KnownFolder::LocalAppData:
        return FOLDERID_LocalAppData;
    case KnownFolder::Documents:
        return FOLDERID_Documents;
    case KnownFolder::PublicDocuments:
        return FOLDERID_PublicDocuments;
    case KnownFolder::ProgramData:
        return FOLDERID_ProgramData;
    case KnownFolder::ProgramFiles:
        return FOLDERID_ProgramFiles;
    case KnownFolder::ProgramFilesCommon:
        return FOLDERID_ProgramFilesCommon;
    }
    return FOLDERID_ProgramData;
}

WinResult deleteIfPresent(const std::filesystem::path& path)
{
    const auto native = nativePath(path);
    if (DeleteFileW(native.c_str()))
        return { true, 0, {} };
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND)
        return { true, 0, {} };
    return resultFromError(error);
}

} // namespace

std::filesystem::path extendedPath(const std::filesystem::path& path, bool force)
{
    return nativePath(path, force);
}

bool WinResult::busy() const
{
    // A loaded PE can return access denied. Open handles can return sharing or lock violations.
    return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION ||
           (error == ERROR_ACCESS_DENIED);
}

bool WinResult::exists() const
{
    return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
}

PathResult knownFolder(KnownFolder folder)
{
    // Known Folders follow OneDrive redirection and system language changes.
    PWSTR raw = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(knownFolderId(folder), KF_FLAG_DEFAULT, nullptr, &raw);
    if (FAILED(hr))
        return { failedMessage(static_cast<DWORD>(hr), "The system did not resolve the known folder."), {} };

    std::filesystem::path path(raw);
    CoTaskMemFree(raw);
    return { { true, 0, {} }, std::move(path) };
}

namespace {

// Hashes an open file from its current position to its end.
HashResult hashHandle(HANDLE file)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<UCHAR, 32> digest {};
    DWORD hashSize = 0;
    DWORD hashSizeLength = 0;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    // BCrypt supports native SHA-256 without user-space buffering of the full file.
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0)
        status = BCryptGetProperty(hash, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashSize),
                                   sizeof(hashSize), &hashSizeLength, 0);

    std::array<UCHAR, 64 * 1024> buffer {};
    DWORD read = 0;
    DWORD readError = 0;
    while (status >= 0) {
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            // Preserve ReadFile errors separately from BCrypt status before cleanup.
            readError = GetLastError();
            break;
        }
        if (read == 0)
            break;
        status = BCryptHashData(hash, buffer.data(), read, 0);
    }
    if (status >= 0 && readError == 0)
        status = BCryptFinishHash(hash, digest.data(), hashSize, 0);

    if (hash != nullptr)
        BCryptDestroyHash(hash);
    if (algorithm != nullptr)
        BCryptCloseAlgorithmProvider(algorithm, 0);

    if (readError != 0)
        return { resultFromError(readError), {} };
    if (status < 0)
        return { failedMessage(static_cast<DWORD>(status), "The system did not hash the file."), {} };
    static constexpr char hex[] = "0123456789ABCDEF";
    // The compatibility table stores SHA-256 as uppercase hexadecimal text.
    std::string value;
    value.reserve(hashSize * 2);
    for (DWORD index = 0; index < hashSize; ++index) {
        value.push_back(hex[digest[index] >> 4]);
        value.push_back(hex[digest[index] & 0x0f]);
    }
    return { { true, 0, {} }, std::move(value) };
}

} // namespace

HashResult sha256File(const std::filesystem::path& path)
{
    // Broad read sharing lets inspection coexist with normal readers and writers.
    const auto native = nativePath(path);
    const HANDLE file = CreateFileW(native.c_str(), GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return { resultFromError(GetLastError()), {} };
    auto result = hashHandle(file);
    CloseHandle(file);
    return result;
}

HeldReadFile::HeldReadFile(const std::filesystem::path& path)
{
    // Read sharing only: Windows refuses a write, rename, or delete handle while this handle is open.
    const auto native = nativePath(path);
    const HANDLE file = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        status_ = resultFromError(GetLastError());
        return;
    }
    handle_ = file;
    status_ = { true, 0, {} };
}

HeldReadFile::~HeldReadFile()
{
    if (handle_ != nullptr)
        CloseHandle(static_cast<HANDLE>(handle_));
}

HashResult HeldReadFile::sha256() const
{
    if (handle_ == nullptr)
        return { status_, {} };
    LARGE_INTEGER start {};
    if (!SetFilePointerEx(static_cast<HANDLE>(handle_), start, nullptr, FILE_BEGIN))
        return { resultFromError(GetLastError()), {} };
    return hashHandle(static_cast<HANDLE>(handle_));
}

namespace {

BytesResult dpapi(const BYTE* data, std::size_t size, bool protect)
{
    if (size > (std::numeric_limits<DWORD>::max)())
        return { resultFromError(ERROR_INVALID_PARAMETER), {} };
    DATA_BLOB input { static_cast<DWORD>(size), const_cast<BYTE*>(data) };
    DATA_BLOB output {};
    const auto ok = protect
        ? CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (! ok)
        return { resultFromError(GetLastError()), {} };
    BytesResult result;
    result.status.ok = true;
    const auto* begin = reinterpret_cast<const std::byte*>(output.pbData);
    result.bytes.assign(begin, begin + output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return result;
}

} // namespace

BytesResult protectForUser(std::string_view bytes)
{
    return dpapi(reinterpret_cast<const BYTE*>(bytes.data()), bytes.size(), true);
}

BytesResult unprotectForUser(const std::vector<std::byte>& bytes)
{
    return dpapi(reinterpret_cast<const BYTE*>(bytes.data()), bytes.size(), false);
}

HashResult sha256Bytes(std::string_view bytes)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<UCHAR, 32> digest {};
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    std::size_t offset = 0;
    while (status >= 0 && offset < bytes.size()) {
        const auto chunk = static_cast<ULONG>(
            (std::min<std::size_t>)(bytes.size() - offset, 0x40000000U));
        status = BCryptHashData(hash,
                                reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data() + offset)),
                                chunk, 0);
        offset += chunk;
    }
    if (status >= 0)
        status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    if (hash != nullptr)
        BCryptDestroyHash(hash);
    if (algorithm != nullptr)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0)
        return { failedMessage(static_cast<DWORD>(status), "The system did not hash the bytes."), {} };

    static constexpr char hex[] = "0123456789ABCDEF";
    std::string value;
    value.reserve(digest.size() * 2);
    for (const auto byte : digest) {
        value.push_back(hex[byte >> 4]);
        value.push_back(hex[byte & 0x0f]);
    }
    return { { true, 0, {} }, std::move(value) };
}

std::vector<std::string> processesUsing(const std::vector<std::filesystem::path>& files)
{
    DWORD session = 0;
    std::array<WCHAR, CCH_RM_SESSION_KEY + 1> key {};
    if (RmStartSession(&session, 0, key.data()) != ERROR_SUCCESS)
        return {};

    std::vector<LPCWSTR> names;
    for (const auto& file : files)
        names.push_back(file.c_str());

    std::vector<std::string> result;
    std::vector<RM_PROCESS_INFO> processes;
    if (RmRegisterResources(session, static_cast<UINT>(names.size()), names.data(), 0, nullptr, 0, nullptr)
        == ERROR_SUCCESS) {
        UINT needed = 0;
        UINT count = 0;
        DWORD reasons = 0;
        DWORD status = RmGetList(session, &needed, &count, nullptr, &reasons);
        // The list can grow between the two calls, so retry a small number of times.
        for (int attempt = 0; status == ERROR_MORE_DATA && attempt < 3; ++attempt) {
            processes.resize(needed);
            count = needed;
            status = RmGetList(session, &needed, &count, processes.data(), &reasons);
        }
        if (status == ERROR_SUCCESS) {
            for (UINT index = 0; index < count; ++index) {
                const std::wstring_view wide(processes[index].strAppName);
                if (wide.empty())
                    continue;
                const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                                     nullptr, 0, nullptr, nullptr);
                if (size <= 0)
                    continue;
                std::string name(static_cast<std::size_t>(size), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                    name.data(), size, nullptr, nullptr);
                result.push_back(std::move(name));
            }
        }
    }
    RmEndSession(session);
    return result;
}
ReparseResult hasReparsePoint(const std::filesystem::path& path)
{
    std::error_code error;
    const std::filesystem::path absolute = std::filesystem::absolute(path, error);
    if (error)
        return { resultFromError(static_cast<DWORD>(error.value())), false };

    std::filesystem::path prefix;
    bool first = true;
    // Windows can reparse any component before the final file, not only the leaf.
    for (const auto& part : absolute) {
        if (first) {
            prefix = part;
            first = false;
        } else {
            prefix /= part;
        }

        const DWORD attributes = GetFileAttributesW(prefix.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD code = GetLastError();
            if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
                return { { true, 0, {} }, false };
            return { resultFromError(code), false };
        }
        // Reject the first reparse component because later checks cannot prove the real target.
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return { { true, 0, {} }, true };
    }
    return { { true, 0, {} }, false };
}

PathResult resolveFinalPath(const std::filesystem::path& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return { resultFromError(GetLastError()), {} };

    const DWORD flags = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0
        ? FILE_FLAG_BACKUP_SEMANTICS
        : FILE_ATTRIBUTE_NORMAL;
    const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        flags, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return { resultFromError(GetLastError()), {} };

    std::array<wchar_t, 4096> buffer {};
    const DWORD size = GetFinalPathNameByHandleW(
        handle, buffer.data(), static_cast<DWORD>(buffer.size()), VOLUME_NAME_DOS);
    if (size == 0 || size >= buffer.size()) {
        const DWORD error = GetLastError();
        CloseHandle(handle);
        return { failedMessage(error, "The system did not resolve the final path."), {} };
    }
    CloseHandle(handle);

    std::wstring resolved(buffer.data(), size);
    constexpr std::wstring_view extended(LR"(\\?\)");
    constexpr std::wstring_view extendedUnc(LR"(\\?\UNC\)");
    if (resolved.rfind(extendedUnc, 0) == 0)
        resolved.replace(0, extendedUnc.size(), LR"(\\)");
    else if (resolved.rfind(extended, 0) == 0)
        resolved.erase(0, extended.size());
    return { { true, 0, {} }, std::move(resolved) };
}

PathResult writeTempFile(const std::filesystem::path& target,
                         const std::vector<std::byte>& bytes)
{
    auto pathResult = newTempPath(target);
    if (!pathResult.status.ok)
        return pathResult;

    // CREATE_NEW prevents overwrite. A zero share mode keeps incomplete data private.
    const auto native = nativePath(pathResult.path);
    const HANDLE file = CreateFileW(native.c_str(), GENERIC_WRITE, kNoCreateShare,
                                    nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return { tempFileFailure("CreateFileW", pathResult.path, GetLastError()), {} };

    WinResult status { true, 0, {} };
    const auto error = detail::writeFileChunks(bytes.size(), [&](std::size_t offset, DWORD length, DWORD& written) {
        return writeFileChunk(file, bytes.data() + offset, length, written);
    });
    if (error != ERROR_SUCCESS)
        status = tempFileFailure("WriteFile", pathResult.path, error);
    // Flush before close so publish sees the complete file-backed bytes.
    if (status.ok && !FlushFileBuffers(file))
        status = tempFileFailure("FlushFileBuffers", pathResult.path, GetLastError());
    if (!CloseHandle(file) && status.ok)
        status = tempFileFailure("CloseHandle", pathResult.path, GetLastError());

    if (!status.ok) {
        DeleteFileW(native.c_str());
        return { status, {} };
    }
    return pathResult;
}

PathResult copyFileToTemp(const std::filesystem::path& source,
                          const std::filesystem::path& target)
{
    const auto native = nativePath(source);
    const HANDLE input = CreateFileW(native.c_str(), GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (input == INVALID_HANDLE_VALUE)
        return { resultFromError(GetLastError()), {} };

    // The copy loop uses DWORD lengths, so this path rejects larger source files.
    LARGE_INTEGER size {};
    if (!GetFileSizeEx(input, &size) || size.QuadPart > static_cast<LONGLONG>(std::numeric_limits<DWORD>::max())) {
        const DWORD error = GetLastError();
        CloseHandle(input);
        return { failedMessage(error, "The file is too large to copy."), {} };
    }

    auto copy = writeHandleToTemp(target, input, static_cast<DWORD>(size.QuadPart));
    CloseHandle(input);
    return copy;
}

WinResult replaceFile(const std::filesystem::path& temp, const std::filesystem::path& target)
{
    // One name change is atomic. WRITE_THROUGH asks Windows to flush metadata,
    // while each caller flushes file bytes before this operation.
    // REPLACE_EXISTING preserves the target name during the staged replacement.
    const auto nativeTemp = nativePath(temp);
    const auto nativeTarget = nativePath(target);
    if (MoveFileExW(nativeTemp.c_str(), nativeTarget.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return { true, 0, {} };
    return resultFromError(GetLastError());
}

WinResult publishNewFile(const std::filesystem::path& temp, const std::filesystem::path& target)
{
    // No replace flag makes this move fail if another process created the backup first.
    const auto nativeTemp = nativePath(temp);
    const auto nativeTarget = nativePath(target);
    if (MoveFileExW(nativeTemp.c_str(), nativeTarget.c_str(), MOVEFILE_WRITE_THROUGH))
        return { true, 0, {} };
    return resultFromError(GetLastError());
}

WinResult writeFileDurable(const std::filesystem::path& target,
                           const std::vector<std::byte>& bytes)
{
    auto temp = writeTempFile(target, bytes);
    if (!temp.status.ok)
        return temp.status;
    // A replacement failure leaves the old target and removes this operation's staged file.
    const auto status = replaceFile(temp.path, target);
    if (!status.ok)
        deleteIfPresent(temp.path);
    return status;
}

WinResult copyFileDurable(const std::filesystem::path& source,
                          const std::filesystem::path& target)
{
    auto temp = copyFileToTemp(source, target);
    if (!temp.status.ok)
        return temp.status;
    // Byte flush finishes before name publication, so later reads see the complete staged file.
    const auto status = replaceFile(temp.path, target);
    if (!status.ok)
        deleteIfPresent(temp.path);
    return status;
}

WinResult revealInFileManager(const std::filesystem::path& path)
{
    PIDLIST_ABSOLUTE item = ILCreateFromPathW(path.c_str());
    if (item == nullptr)
        return { false, 0, "File Explorer cannot open the path: " + path.u8string() + "." };
    const auto result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    ILFree(item);
    if (SUCCEEDED(result))
        return { true, 0, {} };
    return { false, static_cast<unsigned long>(result),
             std::system_category().message(static_cast<int>(result)) };
}

WinResult openFolderInFileManager(const std::filesystem::path& folder)
{
    SHELLEXECUTEINFOW information {};
    information.cbSize = sizeof(information);
    information.fMask = SEE_MASK_FLAG_NO_UI;
    information.lpVerb = L"explore";
    information.lpFile = folder.c_str();
    information.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&information))
        return { true, 0, {} };
    return resultFromError(GetLastError());
}

WinResult removeCreatedTemp(const std::filesystem::path& temp)
{
    if (temp.empty())
        return { true, 0, {} };
    return deleteIfPresent(temp);
}

bool reducedMotion() noexcept {
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) == 0)
        return false;
    return animations == FALSE;
}

bool touchScreen() noexcept {
    return GetSystemMetrics(SM_MAXIMUMTOUCHES) > 0;
}

WinResult openTouchSettings()
{
    SHELLEXECUTEINFOW information {};
    information.cbSize = sizeof(information);
    information.fMask = SEE_MASK_FLAG_NO_UI;
    information.lpVerb = L"open";
    information.lpFile = touchSettingsUri;
    information.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&information))
        return { true, 0, {} };
    return resultFromError(GetLastError());
}

} // namespace solstice::win

#else // !_WIN32

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

namespace solstice::win {
namespace {

WinResult errnoResult(int code)
{
    if (code == 0)
        return { true, 0, {} };
    return { false, static_cast<unsigned long>(code), std::generic_category().message(code) };
}

WinResult failedMessage(int code, std::string message)
{
    if (!message.empty())
        return { false, static_cast<unsigned long>(code), std::move(message) };
    return errnoResult(code);
}

WinResult tempFileFailure(std::string_view operation, const std::filesystem::path& path, int code)
{
    auto result = errnoResult(code);
    result.message = std::string(operation) + " failed (POSIX " + std::to_string(code) + "): "
        + result.message + " Path (" + std::to_string(path.native().size()) + "): " + path.u8string();
    return result;
}

// Pure C++ FIPS 180-4 SHA-256 implementation.
struct Sha256Context {
    static constexpr std::array<std::uint32_t, 64> k {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };

    std::array<std::uint32_t, 8> state {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    std::array<std::uint8_t, 64> block {};
    std::size_t blockLen = 0;
    std::uint64_t totalBits = 0;

    static std::uint32_t rotr(std::uint32_t x, unsigned n) noexcept
    {
        return (x >> n) | (x << (32u - n));
    }

    void compress(const std::uint8_t* data) noexcept
    {
        std::uint32_t w[64] {};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(data[i * 4]) << 24)
                 | (static_cast<std::uint32_t>(data[i * 4 + 1]) << 16)
                 | (static_cast<std::uint32_t>(data[i * 4 + 2]) << 8)
                 | (static_cast<std::uint32_t>(data[i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto a = state[0], b = state[1], c = state[2], d = state[3];
        auto e = state[4], f = state[5], g = state[6], h = state[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t t1 = h + S1 + ch + k[static_cast<std::size_t>(i)] + w[i];
            const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    void update(const void* data, std::size_t len) noexcept
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        totalBits += static_cast<std::uint64_t>(len) * 8u;
        while (len > 0) {
            const std::size_t take = std::min(len, 64 - blockLen);
            std::memcpy(block.data() + blockLen, bytes, take);
            blockLen += take;
            bytes += take;
            len -= take;
            if (blockLen == 64) {
                compress(block.data());
                blockLen = 0;
            }
        }
    }

    std::array<std::uint8_t, 32> finish() noexcept
    {
        block[blockLen++] = 0x80u;
        if (blockLen > 56) {
            while (blockLen < 64)
                block[blockLen++] = 0;
            compress(block.data());
            blockLen = 0;
        }
        while (blockLen < 56)
            block[blockLen++] = 0;
        for (int i = 7; i >= 0; --i)
            block[blockLen++] = static_cast<std::uint8_t>((totalBits >> (i * 8)) & 0xffu);
        compress(block.data());
        std::array<std::uint8_t, 32> digest {};
        for (std::size_t i = 0; i < 8; ++i) {
            digest[i * 4] = static_cast<std::uint8_t>((state[i] >> 24) & 0xffu);
            digest[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 16) & 0xffu);
            digest[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 8) & 0xffu);
            digest[i * 4 + 3] = static_cast<std::uint8_t>(state[i] & 0xffu);
        }
        return digest;
    }
};

std::string digestHexUpper(const std::array<std::uint8_t, 32>& digest)
{
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string value;
    value.reserve(digest.size() * 2);
    for (const auto byte : digest) {
        value.push_back(hex[byte >> 4]);
        value.push_back(hex[byte & 0x0f]);
    }
    return value;
}

std::array<std::uint8_t, 32> sha256Raw(const void* data, std::size_t len) noexcept
{
    Sha256Context ctx;
    if (len > 0)
        ctx.update(data, len);
    return ctx.finish();
}

std::array<std::uint8_t, 32> hmacSha256(const std::array<std::uint8_t, 32>& key,
                                        const void* data, std::size_t len) noexcept
{
    std::array<std::uint8_t, 64> ipad {};
    std::array<std::uint8_t, 64> opad {};
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint8_t kb = i < key.size() ? key[i] : 0u;
        ipad[i] = kb ^ 0x36u;
        opad[i] = kb ^ 0x5cu;
    }
    Sha256Context inner;
    inner.update(ipad.data(), ipad.size());
    if (len > 0)
        inner.update(data, len);
    const auto innerDigest = inner.finish();

    Sha256Context outer;
    outer.update(opad.data(), opad.size());
    outer.update(innerDigest.data(), innerDigest.size());
    return outer.finish();
}

bool readRandomBytes(std::uint8_t* out, std::size_t count) noexcept
{
    const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    std::size_t done = 0;
    while (done < count) {
        const ssize_t n = ::read(fd, out + done, count - done);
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
        done += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return true;
}

bool writeAllFd(int fd, const void* data, std::size_t size, int& errOut) noexcept
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::size_t written = 0;
    while (written < size) {
        const ssize_t n = ::write(fd, bytes + written, size - written);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            errOut = errno;
            return false;
        }
        if (n == 0) {
            errOut = EIO;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

void fsyncParentDir(const std::filesystem::path& path) noexcept
{
    const auto parent = path.parent_path();
    const std::string dir = parent.empty() ? "." : parent.string();
    const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
}

HashResult hashFd(int fd)
{
    Sha256Context ctx;
    std::array<std::uint8_t, 64 * 1024> buffer {};
    for (;;) {
        const ssize_t n = ::read(fd, buffer.data(), buffer.size());
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return { errnoResult(errno), {} };
        }
        if (n == 0)
            break;
        ctx.update(buffer.data(), static_cast<std::size_t>(n));
    }
    return { { true, 0, {} }, digestHexUpper(ctx.finish()) };
}

PathResult newTempPath(const std::filesystem::path& target)
{
    std::array<std::uint8_t, 8> rnd {};
    if (!readRandomBytes(rnd.data(), rnd.size()))
        return { tempFileFailure("urandom", target, errno ? errno : EIO), {} };
    static constexpr char hex[] = "0123456789abcdef";
    std::string suffix;
    suffix.reserve(rnd.size() * 2);
    for (const auto b : rnd) {
        suffix.push_back(hex[b >> 4]);
        suffix.push_back(hex[b & 0x0f]);
    }
    const auto temp = target.parent_path() / (".solstice-" + suffix + ".tmp");
    return { { true, 0, {} }, temp };
}

std::filesystem::path envAbsoluteDir(const char* name)
{
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0')
        return {};
    std::filesystem::path p(value);
    return p.is_absolute() ? p : std::filesystem::path {};
}

std::filesystem::path userHomeDir()
{
    return envAbsoluteDir("HOME");
}

std::optional<std::array<std::uint8_t, 32>> loadOrCreateUserKey(WinResult& status)
{
    const auto local = knownFolder(KnownFolder::LocalAppData);
    if (!local.status.ok) {
        status = local.status;
        return std::nullopt;
    }
    const auto keyDir = local.path / "Solstice";
    std::error_code ec;
    std::filesystem::create_directories(keyDir, ec);
    if (ec) {
        status = errnoResult(ec.value());
        return std::nullopt;
    }
    const auto keyPath = keyDir / ".user-key";
    std::array<std::uint8_t, 32> key {};
    const int rfd = ::open(keyPath.c_str(), O_RDONLY | O_CLOEXEC);
    if (rfd >= 0) {
        std::size_t got = 0;
        while (got < key.size()) {
            const ssize_t n = ::read(rfd, key.data() + got, key.size() - got);
            if (n <= 0) {
                if (n < 0 && errno == EINTR)
                    continue;
                break;
            }
            got += static_cast<std::size_t>(n);
        }
        ::close(rfd);
        if (got == key.size())
            return key;
        status = failedMessage(EIO, "The user key file is invalid.");
        return std::nullopt;
    }
    if (!readRandomBytes(key.data(), key.size())) {
        status = errnoResult(errno ? errno : EIO);
        return std::nullopt;
    }
    const int wfd = ::open(keyPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (wfd < 0) {
        if (errno == EEXIST)
            return loadOrCreateUserKey(status);
        status = errnoResult(errno);
        return std::nullopt;
    }
    int writeErr = 0;
    const bool ok = writeAllFd(wfd, key.data(), key.size(), writeErr) && (::fsync(wfd) == 0 || (writeErr = errno, false));
    ::close(wfd);
    if (!ok) {
        ::unlink(keyPath.c_str());
        status = errnoResult(writeErr ? writeErr : EIO);
        return std::nullopt;
    }
    return key;
}

void xorKeystream(const std::array<std::uint8_t, 32>& key,
                  const std::array<std::uint8_t, 16>& nonce,
                  std::uint8_t* data, std::size_t len) noexcept
{
    std::size_t offset = 0;
    std::uint64_t counter = 0;
    while (offset < len) {
        std::array<std::uint8_t, 56> block {};
        std::memcpy(block.data(), key.data(), 32);
        std::memcpy(block.data() + 32, nonce.data(), 16);
        for (int i = 0; i < 8; ++i)
            block[48 + i] = static_cast<std::uint8_t>((counter >> (i * 8)) & 0xffu);
        const auto pad = sha256Raw(block.data(), block.size());
        const std::size_t take = std::min<std::size_t>(pad.size(), len - offset);
        for (std::size_t i = 0; i < take; ++i)
            data[offset + i] ^= pad[i];
        offset += take;
        ++counter;
    }
}

WinResult spawnXdgOpen(const std::filesystem::path& target)
{
    const std::string arg = target.string();
    if (arg.empty())
        return { false, EINVAL, "The path is empty." };
    const pid_t pid = ::fork();
    if (pid < 0)
        return errnoResult(errno);
    if (pid == 0) {
#ifdef __APPLE__
        constexpr const char* opener = "open";
#else
        constexpr const char* opener = "xdg-open";
#endif
        char* const argv[] = { const_cast<char*>(opener), const_cast<char*>(arg.c_str()), nullptr };
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                ::close(devnull);
        }
        ::execvp(opener, argv);
        ::_exit(127);
    }
    return { true, 0, {} };
}

int fdFromHandle(void* handle) noexcept
{
    return handle == nullptr ? -1 : static_cast<int>(reinterpret_cast<intptr_t>(handle) - 1);
}

void* handleFromFd(int fd) noexcept
{
    return reinterpret_cast<void*>(static_cast<intptr_t>(fd + 1));
}

} // namespace

std::filesystem::path extendedPath(const std::filesystem::path& path, bool)
{
    return path;
}

bool WinResult::busy() const
{
    return error == EAGAIN || error == EWOULDBLOCK || error == EBUSY
        || error == ETXTBSY || error == EACCES;
}

bool WinResult::exists() const
{
    return error == EEXIST;
}

PathResult knownFolder(KnownFolder folder)
{
    const auto home = userHomeDir();
    auto localAppData = envAbsoluteDir("XDG_DATA_HOME");
    if (localAppData.empty() && !home.empty())
        localAppData = home / ".local" / "share";

    auto programData = envAbsoluteDir("XDG_STATE_HOME");
    if (programData.empty() && !home.empty())
        programData = home / ".local" / "state";

    std::filesystem::path result;
    switch (folder) {
    case KnownFolder::LocalAppData:
        result = localAppData;
        break;
    case KnownFolder::Documents:
        if (!home.empty())
            result = home / "Documents";
        break;
    case KnownFolder::PublicDocuments:
        if (!localAppData.empty())
            result = localAppData / "Solstice" / "Public";
        break;
    case KnownFolder::ProgramData:
        result = programData;
        break;
    case KnownFolder::ProgramFiles:
        if (!localAppData.empty())
            result = localAppData / "Solstice" / "ProgramFiles";
        break;
    case KnownFolder::ProgramFilesCommon:
        if (!localAppData.empty())
            result = localAppData / "Solstice" / "CommonFiles";
        break;
    }
    if (result.empty())
        return { failedMessage(ENOENT, "The system did not resolve the known folder."), {} };
    return { { true, 0, {} }, std::move(result) };
}

HashResult sha256File(const std::filesystem::path& path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return { errnoResult(errno), {} };
    auto result = hashFd(fd);
    ::close(fd);
    return result;
}

HeldReadFile::HeldReadFile(const std::filesystem::path& path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        status_ = errnoResult(errno);
        return;
    }
    if (::flock(fd, LOCK_SH | LOCK_NB) != 0) {
        const int err = errno;
        ::close(fd);
        status_ = errnoResult(err);
        return;
    }
    handle_ = handleFromFd(fd);
    status_ = { true, 0, {} };
}

HeldReadFile::~HeldReadFile()
{
    const int fd = fdFromHandle(handle_);
    if (fd >= 0)
        ::close(fd);
}

HashResult HeldReadFile::sha256() const
{
    const int fd = fdFromHandle(handle_);
    if (fd < 0)
        return { status_, {} };
    if (::lseek(fd, 0, SEEK_SET) < 0)
        return { errnoResult(errno), {} };
    return hashFd(fd);
}

HashResult sha256Bytes(std::string_view bytes)
{
    return { { true, 0, {} }, digestHexUpper(sha256Raw(bytes.data(), bytes.size())) };
}

BytesResult protectForUser(std::string_view bytes)
{
    WinResult status;
    const auto key = loadOrCreateUserKey(status);
    if (!key)
        return { status, {} };
    std::array<std::uint8_t, 16> nonce {};
    if (!readRandomBytes(nonce.data(), nonce.size()))
        return { errnoResult(errno ? errno : EIO), {} };
    std::vector<std::uint8_t> buf;
    buf.reserve(16 + bytes.size() + 32);
    buf.insert(buf.end(), nonce.begin(), nonce.end());
    const auto* src = reinterpret_cast<const std::uint8_t*>(bytes.data());
    buf.insert(buf.end(), src, src + bytes.size());
    if (!bytes.empty())
        xorKeystream(*key, nonce, buf.data() + 16, bytes.size());
    const auto tag = hmacSha256(*key, buf.data(), 16 + bytes.size());
    buf.insert(buf.end(), tag.begin(), tag.end());
    BytesResult result;
    result.status.ok = true;
    result.bytes.resize(buf.size());
    std::memcpy(result.bytes.data(), buf.data(), buf.size());
    return result;
}

BytesResult unprotectForUser(const std::vector<std::byte>& bytes)
{
    if (bytes.size() < 48)
        return { failedMessage(EINVAL, "The protected data is incomplete."), {} };
    WinResult status;
    const auto key = loadOrCreateUserKey(status);
    if (!key)
        return { status, {} };
    const std::size_t payloadLen = bytes.size() - 48;
    const auto* raw = reinterpret_cast<const std::uint8_t*>(bytes.data());
    const auto expectedTag = hmacSha256(*key, raw, 16 + payloadLen);
    std::uint8_t diff = 0;
    for (std::size_t i = 0; i < 32; ++i)
        diff |= static_cast<std::uint8_t>(expectedTag[i] ^ raw[16 + payloadLen + i]);
    if (diff != 0)
        return { failedMessage(EACCES, "The protected data is invalid."), {} };
    std::array<std::uint8_t, 16> nonce {};
    std::memcpy(nonce.data(), raw, 16);
    std::vector<std::uint8_t> plain(payloadLen);
    if (payloadLen > 0) {
        std::memcpy(plain.data(), raw + 16, payloadLen);
        xorKeystream(*key, nonce, plain.data(), payloadLen);
    }
    BytesResult result;
    result.status.ok = true;
    result.bytes.resize(payloadLen);
    if (payloadLen > 0)
        std::memcpy(result.bytes.data(), plain.data(), payloadLen);
    return result;
}

std::vector<std::string> processesUsing(const std::vector<std::filesystem::path>&)
{
    return {};
}

ReparseResult hasReparsePoint(const std::filesystem::path& path)
{
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    if (error)
        return { errnoResult(error.value()), false };
    std::filesystem::path prefix;
    bool first = true;
    for (const auto& part : absolute) {
        if (first) {
            prefix = part;
            first = false;
        } else {
            prefix /= part;
        }
        const auto st = std::filesystem::symlink_status(prefix, error);
        if (error) {
            if (error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory)
                return { { true, 0, {} }, false };
            return { errnoResult(error.value()), false };
        }
        if (std::filesystem::is_symlink(st)) {
#ifdef __APPLE__
            // /var, /tmp, and /etc are system symlinks to /private/* on macOS.
            if (prefix == "/var" || prefix == "/tmp" || prefix == "/etc")
                continue;
#endif
            return { { true, 0, {} }, true };
        }
    }
    return { { true, 0, {} }, false };
}

PathResult resolveFinalPath(const std::filesystem::path& path)
{
    std::error_code error;
    const auto resolved = std::filesystem::canonical(path, error);
    if (error)
        return { errnoResult(error.value()), {} };
    return { { true, 0, {} }, resolved };
}

PathResult writeTempFile(const std::filesystem::path& target,
                         const std::vector<std::byte>& bytes)
{
    auto pathResult = newTempPath(target);
    if (!pathResult.status.ok)
        return pathResult;
    const int fd = ::open(pathResult.path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0)
        return { tempFileFailure("open", pathResult.path, errno), {} };
    int err = 0;
    bool ok = writeAllFd(fd, bytes.data(), bytes.size(), err);
    if (ok && ::fsync(fd) != 0) {
        err = errno;
        ok = false;
    }
    if (::close(fd) != 0 && ok) {
        err = errno;
        ok = false;
    }
    if (!ok) {
        ::unlink(pathResult.path.c_str());
        return { tempFileFailure("write", pathResult.path, err ? err : EIO), {} };
    }
    return pathResult;
}

PathResult copyFileToTemp(const std::filesystem::path& source,
                          const std::filesystem::path& target)
{
    const int inFd = ::open(source.c_str(), O_RDONLY | O_CLOEXEC);
    if (inFd < 0)
        return { errnoResult(errno), {} };
    auto pathResult = newTempPath(target);
    if (!pathResult.status.ok) {
        ::close(inFd);
        return pathResult;
    }
    const int outFd = ::open(pathResult.path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (outFd < 0) {
        const int err = errno;
        ::close(inFd);
        return { tempFileFailure("open", pathResult.path, err), {} };
    }
    std::array<std::uint8_t, 64 * 1024> buffer {};
    int err = 0;
    bool ok = true;
    for (;;) {
        const ssize_t n = ::read(inFd, buffer.data(), buffer.size());
        if (n < 0) {
            if (errno == EINTR)
                continue;
            err = errno;
            ok = false;
            break;
        }
        if (n == 0)
            break;
        if (!writeAllFd(outFd, buffer.data(), static_cast<std::size_t>(n), err)) {
            ok = false;
            break;
        }
    }
    ::close(inFd);
    if (ok && ::fsync(outFd) != 0) {
        err = errno;
        ok = false;
    }
    if (::close(outFd) != 0 && ok) {
        err = errno;
        ok = false;
    }
    if (!ok) {
        ::unlink(pathResult.path.c_str());
        return { tempFileFailure("copy", pathResult.path, err ? err : EIO), {} };
    }
    return pathResult;
}

WinResult replaceFile(const std::filesystem::path& temp, const std::filesystem::path& target)
{
    if (::rename(temp.c_str(), target.c_str()) != 0)
        return errnoResult(errno);
    fsyncParentDir(target);
    return { true, 0, {} };
}

WinResult publishNewFile(const std::filesystem::path& temp, const std::filesystem::path& target)
{
    if (::link(temp.c_str(), target.c_str()) != 0)
        return errnoResult(errno);
    ::unlink(temp.c_str());
    fsyncParentDir(target);
    return { true, 0, {} };
}

WinResult writeFileDurable(const std::filesystem::path& target,
                           const std::vector<std::byte>& bytes)
{
    auto temp = writeTempFile(target, bytes);
    if (!temp.status.ok)
        return temp.status;
    const auto status = replaceFile(temp.path, target);
    if (!status.ok)
        ::unlink(temp.path.c_str());
    return status;
}

WinResult copyFileDurable(const std::filesystem::path& source,
                          const std::filesystem::path& target)
{
    auto temp = copyFileToTemp(source, target);
    if (!temp.status.ok)
        return temp.status;
    const auto status = replaceFile(temp.path, target);
    if (!status.ok)
        ::unlink(temp.path.c_str());
    return status;
}

WinResult revealInFileManager(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto target = std::filesystem::is_directory(path, ec) ? path : path.parent_path();
    return spawnXdgOpen(target.empty() ? std::filesystem::path(".") : target);
}

WinResult openFolderInFileManager(const std::filesystem::path& folder)
{
    return spawnXdgOpen(folder);
}

WinResult removeCreatedTemp(const std::filesystem::path& temp)
{
    if (temp.empty())
        return { true, 0, {} };
    if (::unlink(temp.c_str()) == 0 || errno == ENOENT)
        return { true, 0, {} };
    return errnoResult(errno);
}

bool reducedMotion() noexcept { return false; }

bool touchScreen() noexcept { return false; }

WinResult openTouchSettings()
{
    return { false, ENOTSUP, "Touch settings are available on Windows only." };
}

} // namespace solstice::win

#endif // _WIN32
