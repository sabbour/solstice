#include "SafeProcess.h"

#ifdef _WIN32

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <string_view>
#include <utility>

namespace solstice::win {
namespace {

constexpr DWORD kPollMilliseconds = 10;

std::wstring quoteArgument(const std::wstring& argument)
{
    if (! argument.empty()
        && argument.find_first_of(L" \t\"") == std::wstring::npos)
        return argument;

    std::wstring result;
    result.push_back(L'"');
    std::size_t slashes = 0;
    for (const auto value : argument) {
        if (value == L'\\') {
            ++slashes;
            continue;
        }
        if (value == L'"') {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(value);
            slashes = 0;
            continue;
        }
        result.append(slashes, L'\\');
        slashes = 0;
        result.push_back(value);
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::wstring commandLine(const ProcessRequest& request)
{
    std::wstring result = quoteArgument(request.executable.native());
    for (const auto& argument : request.arguments) {
        result.push_back(L' ');
        result += quoteArgument(argument);
    }
    return result;
}

// Windows reads the block as NAME=VALUE strings, each with a null, and one more null at the end.
std::wstring environmentBlock(const ProcessRequest& request)
{
    std::wstring result;
    auto* parent = GetEnvironmentStringsW();
    for (auto* entry = parent; entry != nullptr && *entry != L'\0';
         entry += std::wcslen(entry) + 1) {
        const std::wstring_view text(entry);
        const auto equals = text.find(L'=', 1);
        const auto name = text.substr(0, equals);
        const auto replaced = std::any_of(
            request.environment.begin(), request.environment.end(),
            [name](const auto& variable) {
                return CompareStringOrdinal(
                           variable.first.data(), static_cast<int>(variable.first.size()),
                           name.data(), static_cast<int>(name.size()), TRUE)
                    == CSTR_EQUAL;
            });
        if (! replaced) {
            result.append(text);
            result.push_back(L'\0');
        }
    }
    if (parent != nullptr)
        FreeEnvironmentStringsW(parent);
    for (const auto& [name, value] : request.environment) {
        result += name + L"=" + value;
        result.push_back(L'\0');
    }
    result.push_back(L'\0');
    return result;
}

std::string lastErrorMessage()
{
    const auto code = GetLastError();
    wchar_t* message = nullptr;
    const auto length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
            | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring wide = length == 0
        ? L"Windows returned process error " + std::to_wstring(code)
        : std::wstring(message, length);
    if (message != nullptr)
        LocalFree(message);
    if (! wide.empty() && wide.back() == L'\n')
        wide.pop_back();
    if (! wide.empty() && wide.back() == L'\r')
        wide.pop_back();

    const auto count = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(std::max(0, count)), '\0');
    if (count > 0)
        WideCharToMultiByte(
            CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
            result.data(), count, nullptr, nullptr);
    return result;
}

void closeHandle(HANDLE& handle)
{
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE)
        CloseHandle(handle);
    handle = nullptr;
}

bool readAvailablePipe(
    HANDLE pipe,
    std::size_t maximumBytes,
    std::string& output)
{
    char buffer[4096];
    while (true) {
        DWORD available = 0;
        if (! PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
            return false;
        if (available == 0)
            return false;

        DWORD read = 0;
        const auto count = static_cast<DWORD>(std::min<std::size_t>(
            available, sizeof(buffer)));
        if (! ReadFile(pipe, buffer, count, &read, nullptr) || read == 0)
            return false;
        if (output.size() + static_cast<std::size_t>(read) > maximumBytes) {
            const auto room = maximumBytes - std::min(maximumBytes, output.size());
            output.append(buffer, room);
            return true;
        }
        output.append(buffer, static_cast<std::size_t>(read));
    }
}

bool cancellationRequested(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

} // namespace

ProcessStatus completeProcessStatus(
    const ProcessStatus status,
    const bool outputLimit,
    const bool errorLimit) noexcept
{
    if (status == ProcessStatus::Completed && (outputLimit || errorLimit))
        return ProcessStatus::OutputLimit;
    return status;
}

ProcessResult runProcess(
    const ProcessRequest& request,
    const std::function<bool()>& cancellation)
{
    if (request.executable.empty() || request.timeout <= std::chrono::milliseconds(0)
        || request.maximumOutputBytes == 0)
        return { ProcessStatus::LaunchError, 0, {}, {},
                 "The process request is invalid." };
    if (cancellationRequested(cancellation))
        return { ProcessStatus::Cancelled, 0, {}, {}, {} };

    SECURITY_ATTRIBUTES security {};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE outputRead = nullptr;
    HANDLE outputWrite = nullptr;
    HANDLE errorRead = nullptr;
    HANDLE errorWrite = nullptr;
    if (! CreatePipe(&outputRead, &outputWrite, &security, 0)
        || ! CreatePipe(&errorRead, &errorWrite, &security, 0)) {
        const auto error = lastErrorMessage();
        closeHandle(outputRead);
        closeHandle(outputWrite);
        closeHandle(errorRead);
        closeHandle(errorWrite);
        return { ProcessStatus::LaunchError, 0, {}, {}, error };
    }
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errorRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nullptr;
    startup.hStdOutput = outputWrite;
    startup.hStdError = errorWrite;
    PROCESS_INFORMATION process {};
    auto line = commandLine(request);
    auto* mutableLine = line.data();
    auto environment = request.environment.empty()
        ? std::wstring()
        : environmentBlock(request);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (request.memoryLimitBytes > 0) {
        limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.ProcessMemoryLimit = static_cast<SIZE_T>(request.memoryLimitBytes);
    }
    if (job == nullptr
        || ! SetInformationJobObject(
            job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
        || ! CreateProcessW(
            request.executable.c_str(),
            mutableLine,
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT
                | (request.belowNormalPriority ? BELOW_NORMAL_PRIORITY_CLASS : 0),
            environment.empty() ? nullptr : environment.data(),
            nullptr,
            &startup,
            &process)
        || ! AssignProcessToJobObject(job, process.hProcess)) {
        const auto error = lastErrorMessage();
        if (process.hProcess != nullptr) {
            TerminateProcess(process.hProcess, 1);
            closeHandle(process.hThread);
            closeHandle(process.hProcess);
        }
        closeHandle(job);
        closeHandle(outputRead);
        closeHandle(outputWrite);
        closeHandle(errorRead);
        closeHandle(errorWrite);
        return { ProcessStatus::LaunchError, 0, {}, {}, error };
    }

    closeHandle(outputWrite);
    closeHandle(errorWrite);
    ProcessResult result;
    ResumeThread(process.hThread);
    closeHandle(process.hThread);

    const auto deadline = std::chrono::steady_clock::now() + request.timeout;
    std::size_t outputStart = 0, errorStart = 0;
    const auto drain = [&](HANDLE pipe, std::string& text, std::size_t& start) {
        const auto previous = text.size();
        const auto limit = readAvailablePipe(pipe, request.maximumOutputBytes, text);
        if (request.onLine && !limit) {
            for (auto end = text.find('\n', previous); end != std::string::npos; end = text.find('\n', start)) {
                auto line = std::string_view(text).substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                    line.remove_suffix(1);
                request.onLine(line);
                start = end + 1;
            }
        }
        return limit;
    };
    ProcessStatus status = ProcessStatus::Completed;
    while (true) {
        const bool outputLimit = drain(outputRead, result.output, outputStart);
        const bool errorLimit = drain(errorRead, result.errorOutput, errorStart);
        if (outputLimit || errorLimit) {
            status = ProcessStatus::OutputLimit;
            break;
        }
        if (cancellationRequested(cancellation)) {
            status = ProcessStatus::Cancelled;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            status = ProcessStatus::TimedOut;
            break;
        }
        const auto wait = WaitForSingleObject(process.hProcess, kPollMilliseconds);
        if (wait == WAIT_OBJECT_0)
            break;
        if (wait == WAIT_FAILED) {
            result.error = lastErrorMessage();
            status = ProcessStatus::IoError;
            break;
        }
    }

    if (status == ProcessStatus::Completed) {
        DWORD exitCode = 0;
        if (! GetExitCodeProcess(process.hProcess, &exitCode)) {
            result.error = lastErrorMessage();
            status = ProcessStatus::IoError;
        } else {
            result.exitCode = static_cast<std::uint32_t>(exitCode);
        }
    } else {
        TerminateJobObject(job, 0);
        WaitForSingleObject(process.hProcess, 1000);
    }
    TerminateJobObject(job, 0);
    closeHandle(process.hProcess);
    const bool outputLimit = drain(outputRead, result.output, outputStart);
    const bool errorLimit = drain(errorRead, result.errorOutput, errorStart);
    status = completeProcessStatus(status, outputLimit, errorLimit);
    closeHandle(outputRead);
    closeHandle(errorRead);
    closeHandle(job);
    result.status = status;
    return result;
}

} // namespace solstice::win

#else // !_WIN32

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

extern char** environ;

namespace solstice::win {
namespace {

constexpr int kPollMilliseconds = 10;

std::string wideToUtf8(std::wstring_view value)
{
    std::string out;
    out.reserve(value.size());
    for (const wchar_t wc : value) {
        const auto cp = static_cast<std::uint32_t>(wc);
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        } else if (cp <= 0x10ffffu) {
            out.push_back(static_cast<char>(0xf0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i]))
            != std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    }
    return true;
}

bool cancellationRequested(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

bool readAvailablePipe(int fd, std::size_t maximumBytes, std::string& output, bool& eof)
{
    char buffer[4096];
    for (;;) {
        const ssize_t n = ::read(fd, buffer, sizeof(buffer));
        if (n > 0) {
            if (output.size() + static_cast<std::size_t>(n) > maximumBytes) {
                const auto room = maximumBytes - std::min(maximumBytes, output.size());
                output.append(buffer, room);
                return true;
            }
            output.append(buffer, static_cast<std::size_t>(n));
            continue;
        }
        if (n == 0) {
            eof = true;
            return false;
        }
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return false;
        eof = true;
        return false;
    }
}

void closeFd(int& fd) noexcept
{
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

} // namespace

ProcessStatus completeProcessStatus(
    const ProcessStatus status,
    const bool outputLimit,
    const bool errorLimit) noexcept
{
    if (status == ProcessStatus::Completed && (outputLimit || errorLimit))
        return ProcessStatus::OutputLimit;
    return status;
}

ProcessResult runProcess(
    const ProcessRequest& request,
    const std::function<bool()>& cancellation)
{
    if (request.executable.empty() || request.timeout <= std::chrono::milliseconds(0)
        || request.maximumOutputBytes == 0)
        return { ProcessStatus::LaunchError, 0, {}, {},
                 "The process request is invalid." };
    if (cancellationRequested(cancellation))
        return { ProcessStatus::Cancelled, 0, {}, {}, {} };

    std::string exe = request.executable.string();
    std::vector<std::string> argStrings;
    argStrings.reserve(request.arguments.size() + 1);
    argStrings.push_back(exe);
    for (const auto& arg : request.arguments)
        argStrings.push_back(wideToUtf8(arg));
    std::vector<char*> argv;
    argv.reserve(argStrings.size() + 1);
    for (auto& s : argStrings)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    std::vector<std::string> envStrings;
    std::vector<std::pair<std::string, std::string>> overrides;
    overrides.reserve(request.environment.size());
    for (const auto& [name, value] : request.environment)
        overrides.emplace_back(wideToUtf8(name), wideToUtf8(value));
    if (environ != nullptr) {
        for (char** entry = environ; *entry != nullptr; ++entry) {
            const std::string_view text(*entry);
            const auto equals = text.find('=');
            const auto name = equals == std::string_view::npos ? text : text.substr(0, equals);
            const bool replaced = std::any_of(
                overrides.begin(), overrides.end(),
                [name](const auto& kv) { return equalsIgnoreCase(kv.first, name); });
            if (!replaced)
                envStrings.emplace_back(text);
        }
    }
    for (const auto& [name, value] : overrides)
        envStrings.push_back(name + "=" + value);
    std::vector<char*> envp;
    envp.reserve(envStrings.size() + 1);
    for (auto& s : envStrings)
        envp.push_back(s.data());
    envp.push_back(nullptr);

    int outPipe[2] { -1, -1 };
    int errPipe[2] { -1, -1 };
    if (::pipe(outPipe) != 0 || ::pipe(errPipe) != 0) {
        const int err = errno;
        closeFd(outPipe[0]);
        closeFd(outPipe[1]);
        closeFd(errPipe[0]);
        closeFd(errPipe[1]);
        return { ProcessStatus::LaunchError, 0, {}, {}, std::generic_category().message(err) };
    }
    ::fcntl(outPipe[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(errPipe[0], F_SETFD, FD_CLOEXEC);

    const pid_t pid = ::fork();
    if (pid < 0) {
        const int err = errno;
        closeFd(outPipe[0]);
        closeFd(outPipe[1]);
        closeFd(errPipe[0]);
        closeFd(errPipe[1]);
        return { ProcessStatus::LaunchError, 0, {}, {}, std::generic_category().message(err) };
    }
    if (pid == 0) {
        ::setpgid(0, 0);
        if (request.belowNormalPriority)
            ::setpriority(PRIO_PROCESS, 0, 10);
        // Do not apply RLIMIT_AS on Linux: PyTorch/CUDA reserves far more virtual address space
        // than its physical RSS, which causes spurious out-of-memory failures.
        (void) request.memoryLimitBytes;
        const int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (devnull > STDERR_FILENO)
                ::close(devnull);
        }
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        ::execve(exe.c_str(), argv.data(), envp.data());
        ::_exit(127);
    }

    closeFd(outPipe[1]);
    closeFd(errPipe[1]);
    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);

    ProcessResult result;
    const auto deadline = std::chrono::steady_clock::now() + request.timeout;
    std::size_t outputStart = 0;
    std::size_t errorStart = 0;
    bool outEof = false;
    bool errEof = false;
    const auto drain = [&](int fd, std::string& text, std::size_t& start, bool& eof) {
        if (fd < 0 || eof)
            return false;
        const auto previous = text.size();
        const bool limit = readAvailablePipe(fd, request.maximumOutputBytes, text, eof);
        if (request.onLine && !limit && text.size() > previous) {
            for (auto end = text.find('\n', start); end != std::string::npos;
                 end = text.find('\n', start)) {
                auto line = std::string_view(text).substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                    line.remove_suffix(1);
                request.onLine(line);
                start = end + 1;
            }
        }
        return limit;
    };

    ProcessStatus status = ProcessStatus::Completed;
    int wstatus = 0;
    bool exited = false;
    while (true) {
        const bool outputLimit = drain(outPipe[0], result.output, outputStart, outEof);
        const bool errorLimit = drain(errPipe[0], result.errorOutput, errorStart, errEof);
        if (outputLimit || errorLimit) {
            status = ProcessStatus::OutputLimit;
            break;
        }
        if (cancellationRequested(cancellation)) {
            status = ProcessStatus::Cancelled;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            status = ProcessStatus::TimedOut;
            break;
        }
        const pid_t waited = ::waitpid(pid, &wstatus, WNOHANG);
        if (waited == pid) {
            exited = true;
            break;
        }
        if (waited < 0 && errno != EINTR) {
            result.error = std::generic_category().message(errno);
            status = ProcessStatus::IoError;
            break;
        }
        struct pollfd fds[2] {};
        nfds_t nfds = 0;
        if (!outEof) {
            fds[nfds].fd = outPipe[0];
            fds[nfds].events = POLLIN;
            ++nfds;
        }
        if (!errEof) {
            fds[nfds].fd = errPipe[0];
            fds[nfds].events = POLLIN;
            ++nfds;
        }
        if (nfds > 0)
            ::poll(fds, nfds, kPollMilliseconds);
        else
            ::poll(nullptr, 0, kPollMilliseconds);
    }

    if (status == ProcessStatus::Completed && exited) {
        if (WIFEXITED(wstatus))
            result.exitCode = static_cast<std::uint32_t>(WEXITSTATUS(wstatus));
        else if (WIFSIGNALED(wstatus))
            result.exitCode = static_cast<std::uint32_t>(128 + WTERMSIG(wstatus));
    } else {
        ::kill(-pid, SIGKILL);
        ::waitpid(pid, &wstatus, 0);
    }
    const bool outputLimit = drain(outPipe[0], result.output, outputStart, outEof);
    const bool errorLimit = drain(errPipe[0], result.errorOutput, errorStart, errEof);
    status = completeProcessStatus(status, outputLimit, errorLimit);
    closeFd(outPipe[0]);
    closeFd(errPipe[0]);
    result.status = status;
    return result;
}

} // namespace solstice::win

#endif // _WIN32
