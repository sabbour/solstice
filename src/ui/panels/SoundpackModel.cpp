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

    if (model.destination.trim().isEmpty())
        return { false, "Enter a target folder." };

    if (model.destinationError.isNotEmpty())
        return { false, "Correct the target folder." };

    const auto hasError = std::any_of(model.validation.begin(), model.validation.end(),
                                      [](const ValidationModel& result) { return result.tone == StatusTone::Error; });

    if (hasError)
        return { false, "Correct the validation errors." };

    if (model.policy == CollisionPolicy::BackUpAndReplace)
        return { true, "Solstice backs up each existing pack first." };

    return { true, "Solstice skips each existing pack." };
}
} // namespace solstice::ui
