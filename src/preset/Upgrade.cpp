#include "Preset.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace solstice::preset
{

bool UpgradeResult::valid() const
{
    return document && diagnostics.empty();
}

namespace
{

bool isSupportedOlderVersion(std::string_view version)
{
    static constexpr std::array<std::string_view, 5> supported = {
        "2.0.6",
        "2.0.7",
        "2.0.8",
        "2.0.9",
        "2.0.10",
    };
    return std::find(supported.begin(), supported.end(), version) != supported.end();
}

std::string detectNewline(const std::string& bytes, std::size_t offset)
{
    const std::size_t cr = bytes.find("\r\n", offset);
    const std::size_t lf = bytes.find('\n', offset);
    if (cr != std::string::npos && (lf == std::string::npos || cr == lf - 1))
        return "\r\n";
    return "\n";
}

std::size_t rootInsertionOffset(const std::string& bytes)
{
    const std::size_t close = bytes.rfind("</EQUATOR_PRESET>");
    if (close == std::string::npos)
        return std::string::npos;
    std::size_t line = close;
    while (line > 0 && bytes[line - 1] != '\r' && bytes[line - 1] != '\n')
        --line;
    return line;
}

std::string detectBlockIndent(const PresetDocument& document)
{
    const std::string& bytes = *document.bytes();
    if (!document.blocks().empty())
    {
        const std::size_t start = document.blocks().front().span.start;
        std::size_t lineStart = start;
        while (lineStart > 0 && bytes[lineStart - 1] != '\r' && bytes[lineStart - 1] != '\n')
            --lineStart;
        const std::string indent = bytes.substr(lineStart, start - lineStart);
        if (indent.find_first_not_of(" \t") == std::string::npos)
            return indent;
    }
    return "  ";
}

std::size_t findTagEnd(const std::string& bytes, std::size_t start)
{
    bool quoted = false;
    for (std::size_t cursor = start + 1; cursor < bytes.size(); ++cursor)
    {
        const char character = bytes[cursor];
        if (character == '"')
            quoted = !quoted;
        else if (character == '>' && !quoted)
            return cursor + 1;
    }
    return std::string::npos;
}

std::size_t tagAttributeInsertOffset(const std::string& bytes, std::size_t tagEnd)
{
    std::size_t cursor = tagEnd - 1;
    while (cursor > 0 && (bytes[cursor - 1] == ' ' || bytes[cursor - 1] == '\t'
        || bytes[cursor - 1] == '\r' || bytes[cursor - 1] == '\n'))
        --cursor;
    if (cursor > 0 && bytes[cursor - 1] == '/')
        --cursor;
    return cursor;
}

std::size_t findRootTagStart(const std::string& bytes)
{
    std::size_t cursor = 0;
    while (cursor < bytes.size())
    {
        const std::size_t start = bytes.find("<EQUATOR_PRESET", cursor);
        if (start == std::string::npos)
            return std::string::npos;
        const std::size_t after = start + std::string_view("<EQUATOR_PRESET").size();
        if (after < bytes.size() && (bytes[after] == ' ' || bytes[after] == '\t'
            || bytes[after] == '\r' || bytes[after] == '\n' || bytes[after] == '>'
            || bytes[after] == '/'))
            return start;
        cursor = after;
    }
    return std::string::npos;
}

void appendEffectSlotFixes(const std::string& bytes, std::size_t chainStart, std::size_t chainEnd,
    std::vector<Edit>& edits)
{
    std::size_t cursor = chainStart;
    while (cursor < chainEnd)
    {
        const std::size_t start = bytes.find("<EFFECT_SLOT", cursor);
        if (start == std::string::npos || start >= chainEnd)
            break;
        const std::size_t tagEnd = findTagEnd(bytes, start);
        if (tagEnd == std::string::npos || tagEnd > chainEnd)
            break;

        const std::string_view tag(bytes.data() + start, tagEnd - start);
        const bool hasCategoryId = tag.find(" categoryId=\"") != std::string_view::npos;
        const bool hasModified = tag.find(" modified=\"") != std::string_view::npos;
        if (!hasCategoryId || !hasModified)
        {
            std::string addition;
            if (!hasCategoryId)
                addition += " categoryId=\"0\"";
            if (!hasModified)
                addition += " modified=\"0\"";
            const std::size_t insertAt = tagAttributeInsertOffset(bytes, tagEnd);
            edits.push_back({insertAt, insertAt, std::move(addition), "EFFECT_SLOT.attributes", ""});
        }
        cursor = tagEnd;
    }
}

std::string defaultMultiModInstanceBlock(std::string_view name, const std::string& indent,
    const std::string& lineEnd)
{
    std::string out;
    out += indent + "<" + std::string(name) + ">" + lineEnd;
    out += indent + "  <CURVE_STATE>" + lineEnd;
    out += indent + "    <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>" + lineEnd;
    out += indent + "    <NODE x=\"0.5\" y=\"1.0\" coef=\"0.0\"/>" + lineEnd;
    out += indent + "    <NODE x=\"1.0\" y=\"0.0\"/>" + lineEnd;
    out += indent + "  </CURVE_STATE>" + lineEnd;
    out += indent + "</" + std::string(name) + ">" + lineEnd;
    return out;
}

std::string defaultMultiModBlock(const std::string& indent, const std::string& lineEnd)
{
    std::string out;
    out += indent + "<MULTI_MOD>" + lineEnd;
    out += indent + "  <MM_INSTANCE1 uuid=\"2c3242cb5f0c4330afde27ec6bf0a906\" modified=\"0\"/>" + lineEnd;
    out += indent + "  <MM_INSTANCE2 uuid=\"2c3242cb5f0c4330afde27ec6bf0a906\" modified=\"0\"/>" + lineEnd;
    out += indent + "</MULTI_MOD>" + lineEnd;
    return out;
}

bool hasBlock(const PresetDocument& document, std::string_view name)
{
    return std::any_of(document.blocks().begin(), document.blocks().end(),
        [name](const TopLevelBlock& block) { return block.name == name; });
}

bool hasParameter(const PresetDocument& document, std::string_view id)
{
    return std::any_of(document.parameters().begin(), document.parameters().end(),
        [id](const ParameterRecord& param) { return param.id == id; });
}

bool allowedMathDuplicate(std::string_view version, std::string_view id)
{
    constexpr std::string_view prefix = "Math ";
    if (id.size() <= prefix.size() + 1U
        || id.substr(0, prefix.size()) != prefix
        || id[prefix.size()] < '1' || id[prefix.size()] > '4'
        || id[prefix.size() + 1U] != ' ')
        return false;
    const std::string_view suffix = id.substr(prefix.size() + 2U);
    if (suffix == "Quantise Resolution")
        return version == "2.0.6" || version == "2.0.9";
    if (version != "2.0.9" || id[prefix.size()] != '1')
        return false;
    return suffix == "Mode" || suffix == "Lag Amount" || suffix == "Source 1 Amount";
}

bool allowedSamplerDuplicate(std::string_view version, std::string_view id)
{
    return version == "2.0.9"
        && (id == "Source 3 Sampler Start Offset"
            || id == "Source 4 Sampler Start Offset");
}

bool removableRecord(const std::string& bytes, const ParameterRecord& record)
{
    if (record.tagSpan.start < record.span.start || record.tagSpan.end > record.span.end)
        return false;
    for (std::size_t index = record.span.start; index < record.span.end; ++index)
    {
        if (index >= record.tagSpan.start && index < record.tagSpan.end)
            continue;
        const char value = bytes[index];
        if (value != ' ' && value != '\t' && value != '\r' && value != '\n')
            return false;
    }
    return true;
}

std::optional<ByteSpan> removableTagLine(
    const std::string& bytes, const ByteSpan& tag, std::string_view expected)
{
    if (tag.end <= tag.start || bytes.substr(tag.start, tag.end - tag.start) != expected)
        return std::nullopt;
    std::size_t start = tag.start;
    while (start > 0 && bytes[start - 1] != '\r' && bytes[start - 1] != '\n')
        --start;
    std::size_t end = tag.end;
    if (end < bytes.size() && bytes[end] == '\r')
        ++end;
    if (end < bytes.size() && bytes[end] == '\n')
        ++end;
    for (std::size_t index = start; index < end; ++index)
    {
        if (index >= tag.start && index < tag.end)
            continue;
        const char value = bytes[index];
        if (value != ' ' && value != '\t' && value != '\r' && value != '\n')
            return std::nullopt;
    }
    return ByteSpan {start, end};
}

std::optional<double> parameterNumber(
    const PresetDocument& document, std::string_view id)
{
    const auto found = std::find_if(document.parameters().begin(), document.parameters().end(),
        [id](const ParameterRecord& parameter) { return parameter.id == id; });
    return found == document.parameters().end()
        ? std::nullopt
        : parseStoredNumber(found->value.value);
}

// Returns the 2.0.11 Big Reverb ID for an older "Effect N Reverb2 <setting>" ID, or an empty string.
std::string bigReverbId(std::string_view id)
{
    static constexpr std::string_view effect = "Effect ";
    static constexpr std::string_view reverb2 = " Reverb2 ";
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 10> settings = {{
        {"Room Size", "Room Size"},
        {"Decay", "Decay"},
        {"Density", "Density"},
        {"Damping Gain", "Damping Gain"},
        {"Damping Frequency", "Damping Frequency"},
        {"Pre Delay", "Pre Delay"},
        {"Early Gain", "Early Gain"},
        {"Late Gain", "Late Gain"},
        {"Stereo Width", "Stereo Width"},
        {"Mix", "Dry / Wet"},
    }};
    if (id.substr(0, effect.size()) != effect)
        return {};
    const std::size_t marker = id.find(reverb2, effect.size());
    if (marker == std::string_view::npos || marker == effect.size())
        return {};
    for (std::size_t cursor = effect.size(); cursor < marker; ++cursor)
        if (id[cursor] < '0' || id[cursor] > '9')
            return {};
    const std::string_view setting = id.substr(marker + reverb2.size());
    for (const auto& [older, current] : settings)
        if (setting == older)
            return std::string(id.substr(0, marker)) + " Big Reverb " + std::string(current);
    return {};
}

UpgradeResult failure(std::string code, std::string message, std::size_t offset = 0)
{
    return {nullptr, {{std::move(code), std::move(message), offset}}};
}

} // namespace

bool canUpgradeTo2011(const PresetDocument& document)
{
    return upgradeTo2011(document).valid();
}

UpgradeResult upgradeTo2011(const PresetDocument& document)
{
    if (!document.bytes())
        return failure("missing-document", "Source document has no bytes.");

    const std::string& version = document.version().value;
    if (!isSupportedOlderVersion(version))
    {
        return failure("unsupported-version",
            "Preset version is not supported for upgrade to 2.0.11.",
            document.version().valueSpan.start);
    }

    if ((document.version().valueSpan.start == 0 && document.version().valueSpan.end == 0)
        || (document.uuid().valueSpan.start == 0 && document.uuid().valueSpan.end == 0)
        || (document.tags().valueSpan.start == 0 && document.tags().valueSpan.end == 0))
    {
        return failure("missing-root-attribute",
            "Root must include version, uuid, and tags attributes.");
    }

    const std::string& bytes = *document.bytes();
    std::vector<Edit> edits;
    std::map<std::string, std::vector<const ParameterRecord*>> records;
    for (const auto& parameter : document.parameters())
        records[parameter.id].push_back(&parameter);
    std::set<std::size_t> repairedDuplicates;
    std::set<std::size_t> repairedNumbers;
    std::set<std::string> checkedDuplicates;
    for (const auto& record : document.parameters())
    {
        if (!checkedDuplicates.insert(record.id).second)
            continue;
        const auto& matching = records.at(record.id);
        if (matching.size() < 2U)
            continue;
        const bool mathPair = allowedMathDuplicate(version, record.id);
        const bool samplerPair = allowedSamplerDuplicate(version, record.id);
        if (matching.size() != 2U || (!mathPair && !samplerPair))
            return failure("duplicate-param",
                "A repeated PARAM id is not allowed in this format.",
                matching[1]->idSpan.start);
        for (const auto* parameter : matching)
        {
            if (parameter->attributeCount != 2U)
                return failure("invalid-param",
                    "A repeated compatibility record must contain only id and value.",
                    parameter->tagSpan.start);
            if (!parseStoredNumber(parameter->value.value).has_value())
                return failure("invalid-number",
                    "A repeated compatibility record has an invalid stored number.",
                    parameter->value.valueSpan.start);
            repairedNumbers.insert(parameter->value.valueSpan.start);
        }
        if (samplerPair
            && parseStoredNumber(matching.front()->value.value)
                != parseStoredNumber(matching.back()->value.value))
            return failure("duplicate-param",
                "A repeated sampler offset pair has different values.",
                matching.back()->idSpan.start);
        if (!removableRecord(bytes, *matching.front()))
            return failure("unsupported-structure",
                "A repeated compatibility record cannot be removed without changing unknown bytes.",
                matching.front()->tagSpan.start);
        edits.push_back({
            matching.front()->span.start,
            matching.front()->span.end,
            "",
            "EQUATOR_PRESET.duplicate." + record.id,
            bytes.substr(matching.front()->span.start,
                matching.front()->span.end - matching.front()->span.start),
        });
        repairedDuplicates.insert(matching.back()->idSpan.start);
    }

    const auto emptyReplacement = [](std::string_view id)
        -> std::optional<std::pair<std::size_t, std::string_view>>
    {
        if (id == "Effect 1 Chorus Speed")
            return std::pair {std::size_t {1}, std::string_view {"0.300000011920929"}};
        if (id == "Effect 1 Chorus Stereo Width")
            return std::pair {std::size_t {1}, std::string_view {"0.5"}};
        if (id == "Effect 6 Enabled")
            return std::pair {std::size_t {6}, std::string_view {"0.0"}};
        if (id == "Effect 10 Grain Delay Feedback")
            return std::pair {std::size_t {10}, std::string_view {"0.1500000059604645"}};
        return std::nullopt;
    };
    if (version == "2.0.9")
    {
        for (const auto& parameter : document.parameters())
        {
            if (!parameter.value.value.empty())
                continue;
            const auto replacement = emptyReplacement(parameter.id);
            if (!replacement)
                return failure("invalid-number",
                    "An empty PARAM value has no compatibility default.",
                    parameter.value.valueSpan.start);
            if (parameter.attributeCount != 2U)
                return failure("invalid-param",
                    "An empty compatibility field must contain only id and value.",
                    parameter.tagSpan.start);
            const auto& [slot, token] = *replacement;
            const auto type = parameterNumber(
                document, "Effect " + std::to_string(slot) + " Type");
            const double requiredType = slot == 1 ? 4.0
                : slot == 6 ? 0.0
                : 7.0;
            if (!type || *type != requiredType)
                return failure("invalid-number",
                    "The empty PARAM value does not match its required effect type.",
                    parameter.value.valueSpan.start);
            edits.push_back({
                parameter.value.valueSpan.start,
                parameter.value.valueSpan.end,
                std::string(token),
                "EQUATOR_PRESET.default." + parameter.id,
                "",
            });
            repairedNumbers.insert(parameter.value.valueSpan.start);
        }
    }

    for (const Diagnostic& item : document.diagnostics())
    {
        if (item.code == "invalid-version"
            || item.code == "missing-root-attribute"
            || item.code == "invalid-effect-slot"
            || item.code == "missing-block")
            continue;
        if (item.code == "duplicate-param" && repairedDuplicates.count(item.offset))
            continue;
        if (item.code == "invalid-number" && repairedNumbers.count(item.offset))
            continue;
        return {nullptr, {item}};
    }

    const TopLevelBlock* effectChainBlock = nullptr;
    const TopLevelBlock* redundantEffectChain = nullptr;
    std::size_t effectChainCount = 0;
    for (const TopLevelBlock& block : document.blocks())
    {
        if (block.name == "EFFECT_CHAIN")
        {
            ++effectChainCount;
            if (bytes.substr(block.span.start, block.span.end - block.span.start)
                == "<EFFECT_CHAIN/>")
                redundantEffectChain = &block;
            else
                effectChainBlock = &block;
        }
    }
    std::optional<ByteSpan> redundantEffectLine;
    if (effectChainCount == 2 && effectChainBlock && redundantEffectChain
        && version == "2.0.9"
        && redundantEffectChain->span.start >= effectChainBlock->span.end)
        redundantEffectLine = removableTagLine(
            bytes, redundantEffectChain->span, "<EFFECT_CHAIN/>");
    if (effectChainBlock == nullptr
        || (effectChainCount != 1 && !redundantEffectLine))
    {
        return failure("unsupported-structure",
            "Preset must contain exactly one EFFECT_CHAIN block.");
    }

    const bool allowMissingMultiMod = version == "2.0.6";
    std::set<std::string_view> allowedMissingBlocks;
    if (allowMissingMultiMod)
        allowedMissingBlocks = {"MM_INSTANCE1", "MM_INSTANCE2", "MULTI_MOD"};

    for (const Diagnostic& item : document.diagnostics())
    {
        if (item.code != "missing-block")
            continue;
        bool allowed = false;
        for (std::string_view name : allowedMissingBlocks)
        {
            if (item.message.find(name) != std::string::npos)
            {
                allowed = true;
                break;
            }
        }
        if (!allowed)
            return {nullptr, {item}};
    }

    const std::size_t tailOffset = rootInsertionOffset(bytes);
    if (tailOffset == std::string::npos)
        return failure("unbalanced-root", "EQUATOR_PRESET closing tag is missing.");

    // 1. Upgrade root version attribute to 2.0.11.
    edits.push_back({
        document.version().valueSpan.start,
        document.version().valueSpan.end,
        "2.0.11",
        "EQUATOR_PRESET.version",
        version,
    });

    // 2. Insert description="" on root tag when missing.
    if (document.description().valueSpan.start == 0 && document.description().valueSpan.end == 0)
    {
        const std::size_t rootStart = findRootTagStart(bytes);
        if (rootStart == std::string::npos)
            return failure("missing-root", "EQUATOR_PRESET opening tag is missing.");
        const std::size_t rootEnd = findTagEnd(bytes, rootStart);
        if (rootEnd == std::string::npos)
            return failure("malformed-tag", "EQUATOR_PRESET opening tag is malformed.", rootStart);
        const std::size_t insertAt = tagAttributeInsertOffset(bytes, rootEnd);
        edits.push_back({insertAt, insertAt, " description=\"\"", "EQUATOR_PRESET.description", ""});
    }

    // 3. Complete missing categoryId and modified attributes on EFFECT_SLOT tags.
    appendEffectSlotFixes(bytes, effectChainBlock->span.start, effectChainBlock->span.end, edits);

    // 4. Insert missing 2.0.6 multi-mod blocks and missing Effects Bypass parameter.
    const std::string lineEnd = detectNewline(bytes, tailOffset);
    const std::string indent = detectBlockIndent(document);
    std::string tailInsertions;
    if (redundantEffectLine)
        edits.push_back({
            redundantEffectLine->start,
            redundantEffectLine->end,
            "",
            "EFFECT_CHAIN.redundant",
            bytes.substr(redundantEffectLine->start,
                redundantEffectLine->end - redundantEffectLine->start),
        });
    if (allowMissingMultiMod)
    {
        if (!hasBlock(document, "MM_INSTANCE1"))
            tailInsertions += defaultMultiModInstanceBlock("MM_INSTANCE1", indent, lineEnd);
        if (!hasBlock(document, "MM_INSTANCE2"))
            tailInsertions += defaultMultiModInstanceBlock("MM_INSTANCE2", indent, lineEnd);
        if (!hasBlock(document, "MULTI_MOD"))
            tailInsertions += defaultMultiModBlock(indent, lineEnd);
    }
    if (!hasParameter(document, "Effects Bypass"))
        tailInsertions += indent + "<PARAM id=\"Effects Bypass\" value=\"0.0\"/>" + lineEnd;

    // 5. Copy each older Reverb2 setting to its Big Reverb ID. Format 2.0.11 reads only the
    // Big Reverb IDs, so without the copy Big Reverb uses its defaults. A stored Big Reverb
    // record takes priority, and the Reverb2 record stays unchanged.
    std::set<std::string> copiedIds;
    for (const ParameterRecord& param : document.parameters())
    {
        std::string id = bigReverbId(param.id);
        if (id.empty() || hasParameter(document, id) || !copiedIds.insert(id).second)
            continue;
        const ByteSpan& value = param.value.valueSpan;
        tailInsertions += indent + "<PARAM id=\"" + id + "\" value=\""
            + bytes.substr(value.start, value.end - value.start) + "\"/>" + lineEnd;
    }

    if (!tailInsertions.empty())
        edits.push_back({tailOffset, tailOffset, std::move(tailInsertions), "EQUATOR_PRESET.defaults", ""});

    auto parsed = apply(document, {document.revision(), std::move(edits)});
    if (!parsed.valid())
        return {nullptr, std::move(parsed.diagnostics)};

    return {std::move(parsed.document), {}};
}

} // namespace solstice::preset
