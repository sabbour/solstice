#include "EffectChainFile.h"

#include <algorithm>
#include <utility>

namespace solstice::preset
{
namespace
{

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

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

std::size_t utf8Width(unsigned char c)
{
    return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
}

unsigned int utf8Code(const std::string& bytes, std::size_t pos)
{
    const auto c = static_cast<unsigned char>(bytes[pos]);
    const auto width = utf8Width(c);
    unsigned int code = c & (width == 1 ? 0x7F : width == 2 ? 0x1F : width == 3 ? 0x0F : 0x07);
    for (std::size_t i = 1; i < width; ++i)
        code = (code << 6) | (static_cast<unsigned char>(bytes[pos + i]) & 0x3F);
    return code;
}

void appendUtf8(std::string& value, unsigned int c)
{
    if (c < 0x80) value += static_cast<char>(c);
    else if (c < 0x800)
    {
        value += static_cast<char>(0xC0 | (c >> 6));
        value += static_cast<char>(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        value += static_cast<char>(0xE0 | (c >> 12));
        value += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        value += static_cast<char>(0x80 | (c & 0x3F));
    }
    else
    {
        value += static_cast<char>(0xF0 | (c >> 18));
        value += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        value += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        value += static_cast<char>(0x80 | (c & 0x3F));
    }
}

bool equalAscii(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const char a = left[i] >= 'A' && left[i] <= 'Z' ? left[i] + ('a' - 'A') : left[i];
        const char b = right[i] >= 'A' && right[i] <= 'Z' ? right[i] + ('a' - 'A') : right[i];
        if (a != b)
            return false;
    }
    return true;
}

bool slotName(std::string_view name)
{
    constexpr std::string_view prefix = "EFFECT_SLOT";
    return name.size() > prefix.size() && name.compare(0, prefix.size(), prefix) == 0
        && std::all_of(name.begin() + prefix.size(), name.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool digits(const std::string& value)
{
    return !value.empty() && std::all_of(value.begin(), value.end(),
        [](char c) { return c >= '0' && c <= '9'; });
}

bool zero(const std::string& value)
{
    return digits(value) && std::all_of(value.begin(), value.end(), [](char c) { return c == '0'; });
}

bool uuid(const std::string& value)
{
    return value.size() == 32 && std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool version(const std::string& value)
{
    if (value.empty() || value.front() == '.' || value.back() == '.')
        return false;
    bool previousDot = false;
    for (char c : value)
    {
        if (c == '.')
        {
            if (previousDot)
                return false;
            previousDot = true;
        }
        else if (c >= '0' && c <= '9')
            previousDot = false;
        else
            return false;
    }
    return true;
}

bool numberedId(const std::string& value)
{
    constexpr std::string_view prefix = "Effect ";
    if (value.compare(0, prefix.size(), prefix) != 0)
        return false;
    auto pos = prefix.size();
    while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9')
        ++pos;
    return pos > prefix.size() && pos < value.size() && value[pos] == ' ';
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
    std::size_t start = 0;
    std::size_t end = 0;
    bool closing = false;
    bool empty = false;
};

struct Frame
{
    std::string name;
    std::size_t start = 0;
    bool known = false;
    bool root = false;
    bool slot = false;
    bool parameter = false;
    bool emptySlot = false;
    std::optional<std::size_t> slotIndex;
};

class Reader
{
public:
    explicit Reader(std::string bytes) : chain{std::move(bytes), {}, {}, {}, {}, {}}
    {
    }

    EffectChainFile read()
    {
        if (chain.bytes.size() >= 3 && static_cast<unsigned char>(chain.bytes[0]) == 0xEF
            && static_cast<unsigned char>(chain.bytes[1]) == 0xBB
            && static_cast<unsigned char>(chain.bytes[2]) == 0xBF)
        {
            bom = true;
            pos = 3;
        }
        if (!utf8())
            return std::move(chain);
        while (pos < chain.bytes.size() && chain.diagnostics.empty())
        {
            if (chain.bytes[pos] != '<')
            {
                const auto start = pos;
                while (pos < chain.bytes.size() && chain.bytes[pos] != '<')
                {
                    if (starts("]]>"))
                    {
                        fail("invalid-xml", "The text contains an unescaped closing CDATA marker.", pos);
                        return std::move(chain);
                    }
                    if (chain.bytes[pos] == '&' && !reference())
                        return std::move(chain);
                    if (pos < chain.bytes.size() && chain.bytes[pos] != '<')
                        ++pos;
                }
                if (std::any_of(chain.bytes.begin() + start, chain.bytes.begin() + pos,
                    [](char c) { return !space(c); }) && (stack.empty() || stack.back().known))
                    fail("invalid-text", "Text is not allowed here.", start);
                continue;
            }
            if (starts("<!--"))
            {
                const auto start = pos;
                const auto end = chain.bytes.find("-->", pos + 4);
                if (end == std::string::npos || chain.bytes.find("--", pos + 4) != end)
                {
                    fail("invalid-xml", "The comment is not closed or contains --.", start);
                    break;
                }
                pos = end + 3;
                continue;
            }
            if (starts("<![CDATA["))
            {
                const auto start = pos;
                const auto end = chain.bytes.find("]]>", pos + 9);
                if (end == std::string::npos)
                {
                    fail("invalid-xml", "The CDATA section is not closed.", start);
                    break;
                }
                if (stack.empty() || stack.back().known)
                    fail("invalid-text", "CDATA is not allowed here.", start);
                pos = end + 3;
                continue;
            }
            if (starts("<?"))
            {
                const auto start = pos;
                const auto end = chain.bytes.find("?>", pos + 2);
                if (end == std::string::npos)
                {
                    fail("invalid-xml", "The processing instruction is not closed.", start);
                    break;
                }
                pos += 2;
                const auto target = pos;
                if (pos >= end || !nameStart(utf8Code(chain.bytes, pos)))
                {
                    fail("invalid-xml", "A processing instruction target is missing.", start);
                    break;
                }
                const auto targetEnd = nameEnd(pos, end);
                pos = targetEnd;
                if (pos < end && !space(chain.bytes[pos]))
                {
                    fail("invalid-xml", "A processing instruction target is invalid.", start);
                    break;
                }
                pos = start;
                if (chain.bytes.compare(target, targetEnd - target, "xml") == 0)
                {
                    if (declaration || rootSeen || pos != (bom ? 3U : 0U))
                        fail("invalid-xml", "The XML declaration must occur once at the start.", start);
                    else if (!xmlDeclaration(end))
                        break;
                    declaration = true;
                }
                else if (equalAscii(std::string_view(chain.bytes).substr(target, targetEnd - target), "xml"))
                {
                    fail("invalid-xml", "The XML declaration target is reserved.", start);
                    break;
                }
                pos = end + 2;
                continue;
            }
            if (starts("<!"))
            {
                fail("invalid-xml", "A document type is not supported.", pos);
                break;
            }
            Tag tag;
            if (!readTag(tag))
                break;
            if (tag.closing)
            {
                if (stack.empty() || stack.back().name != tag.name)
                {
                    fail("unbalanced-tag", "The closing tag does not match its opening tag.", tag.start);
                    break;
                }
                stack.pop_back();
            }
            else
            {
                if (stack.empty() && rootSeen)
                {
                    fail("invalid-root", "Only one chain root is allowed.", tag.start);
                    break;
                }
                auto frame = frameFor(tag);
                if (!tag.empty)
                    stack.push_back(std::move(frame));
            }
        }
        if (chain.diagnostics.empty() && !stack.empty())
            fail("unclosed-tag", "An element is not closed.", stack.back().start);
        if (chain.diagnostics.empty() && !rootSeen)
            fail("invalid-root", "The EQUATOR_EFFECT_CHAIN_PRESET root is missing.", pos);
        if (chain.diagnostics.empty() && chain.slots.size() != 12)
            fail("invalid-slot", "The chain must contain EFFECT_SLOT0 through EFFECT_SLOT11 in order.", pos);
        return std::move(chain);
    }

private:
    EffectChainFile chain;
    std::size_t pos = 0;
    bool rootSeen = false;
    bool declaration = false;
    bool bom = false;
    std::vector<Frame> stack;

    bool starts(std::string_view value) const
    {
        return chain.bytes.compare(pos, value.size(), value) == 0;
    }

    std::size_t nameEnd(std::size_t start, std::size_t end) const
    {
        auto cursor = start;
        while (cursor < end && namePart(utf8Code(chain.bytes, cursor)))
            cursor += utf8Width(static_cast<unsigned char>(chain.bytes[cursor]));
        return cursor;
    }

    void fail(std::string_view code, std::string_view message, std::size_t offset)
    {
        if (chain.diagnostics.empty())
            chain.diagnostics.push_back({std::string(code), std::string(message), offset});
    }

    bool utf8()
    {
        for (std::size_t i = pos; i < chain.bytes.size(); ++i)
        {
            const auto c = static_cast<unsigned char>(chain.bytes[i]);
            if (c < 128)
            {
                if (c < 32 && c != '\t' && c != '\r' && c != '\n')
                {
                    fail("invalid-encoding", "The chain contains an invalid XML character.", i);
                    return false;
                }
                continue;
            }
            std::size_t count = 0;
            unsigned int code = 0;
            unsigned int minimum = 0;
            if (c >= 0xC2 && c <= 0xDF) { count = 1; code = c & 0x1F; minimum = 0x80; }
            else if (c >= 0xE0 && c <= 0xEF) { count = 2; code = c & 0x0F; minimum = 0x800; }
            else if (c >= 0xF0 && c <= 0xF4) { count = 3; code = c & 0x07; minimum = 0x10000; }
            else
            {
                fail("invalid-encoding", "The chain is not valid UTF-8.", i);
                return false;
            }
            if (i + count >= chain.bytes.size())
            {
                fail("invalid-encoding", "The chain is not valid UTF-8.", i);
                return false;
            }
            for (std::size_t j = 1; j <= count; ++j)
            {
                const auto next = static_cast<unsigned char>(chain.bytes[i + j]);
                if ((next & 0xC0) != 0x80)
                {
                    fail("invalid-encoding", "The chain is not valid UTF-8.", i);
                    return false;
                }
                code = (code << 6) | (next & 0x3F);
            }
            if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)
                || code == 0xFFFE || code == 0xFFFF)
            {
                fail("invalid-encoding", "The chain contains an invalid XML character.", i);
                return false;
            }
            i += count;
        }
        return true;
    }

    bool reference(std::string* decoded = nullptr)
    {
        const auto start = pos++;
        const auto end = chain.bytes.find(';', pos);
        if (end == std::string::npos || end == pos)
        {
            fail("invalid-xml", "The entity reference is not closed.", start);
            return false;
        }
        const std::string_view value(chain.bytes.data() + pos, end - pos);
        if (value == "amp" || value == "lt" || value == "gt" || value == "quot" || value == "apos")
        {
            if (decoded)
                *decoded += value == "amp" ? '&' : value == "lt" ? '<' : value == "gt" ? '>' :
                    value == "quot" ? '"' : '\'';
            pos = end;
            return true;
        }
        if (value.front() == '#')
        {
            std::size_t i = 1;
            unsigned int base = 10;
            if (i < value.size() && value[i] == 'x') { base = 16; ++i; }
            if (i < value.size())
            {
                unsigned int code = 0;
                for (; i < value.size(); ++i)
                {
                    const auto c = static_cast<unsigned char>(value[i]);
                    const unsigned int digit = c >= '0' && c <= '9' ? c - '0' :
                        c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                        c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
                    if (digit >= base || code > (0x10FFFF - digit) / base)
                        break;
                    code = code * base + digit;
                }
                if (i == value.size() && (code == 9 || code == 10 || code == 13
                    || (code >= 32 && code <= 0xD7FF) || (code >= 0xE000 && code <= 0xFFFD)
                    || (code >= 0x10000 && code <= 0x10FFFF)))
                {
                    if (decoded)
                        appendUtf8(*decoded, code);
                    pos = end;
                    return true;
                }
            }
        }
        fail("invalid-xml", "The entity reference is invalid or unsupported.", start);
        return false;
    }

    bool xmlDeclaration(std::size_t end)
    {
        const auto start = pos;
        pos += 5;
        Tag tag;
        tag.start = start;
        if (pos >= end || !space(chain.bytes[pos]))
        {
            fail("invalid-xml", "The XML declaration must separate its target from version.", pos);
            return false;
        }
        bool separated = true;
        while (pos < end)
        {
            if (space(chain.bytes[pos])) { separated = true; ++pos; continue; }
            if (!separated)
            {
                fail("invalid-xml", "Declaration attributes must be separated.", pos);
                return false;
            }
            if (!attribute(tag, end))
                return false;
            separated = false;
        }
        const auto* encoding = get(tag, "encoding");
        const auto* declaredVersion = get(tag, "version");
        const auto* standalone = get(tag, "standalone");
        const auto raw = [&](const AttributeValue& value) {
            return std::string_view(chain.bytes).substr(value.valueSpan.start, value.valueSpan.end - value.valueSpan.start);
        };
        if (tag.attributes.empty() || tag.attributes.front().name != "version" || !declaredVersion
            || raw(*declaredVersion) != "1.0"
            || (encoding && !equalAscii(raw(*encoding), "UTF-8"))
            || (standalone && raw(*standalone) != "yes" && raw(*standalone) != "no"))
        {
            fail("invalid-xml", "The XML declaration has an invalid version, encoding or standalone value.", start);
            return false;
        }
        if ((tag.attributes.size() > 1 && tag.attributes[1].name != "encoding" && tag.attributes[1].name != "standalone")
            || (tag.attributes.size() > 2 && (tag.attributes[1].name != "encoding" || tag.attributes[2].name != "standalone"))
            || tag.attributes.size() > 3)
        {
            fail("invalid-xml", "The XML declaration has an unknown or out-of-order attribute.", start);
            return false;
        }
        return true;
    }

    const AttributeValue* get(const Tag& tag, std::string_view name) const
    {
        const auto found = std::find_if(tag.attributes.begin(), tag.attributes.end(),
            [name](const auto& item) { return item.name == name; });
        return found == tag.attributes.end() ? nullptr : &found->value;
    }

    bool attribute(Tag& tag, std::size_t end)
    {
        const auto start = pos;
        if (pos >= end || !nameStart(utf8Code(chain.bytes, pos)))
        {
            fail("invalid-xml", "An attribute name is missing.", pos);
            return false;
        }
        pos = nameEnd(pos, end);
        const auto name = chain.bytes.substr(start, pos - start);
        if (get(tag, name))
        {
            fail("duplicate-attribute", "An attribute appears more than once.", start);
            return false;
        }
        while (pos < end && space(chain.bytes[pos])) ++pos;
        if (pos >= end || chain.bytes[pos++] != '=')
        {
            fail("invalid-xml", "An attribute must have an equals sign.", start);
            return false;
        }
        while (pos < end && space(chain.bytes[pos])) ++pos;
        if (pos >= end || (chain.bytes[pos] != '"' && chain.bytes[pos] != '\''))
        {
            fail("invalid-xml", "An attribute value must be quoted.", pos);
            return false;
        }
        const char quote = chain.bytes[pos++];
        const auto valueStart = pos;
        std::string decoded;
        while (pos < end && chain.bytes[pos] != quote)
        {
            if (chain.bytes[pos] == '<')
            {
                fail("invalid-xml", "An attribute contains an unescaped opening bracket.", pos);
                return false;
            }
            if (chain.bytes[pos] == '&')
            {
                if (!reference(&decoded))
                    return false;
            }
            else if (space(chain.bytes[pos]))
            {
                decoded += ' ';
                if (chain.bytes[pos] == '\r' && pos + 1 < end && chain.bytes[pos + 1] == '\n')
                    ++pos;
            }
            else
                decoded += chain.bytes[pos];
            ++pos;
        }
        if (pos >= end)
        {
            fail("invalid-xml", "An attribute value is not closed.", valueStart);
            return false;
        }
        tag.attributes.push_back({name, {std::move(decoded), {valueStart, pos}}});
        ++pos;
        return true;
    }

    bool readTag(Tag& tag)
    {
        tag.start = pos++;
        if (pos < chain.bytes.size() && chain.bytes[pos] == '/') { tag.closing = true; ++pos; }
        if (pos >= chain.bytes.size() || !nameStart(utf8Code(chain.bytes, pos)))
        {
            fail("invalid-xml", "An element name is missing.", tag.start);
            return false;
        }
        const auto nameStartPos = pos;
        pos = nameEnd(pos, chain.bytes.size());
        tag.name = chain.bytes.substr(nameStartPos, pos - nameStartPos);
        bool separated = false;
        while (pos < chain.bytes.size())
        {
            const auto c = chain.bytes[pos];
            if (space(c)) { separated = true; ++pos; continue; }
            if (c == '>')
            {
                tag.end = ++pos;
                return true;
            }
            if (c == '/' && pos + 1 < chain.bytes.size() && chain.bytes[pos + 1] == '>' && !tag.closing)
            {
                tag.empty = true;
                tag.end = (pos += 2);
                return true;
            }
            if (tag.closing || !separated)
            {
                fail("invalid-xml", "The element has invalid syntax.", pos);
                return false;
            }
            if (!attribute(tag, chain.bytes.size()))
                return false;
            separated = false;
        }
        fail("invalid-xml", "The element is not closed.", tag.start);
        return false;
    }

    bool required(const Tag& tag, std::string_view name, bool (*validator)(const std::string&),
        AttributeValue& output)
    {
        const auto* value = get(tag, name);
        if (!value)
        {
            fail("missing-attribute", "A required attribute is missing.", tag.start);
            return false;
        }
        if (validator && !validator(value->value))
        {
            fail("invalid-attribute", "An attribute has an invalid value.", value->valueSpan.start);
            return false;
        }
        output = *value;
        return true;
    }

    static bool nonempty(const std::string& value) { return !value.empty(); }
    static bool power(const std::string& value) { return value == "0" || value == "1"; }

    Frame frameFor(const Tag& tag)
    {
        Frame frame{tag.name, tag.start, false, false, false, false, false, {}};
        if (stack.empty())
        {
            if (rootSeen || tag.name != "EQUATOR_EFFECT_CHAIN_PRESET")
            {
                fail("invalid-root", "The root must be EQUATOR_EFFECT_CHAIN_PRESET.", tag.start);
                return frame;
            }
            rootSeen = true;
            frame.root = frame.known = true;
            required(tag, "version", version, chain.version);
            required(tag, "uuid", uuid, chain.uuid);
            required(tag, "routingKind", digits, chain.routingKind);
            if (tag.empty)
                fail("invalid-slot", "The chain must contain twelve slots.", tag.start);
            return frame;
        }
        const auto& parent = stack.back();
        if (parent.root && slotName(tag.name))
        {
            frame.slot = frame.known = true;
            const auto suffix = tag.name.substr(11);
            if (suffix != std::to_string(chain.slots.size()) || chain.slots.size() >= 12)
            {
                fail("invalid-slot", "Slots must occur once, in order, from EFFECT_SLOT0 to EFFECT_SLOT11.", tag.start);
                return frame;
            }
            ChainSlot slot;
            slot.index = chain.slots.size();
            frame.slotIndex = slot.index;
            if (!required(tag, "category", nonempty, slot.category)
                || !required(tag, "categoryId", digits, slot.categoryId)
                || !required(tag, "enabled", power, slot.enabled))
                return frame;
            if (const auto* value = get(tag, "uuid"))
            {
                if (!uuid(value->value))
                {
                    fail("invalid-attribute", "The slot UUID has an invalid value.", value->valueSpan.start);
                    return frame;
                }
                slot.uuid = *value;
            }
            frame.emptySlot = zero(slot.categoryId.value);
            if ((frame.emptySlot && (slot.category.value != "Empty" || slot.enabled.value != "0"))
                || (!frame.emptySlot && slot.category.value == "Empty"))
            {
                fail("invalid-slot", "An empty slot must have category Empty, categoryId 0 and enabled 0.", tag.start);
                return frame;
            }
            chain.slots.push_back(std::move(slot));
            return frame;
        }
        if (parent.slot && tag.name == "PARAM")
        {
            frame.parameter = frame.known = true;
            if (parent.emptySlot)
            {
                fail("invalid-slot", "An empty slot cannot contain parameters.", tag.start);
                return frame;
            }
            ChainParameter parameter;
            if (!required(tag, "id", nonempty, parameter.id)
                || !required(tag, "pKind", digits, parameter.kind)
                || !required(tag, "pSubIndex", digits, parameter.subIndex)
                || !required(tag, "value", nullptr, parameter.value))
                return frame;
            if (numberedId(parameter.id.value))
            {
                fail("invalid-attribute", "A standalone parameter ID must not include a slot number.", parameter.id.valueSpan.start);
                return frame;
            }
            if (!parseStoredNumber(parameter.value.value))
            {
                fail("invalid-number", "The parameter value is not a finite stored number.", parameter.value.valueSpan.start);
                return frame;
            }
            auto& parameters = chain.slots[*parent.slotIndex].parameters;
            for (const auto& item : parameters)
                if (item.id.value == parameter.id.value && item.kind.value == parameter.kind.value
                    && item.subIndex.value == parameter.subIndex.value)
                {
                    fail("duplicate-param", "The parameter ID, kind and subindex appear more than once.", tag.start);
                    return frame;
                }
            parameters.push_back(std::move(parameter));
            return frame;
        }
        if ((parent.root && tag.name == "PARAM")
            || (parent.slot && slotName(tag.name)))
        {
            fail("invalid-slot", "A parameter or slot is in the wrong location.", tag.start);
            return frame;
        }
        if (parent.parameter)
        {
            fail("invalid-slot", "This element cannot contain children.", tag.start);
            return frame;
        }
        return frame;
    }
};

} // namespace

EffectChainFile parseEffectChainFile(std::string bytes)
{
    return Reader(std::move(bytes)).read();
}

std::optional<std::string> emitEffectChainFile(const EffectChainFile& chain)
{
    if (!chain.valid())
        return std::nullopt;
    return chain.bytes;
}

} // namespace solstice::preset
