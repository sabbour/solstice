#include "CurveFile.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace solstice::preset
{
namespace
{

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool digit(char c) { return c >= '0' && c <= '9'; }

bool nameStart(unsigned int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':'
        || (c >= 0xC0 && c <= 0xD6) || (c >= 0xD8 && c <= 0xF6) || (c >= 0xF8 && c <= 0x2FF)
        || (c >= 0x370 && c <= 0x37D) || (c >= 0x37F && c <= 0x1FFF)
        || (c >= 0x200C && c <= 0x200D) || (c >= 0x2070 && c <= 0x218F)
        || (c >= 0x2C00 && c <= 0x2FEF) || (c >= 0x3001 && c <= 0xD7FF)
        || (c >= 0xF900 && c <= 0xFDCF) || (c >= 0xFDF0 && c <= 0xFFFD)
        || (c >= 0x10000 && c <= 0xEFFFF);
}

bool namePart(unsigned int c)
{
    return nameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == 0xB7
        || (c >= 0x300 && c <= 0x36F) || (c >= 0x203F && c <= 0x2040);
}

bool xmlCharacter(unsigned int c)
{
    return c == 9 || c == 10 || c == 13 || (c >= 0x20 && c <= 0xD7FF)
        || (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
}

bool codePoint(std::string_view text, std::size_t& cursor, unsigned int& value)
{
    if (cursor == text.size())
        return false;
    const auto c = static_cast<unsigned char>(text[cursor++]);
    if (c < 0x80)
    {
        value = c;
        return xmlCharacter(c);
    }
    std::size_t count = 0;
    if (c >= 0xC2 && c <= 0xDF) { value = c & 0x1F; count = 1; }
    else if (c >= 0xE0 && c <= 0xEF) { value = c & 0x0F; count = 2; }
    else if (c >= 0xF0 && c <= 0xF4) { value = c & 0x07; count = 3; }
    else return false;
    if (count > text.size() - cursor)
        return false;
    for (std::size_t j = 0; j < count; ++j)
    {
        const auto next = static_cast<unsigned char>(text[cursor++]);
        if ((next & 0xC0) != 0x80)
            return false;
        value = (value << 6) | (next & 0x3F);
    }
    return (count != 2 || value >= 0x800) && (count != 3 || value >= 0x10000) && xmlCharacter(value);
}

bool utf8(std::string_view text, std::size_t& offset)
{
    offset = 0;
    while (offset < text.size())
    {
        auto cursor = offset;
        unsigned int value = 0;
        if (!codePoint(text, cursor, value))
            return false;
        offset = cursor;
    }
    return true;
}

std::string_view view(std::string_view text, std::size_t start, std::size_t end)
{
    return text.substr(start, end - start);
}

struct Tag
{
    std::string_view name;
    std::vector<std::pair<std::string_view, AttributeValue>> attributes;
    bool closing = false;
    bool selfClosing = false;
};

const AttributeValue* attribute(const Tag& tag, std::string_view name)
{
    const auto found = std::find_if(tag.attributes.begin(), tag.attributes.end(),
        [name](const auto& item) { return item.first == name; });
    return found == tag.attributes.end() ? nullptr : &found->second;
}

bool entity(std::string_view text, std::size_t& cursor, unsigned int* decoded = nullptr)
{
    const auto start = ++cursor;
    while (cursor < text.size() && text[cursor] != ';')
    {
        if (text[cursor] == '&' || text[cursor] == '<')
            return false;
        ++cursor;
    }
    if (cursor == text.size())
        return false;
    const auto value = view(text, start, cursor++);
    if (value == "amp" || value == "lt" || value == "gt" || value == "apos" || value == "quot")
    {
        if (decoded)
            *decoded = value == "amp" ? '&' : value == "lt" ? '<' : value == "gt" ? '>'
                : value == "apos" ? '\'' : '"';
        return true;
    }
    if (value.empty() || value[0] != '#')
        return false;
    std::size_t i = 1;
    unsigned int base = 10;
    if (i < value.size() && value[i] == 'x') { base = 16; ++i; }
    if (i == value.size())
        return false;
    unsigned int code = 0;
    for (; i < value.size(); ++i)
    {
        const char c = value[i];
        const unsigned int n = digit(c) ? static_cast<unsigned int>(c - '0')
            : c >= 'a' && c <= 'f' ? static_cast<unsigned int>(c - 'a' + 10)
            : c >= 'A' && c <= 'F' ? static_cast<unsigned int>(c - 'A' + 10) : 16;
        if (n >= base || code > (0x10FFFF - n) / base)
            return false;
        code = code * base + n;
    }
    if (!xmlCharacter(code))
        return false;
    if (decoded)
        *decoded = code;
    return true;
}

bool rawValue(std::string_view text, std::size_t& cursor, char quote)
{
    while (cursor < text.size() && text[cursor] != quote)
    {
        if (text[cursor] == '<')
            return false;
        if (text[cursor] == '&')
        {
            if (!entity(text, cursor))
                return false;
        }
        else
            ++cursor;
    }
    return cursor < text.size();
}

bool name(std::string_view text, std::size_t& cursor, std::string_view& value)
{
    const auto start = cursor;
    auto next = cursor;
    unsigned int code = 0;
    if (!codePoint(text, next, code) || !nameStart(code))
        return false;
    cursor = next;
    while (cursor < text.size())
    {
        next = cursor;
        if (!codePoint(text, next, code) || !namePart(code))
            break;
        cursor = next;
    }
    value = view(text, start, cursor);
    return true;
}

void skip(std::string_view text, std::size_t& cursor)
{
    while (cursor < text.size() && space(text[cursor]))
        ++cursor;
}

bool tag(std::string_view text, std::size_t& cursor, Tag& result)
{
    ++cursor;
    if (cursor < text.size() && text[cursor] == '/')
    {
        result.closing = true;
        ++cursor;
    }
    if (!name(text, cursor, result.name))
        return false;
    while (cursor < text.size())
    {
        const auto beforeSpace = cursor;
        skip(text, cursor);
        if (cursor == text.size())
            return false;
        if (text[cursor] == '>')
        {
            ++cursor;
            return true;
        }
        if (text[cursor] == '/' && !result.closing && cursor + 1 < text.size() && text[cursor + 1] == '>')
        {
            result.selfClosing = true;
            cursor += 2;
            return true;
        }
        if (result.closing || beforeSpace == cursor)
            return false;
        std::string_view key;
        if (!name(text, cursor, key))
            return false;
        skip(text, cursor);
        if (cursor == text.size() || text[cursor++] != '=')
            return false;
        skip(text, cursor);
        if (cursor == text.size() || (text[cursor] != '"' && text[cursor] != '\''))
            return false;
        const char quote = text[cursor++];
        const auto start = cursor;
        if (!rawValue(text, cursor, quote))
            return false;
        const auto end = cursor++;
        if (attribute(result, key))
            return false;
        result.attributes.push_back({key, {std::string(view(text, start, end)), {start, end}}});
    }
    return false;
}

bool decimal(std::string_view value)
{
    std::size_t i = !value.empty() && value[0] == '-' ? 1 : 0;
    const auto start = i;
    while (i < value.size() && digit(value[i]))
        ++i;
    if (i == start)
        return false;
    if (i < value.size() && value[i] == '.')
    {
        const auto fraction = ++i;
        while (i < value.size() && digit(value[i]))
            ++i;
        if (i == fraction)
            return false;
    }
    return i == value.size();
}

bool number(const AttributeValue& value, std::string& decoded)
{
    std::string_view raw = value.value;
    for (std::size_t cursor = 0; cursor < raw.size();)
    {
        if (raw[cursor] == '&')
        {
            unsigned int code = 0;
            if (!entity(raw, cursor, &code) || code > 127)
                return false;
            decoded += static_cast<char>(code);
        }
        else
            decoded += raw[cursor++];
    }
    return decimal(decoded);
}

bool whitespace(std::string_view value)
{
    return std::all_of(value.begin(), value.end(), space);
}

bool reserved(std::string_view name)
{
    return name.size() == 3 && (name[0] == 'x' || name[0] == 'X')
        && (name[1] == 'm' || name[1] == 'M') && (name[2] == 'l' || name[2] == 'L');
}

bool utf8Encoding(std::string_view value)
{
    return (value.size() == 5 && (value[0] == 'u' || value[0] == 'U')
        && (value[1] == 't' || value[1] == 'T') && (value[2] == 'f' || value[2] == 'F')
        && value[3] == '-' && value[4] == '8')
        || (value.size() == 4 && (value[0] == 'u' || value[0] == 'U')
            && (value[1] == 't' || value[1] == 'T') && (value[2] == 'f' || value[2] == 'F')
            && value[3] == '8');
}

bool versionNumber(std::string_view value)
{
    return value.size() > 2 && value[0] == '1' && value[1] == '.'
        && std::all_of(value.begin() + 2, value.end(), digit);
}

class Parser
{
public:
    explicit Parser(CurveFileDocument& document) : result(document), text(document.bytes) {}

    bool parse()
    {
        std::size_t encodingOffset = 0;
        if (!utf8(text, encodingOffset))
        {
            return fail("invalid-encoding", "The file must be UTF-8 XML.", encodingOffset);
        }
        if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF
            && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
            cursor = 3;
        while (cursor < text.size())
        {
            if (text[cursor] != '<')
            {
                const auto start = cursor;
                while (cursor < text.size() && text[cursor] != '<')
                {
                    if (text[cursor] == '&')
                    {
                        if (!entity(text, cursor))
                            return fail("malformed-text", "The entity is invalid.", start);
                    }
                    else if (text[cursor] == ']' && cursor + 2 < text.size()
                        && text[cursor + 1] == ']' && text[cursor + 2] == '>')
                        return fail("malformed-text", "The text contains an invalid closing bracket.", cursor);
                    else
                        ++cursor;
                }
                if (!opaque() && !whitespace(view(text, start, cursor)))
                    return fail("unexpected-text", "Text is not allowed here.", start);
                continue;
            }
            if (text.compare(cursor, 4, "<!--") == 0)
            {
                const auto start = cursor;
                const auto end = text.find("-->", cursor + 4);
                if (end == std::string_view::npos || text.substr(cursor + 4, end - cursor - 4).find("--") != std::string_view::npos
                    || (end > cursor + 4 && text[end - 1] == '-'))
                    return fail("malformed-comment", "The XML comment is invalid.", start);
                cursor = end + 3;
                continue;
            }
            if (text.compare(cursor, 9, "<![CDATA[") == 0)
            {
                const auto start = cursor;
                if (stack.empty())
                    return fail("unexpected-text", "CDATA is not allowed outside the root.", start);
                const auto end = text.find("]]>", cursor + 9);
                if (end == std::string_view::npos)
                    return fail("malformed-text", "CDATA is not closed.", start);
                if (!opaque() && !whitespace(view(text, cursor + 9, end)))
                    return fail("unexpected-text", "Text is not allowed here.", start);
                cursor = end + 3;
                continue;
            }
            if (text.compare(cursor, 2, "<?") == 0)
            {
                if (!instruction())
                    return false;
                continue;
            }
            if (text.compare(cursor, 2, "<!") == 0)
                return fail("unsupported-declaration", "A DTD or another XML declaration is unsupported.", cursor);
            const auto start = cursor;
            Tag item;
            if (!tag(text, cursor, item))
                return fail("malformed-tag", "The XML tag is invalid.", start);
            if (item.closing)
            {
                if (stack.empty() || stack.back().name != item.name)
                    return fail("unbalanced-tag", "The closing tag does not match the open tag.", start);
                auto entry = stack.back();
                if (entry.node)
                    result.nodes[*entry.node].span.end = cursor;
                stack.pop_back();
                if (stack.empty())
                    rootClosed = true;
                continue;
            }
            const bool inOpaque = opaque();
            if (stack.empty())
            {
                if (sawRoot)
                    return fail("duplicate-root", "The file must have one root.", start);
                if (item.name != "EQUATOR_CURVE_PRESET")
                    return fail("invalid-root", "The root must be EQUATOR_CURVE_PRESET.", start);
                sawRoot = true;
                if (const auto* category = attribute(item, "category"))
                    result.category = *category;
                if (const auto* version = attribute(item, "version"))
                    result.version = *version;
            }
            else if (!inOpaque && item.name == "EQUATOR_CURVE_PRESET")
                return fail("invalid-structure", "EQUATOR_CURVE_PRESET cannot nest inside the root.", start);
            else if (!inOpaque && item.name == "CURVE_STATE")
                return fail("invalid-structure", "CURVE_STATE is not a curve file wrapper.", start);
            else if (!inOpaque && item.name == "NODE" && stack.size() != 1)
                return fail("invalid-structure", "NODE must be a direct child of the root.", start);
            if (!inOpaque && item.name == "NODE" && stack.size() == 1)
            {
                const auto* x = attribute(item, "x");
                const auto* y = attribute(item, "y");
                const auto* coef = attribute(item, "coef");
                if (!x || !y)
                    return fail("invalid-node", "NODE requires x and y attributes.", start);
                std::string decodedX, decodedY, decodedCoef;
                if (!number(*x, decodedX))
                    return fail("invalid-number", "NODE x is not a decimal token.", x->valueSpan.start);
                if (!number(*y, decodedY))
                    return fail("invalid-number", "NODE y is not a decimal token.", y->valueSpan.start);
                if (coef && !number(*coef, decodedCoef))
                    return fail("invalid-number", "NODE coef is not a decimal token.", coef->valueSpan.start);
                result.nodes.push_back({
                    {std::move(decodedX), x->valueSpan}, {std::move(decodedY), y->valueSpan},
                    coef ? std::optional<AttributeValue>(AttributeValue{std::move(decodedCoef), coef->valueSpan}) : std::nullopt,
                    {start, cursor}});
                if (!item.selfClosing)
                    stack.push_back({item.name, result.nodes.size() - 1, false});
            }
            else if (!item.selfClosing)
            {
                stack.push_back({item.name, std::nullopt, inOpaque || stack.size() > 1
                    || (item.name != "NODE" && item.name != "CURVE_STATE" && item.name != "EQUATOR_CURVE_PRESET")});
            }
            if (item.selfClosing && stack.empty())
                rootClosed = true;
        }
        if (!sawRoot)
            return fail("missing-root", "EQUATOR_CURVE_PRESET root is missing.", 0);
        if (!rootClosed)
            return fail("unbalanced-root", "The curve file root is not closed.", 0);
        return true;
    }

private:
    struct Entry
    {
        std::string_view name;
        std::optional<std::size_t> node;
        bool opaque = false;
    };

    bool opaque() const
    {
        return !stack.empty() && stack.back().opaque;
    }

    bool instruction()
    {
        const auto start = cursor;
        cursor += 2;
        std::string_view target;
        if (!name(text, cursor, target))
            return fail("malformed-instruction", "The processing instruction is invalid.", start);
        const bool hasSpace = cursor < text.size() && space(text[cursor]);
        const auto end = text.find("?>", cursor);
        if (end == std::string_view::npos || (end != cursor && !hasSpace))
            return fail("malformed-instruction", "The processing instruction is invalid.", start);
        if (reserved(target))
        {
            if (target != "xml" || sawRoot || (start != 0 && !(start == 3
                && static_cast<unsigned char>(text[0]) == 0xEF
                && static_cast<unsigned char>(text[1]) == 0xBB
                && static_cast<unsigned char>(text[2]) == 0xBF)))
                return fail("malformed-instruction", "The XML declaration must be first and lowercase.", start);
            Tag item;
            std::size_t declarationOrder = 0;
            while (cursor < end)
            {
                const auto beforeSpace = cursor;
                skip(text, cursor);
                if (cursor == end)
                    break;
                std::string_view key;
                if (beforeSpace == cursor || !name(text, cursor, key))
                    return fail("malformed-instruction", "The XML declaration is invalid.", cursor);
                const std::size_t position = key == "version" ? 1 : key == "encoding" ? 2 : key == "standalone" ? 3 : 0;
                if (position == 0 || position <= declarationOrder)
                    return fail("malformed-instruction", "The XML declaration attributes are invalid or out of order.", cursor);
                declarationOrder = position;
                skip(text, cursor);
                if (cursor == end || text[cursor++] != '=')
                    return fail("malformed-instruction", "The XML declaration is invalid.", cursor);
                skip(text, cursor);
                if (cursor == end || (text[cursor] != '"' && text[cursor] != '\''))
                    return fail("malformed-instruction", "The XML declaration is invalid.", cursor);
                const char quote = text[cursor++];
                const auto valueStart = cursor;
                if (!rawValue(text, cursor, quote) || cursor >= end || attribute(item, key))
                    return fail("malformed-instruction", "The XML declaration is invalid.", cursor);
                const auto value = view(text, valueStart, cursor);
                if (value.find('&') != std::string_view::npos)
                    return fail("malformed-instruction", "The XML declaration values cannot contain entities.", valueStart);
                if (key == "version" && !versionNumber(value))
                    return fail("malformed-instruction", "The XML version is invalid.", valueStart);
                if (key == "encoding")
                {
                    if (value.empty() || !((value[0] >= 'A' && value[0] <= 'Z') || (value[0] >= 'a' && value[0] <= 'z'))
                        || !std::all_of(value.begin() + 1, value.end(), [](char c) {
                            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || digit(c)
                                || c == '.' || c == '_' || c == '-'; }))
                        return fail("malformed-instruction", "The XML encoding name is invalid.", valueStart);
                    if (!utf8Encoding(value))
                        return fail("invalid-encoding", "The XML declaration must use UTF-8.", valueStart);
                }
                if (key == "standalone" && value != "yes" && value != "no")
                    return fail("malformed-instruction", "The XML standalone value must be yes or no.", valueStart);
                item.attributes.push_back({key, {std::string(value), {valueStart, cursor}}});
                ++cursor;
            }
            if (!attribute(item, "version"))
                return fail("malformed-instruction", "The XML declaration requires version.", start);
        }
        cursor = end + 2;
        return true;
    }

    bool fail(std::string code, std::string message, std::size_t offset)
    {
        result.diagnostics.push_back({std::move(code), std::move(message), offset});
        return false;
    }

    CurveFileDocument& result;
    std::string_view text;
    std::size_t cursor = 0;
    bool sawRoot = false;
    bool rootClosed = false;
    std::vector<Entry> stack;
};

} // namespace

CurveFileDocument parseCurveFile(std::string bytes)
{
    CurveFileDocument result;
    result.bytes = std::move(bytes);
    result.parsed_ = true;
    Parser(result).parse();
    return result;
}

std::optional<std::string> emitCurveFile(const CurveFileDocument& document)
{
    if (!document.valid())
        return std::nullopt;
    return document.bytes;
}

} // namespace solstice::preset
