#include "GallerySection.h"

#include "panels/InstallTarget.h"
#include "panels/PackDetails.h"
#include "panels/PresetList.h"
#include "panels/SoundpackLibrary.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

/** Minimum cell width for a Soundpack composite. 352 px gives two columns at 1024 px and one column at 600 px. */
constexpr int compositeCellWidth { tokens::space::xxl * 11 };

template <typename Composite, typename Model>
std::unique_ptr<StateCell> compositeCell(juce::String caption, std::unique_ptr<Composite> composite, Model model)
{
    composite->setModel(std::move(model));
    auto* raw = composite.get();
    return std::make_unique<StateCell>(std::move(caption), std::move(composite), [raw] { return raw->preferredHeight(); });
}

ui::PackItem pack(const char* id, const char* name, int mpe, int standard, ui::PackStatus status, bool checked)
{
    return { id, name, mpe, standard, status, checked };
}

std::vector<ui::PackItem> fixturePacks()
{
    return { pack("glass", "Glass Motion", 3, 2, ui::PackStatus::Installed, false),
             pack("starter", "Solstice Starter", 3, 2, ui::PackStatus::Valid, false),
             pack("night", "Night Keys", 3, 2, ui::PackStatus::Valid, false),
             pack("untitled", "Untitled Pack", 0, 0, ui::PackStatus::Draft, false) };
}

// The gallery is the owner. It applies Select and Check to its fixture copy and sends the new model back.
std::unique_ptr<ui::SoundpackLibrary> library()
{
    auto library = std::make_unique<ui::SoundpackLibrary>();
    auto* raw = library.get();
    library->setEventCallback([raw](const ui::LibraryEvent& event)
    {
        auto next = raw->model();

        if (event.action == ui::LibraryAction::Select)
            next.activePackId = event.packId;

        for (auto& item : next.packs)
            if (event.action == ui::LibraryAction::Check && item.id == event.packId)
                item.checked = event.checked;

        raw->setModel(next);
    });
    return library;
}

std::unique_ptr<StateTile> libraryTile()
{
    auto tile = std::make_unique<StateTile>("Soundpack library", compositeCellWidth);

    ui::SoundpackLibraryModel normal;
    normal.id = "install.library.normal";
    normal.packs = fixturePacks();
    normal.activePackId = "starter";
    tile->addCell(compositeCell("Normal", library(), normal));

    auto selected = normal;
    selected.id = "install.library.selected";
    selected.packs[1].checked = true;
    selected.packs[2].checked = true;
    tile->addCell(compositeCell("Selected", library(), selected));

    auto invalid = normal;
    invalid.id = "install.library.invalid";
    invalid.packs[1].checked = true;
    invalid.packs[1].status = ui::PackStatus::Invalid;
    invalid.packs[2].checked = true;
    invalid.packs[2].status = ui::PackStatus::Failed;
    tile->addCell(compositeCell("Invalid", library(), invalid));

    auto installing = normal;
    installing.id = "install.library.installing";
    installing.enabled = false;
    installing.packs[1].checked = true;
    installing.packs[1].status = ui::PackStatus::Installing;
    installing.packs[2].checked = true;
    installing.packs[2].status = ui::PackStatus::Installed;
    tile->addCell(compositeCell("Installing", library(), installing));

    ui::SoundpackLibraryModel empty;
    empty.id = "install.library.empty";
    tile->addCell(compositeCell("Empty", library(), empty));
    return tile;
}

// The fixture cover is drawn with token colors: a sun over three horizon lines.
juce::Image fixtureCover()
{
    const auto size = tokens::size::coverArt;
    juce::Image image(juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
    juce::Graphics graphics(image);
    const auto area = image.getBounds().toFloat();
    graphics.setGradientFill(juce::ColourGradient(ui::colour(tokens::colour::activeTrack), area.getCentreX(), area.getY(),
                                                  ui::colour(tokens::colour::display), area.getCentreX(), area.getBottom(),
                                                  false));
    graphics.fillRect(area);

    const auto quarter = area.getWidth() * 0.25f;
    graphics.setColour(ui::colour(tokens::colour::secondaryInk));
    graphics.fillEllipse(area.getCentreX() - quarter * 0.75f, area.getCentreY() - quarter, quarter * 1.5f, quarter * 1.5f);
    graphics.setColour(ui::colour(tokens::colour::raisedControl));
    graphics.fillRect(area.withTrimmedTop(area.getCentreY() + quarter * 0.25f));

    graphics.setColour(ui::colour(tokens::colour::caption));
    for (int line = 1; line <= 3; ++line)
        graphics.fillRect(area.withTrimmedTop(area.getCentreY() + quarter * 0.25f * static_cast<float>(line * 2))
                              .withHeight(tokens::size::hairline));

    return image;
}

std::unique_ptr<ui::PackDetails> details()
{
    auto details = std::make_unique<ui::PackDetails>();
    auto* raw = details.get();
    // The gallery applies each metadata edit and Save Pack. Select Image and Crop have no effect here.
    details->setEventCallback([raw](const ui::PackDetailsEvent& event)
    {
        auto next = raw->model();

        switch (event.action)
        {
            case ui::PackDetailsAction::Rename: next.name = event.text; break;
            case ui::PackDetailsAction::SetManifestId: next.manifestId = event.text; break;
            case ui::PackDetailsAction::SetVersion: next.version = event.text; break;
            case ui::PackDetailsAction::SetAuthor: next.author = event.text; break;
            case ui::PackDetailsAction::SetDescription: next.description = event.text; break;
            case ui::PackDetailsAction::SavePack: next.canSave = false; raw->setModel(next); return;
            case ui::PackDetailsAction::SelectImage:
            case ui::PackDetailsAction::Crop: return;
        }

        ++next.draftRevision;
        next.canSave = true;
        raw->setModel(next);
    });
    return details;
}

std::unique_ptr<StateTile> detailsTile()
{
    auto tile = std::make_unique<StateTile>("Pack details", compositeCellWidth);

    ui::PackDetailsModel normal;
    normal.id = "install.details.normal";
    normal.packId = "starter";
    normal.draftRevision = 2;
    normal.name = "Solstice Starter";
    normal.manifestId = "com.solstice.starter";
    normal.version = "1.0.0";
    normal.author = "Solstice";
    normal.description = "Ambient and cinematic sounds for\nexpressive performance.";
    normal.canSave = true;
    normal.coverArt = fixtureCover();
    normal.coverArtDetail = "1024 x 1024 PNG";
    tile->addCell(compositeCell("Normal", details(), normal));

    auto invalid = normal;
    invalid.id = "install.details.invalid";
    invalid.name = "Glass Motion";
    invalid.nameError = "Another pack uses this name.";
    invalid.manifestId = "com.solstice.glass";
    invalid.manifestIdError = "Another pack uses this ID.";
    invalid.version = "one";
    invalid.versionError = "Use numbers and dots, for example 1.0.0.";
    invalid.coverArt = {};
    invalid.coverArtDetail.clear();
    tile->addCell(compositeCell("Invalid", details(), invalid));

    auto installing = normal;
    installing.id = "install.details.installing";
    installing.enabled = false;
    tile->addCell(compositeCell("Installing", details(), installing));

    ui::PackDetailsModel empty;
    empty.id = "install.details.empty";
    tile->addCell(compositeCell("Empty", details(), empty));
    return tile;
}

std::vector<ui::PresetItem> fixturePresets()
{
    using ui::PresetType;
    return { { "p1", "Airglass Pluck", "a3f6c9e4b2d7816f9c3e4d7a1e5c2b6f", PresetType::Mpe, true },
             { "p2", "Airglass Pluck", "7d9c1e5b3a6f2c8d4e7b9c0f1a6d3e8c", PresetType::Standard, true },
             { "p3", "Lumen Pad", "c1e8f7a4d2b6c9f0e3a5d8c2b7e9f1a4", PresetType::Mpe, true },
             { "p4", "Lumen Pad", "4f2a9c7d8e5b1c6f3a09d7e4c2b6f8a1", PresetType::Standard, false },
             { "p5", "Night Organ", "9b3e6f4a2c8d5e1f7a0c6d2b8f9a4e7c", PresetType::Mpe, false },
             { "p6", "Slow Comet", "d7a1c9e5f3b8d6a2c7e4f9b1c8d5e3a7", PresetType::Mpe, false },
             { "p7", "Tidal Bass", "6e4d2b9c7f3a1e8d5c0b7a9f2c6d4e8b", PresetType::Standard, false } };
}

// The gallery applies Search, Check, and SetType to its fixture copy. Add From File has no effect here.
std::unique_ptr<ui::PresetList> presetList()
{
    auto list = std::make_unique<ui::PresetList>();
    auto* raw = list.get();
    list->setEventCallback([raw](const ui::PresetListEvent& event)
    {
        auto next = raw->model();

        if (event.action == ui::PresetAction::Search)
            next.searchText = event.text;

        for (auto& preset : next.presets)
        {
            if (!event.presetIds.contains(preset.id))
                continue;

            if (event.action == ui::PresetAction::Check)
                preset.checked = event.checked;
            else if (event.action == ui::PresetAction::SetType)
                preset.type = event.type;
        }

        const auto before = raw->preferredHeight();
        raw->setModel(next);

        // A search changes the row count. Each ancestor then lays out again, so the gallery page resizes the cell.
        if (raw->preferredHeight() != before)
            for (auto* parent = raw->getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                parent->resized();
    });
    return list;
}

std::unique_ptr<StateTile> presetTile()
{
    auto tile = std::make_unique<StateTile>("Preset list", compositeCellWidth);

    ui::PresetListModel normal;
    normal.id = "install.presets.normal";
    normal.packId = "starter";
    normal.presets = fixturePresets();
    tile->addCell(compositeCell("Normal", presetList(), normal));

    auto search = normal;
    search.id = "install.presets.search";
    search.searchText = "pad";
    tile->addCell(compositeCell("Search", presetList(), search));

    auto noMatch = normal;
    noMatch.id = "install.presets.nomatch";
    noMatch.searchText = "choir";
    tile->addCell(compositeCell("No match", presetList(), noMatch));

    auto installing = normal;
    installing.id = "install.presets.installing";
    installing.enabled = false;
    installing.presets.resize(3);
    tile->addCell(compositeCell("Installing", presetList(), installing));

    ui::PresetListModel empty;
    empty.id = "install.presets.empty";
    empty.packId = "untitled";
    tile->addCell(compositeCell("Empty", presetList(), empty));
    return tile;
}

ui::ValidationModel result(const char* id, ui::StatusTone tone, const char* text, const char* detail, const char* status)
{
    ui::ValidationModel model;
    model.id = id;
    model.tone = tone;
    model.text = text;
    model.detail = detail;
    model.statusText = status;
    return model;
}

// The gallery applies SetPolicy. Install Selected has no effect here.
std::unique_ptr<ui::InstallTarget> installTarget()
{
    auto target = std::make_unique<ui::InstallTarget>();
    auto* raw = target.get();
    target->setEventCallback([raw](const ui::InstallTargetEvent& event)
    {
        auto next = raw->model();

        if (event.action != ui::InstallAction::SetPolicy)
            return;

        next.policy = event.policy;

        raw->setModel(next);
    });
    return target;
}

std::unique_ptr<StateTile> targetTile()
{
    auto tile = std::make_unique<StateTile>("Install target", compositeCellWidth);

    ui::InstallTargetModel normal;
    normal.id = "install.target.normal";
    normal.destination = "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks";
    normal.validation = { result("unique", ui::StatusTone::Success, "Unique UUIDs", "", "OK"),
                          result("paths", ui::StatusTone::Success, "Manifest paths", "", "OK"),
                          result("ids", ui::StatusTone::Success, "No pack ID collisions", "", "OK") };
    normal.preview = { { "Solstice Starter\\", 0, true }, { "Solstice Starter.manifest", 1, false },
                       { "CoverArt\\", 1, true }, { "Solstice Starter.jpg", 2, false },
                       { "Solstice Starter Thumbnail.jpg", 2, false },
                       { "Equator2\\Presets\\MPE\\", 1, true },
                       { "Airglass Pluck.equatorpreset", 2, false },
                       { "Lumen Pad.equatorpreset", 2, false },
                       { "Equator2\\Presets\\Standard\\", 1, true },
                       { "Airglass Pluck.equatorpreset", 2, false } };
    normal.selectedPackIds = { "starter", "night" };
    tile->addCell(compositeCell("Normal", installTarget(), normal));

    auto invalid = normal;
    invalid.id = "install.target.invalid";
    invalid.destinationError = "Recovery required. Restart Solstice to recover Night Keys.";
    invalid.validation = { result("unique", ui::StatusTone::Error, "Duplicate UUID", "Night Keys and Solstice Starter use one UUID.", "Error"),
                           result("ids", ui::StatusTone::Success, "No pack ID collisions", "", "OK") };
    tile->addCell(compositeCell("Invalid", installTarget(), invalid));

    auto installing = normal;
    installing.id = "install.target.installing";
    installing.installing = true;
    installing.progress = { { "starter", "Solstice Starter", ui::PackInstallState::Installing, 0.6, {} },
                            { "night", "Night Keys", ui::PackInstallState::Waiting, 0.0, {} } };
    tile->addCell(compositeCell("Installing", installTarget(), installing));

    auto results = normal;
    results.id = "install.target.results";
    results.progress = { { "starter", "Solstice Starter", ui::PackInstallState::Installed, 1.0, {} },
                         { "night", "Night Keys", ui::PackInstallState::RecoveryRequired, 0.0,
                           "Night Keys.manifest is in use. Close ROLI Studio Player and restart Solstice." },
                         { "glass", "Glass Motion", ui::PackInstallState::RolledBack, 0.0,
                           "Solstice restored the installed pack from its backup." } };
    tile->addCell(compositeCell("Results", installTarget(), results));

    ui::InstallTargetModel empty;
    empty.id = "install.target.empty";
    empty.destination = normal.destination;
    tile->addCell(compositeCell("Empty", installTarget(), empty));
    return tile;
}
} // namespace

std::unique_ptr<GallerySection> makeInstallSection()
{
    auto section = std::make_unique<TileSection>("Soundpack composites");
    section->addTile(libraryTile());
    section->addTile(detailsTile());
    section->addTile(presetTile());
    section->addTile(targetTile());
    return section;
}
} // namespace solstice::gallery
