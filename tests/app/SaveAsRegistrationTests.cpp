#include "PresetSave.h"
#include "editor/EditorRegistration.h"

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
        { [](std::shared_ptr<const preset::PresetDocument>, std::vector<host::PresetReadbackField>, bool) {},
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, hostService, {},
        [] {}, [this](const std::string& message) { messages.push_back(message); }
    };
    std::vector<std::string> messages;
    int refreshes { 0 };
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

TEST_CASE("SAVE AS does not open for a preset that cannot be saved as a copy")
{
    Fixture fixture;
    const auto source = fixture.folder / "Old.equatorpreset";
    auto bytes = presetBytes("Keys,5D", "");
    const auto version = bytes.find("2.0.11");
    REQUIRE(version != std::string::npos);
    bytes.replace(version, 6, "2.0.9");
    write(source, bytes);
    REQUIRE(fixture.session.open(source).ok);
    REQUIRE_FALSE(fixture.session.canSaveAs());

    fixture.parts.openSaveAs({});
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.messages == std::vector<std::string> { "Save As is unavailable for this version." });
    CHECK(read(source) == bytes);
}
