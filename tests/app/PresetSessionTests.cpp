#include "Preset.h"
#include "PresetDocumentModel.h"
#include "PresetSession.h"
#include "PresetSave.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
namespace app = solstice::app;
namespace preset = solstice::preset;

class TempDirectory
{
public:
    explicit TempDirectory(const char* name)
    {
        wchar_t base[MAX_PATH] {};
        REQUIRE(GetTempPathW(MAX_PATH, base) != 0);
        const auto resolvedBase = solstice::win::resolveFinalPath(base);
        REQUIRE(resolvedBase.status.ok);
        path_ = resolvedBase.path / (std::string("solstice-session-") + name + "-" +
                                     std::to_string(GetCurrentProcessId()));
        std::filesystem::remove_all(path_);
        REQUIRE(std::filesystem::create_directories(path_));
    }

    ~TempDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

std::string fixture()
{
    return read(std::filesystem::path(SOLSTICE_SOURCE_DIR) /
                "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset");
}

std::filesystem::path fixtureFile(const TempDirectory& directory, const char* name = "input.equatorpreset")
{
    const auto path = directory.path() / name;
    write(path, fixture());
    return path;
}

std::string replaceOnce(std::string text, const std::string& from, const std::string& to)
{
    const auto offset = text.find(from);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, from.size(), to);
    return text;
}

std::string playOnlyFixture()
{
    auto bytes = replaceOnce(fixture(), "2.0.11", "2.0.9");
    bytes = replaceOnce(bytes, " description=\"\"", "");
    return replaceOnce(bytes, "  <MacroValues/>\r\n", "");
}

void requireOnlySpanDiff(
    const std::string& before, const std::string& after, const preset::ByteSpan& span,
    const std::string& currentUuid, const std::string& oldUuid)
{
    REQUIRE(span.start <= span.end);
    CHECK(after.substr(0, span.start) == before.substr(0, span.start));
    REQUIRE(span.end - span.start == 32);
    CHECK(after.substr(span.start, 32) == currentUuid);
    CHECK(after.substr(span.start, 32) != oldUuid);
    CHECK(after.substr(span.start + 32) == before.substr(span.end));
}

bool lowerHexUuid(const std::string& value)
{
    return value.size() == 32 && std::all_of(value.begin(), value.end(), [](char character) {
        return std::isdigit(static_cast<unsigned char>(character))
            || (character >= 'a' && character <= 'f');
    });
}

} // namespace

TEST_CASE("Open and Save preserve every preset byte")
{
    TempDirectory directory("open-save");
    const auto path = fixtureFile(directory);
    const auto original = read(path);
    const auto factoryRoot = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    app::PresetSession session(factoryRoot);

    REQUIRE(session.open(path).ok);
    CHECK_FALSE(session.unsaved());
    REQUIRE(session.save().ok);
    CHECK(read(path) == original);
}

TEST_CASE("New gives the draft a new 32-hex UUID and starts unsaved")
{
    TempDirectory directory("new");
    app::PresetSession session(directory.path() / "factory");
    const auto original = session.document()->uuid().value;

    REQUIRE(session.newDocument().ok);
    CHECK(lowerHexUuid(session.document()->uuid().value));
    CHECK(session.document()->uuid().value != original);
    CHECK(session.unsaved());
    CHECK_FALSE(session.path());
    CHECK(session.source() == app::PresetSource::Draft);
    for (const auto& slot : session.document()->wavetableSlots())
        CHECK(slot.id.value == "sine");
}

TEST_CASE("The first Save gives a New draft its path and keeps its UUID")
{
    TempDirectory directory("new-save");
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.newDocument().ok);
    const auto uuid = session.document()->uuid().value;
    const auto path = directory.path() / "new.equatorpreset";

    REQUIRE(session.save(path).ok);
    CHECK(session.path() == path);
    CHECK(session.document()->uuid().value == uuid);
    CHECK(read(path) == *session.document()->bytes());
    CHECK_FALSE(session.unsaved());
}

TEST_CASE("Save keeps the UUID")
{
    TempDirectory directory("save-uuid");
    const auto path = fixtureFile(directory);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto uuid = session.document()->uuid().value;
    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);

    REQUIRE(session.save().ok);
    CHECK(session.document()->uuid().value == uuid);
    CHECK(read(path) == *session.document()->bytes());
    CHECK_FALSE(session.unsaved());
}

TEST_CASE("Save As changes only the UUID span")
{
    TempDirectory directory("save-as");
    const auto path = fixtureFile(directory);
    const auto before = read(path);
    const auto copyPath = directory.path() / "copy.equatorpreset";
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto oldUuid = session.document()->uuid().value;

    REQUIRE(session.saveAs(copyPath).ok);
    const auto after = read(copyPath);
    CHECK(session.document()->uuid().value != oldUuid);
    CHECK(lowerHexUuid(session.document()->uuid().value));
    requireOnlySpanDiff(
        before, after, session.document()->uuid().valueSpan,
        session.document()->uuid().value, oldUuid);
    CHECK(session.path() == copyPath);
    CHECK(session.editable());
    CHECK_FALSE(session.unsaved());

    const auto copyUuid = session.document()->uuid().value;
    REQUIRE(session.saveAs(copyPath, true).ok);
    CHECK(session.document()->uuid().value == copyUuid);
    CHECK(read(copyPath) == after);
}

TEST_CASE("A changed document reopens with only its declared value span changed")
{
    TempDirectory directory("changed-reopen");
    const auto path = fixtureFile(directory);
    const auto before = read(path);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto uuid = session.document()->uuid().value;
    const auto oldLevel = std::find_if(
        session.document()->parameters().begin(), session.document()->parameters().end(),
        [](const preset::ParameterRecord& value) { return value.id == "Preset Level"; });
    REQUIRE(oldLevel != session.document()->parameters().end());
    const auto originalSpan = oldLevel->value.valueSpan;
    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    REQUIRE(session.save().ok);

    app::PresetSession reopened(directory.path() / "factory");
    REQUIRE(reopened.open(path).ok);
    const auto newLevel = std::find_if(
        reopened.document()->parameters().begin(), reopened.document()->parameters().end(),
        [](const preset::ParameterRecord& value) { return value.id == "Preset Level"; });
    REQUIRE(newLevel != reopened.document()->parameters().end());
    CHECK(newLevel->value.value == "0.2");
    CHECK(reopened.document()->uuid().value == uuid);
    const auto& after = *reopened.document()->bytes();
    CHECK(after.substr(0, originalSpan.start) == before.substr(0, originalSpan.start));
    CHECK(after.substr(originalSpan.start + 3) == before.substr(originalSpan.end));
}

TEST_CASE("A play-only preset opens without edit or save access")
{
    TempDirectory directory("play-only");
    const auto path = directory.path() / "old.equatorpreset";
    const auto original = playOnlyFixture();
    write(path, original);
    app::PresetSession session(directory.path() / "factory");

    REQUIRE(session.open(path).ok);
    CHECK(session.document()->version().value == "2.0.9");
    CHECK(session.path() == path);
    CHECK_FALSE(session.editable());
    CHECK_FALSE(session.canSave());
    CHECK_FALSE(session.canSaveAs());
    CHECK_FALSE(session.unsaved());
    const auto plan = session.planParamValue(
        session.revision(), "Preset Level", "0.2");
    REQUIRE_FALSE(plan.valid());
    CHECK(plan.diagnostics.front().code == "read-only");
    CHECK(read(path) == original);
}

TEST_CASE("Preset access depends on the format and not on the factory source")
{
    const auto current = preset::parse(fixture());
    const auto old = preset::parse(playOnlyFixture());
    REQUIRE(current.valid());
    REQUIRE(preset::playable(*old.document));

    CHECK(app::presetAccess(*current.document) == app::PresetAccess::Editable);
    CHECK(app::presetAccess(*old.document) == app::PresetAccess::PlayOnly);
}

TEST_CASE("A parse error keeps the current document")
{
    TempDirectory directory("open-error");
    const auto path = fixtureFile(directory);
    app::PresetSession session(directory.path() / "factory");
    const auto document = session.document();
    const auto revision = session.revision();
    const auto badPath = directory.path() / "bad.equatorpreset";
    write(badPath, replaceOnce(fixture(), "</EQUATOR_PRESET>", ""));

    CHECK_FALSE(session.open(badPath).ok);
    CHECK(session.document() == document);
    CHECK(session.revision() == revision);
    CHECK_FALSE(session.path());
    CHECK_FALSE(session.unsaved());
    CHECK(read(path) == fixture());
}

TEST_CASE("A file that is not a preset or is damaged gives the reason")
{
    TempDirectory directory("open-reason");
    app::PresetSession session(directory.path() / "factory");
    const auto text = directory.path() / "notes.equatorpreset";
    write(text, "this is not a preset");
    const auto notPreset = session.open(text);
    CHECK_FALSE(notPreset.ok);
    CHECK(notPreset.error == "Solstice cannot open this file because it is not an Equator2 preset.");

    const auto damaged = directory.path() / "damaged.equatorpreset";
    write(damaged, replaceOnce(fixture(), "</EQUATOR_PRESET>", ""));
    const auto broken = session.open(damaged);
    CHECK_FALSE(broken.ok);
    REQUIRE_FALSE(broken.diagnostics.empty());
    CHECK(broken.error == "Solstice cannot open this preset because the file is damaged. "
                             + broken.diagnostics.front().message);

    const auto missing = session.open(directory.path() / "missing.equatorpreset");
    CHECK_FALSE(missing.ok);
    CHECK(missing.error == "The preset file did not open.");
}

TEST_CASE("Save replaces an edited factory preset in place, and only Save As makes a copy")
{
    TempDirectory directory("factory");
    const auto factoryRoot = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    const auto factoryFile = factoryRoot / "factory.equatorpreset";
    const auto factoryBytes = fixture();
    write(factoryFile, factoryBytes);
    app::PresetSession session(factoryRoot);
    const auto factoryFiles = [&factoryRoot] {
        return std::distance(std::filesystem::directory_iterator(factoryRoot), std::filesystem::directory_iterator());
    };

    REQUIRE(session.open(factoryFile).ok);
    CHECK(session.source() == app::PresetSource::FactoryLibrary);
    CHECK(session.editable());
    CHECK(session.canSave());
    CHECK(session.canSaveAs());
    const auto uuid = session.document()->uuid().value;

    // Save writes the edit into the open factory file. It keeps the UUID and adds no file.
    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    REQUIRE(session.save().ok);
    const auto saved = *session.document()->bytes();
    CHECK(read(factoryFile) == saved);
    CHECK(saved != factoryBytes);
    CHECK(session.document()->uuid().value == uuid);
    CHECK(session.source() == app::PresetSource::FactoryLibrary);
    CHECK(session.path() == factoryFile);
    CHECK_FALSE(session.unsaved());
    CHECK(factoryFiles() == 1);

    // Save As cannot add a file to the Factory Library.
    CHECK_FALSE(session.saveAs(factoryRoot / "copy.equatorpreset").ok);
    CHECK(factoryFiles() == 1);

    // Save As to My presets makes a copy with a new UUID and leaves the factory file unchanged.
    const auto copyPath = directory.path() / "user" / "copy.equatorpreset";
    REQUIRE(std::filesystem::create_directories(copyPath.parent_path()));
    REQUIRE(session.saveAs(copyPath).ok);
    CHECK(session.document()->uuid().value != uuid);
    CHECK(session.source() == app::PresetSource::UserFile);
    CHECK(session.path() == copyPath);
    CHECK(read(copyPath) == *session.document()->bytes());
    CHECK(read(factoryFile) == saved);
}

TEST_CASE("An older factory preset stays play-only and Save does not write it")
{
    TempDirectory directory("factory-old");
    const auto factoryRoot = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    const auto factoryFile = factoryRoot / "old.equatorpreset";
    write(factoryFile, playOnlyFixture());
    app::PresetSession session(factoryRoot);

    REQUIRE(session.open(factoryFile).ok);
    CHECK(session.source() == app::PresetSource::FactoryLibrary);
    CHECK_FALSE(session.editable());
    CHECK_FALSE(session.canSave());
    CHECK_FALSE(session.save().ok);
    CHECK(read(factoryFile) == playOnlyFixture());
}

TEST_CASE("A directory alias into Factory Library resolves as factory")
{
    TempDirectory directory("factory-alias");
    const auto factoryRoot = directory.path() / "Factory Library";
    const auto alias = directory.path() / "alias";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    const std::wstring command = L"cmd.exe /d /c mklink /J \"" + alias.wstring() +
                                 L"\" \"" + factoryRoot.wstring() + L"\" >nul 2>&1";
    if (_wsystem(command.c_str()) != 0) {
        WARN("The test skipped the alias check because the system did not create a junction.");
        return;
    }
    const auto factoryFile = factoryRoot / "factory.equatorpreset";
    write(factoryFile, fixture());
    app::PresetSession session(factoryRoot);

    REQUIRE(session.open(alias / factoryFile.filename()).ok);
    CHECK(session.source() == app::PresetSource::FactoryLibrary);
    CHECK(session.editable());
}

TEST_CASE("A destination junction into Factory Library is rejected")
{
    TempDirectory directory("destination-junction");
    const auto factoryRoot = directory.path() / "Factory Library";
    const auto alias = directory.path() / "alias";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    const std::wstring command = L"cmd.exe /d /c mklink /J \"" + alias.wstring() +
                                 L"\" \"" + factoryRoot.wstring() + L"\" >nul 2>&1";
    if (_wsystem(command.c_str()) != 0) {
        WARN("The test skipped the junction check because the system did not create a junction.");
        return;
    }

    app::PresetSession session(factoryRoot);
    const auto uuid = session.document()->uuid().value;
    CHECK_FALSE(session.saveAs(alias / "copy.equatorpreset").ok);
    CHECK_FALSE(std::filesystem::exists(factoryRoot / "copy.equatorpreset"));
    CHECK(session.document()->uuid().value == uuid);
    CHECK(session.source() == app::PresetSource::Draft);
}

TEST_CASE("A destination junction outside Factory Library is accepted")
{
    TempDirectory directory("user-junction");
    const auto factoryRoot = directory.path() / "Factory Library";
    const auto target = directory.path() / "user";
    const auto alias = directory.path() / "alias";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    REQUIRE(std::filesystem::create_directories(target));
    const std::wstring command = L"cmd.exe /d /c mklink /J \"" + alias.wstring() +
                                 L"\" \"" + target.wstring() + L"\" >nul 2>&1";
    if (_wsystem(command.c_str()) != 0) {
        WARN("The test skipped the junction check because the system did not create a junction.");
        return;
    }

    app::PresetSession session(factoryRoot);
    const auto path = alias / "copy.equatorpreset";
    REQUIRE(session.saveAs(path).ok);
    CHECK(read(target / path.filename()) == *session.document()->bytes());
    CHECK(session.path() == target / path.filename());
}

TEST_CASE("A stale session revision cannot apply an edit")
{
    TempDirectory directory("stale");
    app::PresetSession session(directory.path() / "factory");
    const auto revision = session.revision();
    const auto plan = session.planParamValue(revision, "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.newDocument().ok);
    const auto bytes = *session.document()->bytes();

    CHECK_FALSE(session.applyEdit(revision, plan).ok);
    CHECK(*session.document()->bytes() == bytes);
}

TEST_CASE("A failed write keeps the original file and unsaved state")
{
    TempDirectory directory("write-failure");
    const auto path = fixtureFile(directory);
    const auto original = read(path);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    REQUIRE(session.unsaved());
    const auto edited = *session.document()->bytes();

    const HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
    CHECK_FALSE(session.save().ok);
    CloseHandle(lock);

    CHECK(read(path) == original);
    CHECK(*session.document()->bytes() == edited);
    CHECK(session.path() == path);
    CHECK(session.unsaved());
}

TEST_CASE("Save As models MPE and Standard targets and existing updates")
{
    TempDirectory directory("save-target");
    const auto myPresets = directory.path() / "My presets";
    REQUIRE(std::filesystem::create_directories(myPresets));
    solstice::ui::SaveAsRequest request;
    request.name = "Saved Sound";

    const auto mpe = app::saveAsModel(myPresets, request);
    REQUIRE(mpe.available);
    CHECK(mpe.target == myPresets / "MPE" / "Saved Sound.equatorpreset");
    CHECK(mpe.mode == solstice::ui::SaveAsMode::SaveAs);

    REQUIRE(std::filesystem::create_directories(mpe.target.parent_path()));
    write(mpe.target, fixture());
    const auto update = app::saveAsModel(myPresets, request, mpe.target);
    CHECK(update.available);
    CHECK(update.mode == solstice::ui::SaveAsMode::Update);

    request.type = solstice::ui::SaveAsPresetType::Standard;
    const auto standard = app::saveAsModel(myPresets, request);
    REQUIRE(standard.available);
    CHECK(standard.target ==
          myPresets / "Standard" / "Saved Sound.equatorpreset");
}

TEST_CASE("Save As rejects Windows file-name errors")
{
    TempDirectory directory("save-name");
    const auto myPresets = directory.path() / "My presets";
    REQUIRE(std::filesystem::create_directories(myPresets));
    solstice::ui::SaveAsRequest request;

    for (const auto name : { "bad:name", "trailing.", "CON" })
    {
        request.name = name;
        const auto model = app::saveAsModel(myPresets, request);
        CHECK_FALSE(model.available);
        CHECK_FALSE(model.error.empty());
    }
}

TEST_CASE("Save As creates its type folder and writes chosen metadata")
{
    TempDirectory directory("save-metadata");
    const auto path = fixtureFile(directory);
    const auto before = read(path);
    const auto myPresets = directory.path() / "My presets";
    REQUIRE(std::filesystem::create_directories(myPresets));
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto originalUuid = session.document()->uuid().value;
    solstice::ui::SaveAsRequest request;
    request.name = "Standard copy";
    request.type = solstice::ui::SaveAsPresetType::Standard;
    request.tags = { "Uncategorized", "2D" };
    request.description = session.document()->description().value;
    const auto target = app::saveAsModel(myPresets, request);
    REQUIRE(target.available);

    const auto metadata = app::saveAsMetadata(request);
    CHECK(metadata.tags == "Uncategorized,2D");
    REQUIRE(session.saveAs(target.target, false, metadata).ok);
    const auto parsed = preset::parse(read(target.target));
    REQUIRE(parsed.valid());
    CHECK(parsed.document->tags().value == metadata.tags);
    CHECK(parsed.document->description().value == request.description);
    CHECK(parsed.document->uuid().value != originalUuid);
    CHECK(std::filesystem::is_directory(target.target.parent_path()));

    const auto uuid = parsed.document->uuid().value;
    auto copyWithoutUuid = read(target.target);
    copyWithoutUuid.replace(
        parsed.document->uuid().valueSpan.start,
        parsed.document->uuid().valueSpan.end
            - parsed.document->uuid().valueSpan.start,
        originalUuid);
    const auto copy = preset::parse(copyWithoutUuid);
    REQUIRE(copy.valid());
    auto restoredTags = *copy.document->bytes();
    restoredTags.replace(
        copy.document->tags().valueSpan.start,
        copy.document->tags().valueSpan.end
            - copy.document->tags().valueSpan.start,
        "Uncategorized,5D");
    CHECK(restoredTags == before);
    CHECK(uuid.size() == 32);
}

TEST_CASE("Save As leaves an unchanged escaped description byte-exact")
{
    TempDirectory directory("save-description");
    auto source = replaceOnce(
        fixture(), "description=\"\"", "description=\"Keep &#x27; this\"");
    const auto path = directory.path() / "source.equatorpreset";
    write(path, source);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto description = session.document()->description().value;
    const auto copyPath = directory.path() / "copy.equatorpreset";

    REQUIRE(session.saveAs(
        copyPath, false, app::PresetMetadata {
            session.document()->tags().value, description
        }).ok);
    const auto copied = read(copyPath);
    auto normalized = copied;
    normalized.replace(
        session.document()->uuid().valueSpan.start, 32,
        preset::parse(source).document->uuid().value);
    CHECK(normalized == source);
}

TEST_CASE("Canceled replacement keeps the existing target bytes")
{
    TempDirectory directory("save-collision");
    const auto path = fixtureFile(directory);
    const auto target = directory.path() / "existing.equatorpreset";
    const auto existing = replaceOnce(
        fixture(), "0.6615158319473267", "0.7000000000000000");
    write(target, existing);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);

    CHECK_FALSE(session.saveAs(target).ok);
    CHECK(read(target) == existing);
}

TEST_CASE("Save refuses outside changes and writes a missing file")
{
    TempDirectory directory("changed-file");
    const auto path = fixtureFile(directory);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto plan = session.planParamValue(
        session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    const auto outside = replaceOnce(
        fixture(), "0.6615158319473267", "0.6000000000000000");
    write(path, outside);

    const auto refused = session.save();
    REQUIRE_FALSE(refused.ok);
    CHECK(refused.error.find("changed outside Solstice") != std::string::npos);
    CHECK(read(path) == outside);
    CHECK(session.unsaved());

    REQUIRE(std::filesystem::remove(path));
    REQUIRE(session.save().ok);
    CHECK(read(path) == *session.document()->bytes());
}

TEST_CASE("A restored document uses its saved digest for the unsaved marker and for Save")
{
    TempDirectory directory("restored-digest");
    const auto path = fixtureFile(directory);
    const auto digest = solstice::win::sha256Bytes(fixture()).sha256;
    REQUIRE_FALSE(digest.empty());
    const auto edited = replaceOnce(
        fixture(), "0.6615158319473267", "0.6000000000000000");

    app::PresetSession clean(directory.path() / "factory");
    REQUIRE(clean.restoreDocument(
        preset::parse(fixture()).document, path,
        app::PresetSource::UserFile, digest).ok);
    CHECK(clean.path() == path);
    CHECK(clean.savedDigest() == digest);
    CHECK_FALSE(clean.unsaved());

    app::PresetSession draft(directory.path() / "factory");
    REQUIRE(draft.restoreDocument(
        preset::parse(fixture()).document, std::nullopt,
        app::PresetSource::Draft, {}).ok);
    CHECK(draft.unsaved());

    app::PresetSession changed(directory.path() / "factory");
    REQUIRE(changed.restoreDocument(
        preset::parse(edited).document, path,
        app::PresetSource::UserFile, digest).ok);
    CHECK(changed.unsaved());
    REQUIRE(changed.save().ok);
    CHECK(read(path) == edited);
    CHECK_FALSE(changed.unsaved());
    CHECK(changed.savedDigest() == solstice::win::sha256Bytes(edited).sha256);

    write(path, fixture());
    app::PresetSession conflict(directory.path() / "factory");
    REQUIRE(conflict.restoreDocument(
        preset::parse(edited).document, path,
        app::PresetSource::UserFile, digest).ok);
    const auto outside = replaceOnce(
        fixture(), "0.6615158319473267", "0.5000000000000000");
    write(path, outside);
    const auto refused = conflict.save();
    REQUIRE_FALSE(refused.ok);
    CHECK(refused.error.find("changed outside Solstice") != std::string::npos);
    CHECK(read(path) == outside);
}

namespace
{
// A different editable preset, as a PRISM candidate of the fixture.
std::shared_ptr<const preset::PresetDocument> candidateDocument()
{
    const auto parsed = preset::parse(replaceOnce(fixture(), "0.6615158319473267", "0.6000000000000000"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

void editLevel(app::PresetSession& session, const char* value)
{
    const auto plan = session.planParamValue(session.revision(), "Preset Level", value);
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
}
} // namespace

TEST_CASE("Discard of an open candidate gives back the earlier preset with its edits and file state")
{
    TempDirectory directory("candidate-restore");
    const auto path = fixtureFile(directory, "Earlier.equatorpreset");
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    editLevel(session, "0.2");
    const auto edited = *session.document()->bytes();
    const auto savedDigest = session.savedDigest();
    const auto earlierRevision = session.revision();

    solstice::editor::PresetCandidate candidate;
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    CHECK(candidate.owns(session, candidate.attachment()));
    CHECK_FALSE(candidate.edited(session));
    CHECK(candidate.name() == "Earlier PRISM");
    CHECK_FALSE(session.path().has_value());
    CHECK(session.source() == app::PresetSource::Draft);
    CHECK(session.unsaved());
    CHECK(session.revision() > earlierRevision);

    const auto candidateRevision = session.revision();
    REQUIRE(candidate.restore(session).ok);
    CHECK(*session.document()->bytes() == edited);
    CHECK(session.path() == path);
    CHECK(session.source() == app::PresetSource::UserFile);
    CHECK(session.unsaved());
    CHECK(session.savedBytes() == fixture());
    CHECK(session.savedDigest() == savedDigest);
    // The restore is a new replacement. It does not reuse an earlier revision.
    CHECK(session.revision() > candidateRevision);
    CHECK_FALSE(candidate.owns(session));
    CHECK_FALSE(candidate.restore(session).ok);

    // The file state stays, so an outside change is still found before Save writes.
    write(path, replaceOnce(fixture(), "Uncategorized", "Outside"));
    const auto refused = session.save();
    CHECK_FALSE(refused.ok);
    CHECK(refused.error.find("changed outside Solstice") != std::string::npos);
    write(path, fixture());
    REQUIRE(session.save().ok);
    CHECK(read(path) == edited);
}

TEST_CASE("Save As of an edited candidate writes a new file and a failed write keeps the draft")
{
    TempDirectory directory("candidate-save");
    const auto path = fixtureFile(directory, "Earlier.equatorpreset");
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    editLevel(session, "0.2");
    const auto earlier = *session.document()->bytes();

    solstice::editor::PresetCandidate candidate;
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    editLevel(session, "0.3");
    CHECK(candidate.edited(session));
    const auto draft = session.document();
    const app::PresetMetadata metadata { draft->tags().value, draft->description().value };

    // An existing file and the earlier preset are never replaced. The draft and its edit stay.
    const auto taken = directory.path() / "Taken.equatorpreset";
    write(taken, fixture());
    CHECK_FALSE(candidate.saveAs(session, taken, metadata).ok);
    CHECK_FALSE(candidate.saveAs(session, path, metadata).ok);
    CHECK(candidate.owns(session));
    CHECK(session.document() == draft);
    CHECK(read(taken) == fixture());
    CHECK(read(path) == fixture());

    const auto target = directory.path() / "Earlier PRISM.equatorpreset";
    REQUIRE(candidate.saveAs(session, target, metadata).ok);
    auto saved = read(target);
    const auto reopened = preset::parse(saved);
    REQUIRE(reopened.valid());
    const auto uuid = reopened.document->uuid().value;
    CHECK(uuid != draft->uuid().value);
    saved.replace(saved.find(uuid), uuid.size(), draft->uuid().value);
    CHECK(saved == *draft->bytes());

    // After the write, the earlier preset is back with its edits.
    CHECK_FALSE(candidate.owns(session));
    CHECK(session.path() == path);
    CHECK(*session.document()->bytes() == earlier);
    CHECK(session.unsaved());
}

TEST_CASE("A second candidate is refused while an edited candidate owns the editor")
{
    TempDirectory directory("candidate-second");
    const auto path = fixtureFile(directory, "Earlier.equatorpreset");
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    editLevel(session, "0.2");
    const auto earlier = *session.document()->bytes();

    solstice::editor::PresetCandidate candidate;
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    const auto first = candidate.attachment();
    editLevel(session, "0.3");
    const auto draft = session.document();
    const auto revision = session.revision();
    const auto generation = session.documentGeneration();

    // A match of another clip offers a new candidate. It must not replace the edited draft.
    const auto refused = candidate.open(session, candidateDocument());
    CHECK_FALSE(refused.ok);
    CHECK(refused.error == "A candidate is open in the editor. Save it with SAVE AS or discard it first.");
    CHECK(session.document() == draft);
    CHECK(session.revision() == revision);
    CHECK(session.documentGeneration() == generation);
    CHECK(candidate.attachment() == first);
    CHECK(candidate.owns(session, first));
    CHECK(candidate.edited(session));

    // The earlier preset is still the one from before the first candidate.
    REQUIRE(candidate.restore(session).ok);
    CHECK(session.path() == path);
    CHECK(*session.document()->bytes() == earlier);

    // After the first candidate is gone, a new one opens.
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    CHECK(candidate.attachment() != first);
}

TEST_CASE("A candidate pins the fields that the user sets and keeps the pins when a new match replaces it")
{
    TempDirectory directory("candidate-pins");
    const auto path = fixtureFile(directory, "Earlier.equatorpreset");
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    const auto earlier = *session.document()->bytes();

    solstice::editor::PresetCandidate candidate;
    CHECK(candidate.pinned(session).empty());
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    const auto attachment = candidate.attachment();
    candidate.setMarks({ { "Filter 1 Cutoff", "PRISM changed this from 105 Hz to 1.5 kHz." } });
    CHECK(candidate.pinned(session).empty());

    // A user edit pins the field. The marks show the PRISM change and the pin.
    editLevel(session, "0.3");
    CHECK(candidate.pinned(session) == std::vector<std::string> { "Preset Level" });
    solstice::ui::ControlValues values;
    values[juce::String("Filter 1 Cutoff")] = solstice::ui::FieldValue {};
    values[juce::String("Preset Level")] = solstice::ui::FieldValue {};
    values[juce::String("Amp Envelope Release")] = solstice::ui::FieldValue {};
    candidate.markFields(session, values);
    CHECK(values[juce::String("Filter 1 Cutoff")].prism == solstice::ui::PrismMark::Changed);
    CHECK(values[juce::String("Filter 1 Cutoff")].prismReason == "PRISM changed this from 105 Hz to 1.5 kHz.");
    CHECK(values[juce::String("Preset Level")].prism == solstice::ui::PrismMark::Pinned);
    CHECK(values[juce::String("Preset Level")].prismReason == "You set this. PRISM keeps it.");
    CHECK(values[juce::String("Amp Envelope Release")].prism == solstice::ui::PrismMark::None);

    // Another attachment cannot replace the candidate.
    CHECK_FALSE(candidate.update(session, attachment + 1, candidateDocument(), {}).ok);

    // A new candidate of a match from the edited draft keeps the pin and the attachment.
    REQUIRE(candidate.update(session, attachment, candidateDocument(), {}).ok);
    CHECK(candidate.owns(session, attachment));
    CHECK(candidate.pinned(session) == std::vector<std::string> { "Preset Level" });
    CHECK(candidate.edited(session));

    // Discard still gives back the preset from before the first open, and the marks go away.
    REQUIRE(candidate.restore(session).ok);
    CHECK(session.path() == path);
    CHECK(*session.document()->bytes() == earlier);
    CHECK(candidate.pinned(session).empty());
    solstice::ui::ControlValues after;
    after[juce::String("Filter 1 Cutoff")] = solstice::ui::FieldValue {};
    candidate.markFields(session, after);
    CHECK(after[juce::String("Filter 1 Cutoff")].prism == solstice::ui::PrismMark::None);
}

TEST_CASE("A candidate refuses replacement after a structural edit and keeps its exact bytes")
{
    TempDirectory directory("candidate-structure");
    const auto path = fixtureFile(directory, "Earlier.equatorpreset");
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    solstice::editor::PresetCandidate candidate;
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    const auto attachment = candidate.attachment();
    const auto planned = session.planWavetableChoice(
        session.revision(), 1, "12345678901234567890123456789012", std::nullopt);
    REQUIRE(planned.valid());
    REQUIRE(session.applyEdit(session.revision(), planned.plan).ok);
    const auto edited = *session.document()->bytes();
    const auto failed = candidate.update(session, attachment, candidateDocument(), {});
    CHECK_FALSE(failed.ok);
    CHECK(failed.error == "Save or discard your candidate edits before replacing it.");
    CHECK(*session.document()->bytes() == edited);
    CHECK(candidate.owns(session, attachment));
}

TEST_CASE("A candidate gives back an unedited older preset exactly, and a newer document stays untouched")
{
    TempDirectory directory("candidate-older");
    const auto path = directory.path() / "Older.equatorpreset";
    const auto older = replaceOnce(fixture(), "2.0.11", "2.0.9");
    write(path, older);
    app::PresetSession session(directory.path() / "Factory");
    REQUIRE(session.open(path).ok);
    REQUIRE(session.upgradedFrom() == "2.0.9");

    solstice::editor::PresetCandidate candidate;
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    REQUIRE(candidate.restore(session).ok);
    CHECK(session.path() == path);
    CHECK(session.upgradedFrom() == "2.0.9");
    CHECK(session.originalBytes() == older);
    CHECK(session.savedDigest() == solstice::win::sha256Bytes(older).sha256);
    CHECK_FALSE(session.unsaved());
    REQUIRE(session.save().ok);
    CHECK(read(path) == older);

    // A navigation replaces the candidate, so a late restore or save changes nothing.
    REQUIRE(candidate.open(session, candidateDocument()).ok);
    const auto late = candidate.attachment();
    REQUIRE(session.newDocument().ok);
    const auto newer = session.document();
    CHECK_FALSE(candidate.owns(session, late));
    CHECK_FALSE(candidate.restore(session).ok);
    CHECK_FALSE(candidate.saveAs(session, directory.path() / "Late.equatorpreset", {}).ok);
    CHECK(session.document() == newer);
    CHECK_FALSE(std::filesystem::exists(directory.path() / "Late.equatorpreset"));
}

TEST_CASE("A restored supported older preset is editable and keeps the digest of its file")
{
    TempDirectory directory("restored-older");
    const auto path = directory.path() / "Older.equatorpreset";
    const auto older = replaceOnce(fixture(), "2.0.11", "2.0.9");
    write(path, older);
    const auto digest = solstice::win::sha256Bytes(older).sha256;

    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.restoreDocument(
        preset::parse(older).document, path, app::PresetSource::UserFile, digest).ok);
    CHECK(session.editable());
    CHECK(session.document()->version().value == "2.0.11");
    CHECK(session.upgradedFrom() == "2.0.9");
    CHECK(session.savedDigest() == digest);
    CHECK(session.originalBytes() == older);
    CHECK_FALSE(session.unsaved());

    REQUIRE(session.save().ok);
    CHECK(read(path) == older);
    CHECK(session.savedDigest() == digest);
    CHECK(session.upgradedFrom() == "2.0.9");
    CHECK(session.originalBytes() == older);
    CHECK_FALSE(session.unsaved());

    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    REQUIRE(session.save().ok);
    CHECK(read(path) == *session.document()->bytes());
    CHECK(session.upgradedFrom().empty());
    CHECK_FALSE(session.originalBytes().has_value());
}

TEST_CASE("Save of a restored document makes its deleted folder again, and a folder that cannot be made fails")
{
    TempDirectory directory("restored-missing-folder");
    const auto edited = replaceOnce(
        fixture(), "0.6615158319473267", "0.6000000000000000");
    const auto digest = solstice::win::sha256Bytes(fixture()).sha256;

    const auto path = directory.path() / "Deleted" / "Pads" / "Restored.equatorpreset";
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.restoreDocument(
        preset::parse(edited).document, path,
        app::PresetSource::UserFile, digest).ok);
    const auto uuid = session.document()->uuid().value;
    REQUIRE(session.save().ok);
    CHECK(read(path) == edited);
    CHECK(session.document()->uuid().value == uuid);
    CHECK_FALSE(session.unsaved());

    write(directory.path() / "Blocker", fixture());
    const auto blocked = directory.path() / "Blocker" / "Pads" / "Restored.equatorpreset";
    app::PresetSession failing(directory.path() / "factory");
    REQUIRE(failing.restoreDocument(
        preset::parse(edited).document, blocked,
        app::PresetSource::UserFile, digest).ok);
    const auto refused = failing.save();
    CHECK_FALSE(refused.ok);
    CHECK_FALSE(refused.error.empty());
    CHECK(failing.unsaved());
    CHECK(failing.path() == blocked);
    CHECK(read(directory.path() / "Blocker") == fixture());
}

TEST_CASE("Confirmed Update replaces an outside change and keeps the UUID")
{
    TempDirectory directory("confirmed-update");
    const auto path = fixtureFile(directory);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto uuid = session.document()->uuid().value;
    const auto plan = session.planParamValue(
        session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    write(path, replaceOnce(
        fixture(), "0.6615158319473267", "0.6000000000000000"));

    CHECK_FALSE(session.saveAs(path).ok);
    REQUIRE(session.saveAs(path, true).ok);
    CHECK(session.document()->uuid().value == uuid);
    CHECK(read(path) == *session.document()->bytes());
}

TEST_CASE("Play-only Save As fails without changing files")
{
    TempDirectory directory("play-only-save-as");
    const auto path = directory.path() / "old.equatorpreset";
    const auto original = playOnlyFixture();
    write(path, original);
    app::PresetSession session(directory.path() / "factory");
    REQUIRE(session.open(path).ok);
    const auto copy = directory.path() / "copy.equatorpreset";

    CHECK_FALSE(session.saveAs(copy).ok);
    CHECK_FALSE(std::filesystem::exists(copy));
    CHECK(read(path) == original);
}

TEST_CASE("The Factory Library templates list by type and name")
{
    TempDirectory directory("templates");
    const auto root = directory.path() / "Factory Library";
    CHECK(app::findPresetTemplates(root).empty());

    const auto templates = root / "Preset Templates";
    REQUIRE(std::filesystem::create_directories(templates / "MPE"));
    REQUIRE(std::filesystem::create_directories(templates / "Standard"));
    write(templates / "MPE" / "Wavetable Sweep.equatorpreset", fixture());
    write(templates / "MPE" / "FM Pluck.equatorpreset", fixture());
    write(templates / "Standard" / "Piano.equatorpreset", fixture());
    write(templates / "Standard" / "notes.txt", "not a preset");

    const auto found = app::findPresetTemplates(root);
    REQUIRE(found.size() == 3);
    CHECK(found[0].name == "FM Pluck");
    CHECK(found[0].type == "MPE");
    CHECK(found[1].name == "Wavetable Sweep");
    CHECK(found[2].name == "Piano");
    CHECK(found[2].type == "Standard");
    CHECK(found[2].file == templates / "Standard" / "Piano.equatorpreset");
}

TEST_CASE("A template opens as a new unsaved preset with its own UUID")
{
    TempDirectory directory("template-new");
    app::PresetSession session(directory.path() / "factory");
    const auto file = fixtureFile(directory, "template.equatorpreset");
    const auto revision = session.revision();

    REQUIRE(session.newFromTemplate(file).ok);
    CHECK(session.revision() == revision + 1);
    CHECK_FALSE(session.path().has_value());
    CHECK(session.source() == app::PresetSource::Draft);
    CHECK(session.unsaved());
    CHECK(session.editable());
    CHECK(session.document()->uuid().value != preset::parse(fixture()).document->uuid().value);
    // Only the UUID differs from the template bytes.
    CHECK(session.document()->bytes()->size() == fixture().size());
    CHECK(read(file) == fixture());
}

TEST_CASE("An older template stays play-only, and an unreadable template changes nothing")
{
    TempDirectory directory("template-old");
    app::PresetSession session(directory.path() / "factory");
    const auto old = directory.path() / "old.equatorpreset";
    write(old, playOnlyFixture());

    REQUIRE(session.newFromTemplate(old).ok);
    CHECK(*session.document()->bytes() == playOnlyFixture());
    CHECK_FALSE(session.editable());
    CHECK_FALSE(session.canSave());
    CHECK(session.unsaved());

    const auto before = session.document();
    const auto revision = session.revision();
    const auto broken = directory.path() / "broken.equatorpreset";
    write(broken, "not a preset");
    CHECK_FALSE(session.newFromTemplate(broken).ok);
    CHECK_FALSE(session.newFromTemplate(directory.path() / "missing.equatorpreset").ok);
    CHECK(session.document() == before);
    CHECK(session.revision() == revision);
}

TEST_CASE("The document model names the source and version and shows the banner for a factory or play-only preset")
{
    TempDirectory directory("document-model");
    const auto factoryRoot = directory.path() / "Factory Library";
    const auto collection = factoryRoot / "Equator2 Fundamental";
    REQUIRE(std::filesystem::create_directories(collection));
    const auto factoryFile = collection / "Init.equatorpreset";
    write(factoryFile, fixture());
    const auto userFolder = directory.path() / "MPE";
    REQUIRE(std::filesystem::create_directories(userFolder));
    const auto userFile = userFolder / "Mine.equatorpreset";
    write(userFile, fixture());
    const auto oldFile = userFolder / "Old.equatorpreset";
    write(oldFile, playOnlyFixture());
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");

    app::PresetSession session(factoryRoot);
    REQUIRE(session.open(factoryFile).ok);
    auto model = app::documentModel(session, "Init");
    CHECK(model.name == "Init");
    CHECK(model.bannerText == "Equator2 Factory" + dot + "Equator2 Fundamental" + dot + "version 2.0.11");
    CHECK(model.bannerReason.contains("Save replaces"));
    CHECK(model.bannerReason.contains("Save As"));
    CHECK(model.bannerTone == solstice::ui::StatusTone::Information);
    CHECK(model.canSaveAs);
    CHECK(model.canSave);

    REQUIRE(session.open(oldFile).ok);
    model = app::documentModel(session, "Old");
    CHECK(model.bannerText == "MPE" + dot + "version 2.0.9");
    CHECK(model.bannerReason.contains("2.0.11"));
    CHECK(model.bannerTone == solstice::ui::StatusTone::Warning);
    CHECK_FALSE(model.canSaveAs);
    CHECK_FALSE(model.canSave);

    REQUIRE(session.open(userFile).ok);
    model = app::documentModel(session, "Mine");
    CHECK(model.bannerText.isEmpty());
    CHECK(model.canSaveAs);
    CHECK(model.canSave);

    // A native compile failure keeps the previous sound, so the selected preset must not look loaded.
    solstice::ui::HostStatusModel engine;
    engine.state = solstice::ui::HostState::Error;
    engine.detail = "Solstice cannot load Mine. Effect 12 (Compressor) is unsupported.";
    engine.presetBlocked = true;
    model = app::documentModel(session, "Mine", engine);
    CHECK(model.bannerText == "Failed to load Mine");
    CHECK(model.bannerReason == engine.detail);
    CHECK(model.bannerTone == solstice::ui::StatusTone::Error);

    // An error that does not block the preset keeps the source banner.
    engine.presetBlocked = false;
    CHECK(app::documentModel(session, "Mine", engine).bannerText.isEmpty());
}

TEST_CASE("Factory, copy, and play-only presets give the help notice that matches their edit access")
{
    TempDirectory directory("help-notice");
    const auto factoryRoot = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(factoryRoot));
    const auto factoryFile = factoryRoot / "factory.equatorpreset";
    write(factoryFile, fixture());
    app::PresetSession session(factoryRoot);

    // A factory 2.0.11 preset accepts edits, so it has no notice.
    REQUIRE(session.open(factoryFile).ok);
    REQUIRE(session.editable());
    CHECK_FALSE(app::presetNotice(session).has_value());
    const auto factoryModel = app::documentModel(session, "factory");
    CHECK(factoryModel.notices.empty());
    CHECK(factoryModel.canSaveAs);

    // The copy also accepts edits, so it has no notice.
    const auto copyPath = directory.path() / "user" / "copy.equatorpreset";
    REQUIRE(std::filesystem::create_directories(copyPath.parent_path()));
    REQUIRE(session.saveAs(copyPath).ok);
    REQUIRE(session.editable());
    CHECK_FALSE(app::presetNotice(session).has_value());
    CHECK(app::documentModel(session, "copy").notices.empty());

    // A play-only preset has no Save As, so the notice tells the user to open a 2.0.11 preset.
    const auto oldPath = directory.path() / "old.equatorpreset";
    write(oldPath, playOnlyFixture());
    REQUIRE(session.open(oldPath).ok);
    REQUIRE_FALSE(session.canSaveAs());
    const auto playOnly = app::presetNotice(session);
    REQUIRE(playOnly.has_value());
    CHECK(playOnly->kind == solstice::ui::HelpNoticeKind::PlayOnly);
    CHECK(playOnly->nextAction.contains("2.0.11"));
    CHECK_FALSE(playOnly->nextAction.contains("Save As"));
    const auto playOnlyModel = app::documentModel(session, "old");
    REQUIRE(playOnlyModel.notices.size() == 1);
    CHECK(playOnlyModel.notices.front().kind == solstice::ui::HelpNoticeKind::PlayOnly);
    CHECK_FALSE(playOnlyModel.canSaveAs);
}
