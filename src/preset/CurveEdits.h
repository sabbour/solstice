#pragma once

#include "Preset.h"

namespace solstice::preset::detail
{
/// Adds edits for two validated, nonempty curves. Unknown bytes that would be lost return a diagnostic.
/// Any non-audio thread can call it. The plan owns its edits. Allocation errors propagate.
PlanResult replaceCurvePoints(const PresetDocument& document, const std::vector<CurvePoint>& old,
    const std::vector<ModMatrixCurvePoint>& points, const std::string& field, std::vector<Edit> edits);
}
