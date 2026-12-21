#include "PrismJobRecords.h"

#include <algorithm>
#include <atomic>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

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

bool recordName(const std::filesystem::path& path)
{
    const auto name = path.filename().string();
    return name.size() > kPrefix.size() + kExtension.size() && name.compare(0, kPrefix.size(), kPrefix) == 0
        && name.compare(name.size() - kExtension.size(), kExtension.size(), kExtension) == 0
        && name.find_first_of("/\\") == std::string::npos;
}

std::string recordText(const PrismJobOwner& owner)
{
    std::ostringstream text;
    text << kHeader << "\njob " << PrismJobRecords::separationLabel << "\nowner " << owner.processId << ' '
         << owner.started << '\n';
    return text.str();
}

// A record that does not have the exact three lines gives no owner, so the scan leaves it alone.
std::optional<PrismJobOwner> readOwner(const std::vector<std::byte>& bytes)
{
    std::string text;
    text.reserve(bytes.size());
    for (const auto value : bytes)
        text.push_back(static_cast<char>(value));
    std::istringstream lines(text);
    std::string header;
    std::string job;
    std::string owner;
    if (!std::getline(lines, header) || header != kHeader || !std::getline(lines, job)
        || job != "job " + std::string(PrismJobRecords::separationLabel) || !std::getline(lines, owner))
        return std::nullopt;
    std::istringstream fields(owner);
    std::string word;
    PrismJobOwner result;
    if (!(fields >> word >> result.processId >> result.started) || word != "owner" || !result.known())
        return std::nullopt;
    return result;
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
    if (name.empty() || !recordName(name))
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
        task();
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
        std::error_code fileError;
        if (!recordName(path) || !entry->is_regular_file(fileError) || fileError)
            continue;
        const auto read = cache_.read(std::filesystem::path("jobs") / path.filename());
        if (!read.found)
            continue;
        const auto owner = readOwner(read.bytes);
        if (!owner || prismJobOwnerState(*owner) != PrismJobOwnerState::Exited)
            continue;
        const auto time = entry->last_write_time(fileError);
        if (fileError)
            continue;
        if (!newest || time > newestTime) {
            newest = PrismInterruptedJob { path.filename().string() };
            newestTime = time;
        }
    }
    return newest;
}

} // namespace solstice::app
