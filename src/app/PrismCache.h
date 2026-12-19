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

/** The caller owns the result. Code on any worker thread can call. */
struct PrismCacheWriteResult {
    PrismCacheWrite state = PrismCacheWrite::IoError;
    std::filesystem::path path;
    std::string error;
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
     * A worker can copy one file without changing an existing entry.
     * An expected hash rejects a staged or existing file with different bytes.
     * The cancel callback runs before copy and publish. A cancelled copy removes
     * its staging file.
     */
    [[nodiscard]] PrismCacheWriteResult publishFile(
        const std::filesystem::path& relativePath,
        const std::filesystem::path& source,
        std::string_view expectedSha256 = {},
        const std::function<bool()>& cancelled = {});
    /**
     * A worker can read a completed entry. Missing data returns found false.
     * Other read failures return error true.
     */
    [[nodiscard]] PrismCacheReadResult read(
        const std::filesystem::path& relativePath) const;
    /** A worker can remove restart staging files. The count omits failed removals. */
    [[nodiscard]] std::size_t removeStagingFiles() const;
    /** Code on any thread can read the owned root path. */
    [[nodiscard]] const std::filesystem::path& root() const noexcept;

private:
    std::filesystem::path root_;
};

} // namespace solstice::app
