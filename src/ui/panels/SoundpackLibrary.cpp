#include "panels/SoundpackLibrary.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
constexpr int emptyHeight { tokens::space::xl * 2 + tokens::type::detail.lineHeight };

IconButtonModel buttonModel(const juce::String& id, const juce::String& label, Icon icon, bool enabled)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = icon;
    model.enabled = enabled;
    return model;
}

// The reason that Duplicate and Delete cannot use the active pack. The rules follow canChangeActivePack.
std::vector<HelpNotice> activePackNotices(const SoundpackLibraryModel& library)
{
    if (!library.enabled)
        return { installRunningNotice() };
    if (library.activePackId.isEmpty())
        return { { HelpNoticeKind::DisabledDependency, "No pack is active.", "Click a pack in the list." } };
    if (!canChangeActivePack(library))
        return { { HelpNoticeKind::DisabledDependency, "Solstice is installing the active pack.",
                   "Wait for the install to end." } };
    return {};
}
} // namespace

SoundpackLibrary::SoundpackLibrary()
    : SectionTile("Soundpacks")
{
    new_.setEventCallback([this](const ItemEvent&) { send(LibraryAction::New, {}); });
    duplicate_.setEventCallback([this](const ItemEvent&) { send(LibraryAction::Duplicate, model_.activePackId); });
    delete_.setEventCallback([this](const ItemEvent&) { send(LibraryAction::Delete, model_.activePackId); });
    import_.setEventCallback([this](const ItemEvent&) { send(LibraryAction::Import, {}); });

    for (auto* button : { &new_, &duplicate_, &delete_, &import_ })
        addAndMakeVisible(*button);

    setModel({});
}

void SoundpackLibrary::setModel(SoundpackLibraryModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);

    // Duplicate and Delete act on the active pack. New and Import need only an enabled library.
    const auto changeActive = canChangeActivePack(model_);
    new_.setModel(buttonModel(model_.id + ".new", "New pack", Icon::Add, model_.enabled));
    duplicate_.setModel(buttonModel(model_.id + ".duplicate", "Duplicate pack", Icon::Duplicate, changeActive));
    delete_.setModel(buttonModel(model_.id + ".delete", "Delete pack", Icon::Remove, changeActive));
    import_.setModel(buttonModel(model_.id + ".import", "Import pack", Icon::Import, model_.enabled));
    const auto libraryNotices = model_.enabled ? std::vector<HelpNotice> {} : std::vector { installRunningNotice() };
    attachHelp(new_, catalogHelp("install.library.new", std::nullopt, libraryNotices));
    attachHelp(import_, catalogHelp("install.library.import", std::nullopt, libraryNotices));
    attachHelp(duplicate_, catalogHelp("install.library.duplicate", std::nullopt, activePackNotices(model_)));
    attachHelp(delete_, catalogHelp("install.library.delete", std::nullopt, activePackNotices(model_)));

    while (rows_.size() < model_.packs.size())
    {
        const auto index = rows_.size();
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this, index](const ItemEvent& event) { rowEvent(index, event); });
        addChildComponent(*row);
        rows_.push_back(std::move(row));
    }

    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        const auto shown = index < model_.packs.size();
        rows_[index]->setVisible(shown);

        if (!shown)
            continue;

        const auto& pack = model_.packs[index];
        ListRowModel row;
        row.id = model_.id + ".pack." + pack.id;
        row.title = pack.name;
        row.detail = packContentsText(pack);
        row.statusText = packStatusText(pack.status);
        row.statusTone = packStatusTone(pack.status);
        row.checkable = true;
        row.checked = pack.checked;
        // The active pack and the batch checks are separate. An active pack can have a clear checkbox.
        row.selected = pack.id == model_.activePackId;
        row.enabled = model_.enabled;
        // Invalid and Failed rows get the error outline, so the problem does not rely on the badge color alone.
        row.invalid = pack.status == PackStatus::Invalid || pack.status == PackStatus::Failed;
        // A busy row refuses input, so the user cannot change a pack that the install job reads.
        row.busy = pack.status == PackStatus::Installing;
        auto rowNotices = libraryNotices;
        if (row.busy && model_.enabled)
            rowNotices.push_back({ HelpNoticeKind::DisabledDependency, "Solstice is installing this pack.",
                                   "Wait for the install to end." });
        row.help = catalogHelp("install.library.pack", std::nullopt, std::move(rowNotices));
        rows_[index]->setModel(row);
    }

    resized();
    repaint();
}

void SoundpackLibrary::setEventCallback(LibraryCallback callback)
{
    callback_ = std::move(callback);
}

void SoundpackLibrary::send(LibraryAction action, const juce::String& packId, bool checked)
{
    if (model_.enabled && callback_)
        callback_({ action, packId, checked });
}

void SoundpackLibrary::rowEvent(std::size_t row, const ItemEvent& event)
{
    if (row >= model_.packs.size())
        return;

    const auto& pack = model_.packs[row];

    // Only the checkbox changes the batch. A click or Return makes the pack active.
    if (event.gesture == ItemGesture::Check)
        send(LibraryAction::Check, pack.id, event.checked);
    else
        send(LibraryAction::Select, pack.id);
}

juce::String SoundpackLibrary::emptyText() const
{
    return model_.packs.empty() ? "The library has no packs. Select New or Import." : juce::String();
}

int SoundpackLibrary::rowsHeight() const
{
    if (model_.packs.empty())
        return emptyHeight;

    auto height = 0;

    for (std::size_t index = 0; index < model_.packs.size(); ++index)
        height += rows_[index]->preferredHeight();

    return height;
}

int SoundpackLibrary::preferredHeight() const
{
    return heightForContent(new_.preferredSize() + tokens::space::md + rowsHeight());
}

juce::Rectangle<int> SoundpackLibrary::toolbarBounds() const
{
    return contentBounds().withHeight(new_.preferredSize());
}

void SoundpackLibrary::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);

    const auto checked = checkedPackIds(model_).size();
    drawText(graphics,
             juce::String(checked) + " of " + juce::String(model_.packs.size()) + " packs selected",
             toolbarBounds(),
             tokens::type::caption,
             juce::Justification::centredRight);

    if (const auto text = emptyText(); text.isNotEmpty())
    {
        const auto area = contentBounds().withTrimmedTop(new_.preferredSize() + tokens::space::md).withHeight(emptyHeight);
        drawInsetFrame(graphics, area.toFloat());
        drawText(graphics, text, area.reduced(tokens::space::md, 0), tokens::type::detail, juce::Justification::centred);
    }
}

void SoundpackLibrary::resized()
{
    auto toolbar = toolbarBounds();

    for (auto* button : { &new_, &duplicate_, &delete_, &import_ })
    {
        button->setBounds(toolbar.removeFromLeft(button->preferredSize()));
        toolbar.removeFromLeft(tokens::space::xs);
    }

    auto content = contentBounds().withTrimmedTop(new_.preferredSize() + tokens::space::md);

    for (std::size_t index = 0; index < model_.packs.size(); ++index)
        rows_[index]->setBounds(content.removeFromTop(rows_[index]->preferredHeight()));
}
} // namespace solstice::ui
