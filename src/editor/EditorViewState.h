#pragma once

#include "panels/SynthPage.h"

namespace solstice::editor
{
/**
 * Processor-independent state projected for the shared editor pages.
 *
 * The controller owns one value on the JUCE message thread. View models copy
 * values from it. Allocation can throw when a value changes.
 */
struct EditorViewState
{
    ui::ControlValues values;
    ui::SynthStructure synth;
    bool unsaved { false };
};
} // namespace solstice::editor
