#include "PrismJobRecords.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <windows.h>

namespace solstice::app {
namespace {

constexpr std::string_view kHeader { "solstice-prism-job 1" };
constexpr std::string_view kPrefix { "separation-" };
constexpr std::string_view kExtension { ".job" };

// Two controllers in one process share the owner identity, so the number is process-wide.
std::atomic<std::uint64_t> nextRecord { 0 };

std::uint64_t fileTimeValue(const FILETIME& time)
{
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

// A record file name is "separation-<digits>-<digits>-<digits>.job" in ASCII. The check reads the native name and
// converts nothing, so a name that the code page cannot show never reaches a conversion that can throw.
template <typename Char>
bool recordName(std::basic_string_view<Char> name)
{
    constexpr std::size_t maximumLength = 80;
    if (name.size() > maximumLength || name.size() <= kPrefix.size() + kExtension.size())
        return false;
    for (std::size_t index = 0; index < kPrefix.size(); ++index)
        if (name[index] != static_cast<Char>(kPrefix[index]))
            return false;
    const auto suffix = name.size() - kExtension.size();
    for (std::size_t index = 0; index < kExtension.size(); ++index)
        if (name[suffix + index] != static_cast<Char>(kExtension[index]))
            return false;
    int numbers = 0;
    bool digit = false;
    for (auto index = kPrefix.size(); index < suffix; ++index) {
        const auto character = name[index];
        if (character >= Char('0') && character <= Char('9')) {
            digit = true;
        } else if (character == Char('-') && digit) {
            ++numbers;
            digit = false;
        } else {
            return false;
        }
    }
    return digit && numbers == 2;
}

std::string recordText(const PrismJobOwner& owner)
{
    std::ostringstream text;
    text << kHeader << "\njob " << PrismJobRecords::separationLabel << "\nowner " << owner.processId << ' '
         << owner.started << '\n';
    return text.str();
}

// A record is at most this long. A longer file is not a record of this version, so the scan does not read it.
constexpr std::uintmax_t kMaximumRecordBytes = 128;

// Reads a digit run of at most the width of the value. A sign, a space, or a digit run that overflows fails.
template <typename Value>
bool readNumber(std::string_view text, Value& value)
{
    if (text.empty() || text.size() > 20)
        return false;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc() && parsed.ptr == end && text.front() >= '0' && text.front() <= '9';
}

// The record must be the exact three lines that recordText writes. Any other text gives no owner.
std::optional<PrismJobOwner> parseOwner(std::string_view text)
{
    const auto prefix = std::string(kHeader) + "\njob " + std::string(PrismJobRecords::separationLabel) + "\nowner ";
    if (text.size() <= prefix.size() || text.compare(0, prefix.size(), prefix) != 0 || text.back() != '\n')
        return std::nullopt;
    const auto fields = text.substr(prefix.size(), text.size() - prefix.size() - 1);
    const auto space = fields.find(' ');
    if (space == std::string_view::npos || fields.find_first_not_of("0123456789 ") != std::string_view::npos)
        return std::nullopt;
    PrismJobOwner owner;
    if (!readNumber(fields.substr(0, space), owner.processId) || !readNumber(fields.substr(space + 1), owner.started)
        || !owner.known())
        return std::nullopt;
    return owner;
}

// Reads one record without exceptions. A file that is too large, that changes size, or that cannot open gives no owner.
std::optional<PrismJobOwner> readOwner(const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaximumRecordBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return std::nullopt;
    char bytes[kMaximumRecordBytes + 1] {};
    stream.read(bytes, sizeof(bytes));
    const auto count = static_cast<std::size_t>(stream.gcount());
    if (count != size || stream.bad())
        return std::nullopt;
    return parseOwner(std::string_view(bytes, count));
}

} // namespace

PrismJobOwner currentPrismJobOwner()
{
    FILETIME created {};
    FILETIME exited {};
    FILETIME kernel {};
    FILETIME user {};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return {};
    return { static_cast<std::uint32_t>(GetCurrentProcessId()), fileTimeValue(created) };
}

PrismJobOwnerState prismJobOwnerState(const PrismJobOwner& owner)
{
    if (!owner.known())
        return PrismJobOwnerState::Unknown;
    // Limited query access works for most processes of the same user and needs no SYNCHRONIZE right.
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, owner.processId);
    if (process == nullptr)
        return GetLastError() == ERROR_INVALID_PARAMETER ? PrismJobOwnerState::Exited : PrismJobOwnerState::Unknown;
    auto state = PrismJobOwnerState::Unknown;
    FILETIME created {};
    FILETIME exited {};
    FILETIME kernel {};
    FILETIME user {};
    DWORD code = 0;
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        // A later process can get the same ID. A different creation time means that the owner exited.
        if (fileTimeValue(created) != owner.started)
            state = PrismJobOwnerState::Exited;
        else if (GetExitCodeProcess(process, &code))
            state = code == STILL_ACTIVE ? PrismJobOwnerState::Running : PrismJobOwnerState::Exited;
    }
    CloseHandle(process);
    return state;
}

PrismJobRecords::PrismJobRecords(std::filesystem::path root, PrismJobOwner owner)
    : cache_(std::move(root)), owner_(owner)
{
    if (!cache_.root().empty())
        thread_ = std::thread([this] { run(); });
}

PrismJobRecords::~PrismJobRecords()
{
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

std::string PrismJobRecords::reserveSeparation()
{
    if (cache_.root().empty() || !owner_.known())
        return {};
    return std::string(kPrefix) + std::to_string(owner_.processId) + "-" + std::to_string(owner_.started) + "-"
        + std::to_string(++nextRecord) + std::string(kExtension);
}

bool PrismJobRecords::write(const std::string& name)
{
    if (name.empty())
        return false;
    return cache_.publish(std::filesystem::path("jobs") / name, recordText(owner_)).state
        == PrismCacheWrite::Published;
}

void PrismJobRecords::clear(std::string name)
{
    if (!recordName(std::string_view(name)))
        return;
    post([this, name = std::move(name)] {
        std::error_code error;
        std::filesystem::remove(cache_.root() / "jobs" / name, error);
    });
}

void PrismJobRecords::scan()
{
    post([this] {
        auto found = findInterrupted();
        const std::lock_guard lock(mutex_);
        scanned_ = std::move(found);
    });
}

std::optional<std::optional<PrismInterruptedJob>> PrismJobRecords::takeScan()
{
    const std::lock_guard lock(mutex_);
    return std::exchange(scanned_, std::nullopt);
}

void PrismJobRecords::post(std::function<void()> task)
{
    if (!thread_.joinable())
        return;
    {
        const std::lock_guard lock(mutex_);
        tasks_.push_back(std::move(task));
    }
    wake_.notify_one();
}

// The thread finishes each queued task before it stops, so a quit never drops the removal of an accepted job.
void PrismJobRecords::run()
{
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
            if (tasks_.empty())
                return;
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }
        // A failed removal or scan leaves the files as they are. It must not end the app or stop later tasks.
        try {
            task();
        } catch (...) {
        }
    }
}

std::optional<PrismInterruptedJob> PrismJobRecords::findInterrupted() const
{
    std::optional<PrismInterruptedJob> newest;
    std::filesystem::file_time_type newestTime {};
    std::error_code error;
    const auto folder = cache_.root() / "jobs";
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
        const auto& path = entry->path();
        const auto& native = path.native();
        const auto separator = native.find_last_of(L"\\/");
        const auto name = std::wstring_view(native).substr(separator == std::wstring::npos ? 0 : separator + 1);
        std::error_code fileError;
        if (!recordName(name) || !entry->is_regular_file(fileError) || fileError)
            continue;
        const auto owner = readOwner(path);
        if (!owner || prismJobOwnerState(*owner) != PrismJobOwnerState::Exited)
            continue;
        const auto time = entry->last_write_time(fileError);
        if (fileError)
            continue;
        if (!newest || time > newestTime) {
            // The name passed the ASCII check, so each character converts as it is.
            std::string ascii;
            for (const auto character : name)
                ascii.push_back(static_cast<char>(character));
            newest = PrismInterruptedJob { std::move(ascii) };
            newestTime = time;
        }
    }
    return newest;
}

} // namespace solstice::app
