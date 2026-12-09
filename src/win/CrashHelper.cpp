#include <Windows.h>
#include <DbgHelp.h>
#include <Shellapi.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

#pragma comment(lib, "DbgHelp.lib")

namespace
{
constexpr std::size_t kPathLength = 1024;
constexpr std::size_t kStepLength = 64;
constexpr std::size_t kSessionLength = 128;

struct CrashRequest
{
    std::uint64_t operationId;
    std::uint32_t faultingThread;
    std::uint32_t hostThread;
    std::uint32_t reason;
    std::uint32_t reserved;
    std::uintptr_t exceptionPointers;
    wchar_t logDirectory[kPathLength];
    char logBasename[kSessionLength];
    char hostStep[kStepLength];
};

std::unordered_map<std::wstring, std::wstring> arguments(LPWSTR commandLine)
{
    std::unordered_map<std::wstring, std::wstring> result;
    int count = 0;
    LPWSTR* values = CommandLineToArgvW(commandLine, &count);
    if (values == nullptr)
        return result;
    for (int index = 0; index + 1 < count; index += 2)
        result.emplace(values[index], values[index + 1]);
    LocalFree(values);
    return result;
}

std::uintptr_t handleValue(
    const std::unordered_map<std::wstring, std::wstring>& values,
    const std::wstring& name)
{
    const auto found = values.find(name);
    return found == values.end() ? 0 : static_cast<std::uintptr_t>(
        wcstoull(found->second.c_str(), nullptr, 10));
}

std::wstring timestamp()
{
    SYSTEMTIME value {};
    GetSystemTime(&value);
    std::array<wchar_t, 40> text {};
    const auto size = swprintf_s(
        text.data(), text.size(), L"%04u%02u%02uT%02u%02u%02u.%03uZ",
        value.wYear, value.wMonth, value.wDay, value.wHour,
        value.wMinute, value.wSecond, value.wMilliseconds);
    return std::wstring(text.data(), static_cast<std::size_t>(size));
}

bool writeAll(const HANDLE file, const std::string& text)
{
    std::size_t position = 0;
    while (position < text.size())
    {
        DWORD written = 0;
        if (!WriteFile(file, text.data() + position,
                       static_cast<DWORD>(text.size() - position),
                       &written, nullptr)
            || written == 0)
            return false;
        position += written;
    }
    return FlushFileBuffers(file) != 0;
}

void capture(const HANDLE parent, CrashRequest& request)
{
    const std::filesystem::path directory(request.logDirectory);
    DWORD processId = GetProcessId(parent);
    if (processId == 0 || directory.empty())
        return;

    const auto stamp = timestamp();
    const auto base = std::wstring(L"crash-") + stamp + L"-"
        + std::to_wstring(processId);
    const auto markerPath = directory / (base + L".txt");
    const auto dumpPath = directory / (base + L".dmp");
    std::error_code error;
    std::filesystem::create_directories(directory, error);

    const HANDLE marker = CreateFileW(
        markerPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool hostThreadFault =
        request.hostThread != 0 && request.hostThread == request.faultingThread;
    std::array<char, 17> reason {};
    sprintf_s(reason.data(), reason.size(), "0x%08x", request.reason);
    const auto markerText = [&](const std::string& dumpStatus, const DWORD dumpError) {
        std::string text;
        text += "session-log=" + std::string(request.logBasename) + "\r\n";
        text += "reason=" + std::string(reason.data()) + "\r\n";
        text += "thread=" + std::to_string(request.faultingThread) + "\r\n";
        text += "host-operation="
            + std::to_string(hostThreadFault ? request.operationId : 0) + "\r\n";
        text += "host-thread="
            + std::to_string(hostThreadFault ? request.hostThread : 0) + "\r\n";
        text += "host-step=" + std::string(
            hostThreadFault ? request.hostStep : "") + "\r\n";
        text += "dump=" + std::string(markerPath.stem().u8string()) + ".dmp\r\n";
        text += "dump-status=" + dumpStatus + "\r\n";
        text += "dump-error=" + std::to_string(dumpError) + "\r\n";
        return text;
    };
    if (marker != INVALID_HANDLE_VALUE)
        writeAll(marker, markerText("pending", ERROR_SUCCESS));

    const HANDLE dump = CreateFileW(
        dumpPath.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD dumpError = ERROR_SUCCESS;
    bool dumpOk = false;
    if (dump != INVALID_HANDLE_VALUE)
    {
        MINIDUMP_EXCEPTION_INFORMATION exception {};
        exception.ThreadId = request.faultingThread;
        exception.ExceptionPointers = reinterpret_cast<EXCEPTION_POINTERS*>(
            request.exceptionPointers);
        exception.ClientPointers = TRUE;
        dumpOk = MiniDumpWriteDump(
                     parent, processId, dump,
                     static_cast<MINIDUMP_TYPE>(
                         MiniDumpNormal | MiniDumpWithoutOptionalData),
                     &exception, nullptr, nullptr) != 0;
        dumpError = dumpOk ? ERROR_SUCCESS : GetLastError();
        CloseHandle(dump);
    }
    else
    {
        dumpError = GetLastError();
    }
    if (!dumpOk)
        DeleteFileW(dumpPath.c_str());

    if (marker != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER zero {};
        if (SetFilePointerEx(marker, zero, nullptr, FILE_BEGIN))
        {
            SetEndOfFile(marker);
            writeAll(
                marker,
                markerText(dumpOk ? "ok" : "error", dumpError));
        }
        CloseHandle(marker);
    }
}

} // namespace

int WINAPI wWinMain(
    HINSTANCE, HINSTANCE, LPWSTR commandLine, int)
{
    const auto values = arguments(commandLine);
    const auto parent = reinterpret_cast<HANDLE>(handleValue(values, L"--parent"));
    const auto mapping = reinterpret_cast<HANDLE>(handleValue(values, L"--mapping"));
    const auto signal = reinterpret_cast<HANDLE>(handleValue(values, L"--signal"));
    const auto complete = reinterpret_cast<HANDLE>(handleValue(values, L"--complete"));
    const auto normalExit = reinterpret_cast<HANDLE>(handleValue(values, L"--normal"));
    auto* request = mapping != nullptr
        ? static_cast<CrashRequest*>(
              MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CrashRequest)))
        : nullptr;
    if (parent == nullptr || request == nullptr || signal == nullptr
        || complete == nullptr || normalExit == nullptr)
        return 2;

    const HANDLE events[] { signal, normalExit, parent };
    const DWORD result = WaitForMultipleObjects(
        static_cast<DWORD>(std::size(events)), events, FALSE, INFINITE);
    if (result == WAIT_OBJECT_0)
        capture(parent, *request);
    if (complete != nullptr)
        SetEvent(complete);
    UnmapViewOfFile(request);
    return 0;
}
