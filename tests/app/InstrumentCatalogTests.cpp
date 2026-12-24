#include "InstrumentCatalog.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
namespace app = solstice::app;

class TempInstrumentRoot final
{
public:
    TempInstrumentRoot()
        : path_(std::filesystem::current_path() / "instrument-catalog-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TempInstrumentRoot()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

// Writes only a synthetic header. No real sample data goes into the test folder.
void writeInstrumentFile(const std::filesystem::path& file, const std::string& id, std::uint32_t version = 1U)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    REQUIRE(out.good());
    std::string header = "ROLI";
    for (int shift = 0; shift < 32; shift += 8)
        header.push_back(static_cast<char>((version >> shift) & 0xFFU));
    header += id;
    header.push_back('\0');
    header += "payload";
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    REQUIRE(out.good());
}
} // namespace

TEST_CASE("discoverInstruments reads factory and Soundpack sample sets and deduplicates by ID")
{
    TempInstrumentRoot root;
    const auto base = root.path() / "Factory Library" / "Samples";
    const auto packs = root.path() / "Soundpacks";

    writeInstrumentFile(base / "equator1" / "Nylon Guitar" / "Nylon Guitar.roliinstrument",
        "cb273f52b8b04a0baf1fbeb53bfba576");
    writeInstrumentFile(base / "granular" / "Granular - Textures" / "Granular - Textures.roliinstrument",
        "818b302ddcb9420da70f1b5bc78559b5", 2U);
    writeInstrumentFile(packs / "Night Keys" / "Equator" / "Samples" / "Nylon Copy" / "Nylon Copy.roliinstrument",
        "cb273f52b8b04a0baf1fbeb53bfba576");
    writeInstrumentFile(packs / "Night Keys" / "Equator" / "Samples" / "Glass Pad" / "Glass Pad.roliinstrument",
        "abcdef0123456789abcdef0123456789");

    writeInstrumentFile(base / "sampler" / "Bad Version" / "Bad Version.roliinstrument",
        "00000000000000000000000000000001", 3U);
    writeInstrumentFile(base / "sampler" / "Upper Case" / "Upper Case.roliinstrument",
        "ABCDEF0123456789ABCDEF0123456789");
    writeInstrumentFile(base / "sampler" / "Short" / "Short.roliinstrument", "abc");
    writeInstrumentFile(base / "sampler" / "Wrong Type" / "Wrong Type.equatorwavetable",
        "00000000000000000000000000000002");

    const auto entries = app::discoverInstruments(base, packs);

    REQUIRE(entries.size() == 3);
    CHECK(entries[0].name == "Nylon Guitar");
    CHECK(entries[0].uuid == "cb273f52-b8b0-4a0b-af1f-beb53bfba576");
    CHECK(entries[0].category == "Equator1");
    CHECK(entries[0].source == app::WavetableSource::BaseLibrary);
    CHECK(entries[1].name == "Granular - Textures");
    CHECK(entries[1].uuid == "818b302d-dcb9-420d-a70f-1b5bc78559b5");
    CHECK(entries[1].category == "Granular");
    CHECK(entries[2].name == "Glass Pad");
    CHECK(entries[2].uuid == "abcdef01-2345-6789-abcd-ef0123456789");
    CHECK(entries[2].category == "Uncategorized");
    CHECK(entries[2].pack == "Night Keys");
    CHECK(entries[2].source == app::WavetableSource::Soundpack);
}

TEST_CASE("discoverInstruments returns no entries for missing folders")
{
    TempInstrumentRoot root;
    CHECK(app::discoverInstruments(root.path() / "missing", {}).empty());
}

TEST_CASE("discoverInstruments gives the Equator2 browser categories and user sample sets")
{
    TempInstrumentRoot root;
    const auto base = root.path() / "Factory Library" / "Samples";
    const auto packs = root.path() / "Soundpacks";
    const auto user = root.path() / "User" / "Samples";

    writeInstrumentFile(base / "sampler" / "Keys" / "Grand" / "Grand.roliinstrument", "11111111111111111111111111111111");
    writeInstrumentFile(base / "sampler" / "Effects" / "Water" / "Water.roliinstrument", "22222222222222222222222222222222");
    writeInstrumentFile(base / "Loose.roliinstrument", "33333333333333333333333333333333");
    writeInstrumentFile(user / "Mine" / "Mine.roliinstrument", "44444444444444444444444444444444");

    const auto entries = app::discoverInstruments(base, packs, user);
    REQUIRE(entries.size() == 4);
    CHECK(entries[0].name == "Water");
    CHECK(entries[0].category == "Effect");
    CHECK(entries[1].name == "Grand");
    CHECK(entries[1].category == "Keys");
    CHECK(entries[2].name == "Loose");
    CHECK(entries[2].category == "Uncategorized");
    CHECK(entries[3].name == "Mine");
    CHECK(entries[3].source == app::WavetableSource::User);
}