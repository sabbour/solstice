#include "Preset.h"
#include "CurveEdits.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace solstice::preset
{
namespace
{

bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool nameStart(unsigned int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':'
        || (c >= 0xC0 && c <= 0xD6) || (c >= 0xD8 && c <= 0xF6)
        || (c >= 0xF8 && c <= 0x2FF) || (c >= 0x370 && c <= 0x37D)
        || (c >= 0x37F && c <= 0x1FFF) || (c >= 0x200C && c <= 0x200D)
        || (c >= 0x2070 && c <= 0x218F) || (c >= 0x2C00 && c <= 0x2FEF)
        || (c >= 0x3001 && c <= 0xD7FF) || (c >= 0xF900 && c <= 0xFDCF)
        || (c >= 0xFDF0 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0xEFFFF);
}

bool namePart(unsigned int c)
{
    return nameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'
        || c == 0xB7 || (c >= 0x300 && c <= 0x36F) || (c >= 0x203F && c <= 0x2040);
}

bool xmlCharacter(unsigned int c)
{
    return c == 9 || c == 10 || c == 13 || (c >= 0x20 && c <= 0xD7FF)
        || (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
}

std::optional<unsigned int> codepoint(std::string_view text, std::size_t& i)
{
    if (i == text.size())
        return std::nullopt;
    const auto first = static_cast<unsigned char>(text[i++]);
    if (first < 128)
        return xmlCharacter(first) ? std::optional<unsigned int>(first) : std::nullopt;
    unsigned int code = 0;
    int remaining = 0;
    unsigned int minimum = 0;
    if (first >= 0xC2 && first <= 0xDF)
    {
        code = first & 0x1F; remaining = 1; minimum = 0x80;
    }
    else if (first >= 0xE0 && first <= 0xEF)
    {
        code = first & 0x0F; remaining = 2; minimum = 0x800;
    }
    else if (first >= 0xF0 && first <= 0xF4)
    {
        code = first & 0x07; remaining = 3; minimum = 0x10000;
    }
    else
        return std::nullopt;
    while (remaining-- > 0)
    {
        if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
            return std::nullopt;
        code = (code << 6) | (static_cast<unsigned char>(text[i++]) & 0x3F);
    }
    return code >= minimum && xmlCharacter(code) ? std::optional<unsigned int>(code) : std::nullopt;
}

bool utf8(std::string_view text, std::size_t& offset)
{
    for (std::size_t i = 0; i < text.size();)
    {
        offset = i;
        if (!codepoint(text, i))
            return false;
    }
    return true;
}

bool scanName(std::string_view text, std::size_t& cursor, std::size_t end)
{
    const auto part = text.substr(0, end);
    const auto start = cursor;
    auto next = cursor;
    const auto first = codepoint(part, next);
    if (!first || !nameStart(*first))
        return false;
    cursor = next;
    while (cursor < end)
    {
        next = cursor;
        const auto code = codepoint(part, next);
        if (!code || !namePart(*code))
            break;
        cursor = next;
    }
    return cursor > start;
}

std::optional<unsigned int> entity(std::string_view text, std::size_t& i)
{
    const auto start = ++i;
    while (i < text.size() && text[i] != ';' && text[i] != '<' && text[i] != '&')
        ++i;
    if (i == text.size() || text[i] != ';')
        return std::nullopt;
    const auto token = text.substr(start, i - start);
    ++i;
    if (token == "amp") return '&';
    if (token == "lt") return '<';
    if (token == "gt") return '>';
    if (token == "quot") return '"';
    if (token == "apos") return '\'';
    if (token.size() < 2 || token[0] != '#')
        return std::nullopt;
    std::size_t at = 1;
    unsigned int base = 10;
    if (token[at] == 'x')
    {
        base = 16;
        ++at;
    }
    if (at == token.size())
        return std::nullopt;
    unsigned int value = 0;
    for (; at < token.size(); ++at)
    {
        const char c = token[at];
        const unsigned int digit = c >= '0' && c <= '9' ? static_cast<unsigned int>(c - '0')
            : c >= 'a' && c <= 'f' ? static_cast<unsigned int>(c - 'a' + 10)
            : c >= 'A' && c <= 'F' ? static_cast<unsigned int>(c - 'A' + 10) : 16;
        if (digit >= base || value > (0x10FFFF - digit) / base)
            return std::nullopt;
        value = value * base + digit;
    }
    return xmlCharacter(value) ? std::optional<unsigned int>(value) : std::nullopt;
}

void appendCodepoint(std::string& text, unsigned int code)
{
    if (code < 0x80)
        text += static_cast<char>(code);
    else if (code < 0x800)
    {
        text += static_cast<char>(0xC0 | (code >> 6));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
    else if (code < 0x10000)
    {
        text += static_cast<char>(0xE0 | (code >> 12));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
    else
    {
        text += static_cast<char>(0xF0 | (code >> 18));
        text += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
}

std::string decoded(const AttributeValue& value)
{
    std::string text;
    for (std::size_t i = 0; i < value.value.size();)
    {
        if (value.value[i] == '&')
        {
            const auto code = entity(value.value, i);
            if (code)
                appendCodepoint(text, *code);
        }
        else if (value.value[i] == '\r')
        {
            text += ' ';
            ++i;
            if (i < value.value.size() && value.value[i] == '\n')
                ++i;
        }
        else if (value.value[i] == '\n' || value.value[i] == '\t')
        {
            text += ' ';
            ++i;
        }
        else
            text += value.value[i++];
    }
    return text;
}

struct Attribute
{
    std::string name;
    AttributeValue value;
};

struct Tag
{
    std::string name;
    std::vector<Attribute> attributes;
    std::size_t end = 0;
    bool closing = false;
    bool empty = false;
};

const AttributeValue* attribute(const std::vector<Attribute>& attributes, std::string_view name)
{
    const auto found = std::find_if(attributes.begin(), attributes.end(),
        [name](const Attribute& item) { return item.name == name; });
    return found == attributes.end() ? nullptr : &found->value;
}

std::optional<AttributeValue> optional(const std::vector<Attribute>& attributes, std::string_view name)
{
    if (const auto* value = attribute(attributes, name))
        return *value;
    return std::nullopt;
}

struct Entry
{
    std::string name;
    std::size_t start;
    bool knownLeaf = false;
};

class Reader
{
public:
    explicit Reader(std::string bytes) { result.bytes = std::move(bytes); }

    MultiModPreset read()
    {
        std::size_t offset = 0;
        if (!utf8(result.bytes, offset))
        {
            fail("invalid-utf8", "The document contains invalid UTF-8 or XML characters.", offset);
            return std::move(result);
        }
        if (result.bytes.compare(0, 3, "\xEF\xBB\xBF") == 0)
            offset = 3;
        else
            offset = 0;
        while (offset < result.bytes.size())
        {
            if (result.bytes[offset] != '<')
            {
                if (!text(offset))
                    break;
                continue;
            }
            if (result.bytes.compare(offset, 4, "<!--") == 0)
            {
                const auto end = result.bytes.find("-->", offset + 4);
                if (end == std::string::npos
                    || result.bytes.find("--", offset + 4) != end
                    || (end > offset + 4 && result.bytes[end - 1] == '-'))
                {
                    fail("malformed-tag", "The XML comment is invalid.", offset);
                    break;
                }
                offset = end + 3;
                continue;
            }
            if (result.bytes.compare(offset, 2, "<?") == 0)
            {
                const auto end = result.bytes.find("?>", offset + 2);
                if (end == std::string::npos || end == offset + 2)
                {
                    fail("malformed-tag", "The XML instruction is invalid.", offset);
                    break;
                }
                auto targetEnd = offset + 2;
                if (!scanName(result.bytes, targetEnd, end)
                    || (targetEnd < end && !space(result.bytes[targetEnd])))
                {
                    fail("malformed-tag", "The XML instruction target is invalid.", offset);
                    break;
                }
                const auto target = std::string_view(result.bytes).substr(offset + 2, targetEnd - offset - 2);
                if (target == "xml")
                {
                    // The full-preset scanner skips processing instructions; standalone XML must validate this declaration.
                    if (seenRoot || seenDeclaration || !stack.empty() || !declaration(targetEnd, end, offset))
                    {
                        fail("malformed-tag", "The XML declaration is invalid.", offset);
                        break;
                    }
                    seenDeclaration = true;
                }
                else if (target == "XML" || target == "Xml" || target == "xMl" || target == "xmL"
                    || target == "XMl" || target == "xML" || target == "XmL")
                {
                    fail("malformed-tag", "The XML target is reserved.", offset);
                    break;
                }
                offset = end + 2;
                continue;
            }
            if (result.bytes.compare(offset, 9, "<![CDATA[") == 0)
            {
                const auto end = result.bytes.find("]]>", offset + 9);
                if (end == std::string::npos || stack.empty())
                {
                    fail("malformed-tag", "CDATA must end inside the root.", offset);
                    break;
                }
                if (stack.back().knownLeaf && end != offset + 9)
                    fail("invalid-param", "A parameter or node cannot have content.", offset);
                offset = end + 3;
                continue;
            }
            Tag tag;
            std::size_t error = offset;
            if (!scan(offset, tag, error))
            {
                fail("malformed-tag", "The XML tag or attribute is invalid.", error);
                break;
            }
            if (tag.closing)
            {
                if (stack.empty() || stack.back().name != tag.name)
                {
                    fail("unbalanced-tag", "The closing tag does not match the open tag.", offset);
                    break;
                }
                if (stack.size() == 1)
                    result.root->end = tag.end;
                if (stack.size() == 2 && stack.back().name == "CURVE_STATE")
                    result.curve->span.end = tag.end;
                stack.pop_back();
                if (stack.empty())
                    closedRoot = true;
            }
            else
            {
                if (stack.empty())
                {
                    if (seenRoot || tag.name != "MULTI_MOD_PRESET")
                    {
                        fail("invalid-root", "The root must be MULTI_MOD_PRESET.", offset);
                        break;
                    }
                    seenRoot = true;
                    result.root = ByteSpan{offset, tag.end};
                    result.uuid = required(tag, "uuid");
                    result.version = required(tag, "version");
                    result.snapMode = optional(tag.attributes, "snapMode");
                    result.drawMode = optional(tag.attributes, "drawMode");
                    result.gridSize = optional(tag.attributes, "gridSize");
                }
                else if (stack.size() == 1 && tag.name == "PARAM")
                    parameter(tag, offset);
                else if (stack.size() == 1 && tag.name == "CURVE_STATE")
                    curve(tag, offset);
                else if (stack.size() == 2 && stack.back().name == "CURVE_STATE" && tag.name == "NODE")
                    node(tag, offset);

                if (!stack.empty() && stack.back().knownLeaf)
                    fail("invalid-param", "A parameter or node cannot have child elements.", offset);
                if (!tag.empty)
                {
                    const bool leaf = (stack.size() == 1 && tag.name == "PARAM")
                        || (stack.size() == 2 && stack.back().name == "CURVE_STATE" && tag.name == "NODE");
                    stack.push_back({tag.name, offset, leaf});
                }
                else if (stack.empty())
                    closedRoot = true;
            }
            offset = tag.end;
        }
        if (!seenRoot)
            fail("missing-root", "The MULTI_MOD_PRESET root is missing.", 0);
        if (seenRoot && !closedRoot)
            fail("unclosed-tag", "The MULTI_MOD_PRESET root is not closed.", result.root->start);
        if (result.parameters.size() < 10)
            fail("invalid-param-count", "The lane requires at least ten PARAM records.",
                result.root ? result.root->start : 0);
        if (!result.curve)
            fail("missing-curve", "The lane requires one direct CURVE_STATE.", result.root ? result.root->start : 0);
        else if (result.curve->points.size() < 2)
            fail("invalid-multi-mod-node", "The lane curve requires at least two NODE records.", result.curve->span.start);
        return std::move(result);
    }

private:
    MultiModPreset result;
    std::vector<Entry> stack;
    std::set<std::tuple<std::string, std::string, std::string>> keys;
    bool seenRoot = false;
    bool closedRoot = false;
    bool seenDeclaration = false;

    void fail(std::string_view code, std::string_view message, std::size_t offset)
    {
        if (result.diagnostics.empty())
            result.diagnostics.push_back({std::string(code), std::string(message), offset});
    }

    bool declaration(std::size_t cursor, std::size_t end, std::size_t start)
    {
        if (start != (result.bytes.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3U : 0U))
            return false;
        Tag tag;
        std::size_t error = start;
        if (cursor == end || !space(result.bytes[cursor])
            || !scanAttributes(cursor, end, tag, error) || cursor != end || tag.attributes.empty()
            || tag.attributes[0].name != "version")
            return false;
        const auto version = std::string_view(tag.attributes[0].value.value);
        if (version.size() < 3 || version[0] != '1' || version[1] != '.'
            || !std::all_of(version.begin() + 2, version.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return false;
        int previous = 0;
        for (std::size_t i = 1; i < tag.attributes.size(); ++i)
        {
            const auto& item = tag.attributes[i];
            const auto value = std::string_view(item.value.value);
            if (item.name == "encoding" && previous < 1)
            {
                previous = 1;
                if (value.size() != 5 || (value[0] != 'U' && value[0] != 'u')
                    || (value[1] != 'T' && value[1] != 't') || (value[2] != 'F' && value[2] != 'f')
                    || value[3] != '-' || value[4] != '8')
                    return false;
            }
            else if (item.name == "standalone" && previous < 2 && (value == "yes" || value == "no"))
                previous = 2;
            else
                return false;
        }
        return true;
    }

    bool scan(std::size_t start, Tag& tag, std::size_t& error)
    {
        const auto& bytes = result.bytes;
        std::size_t i = start + 1;
        if (i < bytes.size() && bytes[i] == '/')
        {
            tag.closing = true;
            ++i;
        }
        const auto nameOffset = i;
        if (!scanName(bytes, i, bytes.size()))
            return false;
        tag.name = bytes.substr(nameOffset, i - nameOffset);
        while (i < bytes.size() && space(bytes[i]))
            ++i;
        if (tag.closing)
        {
            if (i == bytes.size() || bytes[i] != '>')
                return false;
            tag.end = i + 1;
            return true;
        }
        if (!scanAttributes(i, bytes.size(), tag, error))
            return false;
        if (i < bytes.size() && bytes[i] == '/')
        {
            tag.empty = true;
            ++i;
        }
        if (i == bytes.size() || bytes[i] != '>')
            return false;
        tag.end = i + 1;
        return true;
    }

    bool scanAttributes(std::size_t& i, std::size_t end, Tag& tag, std::size_t& error)
    {
        const auto& bytes = result.bytes;
        while (i < end && space(bytes[i]))
            ++i;
        while (i < end && bytes[i] != '>' && bytes[i] != '/')
        {
            const auto attrStart = i;
            if (!scanName(bytes, i, end))
                return false;
            std::string name = bytes.substr(attrStart, i - attrStart);
            while (i < end && space(bytes[i]))
                ++i;
            if (i == end || bytes[i++] != '=')
                return false;
            while (i < end && space(bytes[i]))
                ++i;
            if (i == end || (bytes[i] != '"' && bytes[i] != '\''))
                return false;
            const char quote = bytes[i++];
            const auto valueStart = i;
            while (i < end && bytes[i] != quote)
            {
                if (bytes[i] == '<')
                {
                    error = i;
                    return false;
                }
                if (bytes[i] == '&')
                {
                    const auto entityStart = i;
                    if (!entity(std::string_view(bytes).substr(0, end), i))
                    {
                        error = entityStart;
                        return false;
                    }
                }
                else
                    ++i;
            }
            if (i == end)
                return false;
            if (std::any_of(tag.attributes.begin(), tag.attributes.end(),
                [&name](const Attribute& item) { return item.name == name; }))
            {
                error = attrStart;
                return false;
            }
            tag.attributes.push_back({std::move(name), {bytes.substr(valueStart, i - valueStart), {valueStart, i}}});
            ++i;
            if (i < end && !space(bytes[i]) && bytes[i] != '>' && bytes[i] != '/')
                return false;
            while (i < end && space(bytes[i]))
                ++i;
        }
        return true;
    }

    bool text(std::size_t& i)
    {
        const auto start = i;
        const auto& bytes = result.bytes;
        while (i < bytes.size() && bytes[i] != '<')
        {
            if (bytes[i] == '&')
            {
                const auto entityStart = i;
                if (!entity(bytes, i))
                {
                    fail("malformed-tag", "The XML entity is invalid.", entityStart);
                    return false;
                }
            }
            else
            {
                if (bytes.compare(i, 3, "]]>") == 0)
                {
                    fail("malformed-tag", "The XML text contains an invalid closing bracket.", i);
                    return false;
                }
                ++i;
            }
        }
        if (stack.empty())
        {
            if (std::any_of(bytes.begin() + static_cast<std::ptrdiff_t>(start),
                bytes.begin() + static_cast<std::ptrdiff_t>(i), [](char c) { return !space(c); }))
            {
                fail("invalid-root", "Only XML whitespace can occur outside the root.", start);
                return false;
            }
        }
        else if (stack.back().knownLeaf && std::any_of(bytes.begin() + static_cast<std::ptrdiff_t>(start),
            bytes.begin() + static_cast<std::ptrdiff_t>(i), [](char c) { return !space(c); }))
            fail("invalid-param", "A parameter or node cannot have content.", start);
        return true;
    }

    std::optional<AttributeValue> required(const Tag& tag, std::string_view name)
    {
        const auto value = optional(tag.attributes, name);
        if (!value || value->value.empty())
            fail("missing-attribute", "A required attribute is missing or empty.",
                value ? value->valueSpan.start : tag.end - 1);
        return value;
    }

    std::optional<double> number(const AttributeValue& value)
    {
        const auto parsed = parseStoredNumber(decoded(value));
        if (!parsed)
            fail("invalid-number", "A parameter or node has an invalid number.", value.valueSpan.start);
        return parsed;
    }

    void parameter(const Tag& tag, std::size_t start)
    {
        auto id = required(tag, "id");
        auto kind = required(tag, "pKind");
        auto subIndex = required(tag, "pSubIndex");
        auto value = required(tag, "value");
        if (value)
            number(*value);
        if (id && kind && subIndex && value)
        {
            if (!keys.emplace(decoded(*id), decoded(*kind), decoded(*subIndex)).second)
                fail("duplicate-param", "A PARAM identity occurs more than once.", id->valueSpan.start);
            result.parameters.push_back({*id, *kind, *subIndex, *value, {start, tag.end}});
        }
    }

    void curve(const Tag& tag, std::size_t start)
    {
        if (result.curve)
        {
            fail("duplicate-curve", "The lane has more than one direct CURVE_STATE.", start);
            return;
        }
        result.curve = MultiModCurveState{{start, tag.end}, {}, optional(tag.attributes, "snapMode"),
            optional(tag.attributes, "drawMode"), optional(tag.attributes, "gridSize")};
    }

    void node(const Tag& tag, std::size_t start)
    {
        auto x = required(tag, "x");
        auto y = required(tag, "y");
        auto coef = optional(tag.attributes, "coef");
        if (!x || !y || !result.curve)
            return;
        const auto xNumber = number(*x);
        const auto yNumber = number(*y);
        std::optional<double> coefNumber;
        if (coef)
            coefNumber = number(*coef);
        if (xNumber && yNumber && (*xNumber < 0 || *xNumber > 1 || *yNumber < 0 || *yNumber > 1))
            fail("invalid-multi-mod-node", "A Multi-mod node is outside 0 to 1.", start);
        if (coef && coefNumber && (*coefNumber < -1 || *coefNumber > 1))
            fail("invalid-multi-mod-node", "A Multi-mod coefficient is outside -1 to 1.", coef->valueSpan.start);
        if (xNumber && !result.curve->points.empty())
        {
            const auto previous = parseStoredNumber(decoded(result.curve->points.back().x));
            if (previous && *xNumber < *previous)
                fail("invalid-multi-mod-node", "Multi-mod node x positions must not decrease.", x->valueSpan.start);
        }
        result.curve->points.push_back({*x, *y, coef, {start, tag.end}});
    }
};

} // namespace

bool MultiModPreset::valid() const
{
    return root.has_value() && diagnostics.empty();
}

MultiModPreset parseMultiModPreset(std::string bytes)
{
    return Reader(std::move(bytes)).read();
}

namespace
{
struct Field
{
    std::string_view id;
    int maximum;
    bool discrete;
};
constexpr Field fields[] = {
    {"Mode", 4, true}, {"Trigger Enabled", 1, true}, {"Release Enabled", 1, true},
    {"Level", 1, false}, {"BPM Sync Enabled", 1, true}, {"Polarity", 1, true},
    {"Frequency", 1, false}, {"Loop Start Position", 1, false},
    {"Loop End Position", 1, false}, {"Sustain Position", 1, false}
};

const MultiModCurve* lane(const PresetDocument& document, std::size_t instance)
{
    if (!document.valid() || instance < 1 || instance > 2)
        return nullptr;
    const MultiModCurve* found = nullptr;
    for (const auto& curve : document.multiModCurves())
    {
        if (curve.instance != instance)
            continue;
        if (found || curve.points.size() < 2 || curve.points.front().x.valueSpan.start < curve.curveStateSpan.start)
            return nullptr;
        found = &curve;
    }
    return found;
}

bool transferable(const MultiModPreset& file)
{
    const auto settings = decodeMultiModSettings(file);
    return settings && file.curve && file.curve->points.size() >= 2 && file.curve->points.size() <= 128
        && (settings->mode != 2 || settings->loopStartPosition < settings->loopEndPosition);
}

// The instrument curve reader needs fixed notation. Keep other decimal tokens exact.
std::string instrumentNumber(const AttributeValue& attribute)
{
    auto text = decoded(attribute);
    if (text.find_first_of("eE") == std::string::npos)
        return text;
    char buffer[350];
    const auto result = std::to_chars(std::begin(buffer), std::end(buffer), *parseStoredNumber(text),
        std::chars_format::fixed);
    return {buffer, result.ptr};
}
} // namespace

std::optional<MultiModSettings> decodeMultiModSettings(const MultiModPreset& document)
{
    if (!document.valid() || !document.version || document.parameters.size() != std::size(fields))
        return std::nullopt;

    const auto version = decoded(*document.version);
    const auto firstKind = version == "2.0.7" || version == "2.0.9" ? 210U
        : version == "2.0.10" || version == "2.0.11" ? 216U : 0U;
    if (firstKind == 0)
        return std::nullopt;

    std::array<double, std::size(fields)> values;
    values.fill(-1.0);
    for (const auto& parameter : document.parameters)
    {
        const auto id = decoded(parameter.id);
        const auto field = std::find_if(std::begin(fields), std::end(fields),
            [&id](const Field& item) { return item.id == id; });
        if (field == std::end(fields))
            return std::nullopt;
        const auto index = static_cast<std::size_t>(field - fields);
        if (values[index] >= 0 || decoded(parameter.pKind) != std::to_string(firstKind + index)
            || decoded(parameter.pSubIndex) != "0")
            return std::nullopt;
        const auto value = parseStoredNumber(decoded(parameter.value));
        if (!value || *value < 0 || *value > field->maximum || (field->discrete && std::floor(*value) != *value))
            return std::nullopt;
        values[index] = *value;
    }
    return MultiModSettings{static_cast<int>(values[0]), values[1] != 0, values[2] != 0,
        values[3], values[4] != 0, values[5] != 0, values[6], values[7], values[8], values[9]};
}

std::optional<std::string> emitMultiModPreset(const MultiModPreset& document)
{
    if (!document.valid())
        return std::nullopt;
    return document.bytes;
}

std::optional<std::string> exportMultiModPreset(const PresetDocument& document, std::size_t instance)
{
    const auto* curve = lane(document, instance);
    if (!curve)
        return std::nullopt;
    const auto prefix = "Multi-mod " + std::to_string(instance) + " ";
    std::string text = "<MULTI_MOD_PRESET uuid=\"" + newPresetUuid() + "\" version=\"2.0.11\">\n";
    for (std::size_t i = 0; i < std::size(fields); ++i)
    {
        const std::string name(fields[i].id);
        const auto id = prefix + name;
        const auto& parameters = document.parameters();
        const auto target = std::find_if(parameters.begin(), parameters.end(),
            [&id](const auto& item) { return item.id == id; });
        if (target == parameters.end())
            return std::nullopt;
        text += "  <PARAM id=\"" + name + "\" pKind=\"" + std::to_string(216 + i)
            + "\" pSubIndex=\"0\" value=\"" + target->value.value + "\"/>\n";
    }
    text += "  <CURVE_STATE>\n";
    for (const auto& point : curve->points)
    {
        text += "    <NODE x=\"" + point.x.value + "\" y=\"" + point.y.value + "\"";
        if (point.coef)
            text += " coef=\"" + point.coef->value + "\"";
        text += "/>\n";
    }
    text += "  </CURVE_STATE>\n</MULTI_MOD_PRESET>\n";
    auto file = parseMultiModPreset(std::move(text));
    if (!transferable(file))
        return std::nullopt;
    return std::move(file.bytes);
}

PlanResult planMultiModLoad(const PresetDocument& document, std::size_t instance, const MultiModPreset& file)
{
    const auto* curve = lane(document, instance);
    if (!curve || !transferable(file))
        return {{}, {{"invalid-multi-mod", "The Multi-mod file or lane is invalid or unsupported."}}};
    const auto prefix = "Multi-mod " + std::to_string(instance) + " ";
    std::vector<Edit> edits;
    for (const auto& item : file.parameters)
    {
        const auto plan = planParamValue(document, prefix + decoded(item.id), instrumentNumber(item.value));
        if (!plan.valid())
            return plan;
        edits.insert(edits.end(), plan.plan.edits.begin(), plan.plan.edits.end());
    }
    std::vector<ModMatrixCurvePoint> points;
    for (const auto& point : file.curve->points)
        points.push_back({instrumentNumber(point.x), instrumentNumber(point.y),
            point.coef ? std::optional<std::string>(instrumentNumber(*point.coef)) : std::nullopt});
    return detail::replaceCurvePoints(document, curve->points, points,
        "MM_INSTANCE" + std::to_string(instance) + ".curve.replace", std::move(edits));
}

} // namespace solstice::preset
