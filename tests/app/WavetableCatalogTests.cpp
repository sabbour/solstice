#include "WavetableCatalog.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
namespace app = solstice::app;

class TempWavetableRoot final
{
public:
    TempWavetableRoot()
        : path_(std::filesystem::current_path() / "wavetable-catalog-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TempWavetableRoot()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void writeWavetableFile(
    const std::filesystem::path& file,
    const std::string& id,
    const std::uint32_t version = 1U,
    const std::string& category = {})
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    REQUIRE(out.good());

    std::string header;
    header += "ROLI";
    header.push_back(static_cast<char>(version & 0xFFU));
    header.push_back(static_cast<char>((version >> 8U) & 0xFFU));
    header.push_back(static_cast<char>((version >> 16U) & 0xFFU));
    header.push_back(static_cast<char>((version >> 24U) & 0xFFU));
    header += id;
    header.push_back('\0');
    if (!category.empty())
    {
        header += std::string("\x01\0\0\0", 4);
        header += category;
        header.push_back('\0');
    }
    header += "payload";
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    REQUIRE(out.good());
}
} // namespace

TEST_CASE("discoverWavetables finds base library and Soundpack wavetables and deduplicates by ID")
{
    TempWavetableRoot root;
    const auto base = root.path() / "Factory Library" / "Wavetables";
    const auto packs = root.path() / "Soundpacks";

    writeWavetableFile(base / "Vocal" / "Digi Wow.equatorwavetable", "0b4c845e23f54619b4c94fee7c823a28");
    writeWavetableFile(base / "Basic" / "Digital.equatorwavetable", "51e4c29db49544c3970d13482978978b");

    // Duplicate ID in a Soundpack should keep the BaseLibrary entry.
    writeWavetableFile(
        packs / "Equator2 Fundamentals" / "Equator2" / "Samples" / "Wavetables" / "Digi Wow.equatorwavetable",
        "0b4c845e23f54619b4c94fee7c823a28");
    // Unique Soundpack wavetable.
    writeWavetableFile(
        packs / "Night Keys" / "Equator2" / "Samples" / "Wavetables" / "Glass Pad.equatorwavetable",
        "abcdef0123456789abcdef0123456789");

    // Non-wavetable and malformed files must be skipped.
    std::ofstream bad(base / "Basic" / "Corrupt.equatorwavetable", std::ios::binary);
    bad << "NOTROLI";
    bad.close();
    writeWavetableFile(base / "Basic" / "WrongVersion.equatorwavetable", "11111111111111111111111111111111", 2U);

    const auto entries = app::discoverWavetables(base, packs);
    REQUIRE(entries.size() == 3);

    CHECK(entries[0].source == app::WavetableSource::BaseLibrary);
    CHECK(entries[0].category == "Basic");
    CHECK(entries[0].name == "Digital");
    CHECK(entries[0].id == "51e4c29db49544c3970d13482978978b");

    CHECK(entries[1].source == app::WavetableSource::BaseLibrary);
    CHECK(entries[1].category == "Vocal");
    CHECK(entries[1].name == "Digi Wow");
    CHECK(entries[1].id == "0b4c845e23f54619b4c94fee7c823a28");

    CHECK(entries[2].source == app::WavetableSource::Soundpack);
    CHECK(entries[2].category == "Uncategorized");
    CHECK(entries[2].pack == "Night Keys");
    CHECK(entries[2].name == "Glass Pad");
    CHECK(entries[2].id == "abcdef0123456789abcdef0123456789");
}

TEST_CASE("discoverWavetables returns empty for missing folders")
{
    TempWavetableRoot root;
    const auto missingBase = root.path() / "MissingBase";
    const auto missingPacks = root.path() / "MissingPacks";

    const auto entries = app::discoverWavetables(missingBase, missingPacks);
    CHECK(entries.empty());
}

TEST_CASE("discoverWavetables reads header categories and user wavetables, and lists the built-in tables")
{
    TempWavetableRoot root;
    const auto base = root.path() / "Factory Library" / "Wavetables";
    const auto packs = root.path() / "Soundpacks";
    const auto user = root.path() / "User" / "Wavetables";

    // The Factory Library has a second copy of its folders under "wavetables". The folder that holds the file names
    // the category, and the duplicate ID keeps one entry.
    writeWavetableFile(base / "Acoustic" / "Bell.equatorwavetable", "11111111111111111111111111111111", 1U, "Acoustic");
    writeWavetableFile(base / "wavetables" / "Acoustic" / "Bell.equatorwavetable",
                       "11111111111111111111111111111111", 1U, "Acoustic");
    writeWavetableFile(packs / "Equator2 Fundamentals" / "Equator2" / "Samples" / "Wavetables" / "256 Partials.equatorwavetable",
                       "22222222222222222222222222222222", 1U, "Additive");
    writeWavetableFile(user / "Mine.equatorwavetable", "33333333333333333333333333333333", 1U, "User");

    const auto entries = app::discoverWavetables(base, packs, user);
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].category == "Acoustic");
    CHECK(entries[0].file == base / "Acoustic" / "Bell.equatorwavetable");
    CHECK(entries[1].source == app::WavetableSource::Soundpack);
    CHECK(entries[1].category == "Additive");
    CHECK(entries[1].pack == "Equator2 Fundamentals");
    CHECK(entries[2].source == app::WavetableSource::User);
    CHECK(entries[2].category == "User");
    CHECK(entries[2].pack.empty());

    const auto builtIns = solstice::editor::builtInWavetables();
    REQUIRE(builtIns.size() == 49);
    CHECK(builtIns[0].id == "pulse");
    CHECK(builtIns[0].name == "Pulse");
    CHECK(builtIns[0].category == "Single Cycle");
    CHECK(builtIns[2].id == "sine");
    CHECK(builtIns[5].id == "digital_1");
    CHECK(builtIns[5].name == "Digital 1");
    CHECK(builtIns[5].category == "Equator1");
    CHECK(builtIns[48].id == "digital_44");
    for (const auto& entry : builtIns)
    {
        CHECK(entry.source == app::WavetableSource::BuiltIn);
        CHECK(entry.file.empty());
    }
}