#include "WavetableCatalog.h"

#include "CatalogScan.h"
#include "Win.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace solstice::editor
{
namespace
{
bool validText(std::string_view text)
{
    if (text.empty())
        return false;
    for (unsigned char ch : text)
    {
        if (ch < 0x20 || ch >= 0x7F)
            return false;
        if (ch == '"' || ch == '&' || ch == '<')
            return false;
    }
    return true;
}

struct WavetableHeader
{
    std::string id;
    std::string category;
};

// Equator2 .equatorwavetable files start with "ROLI", a 4-byte little-endian version 1, the null-terminated
// wavetable ID, a 4-byte format flag 1, and the null-terminated category.
std::optional<WavetableHeader> readWavetableHeader(const std::filesystem::path& file)
{
    auto header = catalog::readRoliHeader(file);
    if (!header || header->version != 1U || !validText(header->text))
        return std::nullopt;
    WavetableHeader result { std::move(header->text), {} };
    const auto& rest = header->rest;
    if (rest.size() > 4U && std::memcmp(rest.data(), "\x01\x00\x00\x00", 4U) == 0)
    {
        const auto end = rest.find('\0', 4U);
        if (end != std::string::npos && validText(std::string_view(rest).substr(4U, end - 4U)))
            result.category = rest.substr(4U, end - 4U);
    }
    return result;
}

std::filesystem::path relativeTo(const std::filesystem::path& root, const std::filesystem::path& file)
{
    std::error_code error;
    auto relative = std::filesystem::relative(file, root, error);
    return error ? std::filesystem::path {} : relative;
}

std::string firstFolder(const std::filesystem::path& relative)
{
    if (relative.empty() || std::next(relative.begin()) == relative.end())
        return {};
    return relative.begin()->u8string();
}

void scanRoot(
    const std::filesystem::path& root,
    WavetableSource source,
    std::vector<WavetableEntry>& entries)
{
    for (const auto& file : catalog::findFiles(root, ".equatorwavetable"))
    {
        auto header = readWavetableHeader(file);
        if (!header)
            continue;
        const auto relative = relativeTo(root, file);
        WavetableEntry entry { std::move(header->id), file.stem().u8string(), {}, source, file, {} };
        if (source == WavetableSource::BaseLibrary)
        {
            // The Factory Library keeps each category in its own folder.
            const auto parent = relative.parent_path();
            entry.category = parent.empty() ? header->category : parent.filename().u8string();
        }
        else
        {
            entry.category = header->category;
            if (source == WavetableSource::Soundpack)
                entry.pack = firstFolder(relative);
        }
        if (entry.category.empty())
            entry.category = "Uncategorized";
        entries.push_back(std::move(entry));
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

std::filesystem::path defaultUserWavetableRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::Documents);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Equator2" / "Samples" / "Wavetables";
}

std::vector<WavetableEntry> builtInWavetables()
{
    std::vector<WavetableEntry> entries;
    for (const auto& [id, name] : { std::pair { "pulse", "Pulse" }, std::pair { "sawtooth", "Sawtooth" },
                                    std::pair { "sine", "Sine" }, std::pair { "square", "Square" },
                                    std::pair { "triangle", "Triangle" } })
        entries.push_back({ id, name, "Single Cycle", WavetableSource::BuiltIn, {}, {} });
    // Equator2 keeps 44 numbered digital cycles from Equator 1 in its binary.
    for (int number = 1; number <= 44; ++number)
        entries.push_back({ "digital_" + std::to_string(number), "Digital " + std::to_string(number), "Equator1",
                            WavetableSource::BuiltIn, {}, {} });
    return entries;
}

std::vector<WavetableEntry> discoverWavetables(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot,
    const std::filesystem::path& userRoot)
{
    std::vector<WavetableEntry> entries;
    scanRoot(baseLibraryRoot, WavetableSource::BaseLibrary, entries);
    scanRoot(soundpacksRoot, WavetableSource::Soundpack, entries);
    scanRoot(userRoot, WavetableSource::User, entries);

    std::sort(entries.begin(), entries.end(), [](const WavetableEntry& left, const WavetableEntry& right) {
        return std::tie(left.source, left.category, left.name, left.id, left.file)
            < std::tie(right.source, right.category, right.name, right.id, right.file);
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
    auto entries = builtInWavetables();
    for (auto& entry : discoverWavetables(defaultBaseWavetableRoot(), defaultSoundpacksRoot(), defaultUserWavetableRoot()))
        entries.push_back(std::move(entry));
    return entries;
}
} // namespace solstice::editor
