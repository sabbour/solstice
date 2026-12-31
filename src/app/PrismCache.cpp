#include "PrismCache.h"

#include "Win.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>

#include <windows.h>

namespace solstice::app {
namespace {

bool safeRelativePath(const std::filesystem::path& path)
{
    if (path.empty() || path.is_absolute() || path.has_root_name())
        return false;
    return std::all_of(path.begin(), path.end(), [](const auto& part) {
        return part != L"." && part != L"..";
    });
}

std::vector<std::byte> asBytes(std::string_view text)
{
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (const auto value : text)
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    return result;
}

std::string pathFailure(std::string_view operation, const std::filesystem::path& path,
                        int error, const std::string& message)
{
    return std::string(operation) + " failed (native " + std::to_string(error) + "): " + message
        + " Path (" + std::to_string(path.native().size()) + "): " + path.u8string();
}

} // namespace

PrismCache::PrismCache(std::filesystem::path root)
    : root_(win::extendedPath(root))
{
}

PrismCacheWriteResult PrismCache::publish(
    const std::filesystem::path& relativePath, std::string_view bytes)
{
    return publish(relativePath, bytes, {});
}

PrismCacheWriteResult PrismCache::publish(
    const std::filesystem::path& relativePath, std::string_view bytes,
    const std::function<bool()>& cancellation)
{
    if (cancellation && cancellation())
        return { PrismCacheWrite::Cancelled, {}, "The PRISM cache write was cancelled." };
    if (! safeRelativePath(relativePath))
        return { PrismCacheWrite::InvalidPath, {}, "The PRISM cache path is not relative." };

    const auto target = path(relativePath);
    std::error_code error;
    // Windows can reject a 248-character directory even when its file fits MAX_PATH.
    std::filesystem::create_directories(win::extendedPath(target.parent_path(), true), error);
    if (error)
        return { PrismCacheWrite::IoError, target,
                 pathFailure("create_directories", target.parent_path(), error.value(), error.message())
                     + " Target (" + std::to_string(target.native().size()) + "): " + target.u8string(),
                 static_cast<unsigned long>(error.value()) };

    auto staged = win::writeTempFile(target, asBytes(bytes));
    if (! staged.status.ok)
        return { PrismCacheWrite::IoError, target, staged.status.message
                 + " Target (" + std::to_string(target.native().size()) + "): " + target.u8string(),
                 staged.status.error };

    const auto published = win::publishNewFile(staged.path, target);
    if (published.ok)
        return { PrismCacheWrite::Published, target, {} };

    const auto removed = win::removeCreatedTemp(staged.path);
    const auto publishError = pathFailure("MoveFileExW", target, static_cast<int>(published.error), published.message)
        + " Staged (" + std::to_string(staged.path.native().size()) + "): " + staged.path.u8string();
    if (published.error == ERROR_FILE_EXISTS || published.error == ERROR_ALREADY_EXISTS)
        return { PrismCacheWrite::Existing, target, removed.ok ? std::string {}
            : pathFailure("DeleteFileW", staged.path, static_cast<int>(removed.error), removed.message),
            removed.ok ? 0UL : removed.error };
    return { PrismCacheWrite::IoError, target, publishError, published.error };
}

PrismCacheReadResult PrismCache::read(
    const std::filesystem::path& relativePath) const
{
    if (! safeRelativePath(relativePath))
        return { false, true, {} };

    const auto target = path(relativePath);
    std::ifstream stream(target, std::ios::binary);
    if (! stream) {
        const bool missing = ! std::filesystem::exists(target);
        return { false, ! missing, {} };
    }
    std::vector<char> values {
        std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()
    };
    std::vector<std::byte> bytes;
    bytes.reserve(values.size());
    for (const auto value : values)
        bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    return { true, false, std::move(bytes) };
}

std::size_t PrismCache::removeStagingFiles() const
{
    std::error_code error;
    const auto root = win::extendedPath(root_, true);
    if (! std::filesystem::exists(root, error) || error)
        return 0;

    std::size_t removed = 0;
    for (std::filesystem::recursive_directory_iterator
             iterator(root, std::filesystem::directory_options::skip_permission_denied, error),
             end;
         iterator != end;
         iterator.increment(error)) {
        if (error) {
            error.clear();
            continue;
        }
        if (! iterator->is_regular_file())
            continue;
        const auto name = iterator->path().filename().wstring();
        if (name.rfind(L".solstice-", 0) == 0 &&
            name.size() >= 4 && name.compare(name.size() - 4, 4, L".tmp") == 0) {
            std::filesystem::remove(win::extendedPath(iterator->path(), true), error);
            if (! error)
                ++removed;
            error.clear();
        }
    }
    return removed;
}

const std::filesystem::path& PrismCache::root() const noexcept
{
    return root_;
}

std::filesystem::path PrismCache::path(const std::filesystem::path& relativePath) const
{
    return relativePath.empty() ? root_ : win::extendedPath(root_ / relativePath);
}

PrismCacheRemove PrismCache::removeSource(std::string_view sourceId) const
{
    const auto hex = [](const char value) { return (value >= '0' && value <= '9') || (value >= 'A' && value <= 'F'); };
    if (root_.empty() || sourceId.size() != 64 || !std::all_of(sourceId.begin(), sourceId.end(), hex))
        return PrismCacheRemove::InvalidId;
    std::error_code error;
    const auto folder = path(std::filesystem::path("sources") / std::string(sourceId));
    if (!std::filesystem::exists(folder, error))
        return error ? PrismCacheRemove::IoError : PrismCacheRemove::Missing;
    const auto removed = path("removed");
    std::filesystem::create_directories(removed, error);
    if (error)
        return PrismCacheRemove::IoError;
    static std::atomic<std::uint64_t> next { 0 };
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto destination = win::extendedPath(removed / (std::string(sourceId) + "-" + std::to_string(stamp) + "-"
                                                          + std::to_string(++next)));
    std::filesystem::rename(folder, destination, error);
    if (error)
        return PrismCacheRemove::IoError;
    for (std::filesystem::directory_iterator entry(win::extendedPath(removed, true), error), end;
         !error && entry != end; entry.increment(error)) {
        std::error_code entryError;
        std::filesystem::remove_all(win::extendedPath(entry->path(), true), entryError);
    }
    return PrismCacheRemove::Removed;
}

} // namespace solstice::app
