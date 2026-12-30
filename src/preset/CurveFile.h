#pragma once

#include "Preset.h"

#include <optional>
#include <string>
#include <vector>

namespace solstice::preset
{

/// A parsed `.equatorcurve` expression or transfer curve file. The caller owns the bytes and values.
/// Node spans cover each complete NODE element, not its surrounding whitespace.
/// All offsets use the original bytes. The document owns no external references.
/// Known numeric values decode XML entities; their spans still point to the exact source text.
/// The file has no destination slot or route identity. Callers select that separately.
struct CurveFileDocument
{
    std::string bytes;
    std::vector<CurvePoint> nodes;
    std::vector<Diagnostic> diagnostics;
    /// The raw root category when present. It is opaque to the codec and owned by the document.
    std::optional<AttributeValue> category;
    /// The raw root version when present. It is opaque to the codec and owned by the document.
    std::optional<AttributeValue> version;

    /// Returns true for a parsed file with no diagnostics. Any thread can call it; it cannot fail.
    bool valid() const { return parsed_ && diagnostics.empty(); }

private:
    bool parsed_ = false;
    friend CurveFileDocument parseCurveFile(std::string bytes);
};

/// Parses UTF-8 XML without normalizing it. Any non-audio thread can call it.
/// Malformed input returns diagnostics and an invalid document. Allocation exceptions propagate.
/// The result owns its input and does not retain references to it.
CurveFileDocument parseCurveFile(std::string bytes);

/// Returns an exact copy of a valid file, including unknown bytes and metadata.
/// Invalid input returns no value. Any non-audio thread can call it; allocation exceptions propagate.
std::optional<std::string> emitCurveFile(const CurveFileDocument& document);

/// Saves the known nodes of one MPE Expression slot as a 2.0.11 / 5D curve file.
/// The caller owns the result. Any non-audio thread can call it; allocation exceptions propagate.
/// Missing slots, unsupported shapes or unknown target bytes return no value.
std::optional<std::string> emitExpressionCurveFile(const PresetDocument& document, const std::string& curve);

/// Plans a lossless import into a named MPE Expression slot. The caller owns the plan and selects the target.
/// Any non-audio thread can call it; allocation exceptions propagate. Invalid files, unsupported shapes or
/// target combinations return diagnostics and no edits. The file has no source slot identity.
/// Pass a known source slot to disambiguate a nonnegative Glide shape; no source is inferred from the file.
PlanResult planExpressionCurveFileApply(const PresetDocument& document, const std::string& curve,
    const CurveFileDocument& file, std::optional<std::string> source = std::nullopt);

} // namespace solstice::preset
