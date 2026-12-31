#include "EditorViewState.h"

#include <algorithm>

namespace solstice::app
{
namespace
{
// Preview and Cancel belong to the control while the user drags. Only the end of a gesture changes the preset.
bool storesGesture(ui::ControlGesture gesture)
{
    return gesture == ui::ControlGesture::Commit || gesture == ui::ControlGesture::Reset;
}

EditResult changed(EditorViewState& state)
{
    state.unsaved = true;
    return EditResult::Changed;
}

bool moveNode(std::vector<ui::GraphPoint>& points, const ui::NodeEvent& event)
{
    if (event.change != ui::NodeChange::Move || event.node < 0 || event.node >= static_cast<int>(points.size()))
        return false;

    points[static_cast<std::size_t>(event.node)] = event.position;
    return true;
}

// A new workspace ID must differ from each ID in the workspace, so a Duplicate of a Duplicate gets a new ID too.
juce::String newPackId(const ui::SoundpackWorkspace& workspace, const juce::String& stem)
{
    for (int number = 1;; ++number)
    {
        const auto id = stem + "." + juce::String(number);
        const auto used = std::any_of(workspace.packs.begin(), workspace.packs.end(),
                                      [&id](const ui::FixturePack& pack) { return pack.item.id == id; });
        if (!used)
            return id;
    }
}

ui::FixturePack* findPack(ui::SoundpackWorkspace& workspace, const juce::String& id)
{
    for (auto& pack : workspace.packs)
        if (pack.item.id == id)
            return &pack;
    return nullptr;
}

// Adds a copy as a draft after the source pack and makes it active. The source stays unchanged.
EditResult addCopy(ui::SoundpackWorkspace& workspace, const ui::FixturePack& source, const juce::String& name)
{
    auto copy = source;
    copy.item.id = newPackId(workspace, source.item.id);
    copy.item.name = name;
    copy.item.status = ui::PackStatus::Draft;
    copy.item.checked = false;
    workspace.activePackId = copy.item.id;
    workspace.packs.push_back(std::move(copy));
    return EditResult::Changed;
}

EditResult applyLibrary(ui::SoundpackWorkspace& workspace, const ui::LibraryEvent& event)
{
    auto* pack = findPack(workspace, event.packId);

    switch (event.action)
    {
        case ui::LibraryAction::Select:
            if (pack == nullptr)
                return EditResult::Ignored;
            workspace.activePackId = event.packId;
            workspace.presetSearch.clear();
            return EditResult::Changed;
        case ui::LibraryAction::Check:
            if (pack == nullptr)
                return EditResult::Ignored;
            pack->item.checked = event.checked;
            return EditResult::Changed;
        case ui::LibraryAction::New:
        {
            ui::FixturePack draft;
            draft.item.id = newPackId(workspace, "pack");
            draft.item.name = "Untitled Pack " + juce::String(workspace.packs.size() + 1);
            workspace.activePackId = draft.item.id;
            workspace.packs.push_back(std::move(draft));
            return EditResult::Changed;
        }
        case ui::LibraryAction::Duplicate:
            return pack != nullptr ? addCopy(workspace, *pack, pack->item.name + " Copy") : EditResult::Ignored;
        case ui::LibraryAction::Delete:
        {
            if (pack == nullptr)
                return EditResult::Ignored;
            const auto index = static_cast<std::size_t>(pack - workspace.packs.data());
            const auto wasActive = workspace.activePackId == event.packId;
            workspace.packs.erase(workspace.packs.begin() + static_cast<std::ptrdiff_t>(index));
            // The next pack becomes active, so the details do not go empty while packs remain.
            if (wasActive)
                workspace.activePackId = workspace.packs.empty()
                                           ? juce::String()
                                           : workspace.packs[std::min(index, workspace.packs.size() - 1)].item.id;
            return EditResult::Changed;
        }
        case ui::LibraryAction::Import:
        {
            // Phase 2 opens no file. Import adds a copy of the first fixture pack.
            const auto fixture = ui::soundpackWorkspaceFixture();
            return addCopy(workspace, fixture.packs.front(), "Imported Pack");
        }
    }

    return EditResult::Ignored;
}

EditResult applyPresets(ui::SoundpackWorkspace& workspace, const ui::PresetListEvent& event)
{
    if (event.action == ui::PresetAction::Search)
    {
        workspace.presetSearch = event.text;
        return EditResult::Changed;
    }

    auto* pack = findPack(workspace, event.packId);
    if (pack == nullptr || event.action == ui::PresetAction::AddFromFile)
        return EditResult::Ignored;

    for (auto& preset : pack->presets)
    {
        if (!event.presetIds.contains(preset.id))
            continue;

        if (event.action == ui::PresetAction::Check)
            preset.checked = event.checked;
        else
            preset.type = event.type;
    }

    return EditResult::Changed;
}
} // namespace

EditorViewState makeEditorViewState()
{
    EditorViewState state;
    for (const auto& spec : ui::controlCatalog())
        if (spec.placement != ui::ControlPlacement::Hidden)
            state.values[ui::specText(spec.schemaId)] = spec.fixtureValue;

    state.synth = ui::synthStructureFixture();
    state.workspace = ui::soundpackWorkspaceFixture();
    return state;
}

EditResult applyControl(EditorViewState& state, const ui::ControlEvent& event)
{
    if (!storesGesture(event.gesture))
        return EditResult::Ignored;

    if (ui::findControl(event.id.toStdString()) != nullptr)
    {
        state.values[event.id] = event.value;
        return changed(state);
    }

    // A connection row control has the ID of its connection with a field suffix.
    auto& modulation = state.synth.modulation;
    for (auto& connection : modulation.connections)
    {
        if (event.id == connection.id + ".source")
            connection.source = juce::roundToInt(event.value);
        else if (event.id == connection.id + ".destination")
            connection.destination = juce::roundToInt(event.value);
        else if (event.id == connection.id + ".weight")
            connection.weight = event.value;
        else
            continue;

        modulation.modified = true;
        return changed(state);
    }

    return EditResult::Ignored;
}

EditResult applySynthAction(EditorViewState& state, const ui::SynthPageAction& action)
{
    if (std::holds_alternative<ui::RenameMacro>(action) || std::holds_alternative<ui::SetKeytrackingMode>(action))
        return EditResult::Ignored;
    if (const auto* control = std::get_if<ui::ControlEvent>(&action))
        return applyControl(state, *control);

    if (const auto* pad = std::get_if<ui::XyEvent>(&action))
    {
        if (!storesGesture(pad->gesture) || pad->id != state.synth.macroPad.id)
            return EditResult::Ignored;

        state.synth.macroPad.x = pad->x;
        state.synth.macroPad.y = pad->y;
        return changed(state);
    }

    const auto& node = std::get<ui::NodeEvent>(action);
    if (!storesGesture(node.gesture))
        return EditResult::Ignored;

    for (auto& curve : state.synth.modulation.curves)
        if (curve.id == node.id && moveNode(curve.points, node))
        {
            state.synth.modulation.modified = true;
            return changed(state);
        }

    for (auto& curve : state.synth.keytracking)
        if (curve.id == node.id && moveNode(curve.points, node))
        {
            state.synth.keytrackingModified = true;
            return changed(state);
        }

    return EditResult::Ignored;
}

EditResult applyInstallAction(EditorViewState& state, const ui::InstallPageAction& action)
{
    auto& workspace = state.workspace;

    if (const auto* library = std::get_if<ui::LibraryEvent>(&action))
        return applyLibrary(workspace, *library);

    if (const auto* presets = std::get_if<ui::PresetListEvent>(&action))
        return applyPresets(workspace, *presets);

    if (const auto* details = std::get_if<ui::PackDetailsEvent>(&action))
    {
        auto* pack = findPack(workspace, details->packId);
        if (pack == nullptr)
            return EditResult::Ignored;

        auto value = details->text.trim();
        juce::String* field = nullptr;
        switch (details->action)
        {
            case ui::PackDetailsAction::Rename:
                if (value.isEmpty())
                    return EditResult::Ignored;
                field = &pack->item.name;
                break;
            case ui::PackDetailsAction::SetManifestId:
                field = &pack->manifestId;
                break;
            case ui::PackDetailsAction::SetVersion:
                field = &pack->version;
                break;
            case ui::PackDetailsAction::SetAuthor:
                field = &pack->author;
                break;
            case ui::PackDetailsAction::SetDescription:
                // The description keeps its line breaks and spaces.
                value = details->text;
                field = &pack->description;
                break;
            case ui::PackDetailsAction::SavePack:
                // A Save Pack for an old revision must not mark a newer edit as saved.
                if (details->revision != pack->revision)
                    return EditResult::Ignored;
                pack->savedRevision = pack->revision;
                return EditResult::Changed;
            case ui::PackDetailsAction::SelectImage:
            case ui::PackDetailsAction::Crop:
                return EditResult::Ignored;
        }

        // An edit that stores the same value, for example a trailing space, is not a new draft revision.
        if (field == nullptr || *field == value)
            return EditResult::Ignored;

        *field = value;
        ++pack->revision;
        return EditResult::Changed;
    }

    const auto& target = std::get<ui::InstallTargetEvent>(action);
    if (target.action != ui::InstallAction::SetPolicy)
        return EditResult::Ignored;

    workspace.policy = target.policy;
    return EditResult::Changed;
}
} // namespace solstice::app
