#include "InstrumentCatalog.h"

#include "CatalogScan.h"
#include "Win.h"

#include <algorithm>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace solstice::editor
{
namespace
{
// Equator2 .roliinstrument files start with "ROLI", a 4-byte little-endian version 1 or 2,
// and a null-terminated 32-digit lowercase hex ID at offset 8. Presets store the same ID with hyphens.
std::optional<std::string> readInstrumentUuid(const std::filesystem::path& file)
{
    const auto header = catalog::readRoliHeader(file);
    if (!header || (header->version != 1U && header->version != 2U) || header->text.size() != 32)
        return std::nullopt;
    if (!std::all_of(header->text.begin(), header->text.end(), [](char ch) {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
        }))
        return std::nullopt;

    const auto& hex = header->text;
    return hex.substr(0, 8) + '-' + hex.substr(8, 4) + '-' + hex.substr(12, 4) + '-' + hex.substr(16, 4) + '-'
        + hex.substr(20);
}

bool validName(const std::string& name)
{
    return !name.empty() && name.find_first_of("\"&<\r\n") == std::string::npos;
}

std::string firstFolder(const std::filesystem::path& root, const std::filesystem::path& file)
{
    std::error_code error;
    const auto relative = std::filesystem::relative(file, root, error);
    if (error || relative.empty() || std::next(relative.begin()) == relative.end())
        return {};
    return relative.begin()->u8string();
}

void scanRoot(const std::filesystem::path& root, WavetableSource source, std::vector<InstrumentEntry>& entries)
{
    for (const auto& file : catalog::findFiles(root, ".roliinstrument"))
    {
        auto name = file.stem().u8string();
        if (!validName(name))
            continue;
        if (auto uuid = readInstrumentUuid(file))
            entries.push_back({ std::move(*uuid), std::move(name), firstFolder(root, file), source, file });
    }
}
} // namespace

std::filesystem::path defaultBaseInstrumentRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::PublicDocuments);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Equator2" / "Factory Library" / "Samples";
}

std::vector<InstrumentEntry> discoverInstruments(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot)
{
    std::vector<InstrumentEntry> entries;
    scanRoot(baseLibraryRoot, WavetableSource::BaseLibrary, entries);
    scanRoot(soundpacksRoot, WavetableSource::Soundpack, entries);

    std::sort(entries.begin(), entries.end(), [](const InstrumentEntry& left, const InstrumentEntry& right) {
        return std::tie(left.source, left.category, left.name, left.uuid)
            < std::tie(right.source, right.category, right.name, right.uuid);
    });

    std::set<std::string> seen;
    std::vector<InstrumentEntry> unique;
    unique.reserve(entries.size());
    for (auto& entry : entries)
    {
        if (seen.insert(entry.uuid).second)
            unique.push_back(std::move(entry));
    }
    return unique;
}

std::vector<InstrumentEntry> discoverInstruments()
{
    return discoverInstruments(defaultBaseInstrumentRoot(), defaultSoundpacksRoot());
}
} // namespace solstice::editor
