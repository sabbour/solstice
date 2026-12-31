#include "StructureProjection.h"

#include "Modulation.h"
#include "RuntimePreset.h"
#include "panels/ModulationPopup.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace solstice::editor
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
    for (int index = 1; index <= 4; ++index)
        result.push_back("Note On Randomise " + std::to_string(index) + ":0");
    result.push_back("Note On Flip Flop 1:0");
    for (int index = 1; index <= 4; ++index)
        result.push_back("Keytracking " + std::to_string(index) + ":0");
    for (int index = 0; index < 5; ++index)
        result.push_back("Macro:" + std::to_string(index));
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
    if (text.size() == 7 && text.compare(0, 6, "Macro:") == 0 && text.back() >= '0' && text.back() <= '4')
        return ui::modulationSourceName({ ui::ModulatorKind::Macro, text.back() - '0' });
    if (name.fromLastOccurrenceOf(":", false, false).containsOnly("0123456789"))
        name = name.upToLastOccurrenceOf(":", false, false);
    // The document calls the Glide source Glidetracking and the Strike source Strike 1.
    if (name == "Glidetracking")
        return "Glide";
    if (name == "Strike 1")
        return "Strike";
    if (name.startsWith("Note On Randomise "))
        return "Random " + name.fromLastOccurrenceOf(" ", false, false);
    if (name == "Note On Flip Flop 1")
        return "Flip Flop";
    return name;
}

double number(const std::string& text)
{
    return juce::String(text).getDoubleValue();
}

// The MPE dimension of a route source name, or None for a source that is not a gesture.
ui::MpeDimension sourceDimension(const juce::String& name)
{
    static constexpr std::array<std::pair<const char*, ui::MpeDimension>, 5> dimensions { {
        { "Strike", ui::MpeDimension::Strike },
        { "Glide", ui::MpeDimension::Glide },
        { "Slide", ui::MpeDimension::Slide },
        { "Press", ui::MpeDimension::Press },
        { "Lift", ui::MpeDimension::Lift },
    } };
    for (const auto& [prefix, dimension] : dimensions)
        if (name.startsWith(prefix))
            return dimension;
    return ui::MpeDimension::None;
}

std::pair<double, double> sourceInputRange(const juce::String& name, const ui::ControlValues& values)
{
    const auto range = [&values](const juce::String& module)
    {
        const auto level = values.find(module + " Level");
        if (level == values.end())
            return std::pair { 0.0, 1.0 };
        const auto amount = juce::jlimit(0.0, 1.0, level->second.raw);
        const auto polarity = values.find(module + " Polarity");
        if (polarity != values.end() && polarity->second.raw >= 0.5)
            return std::pair { 0.5 - amount * 0.5, 0.5 + amount * 0.5 };
        return std::pair { 0.0, amount };
    };

    if (name == "Amp Envelope" || name.startsWith("Envelope ")
        || name.startsWith("LFO ") || name.startsWith("Multi-mod "))
        return range(name);
    return { 0.0, 1.0 };
}

double curveValue(const std::vector<ui::GraphPoint>& curve, const double x)
{
    if (curve.empty())
        return x;
    const auto closest = std::min_element(curve.begin(), curve.end(),
                                          [x](const auto& a, const auto& b)
                                          { return std::abs(a.x - x) < std::abs(b.x - x); });
    auto result = closest->y;
    for (std::size_t index = 1; index < curve.size(); ++index)
    {
        const auto& before = curve[index - 1];
        const auto& after = curve[index];
        const auto low = std::min(before.x, after.x);
        const auto high = std::max(before.x, after.x);
        if (x >= low && x <= high && high > low)
        {
            const auto amount = (x - before.x) / (after.x - before.x);
            result = before.y + amount * (after.y - before.y);
            break;
        }
    }
    return result;
}

std::pair<double, double> reachableCurveRange(const std::vector<ui::GraphPoint>& curve,
                                              double low, double high)
{
    auto first = curveValue(curve, low);
    auto last = curveValue(curve, high);
    auto result = std::pair { std::min(first, last), std::max(first, last) };
    for (const auto& point : curve)
        if (point.x >= low && point.x <= high)
        {
            result.first = std::min(result.first, point.y);
            result.second = std::max(result.second, point.y);
        }
    return result;
}

// Returns true when the engine reads the route source as bipolar, as PresetProcessor::modulationSourceValue does.
// A bipolar source gives 2 * curve(x) - 1, so its span reaches below zero.
bool bipolarSource(const std::string& source, const ui::ControlValues& values)
{
    const auto lane = synth::liveRouteInput(source);
    if (!lane)
        return false;
    const auto raw = [&values](const juce::String& id, double fallback)
    {
        const auto found = values.find(id);
        return found == values.end() ? fallback : found->second.raw;
    };
    const auto route = synth::liveRouteLane(*lane);
    const auto number = juce::String(static_cast<int>(route.target) + 1);
    switch (route.source)
    {
    case synth::RuntimeModulationSource::Glide: return true;
    case synth::RuntimeModulationSource::Slide: return raw("Slide Absolute To Relative Mode Enabled", 1.0) > 0.5;
    case synth::RuntimeModulationSource::Lfo: return raw("LFO " + number + " Polarity", 0.0) > 0.5;
    case synth::RuntimeModulationSource::MultiMod: return raw("Multi-mod " + number + " Polarity", 0.0) > 0.5;
    case synth::RuntimeModulationSource::Randomise: return raw("Randomise " + number, 1.0) == 0.0;
    case synth::RuntimeModulationSource::FlipFlop: return raw("Flip Flop 1", 1.0) == 0.0;
    default: return false;
    }
}

// Sets the static movement span of each routed destination field. Each route adds the amount times the lowest and
// the highest curve output in the source's reachable range. Routes from different dimensions give None.
void projectSpans(const preset::PresetDocument& document, const ui::SynthStructure& structure,
                  ui::ControlValues& values)
{
    for (auto& [id, value] : values)
        value.modulation.reset();

    const auto& modulation = structure.modulation;
    for (std::size_t index = 0; index < modulation.connections.size(); ++index)
    {
        const auto& row = modulation.connections[index];
        if (row.destination < 0 || row.destination >= modulation.destinations.size())
            continue;
        const auto found = values.find(modulation.destinations[row.destination]);
        if (found == values.end())
            continue;

        const auto dimension = row.source >= 0 && row.source < modulation.sources.size()
            ? sourceDimension(modulation.sources[row.source])
            : ui::MpeDimension::None;
        const auto input = row.source >= 0 && row.source < modulation.sources.size()
            ? sourceInputRange(modulation.sources[row.source], values)
            : std::pair { 0.0, 1.0 };
        const auto [curveLow, curveHigh] = reachableCurveRange(row.curve, input.first, input.second);
        const auto& connection = document.connections()[index];
        const auto bipolar = bipolarSource(connection.source, values);
        const auto low = bipolar ? 2.0 * curveLow - 1.0 : curveLow;
        const auto high = bipolar ? 2.0 * curveHigh - 1.0 : curveHigh;
        const auto field = preset::routeDestinationField(connection.destination);
        const auto weight = number(connection.weight.value) * (field ? field->amountScale : 1.0);

        auto& span = found->second.modulation;
        if (! span.has_value())
            span = ui::ModulationVisual { 0.0, 0.0, dimension, std::nullopt };
        else if (span->dimension != dimension)
            span->dimension = ui::MpeDimension::None;
        span->minimum += std::min(weight * low, weight * high);
        span->maximum += std::max(weight * low, weight * high);
    }
}

void projectRoutes(const preset::PresetDocument& document, const ui::ControlValues& values, bool editable,
                   ui::SynthStructure& structure, StructureChoices& choices,
                   std::uint64_t revision, std::uint64_t generation)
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
        row.revision = revision;
        row.generation = generation;
        row.storedSource = connection.source;
        row.storedDestination = connection.destination;
        row.curveLocked = routeCurveLock(document, index);
        row.source = static_cast<int>(std::find(choices.sources.begin(), choices.sources.end(), connection.source)
                                      - choices.sources.begin());
        row.destination = destinationIndex(connection.destination);
        row.weight = juce::jlimit(-1.0, 1.0, number(connection.weight.value) * scale);
        for (const auto& node : connection.nodes)
        {
            row.curve.push_back({ number(node.x.value), number(node.y.value) });
            row.bends.push_back(
                node.coef
                    ? juce::jlimit(-1.0, 1.0, number(node.coef->value))
                    : 0.0);
        }
        if (const auto input = synth::liveRouteInput(connection.source); input && field)
        {
            // The static span reads an empty curve as a straight line, so the marker does too.
            auto points = row.curve.empty() ? std::vector<ui::GraphPoint> { { 0.0, 0.0 }, { 1.0, 1.0 } } : row.curve;
            if (points.size() <= synth::maxCurvePoints)
            {
                std::array<synth::ModulationCurveInput, synth::maxCurvePoints> nodes {};
                for (std::size_t point = 0; point < points.size(); ++point)
                    nodes[point] = { static_cast<float>(points[point].x), static_cast<float>(points[point].y),
                                     point + 1 < points.size() && point < row.bends.size()
                                         ? static_cast<float>(row.bends[point]) : 0.0F };
                const auto compiled = synth::compileModulationCurve(nodes.data(), points.size());
                if (compiled.valid())
                    choices.liveRoutes.push_back(
                        { field->field, *input, compiled.curve, number(connection.weight.value) * scale });
            }
        }
        modulation.connections.push_back(std::move(row));
    }
}

// The mode of a stored Keytracking token. Only a complete fixed-format number from 0 to 3 has a known meaning. The
// native compiler accepts the same format, so a token such as 2e0 stays Unknown here and the view does not show a mode
// that playback rejects.
ui::KeytrackingMode keytrackingMode(const std::string& token)
{
    double value = 0.0;
    const auto* end = token.data() + token.size();
    const auto [stop, error] = std::from_chars(token.data(), end, value, std::chars_format::fixed);
    if (token.empty() || error != std::errc {} || stop != end)
        return ui::KeytrackingMode::Unknown;
    if (value == 0.0)
        return ui::KeytrackingMode::Add;
    if (value == 1.0)
        return ui::KeytrackingMode::Scale;
    if (value == 2.0)
        return ui::KeytrackingMode::LimitMax;
    if (value == 3.0)
        return ui::KeytrackingMode::LimitMin;
    return ui::KeytrackingMode::Unknown;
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
        ui::KeytrackingCurve item { "keytracking." + number, "Curve " + number, std::move(points),
                                    static_cast<int>(curve) - 1 };
        const auto& stored = document.keytrackingCurves();
        const auto block = std::find_if(stored.begin(), stored.end(),
                                        [index = curve](const preset::KeytrackingCurve& entry)
                                        { return entry.curve == index; });
        if (block != stored.end())
        {
            item.modeToken = juce::String(block->mode.value);
            item.mode = keytrackingMode(block->mode.value);
        }
        structure.keytracking.push_back(std::move(item));
    }
}

ui::ContentOrigin contentOrigin(WavetableSource source)
{
    switch (source)
    {
    case WavetableSource::BuiltIn: return ui::ContentOrigin::BuiltIn;
    case WavetableSource::Soundpack: return ui::ContentOrigin::Soundpack;
    case WavetableSource::User: return ui::ContentOrigin::User;
    case WavetableSource::BaseLibrary: break;
    }
    return ui::ContentOrigin::Factory;
}

template <class Entry>
ui::ContentItem contentItem(const Entry& entry)
{
    return { juce::String::fromUTF8(entry.name.c_str()), juce::String::fromUTF8(entry.category.c_str()),
             juce::String::fromUTF8(entry.pack.c_str()), contentOrigin(entry.source),
             juce::String(entry.file.wstring().c_str()), true };
}

ui::ContentItem storedItem(const juce::String& name, bool available)
{
    return { name, "Stored in preset", {}, ui::ContentOrigin::Stored, {}, available };
}

void projectWavetables(const preset::PresetDocument& document, const std::vector<WavetableEntry>& wavetables,
                       ui::SynthStructure& structure, StructureChoices& choices)
{
    structure.wavetableSlots.clear();
    structure.sourceContent.clear();
    structure.sourceWavetable.assign(6, -1);
    for (const auto& entry : wavetables)
    {
        structure.wavetableSlots.push_back({ juce::String::fromUTF8(entry.name.c_str()), {}, contentItem(entry) });
        choices.wavetables.push_back({ entry.id, entry.name });
    }

    for (const auto& slot : document.wavetableSlots())
    {
        const auto found = std::find_if(choices.wavetables.begin(), choices.wavetables.end(),
                                        [&slot](const WavetableChoice& choice) { return choice.id == slot.id.value; });
        if (found != choices.wavetables.end())
        {
            const auto index = static_cast<std::size_t>(found - choices.wavetables.begin());
            structure.sourceContent.push_back(structure.wavetableSlots[index].name);
            if (slot.source < structure.sourceWavetable.size())
                structure.sourceWavetable[slot.source] = static_cast<int>(index);
            continue;
        }
        const auto name = slot.name && !slot.name->value.empty() ? slot.name->value : slot.id.value;
        structure.sourceContent.push_back(juce::String(name));
        if (slot.id.value.empty())
            continue;
        if (slot.source < structure.sourceWavetable.size())
            structure.sourceWavetable[slot.source] = static_cast<int>(structure.wavetableSlots.size());
        structure.wavetableSlots.push_back({ juce::String(name), {}, storedItem(juce::String(name), true) });
        choices.wavetables.push_back({ slot.id.value, slot.name ? std::optional<std::string>(slot.name->value)
                                                                 : std::nullopt });
    }
}
std::string decodeAttribute(std::string_view text)
{
    static const std::array<std::pair<std::string_view, char>, 5> entities {
        { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } }
    };
    std::string decoded;
    for (std::size_t index = 0; index < text.size();)
    {
        const auto found = std::find_if(entities.begin(), entities.end(), [&](const auto& entity)
                                        { return text.substr(index, entity.first.size()) == entity.first; });
        if (found != entities.end())
        {
            decoded += found->second;
            index += found->first.size();
        }
        else
            decoded += text[index++];
    }
    return decoded;
}

// MacroDescriptions holds one element for each macro, for example <MacroDescription:0 Value="Rhythm Mod"/>.
// The name is not an XML name, so Solstice reads the bytes of the block. Index 0 to 4 is Macro 1, 2, 3, X, and Y.
void projectMacroDescriptions(const preset::PresetDocument& document, ui::SynthStructure& structure)
{
    structure.macroDescriptions.clear();
    const auto block = std::find_if(document.blocks().begin(), document.blocks().end(),
                                    [](const preset::TopLevelBlock& found) { return found.name == "MacroDescriptions"; });
    if (block == document.blocks().end())
        return;

    const std::string_view bytes { *document.bytes() };
    const auto text = bytes.substr(block->span.start, block->span.end - block->span.start);
    constexpr std::string_view tag { "<MacroDescription:" };
    constexpr std::string_view attribute { "Value=\"" };
    for (auto at = text.find(tag); at != std::string_view::npos; at = text.find(tag, at + tag.size()))
    {
        const auto indexStart = at + tag.size();
        auto indexEnd = indexStart;
        while (indexEnd < text.size() && text[indexEnd] >= '0' && text[indexEnd] <= '9')
            ++indexEnd;
        const auto elementEnd = text.find('>', indexEnd);
        const auto valueStart = text.find(attribute, indexEnd);
        if (indexEnd == indexStart || indexEnd - indexStart > 1 || elementEnd == std::string_view::npos
            || valueStart == std::string_view::npos || valueStart > elementEnd)
            continue;
        const auto macro = text[indexStart] - '0';
        const auto valueEnd = text.find('"', valueStart + attribute.size());
        if (macro >= ui::liveMacroCount || valueEnd == std::string_view::npos || valueEnd > elementEnd)
            continue;
        const auto value = decodeAttribute(text.substr(valueStart + attribute.size(),
                                                       valueEnd - valueStart - attribute.size()));
        if (!value.empty())
            structure.macroDescriptions.push_back({ "Macro " + juce::String(macro + 1), juce::String::fromUTF8(value.c_str()) });
    }
}

std::optional<double> parameterNumber(const preset::PresetDocument& document, std::string_view id)
{
    for (const auto& parameter : document.parameters())
        if (parameter.id == id)
            return number(parameter.value.value);
    return std::nullopt;
}

void projectInstruments(const preset::PresetDocument& document, const std::vector<InstrumentEntry>& instruments,
                        ui::SynthStructure& structure, StructureChoices& choices)
{
    structure.instrumentSlots.clear();
    structure.sourceInstrument.assign(6, -1);
    for (const auto& entry : instruments)
    {
        structure.instrumentSlots.push_back({ juce::String::fromUTF8(entry.name.c_str()), true, contentItem(entry) });
        choices.instruments.push_back({ entry.uuid, entry.name, true });
    }

    for (const auto& stored : document.samplerInstruments())
    {
        if (stored.uuid.value.empty())
            continue;
        auto found = std::find_if(choices.instruments.begin(), choices.instruments.end(),
                                  [&stored](const InstrumentChoice& choice) { return choice.uuid == stored.uuid.value; });
        if (found == choices.instruments.end())
        {
            const auto& name = stored.name.value.empty() ? stored.uuid.value : stored.name.value;
            structure.instrumentSlots.push_back({ juce::String(name), false, storedItem(juce::String(name), false) });
            choices.instruments.push_back({ stored.uuid.value, stored.name.value, false });
            found = choices.instruments.end() - 1;
        }
        if (stored.source < structure.sourceInstrument.size())
            structure.sourceInstrument[stored.source] = static_cast<int>(found - choices.instruments.begin());
    }

    // A Sampler or Granular source shows the name of its stored instrument instead of its wavetable.
    for (std::size_t source = 0; source < structure.sourceInstrument.size(); ++source)
    {
        auto type = parameterNumber(document, "Source " + std::to_string(source + 1) + " Type");
        // An Equator 1 source plays its fixed type, even when the file stores a type field.
        if (preset::isEquator1Version(document.version().value))
            if (const auto fixed = preset::equator1SourceType(static_cast<int>(source + 1)))
                type = static_cast<double>(*fixed);
        if (!type || (*type != static_cast<double>(preset::SourceType::Sampler)
                      && *type != static_cast<double>(preset::SourceType::Granular)))
            continue;
        if (structure.sourceContent.size() <= source)
            structure.sourceContent.resize(source + 1);
        const auto index = structure.sourceInstrument[source];
        structure.sourceContent[source] =
            index < 0 ? juce::String() : structure.instrumentSlots[static_cast<std::size_t>(index)].name;
    }
}

// The stored value range of an Expression curve. The stored points of a SLIDE curve keep the range of their first end
// point, because Equator2 converts them to the Slide mode only on load (PRESET_FORMAT.md). So only an empty SLIDE curve
// uses the Slide mode, as planExpressionPointAdd does. An unknown range uses the stored end points, or 0 to 1 for an
// empty curve.
std::pair<double, double> expressionRange(const preset::PresetDocument& document, const preset::ExpressionCurve& curve)
{
    const auto starts = [&curve](std::string_view prefix) { return curve.name.rfind(prefix, 0) == 0; };
    if (starts("STRIKE") || starts("PRESS") || starts("LIFT"))
        return { 0.0, 1.0 };
    if (starts("GLIDE"))
        return { -1.0, 1.0 };
    if (starts("SLIDE"))
    {
        const auto mode = parameterNumber(document, "Slide Absolute To Relative Mode Enabled");
        const auto first = curve.points.empty() ? std::nullopt
                                                : std::optional<double>(number(curve.points.front().x.value));
        if (first ? *first == 0.0 : mode == 0.0)
            return { 0.0, 1.0 };
        if (first ? *first == -1.0 : mode == 1.0)
            return { -1.0, 1.0 };
    }
    if (curve.points.size() >= 2)
    {
        const auto first = number(curve.points.front().x.value);
        const auto last = number(curve.points.back().x.value);
        if (last > first)
            return { first, last };
    }
    return { 0.0, 1.0 };
}

void projectExpression(const preset::PresetDocument& document, ui::SynthStructure& structure,
                       StructureChoices& choices, std::uint64_t revision, std::uint64_t generation)
{
    static constexpr std::array<std::pair<std::string_view, ui::MpeDimension>, 5> dimensions { {
        { "STRIKE", ui::MpeDimension::Strike },
        { "GLIDE", ui::MpeDimension::Glide },
        { "SLIDE", ui::MpeDimension::Slide },
        { "PRESS", ui::MpeDimension::Press },
        { "LIFT", ui::MpeDimension::Lift },
    } };
    auto& curves = structure.modulation.curves;
    curves.clear();
    for (const auto& [prefix, dimension] : dimensions)
        for (int instance = 0; instance < 4; ++instance)
        {
            const auto name = std::string(prefix) + std::to_string(instance);
            const auto found = std::find_if(document.expressionCurves().begin(), document.expressionCurves().end(),
                                            [&name](const preset::ExpressionCurve& curve) { return curve.name == name; });
            if (found == document.expressionCurves().end())
                continue;

            const auto [minimum, maximum] = expressionRange(document, *found);
            const ExpressionChoice choice { name, minimum, maximum };
            ui::DimensionCurveModel model;
            model.id = "expression." + juce::String(name);
            model.dimension = dimension;
            model.instance = instance;
            model.revision = revision;
            model.generation = generation;
            model.fileSave = document.valid();
            for (const auto& point : found->points)
            {
                model.points.push_back({ expressionGraphValue(choice, point.x.value),
                                         expressionGraphValue(choice, point.y.value) });
                model.bends.push_back(point.coef ? juce::jlimit(-1.0, 1.0, number(point.coef->value)) : 0.0);
            }
            if (model.points.empty())
                model.points = { { 0.0, 0.0 }, { 1.0, 1.0 } };
            model.trace = curveTrace(model.points, model.bends, true);
            curves.push_back(std::move(model));
            choices.expression.push_back(choice);
        }
}

// The stored number as the native compiler reads it: a complete, finite, fixed-format token.
std::optional<double> fixedNumber(const std::string& token)
{
    double value = 0.0;
    const auto* end = token.data() + token.size();
    const auto [stop, error] = std::from_chars(token.data(), end, value, std::chars_format::fixed);
    if (token.empty() || error != std::errc {} || stop != end || !std::isfinite(value))
        return std::nullopt;
    return value;
}

// The line that the engine plays for MM_INSTANCE<instance>. It uses the same checks as compileMultiModLane, so a shape
// that the engine rejects shows no line. Each stored point stays in the line in file order, so a repeated X shows
// as a vertical step. The engine evaluator gives the samples inside each bent segment. Outside the stored X range, the
// line holds the end values to x = 0 and x = 1.
std::vector<ui::GraphPoint> multiModShape(const preset::PresetDocument& document, std::size_t instance)
{
    const auto& curves = document.multiModCurves();
    const auto matches = [instance](const preset::MultiModCurve& curve) { return curve.instance == instance; };
    const auto found = std::find_if(curves.begin(), curves.end(), matches);
    if (found == curves.end() || std::count_if(curves.begin(), curves.end(), matches) != 1
        || found->points.size() < 2 || found->points.size() > synth::maxMultiModCurvePoints)
        return {};

    std::array<synth::ModulationCurveInput, synth::maxMultiModCurvePoints> input {};
    for (std::size_t index = 0; index < found->points.size(); ++index)
    {
        const auto& point = found->points[index];
        const auto x = fixedNumber(point.x.value);
        const auto y = fixedNumber(point.y.value);
        const auto coefficient = point.coef ? fixedNumber(point.coef->value) : std::optional<double>(0.0);
        if (!x || !y || !coefficient)
            return {};
        input[index] = { static_cast<float>(*x), static_cast<float>(*y), static_cast<float>(*coefficient) };
    }
    const auto compiled = synth::compileMultiModCurve(input.data(), found->points.size());
    if (!compiled.valid())
        return {};

    constexpr int pieces = 32;
    const auto& points = compiled.curve.points;
    const auto count = compiled.curve.pointCount;
    std::vector<ui::GraphPoint> trace;
    // Outside the stored X range the engine holds the nearest end value, so the line holds it to each graph edge.
    if (points[0].x > 0.0F)
        trace.push_back({ 0.0, points[0].y });
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& from = points[index];
        trace.push_back({ from.x, from.y });
        if (index + 1 == count || from.coefficient == 0.0F)
            continue;
        const auto& to = points[index + 1];
        for (auto piece = 1; to.x > from.x && piece < pieces; ++piece)
        {
            const auto x = from.x + (to.x - from.x) * static_cast<float>(piece) / pieces;
            trace.push_back({ x, synth::evaluateMultiModCurve(compiled.curve, x) });
        }
    }
    if (points[count - 1].x < 1.0F)
        trace.push_back({ 1.0, points[count - 1].y });
    return trace;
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

double expressionGraphValue(const ExpressionChoice& choice, const std::string& token)
{
    return juce::jlimit(0.0, 1.0, (number(token) - choice.minimum) / (choice.maximum - choice.minimum));
}

std::vector<ui::GraphPoint> curveTrace(const std::vector<ui::GraphPoint>& points, const std::vector<double>& bends,
                                      bool expression)
{
    if (points.size() < 2 || points.size() > synth::maxCurvePoints
        || std::none_of(bends.begin(), bends.end(), [](double bend) { return bend != 0.0; }))
        return {};

    std::array<synth::ModulationCurveInput, synth::maxCurvePoints> input {};
    for (std::size_t index = 0; index < points.size(); ++index)
        input[index] = { static_cast<float>(points[index].x), static_cast<float>(points[index].y),
                         index + 1 < points.size() && index < bends.size() ? static_cast<float>(bends[index]) : 0.0F };
    auto compiled = synth::compileModulationCurve(input.data(), points.size());
    if (compiled.error != synth::ModulationCurveError::None)
        return {};
    compiled.curve.expression = expression;

    // The engine evaluator gives each sample, so the shown line is the line that the engine plays.
    constexpr int pieces = 32;
    std::vector<ui::GraphPoint> trace;
    for (std::size_t index = 0; index + 1 < points.size(); ++index)
    {
        const auto& from = points[index];
        const auto& to = points[index + 1];
        trace.push_back(from);
        for (auto piece = 1; to.x > from.x && piece < pieces; ++piece)
        {
            const auto x = from.x + (to.x - from.x) * piece / pieces;
            trace.push_back({ x, static_cast<double>(synth::evaluateModulationCurve(compiled.curve, static_cast<float>(x))) });
        }
    }
    trace.push_back(points.back());
    return trace;
}

std::optional<std::string> routeSourceText(const ui::ModulationSourceId& source)
{
    if (source.lane && source.kind != ui::ModulatorKind::Expression)
        return std::nullopt;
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
            // A curve lane names one of the four curve instances, for example "Press 2:0".
            if (source.lane)
            {
                static constexpr std::array<const char*, 5> names { "Strike", "Glide", "Slide", "Press", "Lift" };
                if (index >= 0 && index <= 4 && *source.lane >= 0 && *source.lane <= 3)
                    return std::string(names[static_cast<std::size_t>(index)]) + " "
                         + std::to_string(*source.lane + 1) + ":0";
                break;
            }
            if (index == 0)
                return "Strike 1:0";
            if (index == 1)
                return "Glidetracking:0";
            if (index == 2)
                return "Slide 1:0";
            if (index == 3)
                return "Press 1:0";
            if (index == 4)
                return "Lift 1:0";
            break;
        case ui::ModulatorKind::Macro:
            if (index >= 0 && index <= 4)
                return "Macro:" + std::to_string(index);
            break;
        case ui::ModulatorKind::Random:
            if (index >= 0 && index <= 3)
                return "Note On Randomise " + std::to_string(index + 1) + ":0";
            break;
        case ui::ModulatorKind::FlipFlop:
            if (index == 0)
                return "Note On Flip Flop 1:0";
            break;
        case ui::ModulatorKind::Keytracking:
            if (index >= 0 && index <= 3)
                return "Keytracking " + std::to_string(index + 1) + ":0";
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

juce::String routeCurveLock(const preset::PresetDocument& document, std::size_t index)
{
    if (index >= document.connections().size())
        return "The selected modulation connection is not present.";
    std::vector<preset::ModMatrixCurvePoint> points;
    for (const auto& node : document.connections()[index].nodes)
        points.push_back({ node.x.value, node.y.value,
            node.coef ? std::optional<std::string>(node.coef->value) : std::nullopt });
    if (points.empty())
        points = { { "0", "0" }, { "1", "1" } };
    const auto plan = preset::planModMatrixCurveReplace(document, index, points);
    return plan.valid() || plan.diagnostics.empty() ? juce::String() : juce::String(plan.diagnostics.front().message);
}

StructureChoices projectStructure(const preset::PresetDocument& document,
                                  const std::vector<WavetableEntry>& wavetables,
                                  const std::vector<InstrumentEntry>& instruments, bool editable,
                                  ui::SynthStructure& structure, ui::ControlValues& values,
                                  std::uint64_t revision, std::uint64_t generation)
{
    StructureChoices choices;
    // The editor state starts from the layout fixture. The document has no source previews that Solstice reads,
    // so a fixture preview must not stay after a preset opens.
    structure.sourcePreviews.clear();
    projectMacroDescriptions(document, structure);
    projectEffectSettings(document, values);
    projectRoutes(document, values, editable, structure, choices, revision, generation);
    projectSpans(document, structure, values);
    projectExpression(document, structure, choices, revision, generation);
    projectKeytracking(document, structure);
    structure.multiModShapes = { multiModShape(document, 1), multiModShape(document, 2) };
    projectWavetables(document, wavetables, structure, choices);
    projectInstruments(document, instruments, structure, choices);
    // Equator2 stores the per-source Pitch Bend or Glide switch as the Glidetracking:0 -> Source N:1 connection.
    structure.sourceGlide.assign(6, false);
    for (const auto& connection : document.connections())
        for (int source = 1; source <= 6; ++source)
            if (connection.source == "Glidetracking:0"
                && connection.destination == "Source " + std::to_string(source) + ":1")
                structure.sourceGlide[static_cast<std::size_t>(source - 1)] = true;
    structure.structuralEdits = editable;
    return choices;
}
} // namespace solstice::editor
