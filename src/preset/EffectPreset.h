#pragma once

#include "Preset.h"

#include <optional>
#include <string>
#include <vector>

namespace solstice::preset
{

/// One direct PARAM. Values own their decoded text, in source order.
/// The fields have no slot or power state. Any thread can read them.
struct EffectPresetParameter
{
    std::string id;
    std::string value;
    std::string pKind;
    std::string pSubIndex;
};

/// An immutable-by-convention single effect and its exact UTF-8 bytes.
/// The result owns all data. Any thread can read it. Allocation exceptions propagate.
struct EffectPreset
{
    std::string bytes;
    std::string version;
    std::string uuid;
    std::string category;
    unsigned int categoryId = 0;
    std::string categoryIdText;
    std::vector<EffectPresetParameter> parameters;
};

/// A parsed effect or format errors. Diagnostics use zero-based byte offsets.
/// A failed parse has no effect. The result owns its data and can be read from any thread.
struct EffectPresetResult
{
    std::optional<EffectPreset> effect;
    std::vector<Diagnostic> diagnostics;
    /// Any thread can call this. It returns true only when there is an effect and no errors.
    bool valid() const { return effect.has_value() && diagnostics.empty(); }
};

/// Parses standalone .equatoreffect UTF-8 XML, not a full .equatorpreset.
/// It keeps unknown bytes and returns the first error. It allocates and may run off the audio thread.
EffectPresetResult parseEffectPreset(std::string bytes);

/// Returns the exact source bytes without a rewrite. The caller owns the copy.
/// It allocates and may run off the audio thread. It does not validate a mutated effect.
std::string emitEffectPreset(const EffectPreset& effect);

} // namespace solstice::preset
