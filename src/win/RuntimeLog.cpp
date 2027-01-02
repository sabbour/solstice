#include "RuntimeLog.h"

#include "Win.h"

#ifdef _WIN32

#include <Windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <mutex>
#include <sstream>
#include <system_error>

namespace solstice::win
{
namespace
{
constexpr std::size_t kMaximumRecordBytes = 64U * 1024U;
constexpr std::size_t kSessionRetention = 10;
constexpr std::size_t kCrashRetention = 5;

std::wstring timestampName()
{
    SYSTEMTIME time {};
    GetSystemTime(&time);
    std::array<wchar_t, 40> value {};
    const auto length = swprintf_s(
        value.data(), value.size(), L"%04u%02u%02uT%02u%02u%02u.%03uZ",
        time.wYear, time.wMonth, time.wDay, time.wHour,
        time.wMinute, time.wSecond, time.wMilliseconds);
    return length > 0 ? std::wstring(value.data(), static_cast<std::size_t>(length))
                      : std::wstring(L"unknown");
}

std::string narrowUtf8(const std::wstring& value)
{
    if (value.empty())
        return {};
    const int length = WideCharToMultiByte(
        CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return {};
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), length, nullptr, nullptr);
    return result;
}

std::string escapeField(std::string_view value)
{
    std::string result;
    result.reserve(std::min(value.size(), kMaximumRecordBytes));
    for (const unsigned char valueByte : value)
    {
        if (valueByte == '\\' || valueByte == '"')
        {
            result.push_back('\\');
            result.push_back(static_cast<char>(valueByte));
        }
        else if (valueByte == '\n')
            result += "\\n";
        else if (valueByte == '\r')
            result += "\\r";
        else if (valueByte == '\t')
            result += "\\t";
        else if (valueByte < 0x20)
        {
            constexpr char digits[] = "0123456789abcdef";
            result += "\\u00";
            result.push_back(digits[valueByte >> 4]);
            result.push_back(digits[valueByte & 0x0f]);
        }
        else
            result.push_back(static_cast<char>(valueByte));
    }
    return result;
}

std::size_t utf8Boundary(std::string_view value, std::size_t end)
{
    if (end >= value.size())
        return end;
    while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80)
        --end;
    return end;
}

std::vector<std::filesystem::path> matchingFiles(
    const std::filesystem::path& directory, const std::wstring& prefix,
    const std::wstring& suffix)
{
    std::vector<std::filesystem::path> result;
    std::error_code error;
    if (!std::filesystem::exists(directory, error))
        return result;
    for (const auto& entry : std::filesystem::directory_iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error))
    {
        if (!entry.is_regular_file(error))
            continue;
        const auto name = entry.path().filename().wstring();
        if (name.rfind(prefix, 0) == 0 && name.size() > suffix.size()
            && name.substr(name.size() - suffix.size()) == suffix)
            result.push_back(entry.path());
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.filename().wstring() > right.filename().wstring();
    });
    return result;
}

void retainNewest(const std::filesystem::path& directory,
                   const std::wstring& prefix, const std::wstring& suffix,
                   const std::size_t count)
{
    const auto files = matchingFiles(directory, prefix, suffix);
    for (std::size_t index = count; index < files.size(); ++index)
        DeleteFileW(files[index].c_str());
}

void retainCrashReports(const std::filesystem::path& directory)
{
    const auto markers = matchingFiles(directory, L"crash-", L".txt");
    for (std::size_t index = kCrashRetention; index < markers.size(); ++index)
    {
        const auto marker = markers[index];
        auto dump = marker;
        dump.replace_extension(".dmp");
        if (DeleteFileW(marker.c_str()))
            DeleteFileW(dump.c_str());
    }
}

bool writeAll(const HANDLE file, std::string_view text)
{
    std::size_t position = 0;
    while (position < text.size())
    {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(
            text.size() - position, MAXDWORD));
        DWORD written = 0;
        if (!WriteFile(file, text.data() + position, chunk, &written, nullptr)
            || written != chunk)
            return false;
        position += written;
    }
    return true;
}

} // namespace

class RuntimeLog::Impl
{
public:
    explicit Impl(std::filesystem::path directory, const std::size_t maximumBytes)
        : directory_(std::move(directory)),
          timestamp_(timestampName()),
          pid_(std::to_string(GetCurrentProcessId())),
          sessionId_(narrowUtf8(timestamp_) + "-" + pid_),
          maximumBytes_(std::max<std::size_t>(maximumBytes, 1024))
    {
        cleanup();
        path_ = directory_ / ("solstice-" + sessionId_ + ".log");
        write("startup", {});
    }

    ~Impl()
    {
        close();
    }

    bool write(const std::string_view event, const std::vector<LogField>& fields)
    {
        std::scoped_lock lock(mutex_);
        if (!open())
            return false;

        auto record = format(event, fields);
        LARGE_INTEGER size {};
        if (!GetFileSizeEx(file_, &size))
        {
            close();
            return false;
        }
        const auto used = static_cast<std::size_t>(size.QuadPart);
        if (used > maximumBytes_ - std::min(maximumBytes_, record.size()))
        {
            LARGE_INTEGER zero {};
            if (!SetFilePointerEx(file_, zero, nullptr, FILE_BEGIN)
                || !SetEndOfFile(file_))
            {
                close();
                return false;
            }
            const auto rollover = format("log_rollover", {{ "reason", "size" }});
            if (rollover.size() + record.size() > maximumBytes_)
                record = format(
                    "log_record_truncated",
                    {{ "event", std::string(event.substr(
                        0, utf8Boundary(event, std::min<std::size_t>(
                            event.size(), 128)))) },
                     { "reason", "rollover-size" }});
            if (!writeAll(file_, rollover))
            {
                close();
                return false;
            }
        }
        const bool ok = writeAll(file_, record) && FlushFileBuffers(file_);
        if (!ok)
            close();
        return ok;
    }

    const std::string& sessionId() const noexcept { return sessionId_; }
    const std::filesystem::path& path() const noexcept { return path_; }

private:
    void cleanup()
    {
        if (directory_.empty())
            return;
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        // The new process creates its log after this cleanup.
        retainNewest(directory_, L"solstice-", L".log", kSessionRetention - 1);
        retainCrashReports(directory_);
    }

    bool open()
    {
        if (file_ != INVALID_HANDLE_VALUE)
            return true;
        if (directory_.empty())
            return false;
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        if (error)
            return false;
        file_ = CreateFileW(
            path_.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE)
            return false;
        LARGE_INTEGER zero {};
        LARGE_INTEGER end {};
        if (!SetFilePointerEx(file_, zero, &end, FILE_END))
        {
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        if (file_ != INVALID_HANDLE_VALUE)
            CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
    }

    std::string format(
        const std::string_view event,
        const std::vector<LogField>& fields) const
    {
        const auto now = timestampName();
        std::ostringstream stream;
        stream << "{\"timestamp\":\"" << narrowUtf8(now)
               << "\",\"session\":\"" << escapeField(sessionId_)
               << "\",\"event\":\"" << escapeField(event) << '"';
        for (const auto& [name, value] : fields)
            stream << ",\"" << escapeField(name) << "\":\"" << escapeField(value) << '"';
        stream << "}\n";
        auto record = stream.str();
        if (record.size() > maximumBytes_ || record.size() > kMaximumRecordBytes)
        {
            const auto limit = std::min(maximumBytes_, kMaximumRecordBytes);
            auto eventText = event.substr(
                0, utf8Boundary(event, std::min<std::size_t>(event.size(), 128)));
            const auto escapedEvent = escapeField(eventText);
            record = "{\"timestamp\":\"" + narrowUtf8(now)
                + "\",\"session\":\"" + escapeField(sessionId_)
                + "\",\"event\":\"" + escapedEvent
                + "\",\"outcome\":\"record-truncated\"}\n";
            if (record.size() > limit)
                record.resize(limit);
        }
        return record;
    }

    std::filesystem::path directory_;
    std::wstring timestamp_;
    std::string pid_;
    std::string sessionId_;
    std::size_t maximumBytes_;
    std::filesystem::path path_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::mutex mutex_;
};

RuntimeLog::RuntimeLog(std::filesystem::path directory, const std::size_t maximumBytes)
    : impl_(std::make_unique<Impl>(std::move(directory), maximumBytes))
{
}

RuntimeLog::~RuntimeLog() = default;

std::unique_ptr<RuntimeLog> RuntimeLog::forApplication()
{
    return std::make_unique<RuntimeLog>(diagnosticsDirectory());
}

bool RuntimeLog::write(
    const std::string_view event, const std::vector<LogField>& fields) noexcept
{
    try
    {
        return impl_->write(event, fields);
    }
    catch (...)
    {
        return false;
    }
}

const std::string& RuntimeLog::sessionId() const noexcept
{
    return impl_->sessionId();
}

const std::filesystem::path& RuntimeLog::path() const noexcept
{
    return impl_->path();
}

std::filesystem::path diagnosticsDirectory()
{
    const auto local = knownFolder(KnownFolder::LocalAppData);
    return local.status.ok ? local.path / "Solstice" / "logs"
                           : std::filesystem::path {};
}

} // namespace solstice::win

#else // !_WIN32

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <sstream>
#include <system_error>

namespace solstice::win
{
namespace
{
constexpr std::size_t kMaximumRecordBytes = 64U * 1024U;
constexpr std::size_t kSessionRetention = 10;
constexpr std::size_t kCrashRetention = 5;

std::string timestampName()
{
    const auto now = std::chrono::system_clock::now();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc {};
    if (::gmtime_r(&seconds, &utc) == nullptr)
        return "unknown";
    std::array<char, 40> value {};
    const auto length = std::snprintf(
        value.data(), value.size(), "%04d%02d%02dT%02d%02d%02d.%03lldZ",
        utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour,
        utc.tm_min, utc.tm_sec, static_cast<long long>(ms.count()));
    return length > 0 ? std::string(value.data(), static_cast<std::size_t>(length))
                      : std::string("unknown");
}

std::string escapeField(std::string_view value)
{
    std::string result;
    result.reserve(std::min(value.size(), kMaximumRecordBytes));
    for (const unsigned char valueByte : value)
    {
        if (valueByte == '\\' || valueByte == '"')
        {
            result.push_back('\\');
            result.push_back(static_cast<char>(valueByte));
        }
        else if (valueByte == '\n')
            result += "\\n";
        else if (valueByte == '\r')
            result += "\\r";
        else if (valueByte == '\t')
            result += "\\t";
        else if (valueByte < 0x20)
        {
            constexpr char digits[] = "0123456789abcdef";
            result += "\\u00";
            result.push_back(digits[valueByte >> 4]);
            result.push_back(digits[valueByte & 0x0f]);
        }
        else
            result.push_back(static_cast<char>(valueByte));
    }
    return result;
}

std::size_t utf8Boundary(std::string_view value, std::size_t end)
{
    if (end >= value.size())
        return end;
    while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80)
        --end;
    return end;
}

std::vector<std::filesystem::path> matchingFiles(
    const std::filesystem::path& directory, const std::string& prefix,
    const std::string& suffix)
{
    std::vector<std::filesystem::path> result;
    std::error_code error;
    if (!std::filesystem::exists(directory, error))
        return result;
    for (const auto& entry : std::filesystem::directory_iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error))
    {
        if (!entry.is_regular_file(error))
            continue;
        const auto name = entry.path().filename().string();
        if (name.rfind(prefix, 0) == 0 && name.size() > suffix.size()
            && name.substr(name.size() - suffix.size()) == suffix)
            result.push_back(entry.path());
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.filename().string() > right.filename().string();
    });
    return result;
}

void retainNewest(const std::filesystem::path& directory,
                  const std::string& prefix, const std::string& suffix,
                  const std::size_t count)
{
    const auto files = matchingFiles(directory, prefix, suffix);
    std::error_code ec;
    for (std::size_t index = count; index < files.size(); ++index)
        std::filesystem::remove(files[index], ec);
}

void retainCrashReports(const std::filesystem::path& directory)
{
    const auto markers = matchingFiles(directory, "crash-", ".txt");
    std::error_code ec;
    for (std::size_t index = kCrashRetention; index < markers.size(); ++index)
    {
        const auto marker = markers[index];
        auto dump = marker;
        dump.replace_extension(".dmp");
        if (std::filesystem::remove(marker, ec) && !ec)
            std::filesystem::remove(dump, ec);
    }
}

bool writeAll(int fd, std::string_view text)
{
    std::size_t position = 0;
    while (position < text.size())
    {
        const ssize_t written = ::write(fd, text.data() + position, text.size() - position);
        if (written < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (written == 0)
            return false;
        position += static_cast<std::size_t>(written);
    }
    return true;
}

} // namespace

class RuntimeLog::Impl
{
public:
    explicit Impl(std::filesystem::path directory, const std::size_t maximumBytes)
        : directory_(std::move(directory)),
          timestamp_(timestampName()),
          pid_(std::to_string(::getpid())),
          sessionId_(timestamp_ + "-" + pid_),
          maximumBytes_(std::max<std::size_t>(maximumBytes, 1024))
    {
        cleanup();
        path_ = directory_ / ("solstice-" + sessionId_ + ".log");
        write("startup", {});
    }

    ~Impl()
    {
        close();
    }

    bool write(const std::string_view event, const std::vector<LogField>& fields)
    {
        std::scoped_lock lock(mutex_);
        if (!open())
            return false;

        auto record = format(event, fields);
        struct stat st {};
        if (::fstat(fd_, &st) != 0)
        {
            close();
            return false;
        }
        const auto used = static_cast<std::size_t>(std::max<off_t>(0, st.st_size));
        if (used > maximumBytes_ - std::min(maximumBytes_, record.size()))
        {
            if (::ftruncate(fd_, 0) != 0 || ::lseek(fd_, 0, SEEK_SET) < 0)
            {
                close();
                return false;
            }
            const auto rollover = format("log_rollover", {{ "reason", "size" }});
            if (rollover.size() + record.size() > maximumBytes_)
                record = format(
                    "log_record_truncated",
                    {{ "event", std::string(event.substr(
                        0, utf8Boundary(event, std::min<std::size_t>(
                            event.size(), 128)))) },
                     { "reason", "rollover-size" }});
            if (!writeAll(fd_, rollover))
            {
                close();
                return false;
            }
        }
        const bool ok = writeAll(fd_, record) && ::fsync(fd_) == 0;
        if (!ok)
            close();
        return ok;
    }

    const std::string& sessionId() const noexcept { return sessionId_; }
    const std::filesystem::path& path() const noexcept { return path_; }

private:
    void cleanup()
    {
        if (directory_.empty())
            return;
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        retainNewest(directory_, "solstice-", ".log", kSessionRetention - 1);
        retainCrashReports(directory_);
    }

    bool open()
    {
        if (fd_ >= 0)
            return true;
        if (directory_.empty())
            return false;
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        if (error)
            return false;
        fd_ = ::open(path_.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        return fd_ >= 0;
    }

    void close()
    {
        if (fd_ >= 0)
            ::close(fd_);
        fd_ = -1;
    }

    std::string format(
        const std::string_view event,
        const std::vector<LogField>& fields) const
    {
        const auto now = timestampName();
        std::ostringstream stream;
        stream << "{\"timestamp\":\"" << now
               << "\",\"session\":\"" << escapeField(sessionId_)
               << "\",\"event\":\"" << escapeField(event) << '"';
        for (const auto& [name, value] : fields)
            stream << ",\"" << escapeField(name) << "\":\"" << escapeField(value) << '"';
        stream << "}\n";
        auto record = stream.str();
        if (record.size() > maximumBytes_ || record.size() > kMaximumRecordBytes)
        {
            const auto limit = std::min(maximumBytes_, kMaximumRecordBytes);
            auto eventText = event.substr(
                0, utf8Boundary(event, std::min<std::size_t>(event.size(), 128)));
            const auto escapedEvent = escapeField(eventText);
            record = "{\"timestamp\":\"" + now
                + "\",\"session\":\"" + escapeField(sessionId_)
                + "\",\"event\":\"" + escapedEvent
                + "\",\"outcome\":\"record-truncated\"}\n";
            if (record.size() > limit)
                record.resize(limit);
        }
        return record;
    }

    std::filesystem::path directory_;
    std::string timestamp_;
    std::string pid_;
    std::string sessionId_;
    std::size_t maximumBytes_;
    std::filesystem::path path_;
    int fd_ = -1;
    std::mutex mutex_;
};

RuntimeLog::RuntimeLog(std::filesystem::path directory, const std::size_t maximumBytes)
    : impl_(std::make_unique<Impl>(std::move(directory), maximumBytes))
{
}

RuntimeLog::~RuntimeLog() = default;

std::unique_ptr<RuntimeLog> RuntimeLog::forApplication()
{
    return std::make_unique<RuntimeLog>(diagnosticsDirectory());
}

bool RuntimeLog::write(
    const std::string_view event, const std::vector<LogField>& fields) noexcept
{
    try
    {
        return impl_->write(event, fields);
    }
    catch (...)
    {
        return false;
    }
}

const std::string& RuntimeLog::sessionId() const noexcept
{
    return impl_->sessionId();
}

const std::filesystem::path& RuntimeLog::path() const noexcept
{
    return impl_->path();
}

std::filesystem::path diagnosticsDirectory()
{
    const auto local = knownFolder(KnownFolder::LocalAppData);
    return local.status.ok ? local.path / "Solstice" / "logs"
                           : std::filesystem::path {};
}

} // namespace solstice::win

#endif // _WIN32
