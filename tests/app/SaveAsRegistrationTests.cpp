#include "Preset.h"
#include "PresetDocumentModel.h"
#include "PresetHistory.h"
#include "PresetSave.h"
#include "editor/EditorRegistration.h"
#include "DesktopEditorEngine.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace host = solstice::host;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class TestSettings final
{
public:
    TestSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolsticeSaveAsTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& path, const std::string& bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

// The init MPE fixture with other root tags and another description.
std::string presetBytes(const std::string& tags, const std::string& description)
{
    auto bytes = read(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "test-data" / "equator2-2.0.11"
                      / "init-mpe.equatorpreset");
    const auto replace = [&bytes](const std::string& from, const std::string& to)
    {
        const auto offset = bytes.find(from);
        REQUIRE(offset != std::string::npos);
        bytes.replace(offset, from.size(), to);
    };
    replace("tags=\"Uncategorized,5D\"", "tags=\"" + tags + "\"");
    replace("description=\"\"", "description=\"" + description + "\"");
    return bytes;
}

// A folder next to the test executable. Each fixture starts with an empty folder.
std::filesystem::path testFolder()
{
    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    auto folder = std::filesystem::path(executable.getParentDirectory().getFullPathName().toWideCharPointer())
                / "save-as-tests";
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    REQUIRE(std::filesystem::create_directories(folder / "Presets"));
    return folder;
}

// The editor parts of the main window with the SAVE AS panel and a My presets folder.
struct Fixture
{
    Fixture()
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        shell.setSize(1461, 972);
        parts.saveAs = &panel;
        parts.userPresets = [this] { return folder / "Presets"; };
        parts.refresh = [this] { ++refreshes; };
        parts.refreshLibrary = [this] { ++libraryRefreshes; };
        app::editor::registerSaveAs(parts);
        REQUIRE(parts.openSaveAs);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    // Shows a model for a new request, as after a committed edit, so the fields show its values.
    void request(const ui::SaveAsRequest& request)
    {
        panel.setModel(app::saveAsModel(folder / "Presets", request, session.path()));
    }

    juce::ScopedJuceInitialiser_GUI initialiser;
    TestSettings settings;
    std::filesystem::path folder { testFolder() };
    ui::AppShell shell;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    ui::EffectsPage effects;
    ui::LowerWorkspace workspace;
    ui::GlobalPanel global;
    ui::UnsavedDialog unsaved;
    ui::SaveAsPanel panel;
    app::PresetSession session { folder / "Factory" };
    app::EditorViewState state { app::makeEditorViewState() };
    app::PresetWiring wiring {
        session, state,
        { [this](std::shared_ptr<const preset::PresetDocument> doc, std::vector<host::PresetReadbackField>, bool)
          {
              ++reloads;
              reloadedDocument = std::move(doc);
          },
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::DesktopEditorEngine engine { hostService };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, engine, {},
        [] {}, [this](const std::string& message) { messages.push_back(message); }
    };
    std::vector<std::string> messages;
    int refreshes { 0 };
    int libraryRefreshes { 0 };
    int reloads { 0 };
    std::shared_ptr<const preset::PresetDocument> reloadedDocument;
};
} // namespace

TEST_CASE("SAVE AS opens with the name, type, tags, and description of the preset and the target of the view model")
{
    Fixture fixture;
    const auto source = fixture.folder / "Night Keys.equatorpreset";
    write(source, presetBytes("Keys,Warm,2D", "Slow pad"));
    REQUIRE(fixture.session.open(source).ok);

    fixture.parts.openSaveAs({});
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    const auto& model = fixture.panel.model();
    CHECK(model.request.name == "Night Keys");
    CHECK(model.request.type == ui::SaveAsPresetType::Standard);
    CHECK(model.request.tags == std::vector<std::string> { "Keys", "Warm" });
    CHECK(model.request.description == "Slow pad");
    CHECK(model.available);
    CHECK(model.mode == ui::SaveAsMode::SaveAs);
    CHECK(model.target.filename() == "Night Keys.equatorpreset");
    CHECK(model.target.parent_path().filename() == "Standard");

    auto& panel = fixture.panel;
    CHECK(panel.nameField().text() == "Night Keys");
    CHECK(panel.typeChip(ui::SaveAsPresetType::Standard).isSelected());
    CHECK(panel.tagChip(1, "Keys")->isSelected());
    CHECK(panel.tagChip(3, "Warm")->isSelected());
    CHECK_FALSE(panel.tagChip(3, "Cold")->isSelected());
    CHECK(panel.targetLine().getText() == juce::String::fromUTF8(model.target.u8string().c_str()));
    CHECK(panel.saveButton().getButtonText() == "Save As");

    // A chip asks for a new model, and the app sends it back with the tag.
    panel.tagChip(3, "Cold")->clicked();
    CHECK(panel.tagChip(3, "Cold")->isSelected());
    CHECK(fixture.panel.model().request.tags == std::vector<std::string> { "Keys", "Warm", "Cold" });
}

TEST_CASE("Cancel of a replacement keeps the existing file and the preset with its edits")
{
    Fixture fixture;
    const auto existing = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    const auto before = presetBytes("Keys,5D", "Existing");
    write(existing, before);
    REQUIRE(fixture.session.newDocument().ok);
    const auto draft = *fixture.session.document()->bytes();

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Night Keys";
    // A model from before the name existed still shows Save As.
    auto stale = app::saveAsModel(fixture.folder / "Presets", request, std::nullopt);
    stale.mode = ui::SaveAsMode::SaveAs;
    fixture.panel.setModel(stale);

    // Save As on an existing name shows Update and the warning first and writes nothing.
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.saveButton().getButtonText() == "Update");
    CHECK(fixture.panel.warningLine().isVisible());
    CHECK(read(existing) == before);

    fixture.panel.cancelButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(read(existing) == before);
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == draft);
    CHECK(fixture.refreshes == 0);
}

TEST_CASE("A save error keeps SAVE AS open with the draft values and leaves the preset unchanged")
{
    Fixture fixture;
    // A file in place of the MPE folder makes the write fail.
    write(fixture.folder / "Presets" / "MPE", "not a folder");
    REQUIRE(fixture.session.newDocument().ok);
    const auto draft = *fixture.session.document()->bytes();

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Bright Lead";
    request.tags = { "Lead", "Bright" };
    request.description = "Draft text";
    fixture.request(request);

    fixture.panel.saveButton().onClick();
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    CHECK_FALSE(fixture.panel.model().error.empty());
    CHECK(fixture.panel.errorLine().isVisible());
    CHECK(fixture.panel.nameField().text() == "Bright Lead");
    CHECK(fixture.panel.descriptionField().text() == "Draft text");
    CHECK(fixture.panel.tagChip(1, "Lead")->isSelected());
    CHECK(fixture.panel.tagChip(3, "Bright")->isSelected());
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == draft);
    CHECK(fixture.refreshes == 0);
}

TEST_CASE("Save As writes a copy with the new name, opens it without edits, and closes the panel")
{
    Fixture fixture;
    const auto source = fixture.folder / "Night Keys.equatorpreset";
    const auto sourceBytes = presetBytes("Keys,5D", "");
    write(source, sourceBytes);
    REQUIRE(fixture.session.open(source).ok);
    const auto oldUuid = fixture.session.document()->uuid().value;

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Night Keys Copy";
    request.tags.push_back("Warm");
    fixture.request(request);
    REQUIRE(fixture.panel.saveButton().getButtonText() == "Save As");

    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages.empty());
    CHECK(fixture.refreshes == 1);
    REQUIRE(fixture.session.path().has_value());
    const auto copy = *fixture.session.path();
    CHECK(copy.filename() == "Night Keys Copy.equatorpreset");
    CHECK(copy.parent_path().filename() == "MPE");
    // The top bar shows the file name, and no "*" because the copy has no edits.
    CHECK(copy.stem().u8string() == "Night Keys Copy");
    CHECK_FALSE(fixture.session.unsaved());
    CHECK(fixture.session.document()->uuid().value != oldUuid);
    CHECK(fixture.session.document()->tags().value == "Keys,Warm,5D");
    CHECK(read(source) == sourceBytes);
}

TEST_CASE("Save of a draft opens SAVE AS and continues after the write")
{
    Fixture fixture;
    REQUIRE(fixture.session.newDocument().ok);
    int continued = 0;
    fixture.parts.openSaveAs([&continued] { ++continued; });

    REQUIRE(fixture.shell.modal() == &fixture.panel);
    auto request = fixture.panel.model().request;
    request.name = "Saved Draft";
    fixture.request(request);
    fixture.panel.saveButton().onClick();

    CHECK(continued == 1);
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.session.path()
          == fixture.folder / "Presets" / "MPE" / "Saved Draft.equatorpreset");
}

namespace
{
// Types into the name field without a commit, as a user who clicks a button before the field loses focus.
void typeName(ui::SaveAsPanel& panel, const juce::String& name)
{
    juce::TextEditor* editor = nullptr;
    for (auto* child : panel.nameField().getChildren())
        if (auto* found = dynamic_cast<juce::TextEditor*>(child))
            editor = found;
    REQUIRE(editor != nullptr);
    editor->selectAll();
    editor->insertTextAtCaret(name);
    REQUIRE(panel.nameField().text() == name);
}
} // namespace

TEST_CASE("Update for a second existing name typed after the first warning shows the second target and writes nothing")
{
    Fixture fixture;
    const auto first = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    const auto second = fixture.folder / "Presets" / "MPE" / "Day Keys.equatorpreset";
    const auto firstBytes = presetBytes("Keys,5D", "First");
    const auto secondBytes = presetBytes("Keys,5D", "Second");
    write(first, firstBytes);
    write(second, secondBytes);
    REQUIRE(fixture.session.newDocument().ok);

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Night Keys";
    fixture.request(request);
    REQUIRE(fixture.panel.saveButton().getButtonText() == "Update");

    typeName(fixture.panel, "Day Keys");
    fixture.panel.saveButton().onClick();
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.model().mode == ui::SaveAsMode::Update);
    CHECK(fixture.panel.model().target.filename() == "Day Keys.equatorpreset");
    CHECK(fixture.panel.targetLine().getText().endsWith("Day Keys.equatorpreset"));
    CHECK(fixture.panel.warningLine().isVisible());
    CHECK(read(first) == firstBytes);
    CHECK(read(second) == secondBytes);
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK(fixture.refreshes == 0);
}

TEST_CASE("A new name typed in Update mode saves a new file and replaces nothing")
{
    Fixture fixture;
    const auto existing = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    const auto before = presetBytes("Keys,5D", "Existing");
    write(existing, before);
    REQUIRE(fixture.session.newDocument().ok);

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Night Keys";
    fixture.request(request);
    REQUIRE(fixture.panel.saveButton().getButtonText() == "Update");

    typeName(fixture.panel, "Evening Keys");
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(read(existing) == before);
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->filename() == "Evening Keys.equatorpreset");
}

TEST_CASE("Update replaces the existing file with the new metadata and closes the panel")
{
    Fixture fixture;
    const auto existing = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    write(existing, presetBytes("Keys,5D", "Existing"));
    REQUIRE(fixture.session.newDocument().ok);

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Night Keys";
    request.tags = { "Pad", "Warm" };
    request.description = "Updated";
    fixture.request(request);
    REQUIRE(fixture.panel.saveButton().getButtonText() == "Update");

    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages.empty());
    CHECK(fixture.refreshes == 1);
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->filename() == "Night Keys.equatorpreset");
    CHECK_FALSE(fixture.session.unsaved());
    const auto written = read(existing);
    CHECK(written == *fixture.session.document()->bytes());
    CHECK(written.find("tags=\"Pad,Warm,5D\"") != std::string::npos);
    CHECK(written.find("description=\"Updated\"") != std::string::npos);
}

TEST_CASE("A dotted name keeps its dots in the target file name")
{
    Fixture fixture;
    REQUIRE(fixture.session.newDocument().ok);

    fixture.parts.openSaveAs({});
    auto request = fixture.panel.model().request;
    request.name = "Piano.v2";
    fixture.request(request);
    CHECK(fixture.panel.model().target.filename() == "Piano.v2.equatorpreset");

    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->filename() == "Piano.v2.equatorpreset");
    CHECK(std::filesystem::exists(fixture.folder / "Presets" / "MPE" / "Piano.v2.equatorpreset"));
    CHECK(fixture.session.path()->stem().u8string() == "Piano.v2");
}

TEST_CASE("SAVE AS does not open for an unsupported 1.x preset")
{
    Fixture fixture;
    const auto source = fixture.folder / "Old.equatorpreset";
    auto bytes = presetBytes("Keys,5D", "");
    const auto version = bytes.find("2.0.11");
    REQUIRE(version != std::string::npos);
    bytes.replace(version, 6, "1.9.0");
    write(source, bytes);
    REQUIRE(fixture.session.open(source).ok);
    REQUIRE_FALSE(fixture.session.canSaveAs());
    CHECK_FALSE(fixture.session.editable());

    fixture.parts.openSaveAs({});
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages == std::vector<std::string> { "Save As is unavailable for this version." });
    CHECK(read(source) == bytes);
}

namespace
{
std::string olderPresetBytes(const std::string& versionText, const std::string& tags, const std::string& description)
{
    auto bytes = presetBytes(tags, description);
    const auto version = bytes.find("2.0.11");
    REQUIRE(version != std::string::npos);
    bytes.replace(version, 6, versionText);
    return bytes;
}
} // namespace

TEST_CASE("A supported older Factory Library preset opens as an editable 2.0.11 document")
{
    Fixture fixture;
    const auto factoryFile = fixture.folder / "Factory" / "Collection" / "Factory Old.equatorpreset";
    const auto sourceBytes = olderPresetBytes("2.0.9", "Keys,5D", "Factory older");
    write(factoryFile, sourceBytes);
    REQUIRE(fixture.session.open(factoryFile).ok);
    CHECK(fixture.session.editable());
    CHECK(fixture.session.canSave());
    CHECK(fixture.session.canSaveAs());
    CHECK_FALSE(fixture.session.unsaved());
    CHECK(fixture.session.document()->version().value == "2.0.11");
    CHECK(fixture.session.upgradedFrom() == "2.0.9");
    const auto oldUuid = fixture.session.document()->uuid().value;

    const auto docModel = app::documentModel(fixture.session, "Factory Old");
    CHECK(docModel.bannerTone == ui::StatusTone::Information);
    CHECK(docModel.bannerText.contains("version 2.0.9"));
    CHECK(docModel.bannerReason.contains("Factory preset."));
    CHECK(docModel.bannerReason.contains("Format 2.0.9 opens as format 2.0.11."));
    CHECK(docModel.notices.empty());

    fixture.parts.openSaveAs({});
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.saveButton().getButtonText() == "Save As");
    fixture.panel.saveButton().onClick();

    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.reloads == 1);
    CHECK(fixture.libraryRefreshes == 1);
    CHECK(fixture.session.editable());
    CHECK(fixture.session.upgradedFrom().empty());
    CHECK(fixture.session.document()->version().value == "2.0.11");
    CHECK(fixture.session.document()->uuid().value != oldUuid);
    CHECK(fixture.session.path() == fixture.folder / "Presets" / "MPE" / "Factory Old.equatorpreset");
    CHECK(read(factoryFile) == sourceBytes);
}

TEST_CASE("Unedited Save keeps a supported older preset exact and an edit upgrades it")
{
    Fixture fixture;
    const auto myFile = fixture.folder / "Presets" / "MPE" / "My Old.equatorpreset";
    const auto sourceBytes = olderPresetBytes("2.0.10", "Pad,5D", "User older");
    write(myFile, sourceBytes);
    REQUIRE(fixture.session.open(myFile).ok);
    REQUIRE(fixture.session.editable());
    const auto oldUuid = fixture.session.document()->uuid().value;
    const auto savedDigest = fixture.session.savedDigest();

    // A change on disk after open blocks Save, so the upgrade cannot hide another edit.
    const auto changedBytes = olderPresetBytes("2.0.10", "Pad,5D", "Changed outside");
    write(myFile, changedBytes);
    CHECK_FALSE(fixture.session.save().ok);
    CHECK(read(myFile) == changedBytes);
    write(myFile, sourceBytes);

    REQUIRE(fixture.session.save().ok);
    CHECK(read(myFile) == sourceBytes);
    CHECK(fixture.session.document()->uuid().value == oldUuid);
    CHECK(fixture.session.upgradedFrom() == "2.0.10");
    CHECK(fixture.session.savedDigest() == savedDigest);
    CHECK_FALSE(fixture.session.unsaved());

    const auto plan = fixture.session.planParamValue(
        fixture.session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(fixture.session.applyEdit(fixture.session.revision(), plan).ok);
    REQUIRE(fixture.session.save().ok);
    CHECK(read(myFile) == *fixture.session.document()->bytes());
    CHECK(read(myFile).find("version=\"2.0.11\"") != std::string::npos);
    CHECK(fixture.session.document()->uuid().value == oldUuid);
    CHECK(fixture.session.upgradedFrom().empty());
    CHECK(fixture.session.savedDigest() != savedDigest);
    CHECK_FALSE(fixture.session.unsaved());
}

TEST_CASE("Save As copies a supported older preset from an external folder and leaves the source untouched")
{
    Fixture fixture;
    const auto externalFile = fixture.folder / "External" / "External Old.equatorpreset";
    const auto sourceBytes = olderPresetBytes("2.0.6", "Bass,2D", "External older");
    write(externalFile, sourceBytes);
    REQUIRE(fixture.session.open(externalFile).ok);
    CHECK(fixture.session.editable());
    const auto oldUuid = fixture.session.document()->uuid().value;

    fixture.parts.openSaveAs({});
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    fixture.panel.saveButton().onClick();

    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.reloads == 1);
    CHECK(fixture.libraryRefreshes == 1);
    CHECK(fixture.session.editable());
    CHECK(fixture.session.document()->version().value == "2.0.11");
    CHECK(fixture.session.document()->uuid().value != oldUuid);
    CHECK(fixture.session.path() == fixture.folder / "Presets" / "Standard" / "External Old.equatorpreset");
    CHECK(read(externalFile) == sourceBytes);
}

TEST_CASE("Cancel on Save As of an older preset writes nothing and keeps it open")
{
    Fixture fixture;
    const auto externalFile = fixture.folder / "External" / "Cancel Old.equatorpreset";
    const auto sourceBytes = olderPresetBytes("2.0.8", "Keys,5D", "");
    write(externalFile, sourceBytes);
    REQUIRE(fixture.session.open(externalFile).ok);

    fixture.parts.openSaveAs({});
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    fixture.panel.cancelButton().onClick();

    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.reloads == 0);
    CHECK(fixture.libraryRefreshes == 0);
    CHECK(fixture.session.editable());
    CHECK(fixture.session.upgradedFrom() == "2.0.8");
    CHECK(fixture.session.path() == externalFile);
    CHECK_FALSE(std::filesystem::exists(fixture.folder / "Presets" / "MPE" / "Cancel Old.equatorpreset"));
    CHECK(read(externalFile) == sourceBytes);
}

TEST_CASE("Stale revision in Save As writes nothing when another preset opens")
{
    Fixture fixture;
    const auto firstFile = fixture.folder / "External" / "First Old.equatorpreset";
    const auto secondFile = fixture.folder / "External" / "Second.equatorpreset";
    write(firstFile, olderPresetBytes("2.0.9", "Keys,5D", "First"));
    const auto secondBytes = presetBytes("Pad,5D", "Second");
    write(secondFile, secondBytes);

    REQUIRE(fixture.session.open(firstFile).ok);
    fixture.parts.openSaveAs({});
    REQUIRE(fixture.shell.modal() == &fixture.panel);

    REQUIRE(fixture.session.open(secondFile).ok);
    const auto secondUuid = fixture.session.document()->uuid().value;
    fixture.panel.saveButton().onClick();

    CHECK(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.errorLine().isVisible());
    CHECK(fixture.reloads == 0);
    CHECK(fixture.libraryRefreshes == 0);
    CHECK(fixture.session.path() == secondFile);
    CHECK(fixture.session.document()->uuid().value == secondUuid);
    CHECK_FALSE(std::filesystem::exists(fixture.folder / "Presets" / "MPE" / "First Old.equatorpreset"));
}
TEST_CASE("SAVE AS of a candidate writes a new preset and keeps the open preset with its edits")
{
    Fixture fixture;
    const auto open = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    const auto openBytes = presetBytes("Keys,5D", "Warm pad");
    write(open, openBytes);
    REQUIRE(fixture.session.open(open).ok);
    REQUIRE(fixture.session.applyEdit(fixture.session.revision(),
                                      fixture.session.planParamValue(fixture.session.revision(), "Filter 1 Enabled", "1.0"))
                .ok);
    const auto edited = *fixture.session.document()->bytes();
    const auto generation = fixture.session.documentGeneration();
    const auto planned = preset::planParamValue(*fixture.session.document(), "Filter 1 Cutoff", "0.6");
    REQUIRE(planned.valid());
    const auto applied = preset::apply(*fixture.session.document(), planned.plan);
    REQUIRE(applied.valid());
    const auto candidate = applied.document;

    bool current = true;
    std::vector<std::filesystem::path> saved;
    const auto openCandidate = [&] {
        fixture.parts.openCandidateSaveAs({ candidate, " PRISM", [&current] { return current; },
                                            [&saved](const std::filesystem::path& file) { saved.push_back(file); } });
    };
    const auto keepsOpenPreset = [&] {
        CHECK(fixture.session.path() == open);
        CHECK(fixture.session.unsaved());
        CHECK(*fixture.session.document()->bytes() == edited);
        CHECK(fixture.session.documentGeneration() == generation);
        CHECK(read(open) == openBytes);
        CHECK(fixture.refreshes == 0);
        CHECK(fixture.reloads == 0);
    };
    const auto target = fixture.folder / "Presets" / "MPE" / "Night Keys PRISM.equatorpreset";

    REQUIRE(fixture.parts.openCandidateSaveAs);
    openCandidate();
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.model().request.name == "Night Keys PRISM");
    CHECK(fixture.panel.model().request.description == "Warm pad");
    CHECK(fixture.panel.model().target == target);

    // Cancel writes nothing.
    fixture.panel.cancelButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK_FALSE(std::filesystem::exists(target));
    CHECK(saved.empty());
    keepsOpenPreset();

    // The name of the open preset is refused, so the candidate never replaces it.
    openCandidate();
    auto request = fixture.panel.model().request;
    request.name = "Night Keys";
    fixture.panel.setModel(app::saveAsModel(fixture.folder / "Presets", request, fixture.session.path()));
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == &fixture.panel);
    CHECK_FALSE(fixture.panel.model().available);
    CHECK(fixture.panel.model().error == "A preset with this name exists. Type a new name.");
    keepsOpenPreset();

    // An old candidate is refused at the write.
    request.name = "Night Keys PRISM";
    fixture.request(request);
    current = false;
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.model().error == "The candidate is old. Close and match again.");
    CHECK_FALSE(std::filesystem::exists(target));

    current = true;
    fixture.request(request);
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages.empty());
    CHECK(fixture.libraryRefreshes == 1);
    REQUIRE(saved == std::vector<std::filesystem::path> { target });
    const auto copy = preset::parse(read(target));
    REQUIRE(copy.valid());
    CHECK(copy.document->uuid().value != candidate->uuid().value);
    CHECK(copy.document->uuid().value != fixture.session.document()->uuid().value);
    keepsOpenPreset();

    // An old candidate does not open the panel.
    current = false;
    openCandidate();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages == std::vector<std::string> { "The candidate is old. Match again to make a new candidate." });
}

TEST_CASE("SAVE AS of the candidate in the editor writes the edited draft as a new file and restores the earlier preset")
{
    Fixture fixture;
    solstice::editor::PresetCandidate candidate;
    fixture.parts.candidate = &candidate;
    const auto earlierFile = fixture.folder / "Presets" / "MPE" / "Night Keys.equatorpreset";
    const auto earlierBytes = presetBytes("Keys,5D", "Warm pad");
    write(earlierFile, earlierBytes);
    REQUIRE(fixture.session.open(earlierFile).ok);
    const auto edit = [&fixture](const char* field, const char* value) {
        REQUIRE(fixture.session.applyEdit(fixture.session.revision(),
                                          fixture.session.planParamValue(fixture.session.revision(), field, value))
                    .ok);
    };
    edit("Filter 1 Enabled", "1.0");
    const auto earlier = *fixture.session.document()->bytes();

    REQUIRE(candidate.open(fixture.session, fixture.session.document()).ok);
    edit("Filter 1 Cutoff", "0.6");
    const auto draft = fixture.session.document();
    int continued = 0;
    fixture.parts.openSaveAs([&continued] { ++continued; });
    REQUIRE(fixture.shell.modal() == &fixture.panel);
    auto request = fixture.panel.model().request;
    CHECK(request.name == "Night Keys PRISM");
    CHECK(request.description == "Warm pad");

    // The earlier preset name is refused. The draft and its edit stay open.
    request.name = "Night Keys";
    fixture.request(request);
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == &fixture.panel);
    CHECK(fixture.panel.model().error == "A preset with this name exists. Type a new name.");
    CHECK(fixture.session.document() == draft);
    CHECK(candidate.owns(fixture.session));
    CHECK(read(earlierFile) == earlierBytes);

    request.name = "Night Keys PRISM";
    fixture.request(request);
    fixture.panel.saveButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages.empty());
    CHECK(continued == 1);
    CHECK(fixture.libraryRefreshes == 1);
    const auto target = fixture.folder / "Presets" / "MPE" / "Night Keys PRISM.equatorpreset";
    auto saved = read(target);
    const auto copy = preset::parse(saved);
    REQUIRE(copy.valid());
    const auto uuid = copy.document->uuid().value;
    CHECK(uuid != draft->uuid().value);
    saved.replace(saved.find(uuid), uuid.size(), draft->uuid().value);
    CHECK(saved == *draft->bytes());

    // The earlier preset is open again with its unsaved edit, and its file did not change.
    CHECK_FALSE(candidate.owns(fixture.session));
    CHECK(fixture.session.path() == earlierFile);
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == earlier);
    CHECK(read(earlierFile) == earlierBytes);
}