#include <doctest/doctest.h>

#include "GallerySection.h"
#include "editor/EffectsFixture.h"
#include "editor/HelpFixture.h"
#include "editor/PerformanceFixture.h"
#include "editor/PresetBrowserFixture.h"
#include "editor/SaveAsFixture.h"
#include "editor/WorkspaceFixture.h"
#include "editor/RoutingFixture.h"
#include "editor/SynthFixture.h"
#include "editor/TopBarFixture.h"
#include "panels/AudioMidiSettings.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/InstallConfirmation.h"
#include "panels/InstallPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/ModulationPopup.h"
#include "panels/OnboardingView.h"
#include "panels/PrismJobTray.h"
#include "panels/PrismPanel.h"
#include "panels/RoutingPage.h"
#include "panels/SaveAsPanel.h"
#include "panels/SynthPage.h"
#include "panels/UnsavedDialog.h"
#include "panels/YouTubeSignInPage.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
using namespace solstice;

// 1024 px is the editor width in the mocks. 600 px makes the narrow layout with four columns.
constexpr int normalWidth { 1024 };
constexpr int narrowWidth { 600 };
// The editor snapshots use the full canvas and the production transform at 75%.
constexpr std::array<std::pair<const char*, double>, 2> canvasScales { { { "canvas", 1.0 }, { "75", 0.75 } } };
// A channel can differ by this much before the pixel counts as different.
constexpr int channelTolerance { 8 };
// Font hinting can move a few edge pixels. More than this is a real change.
constexpr int allowedDifferentPixels { 64 };

// SOLSTICE_UPDATE_SNAPSHOTS=1 writes new golden images. Examine them and commit them with the UI change.
bool updateSnapshots()
{
    return juce::SystemStats::getEnvironmentVariable("SOLSTICE_UPDATE_SNAPSHOTS", {}) == "1";
}

juce::File snapshotDirectory()
{
    return juce::File(juce::CharPointer_UTF8(SOLSTICE_SNAPSHOT_DIR));
}

// Failure images go into the build directory, never into the source tree.
juce::File outputDirectory()
{
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile)
        .getParentDirectory()
        .getChildFile("snapshots");
}

juce::Image render(juce::Component& component, float scale)
{
    // SoftwareImageType does not use Direct2D. The pixels then do not depend on the GPU or the driver.
    juce::Image image(juce::Image::ARGB,
                      juce::roundToInt(static_cast<float>(component.getWidth()) * scale),
                      juce::roundToInt(static_cast<float>(component.getHeight()) * scale),
                      true,
                      juce::SoftwareImageType());
    juce::Graphics graphics(image);
    graphics.addTransform(juce::AffineTransform::scale(scale));
    component.paintEntireComponent(graphics, true);
    return image;
}

bool writePng(const juce::Image& image, const juce::File& file)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream stream(file);
    juce::PNGImageFormat format;
    return stream.openedOk() && format.writeImageToStream(image, stream);
}

int channelDifference(juce::Colour a, juce::Colour b)
{
    return juce::jmax(std::abs(a.getRed() - b.getRed()),
                      std::abs(a.getGreen() - b.getGreen()),
                      std::abs(a.getBlue() - b.getBlue()),
                      std::abs(a.getAlpha() - b.getAlpha()));
}

// Returns the count of different pixels and fills a difference image: red where pixels differ.
int compare(const juce::Image& actual, const juce::Image& expected, juce::Image& difference)
{
    difference = juce::Image(juce::Image::ARGB, actual.getWidth(), actual.getHeight(), true, juce::SoftwareImageType());
    auto count = 0;

    for (int y = 0; y < actual.getHeight(); ++y)
    {
        for (int x = 0; x < actual.getWidth(); ++x)
        {
            const auto a = actual.getPixelAt(x, y);
            const auto e = expected.getPixelAt(x, y);
            const auto different = channelDifference(a, e) > channelTolerance;
            count += different ? 1 : 0;
            difference.setPixelAt(x, y, different ? juce::Colours::red : a.withMultipliedBrightness(0.3f));
        }
    }

    return count;
}
// Renders the shell at a scale and compares it with its golden PNG. In update mode it writes the golden PNG.
void checkSnapshot(juce::Component& shell, const juce::String& name, bool update, float scale = 1.0f)
{
    CAPTURE(name);
    const auto actual = render(shell, scale);
    // The 1.5x preview has the scale of the mocks. It is for visual review. The test does not compare it.
    REQUIRE(writePng(render(shell, 1.5f * scale), outputDirectory().getChildFile(name + "@1.5x.png")));
    const auto golden = snapshotDirectory().getChildFile(name + ".png");

    // In update mode the test writes the golden image and does not compare.
    if (update)
    {
        REQUIRE(writePng(actual, golden));
        return;
    }

    REQUIRE_MESSAGE(golden.existsAsFile(), "Run with SOLSTICE_UPDATE_SNAPSHOTS=1 to write " << golden.getFullPathName());
    const auto expected = juce::ImageFileFormat::loadFrom(golden);
    REQUIRE(expected.isValid());

    const auto actualFile = outputDirectory().getChildFile(name + "-actual.png");
    const auto differenceFile = outputDirectory().getChildFile(name + "-difference.png");
    // Old failure images must not stay next to a pass.
    actualFile.deleteFile();
    differenceFile.deleteFile();

    // A size change is a layout change. A count of different pixels has no meaning then.
    if (expected.getBounds() != actual.getBounds())
    {
        REQUIRE(writePng(actual, actualFile));
        FAIL("Snapshot size changed. Actual image: " << actualFile.getFullPathName());
    }

    juce::Image difference;
    const auto count = compare(actual, expected, difference);

    if (count > allowedDifferentPixels)
    {
        REQUIRE(writePng(actual, actualFile));
        REQUIRE(writePng(difference, differenceFile));
    }

    CHECK_MESSAGE(count <= allowedDifferentPixels,
                  count << " pixels differ. Difference image: " << differenceFile.getFullPathName());
}

// The batch of mock 42: a new pack and a replacement that waits for its approval.
ui::InstallConfirmationModel confirmationFixture(const ui::SoundpackWorkspace& workspace)
{
    const auto planned = [&workspace](std::size_t index, ui::PlannedAction action)
    {
        const auto& pack = workspace.packs[index];
        ui::PlannedPack result;
        result.packId = pack.item.id;
        result.revision = pack.revision;
        result.name = pack.item.name;
        result.coverArt = pack.coverArt;
        for (const auto& preset : pack.presets)
            ++(preset.type == ui::PresetType::Mpe ? result.mpeCount : result.standardCount);
        result.manifestId = pack.manifestId;
        result.version = pack.version;
        result.action = action;
        result.installPath = "Soundpacks\\" + pack.item.name;
        return result;
    };

    ui::InstallConfirmationModel model;
    model.id = "install.confirm";
    model.previewId = "preview-1";
    model.target = workspace.destination;
    model.packs = { planned(1, ui::PlannedAction::New), planned(2, ui::PlannedAction::Replace) };
    model.packs[1].installedVersion = "1.0.0";
    model.packs[1].backupPath = "C:\\Users\\Public\\Documents\\ROLI\\.solstice-soundpacks\\backups\\Night Keys.backup-20261205-2215";
    model.validation.id = "batch";
    model.validation.tone = ui::StatusTone::Success;
    model.validation.text = juce::String::fromUTF8("2 packs valid \xC2\xB7 Unique UUIDs across the batch \xC2\xB7 No pack ID collisions");
    model.validation.statusText = "OK";
    return model;
}

// The wavetables of the Equator2 FACTORY filter with their categories, for the content browser of mock 25. Each fixture
// slot keeps its preview, so the source rows under the browser look as in the SYNTH snapshot.
ui::SynthStructure contentBrowserStructure(ui::SynthStructure structure)
{
    using Origin = ui::ContentOrigin;
    const std::vector<std::tuple<const char*, const char*, Origin>> rows {
        { "Sine", "Single Cycle", Origin::BuiltIn },      { "Sawtooth", "Single Cycle", Origin::BuiltIn },
        { "Square", "Single Cycle", Origin::BuiltIn },    { "Triangle", "Single Cycle", Origin::BuiltIn },
        { "Pulse", "Single Cycle", Origin::BuiltIn },     { "Basic Saw", "Basics", Origin::Factory },
        { "Digital", "Digital", Origin::Factory },        { "Digi Wow", "Digital", Origin::Factory },
        { "Formant", "Vocal", Origin::Factory },          { "Harmonic Back and Forth", "Additive", Origin::Factory },
        { "Noise", "Glitch", Origin::Factory },           { "Beauty in the Bell", "Acoustic", Origin::Factory },
        { "Analog Drift", "Analog", Origin::Factory },    { "FM Bell", "FM", Origin::Factory },
        { "Equator Classic", "Equator1", Origin::Factory }
    };
    std::vector<ui::WavetableSlot> slots;
    for (const auto& [name, category, origin] : rows)
    {
        ui::WavetableSlot slot;
        slot.name = name;
        for (const auto& old : structure.wavetableSlots)
            if (old.name == slot.name)
                slot.preview = old.preview;
        slot.item.category = category;
        slot.item.origin = origin;
        if (origin == Origin::Factory)
            slot.item.path = "C:\\Users\\Public\\Documents\\ROLI\\Equator2\\Factory Library\\Wavetables\\" + slot.name + ".wav";
        slots.push_back(std::move(slot));
    }
    structure.wavetableSlots = std::move(slots);
    structure.userWavetableFolder = "C:\\Users\\Public\\Documents\\ROLI\\Equator2\\User Library\\Wavetables";
    return structure;
}

// The onboarding fixture of mock 00. The Soundpacks row comes first, as in the app.
ui::OnboardingViewModel onboardingFixture(bool busy)
{
    ui::OnboardingViewModel model;
    model.exeTarget = { "ROLI Studio Player.exe", "C:\\Program Files\\ROLI\\ROLI Studio Player\\", "1.4.1",
                        ui::TargetState::Original, "a1b2c3d4", ui::BackupState::None };
    model.vst3Target = { "ROLI Studio Player.vst3", "C:\\Program Files\\Common Files\\VST3\\", "1.4.1",
                         busy ? ui::TargetState::Busy : ui::TargetState::Original, "e5f6a7b8", ui::BackupState::None };
    model.folders = { { { "Soundpacks", "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks", ui::FolderState::Missing, false },
                        { "Equator2 presets", "C:\\Users\\you\\Documents\\ROLI\\Equator2\\Presets", ui::FolderState::Ready,
                          true } } };
    return model;
}
} // namespace

TEST_CASE("Onboarding pages match the committed snapshots at normal and narrow widths")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto width : { normalWidth, narrowWidth })
    {
        for (const auto busy : { false, true })
        {
            ui::AppShell shell;
            ui::OnboardingView view;
            view.setViewModel(onboardingFixture(busy));
            shell.setPage(&view, ui::OnboardingView::pageName);
            // The mock window is 1536 x 1024 at 1.5x. The page keeps that height at both widths.
            shell.setSize(width, 683);
            const auto name = juce::String(busy ? "page-onboarding-busy-" : "page-onboarding-") + juce::String(width);
            checkSnapshot(shell, name, update);
            shell.setPage(nullptr, {});
        }
    }
}

TEST_CASE("Gallery sections match the committed snapshots at normal and narrow widths")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& entry : gallery::gallerySections())
    {
        for (const auto width : { normalWidth, narrowWidth })
        {
            ui::AppShell shell;
            auto section = entry.create();
            shell.setPage(section.get(), "COMPONENT GALLERY");
            shell.setSize(width, ui::tokens::size::topBarHeight + section->heightForWidth(width));
            checkSnapshot(shell, juce::String(entry.name) + "-" + juce::String(width), update);
        }
    }
}

TEST_CASE("The value and selector menu sections match the committed snapshots at the canvas width and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    // Slice J compares these sections with mocks 05 and 12. They render at the canvas width and at the 75% scale.
    for (const auto* name : { "values", "selector-menus" })
    {
        const auto& sections = gallery::gallerySections();
        const auto entry = std::find_if(sections.begin(), sections.end(),
                                        [name](const auto& section) { return juce::String(section.name) == name; });
        REQUIRE(entry != sections.end());

        for (const auto& [suffix, scale] : canvasScales)
        {
            ui::AppShell shell;
            auto section = entry->create();
            shell.setPage(section.get(), "COMPONENT GALLERY");
            const auto width = ui::tokens::canvas::width;
            shell.setSize(width, shell.topBarHeight(width) + section->heightForWidth(width));
            checkSnapshot(shell, juce::String(name) + "-" + suffix, update, static_cast<float>(scale));
            shell.setPage(nullptr, {});
        }
    }
}

TEST_CASE("Editor pages match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    for (const auto& [suffix, scale] : canvasScales)
    {
        ui::SynthPage synth;
        gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
        ui::RoutingPage routing;
        gallery::editor::applyRoutingFixture(routing);
        ui::EffectsPage effects;
        ui::EffectsPage loadedEffects;
        loadedEffects.setModel({ gallery::editor::effectsLoadedValues(), true });
        ui::LowerWorkspace lower;
        const auto width = juce::roundToInt(ui::tokens::canvas::width * scale);
        const auto height = juce::roundToInt(ui::tokens::canvas::height * scale);

        const std::vector<std::tuple<const char*, ui::EditorTab, juce::Component*>> pages {
            { "page-synth", ui::EditorTab::Synth, &synth },
            { "page-routing", ui::EditorTab::Routing, &routing },
            { "page-effects", ui::EditorTab::Effects, &effects },
            { "page-effects-loaded", ui::EditorTab::Effects, &loadedEffects },
        };

        for (const auto& [name, tab, page] : pages)
        {
            ui::AppShell shell;
            shell.setFixedCanvas(true);
            shell.setNavigationVisible(true);
            // The mocks show the Ready state.
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(tab);
            shell.setPage(page, ui::editorTabName(tab), &lower);
            shell.setSize(width, height);
            checkSnapshot(shell, juce::String(name) + "-" + suffix, update);
            shell.setPage(nullptr, {});
        }

        {
            // The SELECT EFFECT TYPE panel of the selected Bitcrusher slot, over the lanes, as in mock 86.
            ui::EffectsPage typePanel;
            typePanel.setModel({ gallery::editor::effectsLoadedValues(), true, true });
            ui::AppShell shell;
            shell.setFixedCanvas(true);
            shell.setNavigationVisible(true);
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(ui::EditorTab::Effects);
            shell.setPage(&typePanel, "EFFECTS", &lower);
            shell.setSize(width, height);
            typePanel.inspectorType().showMenu();
            REQUIRE(typePanel.inspectorType().openMenu() != nullptr);
            checkSnapshot(shell, juce::String("effect-type-panel-") + suffix, update);
            shell.setPage(nullptr, {});
        }

        // The other SYNTH states: the Noise and Sampler sources of mock 13 and the analyzer of mock 59.
        for (const auto& fixture : gallery::editor::synthFixtures())
        {
            if (fixture.state == gallery::editor::SynthState::ExpandedWavetable)
                continue;

            ui::SynthPage state;
            gallery::editor::applySynthFixture(state, fixture.state);
            ui::AppShell shell;
            shell.setFixedCanvas(true);
            shell.setNavigationVisible(true);
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(ui::EditorTab::Synth);
            shell.setPage(&state, "SYNTH", &lower);
            shell.setSize(width, height);
            checkSnapshot(shell, juce::String(fixture.name) + "-" + suffix, update);
            shell.setPage(nullptr, {});
        }

        // GLOBAL is a modal panel over the EFFECTS page, as in the mock.
        ui::AppShell shell;
        ui::GlobalPanel global;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setSelectedTab(ui::EditorTab::Effects);
        shell.setUnsaved(true);
        shell.setPage(&effects, "EFFECTS", &lower);
        shell.setSize(width, height);
        shell.showModal(&global, &shell.globalButton());
        checkSnapshot(shell, juce::String("page-global-") + suffix, update);
        // In a mono voice mode, the voice count goes away and the portamento controls are available.
        global.setModel({ { { "Voice Mode", 1.0 } }, true });
        checkSnapshot(shell, juce::String("page-global-mono-") + suffix, update);
        shell.closeModal();

        // The unsaved dialog opens over the editor page that has edits, as in mock 08.
        ui::UnsavedDialog unsavedDialog;
        shell.setSelectedTab(ui::EditorTab::Synth);
        shell.setPage(&synth, "SYNTH", &lower);
        shell.showModal(&unsavedDialog, &shell.newButton());
        checkSnapshot(shell, juce::String("preset-unsaved-") + suffix, update);
        shell.closeModal();
        shell.setPage(nullptr, {});

        // The content browser of Source 1 over the SYNTH page, as in mock 25.
        {
            ui::SynthPage browserPage;
            gallery::editor::applySynthFixture(browserPage, gallery::editor::SynthState::ExpandedWavetable);
            auto browserModel = browserPage.model();
            browserModel.structure = contentBrowserStructure(browserModel.structure);
            browserPage.setModel(std::move(browserModel));
            ui::AppShell browserShell;
            browserShell.setFixedCanvas(true);
            browserShell.setNavigationVisible(true);
            browserShell.setHostStatus(readyStatus);
            browserShell.setSelectedTab(ui::EditorTab::Synth);
            browserShell.setPage(&browserPage, "SYNTH", &lower);
            browserShell.setSize(width, height);
            browserPage.source(0).openContentBrowser();
            REQUIRE(browserPage.source(0).contentBrowser() != nullptr);
            checkSnapshot(browserShell, juce::String("content-browser-") + suffix, update);
            browserShell.setPage(nullptr, {});
        }

        // The modulation pop-up of Source 1 Pan with one connection and the empty add row, over the SYNTH page.
        ui::AppShell popupShell;
        ui::ModulationPopup popup;
        ui::ModulationPopupModel popupModel;
        popupModel.target = "Source 1 Pan";
        popupModel.rows.push_back({ "LFO 1", ui::ModulationSourceId { ui::ModulatorKind::Lfo, 0 }, 50.0 });
        popup.setModel(popupModel);
        popupShell.setFixedCanvas(true);
        popupShell.setNavigationVisible(true);
        popupShell.setHostStatus(readyStatus);
        popupShell.setSelectedTab(ui::EditorTab::Synth);
        popupShell.setPage(&synth, "SYNTH", &lower);
        popupShell.setSize(width, height);
        popupShell.showModal(&popup, nullptr);
        checkSnapshot(popupShell, juce::String("modulation-popup-") + suffix, update);
        popupShell.closeModal();

        // The pop-up of the Press gesture with five connections. The open transfer function editor makes the rows scroll.
        ui::ModulationPopupModel sourcePopupModel;
        sourcePopupModel.target = "workspace.expression.dot.3";
        sourcePopupModel.source = ui::ModulationSourceId { ui::ModulatorKind::Expression, 3, 0 };
        const std::array<std::pair<juce::String, juce::String>, 5> pressTargets { {
            { "Amp Envelope", "Attack" },
            { "Amp Envelope", "Sustain" },
            { "Amp Envelope", "Release" },
            { "Amp Envelope", "Level" },
            { "Filter 1", "Cutoff" },
        } };
        const std::array<double, 5> pressAmounts { -30.0, 25.0, 40.0, 60.0, 55.0 };
        for (std::size_t index = 0; index < pressTargets.size(); ++index)
        {
            const auto& [group, name] = pressTargets[index];
            sourcePopupModel.destinations.push_back({ group, name, group + " " + name });
            ui::ModulationPopupRow sourceRow;
            sourceRow.source = "Press 1";
            sourceRow.id = *sourcePopupModel.source;
            sourceRow.amount = pressAmounts[index];
            sourceRow.destination = group + " " + name;
            sourceRow.destinationText = group + " - " + name;
            sourceRow.curve = { { 0.0, 0.0 }, { 0.45, 0.25 }, { 1.0, 1.0 } };
            sourcePopupModel.rows.push_back(std::move(sourceRow));
        }
        sourcePopupModel.destinations.push_back(
            { "Filter 1", "Resonance", "Filter 1 Resonance", false, "The app cannot add a connection to this setting." });
        popup.setModel(std::move(sourcePopupModel));
        popupShell.showModal(&popup, nullptr);
        popup.editButton(0).onClick();
        checkSnapshot(popupShell, juce::String("modulation-source-popup-") + suffix, update);
        popupShell.closeModal();
        popupShell.setPage(nullptr, {});

        // The preset browser replaces the top panel and the lower workspace, as in mocks 08 and 43 to 46.
        for (const auto& state : gallery::editor::presetBrowserStates())
        {
            ui::PresetBrowserPage browser;
            browser.setModel(state.model);
            if (!state.playlist.empty())
                browser.openPlaylist(state.playlist);
            browser.showView(state.view);
            // The preset banner makes the canvas taller, so the snapshot grows by the scaled banner height.
            const auto banner = state.document.bannerText.isEmpty() ? 0 : ui::tokens::canvas::presetBanner.height;
            if (banner > 0)
                shell.setDocument(state.document);
            shell.setSize(width, juce::roundToInt((ui::tokens::canvas::height + banner) * scale));
            shell.setPage(&browser, "PRESETS", nullptr);
            checkSnapshot(shell, juce::String("page-preset-") + state.name + "-" + suffix, update);
            shell.setPage(nullptr, {});
            if (banner > 0)
            {
                shell.setDocument({});
                shell.setUnsaved(true);
            }
        }
        shell.setSize(width, height);

        // SAVE AS opens over the editor page from the top bar, as in mock 08.
        for (const auto& state : gallery::editor::saveAsStates())
        {
            ui::SaveAsPanel saveAs;
            saveAs.setModel(state.model);
            shell.setSelectedTab(ui::EditorTab::Synth);
            shell.setPage(&synth, "SYNTH", &lower);
            shell.showModal(&saveAs, &shell.saveAsButton());
            checkSnapshot(shell, juce::String(state.name) + "-" + suffix, update);
            shell.closeModal();
            shell.setPage(nullptr, {});
        }
    }
}

// The local source of mock 30 after a WAV import: a decaying lead phrase and two cached sources.
ui::PrismPanelModel prismFixture(ui::PrismImportState state)
{
    ui::PrismPanelModel model;
    model.state = state;
    model.sourceId = "a1";
    model.sourceName = "Midnight Arpeggio.wav";
    model.sourceDetail = "0:48, 44.1 kHz, stereo";
    model.durationSeconds = 48.0;
    for (int index = 0; index < 1024; ++index)
    {
        const auto phase = static_cast<double>(index % 128) / 128.0;
        const auto level = static_cast<float>((0.2 + 0.7 * std::exp(-4.0 * phase)) * (0.75 + 0.25 * std::sin(index * 0.37)));
        model.waveform.push_back({ -level * 0.9f, level });
    }
    model.recent = { { "a1", "Midnight Arpeggio.wav", "0:48, 44.1 kHz, stereo, cached" },
                     { "b2", "Glass Choir demo.wav", "0:12, 48.0 kHz, mono, cached" },
                     { "c3", "Retrowave Lead Study.wav", "2:31, 44.1 kHz, stereo, cached" } };
    if (state == ui::PrismImportState::Importing)
        model.activity = "Importing Night Drive stem.wav";
    if (state == ui::PrismImportState::Failed)
        model.error = "The local source must be a WAV file.";
    return model;
}

TEST_CASE("The SYNTH page shows a live trace for each source on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    ui::SynthPage synth;
    gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
    auto model = synth.model();
    model.values["Source 2 Enabled"] = 1.0;
    synth.setModel(model);
    // A sine in Source 1 and a saw in Source 2, as the trace of each source shows them during a note.
    std::array<std::vector<ui::GraphPoint>, 6> traces;
    for (int point = 0; point <= 128; ++point)
    {
        const auto x = point / 128.0;
        const auto cycles = 2.0 * x;
        traces[0].push_back({ x, 0.5 + 0.42 * std::sin(2.0 * juce::MathConstants<double>::pi * cycles) });
        traces[1].push_back({ x, 0.5 + 0.42 * (2.0 * (cycles - std::floor(cycles)) - 1.0) });
    }
    synth.setLiveSources(traces);
    ui::LowerWorkspace lower;
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
    shell.setSelectedTab(ui::EditorTab::Synth);
    shell.setPage(&synth, "SYNTH", &lower);
    shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
    checkSnapshot(shell, "page-synth-live-sources-canvas", update);
    shell.setPage(nullptr, {});
}

TEST_CASE("MuScriptor first use and note model settings match the committed snapshots")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    for (const auto width : { normalWidth, narrowWidth })
    {
        ui::PrismPanel prism;
        ui::PrismPanelModel model;
        model.needsHuggingFaceToken = true;
        model.youtube.state = ui::PrismYouTubeState::Ready;
        prism.setModel(model);
        ui::AppShell shell;
        shell.setNavigationVisible(true);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(width, ui::tokens::canvas::height);
        checkSnapshot(shell, "prism-token-needed-" + juce::String(width), update);
        shell.setPage(nullptr, {});
    }
    for (const auto& [suffix, scale] : canvasScales)
    {
        ui::PrismPanel prism;
        ui::AudioMidiSettings settings;
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(juce::roundToInt(ui::tokens::canvas::width * scale),
                      juce::roundToInt(ui::tokens::canvas::height * scale));
        shell.showModal(&settings, &shell.menuButton());
        settings.showPrismSettings();
        checkSnapshot(shell, juce::String("dialog-prism-token-") + suffix, update);
        auto& selector = dynamic_cast<ui::ComboBox&>(*settings.controls().front());
        selector.showMenu();
        REQUIRE(selector.openMenu() != nullptr);
        checkSnapshot(shell, juce::String("dialog-prism-note-model-") + suffix, update);
        selector.openMenu()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        shell.closeModal();
        shell.setPage(nullptr, {});
    }
}

TEST_CASE("The PRISM local source panel matches the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };
    const std::array<std::pair<const char*, ui::PrismImportState>, 3> states { {
        { "prism-local-ready", ui::PrismImportState::Idle },
        { "prism-local-importing", ui::PrismImportState::Importing },
        { "prism-local-error", ui::PrismImportState::Failed },
    } };

    for (const auto& [suffix, scale] : canvasScales)
    {
        for (const auto& [name, state] : states)
        {
            // The import states are smaller changes, so they render only on the full canvas.
            if (state != ui::PrismImportState::Idle && scale != 1.0)
                continue;
            ui::PrismPanel prism;
            prism.setModel(prismFixture(state));
            ui::AppShell shell;
            shell.setFixedCanvas(true);
            shell.setNavigationVisible(true);
            shell.setHostStatus(readyStatus);
            shell.setPrismCallback([] {});
            shell.setSelectedTab(ui::EditorTab::Prism);
            shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
            shell.setSize(juce::roundToInt(ui::tokens::canvas::width * scale),
                          juce::roundToInt(ui::tokens::canvas::height * scale));
            checkSnapshot(shell, juce::String(name) + "-" + suffix, update);
            shell.setPage(nullptr, {});
        }
    }

    // The PRISM page is a workflow surface. The flow shell shows it in two columns at 1024 px and in one at 600 px.
    for (const auto width : { normalWidth, narrowWidth })
    {
        ui::PrismPanel prism;
        prism.setModel(prismFixture(ui::PrismImportState::Idle));
        ui::AppShell shell;
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(width, ui::tokens::canvas::height);
        checkSnapshot(shell, "prism-local-ready-" + juce::String(width), update);
        shell.setPage(nullptr, {});
    }
}
// The YouTube flow of PRISM: the search before the first tool download, the results, and the imported recording.
TEST_CASE("The PRISM YouTube states match the committed snapshots on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    auto firstUse = prismFixture(ui::PrismImportState::Idle);
    firstUse.sourceId.clear();
    firstUse.youtube.state = ui::PrismYouTubeState::Ready;

    auto results = prismFixture(ui::PrismImportState::Idle);
    results.sourceId.clear();
    results.youtube.state = ui::PrismYouTubeState::Ready;
    results.youtube.toolsReady = true;
    results.youtube.query = "night drive neon coast";
    results.youtube.results = { { "AbCdEf123_-", "Neon Coast - Night Drive (Official Audio)", "Neon Coast, 3:58", "YouTube Music" },
                                { "ZyXwVu987_-", "Night Drive (Live Session)", "Neon Coast, 4:41", "YouTube" },
                                { "QwErTy456_-", "Night Drive Synth Cover", "Patch Notes, 3:12", "YouTube" },
                                { "AsDfGh789_-", "Night Drive", "Neon Coast - Topic, 3:58", "YouTube Music" },
                                { "ZxCvBn012_-", "Night Drive (Extended Mix)", "Neon Coast, 6:02", "YouTube Music" },
                                { "PoIuYt345_-", "How the Night Drive lead was made", "Synth Lab, 9:15", "YouTube" } };
    results.youtube.selectedId = "AbCdEf123_-";
    // Stand-in stills: a night gradient with a warm band, so each row shows a different 16:9 image. The last row has
    // no image yet, so the snapshot also shows the empty well of a thumbnail that is still loading.
    for (std::size_t index = 0; index + 1 < results.youtube.results.size(); ++index)
    {
        juce::Image still(juce::Image::RGB, 128, 72, true, juce::SoftwareImageType());
        juce::Graphics graphics(still);
        const auto hue = 0.6f + 0.07f * static_cast<float>(index);
        graphics.setGradientFill(juce::ColourGradient(juce::Colour::fromHSV(hue, 0.55f, 0.22f, 1.0f), 0.0f, 0.0f,
                                                      juce::Colour::fromHSV(hue + 0.35f, 0.7f, 0.85f, 1.0f), 128.0f,
                                                      72.0f, false));
        graphics.fillAll();
        graphics.setColour(juce::Colour::fromHSV(0.08f, 0.8f, 0.95f, 0.85f));
        graphics.fillEllipse(70.0f - 8.0f * static_cast<float>(index), 18.0f, 28.0f, 28.0f);
        results.youtube.results[index].thumbnail = still;
    }

    auto imported = prismFixture(ui::PrismImportState::Idle);
    imported.youtube.state = ui::PrismYouTubeState::Ready;
    imported.youtube.toolsReady = true;
    imported.youtube.query = "night drive neon coast";
    imported.sourceId = "y1";
    imported.sourceName = "Neon Coast - Night Drive (Official Audio)";
    imported.sourceDetail = "3:58, 48.0 kHz, stereo";
    imported.durationSeconds = 238.0;
    imported.recent.insert(imported.recent.begin(), { "y1", imported.sourceName, "3:58, 48.0 kHz, stereo, cached" });
    // YouTube refused the import without a sign-in. The sign-in line asks for one with the primary button.
    auto signInNeeded = results;
    signInNeeded.state = ui::PrismImportState::Failed;
    signInNeeded.error = "YouTube asks for a sign-in. Sign in to YouTube, then import again.";
    signInNeeded.youtube.account = ui::PrismYouTubeAccountState::SignedOut;
    signInNeeded.youtube.signInNeeded = true;
    auto signedIn = results;
    signedIn.youtube.account = ui::PrismYouTubeAccountState::SignedIn;
    const std::array<std::pair<const char*, const ui::PrismPanelModel*>, 5> states { {
        { "prism-youtube-first-use", &firstUse },
        { "prism-youtube-results", &results },
        { "prism-youtube-imported", &imported },
        { "prism-youtube-sign-in-needed", &signInNeeded },
        { "prism-youtube-signed-in", &signedIn },
    } };
    for (const auto& [name, model] : states)
    {
        ui::PrismPanel prism;
        prism.setModel(*model);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
        checkSnapshot(shell, juce::String(name) + "-canvas", update);
        shell.setPage(nullptr, {});
    }

    // The sign-in page. A stand-in well takes the place of the WebView2 view, which the gallery cannot draw.
    struct BrowserStandIn final : juce::Component
    {
        void paint(juce::Graphics& graphics) override { graphics.fillAll(ui::colour(ui::tokens::colour::controlWell)); }
    };
    BrowserStandIn browser;
    ui::YouTubeSignInPage page;
    page.setBrowser(&browser);
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setHostStatus(readyStatus);
    shell.setPrismCallback([] {});
    shell.setSelectedTab(ui::EditorTab::Prism);
    shell.setPage(&page, ui::editorTabName(ui::EditorTab::Prism));
    shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
    checkSnapshot(shell, "prism-youtube-sign-in-page-canvas", update);
    shell.setPage(nullptr, {});
    page.setBrowser(nullptr);
}

// One marked clip: separation runs with Cancel, then the six cached stems show with Other selected. Other then
// shows its detected notes, Bass shows the warning for a stem with no notes, and a cancelled analysis shows its caption.
// Two states show the automatic choice of Other. The last six states show the match of the notes of Other.
TEST_CASE("The PRISM clip and stem states match the committed snapshots on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    auto separating = prismFixture(ui::PrismImportState::Importing);
    separating.sampleRate = 44100.0;
    separating.frameCount = 48 * 44100;
    separating.clipStart = 12 * 44100;
    separating.clipEnd = separating.clipStart + 79380;
    separating.activity = "Separating 0:12.0 to 0:13.8";
    separating.activityDetail = "The first separation downloads a 136 MB model.";

    auto stems = separating;
    stems.state = ui::PrismImportState::Idle;
    stems.activity.clear();
    stems.activityDetail.clear();
    for (const auto* name : { "Drums", "Bass", "Other", "Vocals", "Guitar", "Piano" })
        stems.stems.push_back({ juce::String(name).toLowerCase(), name });
    stems.selectedStem = "other";
    stems.noteModel = "MuScriptor Large";

    // The user selected Other, and MuScriptor Large looks for its notes.
    auto notesRunning = stems;
    notesRunning.state = ui::PrismImportState::Importing;
    notesRunning.activity = "Finding notes in OTHER with MuScriptor Large";
    notesRunning.activityDetail = "The first use of MuScriptor Large downloads 5.47 GB and the CPU runtime.";
    notesRunning.notesState = ui::PrismNotesState::Running;

    auto notes = stems;
    notes.notesState = ui::PrismNotesState::Ready;
    notes.notes = { { 69, 440.2, 12.05, 12.62 }, { 76, 659.1, 12.31, 12.88 }, { 72, 523.4, 12.70, 13.74 } };

    auto noNotes = stems;
    noNotes.selectedStem = "bass";
    noNotes.notesState = ui::PrismNotesState::Ready;

    auto stopped = stems;
    stopped.notesState = ui::PrismNotesState::Stopped;

    // The match of the notes of Other: a better candidate, a factory candidate with no better edit, Filter 1 off, and a
    // preset edit.
    auto matched = notes;
    matched.match = { ui::PrismMatchState::Improved, 48, 96, "Filter 1 Cutoff", "105 Hz", "1.5 kHz" };
    matched.match.changes = { { "Filter 1 Cutoff", "Filter 1 Cutoff", "105 Hz", "1.5 kHz",
                                "More highs bring the sound closer to the reference.", true } };

    // The same candidate with Save As, and after a save to My presets.
    auto saveable = matched;
    saveable.match.canSave = true;
    auto saved = saveable;
    saved.match.savedName = "Night Keys PRISM";

    // The same candidate with Load Candidate beside Save As, and after it opened in the editor with Discard.
    auto openable = saveable;
    openable.match.canOpen = true;
    auto opened = matched;
    opened.match.state = ui::PrismMatchState::Opened;

    // The same candidate with A/B and the note actions from A4 ready, while the candidate plays, and during +5th.
    auto audition = saveable;
    audition.match.canPlay = true;
    audition.match.rootNote = 69;
    auto playing = audition;
    playing.match.playing = ui::PrismAuditionState::Candidate;
    playing.match.loop = true;
    auto note = audition;
    note.match.playing = ui::PrismAuditionState::Note;
    note.match.playingOffset = 7;

    // A candidate that changes Filter 1 Cutoff and Amp Envelope Release shows one line for each control.
    auto release = audition;
    release.match.afterScore = 100;
    release.match.after = "1.1 kHz";
    release.match.changes = { { "Filter 1 Cutoff", "Filter 1 Cutoff", "105 Hz", "1.1 kHz",
                                "More highs bring the sound closer to the reference.", true },
                              { "Amp Envelope Release", "Amp Envelope Release", "8 ms", "0.39 s",
                                "A longer release matches the sound after the notes end.", false } };

    auto unchanged = notes;
    unchanged.match = { ui::PrismMatchState::NoImprovement, 48, 48, "Filter 1 Cutoff", "1.0 kHz", "1.0 kHz" };
    unchanged.match.hasCandidate = true;
    unchanged.match.canSave = true;
    unchanged.match.canOpen = true;
    unchanged.match.canPlay = true;
    unchanged.match.rootNote = 69;

    auto stale = notes;
    stale.match.state = ui::PrismMatchState::Stale;

    auto filterOff = notes;
    filterOff.match = { ui::PrismMatchState::FieldOff, 0, 0, "Filter 1 Cutoff", "1.0 kHz", "1.0 kHz", "Filter 1" };

    const std::array<std::pair<const char*, const ui::PrismPanelModel*>, 18> states { {
        { "prism-clip-separating", &separating },
        { "prism-clip-stems", &stems },
        { "prism-notes-running", &notesRunning },
        { "prism-notes", &notes },
        { "prism-no-notes", &noNotes },
        { "prism-notes-stopped", &stopped },
        { "prism-match", &matched },
        { "prism-match-none", &unchanged },
        { "prism-match-filter-off", &filterOff },
        { "prism-match-stale", &stale },
        { "prism-match-save", &saveable },
        { "prism-match-saved", &saved },
        { "prism-match-open", &openable },
        { "prism-match-opened", &opened },
        { "prism-match-audition", &audition },
        { "prism-match-playing", &playing },
        { "prism-match-note", &note },
        { "prism-match-release", &release },
    } };
    for (const auto& [name, model] : states)
    {
        ui::PrismPanel prism;
        prism.setModel(*model);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
        checkSnapshot(shell, juce::String(name) + "-canvas", update);
        shell.setPage(nullptr, {});
    }
}

// The SEPARATOR row below the clip chips with DeFormer selected and its 12 stems with Keys selected.
ui::PrismPanelModel separatorFixture()
{
    auto separator = prismFixture(ui::PrismImportState::Idle);
    separator.sampleRate = 44100.0;
    separator.frameCount = 48 * 44100;
    separator.clips = { { 12 * 44100, 12 * 44100 + 79380 } };
    separator.clipStart = separator.clips[0].start;
    separator.clipEnd = separator.clips[0].end;
    separator.canChooseSeparator = true;
    separator.separator = "deformer";
    separator.stems = { { "drums", "Drums" }, { "bass", "Bass" }, { "vocals", "Vocals" }, { "piano", "Piano" },
                        { "ac_guitar", "Acoustic guitar" }, { "el_guitar", "Electric guitar" }, { "wind", "Wind" },
                        { "pitched_perc", "Pitched percussion" }, { "keys", "Keys" }, { "sitar", "Sitar" },
                        { "fx", "Effects" }, { "strings", "Strings" } };
    separator.selectedStem = "keys";
    separator.canChooseNoteModel = true;
    separator.noteModelSize = "large";
    return separator;
}

// The separator fixture. The second state shows the first DeFormer download with its progress below the activity row.
TEST_CASE("The PRISM separator states match the committed snapshots on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    const auto separator = separatorFixture();
    auto downloading = separator;
    downloading.state = ui::PrismImportState::Importing;
    downloading.stems.clear();
    downloading.selectedStem.clear();
    downloading.activity = "Downloading DeFormer";
    downloading.activityDetail = "The first use downloads about 330 MB.";
    downloading.activityProgress = 0.4;
    downloading.activityElapsed = "0:12 elapsed";

    const std::array<std::pair<const char*, const ui::PrismPanelModel*>, 2> states { {
        { "prism-separator", &separator },
        { "prism-separator-download", &downloading },
    } };
    for (const auto& [name, model] : states)
    {
        ui::PrismPanel prism;
        prism.setModel(*model);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
        checkSnapshot(shell, juce::String(name) + "-canvas", update);
        shell.setPage(nullptr, {});
    }
}

// The MATCH MODE row of mock 82 with From scratch selected, on the full canvas and at the normal and narrow widths.
TEST_CASE("The PRISM match mode row matches the committed snapshots on the full canvas and at both widths")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };
    auto model = separatorFixture();
    model.canChooseMatchMode = true;
    model.matchMode = "scratch";
    model.noteModelSize = "medium";
    model.noteModel = "MuScriptor Medium";
    model.canStartMatch = true;
    model.listen.canPlay = true;
    model.listen.canPlayStem = true;
    model.notesState = ui::PrismNotesState::Ready;
    model.notes = { { 69, 440.0, 12.1, 12.9 }, { 61, 277.18, 13.0, 13.7 } };

    for (const auto width : { 0, normalWidth, narrowWidth })
    {
        ui::PrismPanel prism;
        prism.setModel(model);
        ui::AppShell shell;
        shell.setFixedCanvas(width == 0);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(width == 0 ? ui::tokens::canvas::width : width, ui::tokens::canvas::height);
        const auto limit = prism.matchTimeLimit().getBounds();
        CHECK(prism.matchTimeLimit().isVisible());
        CHECK(limit.getWidth() == ui::tokens::canvas::prism::timeLimitWidth);
        CHECK(limit.getX() == prism.matchModeSelector().getX());
        CHECK(limit.getY() >= prism.matchModeCaption().getBottom());
        checkSnapshot(shell, "prism-match-mode-" + (width == 0 ? juce::String("canvas") : juce::String(width)), update);
        auto pending = model;
        pending.stems.clear();
        pending.selectedStem.clear();
        pending.pendingClips = 1;
        pending.listen.canPlayStem = false;
        pending.notesState = ui::PrismNotesState::None;
        pending.notes.clear();
        pending.canStartMatch = false;
        pending.state = ui::PrismImportState::Failed;
        pending.error = "Stem separation failed. DeFormer needs 18 GB of free memory, and this computer has "
                        "7 GB free. Close other apps or use HTDemucs.";
        prism.setModel(pending);
        const auto& banner = prism.errorBanner();
        const auto& start = prism.separateButton();
        REQUIRE(start.isVisible());
        CHECK(start.getButtonText() == "Separate stems");
        CHECK(banner.getTitle() == pending.error);
        CHECK(banner.getY() >= prism.matchModeCaption().getBottom());
        CHECK(banner.getHeight() > ui::MessageBanner::preferredHeight());
        CHECK(banner.getHeight() == banner.wrappedHeight(banner.getWidth()));
        CHECK(start.getY() >= banner.getBottom());
        CHECK(start.getHeight() == start.preferredHeight());
        CHECK(prism.getLocalBounds().contains(start.getBounds()));
        checkSnapshot(shell, "prism-memory-" + (width == 0 ? juce::String("canvas") : juce::String(width)), update);
        auto running = model;
        running.state = ui::PrismImportState::Importing;
        running.activity = "Matching active controls";
        running.activityDetail = "Solstice plays the notes offline. The editor preset does not change.";
        running.canStartMatch = false;
        running.activityElapsed = "0:33 elapsed";
        running.activeMatchRun = 42;
        running.activeMatchSeconds = 300;
        running.match.scores = { { 1, 0.4, 34, 34 }, { 5, 2.1, 53, 53 }, { 16, 6.5, 62, 62 },
                                 { 24, 9.8, 67, 67 }, { 32, 13.1, 58, 67 }, { 46, 18.9, 72, 72 },
                                 { 57, 23.4, 69, 72 }, { 67, 27.5, 76, 76 }, { 74, 30.3, 81, 81 },
                                 { 81, 33.2, 75, 81 } };
        running.matchMode = "both";
        running.canSwitchResult = true;
        running.resultMode = "scratch";
        running.canPlayReference = true;
        auto& map = running.match.search;
        map.generation = 8;
        map.explained = 0.682;
        map.xLabel = "PC 1";
        map.yLabel = "PC 2";
        map.controls = { "Amp Envelope Attack", "Amp Envelope Release", "Filter 1 Cutoff",
                         "Filter 1 Resonance", "Source 1 Level", "Source 1 Pan", "Source 2 Level" };
        map.heatmap = { { 0.35, 0.25, 0.21, 0.11, 0.86, 0.50, 0.11 },
                        { 0.22, 0.23, 0.36, 0.16, 0.78, 0.54, 0.24 },
                        { 0.14, 0.32, 0.41, 0.22, 0.71, 0.49, 0.35 },
                        { 0.19, 0.41, 0.56, 0.35, 0.69, 0.48, 0.32 },
                        { 0.09, 0.38, 0.62, 0.47, 0.65, 0.52, 0.42 },
                        { 0.05, 0.46, 0.83, 0.39, 0.61, 0.49, 0.55 },
                        { 0.07, 0.51, 0.75, 0.31, 0.65, 0.46, 0.53 },
                        { 0.03, 0.57, 0.71, 0.27, 0.72, 0.50, 0.61 } };
        map.trail = { { 0.08, 0.28 }, { 0.14, 0.42 }, { 0.22, 0.37 }, { 0.29, 0.54 },
                      { 0.38, 0.64 }, { 0.42, 0.58 }, { 0.51, 0.49 }, { 0.65, 0.55 } };
        map.center = map.trail.back();
        map.majorRadius = 0.25;
        map.minorRadius = 0.16;
        map.angleRadians = 0.68;
        map.previous = { { 0.24, 0.19, 0.46 }, { 0.35, 0.24, 0.51 }, { 0.36, 0.46, 0.34 }, { 0.40, 0.78, 0.39 },
                         { 0.50, 0.33, 0.41 }, { 0.53, 0.71, 0.31 }, { 0.57, 0.58, 0.38 }, { 0.61, 0.21, 0.42 },
                         { 0.65, 0.41, 0.36 }, { 0.71, 0.70, 0.43 } };
        map.samples = { { 0.43, 0.42, 0.40 }, { 0.50, 0.57, 0.42 }, { 0.68, 0.69, 0.23 }, { 0.55, 0.29, 0.44 },
                        { 0.61, 0.72, 0.35 }, { 0.63, 0.46, 0.34 }, { 0.73, 0.36, 0.39 }, { 0.78, 0.81, 0.37 },
                        { 0.88, 0.61, 0.45 }, { 0.76, 0.55, 0.33 } };
        for (auto* points : { &map.previous, &map.samples })
        {
            const auto generation = points == &map.samples ? map.generation : map.generation - 1;
            for (std::size_t i = 0; i < points->size(); ++i)
            {
                auto& point = (*points)[i];
                point.generation = generation;
                point.draw = i;
                point.render = (generation - 1) * points->size() + i + 2;
                point.values = map.heatmap[generation - 1];
                if (point.render != 74 && point.render != 67)
                {
                    point.values[2] = point.x;
                    point.values[3] = point.y;
                }
            }
        }
        map.best = map.samples[2];
        running.previews = { running.match.scores[8], running.match.scores[7], running.match.scores[9] };
        running.playingRender = 67;
        prism.setModel(running);
        auto& page = *prism.waveformView().getParentComponent();
        auto* first = page.findChildWithID("Play 1");
        auto* last = page.findChildWithID("Play 3");
        auto* stop = page.findChildWithID("Stop audio");
        REQUIRE(first != nullptr);
        REQUIRE(last != nullptr);
        REQUIRE(stop != nullptr);
        CHECK(first->isVisible());
        CHECK(prism.waveformView().getHeight() == ui::tokens::canvas::prism::waveformHeight);
        CHECK(first->getHeight() == ui::tokens::size::compactControlHeight);
        if (width != narrowWidth)
            CHECK(first->getX() > prism.matchTimeLimit().getRight());
        else
            CHECK(first->getBottom() <= prism.matchModeSelector().getY());
        CHECK(last->getRight() <= stop->getX());
        CHECK(prism.getLocalBounds().contains(stop->getBounds()));
        CHECK(first->getX() < last->getX());
        checkSnapshot(shell, "prism-match-live-" + (width == 0 ? juce::String("canvas") : juce::String(width)), update);
        running.matchPaused = true;
        running.activityElapsed.clear();
        running.state = ui::PrismImportState::Idle;
        running.match.timeLimitNotice = "Time limit reached. Select Continue +60 s to resume.";
        running.activity = "Time limit reached";
        running.match.state = ui::PrismMatchState::Improved;
        running.match.beforeScore = 34;
        running.match.afterScore = 81;
        running.match.scratch = true;
        running.match.hasCandidate = true;
        running.match.canOpen = true;
        running.match.canSave = true;
        running.match.canPlay = true;
        running.match.changes = { { "Filter 1 Cutoff", "Filter 1 Cutoff", "105 Hz", "1.5 kHz", "More highs.", true },
                                  { "Amp Envelope Release", "Amp Envelope Release", "8 ms", "0.39 s", "Longer fade.", false } };
        prism.setModel(running);
        auto* resume = page.findChildWithID("+60 s");
        auto* finish = page.findChildWithID("Stop and keep");
        REQUIRE(resume != nullptr);
        REQUIRE(finish != nullptr);
        CHECK(resume->getRight() <= finish->getX());
        CHECK(finish->getRight() <= prism.resultModeSelector().getX());
        CHECK(prism.playReferenceButton().getRight() <= first->getX());
        CHECK(prism.changeRow(0).getHeight() == ui::tokens::size::compactControlHeight);
        checkSnapshot(shell, "prism-match-paused-" + (width == 0 ? juce::String("canvas") : juce::String(width)), update);
        running.resultMode = "factory";
        running.match.scratch = false;
        running.match.factoryPreset = "Glass Horizon";
        running.playingRender = 74;
        prism.setModel(running);
        auto* toggle = dynamic_cast<ui::ActionButton*>(page.findChildWithID("prism.heatmap"));
        REQUIRE(toggle != nullptr);
        toggle->onClick();
        auto* viewport = prism.waveformView().findParentComponentOfClass<juce::Viewport>();
        REQUIRE(viewport != nullptr);
        viewport->setViewPosition(0, prism.resultModeSelector().getY() - ui::tokens::space::md);
        checkSnapshot(shell, "prism-match-heatmap-" + (width == 0 ? juce::String("canvas") : juce::String(width)), update);
        shell.setPage(nullptr, {});
    }
}

// The PRISM panel is closed. The job tray under the top bar shows a running separation with Cancel and the last
// result, and the top bar badge counts the running job. The second state shows a cancel and a failed result. The
// third state shows the progress of a download.
TEST_CASE("The PRISM job tray matches the committed snapshots on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    ui::PrismJobTrayModel running;
    running.current = ui::PrismJobRow { "7", "Finding notes in OTHER with MuScriptor Large",
                                        "The first use of MuScriptor Large downloads 5.47 GB and the CPU runtime.",
                                        ui::PrismJobState::Running, -1.0, "0:08 elapsed" };
    running.last = ui::PrismJobRow { "", "Importing Night Drive stem.wav", "Open PRISM to see the result.", ui::PrismJobState::Done };

    ui::PrismJobTrayModel cancelling;
    cancelling.current = ui::PrismJobRow { "9", "Matching active controls", "Solstice plays the notes offline.",
                                           ui::PrismJobState::Cancelling };
    cancelling.last = ui::PrismJobRow { "", "Finding notes in OTHER with MuScriptor Large",
                                        "The note model did not download. Make sure that you are online, then select the stem again.",
                                        ui::PrismJobState::Failed };

    // The first DeFormer download shows its progress below the row.
    ui::PrismJobTrayModel progress;
    progress.current = ui::PrismJobRow { "11", "Downloading DeFormer", "The first use downloads about 330 MB.",
                                         ui::PrismJobState::Running };
    progress.current->progress = 0.4;
    progress.current->elapsed = "0:12 elapsed";

    const std::array<std::pair<const char*, const ui::PrismJobTrayModel*>, 3> states { {
        { "prism-job-tray", &running },
        { "prism-job-tray-cancelling", &cancelling },
        { "prism-job-tray-progress", &progress },
    } };
    for (const auto& [name, model] : states)
    {
        ui::SynthPage synth;
        gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
        ui::LowerWorkspace lower;
        ui::PrismJobTray tray;
        tray.setModel(*model);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Synth);
        shell.setPage(&synth, "SYNTH", &lower);
        shell.setPrismJobCount(1);
        shell.setJobTray(&tray);
        shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
        checkSnapshot(shell, juce::String(name) + "-canvas", update);
        shell.setJobTray(nullptr);
        shell.setPage(nullptr, {});
    }
}

// An open PRISM candidate on SYNTH. Filter 1 Cutoff and Amp Envelope Release show the PRISM diamond, and Filter 1
// Resonance shows the pin of a value that the user set.
TEST_CASE("The PRISM change markers match the committed snapshot on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    const auto mark = [](ui::ControlValues& values, const char* id, ui::PrismMark state, const char* reason)
    {
        const auto* spec = ui::findControl(id);
        REQUIRE(spec != nullptr);
        auto field = ui::fieldValue(values, *spec);
        field.prism = state;
        field.prismReason = reason;
        values[juce::String(id)] = field;
    };
    ui::SynthPage synth;
    gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
    auto marked = synth.model();
    mark(marked.values, "Filter 1 Cutoff", ui::PrismMark::Changed,
         "PRISM changed this from 105 Hz to 1.1 kHz. More highs bring the sound closer to the reference.");
    mark(marked.values, "Filter 1 Resonance", ui::PrismMark::Pinned, "You set this. PRISM keeps it.");
    synth.setModel(marked);
    ui::LowerWorkspace lower;
    auto workspace = lower.model();
    mark(workspace.values, "Amp Envelope Release", ui::PrismMark::Changed,
         "PRISM changed this from 8 ms to 0.39 s. A longer release matches the sound after the notes end.");
    lower.setModel(workspace);
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setHostStatus(readyStatus);
    shell.setPrismCallback([] {});
    shell.setSelectedTab(ui::EditorTab::Synth);
    shell.setPage(&synth, "SYNTH", &lower);
    shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
    checkSnapshot(shell, "prism-markers-canvas", update);
    shell.setPage(nullptr, {});
}
// After a restart, the job tray shows a separation that stopped when Solstice closed. No job runs, so the top bar
// has no badge. The row of a version 1 record has only its close button, and a version 2 row adds Retry.
TEST_CASE("The PRISM interrupted job tray matches the committed snapshot on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    ui::PrismJobTrayModel model;
    model.interrupted = ui::PrismJobRow { "separation-1-1-1.job", "Separating a clip",
                                          "Solstice closed before this job ended.",
                                          ui::PrismJobState::Interrupted };
    ui::SynthPage synth;
    gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
    ui::LowerWorkspace lower;
    ui::PrismJobTray tray;
    tray.setModel(model);
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setHostStatus(readyStatus);
    shell.setPrismCallback([] {});
    shell.setSelectedTab(ui::EditorTab::Synth);
    shell.setPage(&synth, "SYNTH", &lower);
    shell.setPrismJobCount(0);
    shell.setJobTray(&tray);
    shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
    checkSnapshot(shell, "prism-job-tray-interrupted-canvas", update);

    // A version 2 record keeps its clip, so the row also shows Retry beside its close button.
    model.interruptedRetry = true;
    tray.setModel(model);
    checkSnapshot(shell, "prism-job-tray-interrupted-retry-canvas", update);
    shell.setJobTray(nullptr);
    shell.setPage(nullptr, {});
}

// Two clips of one source. Clip 2 is selected and shows its stems, notes, and an Improved match, and clip 1 shows
// as an outline. The second state has clip 1 marked and an empty clip 2 slot that waits for a drag. The third state
// shows Match both clips and one candidate for both clips with the score of each clip.
TEST_CASE("The PRISM two-clip states match the committed snapshots on the full canvas")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    auto twoClips = prismFixture(ui::PrismImportState::Idle);
    twoClips.sampleRate = 44100.0;
    twoClips.frameCount = 48 * 44100;
    twoClips.clips = { { 12 * 44100, 12 * 44100 + 79380 }, { 27 * 44100, 27 * 44100 + 66150 } };
    twoClips.selectedClip = 1;
    twoClips.clipStart = twoClips.clips[1].start;
    twoClips.clipEnd = twoClips.clips[1].end;
    for (const auto* name : { "Drums", "Bass", "Other", "Vocals", "Guitar", "Piano" })
        twoClips.stems.push_back({ juce::String(name).toLowerCase(), name });
    twoClips.selectedStem = "other";
    twoClips.notesState = ui::PrismNotesState::Ready;
    twoClips.notes = { { 69, 440.2, 27.05, 27.62 }, { 76, 659.1, 27.31, 27.88 }, { 72, 523.4, 27.70, 28.40 } };
    twoClips.match = { ui::PrismMatchState::Improved, 52, 91, "Filter 1 Cutoff", "105 Hz", "1.2 kHz" };
    twoClips.match.canSave = true;

    auto addClip = prismFixture(ui::PrismImportState::Idle);
    addClip.sampleRate = 44100.0;
    addClip.frameCount = 48 * 44100;
    addClip.clips = { { 12 * 44100, 12 * 44100 + 79380 }, ui::PrismClipRow {} };
    addClip.selectedClip = 1;

    auto matchBoth = twoClips;
    matchBoth.canMatchBoth = true;
    matchBoth.match = { ui::PrismMatchState::Improved, 47, 100, "Filter 1 Cutoff", "105 Hz", "1.1 kHz" };
    matchBoth.match.changes = { { "Filter 1 Cutoff", "Filter 1 Cutoff", "105 Hz", "1.1 kHz",
                                  "More highs bring the sound closer to the reference.", true },
                                { "Amp Envelope Release", "Amp Envelope Release", "8 ms", "0.39 s",
                                  "A longer release matches the sound after the notes end.", true } };
    matchBoth.match.canSave = true;
    matchBoth.match.canPlay = true;
    matchBoth.match.pair = true;
    matchBoth.match.clipBefore = { 46, 48 };
    matchBoth.match.clipAfter = { 100, 100 };

    // Both clips wait for analysis. The source plays at 0:38.2, and Space set a new clip start at 0:37.0.
    auto transport = addClip;
    transport.clips[1] = { 33 * 44100, 36 * 44100 };
    transport.clipStart = transport.clips[1].start;
    transport.clipEnd = transport.clips[1].end;
    transport.pendingClips = 2;
    transport.canChooseSeparator = true;
    transport.canChooseMatchMode = true;
    transport.listen.canPlay = true;
    transport.listen.playing = ui::PrismListenState::Source;
    transport.listen.playhead = 38 * 44100 + 8820;
    transport.listen.marking = true;
    transport.listen.markIn = 37 * 44100;

    // The selected stem of clip 2 plays at its place in the source.
    auto stemPlaying = twoClips;
    stemPlaying.listen.canPlay = true;
    stemPlaying.listen.canPlayStem = true;
    stemPlaying.listen.playing = ui::PrismListenState::Stem;
    stemPlaying.listen.clip = 1;
    stemPlaying.listen.playhead = twoClips.clipStart + 30000;

    const std::array<std::pair<const char*, const ui::PrismPanelModel*>, 5> states { {
        { "prism-two-clips", &twoClips },
        { "prism-add-clip", &addClip },
        { "prism-match-both", &matchBoth },
        { "prism-transport", &transport },
        { "prism-stem-playing", &stemPlaying },
    } };
    for (const auto& [name, model] : states)
    {
        ui::PrismPanel prism;
        prism.setModel(*model);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setHostStatus(readyStatus);
        shell.setPrismCallback([] {});
        shell.setSelectedTab(ui::EditorTab::Prism);
        shell.setPage(&prism, ui::editorTabName(ui::EditorTab::Prism));
        shell.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
        checkSnapshot(shell, juce::String(name) + "-canvas", update);
        shell.setPage(nullptr, {});
    }
}

TEST_CASE("Lower workspace states match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& state : gallery::editor::workspaceStates())
    {
        for (const auto& [suffix, scale] : canvasScales)
        {
            gallery::editor::WorkspaceFixture fixture;
            fixture.setSize(juce::roundToInt(ui::tokens::canvas::width * scale),
                            juce::roundToInt(ui::tokens::canvas::height * scale));
            state.apply(fixture);
            checkSnapshot(fixture.shell(), juce::String(state.name) + "-" + suffix, update);
        }
    }
}

TEST_CASE("SEABOARD page states match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& state : gallery::editor::seaboardStates())
    {
        for (const auto& [suffix, scale] : canvasScales)
        {
            gallery::editor::WorkspaceFixture fixture;
            fixture.setSize(juce::roundToInt(ui::tokens::canvas::width * scale),
                            juce::roundToInt(ui::tokens::canvas::height * scale));
            state.apply(fixture);
            checkSnapshot(fixture.shell(), juce::String(state.name) + "-" + suffix, update);
        }
    }
}

TEST_CASE("SEABOARD Contrast shows both editor profiles at minimum scale")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    for (const auto profile : { ui::ShellProfile::Desktop, ui::ShellProfile::Plugin })
    {
        gallery::editor::PerformanceFixture fixture(gallery::editor::PerformanceView::SeaboardTuning);
        auto& shell = fixture.shell();
        shell.setProfile(profile);
        fixture.setSize(juce::roundToInt(ui::tokens::canvas::width * ui::tokens::canvas::minimumScale),
                        juce::roundToInt(ui::tokens::canvas::height * ui::tokens::canvas::minimumScale));
        auto* page = dynamic_cast<ui::SeaboardPage*>(shell.page());
        REQUIRE(page != nullptr);
        page->setAppearance(ui::SeaboardAppearance::Contrast);
        checkSnapshot(shell, profile == ui::ShellProfile::Plugin ? "seaboard-contrast-plugin-min" : "seaboard-contrast-app-min", update);
    }
}

TEST_CASE("PERFORM preview states match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& entry : gallery::editor::performanceViews())
    {
        for (const auto& [suffix, scale] : canvasScales)
        {
            gallery::editor::PerformanceFixture fixture(entry.view);
            fixture.setSize(juce::roundToInt(ui::tokens::canvas::width * scale),
                            juce::roundToInt(ui::tokens::canvas::height * scale));
            checkSnapshot(fixture.shell(), juce::String(entry.name) + "-" + suffix, update);
        }
    }
}

TEST_CASE("Workflow pages match the committed snapshots at normal and narrow widths")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();
    const auto workspace = ui::soundpackWorkspaceFixture();
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    // The narrow snapshot uses the minimum workflow page width. The wide snapshot uses the editor canvas width.
    for (const auto width : { normalWidth, ui::tokens::size::workflowMinWidth, ui::tokens::canvas::width })
    {
        ui::InstallPage install;
        install.setModel(ui::makeInstallPageModel(workspace));

        {
            ui::AppShell shell;
            shell.setNavigationVisible(true);
            // The mocks show the Ready state.
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(ui::EditorTab::Install);
            shell.setPage(&install, ui::editorTabName(ui::EditorTab::Install));
            // The page gets its natural height, so the snapshot shows all content with no scroll bar.
            shell.setSize(width, shell.topBarHeight(width) + install.naturalHeight(width));
            checkSnapshot(shell, "page-install-" + juce::String(width), update);
            shell.setPage(nullptr, {});
        }

        // The progress state shows the per-pack rows of mock 04: the first pack installs, and the second pack waits.
        {
            ui::InstallPage progress;
            auto model = ui::makeInstallPageModel(workspace);
            model.library.enabled = false;
            model.library.packs[1].status = ui::PackStatus::Installing;
            model.details.enabled = false;
            model.presets.enabled = false;
            model.target.installing = true;
            model.target.progress = { { "starter", "Solstice Starter", ui::PackInstallState::Installing, 0.6, {} },
                                      { "night", "Night Keys", ui::PackInstallState::Waiting, 0.0, {} } };
            progress.setModel(model);

            ui::AppShell shell;
            shell.setNavigationVisible(true);
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(ui::EditorTab::Install);
            shell.setPage(&progress, ui::editorTabName(ui::EditorTab::Install));
            shell.setSize(width, shell.topBarHeight(width) + progress.naturalHeight(width));
            checkSnapshot(shell, "page-install-progress-" + juce::String(width), update);
            shell.setPage(nullptr, {});
        }

        // The batch confirmation is a modal panel over INSTALL, as in mock 42. The panel sets the height.
        {
            ui::AppShell shell;
            ui::InstallConfirmation confirm;
            confirm.setModel(confirmationFixture(workspace));
            shell.setNavigationVisible(true);
            shell.setHostStatus(readyStatus);
            shell.setSelectedTab(ui::EditorTab::Install);
            shell.setPage(&install, ui::editorTabName(ui::EditorTab::Install));
            shell.setSize(width, confirm.naturalHeight(width));
            shell.showModal(&confirm, &install.target());
            checkSnapshot(shell, "install-batch-confirm-" + juce::String(width), update);
            shell.closeModal();
            shell.setPage(nullptr, {});
        }
    }
}

TEST_CASE("The top bar and its overlays match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& [suffix, scale] : canvasScales)
        for (const auto& entry : gallery::editor::topBarViews())
        {
            gallery::editor::TopBarFixture fixture(entry.view, scale);
            checkSnapshot(fixture.shell(), juce::String(entry.name) + "-" + suffix, update);
        }
}

TEST_CASE("The Plugin profile changes no pixel under the top bar on the pages and the overlays at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const ui::HostStatusModel readyStatus { ui::HostState::Ready, "VST3 Ready", {} };

    // Counts the different pixels under the top bar of the two images.
    const auto differentUnderTopBar = [](const juce::Image& desktop, const juce::Image& plugin, double scale)
    {
        REQUIRE(desktop.getBounds() == plugin.getBounds());
        auto count = 0;
        for (int y = juce::roundToInt(ui::tokens::canvas::topBar.height * scale); y < desktop.getHeight(); ++y)
            for (int x = 0; x < desktop.getWidth(); ++x)
                count += channelDifference(desktop.getPixelAt(x, y), plugin.getPixelAt(x, y)) > channelTolerance ? 1 : 0;
        return count;
    };

    for (const auto& [suffix, scale] : canvasScales)
    {
        CAPTURE(suffix);
        const auto width = juce::roundToInt(ui::tokens::canvas::width * scale);
        const auto height = juce::roundToInt(ui::tokens::canvas::height * scale);
        ui::SynthPage synth;
        gallery::editor::applySynthFixture(synth, gallery::editor::SynthState::ExpandedWavetable);
        ui::RoutingPage routing;
        gallery::editor::applyRoutingFixture(routing);
        ui::EffectsPage effects;
        ui::LowerWorkspace lower;
        const std::vector<std::pair<ui::EditorTab, juce::Component*>> pages {
            { ui::EditorTab::Synth, &synth }, { ui::EditorTab::Routing, &routing }, { ui::EditorTab::Effects, &effects }
        };
        for (const auto& [tab, page] : pages)
        {
            CAPTURE(static_cast<int>(tab));
            std::array<juce::Image, 2> images;
            for (const auto profile : { ui::ShellProfile::Desktop, ui::ShellProfile::Plugin })
            {
                ui::AppShell shell;
                shell.setProfile(profile);
                shell.setFixedCanvas(true);
                shell.setNavigationVisible(true);
                shell.setHostStatus(readyStatus);
                shell.setSelectedTab(tab);
                shell.setPage(page, ui::editorTabName(tab), &lower);
                shell.setSize(width, height);
                images[profile == ui::ShellProfile::Plugin ? 1 : 0] = render(shell, 1.0f);
                shell.setPage(nullptr, {});
            }
            CHECK(differentUnderTopBar(images[0], images[1], scale) <= allowedDifferentPixels);
        }

        // The app menu is not in this list, because its settings row has the label of the profile.
        for (const auto view : { gallery::editor::TopBarView::Editor, gallery::editor::TopBarView::About,
                                 gallery::editor::TopBarView::AudioMidi, gallery::editor::TopBarView::NewPreset })
        {
            CAPTURE(static_cast<int>(view));
            gallery::editor::TopBarFixture desktop(view, scale, ui::ShellProfile::Desktop);
            gallery::editor::TopBarFixture plugin(view, scale, ui::ShellProfile::Plugin);
            REQUIRE(plugin.shell().profile() == ui::ShellProfile::Plugin);
            CHECK(differentUnderTopBar(render(desktop.shell(), 1.0f), render(plugin.shell(), 1.0f), scale)
                  <= allowedDifferentPixels);
        }
    }
}

TEST_CASE("The shell help and tooltip match the committed snapshots on the full canvas and at 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto update = updateSnapshots();

    for (const auto& [suffix, scale] : canvasScales)
        for (const auto& entry : gallery::editor::helpViews())
        {
            gallery::editor::HelpFixture fixture(entry.view, scale);
            checkSnapshot(fixture.shell(), juce::String(entry.name) + "-" + suffix, update);
        }
}
