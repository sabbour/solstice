#include "PrismJobRecords.h"

#include "Win.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fstream>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#include <sys/proc.h>
#endif
#endif

namespace solstice::app {
namespace {

constexpr std::string_view kHeader { "solstice-prism-job 1" };
constexpr std::string_view kHeader2 { "solstice-prism-job 2" };
constexpr std::string_view kPrefix { "separation-" };
constexpr std::string_view kExtension { ".job" };

// Two controllers in one process share the owner identity, so the number is process-wide.
std::atomic<std::uint64_t> nextRecord { 0 };

#ifdef _WIN32
std::uint64_t fileTimeValue(const FILETIME& time)
{
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
#endif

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

// A record is at most this long. A longer file is not a record of a known version, so the scan does not read it.
constexpr std::uintmax_t kMaximumRecordBytes = 320;

// Reads a digit run of at most the width of the value. A sign, a space, a leading zero, or a digit run that
// overflows fails.
template <typename Value>
bool readNumber(std::string_view text, Value& value)
{
    if (text.empty() || text.size() > 20 || (text.size() > 1 && text.front() == '0'))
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

bool hexText(std::string_view text, char lowestLetter, char highestLetter)
{
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [&](const char value) {
        return (value >= '0' && value <= '9') || (value >= lowestLetter && value <= highestLetter);
    });
}

bool recipeText(std::string_view text)
{
    return !text.empty() && text.size() <= 16 && std::all_of(text.begin(), text.end(), [](const char value) {
        return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'z');
    });
}

std::string recordText(const PrismSeparationRetry& retry)
{
    std::ostringstream text;
    text << kHeader2 << "\njob " << PrismJobRecords::separationLabel << "\nsource " << retry.sourceId << "\nclip "
         << retry.start << ' ' << retry.end << "\nmodel " << retry.model << "\nrecipe " << retry.recipe << '\n';
    return text.str();
}

// The owner in a record name. Each number must be a strict digit run, so a name has one owner only.
std::optional<PrismJobOwner> nameOwner(std::string_view name)
{
    if (!recordName(name))
        return std::nullopt;
    const auto fields = name.substr(kPrefix.size(), name.size() - kPrefix.size() - kExtension.size());
    const auto first = fields.find('-');
    const auto second = fields.find('-', first + 1);
    PrismJobOwner owner;
    std::uint64_t number = 0;
    if (!readNumber(fields.substr(0, first), owner.processId)
        || !readNumber(fields.substr(first + 1, second - first - 1), owner.started)
        || !readNumber(fields.substr(second + 1), number) || !owner.known())
        return std::nullopt;
    return owner;
}

// A version 2 record must be the exact six lines that recordText writes. Any other text gives no retry.
std::optional<PrismSeparationRetry> parseRetry(std::string_view text)
{
    const auto prefix = std::string(kHeader2) + "\njob " + std::string(PrismJobRecords::separationLabel) + "\n";
    if (text.size() <= prefix.size() || text.compare(0, prefix.size(), prefix) != 0 || text.back() != '\n')
        return std::nullopt;
    std::array<std::string_view, 4> lines;
    auto rest = text.substr(prefix.size());
    for (auto& line : lines) {
        const auto end = rest.find('\n');
        if (end == std::string_view::npos)
            return std::nullopt;
        line = rest.substr(0, end);
        rest.remove_prefix(end + 1);
    }
    if (!rest.empty())
        return std::nullopt;
    const auto field = [](std::string_view line, std::string_view key) -> std::optional<std::string_view> {
        if (line.size() <= key.size() || line.compare(0, key.size(), key) != 0)
            return std::nullopt;
        return line.substr(key.size());
    };
    const auto source = field(lines[0], "source ");
    const auto clip = field(lines[1], "clip ");
    const auto model = field(lines[2], "model ");
    const auto recipe = field(lines[3], "recipe ");
    if (!source || !clip || !model || !recipe)
        return std::nullopt;
    const auto space = clip->find(' ');
    PrismSeparationRetry retry;
    if (space == std::string_view::npos || !readNumber(clip->substr(0, space), retry.start)
        || !readNumber(clip->substr(space + 1), retry.end))
        return std::nullopt;
    retry.sourceId = std::string(*source);
    retry.model = std::string(*model);
    retry.recipe = std::string(*recipe);
    if (!retry.valid())
        return std::nullopt;
    return retry;
}

struct Record
{
    PrismJobOwner owner;
    std::optional<PrismSeparationRetry> retry;
};

// Reads one record without exceptions. A file that is too large, that changes size, or that cannot open gives no
// record. A version 1 record names its owner in its text. A version 2 record takes its owner from its name.
std::optional<Record> readRecord(const std::filesystem::path& path, std::string_view name)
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
    const std::string_view text(bytes, count);
    if (auto owner = parseOwner(text))
        return Record { *owner, std::nullopt };
    auto retry = parseRetry(text);
    auto owner = nameOwner(name);
    if (!retry || !owner)
        return std::nullopt;
    return Record { *owner, std::move(retry) };
}

// Calls visit with each exact record in folder whose owner has exited.
template <typename Visit>
void forEachExitedRecord(const std::filesystem::path& folder, Visit visit)
{
    std::error_code error;
    for (std::filesystem::directory_iterator entry(win::extendedPath(folder, true), error), end;
         !error && entry != end; entry.increment(error)) {
        const auto& path = entry->path();
        const auto& native = path.native();
        using NativeChar = std::filesystem::path::value_type;
        const auto separator = native.find_last_of(
            std::filesystem::path("/").native() + std::filesystem::path("\\").native());
        const auto name = std::basic_string_view<NativeChar>(native).substr(
            separator == std::filesystem::path::string_type::npos ? 0 : separator + 1);
        std::error_code fileError;
        if (!recordName(name) || !entry->is_regular_file(fileError) || fileError)
            continue;
        // The name passed the ASCII check, so each character converts as it is.
        std::string ascii;
        for (const auto character : name)
            ascii.push_back(static_cast<char>(character));
        auto record = readRecord(path, ascii);
        if (!record || prismJobOwnerState(record->owner) != PrismJobOwnerState::Exited)
            continue;
        visit(*entry, std::move(ascii), std::move(*record));
    }
}

} // namespace

bool PrismSeparationRetry::valid() const
{
    return hexText(sourceId, 'A', 'F') && start < end && hexText(model, 'a', 'f') && recipeText(recipe);
}


#ifdef _WIN32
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
#else
namespace {
bool readProcStat(std::uint32_t pid, char& stateOut, std::uint64_t& startTicksOut)
{
#ifdef __APPLE__
    const pid_t targetPid = pid == 0 ? ::getpid() : static_cast<pid_t>(pid);
    proc_bsdinfo info {};
    if (::proc_pidinfo(targetPid, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != static_cast<int>(sizeof(info)))
        return false;
    stateOut = info.pbi_status == SZOMB ? 'Z' : 'R';
    startTicksOut = static_cast<std::uint64_t>(info.pbi_start_tvsec) * 1000000ULL
        + static_cast<std::uint64_t>(info.pbi_start_tvusec);
    return true;
#else
    const std::string statPath = pid == 0 ? "/proc/self/stat" : ("/proc/" + std::to_string(pid) + "/stat");
    std::ifstream stream(statPath);
    if (!stream)
        return false;
    std::string line;
    if (!std::getline(stream, line))
        return false;
    const auto closeParen = line.rfind(')');
    if (closeParen == std::string::npos || closeParen + 2 >= line.size())
        return false;
    std::istringstream fields(line.substr(closeParen + 2));
    std::string token;
    // Field 3 is state, field 22 is starttime (20 tokens after closeParen: index 0 is state, index 19 is starttime).
    for (int i = 0; i <= 19; ++i) {
        if (!(fields >> token))
            return false;
        if (i == 0)
            stateOut = token.empty() ? '?' : token[0];
        else if (i == 19) {
            try {
                startTicksOut = std::stoull(token);
            } catch (...) {
                return false;
            }
        }
    }
    return true;
#endif
}
} // namespace

PrismJobOwner currentPrismJobOwner()
{
    char state = '?';
    std::uint64_t started = 0;
    if (!readProcStat(0, state, started))
        return {};
    return { static_cast<std::uint32_t>(::getpid()), started };
}

PrismJobOwnerState prismJobOwnerState(const PrismJobOwner& owner)
{
    if (!owner.known())
        return PrismJobOwnerState::Unknown;
    char state = '?';
    std::uint64_t started = 0;
    if (!readProcStat(owner.processId, state, started))
        return PrismJobOwnerState::Exited;
    if (started != owner.started || state == 'Z')
        return PrismJobOwnerState::Exited;
    return PrismJobOwnerState::Running;
}
#endif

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

bool PrismJobRecords::write(const std::string& name, const std::optional<PrismSeparationRetry>& retry)
{
    if (name.empty())
        return false;
    const auto text = retry && retry->valid() ? recordText(*retry) : recordText(owner_);
    return cache_.publish(std::filesystem::path("jobs") / name, text).state == PrismCacheWrite::Published;
}

bool PrismJobRecords::claim(const std::string& from, const std::string& to) const
{
    if (cache_.root().empty() || !nameOwner(from) || !nameOwner(to) || from == to)
        return false;
#ifdef _WIN32
    // Two MoveFileExW calls on one name can both succeed, because each opens the file before the other renames it.
    // A handle without sharing stops that: a second claim cannot open the file while the first holds it, and it
    // finds no file after the rename. A rename in one folder is atomic, so a crash leaves the record under one name.
    const auto file = CreateFileW(cache_.path(std::filesystem::path("jobs") / from).c_str(),
                                  DELETE | SYNCHRONIZE, 0, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    const auto target = cache_.path(std::filesystem::path("jobs") / to).wstring();
    const auto nameBytes = target.size() * sizeof(wchar_t);
    std::vector<std::byte> buffer(sizeof(FILE_RENAME_INFO) + nameBytes);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = nullptr;
    info->FileNameLength = static_cast<DWORD>(nameBytes);
    std::memcpy(info->FileName, target.data(), nameBytes);
    const auto renamed = SetFileInformationByHandle(file, FileRenameInfo, info, static_cast<DWORD>(buffer.size()));
    CloseHandle(file);
    return renamed != FALSE;
#else
    const auto src = cache_.path(std::filesystem::path("jobs") / from);
    const auto dst = cache_.path(std::filesystem::path("jobs") / to);
    if (::link(src.c_str(), dst.c_str()) != 0)
        return false;
    ::unlink(src.c_str());
    return true;
#endif
}

void PrismJobRecords::clear(std::string name)
{
    if (!recordName(std::string_view(name)))
        return;
    post([this, name = std::move(name)] {
        std::error_code error;
        std::filesystem::remove(cache_.path(std::filesystem::path("jobs") / name), error);
    });
}

void PrismJobRecords::clearSource(std::string sourceId)
{
    if (!hexText(sourceId, 'A', 'F'))
        return;
    post([this, sourceId = std::move(sourceId)] { removeSourceRecords(sourceId); });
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
    forEachExitedRecord(cache_.path("jobs"), [&](const std::filesystem::directory_entry& entry, std::string name, Record record) {
        std::error_code fileError;
        const auto time = entry.last_write_time(fileError);
        if (fileError)
            return;
        if (!newest || time > newestTime) {
            newest = PrismInterruptedJob { std::move(name), std::move(record.retry) };
            newestTime = time;
        }
    });
    return newest;
}

void PrismJobRecords::removeSourceRecords(const std::string& sourceId) const
{
    std::vector<std::filesystem::path> matches;
    forEachExitedRecord(cache_.path("jobs"), [&](const std::filesystem::directory_entry& entry, const std::string&, const Record& record) {
        if (record.retry && record.retry->sourceId == sourceId)
            matches.push_back(entry.path());
    });
    for (const auto& path : matches) {
        std::error_code error;
        std::filesystem::remove(path, error);
    }
}

} // namespace solstice::app
