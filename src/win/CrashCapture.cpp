#include "CrashCapture.h"

#include "RuntimeLog.h"

#ifdef _WIN32

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstring>
#include <exception>
#include <new>
#include <string>

namespace solstice::win
{
namespace
{
constexpr int kCrashWaitMilliseconds = 5000;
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

struct MonitorState
{
    CrashRequest* request = nullptr;
    HANDLE signal = nullptr;
    HANDLE complete = nullptr;
    HANDLE normalExit = nullptr;
    HANDLE helperProcess = nullptr;
    std::atomic<std::uint32_t> claimed {0};
};

MonitorState* activeState = nullptr;
std::atomic<std::uint32_t> activeHostThread {0};
std::atomic<std::uint64_t> activeHostContext {0};
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
std::terminate_handler previousTerminate = nullptr;
CONTEXT terminationContext {};
EXCEPTION_RECORD terminationRecord {};
EXCEPTION_POINTERS terminationPointers {};

void copyStep(const std::string_view step, CrashRequest* request) noexcept
{
    const auto size = step.size() < kStepLength - 1 ? step.size() : kStepLength - 1;
    std::memcpy(request->hostStep, step.data(), size);
    request->hostStep[size] = '\0';
}

std::string_view stepName(const std::uint64_t code) noexcept
{
    switch (code)
    {
    case 1: return "plugin_load";
    case 2: return "state_read";
    case 3: return "setStateInformation";
    default: return {};
    }
}

std::uint64_t stepCode(const std::string_view step) noexcept
{
    if (step == "plugin_load")
        return 1;
    if (step == "state_read")
        return 2;
    if (step == "setStateInformation")
        return 3;
    return 0;
}

void waitForHelper(MonitorState* state) noexcept
{
    if (state == nullptr || state->complete == nullptr)
        return;
    if (WaitForSingleObject(
            state->complete, kCrashWaitMilliseconds) == WAIT_TIMEOUT
        && state->helperProcess != nullptr)
    {
        TerminateProcess(state->helperProcess, 0xE0000002);
        WaitForSingleObject(state->helperProcess, 1000);
    }
}

[[noreturn]] void requestCapture(
    const std::uint32_t reason, const EXCEPTION_POINTERS* pointers) noexcept
{
    auto* state = activeState;
    if (state != nullptr && state->request != nullptr
        && state->claimed.exchange(1, std::memory_order_acq_rel) == 0)
    {
        state->request->reason = reason;
        state->request->faultingThread = GetCurrentThreadId();
        state->request->exceptionPointers =
            reinterpret_cast<std::uintptr_t>(pointers);
        const auto hostContext =
            activeHostContext.load(std::memory_order_acquire);
        state->request->operationId = hostContext >> 8;
        state->request->hostThread =
            activeHostThread.load(std::memory_order_relaxed);
        copyStep(stepName(hostContext & 0xff), state->request);
        FlushViewOfFile(state->request, sizeof(*state->request));
        SetEvent(state->signal);
        waitForHelper(state);
    }
    else if (state != nullptr)
    {
        waitForHelper(state);
    }
    TerminateProcess(GetCurrentProcess(), 0xE0000001);
    __assume(false);
}

LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* pointers) noexcept
{
    requestCapture(
        pointers != nullptr && pointers->ExceptionRecord != nullptr
            ? pointers->ExceptionRecord->ExceptionCode
            : 0xE0000000,
        pointers);
}

[[noreturn]] void unhandledTerminate() noexcept
{
    RtlCaptureContext(&terminationContext);
    std::memset(&terminationRecord, 0, sizeof(terminationRecord));
    terminationRecord.ExceptionCode = 0xE0000001;
    terminationRecord.ExceptionFlags = 1;
#if defined(_M_ARM64)
    terminationRecord.ExceptionAddress =
        reinterpret_cast<void*>(terminationContext.Pc);
#else
    terminationRecord.ExceptionAddress =
        reinterpret_cast<void*>(terminationContext.Rip);
#endif
    terminationPointers.ExceptionRecord = &terminationRecord;
    terminationPointers.ContextRecord = &terminationContext;
    requestCapture(terminationRecord.ExceptionCode, &terminationPointers);
}

std::wstring quote(const std::filesystem::path& path)
{
    return L"\"" + path.wstring() + L"\"";
}

} // namespace

class CrashMonitor::Impl
{
public:
    Impl(const std::filesystem::path& helper,
         const std::filesystem::path& logDirectory,
         const RuntimeLog& log)
        : helper_(helper)
    {
        if (helper_.empty() || logDirectory.empty())
            return;

        SECURITY_ATTRIBUTES security {};
        security.nLength = sizeof(security);
        security.lpSecurityDescriptor = nullptr;
        security.bInheritHandle = TRUE;
        signal_ = CreateEventW(&security, TRUE, FALSE, nullptr);
        complete_ = CreateEventW(&security, TRUE, FALSE, nullptr);
        normalExit_ = CreateEventW(&security, TRUE, FALSE, nullptr);
        mapping_ = CreateFileMappingW(
            INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0,
            sizeof(CrashRequest), nullptr);
        request_ = mapping_ != nullptr
            ? static_cast<CrashRequest*>(
                  MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CrashRequest)))
            : nullptr;
        auto targetProcess = HANDLE {};
        DuplicateHandle(
            GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
            &targetProcess,
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_TERMINATE
                | SYNCHRONIZE,
            TRUE, 0);

        if (signal_ == nullptr || complete_ == nullptr
            || normalExit_ == nullptr || request_ == nullptr
            || targetProcess == nullptr)
        {
            if (targetProcess != nullptr)
                CloseHandle(targetProcess);
            return;
        }

        std::memset(request_, 0, sizeof(*request_));
        const auto directory = logDirectory.wstring();
        const auto directorySize =
            directory.size() < kPathLength - 1 ? directory.size() : kPathLength - 1;
        std::memcpy(request_->logDirectory, directory.data(),
                    directorySize * sizeof(wchar_t));
        request_->logDirectory[directorySize] = L'\0';
        const auto logBasename = log.path().filename().u8string();
        const auto basenameSize =
            logBasename.size() < kSessionLength - 1
                ? logBasename.size() : kSessionLength - 1;
        std::memcpy(request_->logBasename, logBasename.data(), basenameSize);
        request_->logBasename[basenameSize] = '\0';

        state_.request = request_;
        state_.signal = signal_;
        state_.complete = complete_;
        state_.normalExit = normalExit_;

        std::wstring command = quote(helper_)
            + L" --parent " + std::to_wstring(
                reinterpret_cast<std::uintptr_t>(targetProcess))
            + L" --mapping " + std::to_wstring(
                reinterpret_cast<std::uintptr_t>(mapping_))
            + L" --signal " + std::to_wstring(
                reinterpret_cast<std::uintptr_t>(signal_))
            + L" --complete " + std::to_wstring(
                reinterpret_cast<std::uintptr_t>(complete_))
            + L" --normal " + std::to_wstring(
                reinterpret_cast<std::uintptr_t>(normalExit_));
        std::vector<wchar_t> mutableCommand(command.begin(), command.end());
        mutableCommand.push_back(L'\0');
        STARTUPINFOW startup {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process {};
        if (CreateProcessW(
                helper_.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
        {
            process_ = process.hProcess;
            state_.helperProcess = process_;
            CloseHandle(process.hThread);
            activeState = &state_;
            previousFilter = SetUnhandledExceptionFilter(unhandledFilter);
            previousTerminate = std::set_terminate(unhandledTerminate);
            started_ = true;
        }
        CloseHandle(targetProcess);
    }

    ~Impl()
    {
        stop();
    }

    void stop()
    {
        if (stopped_)
            return;
        stopped_ = true;
        if (started_)
        {
            SetUnhandledExceptionFilter(previousFilter);
            std::set_terminate(previousTerminate);
            activeState = nullptr;
            SetEvent(normalExit_);
            if (process_ != nullptr)
                if (WaitForSingleObject(
                        process_, kCrashWaitMilliseconds) == WAIT_TIMEOUT)
                    TerminateProcess(process_, 0xE0000002);
        }
        if (process_ != nullptr)
            CloseHandle(process_);
        if (request_ != nullptr)
            UnmapViewOfFile(request_);
        if (mapping_ != nullptr)
            CloseHandle(mapping_);
        if (signal_ != nullptr)
            CloseHandle(signal_);
        if (complete_ != nullptr)
            CloseHandle(complete_);
        if (normalExit_ != nullptr)
            CloseHandle(normalExit_);
    }

private:
    std::filesystem::path helper_;
    HANDLE signal_ = nullptr;
    HANDLE complete_ = nullptr;
    HANDLE normalExit_ = nullptr;
    HANDLE mapping_ = nullptr;
    CrashRequest* request_ = nullptr;
    HANDLE process_ = nullptr;
    MonitorState state_;
    bool started_ = false;
    bool stopped_ = false;
};

CrashMonitor::CrashMonitor(
    const std::filesystem::path& helper,
    const std::filesystem::path& logDirectory,
    const RuntimeLog& log)
    : impl_(std::make_unique<Impl>(helper, logDirectory, log))
{
}

CrashMonitor::~CrashMonitor() = default;

void CrashMonitor::stop()
{
    impl_->stop();
}

void setHostCrashContext(
    const std::uint64_t operationId, const std::string_view step)
{
    if (activeState == nullptr || activeState->request == nullptr)
        return;
    activeHostThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    activeHostContext.store(
        (operationId << 8) | stepCode(step), std::memory_order_release);
}

void clearHostCrashContext()
{
    if (activeState == nullptr || activeState->request == nullptr)
        return;
    activeHostThread.store(0, std::memory_order_relaxed);
    activeHostContext.store(0, std::memory_order_release);
}

} // namespace solstice::win

#else // !_WIN32

#include <atomic>

namespace solstice::win
{
namespace
{
std::atomic<std::uint64_t> activeHostContext {0};
} // namespace

class CrashMonitor::Impl
{
public:
    void stop() noexcept {}
};

CrashMonitor::CrashMonitor(
    const std::filesystem::path&,
    const std::filesystem::path&,
    const RuntimeLog&)
    : impl_(std::make_unique<Impl>())
{
}

CrashMonitor::~CrashMonitor() = default;

void CrashMonitor::stop()
{
    impl_->stop();
}

void setHostCrashContext(const std::uint64_t operationId, const std::string_view)
{
    activeHostContext.store(operationId, std::memory_order_release);
}

void clearHostCrashContext()
{
    activeHostContext.store(0, std::memory_order_release);
}

} // namespace solstice::win

#endif // _WIN32
