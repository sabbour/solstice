#include "PrismCache.h"

#include "Win.h"

#include <algorithm>
#include <fstream>
#include <iterator>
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

} // namespace

PrismCache::PrismCache(std::filesystem::path root)
    : root_(std::move(root))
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

    const auto target = root_ / relativePath;
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error)
        return { PrismCacheWrite::IoError, target, error.message() };

    auto staged = win::writeTempFile(target, asBytes(bytes));
    if (! staged.status.ok)
        return { PrismCacheWrite::IoError, target, staged.status.message };

    const auto published = win::publishNewFile(staged.path, target);
    if (published.ok)
        return { PrismCacheWrite::Published, target, {} };

    const auto removed = win::removeCreatedTemp(staged.path);
    if (published.error == ERROR_FILE_EXISTS || published.error == ERROR_ALREADY_EXISTS)
        return { PrismCacheWrite::Existing, target, removed.ok ? std::string {} : removed.message };
    return { PrismCacheWrite::IoError, target, published.message };
}

PrismCacheReadResult PrismCache::read(
    const std::filesystem::path& relativePath) const
{
    if (! safeRelativePath(relativePath))
        return { false, true, {} };

    std::ifstream stream(root_ / relativePath, std::ios::binary);
    if (! stream) {
        const bool missing = ! std::filesystem::exists(root_ / relativePath);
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
    if (! std::filesystem::exists(root_, error) || error)
        return 0;

    std::size_t removed = 0;
    for (std::filesystem::recursive_directory_iterator
             iterator(root_, std::filesystem::directory_options::skip_permission_denied, error),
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
            std::filesystem::remove(iterator->path(), error);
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

} // namespace solstice::app
