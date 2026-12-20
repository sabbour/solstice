#include "schema/ControlCatalog.h"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <optional>
#include <string>

namespace solstice::ui
{
namespace
{
constexpr std::array<std::string_view, 3> sourceTypes { "Noise", "Sampler", "Granular" };
constexpr std::array<std::string_view, 2> liveWavetableSuffixes {
    "Wavetable Position", "Wavetable Symmetry" };

// The parts of "Source N <Type> <name>": the source number and the text after "Source N ".
struct SourceField
{
    int source { 0 };
    std::string_view suffix;
    std::string_view type;
};

std::optional<SourceField> sourceField(std::string_view id)
{
    constexpr std::string_view prefix { "Source " };
    if (id.size() < prefix.size() + 2 || id.substr(0, prefix.size()) != prefix)
        return std::nullopt;
    const auto digit = id[prefix.size()];
    if (digit < '1' || digit > '6' || id[prefix.size() + 1] != ' ')
        return std::nullopt;
    const auto suffix = id.substr(prefix.size() + 2);
    for (const auto type : sourceTypes)
        if (suffix.size() > type.size() + 1 && suffix.substr(0, type.size()) == type && suffix[type.size()] == ' ')
            return SourceField { digit - '0', suffix, type };
    return std::nullopt;
}

bool liveWavetableField(std::string_view id) noexcept
{
    constexpr std::string_view prefix { "Source " };
    if (id.size() < prefix.size() + 3 || id.substr(0, prefix.size()) != prefix
        || id[prefix.size()] < '1' || id[prefix.size()] > '6'
        || id[prefix.size() + 1] != ' ')
        return false;
    const auto suffix = id.substr(prefix.size() + 2);
    return std::find(
        liveWavetableSuffixes.begin(), liveWavetableSuffixes.end(), suffix)
        != liveWavetableSuffixes.end();
}

std::string sourceId(int source, std::string_view suffix)
{
    return "Source " + std::to_string(source) + " " + std::string(suffix);
}

// The text that a copy owns. The deque keeps each entry at one address, so the views in spec stay valid.
struct Copy
{
    std::string id;
    std::string section;
    std::deque<std::string> dependencies;
    ControlSpec spec;
};

struct Table
{
    std::deque<Copy> copies;
    std::map<std::string, const ControlSpec*, std::less<>> specs;
    std::map<const ControlSpec*, const ControlSpec*> originals;
    std::vector<std::string_view> suffixes; // in catalog order
};

const ControlSpec* catalogSpec(int source, std::string_view suffix)
{
    return findControl(sourceId(source, suffix));
}

const Table& table()
{
    static const Table built = []
    {
        Table result;
        for (const auto& spec : controlCatalog())
            if (const auto field = sourceField(spec.schemaId))
                if (std::find(result.suffixes.begin(), result.suffixes.end(), field->suffix) == result.suffixes.end())
                    result.suffixes.push_back(field->suffix);
        for (const auto suffix : liveWavetableSuffixes)
            result.suffixes.push_back(suffix);

        for (const auto suffix : result.suffixes)
        {
            const ControlSpec* representative = nullptr;
            int representativeSource = 0;
            for (int source = 1; source <= 6 && representative == nullptr; ++source)
                if ((representative = catalogSpec(source, suffix)) != nullptr)
                    representativeSource = source;
            if (representative == nullptr)
                continue;

            for (int source = 1; source <= 6; ++source)
            {
                const auto* own = catalogSpec(source, suffix);
                if (own != nullptr && own->editability == Editability::Editable && !own->evidence.empty())
                {
                    result.specs.emplace(sourceId(source, suffix), own);
                    continue;
                }

                auto& copy = result.copies.emplace_back();
                copy.id = sourceId(source, suffix);
                copy.section = "Source " + std::to_string(source);
                copy.spec = *representative;
                copy.spec.schemaId = copy.id;
                copy.spec.section = copy.section;
                if (copy.spec.placement == ControlPlacement::Hidden)
                    copy.spec.placement = ControlPlacement::Primary;
                const auto liveFeedback = std::find(
                    liveWavetableSuffixes.begin(), liveWavetableSuffixes.end(), suffix)
                    != liveWavetableSuffixes.end();
                const auto noChoices = copy.spec.displayTransform.formula == DisplayFormula::Choice
                    && copy.spec.choices.empty();
                copy.spec.editability = liveFeedback || noChoices
                    ? Editability::ReadOnly : Editability::Editable;
                copy.spec.evidence.clear();
                // A dependency on a field of the copied source moves to the same field of Source N.
                const auto ownPrefix = "Source " + std::to_string(representativeSource) + " ";
                for (auto& dependency : copy.spec.dependencies)
                    if (dependency.fieldId.substr(0, ownPrefix.size()) == ownPrefix)
                        dependency.fieldId = copy.dependencies.emplace_back(
                            copy.section + " " + std::string(dependency.fieldId.substr(ownPrefix.size())));
                result.specs.emplace(copy.id, &copy.spec);
                result.originals.emplace(&copy.spec, representative);
            }
        }
        return result;
    }();
    return built;
}
} // namespace

const ControlSpec* findSourceControl(std::string_view schemaId)
{
    if (sourceField(schemaId) || liveWavetableField(schemaId))
    {
        const auto& specs = table().specs;
        if (const auto found = specs.find(schemaId); found != specs.end())
            return found->second;
    }
    return findControl(schemaId);
}

bool storedSourceControl(const ControlSpec& spec)
{
    const auto& originals = table().originals;
    return originals.find(&spec) != originals.end();
}

std::vector<const ControlSpec*> sourceTypeControls(int source, std::string_view type)
{
    std::vector<const ControlSpec*> result;
    if (source < 1 || source > 6 || std::find(sourceTypes.begin(), sourceTypes.end(), type) == sourceTypes.end())
        return result;
    for (const auto suffix : table().suffixes)
        if (suffix.substr(0, type.size()) == type && suffix[type.size()] == ' ')
            if (const auto* spec = findSourceControl(sourceId(source, suffix)))
                result.push_back(spec);
    return result;
}

const HelpSpec* findSourceHelp(std::string_view id)
{
    if (const auto* help = findHelp(id))
        return help;
    const auto* spec = findSourceControl(id);
    if (spec == nullptr)
        return nullptr;
    const auto& originals = table().originals;
    const auto found = originals.find(spec);
    return found != originals.end() ? findHelp(found->second->schemaId) : nullptr;
}
} // namespace solstice::ui
