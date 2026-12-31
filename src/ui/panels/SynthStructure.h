#pragma once

#include "components/CurveGraph.h"
#include "panels/ContentBrowserModel.h"
#include "panels/MacroPad.h"
#include "panels/ModulationEditor.h"
#include "panels/PianoKeytracking.h"

#include <array>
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
    ContentItem item; // the content browser row. Its name is the slot name.
};

/**
 * One sample instrument that a Sampler or Granular source can load. It is a
 * local .roliinstrument file or an instrument that the preset stores. A
 * stored instrument with no local file has available = false. Plain data.
 * Any thread can make or copy it. It cannot fail.
 */
struct InstrumentSlot
{
    juce::String name;
    bool available { true };
    ContentItem item; // the content browser row. Its name is the slot name.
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
    // this name. A Sampler or Granular source shows the name of its stored instrument. An empty name shows the first
    // wavetable.
    std::vector<juce::String> sourceContent;
    std::vector<InstrumentSlot> instrumentSlots; // the instruments that the content selector lists for a sample source
    // The index in instrumentSlots of the stored instrument of each source: index 0 is Source 1. -1: no instrument.
    std::vector<int> sourceInstrument;
    // The index in wavetableSlots of the stored wavetable of each source: index 0 is Source 1. -1 or a missing entry:
    // the page finds the wavetable by its sourceContent name.
    std::vector<int> sourceWavetable;
    // True when the preset routes Glidetracking (Pitch Bend or Glide) to the coarse pitch of the source: index 0 is
    // Source 1. A missing entry is false.
    std::vector<bool> sourceGlide;
    // The user content folders that the content browser shows. Empty: the browser shows no user folder.
    juce::String userWavetableFolder;
    juce::String userInstrumentFolder;
    std::vector<MacroDescription> macroDescriptions;
    std::uint64_t documentGeneration { 0 };
    XyPadModel macroPad;
    ModulationModel modulation;
    std::vector<KeytrackingCurve> keytracking;
    bool keytrackingModified { false };
    // The line that the sound engine plays for the stored shape of Multi-mod 1 and Multi-mod 2, in graph space. An
    // empty line means that the preset has no shape that the engine can play. The graph then shows only its three handles.
    std::array<std::vector<GraphPoint>, 2> multiModShapes;
    // Stored nodes exclude trace samples and the held values at the graph edges.
    std::array<std::vector<GraphPoint>, 2> multiModNodes;
    // True when the schema confirms edits for the modulation connections, the 5D curves, and the keytracking
    // curves. The preset format 2.0.11 schema has no edit evidence for these blocks, so they are read-only. The piano still plays.
    bool structureEditable { false };
    // True when the app applies structural edit plans to the open preset: the Mod Matrix rows, the Keytracking
    // points, the 5D curve points, the source type, the wavetable choice, and the instrument choice.
    bool structuralEdits { false };
};

/** Returns the Phase 2 fixture of the SYNTH structure. Any thread can call it. Allocation can throw an exception. */
SynthStructure synthStructureFixture();

/** A committed edit to one name. The slot and generation identify its document. The text owns its storage. */
struct RenameMacro
{
    int macro;
    juce::String name;
    std::uint64_t generation;
};

/** A value copy of the one-based curve number and mode. Any thread can copy it without failure. */
struct SetKeytrackingMode
{
    int curve;
    KeytrackingMode mode;
    std::uint64_t generation;
};

/**
 * One edit from the SYNTH page or the lower workspace. A ControlEvent has a
 * schema ID or a modulation connection ID. A NodeEvent has a 5D curve ID or a
 * keytracking curve ID. The views send no XyEvent: the macro pad sends live
 * MacroAction values to the macro callback. The XyEvent alternative stays
 * until the app stops reading it. The view sends the edit on the JUCE message
 * thread. The event is a copy. The receiver can keep it.
 */
using SynthPageAction = std::variant<ControlEvent, NodeEvent, XyEvent, RenameMacro, SetKeytrackingMode>;
/** Receives each edit from the SYNTH page or the lower workspace. The callback must not delete the view. */
using SynthPageCallback = std::function<void(const SynthPageAction&)>;
} // namespace solstice::ui
