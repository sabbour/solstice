#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace solstice::soundpacks::detail {

/// Checks one value against the Windows reserved file-name set.
/// The caller owns the value. Any thread can call. The function performs no I/O
/// and returns true when Windows reserves the value.
bool isReservedWindowsFileName(std::wstring_view value);

/// Checks one Windows file-name component with the reserved-name rule.
/// The caller owns the value. Any thread can call. The function performs no I/O
/// and returns false for an unsafe component.
bool safeWindowsFileNameComponent(std::wstring_view value);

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
