#pragma once

#include "Preset.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace solstice::editor
{
/**
 * Identifies who owns one open preset. The value has no process resources.
 * Any thread can copy it. It cannot fail.
 */
enum class PresetSource
{
    Draft,
    UserFile,
    FactoryLibrary
};

/**
 * One document request sent from the editor to an engine.
 *
 * The editor owns the document until the engine returns. The engine copies
 * each value that it keeps. The message thread creates the value. Invalid
 * byte data is reported by the engine as a failed commit.
 */
struct DocumentCommit
{
    std::uint64_t baseRevision { 0 };
    std::shared_ptr<const preset::PresetDocument> document;
    std::optional<std::filesystem::path> path;
    PresetSource source { PresetSource::Draft };
    std::optional<std::string> savedDigest;
};

/**
 * Result of one engine operation. The caller owns the error text.
 * Only the message thread writes and reads it.
 */
struct CommitResult
{
    bool accepted { true };
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return accepted && error.empty(); }
};
} // namespace solstice::editor
