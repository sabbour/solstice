#include "PerformanceParameters.h"

#include <array>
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

    const std::array<std::string_view, 6> names {
        "Synth Macro 1",
        "Synth Macro 2",
        "Synth Macro 3",
        "Synth Macro 4",
        "Synth Macro 5",
        "Volume"};
    const std::array<PerformanceParameter*, 6> slots {
        &result.macro1,
        &result.macro2,
        &result.macro3,
        &result.x,
        &result.y,
        &result.level};

    for (std::size_t slot = 0; slot < names.size(); ++slot)
    {
        bool found = false;
        for (const auto& parameter : parameters.parameters)
        {
            if (parameter.name != names[slot])
                continue;
            slots[slot]->index = parameter.index;
            slots[slot]->id = parameter.id;
            found = true;
            break;
        }
        if (! found)
        {
            result.error =
                "VST3 parameter is missing: " + std::string (names[slot]) + ".";
            return result;
        }
    }
    return result;
}
} // namespace solstice::host
