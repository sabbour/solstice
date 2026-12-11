#include "WavetableCatalog.h"

#include "CatalogScan.h"
#include "Win.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace solstice::editor
{
namespace
{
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
    auto header = catalog::readRoliHeader(file);
    if (!header || header->version != 1U || !validWavetableId(header->text))
        return std::nullopt;
    return std::move(header->text);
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
    for (const auto& file : catalog::findFiles(root, ".equatorwavetable"))
    {
        if (auto id = readWavetableId(file))
            entries.push_back({ std::move(*id), file.stem().u8string(), wavetableCategory(root, file, source), source, file });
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
} // namespace solstice::editor
