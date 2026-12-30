#pragma once

#include "InstrumentCatalog.h"
#include "WavetableCatalog.h"

#include "Modulation.h"
#include "Preset.h"
#include "panels/EditorPanelState.h"
#include "panels/SchemaControls.h"
#include "panels/SynthStructure.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::editor
{
/**
 * Returns the MODMATRIX source text of a pop-up source, for example "LFO 1:0".
 * An expression source with a curve lane gives that curve instance, for example
 * "Press 2:0" for lane 1. Without a lane, Glide gives "Glidetracking:0".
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

/**
 * Returns the unconditional route curve lock, or empty text. The selected file is validated later by the planner.
 * Any thread can call it. Allocation can throw an exception.
 */
juce::String routeCurveLock(const preset::PresetDocument& document, std::size_t index);

/** One wavetable that the content selector lists: the WAVETABLE id and the name to store. */
struct WavetableChoice
{
    std::string id;
    std::optional<std::string> name;
};

/**
 * One sample instrument that the content selector lists: the hyphenated SAMPLER UUID and the name to store.
 * available is false for a stored instrument that has no local .roliinstrument file.
 */
struct InstrumentChoice
{
    std::string uuid;
    std::string name;
    bool available = true;
};

/**
 * One projected MPE Expression curve: the stored block name, for example "GLIDE0", and the stored value range that
 * graph space 0 to 1 shows. The same range applies to x and y. A SLIDE curve with points uses the range of its first
 * stored end point: x="0.0" gives 0 to 1 and x="-1.0" gives -1 to 1. Only an empty SLIDE curve uses the Slide mode.
 */
struct ExpressionChoice
{
    std::string curve;
    double minimum = 0.0;
    double maximum = 1.0;
};

/**
 * Returns a stored Expression decimal token in the graph space of choice. A
 * value outside the stored range gives the nearest end, 0 or 1. Pure
 * function. Any thread can call it. Allocation can throw an exception.
 */
[[nodiscard]] double expressionGraphValue(const ExpressionChoice& choice, const std::string& token);

/**
 * Returns the line that the sound engine plays for curve points in graph space.
 * bends gives the bend of the segment after each point, from -1 to 1. Each
 * sample uses the Expression evaluator when expression is true and the route evaluator otherwise.
 * A curve without a bend, or points that the engine cannot compile, give an
 * empty trace. The graph then draws the segments itself. Pure function. Any
 * thread can call it. Allocation can throw an exception.
 */
[[nodiscard]] std::vector<ui::GraphPoint> curveTrace(const std::vector<ui::GraphPoint>& points,
                                                     const std::vector<double>& bends, bool expression = false);

/**
 * One stored connection that the live marker can follow: the schema ID of its
 * destination knob, its route source lane in synth::LiveDestinationValue::routeInputs,
 * its compiled curve, and its amount in knob travel. Plain data. Any thread can copy it.
 */
struct LiveRoute
{
    std::string field;
    std::size_t input = 0;
    synth::ModulationCurve curve;
    double amount = 0.0;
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
    std::vector<InstrumentChoice> instruments; // one entry for each instrument choice
    std::vector<ExpressionChoice> expression;  // one entry for each 5D curve, in the order of modulation.curves
    std::vector<LiveRoute> liveRoutes;         // each connection with a known source lane and destination knob
};

/**
 * Projects the structure of a document into the editor views. It fills the
 * Mod Matrix rows, the Keytracking curves, the 5D Expression curves, the
 * wavetable and instrument lists, and the stored content names of structure.
 * It sets structuralEdits to editable. It adds the stored PARAM value of each
 * setting of each loaded effect to values, with the ID "Effect N <setting>".
 * It sets the modulation span of each field in values that a route modulates.
 * Each route adds its amount times the lowest and the highest curve output in
 * the source's reachable range, in knob travel. Level and polarity settings
 * limit LFO, envelope, and Multi-mod ranges. A source that the engine reads as
 * bipolar, for example a bipolar LFO or Glide, uses 2 * curve - 1, so the span
 * matches the live marker. The span has the dimension of its
 * gesture sources, or None for a mix of dimensions or a source that is not a
 * gesture. A field that no route modulates has no span.
 * wavetables and instruments are the local catalogs that the content selector
 * lists. A stored wavetable or instrument that is not in its catalog goes at
 * the end. A stored instrument that is not local is not available. The
 * function clears the source previews, because the document does not supply
 * them. It reads the macro names from the MacroDescriptions block of the
 * document. A macro with no stored name gets no entry, so its knob shows its
 * default label.
 *
 * The connection ID of row i is "route.i". The Keytracking curve ID is
 * "keytracking.N" with N one-based. The Expression curve ID is
 * "expression.<block>", for example "expression.GLIDE0". An empty stored
 * Expression curve shows its two linear end points. Pure function over the
 * arguments. Call it on one thread at a time for one structure. Allocation can
 * throw an exception.
 */
StructureChoices projectStructure(const preset::PresetDocument& document,
                                  const std::vector<WavetableEntry>& wavetables,
                                  const std::vector<InstrumentEntry>& instruments, bool editable,
                                  ui::SynthStructure& structure, ui::ControlValues& values,
                                  std::uint64_t revision = 0, std::uint64_t generation = 0);
} // namespace solstice::editor
