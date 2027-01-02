#include "WindowsNames.h"

#ifdef _WIN32
#include <Windows.h>
#endif

#include <algorithm>
#include <cwctype>
#include <utility>

namespace solstice::win {

bool isReservedWindowsFileName(std::wstring_view value)
{
    if (value.empty())
        return false;
    std::wstring base(value);
    const auto dot = base.find(L'.');
    if (dot != std::wstring::npos)
        base.resize(dot);
    while (!base.empty() && (base.back() == L' ' || base.back() == L'.'))
        base.pop_back();
    base = foldWindowsText(base).value_or(std::move(base));
    for (wchar_t& character : base)
        if (character >= L'a' && character <= L'z')
            character = static_cast<wchar_t>(character - L'a' + L'A');
    if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL")
        return true;
    return ((base.rfind(L"COM", 0) == 0 || base.rfind(L"LPT", 0) == 0)
            && base.size() == 4
            && base[3] >= L'1' && base[3] <= L'9');
}

bool safeWindowsFileNameComponent(std::wstring_view value)
{
    if (value.empty() || value.front() == L'.' || value.back() == L' '
        || value.back() == L'.')
        return false;
    static constexpr std::wstring_view invalid = L"<>:\"/\\|?*";
    for (const wchar_t character : value) {
        if (character < 32 || invalid.find(character) != std::wstring_view::npos)
            return false;
    }
    return !isReservedWindowsFileName(value);
}

std::optional<std::wstring> foldWindowsText(std::wstring_view value)
{
#ifdef _WIN32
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
#else
    std::wstring output;
    output.reserve(value.size());
    for (const wchar_t ch : value) {
        if (ch >= L'a' && ch <= L'z')
            output.push_back(static_cast<wchar_t>(ch - L'a' + L'A'));
        else
            output.push_back(static_cast<wchar_t>(std::towupper(ch)));
    }
    return output;
#endif
}

std::wstring windowsPathKey(const std::filesystem::path& value)
{
    std::wstring normalized = value.lexically_normal().wstring();
    std::replace(normalized.begin(), normalized.end(), L'/', L'\\');
    return foldWindowsText(normalized).value_or(std::move(normalized));
}

bool sameWindowsPath(const std::filesystem::path& left,
                       const std::filesystem::path& right)
{
    return windowsPathKey(left) == windowsPathKey(right);
}

} // namespace solstice::win
