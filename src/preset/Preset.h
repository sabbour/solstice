#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace solstice::preset
{

struct ByteSpan
{
    std::size_t start = 0;
    std::size_t end = 0;
};

struct AttributeValue
{
    std::string value;
    ByteSpan valueSpan;
};

struct Diagnostic
{
    std::string code;
    std::string message;
    std::size_t offset = 0;
};

struct ParameterRecord
{
    std::string id;
    AttributeValue value;
};

struct TopLevelBlock
{
    std::string name;
    ByteSpan span;
};

struct ModMatrixNode
{
    AttributeValue x;
    AttributeValue y;
    std::optional<AttributeValue> coef;
};

struct ModMatrixConnection
{
    std::string source;
    std::string destination;
    AttributeValue weight;
    std::vector<ModMatrixNode> nodes;
};

class PresetDocument
{
public:
    struct Data;

    const std::shared_ptr<const std::string>& bytes() const;
    std::uint64_t revision() const;
    const AttributeValue& version() const;
    const AttributeValue& uuid() const;
    const AttributeValue& tags() const;
    const AttributeValue& description() const;
    const std::vector<ParameterRecord>& parameters() const;
    const std::vector<TopLevelBlock>& blocks() const;
    const std::vector<ModMatrixConnection>& connections() const;
    const std::vector<Diagnostic>& diagnostics() const;
    bool valid() const;

private:
    explicit PresetDocument(std::shared_ptr<const Data> data);
    std::shared_ptr<const Data> data_;

    friend class DocumentFactory;
};

struct ParseResult
{
    std::shared_ptr<const PresetDocument> document;
    bool valid() const;
    const std::vector<Diagnostic>& diagnostics() const;
};

ParseResult parse(std::string bytes);

} // namespace solstice::preset
