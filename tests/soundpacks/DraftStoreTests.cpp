#include "DraftStore.h"

#include "PackagePlan.h"
#include "Preset.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace {

using solstice::soundpacks::DraftStore;
using solstice::soundpacks::DraftStoreOpenResult;
using solstice::soundpacks::PackDraft;
using solstice::soundpacks::WorkspaceFault;

std::filesystem::path sourceRoot()
{
    return std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "test-data" / "equator2-2.0.11";
}

std::string read(const std::filesystem::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    REQUIRE(stream.good());
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& file, const std::string& bytes)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

struct TestDirectory {
    std::filesystem::path path = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "build"
        / "soundpack-tests"
        / solstice::preset::newPresetUuid();

    TestDirectory() { std::filesystem::create_directories(path); }
    ~TestDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

DraftStoreOpenResult open(const std::filesystem::path& root,
                          solstice::soundpacks::WorkspaceFaultHook hook = {})
{
    auto result = DraftStore::open(root, std::move(hook));
    REQUIRE(result.ok());
    return result;
}

// Returns a copy because callers often pass the temporary result of list().
PackDraft onlyDraft(const solstice::soundpacks::WorkspaceResult<std::vector<solstice::soundpacks::DraftLoadEntry>>& list)
{
    REQUIRE(list.ok());
    REQUIRE(list.value.size() == 1);
    REQUIRE(list.value[0].draft.has_value());
    return *list.value[0].draft;
}

} // namespace

TEST_CASE("draft identity survives rename and restart")
{
    TestDirectory test;
    const auto firstWorkspace = [&] {
        auto opened = open(test.path / "workspace");
        auto first = opened.store->create("First");
        auto second = opened.store->create("Second");
        REQUIRE(first.ok());
        REQUIRE(second.ok());
        auto edited = first.value;
        edited.name = "Renamed";
        edited.author = "Solstice";
        const auto updated = opened.store->update(edited);
        REQUIRE(updated.ok());
        CHECK(updated.value.workspaceId == first.value.workspaceId);
        CHECK(updated.value.draftRevision == first.value.draftRevision + 1);
        return updated.value.workspaceId;
    }();

    auto reopened = open(test.path / "workspace");
    const auto drafts = reopened.store->list();
    REQUIRE(drafts.ok());
    REQUIRE(drafts.value.size() == 2);
    const auto renamed = std::find_if(drafts.value.begin(), drafts.value.end(),
        [&](const auto& entry) { return entry.workspaceId == firstWorkspace; });
    REQUIRE(renamed != drafts.value.end());
    REQUIRE(renamed->draft.has_value());
    CHECK(renamed->draft->name == "Renamed");
    CHECK(renamed->draft->author == "Solstice");
}

TEST_CASE("preset and cover copies stay independent from sources")
{
    TestDirectory test;
    auto opened = open(test.path / "workspace");
    auto created = opened.store->create("Copy");
    REQUIRE(created.ok());
    const auto presetSource = test.path / "source" / "MPE" / "Source.equatorpreset";
    const auto coverSource = test.path / "source" / "cover.png";
    const auto presetBytes = read(sourceRoot() / "init-mpe.equatorpreset");
    write(presetSource, presetBytes);
    write(coverSource, "image-bytes");

    auto withPreset = opened.store->copyPreset(created.value.workspaceId, presetSource);
    INFO(withPreset.message);
    REQUIRE(withPreset.ok());
    REQUIRE(withPreset.value.presets.size() == 1);
    CHECK(withPreset.value.presets[0].type == solstice::soundpacks::PresetType::Mpe);
    const auto repeated = opened.store->copyPreset(created.value.workspaceId, presetSource);
    REQUIRE(repeated.ok());
    CHECK(repeated.value.presets.size() == 1);
    CHECK(repeated.value.draftRevision == withPreset.value.draftRevision);
    auto withCover = opened.store->copyCover(created.value.workspaceId, coverSource);
    REQUIRE(withCover.ok());
    REQUIRE(withCover.value.cover.has_value());

    const auto copiedPreset = opened.store->assetPath(
        created.value.workspaceId, withPreset.value.presets[0].relativePath);
    const auto copiedCover = opened.store->assetPath(
        created.value.workspaceId, withCover.value.cover->relativePath);
    CHECK(read(copiedPreset) == presetBytes);
    CHECK(read(copiedCover) == "image-bytes");

    write(presetSource, "changed");
    write(coverSource, "changed");
    std::filesystem::remove(presetSource);
    std::filesystem::remove(coverSource);
    CHECK(read(copiedPreset) == presetBytes);
    CHECK(read(copiedCover) == "image-bytes");
}

TEST_CASE("duplicate changes only each root UUID span")
{
    TestDirectory test;
    auto opened = open(test.path / "workspace");
    auto created = opened.store->create("Original");
    REQUIRE(created.ok());
    const auto source = sourceRoot() / "init-mpe.equatorpreset";
    auto copied = opened.store->copyPreset(created.value.workspaceId, source);
    INFO(copied.message);
    REQUIRE(copied.ok());
    const auto originalPath = opened.store->assetPath(
        created.value.workspaceId, copied.value.presets[0].relativePath);
    const auto original = read(originalPath);

    auto duplicate = opened.store->duplicate(created.value.workspaceId);
    REQUIRE(duplicate.ok());
    REQUIRE(duplicate.value.workspaceId != created.value.workspaceId);
    REQUIRE(duplicate.value.manifestId != copied.value.manifestId);
    REQUIRE(duplicate.value.presets.size() == 1);
    CHECK(duplicate.value.presets[0].uuid != copied.value.presets[0].uuid);
    const auto duplicatePath = opened.store->assetPath(
        duplicate.value.workspaceId, duplicate.value.presets[0].relativePath);
    const auto duplicated = read(duplicatePath);
    const auto parsed = solstice::preset::parse(original);
    REQUIRE(parsed.valid());
    const auto span = parsed.document->uuid().valueSpan;
    CHECK(duplicated.substr(0, span.start) == original.substr(0, span.start));
    CHECK(duplicated.substr(span.start, span.end - span.start)
        == duplicate.value.presets[0].uuid);
    CHECK(duplicated.substr(span.end) == original.substr(span.end));
    CHECK(duplicated.size() == original.size());
    const auto duplicatedDocument = solstice::preset::parse(duplicated);
    REQUIRE(duplicatedDocument.valid());
    CHECK(duplicatedDocument.document->uuid().value
        == duplicate.value.presets[0].uuid);
}

TEST_CASE("install detail paths keep UTF-8 across restart")
{
    TestDirectory test;
    {
        auto opened = open(test.path / "workspace");
        auto created = opened.store->create("Unicode path");
        REQUIRE(created.ok());
        auto edited = created.value;
        const auto expectedPath = std::filesystem::u8path(
            "C:/Users/M\xc3\xbcller/\xe6\x97\xa5\xe6\x9c\xac/backup");
        edited.lastInstallResult = solstice::soundpacks::PackResult {
            edited.workspaceId,
            edited.draftRevision,
            solstice::soundpacks::PackStatus::RolledBack,
            {{ "rollback", "The old pack was restored.", expectedPath, "backup" }}
        };
        const auto updated = opened.store->update(edited);
        REQUIRE(updated.ok());
    }

    auto reopened = open(test.path / "workspace");
    const auto restored = onlyDraft(reopened.store->list());
    REQUIRE(restored.lastInstallResult.has_value());
    REQUIRE(restored.lastInstallResult->details.size() == 1);
    CHECK(restored.lastInstallResult->details[0].path
        == std::filesystem::u8path(
            "C:/Users/M\xc3\xbcller/\xe6\x97\xa5\xe6\x9c\xac/backup"));
}

TEST_CASE("a recorded install result keeps the draft and saved revisions")
{
    TestDirectory test;
    auto opened = open(test.path / "workspace");
    auto created = opened.store->create("Recorded");
    REQUIRE(created.ok());
    const auto saved = opened.store->save(created.value.workspaceId, created.value.draftRevision);
    REQUIRE(saved.ok());

    const auto recorded = opened.store->recordInstallResult({
        created.value.workspaceId, created.value.draftRevision,
        solstice::soundpacks::PackStatus::Installed, {} });
    REQUIRE(recorded.ok());
    CHECK(recorded.value.draftRevision == saved.value.draftRevision);
    CHECK(recorded.value.savedRevision == saved.value.savedRevision);

    const auto restored = onlyDraft(opened.store->list());
    REQUIRE(restored.lastInstallResult.has_value());
    CHECK(restored.lastInstallResult->status == solstice::soundpacks::PackStatus::Installed);
    CHECK(restored.draftRevision == saved.value.draftRevision);

    REQUIRE(opened.store->remove(created.value.workspaceId).ok());
    const auto missing = opened.store->recordInstallResult({
        created.value.workspaceId, created.value.draftRevision,
        solstice::soundpacks::PackStatus::Installed, {} });
    CHECK(missing.error == solstice::soundpacks::WorkspaceError::NotFound);
}

TEST_CASE("failed asset publication preserves the prior complete revision")
{
    TestDirectory test;
    bool fail = false;
    {
        auto opened = DraftStore::open(test.path / "workspace",
            [&](WorkspaceFault point) {
                return fail && point == WorkspaceFault::AfterAssetPublish;
            });
        REQUIRE(opened.ok());
        auto affected = opened.store->create("Affected");
        auto unrelated = opened.store->create("Unrelated");
        REQUIRE(affected.ok());
        REQUIRE(unrelated.ok());
        fail = true;
        const auto failedCopy = opened.store->copyPreset(
            affected.value.workspaceId, sourceRoot() / "init-mpe.equatorpreset");
        INFO(failedCopy.message);
        CHECK(!failedCopy.ok());
        CHECK(failedCopy.error == solstice::soundpacks::WorkspaceError::FaultInjected);
    }

    auto reopened = open(test.path / "workspace");
    const auto drafts = reopened.store->list();
    REQUIRE(drafts.ok());
    REQUIRE(drafts.value.size() == 2);
    std::size_t presetCount = 0;
    for (const auto& entry : drafts.value) {
        REQUIRE(entry.draft.has_value());
        presetCount += entry.draft->presets.size();
    }
    CHECK(presetCount == 0);
}

TEST_CASE("a second writer leaves the first writer files intact")
{
    TestDirectory test;
    auto first = open(test.path / "workspace");
    auto created = first.store->create("Locked");
    REQUIRE(created.ok());
    const auto second = DraftStore::open(test.path / "workspace");
    CHECK(!second.ok());
    CHECK(second.error == solstice::soundpacks::WorkspaceError::Busy);
    CHECK(onlyDraft(first.store->list()).workspaceId == created.value.workspaceId);
}

TEST_CASE("pins keep assets readable after draft deletion")
{
    TestDirectory test;
    auto opened = open(test.path / "workspace");
    auto created = opened.store->create("Pinned");
    REQUIRE(created.ok());
    auto copied = opened.store->copyPreset(
        created.value.workspaceId, sourceRoot() / "init-mpe.equatorpreset");
    INFO(copied.message);
    REQUIRE(copied.ok());
    auto pinned = opened.store->pin(created.value.workspaceId, copied.value.draftRevision);
    REQUIRE(pinned.ok());
    REQUIRE(pinned.value.pins.size() == 1);
    const auto pinnedPath = pinned.value.pins[0].path();
    const auto removed = opened.store->remove(created.value.workspaceId);
    REQUIRE(removed.ok());
    CHECK(opened.store->list().value.empty());
    CHECK(std::filesystem::exists(pinnedPath));
    pinned.value = {};
    CHECK(!std::filesystem::exists(pinnedPath));
}

TEST_CASE("a square crop from an earlier draft loads as the 13:20 crop at its centre")
{
    TestDirectory test;
    [&] {
        auto opened = open(test.path / "workspace");
        auto created = opened.store->create("Crop");
        REQUIRE(created.ok());
        write(test.path / "cover.png", "image-bytes");
        auto withCover = opened.store->copyCover(created.value.workspaceId, test.path / "cover.png");
        REQUIRE(withCover.ok());
        auto next = withCover.value;
        next.cover->crop = solstice::soundpacks::CoverCrop { 1, 2, 13, 20 };
        REQUIRE(opened.store->update(next).ok());
    }();

    // The earlier record format kept a square as x, y, and size.
    std::filesystem::path record;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(test.path / "workspace"))
        if (entry.path().filename() == "pack.json")
            record = entry.path();
    REQUIRE_FALSE(record.empty());
    auto json = read(record);
    const std::string current = "\"crop\":{\"x\":1,\"y\":2,\"width\":13,\"height\":20}";
    const auto point = json.find(current);
    REQUIRE(point != std::string::npos);
    json.replace(point, current.size(), "\"crop\":{\"x\":10,\"y\":20,\"size\":200}");
    write(record, json);

    auto reopened = open(test.path / "workspace");
    const auto draft = onlyDraft(reopened.store->list());
    REQUIRE(draft.cover.has_value());
    REQUIRE(draft.cover->crop.has_value());
    CHECK(draft.cover->crop->x == 45);
    CHECK(draft.cover->crop->y == 20);
    CHECK(draft.cover->crop->width == 130);
    CHECK(draft.cover->crop->height == 200);
}

TEST_CASE("new and duplicated drafts generate valid deduplicated reverse-DNS pack IDs")
{
    TestDirectory test;
    auto opened = open(test.path / "workspace");

    const auto validate = [](const PackDraft& draft) {
        const auto manifest = solstice::soundpacks::writeManifest({
            "Pack",
            draft.version,
            draft.manifestId,
            draft.author,
            draft.description,
            { { "Init", "presets/init.equatorpreset", "0123456789abcdef0123456789abcdef" } }
        });
        INFO(manifest.message);
        CHECK(manifest.ok);
    };

    const auto first = opened.store->create("Untitled Pack");
    REQUIRE(first.ok());
    CHECK(first.value.manifestId == "com.solstice.untitled-pack");
    validate(first.value);

    const auto second = opened.store->create("Untitled Pack");
    REQUIRE(second.ok());
    CHECK(second.value.manifestId == "com.solstice.untitled-pack-2");
    validate(second.value);

    const std::vector<std::byte> coverBytes { std::byte { 0xff }, std::byte { 0xd8 } };
    const auto withCover = opened.store->createWithCover("My Pack!", "cover.jpg", coverBytes);
    REQUIRE(withCover.ok());
    CHECK(withCover.value.manifestId == "com.solstice.my-pack");
    validate(withCover.value);

    const auto blankName = opened.store->create("   ");
    REQUIRE(blankName.ok());
    CHECK(blankName.value.manifestId == "com.solstice.untitled-pack-3");
    validate(blankName.value);

    const auto duplicate = opened.store->duplicate(first.value.workspaceId);
    REQUIRE(duplicate.ok());
    CHECK(duplicate.value.manifestId == "com.solstice.untitled-pack-4");
    validate(duplicate.value);
}
