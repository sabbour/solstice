#include "SoundpackPaths.h"

#include <Windows.h>

#include <algorithm>
#include <utility>

namespace solstice::soundpacks::detail {

std::optional<std::wstring> foldWindowsText(std::wstring_view value)
{
    const int length = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                                     value.data(), static_cast<int>(value.size()),
                                     nullptr, 0, nullptr, nullptr, 0);
    if (length == 0)
        return std::nullopt;
    std::wstring output(static_cast<std::size_t>(length), L'\0');
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                      value.data(), static_cast<int>(value.size()),
                      output.data(), static_cast<int>(output.size()),
                      nullptr, nullptr, 0) == 0)
        return std::nullopt;
    return output;
}

std::wstring soundpackPathKey(const std::filesystem::path& value)
{
    std::wstring normalized = value.lexically_normal().wstring();
    std::replace(normalized.begin(), normalized.end(), L'/', L'\\');
    return foldWindowsText(normalized).value_or(std::move(normalized));
}

bool sameSoundpackPath(const std::filesystem::path& left,
                       const std::filesystem::path& right)
{
    return soundpackPathKey(left) == soundpackPathKey(right);
}

} // namespace solstice::soundpacks::detail
