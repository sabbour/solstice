#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace solstice::soundpacks::detail {

/// Folds text with the Windows invariant uppercase mapping.
/// The caller owns the returned text. Any thread can call. A Windows mapping
/// failure returns no value and leaves the input unchanged.
std::optional<std::wstring> foldWindowsText(std::wstring_view value);

/// Builds a normalized Windows comparison key.
/// The caller owns the key. Any thread can call. A folding failure returns a
/// normalized path key without the case fold.
std::wstring soundpackPathKey(const std::filesystem::path& value);

/// Compares paths with Windows case rules.
/// The caller owns the paths. Any thread can call. The function performs no I/O
/// and cannot throw except for path string allocation failure.
bool sameSoundpackPath(const std::filesystem::path& left,
                       const std::filesystem::path& right);

} // namespace solstice::soundpacks::detail
