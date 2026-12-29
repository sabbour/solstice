#include "Win.h"
#include "FileWrite.h"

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
    const auto& root = normalized.root_name().native();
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
