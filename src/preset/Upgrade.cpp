#include "Preset.h"

#include <algorithm>
#include <array>
#include <cstddef>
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

    for (const Diagnostic& item : document.diagnostics())
    {
        if (item.code == "invalid-version"
            || item.code == "missing-root-attribute"
            || item.code == "invalid-effect-slot"
            || item.code == "missing-block")
            continue;
        return {nullptr, {item}};
    }

    if ((document.version().valueSpan.start == 0 && document.version().valueSpan.end == 0)
        || (document.uuid().valueSpan.start == 0 && document.uuid().valueSpan.end == 0)
        || (document.tags().valueSpan.start == 0 && document.tags().valueSpan.end == 0))
    {
        return failure("missing-root-attribute",
            "Root must include version, uuid, and tags attributes.");
    }

    std::size_t effectChainCount = 0;
    const TopLevelBlock* effectChainBlock = nullptr;
    for (const TopLevelBlock& block : document.blocks())
    {
        if (block.name == "EFFECT_CHAIN")
        {
            ++effectChainCount;
            effectChainBlock = &block;
        }
    }
    if (effectChainCount != 1 || effectChainBlock == nullptr)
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

    const std::string& bytes = *document.bytes();
    const std::size_t tailOffset = rootInsertionOffset(bytes);
    if (tailOffset == std::string::npos)
        return failure("unbalanced-root", "EQUATOR_PRESET closing tag is missing.");

    std::vector<Edit> edits;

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

    if (!tailInsertions.empty())
        edits.push_back({tailOffset, tailOffset, std::move(tailInsertions), "EQUATOR_PRESET.defaults", ""});

    std::sort(edits.begin(), edits.end(), [](const Edit& left, const Edit& right) {
        if (left.start != right.start)
            return left.start < right.start;
        return left.end < right.end;
    });

    for (std::size_t index = 1; index < edits.size(); ++index)
    {
        if (edits[index].start < edits[index - 1].end
            || (edits[index].start == edits[index - 1].start && edits[index].end == edits[index - 1].end))
        {
            return failure("overlap", "Upgrade edits overlap.", edits[index].start);
        }
    }

    std::string candidate;
    candidate.reserve(bytes.size() + 512);
    std::size_t cursor = 0;
    for (const Edit& edit : edits)
    {
        candidate.append(bytes, cursor, edit.start - cursor);
        candidate.append(edit.replacement);
        cursor = edit.end;
    }
    candidate.append(bytes, cursor, bytes.size() - cursor);

    ParseResult parsed = parse(std::move(candidate));
    if (!parsed.valid())
        return {nullptr, parsed.diagnostics()};

    return {std::move(parsed.document), {}};
}

} // namespace solstice::preset
