#include "InstrumentCatalog.h"

#include "CatalogScan.h"
#include "Win.h"

#include <algorithm>
#include <cctype>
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
std::optional<std::string> readInstrumentUuid(const catalog::RoliHeader& header)
{
    if ((header.version != 1U && header.version != 2U) || header.text.size() != 32)
        return std::nullopt;
    if (!std::all_of(header.text.begin(), header.text.end(), [](char ch) {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
        }))
        return std::nullopt;

    const auto& hex = header.text;
    return hex.substr(0, 8) + '-' + hex.substr(8, 4) + '-' + hex.substr(12, 4) + '-' + hex.substr(16, 4) + '-'
        + hex.substr(20);
}

bool validName(const std::string& name)
{
    return !name.empty() && name.find_first_of("\"&<\r\n") == std::string::npos;
}

// Returns the folders between root and file. An error gives no folders.
std::vector<std::string> foldersUnder(const std::filesystem::path& root, const std::filesystem::path& file)
{
    std::error_code error;
    const auto relative = std::filesystem::relative(file, root, error);
    std::vector<std::string> folders;
    if (error)
        return folders;
    for (const auto& part : relative.parent_path())
        folders.push_back(part.u8string());
    return folders;
}

std::string lowercase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

// The Factory Library keeps sampler instruments in Samples\sampler\<category>\<name>, and the Equator 1 and Granular
// sets in Samples\equator1 and Samples\granular. Equator2 shows the Effects folder as the Effect category.
std::string factoryCategory(const std::vector<std::string>& folders)
{
    const auto group = folders.empty() ? std::string {} : lowercase(folders.front());
    if (group == "equator1")
        return "Equator1";
    if (group == "granular")
        return "Granular";
    if (group == "sampler" && folders.size() > 2)
        return folders[1] == "Effects" ? "Effect" : folders[1];
    return "Uncategorized";
}

void scanRoot(const std::filesystem::path& root, WavetableSource source, std::vector<InstrumentEntry>& entries)
{
    for (const auto& file : catalog::findFiles(root, ".roliinstrument"))
    {
        auto name = file.stem().u8string();
        if (!validName(name))
            continue;
        const auto header = catalog::readRoliHeader(file);
        auto uuid = header ? readInstrumentUuid(*header) : std::nullopt;
        if (!uuid)
            continue;
        const auto folders = foldersUnder(root, file);
        InstrumentEntry entry { std::move(*uuid), std::move(name), {}, source, file, {} };
        // A version 2 header with kind 1 after the ID marks a Granular sample set.
        const auto& rest = header->rest;
        const auto granular = header->version == 2U && rest.size() >= 4U
            && rest.compare(0, 4, std::string("\x01\0\0\0", 4)) == 0;
        if (source == WavetableSource::BaseLibrary)
            entry.category = factoryCategory(folders);
        else
            entry.category = granular ? "Granular" : "Uncategorized";
        if (source == WavetableSource::Soundpack && !folders.empty())
            entry.pack = folders.front();
        entries.push_back(std::move(entry));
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

std::filesystem::path defaultUserInstrumentRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::Documents);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Equator2" / "Samples";
}

std::vector<InstrumentEntry> discoverInstruments(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot,
    const std::filesystem::path& userRoot)
{
    std::vector<InstrumentEntry> entries;
    scanRoot(baseLibraryRoot, WavetableSource::BaseLibrary, entries);
    scanRoot(soundpacksRoot, WavetableSource::Soundpack, entries);
    scanRoot(userRoot, WavetableSource::User, entries);

    std::sort(entries.begin(), entries.end(), [](const InstrumentEntry& left, const InstrumentEntry& right) {
        return std::tie(left.source, left.category, left.name, left.uuid, left.file)
            < std::tie(right.source, right.category, right.name, right.uuid, right.file);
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
    return discoverInstruments(defaultBaseInstrumentRoot(), defaultSoundpacksRoot(), defaultUserInstrumentRoot());
}
} // namespace solstice::editor
