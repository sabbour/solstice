#include "EffectPreset.h"

#include <algorithm>
#include <limits>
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
        || (c >= 0xc0 && c <= 0xd6) || (c >= 0xd8 && c <= 0xf6) || (c >= 0xf8 && c <= 0x2ff)
        || (c >= 0x370 && c <= 0x37d) || (c >= 0x37f && c <= 0x1fff) || (c >= 0x200c && c <= 0x200d)
        || (c >= 0x2070 && c <= 0x218f) || (c >= 0x2c00 && c <= 0x2fef) || (c >= 0x3001 && c <= 0xd7ff)
        || (c >= 0xf900 && c <= 0xfdcf) || (c >= 0xfdf0 && c <= 0xfffd) || (c >= 0x10000 && c <= 0xeffff);
}
bool nameChar(unsigned int c)
{
    return nameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'
        || c == 0xb7 || (c >= 0x300 && c <= 0x36f) || (c >= 0x203f && c <= 0x2040);
}

std::optional<std::size_t> invalidUtf8(std::string_view text)
{
    for (std::size_t i = 0; i < text.size();)
    {
        const auto start = i;
        const auto a = static_cast<unsigned char>(text[i++]);
        if (a < 0x80)
        {
            if (a < 0x20 && a != '\t' && a != '\r' && a != '\n')
                return start;
            continue;
        }
        const int count = a >= 0xc2 && a <= 0xdf ? 1 : a >= 0xe0 && a <= 0xef ? 2
            : a >= 0xf0 && a <= 0xf4 ? 3 : 0;
        if (!count || i + count > text.size())
            return start;
        for (int j = 0; j < count; ++j)
        {
            const auto b = static_cast<unsigned char>(text[i++]);
            if (b < 0x80 || b > 0xbf || (j == 0 && ((a == 0xe0 && b < 0xa0)
                || (a == 0xed && b > 0x9f) || (a == 0xf0 && b < 0x90) || (a == 0xf4 && b > 0x8f))))
                return start;
            if (a == 0xef && j == 1 && b >= 0xbe
                && static_cast<unsigned char>(text[i - 2]) == 0xbf)
                return start;
        }
    }
    return std::nullopt;
}

std::optional<unsigned int> unsignedNumber(std::string_view text)
{
    if (text.empty())
        return std::nullopt;
    unsigned int value = 0;
    for (const char c : text)
    {
        if (!digit(c) || value > (std::numeric_limits<unsigned int>::max() - (c - '0')) / 10)
            return std::nullopt;
        value = value * 10 + (c - '0');
    }
    return value;
}

struct Attribute
{
    std::string name;
    std::string value;
    std::size_t offset;
};

struct Tag
{
    std::string name;
    std::vector<Attribute> attributes;
    bool closing = false;
    bool empty = false;
};

class Reader
{
public:
    explicit Reader(std::string bytes) : bytes_(std::move(bytes)) {}

    EffectPresetResult run()
    {
        if (const auto invalid = invalidUtf8(bytes_))
            return fail("invalid-utf8", "The effect is not valid UTF-8 text.", *invalid);
        if (bytes_.compare(0, 3, "\xef\xbb\xbf") == 0)
            pos_ = 3;
        if (bytes_.compare(pos_, 5, "<?xml") == 0
            && pos_ + 5 < bytes_.size() && (space(bytes_[pos_ + 5]) || bytes_[pos_ + 5] == '?'))
        {
            const auto start = pos_;
            pos_ += 5;
            Tag declaration;
            if (pos_ == bytes_.size() || !space(bytes_[pos_]) || !attributes(declaration, true)
                || !take('?') || !take('>'))
                return fail("invalid-declaration", "The XML declaration is malformed.", start);
            const auto* version = attribute(declaration, "version");
            if (!version || version->value != "1.0" || declaration.attributes.front().name != "version")
                return fail("invalid-declaration", "The XML declaration needs version 1.0.", start);
            for (std::size_t i = 1; i < declaration.attributes.size(); ++i)
            {
                const auto& attr = declaration.attributes[i];
                if ((attr.name != "encoding" || i != 1) && (attr.name != "standalone" || i > 2))
                    return fail("invalid-declaration", "The XML declaration has an unknown or misplaced attribute.", attr.offset);
            }
            const auto* encoding = attribute(declaration, "encoding");
            if (encoding)
            {
                std::string token = encoding->value;
                std::transform(token.begin(), token.end(), token.begin(),
                    [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; });
                if (token != "utf-8")
                    return fail("invalid-encoding", "The effect must use UTF-8.", encoding->offset);
            }
            const auto* standalone = attribute(declaration, "standalone");
            if (standalone && standalone->value != "yes" && standalone->value != "no")
                return fail("invalid-declaration", "The XML standalone value is malformed.", standalone->offset);
        }
        while (pos_ < bytes_.size())
        {
            if (bytes_[pos_] == '<')
            {
                if (bytes_.compare(pos_, 4, "<!--") == 0)
                {
                    const auto start = pos_;
                    const auto end = bytes_.find("-->", pos_ + 4);
                    if (end == std::string::npos || bytes_.find("--", pos_ + 4) < end
                        || (end > pos_ + 4 && bytes_[end - 1] == '-'))
                        return fail("invalid-comment", "The XML comment is malformed.", start);
                    pos_ = end + 3;
                }
                else if (bytes_.compare(pos_, 2, "<?") == 0)
                {
                    const auto start = pos_;
                    pos_ += 2;
                    const auto name = readName();
                    std::string lower = name;
                    std::transform(lower.begin(), lower.end(), lower.begin(),
                        [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; });
                    if (name.empty() || lower == "xml" || (pos_ < bytes_.size() && !space(bytes_[pos_])
                        && (bytes_[pos_] != '?' || pos_ + 1 == bytes_.size() || bytes_[pos_ + 1] != '>')))
                        return fail("invalid-instruction", "The XML instruction is malformed.", start);
                    const auto end = bytes_.find("?>", pos_);
                    if (end == std::string::npos)
                        return fail("invalid-instruction", "The XML instruction is malformed.", start);
                    pos_ = end + 2;
                }
                else if (bytes_.compare(pos_, 9, "<![CDATA[") == 0)
                {
                    const auto end = bytes_.find("]]>", pos_ + 9);
                    if (stack_.empty() || end == std::string::npos)
                        return fail("invalid-cdata", "The XML CDATA is misplaced or unclosed.", pos_);
                    if (directParam())
                        return fail("invalid-param", "A PARAM cannot have content.", pos_);
                    pos_ = end + 3;
                }
                else
                {
                    const auto start = pos_++;
                    Tag tag;
                    tag.closing = take('/');
                    tag.name = readName();
                    if (tag.name.empty())
                        return fail("invalid-tag", "The XML tag is malformed.", start);
                    if (tag.closing)
                    {
                        whitespace();
                        if (!take('>') || stack_.empty() || stack_.back() != tag.name)
                            return fail("invalid-tag", "The XML tag is not balanced.", start);
                        stack_.pop_back();
                        if (stack_.empty())
                            closed_ = true;
                    }
                    else
                    {
                        if (directParam())
                            return fail("invalid-param", "A PARAM cannot have content.", start);
                        if (closed_ || (stack_.empty() && !effect_ && tag.name != "EQUATOR_EFFECT_PRESET"))
                            return fail("invalid-root", "Expected the EQUATOR_EFFECT_PRESET root.", start);
                        if (stack_.empty() && effect_)
                            return fail("invalid-root", "The effect has more than one root.", start);
                        if (!attributes(tag, false))
                            return fail("invalid-attribute", "The XML attributes are malformed.", start);
                        if (take('/'))
                            tag.empty = true;
                        if (!take('>'))
                            return fail("invalid-tag", "The XML tag is malformed.", start);
                        if (stack_.empty())
                        {
                            if (const auto error = root(tag))
                                return *error;
                        }
                        else if (stack_.size() == 1 && tag.name == "PARAM")
                        {
                            if (const auto error = parameter(tag))
                                return *error;
                        }
                        if (tag.empty)
                        {
                            if (stack_.empty())
                                closed_ = true;
                        }
                        else
                            stack_.push_back(tag.name);
                    }
                }
            }
            else
            {
                const auto start = pos_;
                const auto end = bytes_.find('<', pos_);
                pos_ = end == std::string::npos ? bytes_.size() : end;
                const auto text = std::string_view(bytes_).substr(start, pos_ - start);
                if (directParam() && text.find_first_not_of(" \t\r\n") != std::string_view::npos)
                    return fail("invalid-param", "A PARAM cannot have content.", start);
                if (stack_.size() <= 1 && text.find_first_not_of(" \t\r\n") != std::string_view::npos)
                    return fail("invalid-text", "Text is not allowed outside an unknown element.", start);
                if (text.find("]]>") != std::string_view::npos)
                    return fail("invalid-text", "The XML text is malformed.", start);
                if (text.find('&') != std::string_view::npos && !entities(text))
                    return fail("invalid-entity", "The XML entity is malformed.", start);
            }
        }
        if (!closed_ || !stack_.empty())
            return fail("invalid-root", "The EQUATOR_EFFECT_PRESET root is not closed.", pos_);
        return {std::move(effect_), {}};
    }

private:
    std::string bytes_;
    std::size_t pos_ = 0;
    std::vector<std::string> stack_;
    bool closed_ = false;
    std::optional<EffectPreset> effect_;

    bool directParam() const
    {
        return stack_.size() == 2 && stack_.back() == "PARAM";
    }

    EffectPresetResult fail(std::string code, std::string message, std::size_t offset)
    {
        return {std::nullopt, {{std::move(code), std::move(message), offset}}};
    }

    bool take(char c)
    {
        if (pos_ >= bytes_.size() || bytes_[pos_] != c)
            return false;
        ++pos_;
        return true;
    }

    void whitespace()
    {
        while (pos_ < bytes_.size() && space(bytes_[pos_]))
            ++pos_;
    }

    std::string readName()
    {
        const auto start = pos_;
        bool first = true;
        while (pos_ < bytes_.size())
        {
            const auto a = static_cast<unsigned char>(bytes_[pos_]);
            const int length = a < 0x80 ? 1 : a < 0xe0 ? 2 : a < 0xf0 ? 3 : 4;
            if (pos_ + length > bytes_.size())
                break;
            unsigned int code = a;
            if (length > 1)
            {
                code = a & (0x7f >> length);
                for (int i = 1; i < length; ++i)
                    code = (code << 6) | (static_cast<unsigned char>(bytes_[pos_ + i]) & 0x3f);
            }
            if (!(first ? nameStart(code) : nameChar(code)))
                break;
            pos_ += length;
            first = false;
        }
        return bytes_.substr(start, pos_ - start);
    }

    static const Attribute* attribute(const Tag& tag, std::string_view name)
    {
        const auto found = std::find_if(tag.attributes.begin(), tag.attributes.end(),
            [name](const auto& attr) { return attr.name == name; });
        return found == tag.attributes.end() ? nullptr : &*found;
    }

    static bool entity(std::string_view text, std::size_t& cursor, std::string& output)
    {
        const auto start = ++cursor;
        while (cursor < text.size() && text[cursor] != ';')
            ++cursor;
        if (cursor == text.size())
            return false;
        const auto name = text.substr(start, cursor++ - start);
        if (name == "amp") { output += '&'; return true; }
        if (name == "lt") { output += '<'; return true; }
        if (name == "gt") { output += '>'; return true; }
        if (name == "quot") { output += '"'; return true; }
        if (name == "apos") { output += '\''; return true; }
        if (name.empty() || name[0] != '#')
            return false;
        std::size_t i = 1;
        const bool hex = i < name.size() && name[i] == 'x';
        if (hex) ++i;
        if (i == name.size())
            return false;
        unsigned int code = 0;
        for (; i < name.size(); ++i)
        {
            const char c = name[i];
            const unsigned int n = digit(c) ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10
                : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
            if (n >= (hex ? 16u : 10u) || code > (0x10ffff - n) / (hex ? 16 : 10))
                return false;
            code = code * (hex ? 16 : 10) + n;
        }
        if (!(code == 9 || code == 10 || code == 13 || (code >= 0x20 && code <= 0xd7ff)
            || (code >= 0xe000 && code <= 0xfffd) || (code >= 0x10000 && code <= 0x10ffff)))
            return false;
        if (code < 0x80) output += static_cast<char>(code);
        else if (code < 0x800)
        {
            output += static_cast<char>(0xc0 | (code >> 6));
            output += static_cast<char>(0x80 | (code & 0x3f));
        }
        else if (code < 0x10000)
        {
            output += static_cast<char>(0xe0 | (code >> 12));
            output += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            output += static_cast<char>(0x80 | (code & 0x3f));
        }
        else
        {
            output += static_cast<char>(0xf0 | (code >> 18));
            output += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
            output += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            output += static_cast<char>(0x80 | (code & 0x3f));
        }
        return true;
    }

    static bool entities(std::string_view text)
    {
        std::string output;
        for (std::size_t i = 0; i < text.size();)
        {
            if (text[i] == '&')
            {
                if (!entity(text, i, output))
                    return false;
            }
            else
                ++i;
        }
        return true;
    }

    bool attributes(Tag& tag, bool declaration)
    {
        while (true)
        {
            const auto before = pos_;
            whitespace();
            if (pos_ == bytes_.size() || bytes_[pos_] == '>' || bytes_[pos_] == '/'
                || (declaration && bytes_[pos_] == '?'))
                return true;
            if (pos_ == before)
                return false;
            const auto name = readName();
            if (name.empty() || attribute(tag, name))
                return false;
            whitespace();
            if (!take('='))
                return false;
            whitespace();
            if (pos_ == bytes_.size() || (bytes_[pos_] != '"' && bytes_[pos_] != '\''))
                return false;
            const char quote = bytes_[pos_++];
            const auto start = pos_;
            std::string value;
            while (pos_ < bytes_.size() && bytes_[pos_] != quote)
            {
                if (bytes_[pos_] == '<' || (declaration && bytes_[pos_] == '&'))
                    return false;
                if (bytes_[pos_] == '&')
                {
                    const auto from = pos_;
                    const auto part = std::string_view(bytes_).substr(from);
                    std::size_t relative = 0;
                    if (!entity(part, relative, value))
                        return false;
                    pos_ += relative;
                }
                else if (space(bytes_[pos_]))
                {
                    // XML replaces literal attribute whitespace; character references keep their whitespace.
                    if (bytes_[pos_] == '\r' && pos_ + 1 < bytes_.size() && bytes_[pos_ + 1] == '\n')
                        ++pos_;
                    ++pos_;
                    value += ' ';
                }
                else
                    value += bytes_[pos_++];
            }
            if (!take(quote))
                return false;
            tag.attributes.push_back({name, std::move(value), start});
        }
    }

    std::optional<EffectPresetResult> root(const Tag& tag)
    {
        for (const auto name : {"version", "uuid", "category", "categoryId"})
        {
            const auto* found = attribute(tag, name);
            if (!found || found->value.empty())
                return fail("invalid-root", std::string("Missing or empty root attribute: ") + name, pos_);
        }
        const auto& version = attribute(tag, "version")->value;
        if (version != "2.0.11")
            return fail("unsupported-version", "The effect version is not 2.0.11.", attribute(tag, "version")->offset);
        const auto& categoryId = *attribute(tag, "categoryId");
        const auto id = unsignedNumber(categoryId.value);
        if (!id)
            return fail("invalid-category-id", "The effect category ID is not an unsigned integer.", categoryId.offset);
        effect_ = EffectPreset{};
        effect_->bytes = bytes_;
        effect_->version = version;
        effect_->uuid = attribute(tag, "uuid")->value;
        effect_->category = attribute(tag, "category")->value;
        effect_->categoryId = *id;
        effect_->categoryIdText = categoryId.value;
        return std::nullopt;
    }

    std::optional<EffectPresetResult> parameter(const Tag& tag)
    {
        for (const auto name : {"id", "value", "pKind", "pSubIndex"})
        {
            const auto* found = attribute(tag, name);
            if (!found || found->value.empty())
                return fail("invalid-param", std::string("Missing or empty PARAM attribute: ") + name, pos_);
        }
        const auto& value = *attribute(tag, "value");
        if (!parseStoredNumber(value.value))
            return fail("invalid-number", "The PARAM value is not a finite stored number.", value.offset);
        const auto& id = attribute(tag, "id")->value;
        if (std::any_of(effect_->parameters.begin(), effect_->parameters.end(),
            [&id](const auto& item) { return item.id == id; }))
            return fail("duplicate-param", "The effect repeats a PARAM id.", attribute(tag, "id")->offset);
        effect_->parameters.push_back({id, value.value, attribute(tag, "pKind")->value,
            attribute(tag, "pSubIndex")->value});
        return std::nullopt;
    }
};

} // namespace

EffectPresetResult parseEffectPreset(std::string bytes)
{
    return Reader(std::move(bytes)).run();
}

std::string emitEffectPreset(const EffectPreset& effect)
{
    return effect.bytes;
}

} // namespace solstice::preset
