#include "Preset.h"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>
#include <utility>

namespace solstice::preset
{

struct PresetDocument::Data
{
    std::shared_ptr<const std::string> bytes;
    std::uint64_t revision = 0;
    AttributeValue version;
    AttributeValue uuid;
    AttributeValue tags;
    AttributeValue description;
    std::vector<ParameterRecord> parameters;
    std::vector<TopLevelBlock> blocks;
    std::vector<ModMatrixConnection> connections;
    std::vector<Diagnostic> diagnostics;
};

PresetDocument::PresetDocument(std::shared_ptr<const Data> data)
    : data_(std::move(data))
{
}

const std::shared_ptr<const std::string>& PresetDocument::bytes() const
{
    return data_->bytes;
}

std::uint64_t PresetDocument::revision() const
{
    return data_->revision;
}

const AttributeValue& PresetDocument::version() const
{
    return data_->version;
}

const AttributeValue& PresetDocument::uuid() const
{
    return data_->uuid;
}

const AttributeValue& PresetDocument::tags() const
{
    return data_->tags;
}

const AttributeValue& PresetDocument::description() const
{
    return data_->description;
}

const std::vector<ParameterRecord>& PresetDocument::parameters() const
{
    return data_->parameters;
}

const std::vector<TopLevelBlock>& PresetDocument::blocks() const
{
    return data_->blocks;
}

const std::vector<ModMatrixConnection>& PresetDocument::connections() const
{
    return data_->connections;
}

const std::vector<Diagnostic>& PresetDocument::diagnostics() const
{
    return data_->diagnostics;
}

bool PresetDocument::valid() const
{
    return data_->diagnostics.empty();
}

bool ParseResult::valid() const
{
    return document && diagnostics().empty();
}

const std::vector<Diagnostic>& ParseResult::diagnostics() const
{
    static const std::vector<Diagnostic> none;
    return document ? document->diagnostics() : none;
}

class DocumentFactory
{
public:
    static std::shared_ptr<const PresetDocument> create(std::shared_ptr<const PresetDocument::Data> data)
    {
        return std::shared_ptr<const PresetDocument>(new PresetDocument(std::move(data)));
    }
};

namespace
{

constexpr std::array<const char*, 34> requiredBlocks = {
    "MODMATRIX",
    "KEYTRACKING1",
    "KEYTRACKING2",
    "KEYTRACKING3",
    "KEYTRACKING4",
    "MacroToAliasState",
    "MacroValues",
    "TouchDimensionsConfiguration",
    "STRIKE0",
    "STRIKE1",
    "STRIKE2",
    "STRIKE3",
    "GLIDE0",
    "GLIDE1",
    "GLIDE2",
    "GLIDE3",
    "SLIDE0",
    "SLIDE1",
    "SLIDE2",
    "SLIDE3",
    "PRESS0",
    "PRESS1",
    "PRESS2",
    "PRESS3",
    "LIFT0",
    "LIFT1",
    "LIFT2",
    "LIFT3",
    "SAMPLER",
    "WAVETABlE",
    "EFFECT_CHAIN",
    "MM_INSTANCE1",
    "MM_INSTANCE2",
    "MULTI_MOD",
};

struct Tag
{
    std::string name;
    std::size_t start = 0;
    std::size_t end = 0;
    bool closing = false;
    bool selfClosing = false;
    std::vector<std::pair<std::string, AttributeValue>> attributes;
};

struct StackEntry
{
    std::string name;
    std::size_t start = 0;
    std::optional<std::size_t> topLevelIndex;
    std::optional<std::size_t> connectionIndex;
};

void addDiagnostic(PresetDocument::Data& data, std::string_view code, std::string_view message, std::size_t offset)
{
    data.diagnostics.push_back({std::string(code), std::string(message), offset});
}

bool isNameCharacter(char character)
{
    return (character >= 'a' && character <= 'z')
        || (character >= 'A' && character <= 'Z')
        || (character >= '0' && character <= '9')
        || character == '_' || character == ':' || character == '-';
}

bool scanTag(const std::string& bytes, std::size_t start, Tag& tag, std::size_t& errorOffset)
{
    const std::size_t size = bytes.size();
    std::size_t end = start + 1;
    bool quoted = false;
    while (end < size)
    {
        const char character = bytes[end++];
        if (character == '"')
            quoted = !quoted;
        else if (character == '>' && !quoted)
            break;
    }
    if (end > size || bytes[end - 1] != '>' || quoted)
    {
        errorOffset = start;
        return false;
    }

    tag.start = start;
    tag.end = end;
    std::size_t cursor = start + 1;
    if (cursor < end && bytes[cursor] == '?')
    {
        tag.name = "?";
        tag.selfClosing = true;
        return true;
    }
    if (cursor < end && bytes[cursor] == '/')
    {
        tag.closing = true;
        ++cursor;
    }
    const std::size_t nameStart = cursor;
    while (cursor < end && isNameCharacter(bytes[cursor]))
        ++cursor;
    tag.name.assign(bytes, nameStart, cursor - nameStart);
    if (tag.name.empty())
    {
        errorOffset = start;
        return false;
    }
    if (tag.closing)
        return true;

    std::size_t last = end - 2;
    while (last > cursor && (bytes[last] == ' ' || bytes[last] == '\t' || bytes[last] == '\r' || bytes[last] == '\n'))
        --last;
    tag.selfClosing = last >= cursor && bytes[last] == '/';

    while (cursor < end - 1)
    {
        while (cursor < end - 1 && (bytes[cursor] == ' ' || bytes[cursor] == '\t' || bytes[cursor] == '\r' || bytes[cursor] == '\n'))
            ++cursor;
        const std::size_t attributeNameStart = cursor;
        while (cursor < end - 1 && isNameCharacter(bytes[cursor]))
            ++cursor;
        if (cursor == attributeNameStart)
        {
            ++cursor;
            continue;
        }
        const std::string attributeName(bytes, attributeNameStart, cursor - attributeNameStart);
        while (cursor < end - 1 && (bytes[cursor] == ' ' || bytes[cursor] == '\t'))
            ++cursor;
        if (cursor >= end - 1 || bytes[cursor] != '=')
        {
            errorOffset = attributeNameStart;
            return false;
        }
        ++cursor;
        if (cursor >= end - 1 || bytes[cursor] != '"')
        {
            errorOffset = cursor;
            return false;
        }
        const std::size_t valueStart = ++cursor;
        while (cursor < end - 1 && bytes[cursor] != '"')
            ++cursor;
        if (cursor >= end - 1)
        {
            errorOffset = valueStart;
            return false;
        }
        tag.attributes.push_back({
            attributeName,
            {std::string(bytes, valueStart, cursor - valueStart), {valueStart, cursor}},
        });
        ++cursor;
    }
    return true;
}

const AttributeValue* findAttribute(const Tag& tag, const std::string& name)
{
    const auto found = std::find_if(tag.attributes.begin(), tag.attributes.end(),
        [&name](const auto& attribute) { return attribute.first == name; });
    return found == tag.attributes.end() ? nullptr : &found->second;
}

bool validNumber(std::string_view token)
{
    if (token.empty())
        return false;
    std::size_t cursor = token.front() == '-' ? 1 : 0;
    if (cursor == token.size())
        return false;
    bool digit = false;
    while (cursor < token.size() && token[cursor] >= '0' && token[cursor] <= '9')
    {
        digit = true;
        ++cursor;
    }
    if (cursor < token.size() && token[cursor] == '.')
    {
        ++cursor;
        bool fraction = false;
        while (cursor < token.size() && token[cursor] >= '0' && token[cursor] <= '9')
        {
            fraction = true;
            ++cursor;
        }
        if (!fraction)
            return false;
    }
    return digit && cursor == token.size();
}

bool validUuid(const std::string& value)
{
    if (value.size() != 32)
        return false;
    return std::all_of(value.begin(), value.end(), [](char character) {
        return (character >= '0' && character <= '9')
            || (character >= 'a' && character <= 'f');
    });
}

void validateAttributeNumber(PresetDocument::Data& data, const AttributeValue& value, std::string_view field)
{
    if (!validNumber(value.value))
        addDiagnostic(data, "invalid-number", std::string(field) + " has an invalid decimal token.", value.valueSpan.start);
}

bool insideModMatrix(const std::vector<StackEntry>& stack)
{
    return std::any_of(stack.begin(), stack.end(), [](const StackEntry& entry) {
        return entry.name == "MODMATRIX";
    });
}

std::shared_ptr<const PresetDocument> parseDocument(std::string bytes, std::uint64_t revision)
{
    auto data = std::make_shared<PresetDocument::Data>();
    data->bytes = std::make_shared<const std::string>(std::move(bytes));
    data->revision = revision;
    std::vector<StackEntry> stack;
    std::set<std::string> parameterIds;
    std::set<std::string> presentBlocks;
    bool sawRoot = false;
    bool rootClosed = false;

    std::size_t cursor = 0;
    while (cursor < data->bytes->size())
    {
        const std::size_t start = data->bytes->find('<', cursor);
        if (start == std::string::npos)
            break;
        Tag tag;
        std::size_t errorOffset = start;
        if (!scanTag(*data->bytes, start, tag, errorOffset))
        {
            addDiagnostic(*data, "malformed-tag", "Cannot parse the tag.", errorOffset);
            break;
        }
        cursor = tag.end;
        if (tag.name == "?")
            continue;

        if (tag.closing)
        {
            if (stack.empty() || stack.back().name != tag.name)
            {
                addDiagnostic(*data, "unbalanced-tag", "Closing tag does not match the open tag.", tag.start);
                if (!stack.empty())
                    stack.pop_back();
                continue;
            }
            StackEntry entry = stack.back();
            stack.pop_back();
            if (entry.topLevelIndex)
                data->blocks[*entry.topLevelIndex].span.end = tag.end;
            if (tag.name == "EQUATOR_PRESET")
                rootClosed = true;
            continue;
        }

        const bool isTopLevel = stack.size() == 1 && stack.front().name == "EQUATOR_PRESET";
        std::optional<std::size_t> topLevelIndex;
        if (isTopLevel)
        {
            topLevelIndex = data->blocks.size();
            data->blocks.push_back({tag.name, {tag.start, tag.end}});
            if (!tag.selfClosing)
                presentBlocks.insert(tag.name);
            else
                presentBlocks.insert(tag.name);
        }

        if (tag.name == "EQUATOR_PRESET" && stack.empty())
        {
            if (sawRoot)
                addDiagnostic(*data, "duplicate-root", "The document has more than one root.", tag.start);
            sawRoot = true;
            const AttributeValue* version = findAttribute(tag, "version");
            const AttributeValue* uuid = findAttribute(tag, "uuid");
            const AttributeValue* tags = findAttribute(tag, "tags");
            const AttributeValue* description = findAttribute(tag, "description");
            if (!version || !uuid || !tags || !description)
                addDiagnostic(*data, "missing-root-attribute", "The root is missing a required attribute.", tag.start);
            if (version)
                data->version = *version;
            if (uuid)
                data->uuid = *uuid;
            if (tags)
                data->tags = *tags;
            if (description)
                data->description = *description;
        }

        if (tag.name == "PARAM")
        {
            const AttributeValue* id = findAttribute(tag, "id");
            const AttributeValue* value = findAttribute(tag, "value");
            if (!id || !value)
                addDiagnostic(*data, "invalid-param", "PARAM requires id and value attributes.", tag.start);
            else
            {
                data->parameters.push_back({id->value, *value});
                validateAttributeNumber(*data, *value, id->value);
                if (!parameterIds.insert(id->value).second)
                    addDiagnostic(*data, "duplicate-param", "A PARAM id occurs more than once.", id->valueSpan.start);
            }
        }

        std::optional<std::size_t> connectionIndex;
        if (tag.name == "CONNECTION" && insideModMatrix(stack))
        {
            const AttributeValue* source = findAttribute(tag, "source");
            const AttributeValue* destination = findAttribute(tag, "dest");
            const AttributeValue* weight = findAttribute(tag, "weight");
            if (!source || !destination || !weight)
                addDiagnostic(*data, "invalid-connection", "CONNECTION requires source, dest, and weight attributes.", tag.start);
            else
            {
                connectionIndex = data->connections.size();
                data->connections.push_back({source->value, destination->value, *weight, {}});
                validateAttributeNumber(*data, *weight, "MODMATRIX weight");
            }
        }
        else if (tag.name == "NODE" && insideModMatrix(stack))
        {
            const auto connection = std::find_if(stack.rbegin(), stack.rend(), [](const StackEntry& entry) {
                return entry.connectionIndex.has_value();
            });
            if (connection != stack.rend())
            {
                const AttributeValue* x = findAttribute(tag, "x");
                const AttributeValue* y = findAttribute(tag, "y");
                const AttributeValue* coef = findAttribute(tag, "coef");
                if (!x || !y)
                    addDiagnostic(*data, "invalid-node", "MODMATRIX NODE requires x and y attributes.", tag.start);
                else
                {
                    ModMatrixNode node{*x, *y, coef ? std::optional<AttributeValue>(*coef) : std::nullopt};
                    data->connections[*connection->connectionIndex].nodes.push_back(std::move(node));
                    validateAttributeNumber(*data, *x, "MODMATRIX node x");
                    validateAttributeNumber(*data, *y, "MODMATRIX node y");
                    if (coef)
                        validateAttributeNumber(*data, *coef, "MODMATRIX node coef");
                }
            }
        }

        if (!tag.selfClosing)
            stack.push_back({tag.name, tag.start, topLevelIndex, connectionIndex});
    }

    if (!sawRoot)
        addDiagnostic(*data, "missing-root", "EQUATOR_PRESET root is missing.", 0);
    if (sawRoot && !rootClosed)
        addDiagnostic(*data, "unbalanced-root", "EQUATOR_PRESET root is not closed.", 0);
    for (const StackEntry& entry : stack)
        addDiagnostic(*data, "unclosed-tag", std::string("Tag ") + entry.name + " is not closed.", entry.start);
    if (data->version.value != "2.0.11")
        addDiagnostic(*data, "invalid-version", "Preset version must be 2.0.11.", data->version.valueSpan.start);
    if (!validUuid(data->uuid.value))
        addDiagnostic(*data, "invalid-uuid", "Preset UUID must be 32 lowercase hexadecimal characters.", data->uuid.valueSpan.start);
    for (const char* required : requiredBlocks)
    {
        if (presentBlocks.find(required) == presentBlocks.end())
            addDiagnostic(*data, "missing-block", std::string("Required top-level block is missing: ") + required + ".", 0);
    }

    return DocumentFactory::create(std::move(data));
}

} // namespace

ParseResult parse(std::string bytes)
{
    return {parseDocument(std::move(bytes), 0)};
}

} // namespace solstice::preset
