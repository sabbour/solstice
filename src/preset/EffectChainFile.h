#pragma once

#include "Preset.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace solstice::preset
{

/// One unnumbered standalone parameter. The caller owns the strings and spans.
struct ChainParameter
{
    AttributeValue id;
    AttributeValue kind;
    AttributeValue subIndex;
    AttributeValue value;
};

/// One standalone slot. The index is zero-based. The caller owns all values and spans.
struct ChainSlot
{
    std::size_t index = 0;
    AttributeValue category;
    AttributeValue categoryId;
    AttributeValue enabled;
    std::optional<AttributeValue> uuid;
    std::vector<ChainParameter> parameters;
};

/// An immutable-by-convention standalone chain. The caller owns the bytes and all copied values.
/// Values decode XML entities and normalize literal attribute whitespace. Spans refer to the original
/// `bytes`, including entity spelling. Any thread can read it. No operation touches files or the audio thread.
struct EffectChainFile
{
    std::string bytes;
    AttributeValue version;
    AttributeValue uuid;
    AttributeValue routingKind;
    std::vector<ChainSlot> slots;
    std::vector<Diagnostic> diagnostics;

    /// Returns true when the parser found no error. It cannot fail.
    bool valid() const { return diagnostics.empty(); }
};

/// Parses standalone UTF-8 XML without rewriting it. Any thread can call it.
/// The caller owns the result. Malformed input returns diagnostics and untrusted partial data.
/// Allocation exceptions propagate. No host or filesystem state is used.
EffectChainFile parseEffectChainFile(std::string bytes);

/// Returns the exact source bytes of a valid chain, including unknown data and line endings.
/// Any thread can call it. Invalid input returns no value. Allocation exceptions propagate.
std::optional<std::string> emitEffectChainFile(const EffectChainFile& chain);

/// Exports the known slots and settings of a valid 2.0.11 full preset as standalone UTF-8 XML.
/// The caller owns the bytes and supplies a 32-character lowercase hexadecimal chain UUID.
/// Any non-audio thread can call it. Unsupported data returns no value. Allocation exceptions propagate.
std::optional<std::string> emitEffectChain(const PresetDocument& document, const std::string& uuid);

/// Plans all twelve owned slots for a current-format full preset in one revision.
/// The caller owns the plan. Any non-audio thread can call it; allocation exceptions propagate.
/// It rejects unsupported fields, a different routing choice, and routes invalidated by a type change.
/// It preserves routing, bypass, feedback amount, lane gains, routes, slot UUIDs, and unrelated bytes.
PlanResult planEffectChainLoad(const PresetDocument& document, const EffectChainFile& chain);

} // namespace solstice::preset
