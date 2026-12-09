#pragma once

#include "components/CurveGraph.h"
#include "panels/MacroPad.h"
#include "panels/ModulationEditor.h"
#include "panels/PianoKeytracking.h"

#include <functional>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * One wavetable that a Wavetable source can load. The preview is a fixture
 * shape in graph space. It shows no audio. Plain data. Any thread can make or
 * copy it. It cannot fail.
 */
struct WavetableSlot
{
    juce::String name;
    std::vector<GraphPoint> preview;
};

/**
 * Structural editor data that has no schema field. The SYNTH page reads the
 * source previews, the wavetable list, and the stored content names. The
 * lower workspace reads the macros, the modulation, and the keytracking.
 * Phase 2 fills it from synthStructureFixture. Issue #6 reads it from the
 * preset. Plain data. Any thread can make or copy it. Allocation can throw an
 * exception.
 */
struct SynthStructure
{
    std::vector<std::vector<GraphPoint>> sourcePreviews; // index 0 is Source 1. A missing entry draws a flat line.
    std::vector<WavetableSlot> wavetableSlots;           // the wavetables that the content selector lists
    // The stored content name of each source: index 0 is Source 1. A Wavetable source starts at the wavetable with
    // this name. A Sampler or Granular source shows the name. An empty name shows the first wavetable.
    std::vector<juce::String> sourceContent;
    std::vector<MacroDescription> macroDescriptions;
    XyPadModel macroPad;
    ModulationModel modulation;
    std::vector<KeytrackingCurve> keytracking;
    bool keytrackingModified { false };
    // True when the schema confirms edits for the modulation connections, the 5D curves, and the keytracking
    // curves. The preset format 2.0.11 schema has no edit evidence for these blocks, so they are read-only. The piano still plays.
    bool structureEditable { false };
    // True when the app applies structural edit plans to the open preset: the Mod Matrix rows, the Keytracking
    // points, the source type, and the wavetable choice. The 5D curves still follow structureEditable.
    bool structuralEdits { false };
};

/** Returns the Phase 2 fixture of the SYNTH structure. Any thread can call it. Allocation can throw an exception. */
SynthStructure synthStructureFixture();

/**
 * One edit from the SYNTH page or the lower workspace. A ControlEvent has a
 * schema ID or a modulation connection ID. A NodeEvent has a 5D curve ID or a
 * keytracking curve ID. The views send no XyEvent: the macro pad sends live
 * MacroAction values to the macro callback. The XyEvent alternative stays
 * until the app stops reading it. The view sends the edit on the JUCE message
 * thread. The event is a copy. The receiver can keep it.
 */
using SynthPageAction = std::variant<ControlEvent, NodeEvent, XyEvent>;
/** Receives each edit from the SYNTH page or the lower workspace. The callback must not delete the view. */
using SynthPageCallback = std::function<void(const SynthPageAction&)>;
} // namespace solstice::ui
