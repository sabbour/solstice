#pragma once

#include "WindowsNames.h"

// The Soundpack code keeps its old names. The Windows name rules belong to win.
namespace solstice::soundpacks::detail {

using solstice::win::foldWindowsText;
using solstice::win::isReservedWindowsFileName;
using solstice::win::safeWindowsFileNameComponent;

inline std::wstring soundpackPathKey(const std::filesystem::path& value)
{
    return solstice::win::windowsPathKey(value);
}

inline bool sameSoundpackPath(const std::filesystem::path& left,
                              const std::filesystem::path& right)
{
    return solstice::win::sameWindowsPath(left, right);
}

} // namespace solstice::soundpacks::detail
