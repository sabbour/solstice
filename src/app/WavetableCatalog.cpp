#include "WavetableCatalog.h"

#include "Win.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace solstice::app
{
namespace
{
bool isWavetableExtension(const std::filesystem::path& path)
{
    auto ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return ext == ".equatorwavetable";
}

bool validWavetableId(std::string_view id)
{
    if (id.empty())
        return false;
    for (unsigned char ch : id)
    {
        if (ch < 0x20 || ch >= 0x7F)
            return false;
        if (ch == '"' || ch == '&' || ch == '<')
            return false;
    }
    return true;
}

// Equator2 .equatorwavetable files start with "ROLI", a 4-byte little-endian version 1,
// and a null-terminated wavetable ID string at offset 8.
std::optional<std::string> readWavetableId(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    if (!input)
        return std::nullopt;

    std::array<char, 136> header {};
    input.read(header.data(), static_cast<std::streamsize>(header.size()));
    const auto readCount = static_cast<std::size_t>(input.gcount());
    if (readCount < 10)
        return std::nullopt;

    if (header[0] != 'R' || header[1] != 'O' || header[2] != 'L' || header[3] != 'I')
        return std::nullopt;

    const auto version = static_cast<std::uint32_t>(static_cast<unsigned char>(header[4]))
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[5])) << 8U)
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[6])) << 16U)
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[7])) << 24U);
    if (version != 1U)
        return std::nullopt;

    const auto begin = header.begin() + 8;
    const auto end = header.begin() + static_cast<std::ptrdiff_t>(readCount);
    const auto nullPos = std::find(begin, end, '\0');
    if (nullPos == end || nullPos == begin)
        return std::nullopt;

    std::string id(begin, nullPos);
    if (!validWavetableId(id))
        return std::nullopt;
    return id;
}

std::string wavetableCategory(
    const std::filesystem::path& root,
    const std::filesystem::path& file,
    WavetableSource source)
{
    std::error_code error;
    const auto relative = std::filesystem::relative(file, root, error);
    if (error || relative.empty())
        return {};
    if (source == WavetableSource::Soundpack)
    {
        const auto first = relative.begin();
        if (first == relative.end())
            return {};
        const auto next = std::next(first);
        return next == relative.end() ? std::string {} : first->u8string();
    }
    const auto parent = relative.parent_path();
    if (parent.empty() || parent == ".")
        return {};
    return parent.u8string();
}

void scanRoot(
    const std::filesystem::path& root,
    WavetableSource source,
    std::vector<WavetableEntry>& entries)
{
    if (root.empty())
        return;

    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error)
        return;

    const auto rootReparse = win::hasReparsePoint(root);
    if (!rootReparse.status.ok || rootReparse.present)
        return;

    constexpr auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator it(root, options, error);
    std::filesystem::recursive_directory_iterator end;
    while (!error && it != end)
    {
        const auto& entryPath = it->path();
        std::error_code typeError;
        if (it->is_symlink(typeError) || typeError)
        {
            it.disable_recursion_pending();
            it.increment(error);
            continue;
        }
        if (it->is_directory(typeError))
        {
            const auto dirReparse = win::hasReparsePoint(entryPath);
            if (!dirReparse.status.ok || dirReparse.present)
                it.disable_recursion_pending();
            it.increment(error);
            continue;
        }
        if (it->is_regular_file(typeError) && !typeError && isWavetableExtension(entryPath))
        {
            if (auto id = readWavetableId(entryPath))
            {
                entries.push_back({
                    std::move(*id),
                    entryPath.stem().u8string(),
                    wavetableCategory(root, entryPath, source),
                    source,
                    entryPath
                });
            }
        }
        it.increment(error);
    }
}
} // namespace

std::filesystem::path defaultBaseWavetableRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::PublicDocuments);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Equator2" / "Factory Library" / "Wavetables";
}

std::filesystem::path defaultSoundpacksRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::PublicDocuments);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Soundpacks";
}

std::vector<WavetableEntry> discoverWavetables(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot)
{
    std::vector<WavetableEntry> entries;
    scanRoot(baseLibraryRoot, WavetableSource::BaseLibrary, entries);
    scanRoot(soundpacksRoot, WavetableSource::Soundpack, entries);

    std::sort(entries.begin(), entries.end(), [](const WavetableEntry& left, const WavetableEntry& right) {
        return std::tie(left.source, left.category, left.name, left.id)
            < std::tie(right.source, right.category, right.name, right.id);
    });

    std::set<std::string> seen;
    std::vector<WavetableEntry> unique;
    unique.reserve(entries.size());
    for (auto& entry : entries)
    {
        if (seen.insert(entry.id).second)
            unique.push_back(std::move(entry));
    }
    return unique;
}

std::vector<WavetableEntry> discoverWavetables()
{
    return discoverWavetables(defaultBaseWavetableRoot(), defaultSoundpacksRoot());
}
} // namespace solstice::app
