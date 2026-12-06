#include "panels/SoundpackModel.h"

#include <algorithm>

namespace solstice::ui
{
namespace
{
const juce::String separator { juce::CharPointer_UTF8(" \xC2\xB7 ") };

juce::String presetFolder(PresetType type)
{
    return type == PresetType::Mpe ? "Equator2\\Presets\\MPE\\" : "Equator2\\Presets\\Standard\\";
}
} // namespace

juce::String presetTypeName(PresetType type)
{
    return type == PresetType::Mpe ? "MPE" : "Standard";
}

std::vector<std::size_t> filterPresets(const std::vector<PresetItem>& presets, const juce::String& searchText)
{
    // Each word of the search text must occur in the name or the type name, so "pad standard" finds Standard pads.
    auto words = juce::StringArray::fromTokens(searchText.trim(), true);
    words.removeEmptyStrings();
    std::vector<std::size_t> matches;

    for (std::size_t index = 0; index < presets.size(); ++index)
    {
        const auto& preset = presets[index];
        const auto haystack = preset.name + " " + presetTypeName(preset.type);
        const auto match = std::all_of(words.begin(), words.end(),
                                       [&haystack](const juce::String& word) { return haystack.containsIgnoreCase(word); });

        if (match)
            matches.push_back(index);
    }

    return matches;
}

juce::String packStatusText(PackStatus status)
{
    switch (status)
    {
        case PackStatus::Draft: return "Draft";
        case PackStatus::Valid: return "Valid";
        case PackStatus::Invalid: return "Invalid";
        case PackStatus::Installing: return "Installing";
        case PackStatus::Installed: return "Installed";
        case PackStatus::Failed: return "Failed";
    }

    return {};
}

StatusTone packStatusTone(PackStatus status)
{
    switch (status)
    {
        case PackStatus::Draft: return StatusTone::Caption;
        case PackStatus::Valid: return StatusTone::Success;
        case PackStatus::Invalid: return StatusTone::Error;
        case PackStatus::Installing: return StatusTone::Information;
        case PackStatus::Installed: return StatusTone::Success;
        case PackStatus::Failed: return StatusTone::Error;
    }

    return StatusTone::Caption;
}

juce::String packContentsText(const PackItem& pack)
{
    return juce::String(pack.mpeCount) + " MPE" + separator + juce::String(pack.standardCount) + " Standard";
}

juce::StringArray checkedPackIds(const SoundpackLibraryModel& library)
{
    juce::StringArray ids;

    for (const auto& pack : library.packs)
        if (pack.checked)
            ids.add(pack.id);

    return ids;
}

bool canChangeActivePack(const SoundpackLibraryModel& library)
{
    if (!library.enabled || library.activePackId.isEmpty())
        return false;

    const auto active = std::find_if(library.packs.begin(), library.packs.end(),
                                     [&library](const PackItem& pack) { return pack.id == library.activePackId; });

    // The install job owns an installing pack. Duplicate and Delete must wait for its result.
    return active != library.packs.end() && active->status != PackStatus::Installing;
}

std::vector<PackageNode> packagePreview(const juce::String& packName,
                                        const std::vector<PresetItem>& presets,
                                        bool hasCoverArt)
{
    const auto name = packName.trim();

    if (name.isEmpty())
        return {};

    // The order follows SOUNDPACK_FORMAT.md: the manifest, CoverArt, then the MPE and Standard folders.
    std::vector<PackageNode> nodes { { name + "\\", 0, true }, { name + ".manifest", 1, false } };

    if (hasCoverArt)
        nodes.push_back({ "CoverArt\\", 1, true });

    // Both preset folders always show, because the target layout always contains them.
    for (const auto type : { PresetType::Mpe, PresetType::Standard })
    {
        nodes.push_back({ presetFolder(type), 1, true });

        for (const auto& preset : presets)
            if (preset.checked && preset.type == type)
                nodes.push_back({ preset.name + ".equatorpreset", 2, false });
    }

    return nodes;
}

juce::String collisionPolicyText(CollisionPolicy policy)
{
    return policy == CollisionPolicy::BackUpAndReplace ? "Back up existing pack and replace" : "Skip existing pack";
}

InstallReadiness installReadiness(const InstallTargetModel& model)
{
    // The first failed rule gives the text, so the user sees the next step and not a list of all problems.
    if (model.installing)
        return { false, "Solstice is installing the selected packs." };

    if (model.selectedPackIds.isEmpty())
        return { false, "Select one or more packs." };

    // The root is read-only, so the text tells the user what is wrong and not how to edit it.
    if (model.destination.trim().isEmpty())
        return { false, "Solstice cannot find the Soundpacks folder." };

    if (model.destinationError.isNotEmpty())
        return { false, "Solve the problem with the target folder." };

    const auto hasError = std::any_of(model.validation.begin(), model.validation.end(),
                                      [](const ValidationModel& result) { return result.tone == StatusTone::Error; });

    if (hasError)
        return { false, "Correct the validation errors." };

    if (model.policy == CollisionPolicy::BackUpAndReplace)
        return { true, "Solstice backs up each existing pack first." };

    return { true, "Solstice skips each existing pack." };
}

juce::String packInstallStateText(PackInstallState state)
{
    switch (state)
    {
        case PackInstallState::Waiting: return "Waiting";
        case PackInstallState::Staging: return "Staging";
        case PackInstallState::BackingUp: return "Backing up";
        case PackInstallState::Installing: return "Installing";
        case PackInstallState::RollingBack: return "Rolling back";
        case PackInstallState::Installed: return "Installed";
        case PackInstallState::Skipped: return "Skipped";
        case PackInstallState::Invalid: return "Invalid";
        case PackInstallState::PreviewChanged: return "Preview changed";
        case PackInstallState::StageFailed: return "Stage error";
        case PackInstallState::RolledBack: return "Rolled back";
        case PackInstallState::RecoveryRequired: return "Recovery required";
    }

    return {};
}

StatusTone packInstallStateTone(PackInstallState state)
{
    switch (state)
    {
        case PackInstallState::Waiting:
        case PackInstallState::Skipped:
            return StatusTone::Caption;
        case PackInstallState::Staging:
        case PackInstallState::BackingUp:
        case PackInstallState::Installing:
            return StatusTone::Information;
        case PackInstallState::RollingBack:
        case PackInstallState::RolledBack:
            return StatusTone::Warning;
        case PackInstallState::Installed:
            return StatusTone::Success;
        case PackInstallState::Invalid:
        case PackInstallState::PreviewChanged:
        case PackInstallState::StageFailed:
        case PackInstallState::RecoveryRequired:
            return StatusTone::Error;
    }

    return StatusTone::Caption;
}

bool isRunningState(PackInstallState state)
{
    return state == PackInstallState::Waiting || state == PackInstallState::Staging
        || state == PackInstallState::BackingUp || state == PackInstallState::Installing
        || state == PackInstallState::RollingBack;
}

juce::String plannedActionText(PlannedAction action)
{
    switch (action)
    {
        case PlannedAction::New: return "New pack";
        case PlannedAction::Replace: return "Replaces installed pack";
        case PlannedAction::Skip: return "Skips installed pack";
        case PlannedAction::Blocked: return "Cannot install";
    }

    return {};
}

StatusTone plannedActionTone(PlannedAction action)
{
    switch (action)
    {
        case PlannedAction::New: return StatusTone::Success;
        case PlannedAction::Replace: return StatusTone::Warning;
        case PlannedAction::Skip: return StatusTone::Caption;
        case PlannedAction::Blocked: return StatusTone::Error;
    }

    return StatusTone::Caption;
}

ConfirmationReadiness confirmationReadiness(const InstallConfirmationModel& model)
{
    ConfirmationReadiness result;
    juce::StringArray unapproved;
    auto blocked = false;

    for (const auto& pack : model.packs)
    {
        blocked = blocked || pack.action == PlannedAction::Blocked;

        if (pack.action == PlannedAction::New || pack.action == PlannedAction::Replace)
            ++result.installCount;

        if (pack.action == PlannedAction::Replace && !pack.approved)
            unapproved.add(pack.name);
    }

    result.buttonText = "Install " + juce::String(result.installCount) + (result.installCount == 1 ? " Pack" : " Packs");

    // The first failed rule gives the text, so the user sees the next step and not a list of all problems.
    if (blocked)
        result.text = "Cancel and correct the packs that cannot install.";
    else if (result.installCount == 0)
        result.text = "All selected packs skip an installed pack. Solstice has nothing to install.";
    else if (unapproved.size() == 1)
        result.text = "Approve the replacement of " + unapproved[0] + " to continue.";
    else if (unapproved.size() > 1)
        result.text = "Approve each replacement to continue.";
    else
        result.text = "Solstice keeps a backup of each pack that it replaces.";

    result.enabled = !blocked && result.installCount > 0 && unapproved.isEmpty();
    return result;
}
} // namespace solstice::ui
