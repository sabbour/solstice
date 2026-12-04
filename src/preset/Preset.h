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

struct Edit
{
    std::size_t start = 0;
    std::size_t end = 0;
    std::string replacement;
    std::string fieldId;
    std::string expectedOriginal;
};

struct EditPlan
{
    std::uint64_t sourceRevision = 0;
    std::vector<Edit> edits;
};

struct PlanResult
{
    EditPlan plan;
    std::vector<Diagnostic> diagnostics;
    bool valid() const;
};

struct ApplyResult
{
    std::shared_ptr<const PresetDocument> document;
    std::vector<Diagnostic> diagnostics;
    bool valid() const;
};

PlanResult planParamValue(const PresetDocument& document, const std::string& id, std::string replacement);
PlanResult planModMatrixWeight(const PresetDocument& document, std::size_t connectionIndex, std::string replacement);
PlanResult planModMatrixNodeX(const PresetDocument& document, std::size_t connectionIndex,
    std::size_t nodeIndex, std::string replacement);
PlanResult planModMatrixNodeY(const PresetDocument& document, std::size_t connectionIndex,
    std::size_t nodeIndex, std::string replacement);
PlanResult planModMatrixNodeCoef(const PresetDocument& document, std::size_t connectionIndex,
    std::size_t nodeIndex, std::string replacement);
PlanResult planRootUuid(const PresetDocument& document, std::string replacement);
PlanResult planRootTags(const PresetDocument& document, std::string replacement);
PlanResult planRootDescription(const PresetDocument& document, std::string replacement);
PlanResult planReplacement(const PresetDocument& document, const AttributeValue& value,
    std::string replacement, std::string fieldId);
ApplyResult apply(const PresetDocument& document, EditPlan plan);

class RandomSource
{
public:
    virtual ~RandomSource() = default;
    virtual std::uint32_t nextUInt32() = 0;
};

std::string newPresetUuid(RandomSource& source);
std::string newPresetUuid();

struct BaselineParameter
{
    std::string id;
    std::string defaultToken;
};

enum class BaselinePartKind
{
    Parameter,
    Opaque,
};

struct BaselinePart
{
    BaselinePartKind kind = BaselinePartKind::Opaque;
    std::size_t parameterIndex = 0;
    std::string opaqueText;
};

struct BaselineLayout
{
    std::string xmlDeclaration;
    std::string newline;
    int blankLinesAfterDeclaration = 0;
    std::string elementIndent;
    std::string rootContinuationIndent;
};

struct Baseline
{
    std::string version;
    std::string tags;
    std::string description;
    BaselineLayout layout;
    std::vector<BaselineParameter> parameters;
    std::vector<BaselinePart> parts;
};

const Baseline& baseline();
std::string emitCanonical(const Baseline& source, const std::string& uuid);

} // namespace solstice::preset
