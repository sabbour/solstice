#include "panels/InstallPage.h"

#include "theme/SolsticeTheme.h"

#include <set>

namespace solstice::ui
{
namespace
{
// The fixture cover is drawn with token colors: a sun over three horizon lines.
juce::Image fixtureCover()
{
    const auto size = tokens::size::coverArt;
    juce::Image image(juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
    juce::Graphics graphics(image);
    const auto area = image.getBounds().toFloat();
    graphics.setGradientFill(juce::ColourGradient(colour(tokens::colour::activeTrack), area.getCentreX(), area.getY(),
                                                  colour(tokens::colour::display), area.getCentreX(), area.getBottom(),
                                                  false));
    graphics.fillRect(area);

    const auto quarter = area.getWidth() * 0.25f;
    graphics.setColour(colour(tokens::colour::secondaryInk));
    graphics.fillEllipse(area.getCentreX() - quarter * 0.75f, area.getCentreY() - quarter, quarter * 1.5f, quarter * 1.5f);
    graphics.setColour(colour(tokens::colour::raisedControl));
    graphics.fillRect(area.withTrimmedTop(area.getCentreY() + quarter * 0.25f));

    graphics.setColour(colour(tokens::colour::caption));
    for (int line = 1; line <= 3; ++line)
        graphics.fillRect(area.withTrimmedTop(area.getCentreY() + quarter * 0.25f * static_cast<float>(line * 2))
                              .withHeight(tokens::size::hairline));

    return image;
}

FixturePack pack(const char* id, const char* name, PackStatus status, std::vector<PresetItem> presets,
                 const juce::Image& cover, std::vector<PackageNode> preview)
{
    FixturePack result;
    result.item = { id, name, 0, 0, status, false };
    result.manifestId = juce::String("com.solstice.") + id;
    result.version = "1.0.0";
    result.author = "Solstice";
    result.presets = std::move(presets);
    result.coverArt = cover;
    result.coverArtDetail = cover.isValid() ? "1024 x 1024 PNG" : juce::String();
    result.preview = std::move(preview);
    return result;
}

ValidationModel result(const char* id, bool ok, const juce::String& text, const juce::String& detail)
{
    ValidationModel model;
    model.id = id;
    model.tone = ok ? StatusTone::Success : StatusTone::Error;
    model.text = text;
    model.detail = ok ? juce::String() : detail;
    model.statusText = ok ? "OK" : "Error";
    return model;
}

// Phase 2 checks only the fixture data in memory. Issue #7 adds the full validation before install.
std::vector<ValidationModel> validate(const SoundpackWorkspace& workspace)
{
    std::set<juce::String> uuids;
    std::set<juce::String> names;
    auto uniqueUuids = true;
    auto uniqueNames = true;
    auto checked = 0;

    for (const auto& pack : workspace.packs)
    {
        if (!pack.item.checked)
            continue;

        ++checked;
        uniqueNames = names.insert(pack.item.name.trim().toLowerCase()).second && uniqueNames;
        for (const auto& preset : pack.presets)
            if (preset.checked)
                uniqueUuids = uuids.insert(preset.uuid).second && uniqueUuids;
    }

    if (checked == 0)
        return {};

    return { result("uuids", uniqueUuids, "Unique UUIDs", "Two checked presets use one UUID."),
             result("names", uniqueNames, "Unique pack names", "Two checked packs use one name.") };
}
} // namespace

SoundpackWorkspace soundpackWorkspaceFixture()
{
    using P = PresetType;
    const auto cover = fixtureCover();

    SoundpackWorkspace workspace;
    workspace.packs = {
        pack("glass", "Glass Motion", PackStatus::Installed,
             { { "glass.1", "Glass Bell", "0b4f2e9d1c7a6b3e8f5d2c9a4e1b7f6d", P::Mpe, true },
               { "glass.2", "Glass Bell", "5e8a1d4c7b2f9e6a3d0c8b5f2e9a6d1c", P::Standard, true } },
             cover,
             { { "Glass Motion\\", 0, true }, { "Glass Motion.manifest", 1, false },
               { "CoverArt\\", 1, true }, { "Glass Motion.jpg", 2, false },
               { "Glass Motion Thumbnail.jpg", 2, false }, { "Equator2\\Presets\\MPE\\", 1, true },
               { "Glass Bell.equatorpreset", 2, false }, { "Equator2\\Presets\\Standard\\", 1, true },
               { "Glass Bell.equatorpreset", 2, false } }),
        pack("starter", "Solstice Starter", PackStatus::Valid,
             { { "p1", "Airglass Pluck", "a3f6c9e4b2d7816f9c3e4d7a1e5c2b6f", P::Mpe, true },
               { "p2", "Airglass Pluck", "7d9c1e5b3a6f2c8d4e7b9c0f1a6d3e8c", P::Standard, true },
               { "p3", "Lumen Pad", "c1e8f7a4d2b6c9f0e3a5d8c2b7e9f1a4", P::Mpe, true },
               { "p4", "Lumen Pad", "4f2a9c7d8e5b1c6f3a09d7e4c2b6f8a1", P::Standard, false },
               { "p5", "Night Organ", "9b3e6f4a2c8d5e1f7a0c6d2b8f9a4e7c", P::Mpe, false },
               { "p6", "Slow Comet", "d7a1c9e5f3b8d6a2c7e4f9b1c8d5e3a7", P::Mpe, false },
               { "p7", "Tidal Bass", "6e4d2b9c7f3a1e8d5c0b7a9f2c6d4e8b", P::Standard, false } },
             cover,
             { { "Solstice Starter\\", 0, true }, { "Solstice Starter.manifest", 1, false },
               { "CoverArt\\", 1, true }, { "Solstice Starter.jpg", 2, false },
               { "Solstice Starter Thumbnail.jpg", 2, false }, { "Equator2\\Presets\\MPE\\", 1, true },
               { "Airglass Pluck.equatorpreset", 2, false }, { "Lumen Pad.equatorpreset", 2, false },
               { "Equator2\\Presets\\Standard\\", 1, true },
               { "Airglass Pluck.equatorpreset", 2, false } }),
        pack("night", "Night Keys", PackStatus::Valid,
             { { "night.1", "Night Keys", "2c7e9a4f1d6b8e3c5a0f7d2b9e4c6a1f", P::Mpe, true },
               { "night.2", "Night Keys", "8f1b6d3a9e2c7f4b0d5a8e1c6f3b9d2a", P::Standard, true } },
             cover,
             { { "Night Keys\\", 0, true }, { "Night Keys.manifest", 1, false },
               { "CoverArt\\", 1, true }, { "Night Keys.jpg", 2, false },
               { "Night Keys Thumbnail.jpg", 2, false }, { "Equator2\\Presets\\MPE\\", 1, true },
               { "Night Keys.equatorpreset", 2, false }, { "Equator2\\Presets\\Standard\\", 1, true },
               { "Night Keys.equatorpreset", 2, false } }),
        pack("untitled", "Untitled Pack", PackStatus::Draft, {}, {}, {}),
    };
    workspace.packs[1].item.checked = true;
    workspace.packs[1].description = "Ambient and cinematic sounds for\nexpressive performance.";
    // The starter pack has an edit after its last save, as in the mock.
    workspace.packs[1].revision = 2;
    workspace.packs[2].item.checked = true;
    workspace.packs[2].version = "1.1.0";
    workspace.packs[2].manifestId = "com.solstice.nightkeys";
    workspace.packs[3].manifestId.clear();
    workspace.packs[3].author.clear();
    workspace.activePackId = "starter";
    workspace.destination = "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks";
    workspace.roliFolder = "C:\\Users\\Public\\Documents\\ROLI";
    workspace.patchBadges = { { "Studio Player EXE 1.4.1 patched", StatusTone::Success },
                              { "VST3 1.4.1 patched", StatusTone::Success } };
    return workspace;
}

InstallPageModel makeInstallPageModel(const SoundpackWorkspace& workspace)
{
    InstallPageModel model;
    model.library.id = "install.library";
    model.library.activePackId = workspace.activePackId;
    const FixturePack* active = nullptr;

    for (const auto& pack : workspace.packs)
    {
        // The counts follow the preset types, so a type change shows in the library row.
        auto item = pack.item;
        item.mpeCount = 0;
        item.standardCount = 0;
        for (const auto& preset : pack.presets)
            ++(preset.type == PresetType::Mpe ? item.mpeCount : item.standardCount);
        model.library.packs.push_back(item);

        if (pack.item.id == workspace.activePackId)
            active = &pack;
    }

    model.details.id = "install.details";
    model.presets.id = "install.presets";
    model.presets.searchText = workspace.presetSearch;

    if (active != nullptr)
    {
        model.details.packId = active->item.id;
        model.details.draftRevision = active->revision;
        model.details.name = active->item.name;
        model.details.manifestId = active->manifestId;
        model.details.version = active->version;
        model.details.author = active->author;
        model.details.description = active->description;
        model.details.canSave = active->revision != active->savedRevision;
        model.details.coverArt = active->coverArt;
        model.details.coverArtDetail = active->coverArtDetail;
        model.presets.packId = active->item.id;
        model.presets.presets = active->presets;
    }

    model.target.id = "install.target";
    model.target.destination = workspace.destination;
    model.target.policy = workspace.policy;
    model.target.validation = validate(workspace);
    model.target.selectedPackIds = checkedPackIds(model.library);
    model.target.patchBadges = workspace.patchBadges;
    model.target.roliFolder = workspace.roliFolder;
    if (active != nullptr)
        model.target.preview = active->preview;

    return model;
}

InstallPage::InstallPage() : WorkflowPage("Install")
{
    library_.setEventCallback([this](const LibraryEvent& event) { send(event); });
    details_.setEventCallback([this](const PackDetailsEvent& event) { send(event); });
    presets_.setEventCallback([this](const PresetListEvent& event) { send(event); });
    target_.setEventCallback([this](const InstallTargetEvent& event) { send(event); });

    for (juce::Component* component : std::initializer_list<juce::Component*> { &library_, &details_, &presets_, &target_ })
        content().addAndMakeVisible(*component);
}

void InstallPage::setModel(InstallPageModel model)
{
    library_.setModel(std::move(model.library));
    details_.setModel(std::move(model.details));
    presets_.setModel(std::move(model.presets));
    target_.setModel(std::move(model.target));
    relayout();
}

std::optional<HelpModel> InstallPage::pageHelp() const
{
    const auto& notice = target_.readiness().notice;
    return catalogHelp("page.install", std::nullopt,
                       notice.has_value() ? std::vector { *notice } : std::vector<HelpNotice> {});
}

void InstallPage::setActionCallback(InstallPageCallback callback)
{
    callback_ = std::move(callback);
}

void InstallPage::send(const InstallPageAction& action)
{
    if (callback_)
        callback_(action);
}

int InstallPage::layoutContent(juce::Rectangle<int> area, bool apply)
{
    const auto item = [](auto& composite)
    {
        return PageItem { &composite, 1.0f, [&composite](int) { return composite.preferredHeight(); } };
    };

    // Each composite needs about half of a 1024 px page, so the normal layout is a 2 x 2 grid.
    // The library and its details are on top. The presets and the install target are below them.
    const auto gutter = tokens::space::gutter;
    if (isWide(area.getWidth() + gutter * 2))
    {
        // The wide layout keeps Install Selected near the top. The short library and the presets share the first
        // column. The tiles of each column end at the same line.
        const auto libraryHeight = library_.preferredHeight();
        const auto height = juce::jmax(libraryHeight + gutter + presets_.preferredHeight(), details_.preferredHeight(),
                                       target_.preferredHeight());
        if (apply)
        {
            auto columns = area.withHeight(height);
            const auto width = (area.getWidth() - gutter * 2) / 3;
            auto left = columns.removeFromLeft(width);
            columns.removeFromLeft(gutter);
            details_.setBounds(columns.removeFromLeft(width));
            columns.removeFromLeft(gutter);
            target_.setBounds(columns);
            library_.setBounds(left.removeFromTop(libraryHeight));
            presets_.setBounds(left.withTrimmedTop(gutter));
        }
        return height;
    }

    const auto stack = isNarrow(area.getWidth() + gutter * 2);
    const auto top = layoutPageRow({ item(library_), item(details_) }, area, stack, apply);
    const auto bottom = layoutPageRow({ item(presets_), item(target_) }, area.withTrimmedTop(top + gutter), stack, apply);
    return top + gutter + bottom;
}
} // namespace solstice::ui
