#pragma once

#include "PresetStateAdapter.h"

namespace solstice::host
{
// The probe owns both readbacks. Any thread can compare them. Invalid input returns false.
inline bool rawStateMatches (const LoadedPreset& expected, const LoadedPreset& actual)
{
    if (! expected.error.empty() || ! actual.error.empty()
        || expected.uuid.empty() || actual.uuid != expected.uuid
        || expected.engineNode.empty() || actual.engineNode != expected.engineNode
        || expected.version.empty() || actual.version != expected.version
        || expected.values.empty())
        return false;

    for (const auto& field : expected.values)
        if (actual.values.count (field.first) == 0)
            return false;
    return true;
}
}
