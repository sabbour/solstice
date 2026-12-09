#pragma once

#include "WavetableCatalog.h"

#include "Preset.h"
#include "panels/EditorPanelState.h"
#include "panels/SchemaControls.h"
#include "panels/SynthStructure.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app
{
/**
 * Returns the MODMATRIX source text of a pop-up source, for example "LFO 1:0".
 * A source that has no known document name gives no value. Pure function. Any
 * thread can call it. Allocation can throw an exception.
 */
std::optional<std::string> routeSourceText(const ui::ModulationSourceId& source);

/**
 * Returns the MODMATRIX destination text that modulates a schema ID, for
 * example "Source 1:3" for "Source 1 Pan". The function looks only at the
 * destinations that preset::routeDestinationField maps. Another ID gives no
 * value. Any thread can call it. The first call builds a static table.
 * Allocation can throw an exception.
 */
std::optional<std::string> routeDestinationText(std::string_view field);

/** One wavetable that the content selector lists: the WAVETABLE id and the name to store. */
struct WavetableChoice
{
    std::string id;
    std::optional<std::string> name;
};

/**
 * The document text behind each structural choice of the SYNTH structure. The
 * index of an entry is the choice index that the views send. Plain data. The
 * caller owns it. Allocation can throw an exception.
 */
struct StructureChoices
{
    std::vector<std::string> sources;      // MODMATRIX source text of each Mod Matrix SOURCE choice
    std::vector<std::string> destinations; // MODMATRIX destination text of each DESTINATION choice
    std::vector<double> amountScales;      // the amount scale of each document connection
    std::vector<WavetableChoice> wavetables; // one entry for each content choice
};

/**
 * Projects the structure of a document into the editor views. It fills the
 * Mod Matrix rows, the Keytracking curves, the content list, and the stored
 * content names of structure. It sets structuralEdits to editable. It adds the
 * stored PARAM value of each setting of each loaded effect to values, with the
 * ID "Effect N <setting>". wavetables is the catalog that the content selector
 * lists. A stored wavetable that is not in the catalog goes at the end.
 *
 * The connection ID of row i is "route.i". The Keytracking curve ID is
 * "keytracking.N" with N one-based. Pure function over the arguments. Call it
 * on one thread at a time for one structure. Allocation can throw an exception.
 */
StructureChoices projectStructure(const preset::PresetDocument& document,
                                  const std::vector<WavetableEntry>& wavetables, bool editable,
                                  ui::SynthStructure& structure, ui::ControlValues& values);
} // namespace solstice::app
