#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

enum class PrismCacheWrite {
    Published,
    Existing,
    InvalidPath,
    IoError,
    Cancelled
};

/**
 * The caller owns the result. Any worker can read it. I/O errors name the
 * operation, native error, and path lengths. nativeError is zero without an error.
 */
struct PrismCacheWriteResult {
    PrismCacheWrite state = PrismCacheWrite::IoError;
    std::filesystem::path path;
    std::string error;
    unsigned long nativeError = 0;
};

enum class PrismCacheRemove {
    Removed,
    Missing,
    InvalidId,
    IoError
};

/** The caller owns the bytes and result. Missing files return an empty vector. */
struct PrismCacheReadResult {
    bool found = false;
    bool error = false;
    std::vector<std::byte> bytes;
};

/**
 * Stores completed PRISM cache entries under one local root.
 *
 * The caller owns the object. Worker threads can publish and read distinct
 * entries. A failed publish leaves no completed entry at that path. An existing
 * entry is never replaced.
 */
class PrismCache final
{
public:
    /** The caller owns the root path. Construction performs no I/O. */
    explicit PrismCache(std::filesystem::path root);

    /**
     * A worker can publish text without changing an existing entry.
     * Invalid paths and I/O failures return a failed state.
     */
    [[nodiscard]] PrismCacheWriteResult publish(
        const std::filesystem::path& relativePath, std::string_view bytes);
    /**
     * A worker can publish text while cancellation is still false.
     * The cancellation runs immediately before cache I/O. A true result
     * returns Cancelled without changing the entry.
     */
    [[nodiscard]] PrismCacheWriteResult publish(
        const std::filesystem::path& relativePath, std::string_view bytes,
        const std::function<bool()>& cancellation);
    /**
     * A worker can read a completed entry. Missing data returns found false.
     * Other read failures return error true.
     */
    [[nodiscard]] PrismCacheReadResult read(
        const std::filesystem::path& relativePath) const;
    /** A worker can remove restart staging files. The count omits failed removals. */
    [[nodiscard]] std::size_t removeStagingFiles() const;
    /**
     * A worker can remove the cached data of one source: the folder
     * sources/sourceId with its audio copy, clips, stems, mix, and notes. It
     * first renames the folder below removed in one atomic step, so the source
     * is either complete or gone. A file that another handle holds makes the
     * rename fail with IoError, and the folder stays unchanged. Then it
     * deletes the removed folder and each earlier folder there. A file that
     * stays there is never listed as a source, and the next removal tries it
     * again. sourceId must be 64 uppercase hex characters, or the result is
     * InvalidId and nothing changes. A missing folder gives Missing.
     */
    [[nodiscard]] PrismCacheRemove removeSource(std::string_view sourceId) const;
    /** Code on any thread can read the owned root path. Long roots use the Windows extended form. */
    [[nodiscard]] const std::filesystem::path& root() const noexcept;
    /**
     * Joins a relative path to the root. Any thread can call. The caller owns
     * the result. It performs no I/O. Long DOS and UNC paths use the Windows
     * extended form; short and empty paths keep their form.
     */
    [[nodiscard]] std::filesystem::path path(const std::filesystem::path& relativePath) const;

private:
    std::filesystem::path root_;
};

} // namespace solstice::app
