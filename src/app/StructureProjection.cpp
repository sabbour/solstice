#include "StructureProjection.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace solstice::app
{
namespace
{
// The source names that the route evidence and the preset survey show, in the order of the Mod Matrix SOURCE list.
std::vector<std::string> knownSources()
{
    std::vector<std::string> result { "Amp Envelope:0" };
    for (int index = 2; index <= 5; ++index)
        result.push_back("Envelope " + std::to_string(index) + ":0");
    for (int index = 1; index <= 5; ++index)
        result.push_back("LFO " + std::to_string(index) + ":0");
    for (int index = 1; index <= 2; ++index)
        result.push_back("Multi-mod " + std::to_string(index) + ":0");
    for (int index = 1; index <= 4; ++index)
        result.push_back("Math " + std::to_string(index) + ":0");
    result.push_back("Strike 1:0");
    result.push_back("Glidetracking:0");
    return result;
}

// Each mapped destination in module order, with the schema ID that it modulates.
const std::vector<std::pair<std::string, std::string>>& destinationTable()
{
    static const auto table = []
    {
        std::vector<std::string> modules { "Amp Envelope", "Ring Modulator Mixer Gain", "Output Mixer Gain",
                                           "FX Routing Gain" };
        const auto numbered = [&modules](const std::string& stem, const std::string& suffix, int first, int last)
        {
            for (int index = first; index <= last; ++index)
                modules.push_back(stem + std::to_string(index) + suffix);
        };
        numbered("Source ", "", 1, 6);
        numbered("Source ", " Mixer Gain", 1, 6);
        numbered("Source ", " Filter", 1, 6);
        numbered("Filter ", "", 1, 2);
        numbered("Filter ", " Mixer Gain", 1, 2);
        numbered("Envelope ", "", 2, 5);
        numbered("LFO ", "", 1, 5);
        numbered("Multi-mod ", "", 1, 2);
        numbered("Math ", "", 1, 4);
        const auto effects = modules.size();
        numbered("Effect ", "", 1, 12);

        std::vector<std::pair<std::string, std::string>> result;
        std::set<std::string> seen;
        for (std::size_t module = 0; module < modules.size(); ++module)
        {
            const auto last = module >= effects ? 200 : 40;
            for (int index = 0; index <= last; ++index)
            {
                auto destination = modules[module] + ":" + std::to_string(index);
                if (const auto field = preset::routeDestinationField(destination))
                    if (seen.insert(field->field).second)
                        result.emplace_back(std::move(destination), field->field);
            }
        }
        return result;
    }();
    return table;
}

juce::String sourceName(const std::string& text)
{
    auto name = juce::String(text);
    if (name.fromLastOccurrenceOf(":", false, false).containsOnly("0123456789"))
        name = name.upToLastOccurrenceOf(":", false, false);
    // The document calls the Glide source Glidetracking and the Strike source Strike 1.
    if (name == "Glidetracking")
        return "Glide";
    if (name == "Strike 1")
        return "Strike";
    return name;
}

double number(const std::string& text)
{
    return juce::String(text).getDoubleValue();
}

void projectRoutes(const preset::PresetDocument& document, const ui::ControlValues& values, bool editable,
                   ui::SynthStructure& structure, StructureChoices& choices)
{
    auto& modulation = structure.modulation;
    modulation.sources.clear();
    modulation.destinations.clear();
    modulation.connections.clear();
    modulation.readOnly = !editable;
    modulation.modified = false;

    choices.sources = knownSources();
    for (const auto& connection : document.connections())
        if (std::find(choices.sources.begin(), choices.sources.end(), connection.source) == choices.sources.end())
            choices.sources.push_back(connection.source);
    for (const auto& source : choices.sources)
        modulation.sources.add(sourceName(source));

    // The DESTINATION list holds the mapped destinations of the fields in the preset and each stored destination.
    for (const auto& [destination, field] : destinationTable())
        if (values.count(juce::String(field)) != 0)
        {
            choices.destinations.push_back(destination);
            modulation.destinations.add(field);
        }
    const auto destinationIndex = [&](const std::string& destination)
    {
        const auto found = std::find(choices.destinations.begin(), choices.destinations.end(), destination);
        if (found != choices.destinations.end())
            return static_cast<int>(found - choices.destinations.begin());
        const auto field = preset::routeDestinationField(destination);
        choices.destinations.push_back(destination);
        modulation.destinations.add(field ? juce::String(field->field) : juce::String(destination));
        return static_cast<int>(choices.destinations.size()) - 1;
    };

    for (std::size_t index = 0; index < document.connections().size(); ++index)
    {
        const auto& connection = document.connections()[index];
        const auto field = preset::routeDestinationField(connection.destination);
        const auto scale = field ? field->amountScale : 1.0;
        choices.amountScales.push_back(scale);

        ui::ModulationConnectionModel row;
        row.id = "route." + juce::String(static_cast<int>(index));
        row.source = static_cast<int>(std::find(choices.sources.begin(), choices.sources.end(), connection.source)
                                      - choices.sources.begin());
        row.destination = destinationIndex(connection.destination);
        row.weight = juce::jlimit(-1.0, 1.0, number(connection.weight.value) * scale);
        for (const auto& node : connection.nodes)
            row.curve.push_back({ number(node.x.value), number(node.y.value) });
        modulation.connections.push_back(std::move(row));
    }
}

void projectKeytracking(const preset::PresetDocument& document, ui::SynthStructure& structure)
{
    std::map<std::size_t, std::vector<ui::GraphPoint>> curves;
    for (const auto& point : document.keytrackingPoints())
        curves[point.curve].push_back({ number(point.pitch.value), number(point.amount.value) });
    structure.keytracking.clear();
    structure.keytrackingModified = false;
    for (auto& [curve, points] : curves)
    {
        const auto number = juce::String(static_cast<int>(curve));
        structure.keytracking.push_back({ "keytracking." + number, "Curve " + number, std::move(points) });
    }
}

void projectWavetables(const preset::PresetDocument& document, const std::vector<WavetableEntry>& wavetables,
                       ui::SynthStructure& structure, StructureChoices& choices)
{
    structure.wavetableSlots.clear();
    structure.sourceContent.clear();
    for (const auto& entry : wavetables)
    {
        structure.wavetableSlots.push_back({ juce::String(entry.name), {} });
        choices.wavetables.push_back({ entry.id, entry.name });
    }

    for (const auto& slot : document.wavetableSlots())
    {
        const auto found = std::find_if(choices.wavetables.begin(), choices.wavetables.end(),
                                        [&slot](const WavetableChoice& choice) { return choice.id == slot.id.value; });
        if (found != choices.wavetables.end())
        {
            structure.sourceContent.push_back(structure.wavetableSlots[static_cast<std::size_t>(
                                                                           found - choices.wavetables.begin())]
                                                  .name);
            continue;
        }
        const auto name = slot.name ? slot.name->value : slot.id.value;
        structure.sourceContent.push_back(juce::String(name));
        if (slot.id.value.empty())
            continue;
        structure.wavetableSlots.push_back({ juce::String(name), {} });
        choices.wavetables.push_back({ slot.id.value, slot.name ? std::optional<std::string>(slot.name->value)
                                                                 : std::nullopt });
    }
}

void projectEffectSettings(const preset::PresetDocument& document, ui::ControlValues& values)
{
    std::map<std::string, const preset::ParameterRecord*> parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace(parameter.id, &parameter);

    for (int slot = 1; slot <= 12; ++slot)
    {
        const auto prefix = "Effect " + std::to_string(slot) + " ";
        const auto type = parameters.find(prefix + "Type");
        if (type == parameters.end())
            continue;
        const auto kind = static_cast<preset::EffectType>(juce::roundToInt(number(type->second->value.value)));
        for (const auto& setting : preset::effectSettings(kind))
        {
            const auto found = parameters.find(prefix + setting.name);
            if (found == parameters.end())
                continue;
            ui::FieldValue field { number(found->second->value.value) };
            field.token = juce::String(found->second->value.value);
            values[juce::String(prefix + setting.name)] = std::move(field);
        }
    }
}
} // namespace

std::optional<std::string> routeSourceText(const ui::ModulationSourceId& source)
{
    const auto index = source.index;
    switch (source.kind)
    {
        case ui::ModulatorKind::Envelope:
            if (index == 0)
                return "Amp Envelope:0";
            if (index >= 1 && index <= 4)
                return "Envelope " + std::to_string(index + 1) + ":0";
            break;
        case ui::ModulatorKind::Lfo:
            if (index >= 0 && index <= 4)
                return "LFO " + std::to_string(index + 1) + ":0";
            if (index == 5 || index == 6)
                return "Multi-mod " + std::to_string(index - 4) + ":0";
            break;
        case ui::ModulatorKind::Math:
            if (index >= 0 && index <= 3)
                return "Math " + std::to_string(index + 1) + ":0";
            break;
        case ui::ModulatorKind::Expression:
            if (index == 0)
                return "Strike 1:0";
            if (index == 1)
                return "Glidetracking:0";
            break;
        case ui::ModulatorKind::Macro:
        case ui::ModulatorKind::Random:
        case ui::ModulatorKind::Keytracking:
            break;
    }
    return std::nullopt;
}

std::optional<std::string> routeDestinationText(std::string_view field)
{
    for (const auto& [destination, mapped] : destinationTable())
        if (mapped == field)
            return destination;
    return std::nullopt;
}

StructureChoices projectStructure(const preset::PresetDocument& document,
                                  const std::vector<WavetableEntry>& wavetables, bool editable,
                                  ui::SynthStructure& structure, ui::ControlValues& values)
{
    StructureChoices choices;
    projectEffectSettings(document, values);
    projectRoutes(document, values, editable, structure, choices);
    projectKeytracking(document, structure);
    projectWavetables(document, wavetables, structure, choices);
    structure.structuralEdits = editable;
    return choices;
}
} // namespace solstice::app
