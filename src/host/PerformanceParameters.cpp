#include "PerformanceParameters.h"

#include <array>
#include <utility>
#include <string_view>

namespace solstice::host
{
PerformanceParameters findPerformanceParameters (
    const ParameterResult& parameters)
{
    PerformanceParameters result;
    if (! parameters.ok())
    {
        result.error = parameters.error;
        return result;
    }

    const std::array<std::pair<std::string_view, std::int64_t>, 6> identities {{{
        "Synth Macro 1", 659925057},
        {"Synth Macro 2", 659925058},
        {"Synth Macro 3", 659925059},
        {"Synth Macro 4", 659925060},
        {"Synth Macro 5", 659925061},
        {"Volume", 1335647034}}};
    const std::array<PerformanceParameter*, 6> slots {
        &result.macro1,
        &result.macro2,
        &result.macro3,
        &result.x,
        &result.y,
        &result.level};

    for (std::size_t slot = 0; slot < identities.size(); ++slot)
    {
        const auto& [name, id] = identities[slot];
        bool found = false;
        for (const auto& parameter : parameters.parameters)
        {
            if (parameter.name != name || parameter.id != id)
                continue;
            slots[slot]->index = parameter.index;
            slots[slot]->id = parameter.id;
            found = true;
            break;
        }
        if (! found)
        {
            result.error =
                "VST3 parameter is missing: " + std::string (name) + ".";
            return result;
        }
    }
    return result;
}
MpeParameters findMpeParameters (const ParameterResult& parameters)
{
    MpeParameters result;
    const std::array<std::pair<std::string_view, PerformanceParameter*>, 5> slots {{
        {"MPE Enabled", &result.enabled},
        {"MPE Zone Type", &result.zoneType},
        {"MPE Number of Channels", &result.channels},
        {"MIDI First Channel", &result.firstChannel},
        {"MIDI Last Channel", &result.lastChannel}}};
    if (! parameters.ok())
        return result;

    auto found = 0;
    for (const auto& [name, slot] : slots)
        for (const auto& parameter : parameters.parameters)
            if (parameter.name == name)
            {
                slot->index = parameter.index;
                slot->id = parameter.id;
                ++found;
                break;
            }
    result.found = found == static_cast<int> (slots.size());
    return result;
}

std::array<float, 5> mpeParameterValues (const MpeLayout& layout)
{
    const auto channel = [] (int number) { return static_cast<float> (number - 1) / 15.0F; };
    return {
        layout.enabled ? 1.0F : 0.0F,
        layout.upperZone ? 1.0F : 0.0F,
        static_cast<float> (layout.members() - 1) / 14.0F,
        channel (1),
        channel (layout.enabled ? 1 : 16)};
}
} // namespace solstice::host
