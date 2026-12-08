#pragma once

#include "panels/EffectsPage.h"

namespace solstice::gallery::editor
{
/**
 * The values of the loaded EFFECTS state in mock 14. Slot 1 has an enabled
 * Bitcrusher, slot 2 has a bypassed Chorus, and slot 7 has an enabled Room
 * Reverb. The other slots are empty. The Bitcrusher settings use the stored
 * values of the fixture. Any thread can call it. Allocation can throw an
 * exception.
 */
inline ui::ControlValues effectsLoadedValues()
{
    return {
        { "Effect 1 Type", 1.0 },
        { "Effect 1 Enabled", 1.0 },
        { "Effect 2 Type", 4.0 },
        { "Effect 2 Enabled", 0.0 },
        { "Effect 7 Type", 8.0 },
        { "Effect 7 Enabled", 1.0 },
    };
}
} // namespace solstice::gallery::editor
