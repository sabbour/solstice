#include "PackagePlan.h"

#include "Preset.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using solstice::soundpacks::DraftStore;
using solstice::soundpacks::PackDraft;
using solstice::soundpacks::PinnedDraft;
using solstice::soundpacks::WorkspaceFaultHook;

std::filesystem::path sourceRoot()
{
    return std::filesystem::path(SOLSTICE_SOURCE_DIR) / "test-data" / "equator2-2.0.11";
}

std::string read(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    REQUIRE(input.good());
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

std::vector<std::byte> readBytes(const std::filesystem::path& file)
{
    const auto text = read(file);
    std::vector<std::byte> bytes(text.size());
    if (!text.empty())
        std::memcpy(bytes.data(), text.data(), text.size());
    return bytes;
}

void write(const std::filesystem::path& file, const std::vector<std::byte>& bytes)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    REQUIRE(output.good());
    if (!bytes.empty())
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    REQUIRE(output.good());
}

void write(const std::filesystem::path& file, std::string_view text)
{
    std::vector<std::byte> bytes(text.size());
    if (!text.empty())
        std::memcpy(bytes.data(), text.data(), text.size());
    write(file, bytes);
}

void put16(std::vector<std::byte>& bytes, std::uint16_t value)
{
    bytes.push_back(static_cast<std::byte>(value & 0xff));
    bytes.push_back(static_cast<std::byte>(value >> 8));
}

void put32(std::vector<std::byte>& bytes, std::uint32_t value)
{
    for (int index = 0; index != 4; ++index)
        bytes.push_back(static_cast<std::byte>((value >> (index * 8)) & 0xff));
}

std::vector<std::byte> bmp(int width, int height)
{
    const int row = ((width * 3 + 3) / 4) * 4;
    std::vector<std::byte> bytes;
    bytes.push_back(std::byte { 'B' });
    bytes.push_back(std::byte { 'M' });
    put32(bytes, 54 + static_cast<std::uint32_t>(row * height));
    put32(bytes, 0);
    put32(bytes, 54);
    put32(bytes, 40);
    put32(bytes, static_cast<std::uint32_t>(width));
    put32(bytes, static_cast<std::uint32_t>(height));
    put16(bytes, 1);
    put16(bytes, 24);
    put32(bytes, 0);
    put32(bytes, static_cast<std::uint32_t>(row * height));
    put32(bytes, 2835);
    put32(bytes, 2835);
    put32(bytes, 0);
    put32(bytes, 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            bytes.push_back(static_cast<std::byte>(40 + 20 * x));
            bytes.push_back(static_cast<std::byte>(80 + 10 * y));
            bytes.push_back(static_cast<std::byte>(120 + 15 * (x + y)));
        }
        while (bytes.size() - 54 < static_cast<std::size_t>((y + 1) * row))
            bytes.push_back(std::byte { 0 });
    }
    return bytes;
}

std::pair<int, int> jpegSize(const std::vector<std::byte>& bytes)
{
    for (std::size_t index = 2; index + 9 < bytes.size();) {
        REQUIRE(bytes[index] == std::byte { 0xff });
        while (index < bytes.size() && bytes[index] == std::byte { 0xff })
            ++index;
        const unsigned char marker = static_cast<unsigned char>(bytes[index++]);
        if (marker == 0xd8 || marker == 0xd9)
            continue;
        REQUIRE(index + 1 < bytes.size());
        const std::size_t length = (static_cast<unsigned char>(bytes[index]) << 8)
            | static_cast<unsigned char>(bytes[index + 1]);
        REQUIRE(length >= 2);
        REQUIRE(index + length <= bytes.size());
        const bool startOfFrame = (marker >= 0xc0 && marker <= 0xc3)
            || (marker >= 0xc5 && marker <= 0xc7)
            || (marker >= 0xc9 && marker <= 0xcb)
            || (marker >= 0xcd && marker <= 0xcf);
        if (startOfFrame)
            return {
                (static_cast<unsigned char>(bytes[index + 5]) << 8)
                    | static_cast<unsigned char>(bytes[index + 6]),
                (static_cast<unsigned char>(bytes[index + 3]) << 8)
                    | static_cast<unsigned char>(bytes[index + 4])
            };
        index += length;
    }
    return {};
}

struct TestDirectory {
    std::filesystem::path path = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "build"
        / "soundpack-plan-tests" / solstice::preset::newPresetUuid();
    TestDirectory() { std::filesystem::create_directories(path); }
    ~TestDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::unique_ptr<DraftStore> open(const std::filesystem::path& root)
{
    auto result = DraftStore::open(root);
    REQUIRE(result.ok());
    return std::move(result.store);
}

PackDraft addPack(DraftStore& store, const std::filesystem::path& directory,
                  std::string name, std::string id)
{
    auto created = store.create(name);
    REQUIRE(created.ok());
    const auto preset = directory
        / std::filesystem::u8path(name + ".equatorpreset");
    const auto image = directory / std::filesystem::u8path(name + ".bmp");
    write(preset, readBytes(sourceRoot() / "init-mpe.equatorpreset"));
    write(image, bmp(8, 5));
    auto withPreset = store.copyPreset(created.value.workspaceId, preset);
    REQUIRE(withPreset.ok());
    auto withCover = store.copyCover(created.value.workspaceId, image);
    REQUIRE(withCover.ok());
    auto next = withCover.value;
    next.name = std::move(name);
    next.manifestId = std::move(id);
    next.version = "1.2.3";
    next.author = "Synthetic Author";
    next.description = "Synthetic description";
    next.cover->crop = solstice::soundpacks::CoverCrop { 1, 0, 3, 4 };
    auto updated = store.update(next);
    REQUIRE(updated.ok());
    return updated.value;
}

PinnedDraft pin(DraftStore& store, const PackDraft& draft)
{
    auto result = store.pin(draft.workspaceId, draft.draftRevision);
    REQUIRE(result.ok());
    return std::move(result.value);
}

std::filesystem::path asset(DraftStore& store, const PackDraft& draft,
                            const std::string& relative)
{
    return store.assetPath(draft.workspaceId, relative);
}

std::string manifestString(const solstice::soundpacks::ManifestWriteResult& result)
{
    REQUIRE(result.ok);
    return { reinterpret_cast<const char*>(result.bytes.data()), result.bytes.size() };
}

void writePreparedPack(const std::filesystem::path& root,
                       std::string manifestBytes,
                       std::string presetUuid)
{
    std::filesystem::create_directories(root / "CoverArt");
    std::filesystem::create_directories(root / "Equator2" / "Presets" / "MPE");
    write(root / "Equator2" / "Presets" / "MPE" / "Lead.equatorpreset",
          readBytes(sourceRoot() / "init-mpe.equatorpreset"));
    const auto image = root / "source.bmp";
    write(image, bmp(8, 8));
    const auto cover = solstice::soundpacks::renderCover(
        image, solstice::soundpacks::CoverCrop { 0, 0, 5, 8 });
    REQUIRE(cover.ok);
    write(root / "CoverArt" / "Imported Pack.jpg", cover.main);
    write(root / "CoverArt" / "Imported Pack Thumbnail.jpg", cover.thumbnail);
    const auto expected = "848d262d8ecb4782b64c0cf785589366";
    if (presetUuid.empty())
        presetUuid = expected;
    const auto point = manifestBytes.find(expected);
    REQUIRE(point != std::string::npos);
    manifestBytes.replace(point, 32, presetUuid);
    write(root / "Imported Pack.manifest", manifestBytes);
}

} // namespace

TEST_CASE("manifest writer matches the exact format profile")
{
    const auto result = solstice::soundpacks::writeManifest({
        "A & B", "1.2.3", "com.example.pack", "Author & Co",
        "Description <line>",
        {{ "A & B <C> \"D\" 'E'",
           "Equator2/Presets/MPE/Lead.equatorpreset",
           "0123456789abcdef0123456789abcdef" }}
    });
    const std::string expected =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
        "<SoundPack name=\"A &amp; B\" version=\"1.2.3\" "
        "roliSoundpacksVersion=\"1.0.2\" id=\"com.example.pack\" publicId=\"com.example.pack\">\n"
        "<CoverArt mainPath=\"CoverArt/A &amp; B.jpg\" "
        "thumbnailPath=\"CoverArt/A &amp; B Thumbnail.jpg\"/>\n"
        "<Author>Author &amp; Co</Author>\n"
        "<Dimension>Both</Dimension>\n"
        "<Colour1>FF9f62cc</Colour1>\n"
        "<Colour2>FF9f62cc</Colour2>\n"
        "<Description lang=\"en\">Description &lt;line&gt;</Description>\n"
        "<Preset engine=\"Equator2\" name=\"A &amp; B &lt;C&gt; &quot;D&quot; 'E'\" "
        "path=\"Equator2/Presets/MPE/Lead.equatorpreset\" "
        "uuid=\"0123456789abcdef0123456789abcdef\"/>\n"
        "</SoundPack>";
    CHECK(manifestString(result) == expected);
    CHECK(result.bytes.back() != std::byte { '\n' });
}

TEST_CASE("cover output uses the 13:20 factory shape and a square thumbnail")
{
    TestDirectory test;
    const auto source = test.path / "cover.bmp";
    write(source, bmp(12, 8));
    const auto output = solstice::soundpacks::renderCover(
        source, solstice::soundpacks::CoverCrop { 2, 0, 5, 8 });
    REQUIRE(output.ok);
    CHECK(jpegSize(output.main) == std::make_pair(1040, 1600));
    CHECK(jpegSize(output.thumbnail) == std::make_pair(100, 100));

    // With no crop, the cover uses the largest 13:20 crop at the centre of a landscape source.
    const auto fallback = solstice::soundpacks::largestCoverCrop(12, 8);
    CHECK(fallback.x == 3);
    CHECK(fallback.y == 0);
    CHECK(fallback.width == 5);
    CHECK(fallback.height == 7);
    const auto centred = solstice::soundpacks::renderCover(source, std::nullopt);
    REQUIRE(centred.ok);
    CHECK(jpegSize(centred.main) == std::make_pair(1040, 1600));

    // A square crop from a damaged record would stretch the cover, so the writer rejects it.
    const auto square = solstice::soundpacks::renderCover(
        source, solstice::soundpacks::CoverCrop { 2, 0, 8, 8 });
    CHECK_FALSE(square.ok);
    CHECK(square.main.empty());
}

TEST_CASE("manifest and package plan preserve UTF-8 names")
{
    const std::string cjk = "\xe9\x9b\xaa\xe5\x8c\x85";
    const std::string snow = "Snow \xe2\x98\x83";
    const auto manifest = solstice::soundpacks::writeManifest({
        cjk, "1.2.3", "com.example.snow", "Synthetic", "Synthetic",
        {{ snow, "Equator2/Presets/MPE/Snow \xe2\x98\x83.equatorpreset",
           "0123456789abcdef0123456789abcdef" }}
    });
    REQUIRE(manifest.ok);
    const auto text = manifestString(manifest);
    CHECK(text.find(cjk) != std::string::npos);
    CHECK(text.find(snow) != std::string::npos);

    TestDirectory test;
    auto store = open(test.path / "workspace");
    auto draft = addPack(*store, test.path / "source", cjk, "com.example.cjk");
    draft.presets[0].displayName = snow;
    const auto updated = store->update(draft);
    REQUIRE(updated.ok());
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pin(*store, updated.value) }, test.path / "install", test.path / "holding");
    CHECK(batch.valid());
    REQUIRE(batch.snapshot.plans.size() == 1);
    CHECK(batch.snapshot.plans[0].relativeTargetPath.u8string() == cjk);
}

TEST_CASE("package plan rejects reserved Windows pack and preset names")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    const std::vector<std::string> reserved {
        "CON", "con", "Nul.txt", "COM1"
    };

    for (std::size_t index = 0; index != reserved.size(); ++index) {
        const auto draft = addPack(
            *store, test.path / ("source-pack-" + std::to_string(index)),
            "Safe Pack", "com.example.reserved" + std::to_string(index));
        auto changed = draft;
        changed.name = reserved[index];
        const auto updated = store->update(changed);
        REQUIRE(updated.ok());
        const auto batch = solstice::soundpacks::planPackageBatch(
            { pin(*store, updated.value) },
            test.path / "install", test.path / "holding");
        CHECK(!batch.valid());
        bool invalidName = false;
        for (const auto& detail : batch.results[0].details)
            invalidName = invalidName || detail.code == "invalid-name";
        CHECK(invalidName);

        auto presetDraft = addPack(
            *store, test.path / ("source-preset-" + std::to_string(index)),
            "Safe Preset Pack", "com.example.preset" + std::to_string(index));
        presetDraft.presets[0].displayName = reserved[index];
        const auto presetUpdated = store->update(presetDraft);
        REQUIRE(presetUpdated.ok());
        const auto presetBatch = solstice::soundpacks::planPackageBatch(
            { pin(*store, presetUpdated.value) },
            test.path / "install", test.path / "holding");
        CHECK(!presetBatch.valid());
        bool invalidPresetName = false;
        for (const auto& detail : presetBatch.results[0].details)
            invalidPresetName = invalidPresetName
                || detail.code == "invalid-preset-name";
        CHECK(invalidPresetName);
    }

    const auto normal = addPack(
        *store, test.path / "source-normal",
        "Normal Pack", "com.example.normal");
    const auto normalBatch = solstice::soundpacks::planPackageBatch(
        { pin(*store, normal) }, test.path / "install", test.path / "holding");
    CHECK(normalBatch.valid());

    auto normalPreset = addPack(
        *store, test.path / "source-normal-preset",
        "Normal Preset Pack", "com.example.normalpreset");
    normalPreset.presets[0].displayName = "Normal Preset";
    const auto normalPresetUpdated = store->update(normalPreset);
    REQUIRE(normalPresetUpdated.ok());
    const auto normalPresetBatch = solstice::soundpacks::planPackageBatch(
        { pin(*store, normalPresetUpdated.value) },
        test.path / "install", test.path / "holding");
    CHECK(normalPresetBatch.valid());
}

TEST_CASE("type edit changes only the last tag span")
{
    const auto original = read(sourceRoot() / "init-mpe.equatorpreset");
    const auto parsed = solstice::preset::parse(original);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planRootPresetType(
        *parsed.document, solstice::preset::PresetType::Standard);
    REQUIRE(plan.valid());
    REQUIRE(plan.plan.edits.size() == 1);
    const auto applied = solstice::preset::apply(*parsed.document, plan.plan);
    REQUIRE(applied.valid());
    const auto& edit = plan.plan.edits[0];
    CHECK(applied.document->bytes()->substr(0, edit.start)
        == original.substr(0, edit.start));
    CHECK(applied.document->bytes()->substr(edit.start + edit.replacement.size())
        == original.substr(edit.end));
    CHECK(applied.document->bytes()->substr(edit.start, edit.end - edit.start) == "2D");
    CHECK(solstice::preset::rootPresetType(*applied.document)
        == solstice::preset::PresetType::Standard);
}

TEST_CASE("prepared import accepts all observed encodings")
{
    TestDirectory test;
    const std::string base =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
        "<SoundPack name=\"Imported Pack\" version=\"1.0.0\" roliSoundpacksVersion=\"1.0.2\" "
        "id=\"com.solstice.imported\" publicId=\"com.solstice.imported\">\n"
        "<CoverArt mainPath=\"CoverArt/Imported Pack.jpg\" thumbnailPath=\"CoverArt/Imported Pack Thumbnail.jpg\"/>\n"
        "<Author>Synthetic</Author>\n"
        "<Dimension>Both</Dimension>\n"
        "<Colour1>FF9f62cc</Colour1>\n"
        "<Colour2>FF9f62cc</Colour2>\n"
        "<Description lang=\"en\">Synthetic</Description>\n"
        "<Preset engine=\"Equator2\" name=\"Lead\" path=\"Equator2/Presets/MPE/Lead.equatorpreset\" "
        "uuid=\"848d262d8ecb4782b64c0cf785589366\"/>\n"
        "</SoundPack>";
    std::vector<std::pair<std::string, std::vector<std::byte>>> variants;
    std::vector<std::byte> bom { std::byte { 0xef }, std::byte { 0xbb }, std::byte { 0xbf } };
    const std::string crlf = [&] {
        std::string value;
        for (const char character : base)
            value += character == '\n' ? "\r\n" : std::string(1, character);
        return value;
    }();
    variants.emplace_back("bom", [&] {
        std::vector<std::byte> bytes(base.size());
        std::memcpy(bytes.data(), base.data(), base.size());
        bytes.insert(bytes.begin(), bom.begin(), bom.end());
        return bytes;
    }());
    variants.emplace_back("crlf", [&] {
        std::vector<std::byte> bytes(crlf.size());
        std::memcpy(bytes.data(), crlf.data(), crlf.size());
        return bytes;
    }());
    variants.emplace_back("single", [&] {
        auto text = base;
        std::replace(text.begin(), text.end(), '"', '\'');
        std::vector<std::byte> bytes(text.size());
        std::memcpy(bytes.data(), text.data(), text.size());
        return bytes;
    }());
    variants.emplace_back("none", [&] {
        const auto end = base.find("\n");
        auto text = base.substr(end + 1);
        while (!text.empty() && text.front() == '\n')
            text.erase(text.begin());
        std::vector<std::byte> bytes(text.size());
        std::memcpy(bytes.data(), text.data(), text.size());
        return bytes;
    }());
    variants.emplace_back("utf16", [&] {
        std::vector<std::byte> bytes {
            std::byte { 0xff }, std::byte { 0xfe }
        };
        for (const unsigned char character : base) {
            bytes.push_back(static_cast<std::byte>(character));
            bytes.push_back(std::byte { 0 });
        }
        return bytes;
    }());
    for (const auto& variant : variants) {
        INFO(variant.first);
        const auto root = test.path / variant.first;
        writePreparedPack(root, base, {});
        write(root / "Imported Pack.manifest", variant.second);
        const auto prepared = solstice::soundpacks::prepareImport(root);
        INFO(prepared.message);
        REQUIRE(prepared.ok);
        CHECK(prepared.value->name == "Imported Pack");
        CHECK(prepared.value->presets.size() == 1);
    }
}

TEST_CASE("package plan finds batch and installed collisions")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    const auto first = addPack(*store, test.path / "source-a", "First", "com.example.first");
    const auto second = addPack(*store, test.path / "source-b", "Second", "com.example.second");
    std::vector<PinnedDraft> drafts { pin(*store, first), pin(*store, second) };
    const auto batch = solstice::soundpacks::planPackageBatch(
        drafts, test.path / "install", test.path / "holding");
    CHECK(!batch.valid());
    REQUIRE(batch.results.size() == 2);
    int uuidErrors = 0;
    for (const auto& result : batch.results) {
        bool foundForPack = false;
        for (const auto& detail : result.details)
            if (detail.code == "batch-uuid") {
                foundForPack = true;
                ++uuidErrors;
                CHECK(detail.message.find("preset row") != std::string::npos);
                CHECK(detail.field.find("preset:") != std::string::npos);
            }
        CHECK(foundForPack);
    }
    CHECK(uuidErrors == 2);
}

TEST_CASE("factory-like installed manifests do not block unrelated packs")
{
    TestDirectory test;
    const auto installed = test.path / "install" / "Factory Pack";
    std::filesystem::create_directories(installed);
    write(installed / "Factory Pack.manifest",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<SoundPack name=\"Factory Pack\" publicId=\"com.example.factory\">\n"
        "<Preview><Sample path=\"synthetic.wav\"/>"
        "<Preset engine=\"Equator2\" uuid=\"848d262d8ecb4782b64c0cf785589366\"/>"
        "</Preview>\n"
        "<CoverArt><Crop x=\"0\" y=\"0\" size=\"100\"/></CoverArt>\n"
        "<File path=\"data.bin\"/>\n"
        "<Preset engine=\"Other\" uuid=\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"/>\n"
        "<Preset engine=\"Equator2\" name=\"Factory\" uuid=\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"/>\n"
        "</SoundPack>");
    const auto broken = test.path / "install" / "Broken Pack";
    std::filesystem::create_directories(broken);
    write(broken / "Broken Pack.manifest", "<SoundPack");
    auto store = open(test.path / "workspace");
    const auto draft = addPack(
        *store, test.path / "source", "New Pack", "com.example.new");
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pin(*store, draft) }, test.path / "install", test.path / "holding");
    CHECK(batch.valid());

    const auto brokenDraft = addPack(
        *store, test.path / "broken-source", "Broken Pack", "com.example.broken");
    const auto brokenBatch = solstice::soundpacks::planPackageBatch(
        { pin(*store, brokenDraft) }, test.path / "install", test.path / "holding");
    CHECK(!brokenBatch.valid());
    bool manifestError = false;
    for (const auto& detail : brokenBatch.results[0].details)
        manifestError = manifestError || detail.code == "installed-manifest";
    CHECK(manifestError);
}

TEST_CASE("Unicode case aliases use Windows invariant folding")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    const std::string upper = "\xc3\x84pfel";
    const std::string lower = "\xc3\xa4pfel";
    const auto first = addPack(
        *store, test.path / "source-a", upper, "com.example.upper");
    const auto second = addPack(
        *store, test.path / "source-b", lower, "com.example.lower");
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pin(*store, first), pin(*store, second) },
        test.path / "install", test.path / "holding");
    CHECK(!batch.valid());
    bool aliasError = false;
    for (const auto& result : batch.results)
        for (const auto& detail : result.details)
            aliasError = aliasError || detail.code == "name-alias";
    CHECK(aliasError);

    auto replacement = addPack(
        *store, test.path / "source-c", lower, "com.example.replace");
    replacement.collisionPolicy = solstice::soundpacks::CollisionPolicy::Replace;
    const auto updated = store->update(replacement);
    REQUIRE(updated.ok());
    const auto installed = test.path / "installed"
        / std::filesystem::u8path(upper);
    std::filesystem::create_directories(installed);
    const auto installedManifest = solstice::soundpacks::writeManifest({
        upper, "1.0.0", updated.value.manifestId, "Synthetic", "Synthetic",
        {{ "Same preset",
           "Equator2/Presets/MPE/Same.equatorpreset",
           updated.value.presets[0].uuid }}
    });
    REQUIRE(installedManifest.ok);
    write(installed / std::filesystem::u8path(upper + ".manifest"),
          installedManifest.bytes);
    const auto replaceBatch = solstice::soundpacks::planPackageBatch(
        { pin(*store, updated.value) }, test.path / "installed", test.path / "holding");
    CHECK(replaceBatch.valid());
    REQUIRE(replaceBatch.snapshot.plans.size() == 1);
    CHECK(replaceBatch.snapshot.plans[0].expectedTargetIdentity.has_value());
}

TEST_CASE("package plan validates aliases missing assets and installed UUIDs")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    auto first = addPack(*store, test.path / "source-a", "Alias", "com.example.alias");
    auto second = addPack(*store, test.path / "source-b", "alias", "com.example.second");
    const auto firstPin = pin(*store, first);
    const auto secondPin = pin(*store, second);
    auto batch = solstice::soundpacks::planPackageBatch(
        { firstPin, secondPin }, test.path / "install", test.path / "holding");
    CHECK(!batch.valid());
    for (const auto& result : batch.results) {
        bool alias = false;
        for (const auto& detail : result.details)
            alias = alias || detail.code == "name-alias";
        CHECK(alias);
    }

    std::filesystem::remove(firstPin.pins[0].path());
    const auto missing = solstice::soundpacks::planPackageBatch(
        { firstPin }, test.path / "install", test.path / "holding");
    CHECK(!missing.valid());
    bool missingAsset = false;
    for (const auto& detail : missing.results[0].details)
        missingAsset = missingAsset || detail.code == "input-changed";
    CHECK(missingAsset);

    const auto restored = addPack(
        *store, test.path / "source-c", "Installed Conflict",
        "com.example.installedconflict");
    const auto installedPin = pin(*store, restored);
    const auto installedRoot = test.path / "installed" / "Other Pack";
    const auto image = test.path / "installed-cover.bmp";
    write(image, bmp(8, 8));
    const auto cover = solstice::soundpacks::renderCover(image, std::nullopt);
    REQUIRE(cover.ok);
    std::filesystem::create_directories(installedRoot / "CoverArt");
    std::filesystem::create_directories(
        installedRoot / "Equator2" / "Presets" / "MPE");
    write(installedRoot / "Equator2" / "Presets" / "MPE" / "One.equatorpreset",
          readBytes(sourceRoot() / "init-mpe.equatorpreset"));
    write(installedRoot / "CoverArt" / "Other Pack.jpg", cover.main);
    const auto installedManifest = solstice::soundpacks::writeManifest({
        "Other Pack", "1.0.0", "com.example.other", "Synthetic", "Synthetic",
        {{ "One", "Equator2/Presets/MPE/One.equatorpreset",
           restored.presets[0].uuid }}
    });
    REQUIRE(installedManifest.ok);
    write(installedRoot / "Other Pack.manifest", installedManifest.bytes);
    const auto installedBatch = solstice::soundpacks::planPackageBatch(
        { installedPin }, test.path / "installed", test.path / "holding");
    CHECK(!installedBatch.valid());
    bool installedUuid = false;
    for (const auto& detail : installedBatch.results[0].details)
        installedUuid = installedUuid || detail.code == "installed-uuid";
    CHECK(installedUuid);
}

TEST_CASE("prepared import rejects unsafe paths and unreadable sources")
{
    TestDirectory test;
    const std::string base =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
        "<SoundPack name=\"Imported Pack\" version=\"1.0.0\" roliSoundpacksVersion=\"1.0.2\" "
        "id=\"com.solstice.imported\" publicId=\"com.solstice.imported\">\n"
        "<CoverArt mainPath=\"CoverArt/Imported Pack.jpg\" thumbnailPath=\"CoverArt/Imported Pack Thumbnail.jpg\"/>\n"
        "<Author>Synthetic</Author>\n<Dimension>Both</Dimension>\n"
        "<Colour1>FF9f62cc</Colour1>\n<Colour2>FF9f62cc</Colour2>\n"
        "<Description lang=\"en\">Synthetic</Description>\n"
        "<Preset engine=\"Equator2\" name=\"Unsafe\" path=\"../outside.equatorpreset\" "
        "uuid=\"848d262d8ecb4782b64c0cf785589366\"/>\n</SoundPack>";
    auto root = test.path / "unsafe";
    writePreparedPack(root, base, {});
    const auto unsafe = solstice::soundpacks::prepareImport(root);
    CHECK(!unsafe.ok);
    CHECK(unsafe.field.find(":path") != std::string::npos);
    const auto unreadable = solstice::soundpacks::prepareImport(test.path / "missing");
    CHECK(!unreadable.ok);
    CHECK(unreadable.field == "source");
}

TEST_CASE("draft import publishes one complete pack")
{
    TestDirectory test;
    auto source = test.path / "source-pack";
    const std::string manifest =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
        "<SoundPack name=\"Imported Pack\" version=\"1.0.0\" roliSoundpacksVersion=\"1.0.2\" "
        "id=\"com.solstice.imported\" publicId=\"com.solstice.imported\">\n"
        "<CoverArt mainPath=\"CoverArt/Imported Pack.jpg\" thumbnailPath=\"CoverArt/Imported Pack Thumbnail.jpg\"/>\n"
        "<Author>Synthetic</Author>\n<Dimension>Both</Dimension>\n"
        "<Colour1>FF9f62cc</Colour1>\n<Colour2>FF9f62cc</Colour2>\n"
        "<Description lang=\"en\">Synthetic</Description>\n"
        "<Preset engine=\"Equator2\" name=\"Lead\" path=\"Equator2/Presets/MPE/Lead.equatorpreset\" "
        "uuid=\"848d262d8ecb4782b64c0cf785589366\"/>\n</SoundPack>";
    writePreparedPack(source, manifest, {});
    auto store = open(test.path / "workspace");
    const auto imported = store->importPack(source);
    REQUIRE(imported.ok());
    CHECK(imported.value.name == "Imported Pack");
    CHECK(imported.value.presets.size() == 1);
    CHECK(imported.value.cover.has_value());
    const auto listed = store->list();
    REQUIRE(listed.ok());
    CHECK(listed.value.size() == 1);
}

TEST_CASE("prepared import resolves a UTF-8 cover file name")
{
    TestDirectory test;
    const std::string name = "Caf\xc3\xa9";
    const auto root = test.path / "cafe";
    std::filesystem::create_directories(
        root / "CoverArt");
    std::filesystem::create_directories(
        root / "Equator2" / "Presets" / "MPE");
    write(root / "Equator2" / "Presets" / "MPE" / "Lead.equatorpreset",
          readBytes(sourceRoot() / "init-mpe.equatorpreset"));
    const auto source = root / "source.bmp";
    write(source, bmp(8, 8));
    const auto cover = solstice::soundpacks::renderCover(source, std::nullopt);
    REQUIRE(cover.ok);
    write(root / "CoverArt" / std::filesystem::u8path(name + ".jpg"),
          cover.main);
    write(root / std::filesystem::u8path(name + ".manifest"),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<SoundPack name=\"Caf\xc3\xa9\" version=\"1.0.0\" "
        "id=\"com.example.cafe\" publicId=\"com.example.cafe\">"
        "<CoverArt/>"
        "<Author>Synthetic</Author>"
        "<Description lang=\"en\">Synthetic</Description>"
        "<Preset engine=\"Equator2\" name=\"Lead\" "
        "path=\"Equator2/Presets/MPE/Lead.equatorpreset\" "
        "uuid=\"848d262d8ecb4782b64c0cf785589366\"/>"
        "</SoundPack>");
    const auto prepared = solstice::soundpacks::prepareImport(root);
    INFO(prepared.message);
    REQUIRE(prepared.ok);
    CHECK(prepared.value->name == name);
}

TEST_CASE("frozen snapshot rejects changed input and target")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    const auto draft = addPack(
        *store, test.path / "source", "Snapshot Pack", "com.example.snapshot");
    const auto pinned = pin(*store, draft);
    std::filesystem::create_directories(test.path / "install");
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pinned }, test.path / "install", test.path / "holding");
    REQUIRE(batch.valid());
    const auto unchanged = solstice::soundpacks::validateInstallSnapshot(
        batch.snapshot, test.path / "install", test.path / "holding");
    CHECK(unchanged.empty());
    const auto original = readBytes(pinned.pins[0].path());
    write(pinned.pins[0].path(), "changed");
    auto changedInput = solstice::soundpacks::validateInstallSnapshot(
        batch.snapshot, test.path / "install", test.path / "holding");
    REQUIRE(changedInput.size() == 1);
    CHECK(changedInput[0].status == solstice::soundpacks::PackStatus::PreviewChanged);
    CHECK(changedInput[0].details[0].code == "digest-changed");
    write(pinned.pins[0].path(), original);
    const auto freshPinned = pin(*store, draft);
    const auto freshBatch = solstice::soundpacks::planPackageBatch(
        { freshPinned }, test.path / "install", test.path / "holding");
    REQUIRE(freshBatch.valid());
    std::filesystem::create_directories(test.path / "install" / "Snapshot Pack");
    auto changedTarget = solstice::soundpacks::validateInstallSnapshot(
        freshBatch.snapshot, test.path / "install", test.path / "holding");
    REQUIRE(changedTarget.size() == 1);
    CHECK(changedTarget[0].status == solstice::soundpacks::PackStatus::PreviewChanged);
    CHECK(changedTarget[0].details[0].code == "target-created");
}

TEST_CASE("snapshot rejects a changed replacement target")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    auto draft = addPack(
        *store, test.path / "source", "Replace Pack", "com.example.replace");
    draft.collisionPolicy = solstice::soundpacks::CollisionPolicy::Replace;
    const auto updated = store->update(draft);
    REQUIRE(updated.ok());
    const auto install = test.path / "install";
    const auto target = install / "Replace Pack";
    std::filesystem::create_directories(target);
    const auto manifest = solstice::soundpacks::writeManifest({
        "Replace Pack", "1.0.0", updated.value.manifestId, "Synthetic", "Synthetic",
        {{ "Old", "Equator2/Presets/MPE/Old.equatorpreset",
           updated.value.presets[0].uuid }}
    });
    REQUIRE(manifest.ok);
    write(target / "Replace Pack.manifest", manifest.bytes);
    const auto pinned = pin(*store, updated.value);
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pinned }, install, test.path / "holding");
    REQUIRE(batch.valid());
    write(target / "changed.txt", "changed");
    const auto changed = solstice::soundpacks::validateInstallSnapshot(
        batch.snapshot, install, test.path / "holding");
    REQUIRE(changed.size() == 1);
    REQUIRE(changed[0].details.size() == 1);
    CHECK(changed[0].details[0].code == "target-changed");
}

TEST_CASE("changing preset type publishes a new typed asset")
{
    TestDirectory test;
    auto store = open(test.path / "workspace");
    auto draft = addPack(
        *store, test.path / "source", "Typed Pack", "com.example.typed");
    const auto oldPath = asset(*store, draft, draft.presets[0].relativePath);
    const auto oldBytes = read(oldPath);
    draft.presets[0].type = solstice::soundpacks::PresetType::Standard;
    auto changed = store->update(draft);
    REQUIRE(changed.ok());
    CHECK(changed.value.presets[0].relativePath != draft.presets[0].relativePath);
    const auto newPath = asset(*store, changed.value,
                               changed.value.presets[0].relativePath);
    const auto newBytes = read(newPath);
    const auto parsed = solstice::preset::parse(newBytes);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::rootPresetType(*parsed.document)
        == solstice::preset::PresetType::Standard);
    CHECK(newBytes.size() == oldBytes.size());
    const auto batch = solstice::soundpacks::planPackageBatch(
        { pin(*store, changed.value) }, test.path / "install", test.path / "holding");
    REQUIRE(batch.valid());
    bool standardPath = false;
    std::set<std::string> files;
    for (const auto& file : batch.snapshot.plans[0].files) {
        files.insert(file.relativePath);
        standardPath = standardPath
            || file.relativePath.find("Equator2/Presets/Standard/") != std::string::npos;
    }
    CHECK(standardPath);
    CHECK(files.size() == 4);
    CHECK(files.count("CoverArt/Typed Pack.jpg") == 1);
    CHECK(files.count("CoverArt/Typed Pack Thumbnail.jpg") == 1);
    CHECK(files.count("Typed Pack.manifest") == 1);
}
