#include "Preset.h"
#include "EffectChainFile.h"
#include "EffectPreset.h"
#include "CurveFile.h"
#include "CurveEdits.h"

#include <algorithm>
#include <charconv>
#include <tuple>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace solstice::preset
{
namespace
{

#include "StructuralDefaults.inc"
#include "RouteIndexes.inc"

bool provenEffectRoute(std::optional<EffectType> type, std::string_view index)
{
    if (!type || index.empty() || index.find_first_not_of("0123456789") != std::string_view::npos
        || (index.size() > 1 && index.front() == '0') || index.size() > 4)
        return false;
    const std::size_t value = static_cast<std::size_t>(std::stoul(std::string(index)));
    return std::any_of(std::begin(provenEffectRoutes), std::end(provenEffectRoutes),
        [&](const ProvenEffectRoute& route) {
            return route.type == static_cast<int>(*type) && route.index == value;
        });
}

bool provenRoute(std::string_view destination)
{
    return std::any_of(std::begin(provenRoutes), std::end(provenRoutes),
        [destination](const ProvenRoute& route) {
            return route.destination == destination;
        });
}

// The Pitch Bend or Glide switch of Source N is the Glidetracking:0 -> Source N:1 connection. init-mpe.equatorpreset
// stores it for each of the six sources, and Equator2 writes the same connection when it upgrades a legacy preset.
bool provenGlideRoute(std::string_view source, std::string_view destination)
{
    return source == "Glidetracking:0" && destination.size() == 10 && destination.substr(0, 7) == "Source "
        && destination[7] >= '1' && destination[7] <= '6' && destination.substr(8) == ":1";
}

Diagnostic blocked(std::string message, std::size_t offset = 0)
{
    return {"blocked-plan", std::move(message), offset};
}

Diagnostic missing(std::string message, std::size_t offset = 0)
{
    return {"missing-field", std::move(message), offset};
}

bool validNumber(std::string_view token)
{
    if (token.empty())
        return false;
    std::size_t cursor = token.front() == '-' ? 1 : 0;
    if (cursor == token.size())
        return false;
    bool integer = false;
    while (cursor < token.size() && token[cursor] >= '0' && token[cursor] <= '9')
    {
        integer = true;
        ++cursor;
    }
    if (cursor < token.size() && token[cursor] == '.')
    {
        ++cursor;
        const std::size_t fraction = cursor;
        while (cursor < token.size() && token[cursor] >= '0' && token[cursor] <= '9')
            ++cursor;
        if (cursor == fraction)
            return false;
    }
    return integer && cursor == token.size();
}

std::optional<long double> number(std::string_view token)
{
    if (!validNumber(token))
        return std::nullopt;
    char* end = nullptr;
    std::string copy(token);
    const long double value = std::strtold(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(value))
        return std::nullopt;
    return value;
}

int compareCurveTokens(std::string_view left, std::string_view right)
{
    const auto parts = [](std::string_view token) {
        const bool negative = token.front() == '-';
        if (negative)
            token.remove_prefix(1);
        const auto dot = token.find('.');
        auto integer = token.substr(0, dot);
        const auto first = integer.find_first_not_of('0');
        integer = first == std::string_view::npos ? std::string_view{} : integer.substr(first);
        auto fraction = dot == std::string_view::npos ? std::string_view{} : token.substr(dot + 1);
        const auto last = fraction.find_last_not_of('0');
        if (last == std::string_view::npos)
            fraction = {};
        else
            fraction = fraction.substr(0, last + 1);
        return std::tuple<bool, std::string_view, std::string_view>{
            negative && (!integer.empty() || !fraction.empty()), integer, fraction};
    };
    const auto a = parts(left);
    const auto b = parts(right);
    const auto magnitude = [](const auto& a, const auto& b) {
        if (std::get<1>(a).size() != std::get<1>(b).size())
            return std::get<1>(a).size() < std::get<1>(b).size() ? -1 : 1;
        if (std::get<1>(a) != std::get<1>(b))
            return std::get<1>(a) < std::get<1>(b) ? -1 : 1;
        const auto af = std::get<2>(a);
        const auto bf = std::get<2>(b);
        for (std::size_t i = 0; i < std::min(af.size(), bf.size()); ++i)
            if (af[i] != bf[i])
                return af[i] < bf[i] ? -1 : 1;
        return af.size() == bf.size() ? 0 : (af.size() < bf.size() ? -1 : 1);
    };
    if (std::get<0>(a) != std::get<0>(b))
        return std::get<0>(a) ? -1 : 1;
    const int value = magnitude(a, b);
    return std::get<0>(a) ? -value : value;
}

std::optional<double> storedNumber(std::string_view token)
{
    return preset::parseStoredNumber(token);
}

bool validText(const std::string& text)
{
    return text.find_first_of("\"&<\r\n") == std::string::npos
        && text.find('\0') == std::string::npos;
}

bool validInstrumentUuid(const std::string& value)
{
    if (value.size() != 36)
        return false;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (index == 8 || index == 13 || index == 18 || index == 23)
        {
            if (value[index] != '-')
                return false;
        }
        else if (!((value[index] >= '0' && value[index] <= '9')
            || (value[index] >= 'a' && value[index] <= 'f')))
            return false;
    }
    return true;
}

Edit replacement(const PresetDocument& document, ByteSpan span, std::string value, std::string field)
{
    return {
        span.start,
        span.end,
        std::move(value),
        std::move(field),
        document.bytes()->substr(span.start, span.end - span.start),
    };
}

Edit attributeReplacement(const PresetDocument& document, const AttributeValue& value,
    std::string replacementValue, std::string field)
{
    return replacement(document, value.valueSpan, std::move(replacementValue), std::move(field));
}

PlanResult plan(const PresetDocument& document, std::vector<Edit> edits,
    std::vector<PlanResult::Warning> warnings = {})
{
    std::sort(edits.begin(), edits.end(), [](const Edit& left, const Edit& right) {
        if (left.start != right.start)
            return left.start < right.start;
        return left.end < right.end;
    });
    return {{document.revision(), std::move(edits)}, {}, std::move(warnings)};
}

const ParameterRecord* parameter(const PresetDocument& document, const std::string& id)
{
    const auto found = std::find_if(document.parameters().begin(), document.parameters().end(),
        [&id](const ParameterRecord& item) { return item.id == id; });
    return found == document.parameters().end() ? nullptr : &*found;
}

std::vector<const ParameterRecord*> parametersWithPrefix(
    const PresetDocument& document, const std::string& prefix)
{
    std::vector<const ParameterRecord*> result;
    for (const auto& item : document.parameters())
        if (item.id.compare(0, prefix.size(), prefix) == 0)
            result.push_back(&item);
    return result;
}

std::string raw(const PresetDocument& document, ByteSpan span)
{
    return document.bytes()->substr(span.start, span.end - span.start);
}

bool ownedLineRecord(std::string_view line, std::string_view tag)
{
    const std::size_t start = line.find(tag);
    const std::size_t end = line.rfind('>');
    if (start == std::string_view::npos || end == std::string_view::npos
        || line.substr(0, start).find_first_not_of(" \t\r\n") != std::string_view::npos
        || line.substr(end + 1).find_first_not_of(" \t\r\n") != std::string_view::npos)
        return false;
    return line.find('<', start + 1) == std::string_view::npos
        && line.find('\n') != std::string_view::npos
        && (tag != "<PARAM" || std::count(line.begin(), line.end(), '=') == 2)
        && (tag != "<NODE" || std::count(line.begin(), line.end(), '=') == 2);
}

std::string newline(const std::string& bytes, std::size_t offset)
{
    const std::size_t cr = bytes.find("\r\n", offset);
    const std::size_t lf = bytes.find('\n', offset);
    if (cr != std::string::npos && (lf == std::string::npos || cr == lf - 1))
        return "\r\n";
    return "\n";
}

std::size_t rootInsertion(const std::string& bytes)
{
    const std::size_t close = bytes.rfind("</EQUATOR_PRESET>");
    if (close == std::string::npos)
        return std::string::npos;
    std::size_t line = close;
    while (line > 0 && bytes[line - 1] != '\r' && bytes[line - 1] != '\n')
        --line;
    return line;
}

std::size_t lineStart(const std::string& bytes, std::size_t offset)
{
    std::size_t start = offset;
    while (start > 0 && bytes[start - 1] != '\r' && bytes[start - 1] != '\n')
        --start;
    return start;
}

std::optional<std::string> standaloneLineIndent(
    const std::string& bytes, std::size_t tagStart, std::string_view expected)
{
    const std::size_t start = lineStart(bytes, tagStart);
    std::size_t end = bytes.find('\n', tagStart);
    if (end == std::string::npos)
        end = bytes.size();
    std::size_t contentEnd = end;
    if (contentEnd > start && bytes[contentEnd - 1] == '\r')
        --contentEnd;
    const std::string_view line(bytes.data() + start, contentEnd - start);
    if (line.size() < expected.size() + tagStart - start
        || line.compare(tagStart - start, expected.size(), expected) != 0)
        return std::nullopt;
    const std::string_view prefix = line.substr(0, tagStart - start);
    const std::string_view suffix = line.substr(tagStart - start + expected.size());
    if (prefix.find_first_not_of(" \t") != std::string_view::npos
        || suffix.find_first_not_of(" \t") != std::string_view::npos)
        return std::nullopt;
    return std::string(prefix);
}

std::optional<std::string> parameterInsertionIndent(
    const std::string& bytes, std::size_t insertion)
{
    std::size_t end = insertion;
    while (end > 0 && (bytes[end - 1] == '\r' || bytes[end - 1] == '\n'
        || bytes[end - 1] == ' ' || bytes[end - 1] == '\t'))
        --end;
    if (end == 0)
        return std::nullopt;
    const std::size_t start = lineStart(bytes, end - 1);
    const std::string_view line(bytes.data() + start, end - start);
    const std::size_t tag = line.find('<');
    if (tag == std::string_view::npos
        || line.find('<', tag + 1) != std::string_view::npos
        || line.substr(0, tag).find_first_not_of(" \t") != std::string_view::npos)
        return std::nullopt;
    const std::string_view record = line.substr(tag);
    if (record.substr(0, 6) != "<PARAM"
        || record.size() < 4 || record.substr(record.size() - 2) != "/>"
        || std::count(record.begin(), record.end(), '=') != 2
        || record.find(" id=\"") == std::string_view::npos
        || record.find(" value=\"") == std::string_view::npos)
        return std::nullopt;
    return std::string(line.substr(0, tag));
}

std::optional<std::string> effectParameterIndent(const PresetDocument& document, std::size_t insertion)
{
    if (const auto indent = parameterInsertionIndent(*document.bytes(), insertion))
        return indent;
    const ParameterRecord* last = nullptr;
    for (const auto& record : document.parameters())
        if (record.span.end <= insertion && (!last || record.span.end > last->span.end))
            last = &record;
    if (!last)
        return std::nullopt;
    const auto line = raw(document, last->span);
    const auto tag = line.find("<PARAM");
    const auto end = line.rfind('>');
    if (tag == std::string::npos || end == std::string::npos
        || line.substr(0, tag).find_first_not_of(" \t") != std::string::npos
        || line.substr(end + 1).find_first_not_of(" \t\r\n") != std::string::npos
        || line.find('<', tag + 1) != std::string::npos || line.find('\n') == std::string::npos)
        return std::nullopt;
    return line.substr(0, tag);
}

std::string parameterLines(const PresetDocument& document, const std::string& prefix,
    const ParameterDefault* defaults, std::size_t count, const std::string& lineIndent)
{
    const std::string lineEnd = newline(*document.bytes(), rootInsertion(*document.bytes()));
    std::string output;
    for (std::size_t index = 0; index < count; ++index)
        output += lineIndent + "<PARAM id=\"" + prefix + defaults[index].name
            + "\" value=\"" + defaults[index].value + "\"/>" + lineEnd;
    return output;
}

std::pair<const ParameterDefault*, std::size_t> effectDefaults(EffectType type)
{
    switch (type)
    {
    case EffectType::Bitcrusher: return {effectDefaults1, std::size(effectDefaults1)};
    case EffectType::SimpleDist: return {effectDefaults2, std::size(effectDefaults2)};
    case EffectType::Eq: return {effectDefaults3, std::size(effectDefaults3)};
    case EffectType::Chorus: return {effectDefaults4, std::size(effectDefaults4)};
    case EffectType::SimpleDelay: return {effectDefaults5, std::size(effectDefaults5)};
    case EffectType::ModelDelay: return {effectDefaults6, std::size(effectDefaults6)};
    case EffectType::GrainDelay: return {effectDefaults7, std::size(effectDefaults7)};
    case EffectType::RoomReverb: return {effectDefaults8, std::size(effectDefaults8)};
    case EffectType::BigReverb: return {effectDefaults9, std::size(effectDefaults9)};
    case EffectType::Filter: return {effectDefaults10, std::size(effectDefaults10)};
    case EffectType::Compressor: return {effectDefaults11, std::size(effectDefaults11)};
    case EffectType::ModelDist: return {effectDefaults12, std::size(effectDefaults12)};
    case EffectType::Flanger: return {effectDefaults13, std::size(effectDefaults13)};
    case EffectType::Phaser: return {effectDefaults14, std::size(effectDefaults14)};
    case EffectType::NoiseGate: return {effectDefaults15, std::size(effectDefaults15)};
    case EffectType::UtilityGain: return {effectDefaults16, std::size(effectDefaults16)};
    case EffectType::Empty:
        return {nullptr, 0};
    }
    return {nullptr, 0};
}

std::string effectPrefix(std::size_t slot)
{
    return "Effect " + std::to_string(slot) + " ";
}

std::optional<EffectType> parsedEffectType(const PresetDocument& document, std::size_t slot)
{
    const auto* type = parameter(document, effectPrefix(slot) + "Type");
    if (!type)
        return std::nullopt;
    const auto value = storedNumber(type->value.value);
    if (!value || *value < 0 || *value > 16 || std::floor(*value) != *value)
        return std::nullopt;
    return static_cast<EffectType>(static_cast<int>(*value));
}

bool effectSetting(std::size_t slot, EffectType type,
    const ParameterRecord& record)
{
    const auto [defaults, count] = effectDefaults(type);
    const std::string prefix = effectPrefix(slot);
    for (std::size_t index = 0; index < count; ++index)
        if (record.id == prefix + defaults[index].name)
            return true;
    return false;
}

std::optional<EffectType> chainType(const std::string& token)
{
    if (token.empty() || token.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    const auto first = token.find_first_not_of('0');
    if (first == std::string::npos)
        return EffectType::Empty;
    const auto significant = std::string_view(token).substr(first);
    if (significant.size() > 2)
        return std::nullopt;
    const int value = std::stoi(std::string(significant));
    if (value > 16)
        return std::nullopt;
    return static_cast<EffectType>(value);
}

std::string_view chainCategoryName(EffectType type)
{
    static constexpr std::string_view names[] = {
        "Empty", "Bitcrusher", "Simple Dist", "EQ", "Chorus", "Simple Delay", "Model Delay",
        "Grain Delay", "Room Reverb", "Big Reverb", "Filter", "Compressor", "Model Dist",
        "Flanger", "Phaser", "Noise Gate", "Utility Gain",
    };
    return names[static_cast<std::size_t>(type)];
}

bool chainCategory(EffectType type, const std::string& category)
{
    return category == chainCategoryName(type);
}

std::string_view chainSettingName(std::string_view name)
{
    static constexpr struct { std::string_view oldName; std::string_view current; } aliases[] = {
        {"Bitcrusher Blend", "Bitcrusher Dry / Wet"}, {"Distortion Drive", "Simple Distortion Drive"},
        {"Distortion Bass", "Simple Distortion Bass"}, {"Distortion Tone", "Simple Distortion Tone"},
        {"Distortion Fuzz", "Simple Distortion Fuzz"}, {"Distortion Bite", "Simple Distortion Bite"},
        {"Distortion Blend", "Simple Distortion Dry / Wet"}, {"Distortion Level", "Simple Distortion Level"},
        {"Chorus Wet", "Chorus Dry / Wet"}, {"Chorus Width", "Chorus Stereo Width"},
        {"Delay Left Feedback", "Simple Delay Left Feedback"}, {"Delay Left Wet", "Simple Delay Left Wet"},
        {"Delay Right Feedback", "Simple Delay Right Feedback"}, {"Delay Right Wet", "Simple Delay Right Wet"},
        {"Delay2 Drive", "Model Delay Drive"}, {"Delay2 HPF Frequency", "Model Delay HPF Frequency"},
        {"Delay2 LPF Frequency", "Model Delay LPF Frequency"}, {"Delay2 Input Gain", "Model Delay Input Gain"},
        {"Delay2 Slew", "Model Delay Slew"}, {"Delay2 Feedback", "Model Delay Feedback"},
        {"Delay2 XFeedback", "Model Delay Crossover"}, {"Delay2 Tone", "Model Delay Tone"},
        {"Delay2 Width", "Model Delay Width"}, {"Delay2 Mix", "Model Delay Dry / Wet"},
        {"Delay2 Model", "Model Delay Model"}, {"Delay2 Ping Pong Enabled", "Model Delay Ping Pong Enabled"},
        {"Granular Delay Time", "Grain Delay Time"}, {"Granular Delay Rate", "Grain Delay Rate"},
        {"Granular Delay Density", "Grain Delay Density"}, {"Granular Delay Tilt", "Grain Delay Tilt"},
        {"Granular Delay Spread", "Grain Delay Spread"}, {"Granular Delay Detune", "Grain Delay Detune"},
        {"Granular Delay Pitch", "Grain Delay Pitch"}, {"Granular Delay Width", "Grain Delay Width"},
        {"Granular Delay Dry", "Grain Delay Dry"}, {"Granular Delay Wet", "Grain Delay Wet"},
        {"Granular Delay Feedback", "Grain Delay Feedback"}, {"Reverb Pre Delay", "Room Reverb Delay"},
        {"Reverb Size", "Room Reverb Size"}, {"Reverb Damping", "Room Reverb Damping"},
        {"Reverb Wet", "Room Reverb Dry / Wet"}, {"Reverb2 Room Size", "Big Reverb Room Size"},
        {"Reverb2 Decay", "Big Reverb Decay"}, {"Reverb2 Density", "Big Reverb Density"},
        {"Reverb2 Damping Gain", "Big Reverb Damping Gain"},
        {"Reverb2 Damping Frequency", "Big Reverb Damping Frequency"},
        {"Reverb2 Pre Delay", "Big Reverb Pre Delay"}, {"Reverb2 Early Gain", "Big Reverb Early Gain"},
        {"Reverb2 Late Gain", "Big Reverb Late Gain"}, {"Reverb2 Stereo Width", "Big Reverb Stereo Width"},
        {"Reverb2 Mix", "Big Reverb Dry / Wet"}, {"Compressor Mix", "Compressor Dry / Wet"},
        {"Distortion 2 Drive", "Model Distortion Drive"}, {"Distortion 2 Kind", "Model Distortion Kind"},
        {"Distortion 2 Low Cut", "Model Distortion Low Cut"}, {"Distortion 2 High Cut", "Model Distortion High Cut"},
        {"Distortion 2 Input Gain", "Model Distortion Input Gain"},
        {"Distortion 2 Output Gain", "Model Distortion Output Gain"}, {"Distortion 2 Mix", "Model Distortion Dry / Wet"},
        {"Flanger Spread", "Flanger Stereo Width"}, {"Flanger Mix", "Flanger Dry / Wet"},
        {"Phaser Mix", "Phaser Dry / Wet"}, {"Noise Gate Mix", "Noise Gate Dry / Wet"},
    };
    for (const auto& item : aliases)
        if (item.oldName == name)
            return item.current;
    return name;
}

// The installed public 2.0.10 single-effect files give these current names and identities.
// The 2.0.8 files also prove the old names and their identities, including Simple Delay.
std::optional<std::pair<int, int>> chainSettingIdentity(EffectType type, std::string_view name)
{
    static constexpr struct { std::string_view name; int kind; } identities[] = {
        {"Bitcrusher Drive", 15}, {"Bitcrusher Crush", 16}, {"Bitcrusher Reduce", 17},
        {"Bitcrusher Tone", 18}, {"Bitcrusher Dry / Wet", 19}, {"Bitcrusher Level", 20},
        {"Simple Distortion Drive", 21}, {"Simple Distortion Bass", 22}, {"Simple Distortion Tone", 23},
        {"Simple Distortion Fuzz", 24}, {"Simple Distortion Bite", 25}, {"Simple Distortion Dry / Wet", 26},
        {"Simple Distortion Level", 27}, {"Chorus Depth", 28}, {"Chorus Speed", 29},
        {"Chorus Stereo Width", 30}, {"Chorus Dry / Wet", 31}, {"Delay Left Length", 46},
        {"Delay Right Length", 49}, {"Delay BPM Sync Enabled", 52}, {"LR Delay Link Enabled", 53},
        {"Model Delay Model", 54}, {"Model Delay Ping Pong Enabled", 55},
        {"Model Delay LPF Frequency", 56}, {"Model Delay HPF Frequency", 57}, {"Model Delay Input Gain", 58},
        {"Model Delay Slew", 59}, {"Model Delay Feedback", 60}, {"Model Delay Crossover", 61},
        {"Model Delay Tone", 62}, {"Model Delay Width", 63}, {"Model Delay Dry / Wet", 64},
        {"Model Delay Drive", 65}, {"Grain Delay Time", 66}, {"Grain Delay Rate", 67},
        {"Grain Delay Density", 68}, {"Grain Delay Tilt", 69}, {"Grain Delay Spread", 70},
        {"Grain Delay Detune", 71}, {"Grain Delay Pitch", 72}, {"Grain Delay Width", 73},
        {"Grain Delay Dry", 74}, {"Grain Delay Wet", 75}, {"Grain Delay Feedback", 76},
        {"Filter Type", 80}, {"Filter Cutoff", 81}, {"Filter Resonance", 82}, {"Filter Drive", 83},
        {"Filter Comb Delay", 84}, {"Filter Comb Mix", 85}, {"Filter Comb Feedback", 86},
        {"Filter Waveshaper Bias", 87}, {"Filter Waveshaper Level", 88}, {"Filter Tone Enabled", 89},
        {"Filter Tone Post Mode Enabled", 90}, {"Filter Tone HPF", 91}, {"Filter Tone LPF", 92},
        {"Filter Dry / Wet", 242}, {"Compressor Attack", 93}, {"Compressor Release", 94},
        {"Compressor Threshold", 95}, {"Compressor Ratio", 96}, {"Compressor In Gain", 97},
        {"Compressor Out Gain", 98}, {"Compressor Dry / Wet", 99}, {"Model Distortion Drive", 100},
        {"Model Distortion Kind", 101}, {"Model Distortion Low Cut", 102}, {"Model Distortion High Cut", 103},
        {"Model Distortion Input Gain", 104}, {"Model Distortion Output Gain", 105},
        {"Model Distortion Dry / Wet", 106}, {"Flanger Rate", 107}, {"Flanger Depth", 108},
        {"Flanger Position", 109}, {"Flanger Feedback", 110}, {"Flanger Stereo Width", 111},
        {"Flanger Phase", 112}, {"Flanger Mode", 113}, {"Flanger Dry / Wet", 114},
        {"Phaser Pitch", 115}, {"Phaser Resonance", 116}, {"Phaser Depth", 117}, {"Phaser Rate", 118},
        {"Phaser Phase Offset", 119}, {"Phaser Dry / Wet", 120}, {"Phaser Sync", 121},
        {"Phaser Feedback", 122}, {"Phaser Stages", 123}, {"Noise Gate Attack", 124},
        {"Noise Gate Hold", 125}, {"Noise Gate Release", 126}, {"Noise Gate Threshold", 127},
        {"Noise Gate Hysteresis", 128}, {"Noise Gate Dry / Wet", 129}, {"Noise Gate Low Pass", 130},
        {"Noise Gate High Pass", 131}, {"Utility Gain", 132}, {"Utility Pan", 133}, {"Utility Width", 134},
        {"Utility Phase Shift L", 135}, {"Utility Phase Shift R", 136}, {"Utility Output Config", 137},
        {"Room Reverb Delay", 32}, {"Room Reverb Size", 33}, {"Room Reverb Damping", 34},
        {"Room Reverb Dry / Wet", 35}, {"Big Reverb Room Size", 36}, {"Big Reverb Decay", 37},
        {"Big Reverb Density", 38}, {"Big Reverb Damping Gain", 39},
        {"Big Reverb Damping Frequency", 40}, {"Big Reverb Pre Delay", 41},
        {"Big Reverb Early Gain", 42}, {"Big Reverb Late Gain", 43},
        {"Big Reverb Stereo Width", 44}, {"Big Reverb Dry / Wet", 45},
        {"Simple Delay Left Feedback", 47}, {"Simple Delay Left Wet", 48},
        {"Simple Delay Right Feedback", 50}, {"Simple Delay Right Wet", 51},
    };
    if (type == EffectType::Eq)
    {
        const std::string_view prefix = name.substr(0, name.size() > 2 ? name.size() - 2 : 0);
        if (name.size() < 2 || name[name.size() - 2] != ' '
            || name.back() < '1' || name.back() > '5')
            return std::nullopt;
        const int kind = prefix == "EQ Frequency" ? 77 : prefix == "EQ Gain" ? 78 : prefix == "EQ Q" ? 79 : 0;
        if (!kind)
            return std::nullopt;
        return std::pair<int, int>{kind, name.back() - '1'};
    }
    for (const auto& item : identities)
        if (item.name == name)
            return std::pair<int, int>{item.kind, 0};
    return std::nullopt;
}

std::optional<std::string> chainDecimal(const std::string& text)
{
    if (!storedNumber(text))
        return std::nullopt;
    if (validNumber(text))
        return text;
    // Shift digits directly so exponent expansion does not round through binary64.
    const auto exponent = text.find_first_of("eE");
    const bool negative = text.front() == '-';
    const auto dot = text.find('.');
    std::size_t point = (dot == std::string::npos ? exponent : dot) - (negative ? 1U : 0U);
    std::string digits;
    bool nonzero = false;
    for (std::size_t i = negative ? 1U : 0U; i < exponent; ++i)
    {
        if (text[i] == '.')
            continue;
        digits += text[i];
        nonzero = nonzero || text[i] != '0';
    }
    if (!nonzero)
        return negative ? "-0" : "0";
    std::size_t cursor = exponent + 1;
    const bool subtract = text[cursor] == '-';
    if (text[cursor] == '-' || text[cursor] == '+')
        ++cursor;
    const auto limit = text.size() + 400;
    std::size_t shift = 0;
    for (; cursor < text.size(); ++cursor)
    {
        const auto digit = static_cast<std::size_t>(text[cursor] - '0');
        if (shift > (limit - digit) / 10)
            shift = limit;
        else
            shift = shift * 10 + digit;
    }
    if (shift == limit)
        return std::nullopt;
    std::string value = negative ? "-" : "";
    if (subtract && shift >= point)
    {
        value += "0.";
        value.append(shift - point, '0');
        value += digits;
    }
    else if (subtract)
    {
        point -= shift;
        value += digits.substr(0, point) + "." + digits.substr(point);
    }
    else if (shift >= digits.size() - point)
    {
        value += digits;
        value.append(shift - (digits.size() - point), '0');
    }
    else
    {
        point += shift;
        value += digits.substr(0, point) + "." + digits.substr(point);
    }
    return value;
}

bool chainSettingValue(const EffectSetting& setting, const std::string& text)
{
    const auto value = storedNumber(text);
    return value && *value >= setting.minimum && *value <= setting.maximum
        && (setting.step == 0.0 || std::floor(*value / setting.step) == *value / setting.step);
}

bool validEffectExportUuid(const std::string& uuid)
{
    return uuid.size() == 32 && std::all_of(uuid.begin(), uuid.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::optional<ChainSlot> exportEffectSlot(const PresetDocument& document, std::size_t slot)
{
    if (!document.valid() || document.version().value != "2.0.11" || slot < 1 || slot > 12
        || !document.effectChain() || document.effectSlots().size() != 12)
        return std::nullopt;
    const auto type = parsedEffectType(document, slot);
    const auto* power = parameter(document, effectPrefix(slot) + "Enabled");
    const auto enabled = power ? storedNumber(power->value.value) : std::nullopt;
    const auto& record = document.effectSlots()[slot - 1];
    const auto category = chainType(record.categoryId.value);
    if (!type || !enabled || (*enabled != 0 && *enabled != 1) || !category || *category != *type
        || record.index != slot - 1 || (*type == EffectType::Empty && *enabled != 0))
        return std::nullopt;
    ChainSlot result;
    result.index = slot - 1;
    result.category.value = chainCategoryName(*type);
    result.categoryId.value = std::to_string(static_cast<int>(*type));
    result.enabled.value = *enabled == 1 ? "1" : "0";
    for (const auto& setting : effectSettings(*type))
    {
        const auto identity = chainSettingIdentity(*type, setting.name);
        if (!identity)
            return std::nullopt;
        const auto* field = parameter(document, effectPrefix(slot) + setting.name);
        const auto value = field ? field->value.value : setting.defaultValue;
        if (!chainDecimal(value) || !chainSettingValue(setting, value))
            return std::nullopt;
        std::string exported = setting.name;
        if (*type == EffectType::SimpleDelay)
        {
            if (setting.name == "Simple Delay Left Feedback") exported = "Delay Left Feedback";
            else if (setting.name == "Simple Delay Left Wet") exported = "Delay Left Wet";
            else if (setting.name == "Simple Delay Right Feedback") exported = "Delay Right Feedback";
            else if (setting.name == "Simple Delay Right Wet") exported = "Delay Right Wet";
        }
        result.parameters.push_back({{std::move(exported), {}}, {std::to_string(identity->first), {}},
            {std::to_string(identity->second), {}}, {value, {}}});
    }
    return result;
}

bool setChainDefault(Edit& edit, const std::string& id, const std::string& value)
{
    const std::string prefix = "<PARAM id=\"" + id + "\" value=\"";
    const auto start = edit.replacement.find(prefix);
    if (start == std::string::npos)
        return false;
    const auto valueStart = start + prefix.size();
    const auto end = edit.replacement.find('"', valueStart);
    if (end == std::string::npos)
        return false;
    edit.replacement.replace(valueStart, end - valueStart, value);
    return true;
}

bool appendChainEdit(std::vector<Edit>& edits, const Edit& edit)
{
    for (auto& existing : edits)
    {
        if (existing.start != edit.start || existing.end != edit.end)
            continue;
        if (existing.start == existing.end)
        {
            existing.replacement += edit.replacement;
            return true;
        }
        if (existing.replacement == edit.replacement && existing.expectedOriginal == edit.expectedOriginal
            && existing.fieldId == edit.fieldId)
            return true;
        return false;
    }
    edits.push_back(edit);
    return true;
}

PlanResult chainParameterAdd(const PresetDocument& document, const std::string& id, const std::string& value)
{
    const auto existing = planParamAdd(document, id, value);
    if (existing.valid())
        return existing;
    if (!validText(id) || !validNumber(value) || parameter(document, id)
        || std::find(document.placeholders().begin(), document.placeholders().end(), id) != document.placeholders().end())
        return existing;
    const auto insertion = rootInsertion(*document.bytes());
    const auto close = document.bytes()->rfind("</EQUATOR_PRESET>");
    if (insertion == std::string::npos || close == std::string::npos
        || !standaloneLineIndent(*document.bytes(), close, "</EQUATOR_PRESET>"))
        return existing;
    const auto indent = effectParameterIndent(document, insertion);
    if (!indent)
        return existing;
    return plan(document, {replacement(document, {insertion, insertion},
        *indent + "<PARAM id=\"" + id + "\" value=\"" + value + "\"/>"
            + newline(*document.bytes(), insertion), "PARAM." + id + ".add")});
}

void appendAttributeEdit(std::vector<Edit>& edits, const PresetDocument& document,
    const AttributeValue& value, std::string replacement, std::string field)
{
    if (value.value != replacement)
        edits.push_back(attributeReplacement(document, value, std::move(replacement), std::move(field)));
}

void appendEffectChainModified(std::vector<Edit>& edits, const PresetDocument& document)
{
    if (document.effectChain()->modified)
    {
        appendAttributeEdit(edits, document, *document.effectChain()->modified, "1",
            "EFFECT_CHAIN.modified");
        return;
    }
    const std::string opening = raw(document, document.effectChain()->span);
    std::string replacementText = opening;
    replacementText.insert(replacementText.size() - 1, " modified=\"1\"");
    edits.push_back(replacement(document, document.effectChain()->span,
        std::move(replacementText), "EFFECT_CHAIN.modified"));
}

using DestinationRank = std::tuple<std::size_t, std::size_t, std::size_t>;

std::optional<DestinationRank> destinationRank(std::string_view destination)
{
    const auto colon = destination.find(':');
    if (colon == std::string_view::npos)
        return std::nullopt;
    const auto indexValue = number(destination.substr(colon + 1));
    if (!indexValue
        || *indexValue < 0 || std::floor(*indexValue) != *indexValue)
        return std::nullopt;
    const std::size_t index = static_cast<std::size_t>(*indexValue);
    const std::string_view group = destination.substr(0, colon);
    if (group == "Amp Envelope")
        return std::tuple<std::size_t, std::size_t, std::size_t>{0, 0, index};
    if (group == "Envelope 2")
        return std::tuple<std::size_t, std::size_t, std::size_t>{1, 0, index};
    if (group == "LFO 2")
        return std::tuple<std::size_t, std::size_t, std::size_t>{2, 0, index};
    if (group == "Math 1")
        return std::tuple<std::size_t, std::size_t, std::size_t>{3, 0, index};
    if (group == "Multi-mod 1")
        return std::tuple<std::size_t, std::size_t, std::size_t>{4, 0, index};
    if (group == "Source 1 Filter")
        return std::tuple<std::size_t, std::size_t, std::size_t>{8, 0, index};
    if (group == "Source 1 Mixer Gain")
        return std::tuple<std::size_t, std::size_t, std::size_t>{9, 0, index};
    if (group.compare(0, 7, "Source ") == 0)
    {
        const auto source = number(group.substr(7));
        if (source && *source >= 1 && *source <= 6 && std::floor(*source) == *source)
            return std::tuple<std::size_t, std::size_t, std::size_t>{
                5, static_cast<std::size_t>(*source), index};
        return std::nullopt;
    }
    if (group == "Filter 1")
        return std::tuple<std::size_t, std::size_t, std::size_t>{6, 0, index};
    if (group == "Filter 2")
        return std::tuple<std::size_t, std::size_t, std::size_t>{7, 0, index};
    if (group == "Ring Modulator Mixer Gain")
        return std::tuple<std::size_t, std::size_t, std::size_t>{10, 0, index};
    if (group == "Filter 1 Mixer Gain")
        return std::tuple<std::size_t, std::size_t, std::size_t>{11, 0, index};
    if (group.compare(0, 7, "Effect ") == 0)
    {
        const auto slot = number(group.substr(7));
        if (slot && *slot >= 1 && *slot <= 12 && std::floor(*slot) == *slot)
            return std::tuple<std::size_t, std::size_t, std::size_t>{
                12, static_cast<std::size_t>(*slot), index};
        return std::nullopt;
    }
    if (group == "Output Mixer Gain")
        return std::tuple<std::size_t, std::size_t, std::size_t>{13, 0, index};
    if (group == "FX Routing Gain")
        return std::tuple<std::size_t, std::size_t, std::size_t>{14, 0, index};
    return std::nullopt;
}

bool routePairExists(const PresetDocument& document, const std::string& source,
    const std::string& destination)
{
    return std::any_of(document.connections().begin(), document.connections().end(),
        [&](const ModMatrixConnection& connection) {
            return connection.source == source && connection.destination == destination;
        });
}

PlanResult::Warning missingDestinationWarning(
    const PresetDocument& document, std::function<bool(const ModMatrixConnection&)> missing)
{
    std::vector<std::string> routes;
    for (const auto& connection : document.connections())
        if (missing(connection))
            routes.push_back(connection.source + " -> " + connection.destination);
    return {
        "missing-destination",
        "The change leaves routes without an existing destination setting.",
        std::move(routes),
    };
}

bool knownConnection(const PresetDocument& document, const ModMatrixConnection& connection,
    bool anyNodeCount = false)
{
    const std::string text = raw(document, connection.span);
    const std::size_t openStart = text.find('<');
    const std::size_t openEnd = text.find('>');
    if (openStart == std::string::npos || openEnd == std::string::npos
        || text.substr(0, openStart).find_first_not_of(" \t\r\n") != std::string::npos
        || text.compare(openStart, std::string("<CONNECTION").size(), "<CONNECTION") != 0)
        return false;
    const std::string_view openTag(text.data(), openEnd + 1);
    if (std::count(openTag.begin(), openTag.end(), '=') != 3
        || openTag.find(" source=\"") == std::string_view::npos
        || openTag.find(" dest=\"") == std::string_view::npos
        || openTag.find(" weight=\"") == std::string_view::npos)
        return false;
    std::size_t cursor = openEnd + 1;
    std::size_t nodeCount = 0;
    std::size_t curveOpen = 0;
    std::size_t curveClose = 0;
    while (cursor < text.size())
    {
        const std::size_t start = text.find('<', cursor);
        if (start == std::string::npos)
            break;
        const std::size_t end = text.find('>', start);
        if (end == std::string::npos)
            return false;
        if (text.substr(cursor, start - cursor).find_first_not_of(" \t\r\n")
            != std::string::npos)
            return false;
        const std::string_view tag(text.data() + start, end - start + 1);
        std::size_t nameStart = 1;
        const bool closing = nameStart < tag.size() && tag[nameStart] == '/';
        if (closing)
            ++nameStart;
        std::size_t nameEnd = nameStart;
        while (nameEnd < tag.size() && tag[nameEnd] != ' ' && tag[nameEnd] != '/' && tag[nameEnd] != '>')
            ++nameEnd;
        const std::string_view name = tag.substr(nameStart, nameEnd - nameStart);
        const std::size_t attributes = static_cast<std::size_t>(
            std::count(tag.begin(), tag.end(), '='));
        if (name == "CURVE_STATE")
        {
            if (closing)
                ++curveClose;
            else
                ++curveOpen;
            if (attributes != 0)
                return false;
        }
        else if (name == "NODE" && !closing)
        {
            ++nodeCount;
            if ((attributes != 2 && attributes != 3)
                || tag.find(" x=\"") == std::string_view::npos
                || tag.find(" y=\"") == std::string_view::npos
                || (attributes == 3 && tag.find(" coef=\"") == std::string_view::npos))
                return false;
        }
        else if (name != "CONNECTION" || !closing)
            return false;
        cursor = end + 1;
    }
    return text.substr(cursor).find_first_not_of(" \t\r\n") == std::string::npos
        && ((curveOpen == 1 && curveClose == 1 && (nodeCount == 2 || (anyNodeCount && nodeCount > 2)))
            || (curveOpen == 1 && nodeCount == 0 && text.find("<CURVE_STATE/>") != std::string::npos));
}

std::optional<std::size_t> knownRouteTag(const std::string& bytes, std::size_t start,
    std::string_view name, bool connection = false, bool node = false)
{
    if (bytes.compare(start, name.size(), name) != 0)
        return std::nullopt;
    std::size_t cursor = start + name.size();
    unsigned seen = 0;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    const auto end = bytes.find('>', cursor);
    if (end == std::string::npos)
        return std::nullopt;
    while (cursor < end)
    {
        const std::size_t whitespace = cursor;
        while (cursor < end && space(bytes[cursor]))
            ++cursor;
        if (cursor < end && bytes[cursor] == '/' && node && cursor + 1 == end)
            return (seen & 3) == 3 ? std::optional<std::size_t>(end + 1) : std::nullopt;
        if (cursor == end || cursor == whitespace)
            break;
        const std::size_t attribute = cursor;
        while (cursor < end && ((bytes[cursor] >= 'a' && bytes[cursor] <= 'z')
            || (bytes[cursor] >= 'A' && bytes[cursor] <= 'Z')))
            ++cursor;
        const std::string_view key(bytes.data() + attribute, cursor - attribute);
        unsigned flag = 0;
        if (connection && key == "source") flag = 1;
        else if (connection && key == "dest") flag = 2;
        else if (connection && key == "weight") flag = 4;
        else if (node && key == "x") flag = 1;
        else if (node && key == "y") flag = 2;
        else if (node && key == "coef") flag = 4;
        if (!flag || (seen & flag))
            return std::nullopt;
        seen |= flag;
        while (cursor < end && (bytes[cursor] == ' ' || bytes[cursor] == '\t'))
            ++cursor;
        if (cursor == end || bytes[cursor++] != '=' || cursor == end || bytes[cursor++] != '"')
            return std::nullopt;
        const auto quote = bytes.find('"', cursor);
        if (quote == std::string::npos || quote >= end)
            return std::nullopt;
        cursor = quote + 1;
    }
    if (cursor != end || (connection && seen != 7) || node)
        return std::nullopt;
    return end + 1;
}

std::optional<std::pair<std::size_t, std::size_t>> routeCurveWrapper(
    const PresetDocument& document, const ModMatrixConnection& connection)
{
    const auto& bytes = *document.bytes();
    const auto open = bytes.find('<', connection.span.start);
    if (open == std::string::npos || open >= connection.span.end)
        return std::nullopt;
    const auto afterOpen = knownRouteTag(bytes, open, "<CONNECTION", true);
    if (!afterOpen)
        return std::nullopt;
    const auto wrapper = bytes.find('<', *afterOpen);
    if (wrapper == std::string::npos || wrapper >= connection.span.end)
        return std::nullopt;
    if (bytes.compare(wrapper, 14, "<CURVE_STATE/>") == 0)
    {
        if (!connection.nodes.empty() || bytes.find('<', wrapper + 14) == std::string::npos
            || bytes.compare(bytes.find('<', wrapper + 14), 13, "</CONNECTION>") != 0)
            return std::nullopt;
        return std::pair<std::size_t, std::size_t>{wrapper, wrapper + 14};
    }
    if (bytes.compare(wrapper, 13, "<CURVE_STATE>") != 0 || connection.nodes.empty())
        return std::nullopt;
    std::size_t cursor = wrapper + 13;
    for (const auto& node : connection.nodes)
    {
        const auto tag = bytes.find('<', cursor);
        if (tag == std::string::npos || tag >= node.x.valueSpan.start)
            return std::nullopt;
        const auto end = knownRouteTag(bytes, tag, "<NODE", false, true);
        if (!end || node.y.valueSpan.end >= *end || (node.coef && node.coef->valueSpan.end >= *end))
            return std::nullopt;
        cursor = *end;
    }
    const auto close = bytes.find('<', cursor);
    if (close == std::string::npos || bytes.compare(close, 14, "</CURVE_STATE>") != 0)
        return std::nullopt;
    const auto routeClose = bytes.find('<', close + 14);
    if (routeClose == std::string::npos || bytes.compare(routeClose, 13, "</CONNECTION>") != 0)
        return std::nullopt;
    return std::pair<std::size_t, std::size_t>{wrapper, close + 14};
}

std::string withDestination(const PresetDocument& document,
    const ModMatrixConnection& connection, const std::string& destination)
{
    std::string result = raw(document, connection.span);
    const std::size_t start = connection.destinationAttribute.valueSpan.start - connection.span.start;
    result.replace(start, connection.destination.size(), destination);
    return result;
}

std::size_t modMatrixClose(const PresetDocument& document)
{
    const auto block = std::find_if(document.blocks().begin(), document.blocks().end(),
        [](const TopLevelBlock& item) { return item.name == "MODMATRIX"; });
    if (block == document.blocks().end())
        return std::string::npos;
    const std::size_t close = document.bytes()->rfind("</MODMATRIX>", block->span.end);
    if (close == std::string::npos)
        return std::string::npos;
    std::size_t line = close;
    while (line > 0 && (*document.bytes())[line - 1] != '\r' && (*document.bytes())[line - 1] != '\n')
        --line;
    return line;
}

std::size_t routeInsertionPoint(const PresetDocument& document,
    DestinationRank rank,
    const std::set<const ModMatrixConnection*>& removed = {},
    bool ignoreUnknown = false)
{
    std::size_t afterSame = std::string::npos;
    for (const auto& connection : document.connections())
    {
        if (removed.find(&connection) != removed.end())
            continue;
        const auto current = destinationRank(connection.destination);
        if (!current)
        {
            if (ignoreUnknown)
                continue;
            return std::string::npos;
        }
        if (*current > rank)
            return connection.span.start;
        if (*current == rank)
            afterSame = connection.span.end;
    }
    return afterSame != std::string::npos ? afterSame : modMatrixClose(document);
}

std::string nativeRoute(const PresetDocument& document, const std::string& source,
    const std::string& destination, const std::string& weight)
{
    const std::string lineEnd = newline(*document.bytes(), document.connections().empty()
        ? 0
        : document.connections().front().span.start);
    std::string outer = "    ";
    std::string inner = "      ";
    std::string nodeIndent = "        ";
    if (!document.connections().empty())
    {
        const std::string sample = raw(document, document.connections().front().span);
        const std::size_t open = sample.find("<CONNECTION");
        outer = sample.substr(0, open);
        std::istringstream lines(sample);
        std::string line;
        while (std::getline(lines, line))
        {
            if (line.find("<CURVE_STATE") != std::string::npos)
                inner = line.substr(0, line.find('<'));
            if (line.find("<NODE") != std::string::npos)
                nodeIndent = line.substr(0, line.find('<'));
        }
    }
    return outer + "<CONNECTION source=\"" + source + "\" dest=\"" + destination
        + "\" weight=\"" + weight + "\">" + lineEnd
        + inner + "<CURVE_STATE>" + lineEnd
        + nodeIndent + "<NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>" + lineEnd
        + nodeIndent + "<NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>" + lineEnd
        + inner + "</CURVE_STATE>" + lineEnd
        + outer + "</CONNECTION>" + lineEnd;
}

std::optional<Diagnostic> appendRouteMoves(std::vector<Edit>& edits, const PresetDocument& document,
    const std::map<std::size_t, std::size_t>& slotMap)
{
    std::set<const ModMatrixConnection*> moved;
    std::vector<std::pair<DestinationRank,
        std::pair<std::size_t, std::string>>> insertions;
    for (const auto& connection : document.connections())
    {
        const auto colon = connection.destination.find(':');
        if (connection.destination.compare(0, 7, "Effect ") != 0
            || colon == std::string::npos)
            continue;
        const auto slotValue = number(std::string_view(connection.destination).substr(7, colon - 7));
        if (!slotValue || std::floor(*slotValue) != *slotValue)
            continue;
        const auto mapped = slotMap.find(static_cast<std::size_t>(*slotValue));
        if (mapped == slotMap.end())
            continue;
        const auto type = parsedEffectType(document, static_cast<std::size_t>(*slotValue));
        const std::string index = connection.destination.substr(colon + 1);
        if (!provenEffectRoute(type, index))
            return blocked("A moved effect has a route with an unproven setting index.");
        const std::string destination = "Effect " + std::to_string(mapped->second)
            + connection.destination.substr(colon);
        moved.insert(&connection);
        insertions.push_back({
            *destinationRank(destination),
            {connection.span.start, withDestination(document, connection, destination)},
        });
        edits.push_back(replacement(document, connection.span, "",
            "MODMATRIX.effect." + std::to_string(static_cast<std::size_t>(*slotValue)) + ".move"));
    }
    std::sort(insertions.begin(), insertions.end(), [](const auto& left, const auto& right) {
        if (left.first != right.first)
            return left.first < right.first;
        return left.second.first < right.second.first;
    });
    std::map<std::size_t, std::vector<std::string>> groups;
    for (const auto& insertion : insertions)
    {
        const std::size_t offset = routeInsertionPoint(document, insertion.first, moved);
        if (offset == std::string::npos)
            return blocked("The route order contains an unproven destination.");
        groups[offset].push_back(insertion.second.second);
    }
    for (auto& [offset, records] : groups)
    {
        std::string text;
        for (const auto& record : records)
            text += record;
        edits.push_back(replacement(document, {offset, offset}, std::move(text), "MODMATRIX.effect-route.move"));
    }
    return std::nullopt;
}

} // namespace

std::vector<EffectSetting> effectSettings(EffectType type)
{
    // The ranges come from test-data/equator2-2.0.11/evidence/vst3-effect-readback. Other settings are 0 to 1.
    struct Range
    {
        std::string_view name;
        double minimum;
        double maximum;
        double step;
    };
    static constexpr Range ranges[] = {
        {"EQ Gain 1", -1.0, 1.0, 0.0}, {"EQ Gain 2", -1.0, 1.0, 0.0}, {"EQ Gain 3", -1.0, 1.0, 0.0},
        {"EQ Gain 4", -1.0, 1.0, 0.0}, {"EQ Gain 5", -1.0, 1.0, 0.0}, {"Filter Comb Mix", -1.0, 1.0, 0.0},
        {"Filter Comb Feedback", -1.0, 1.0, 0.0}, {"Utility Pan", -1.0, 1.0, 0.0},
        {"Delay BPM Sync Enabled", 0.0, 1.0, 1.0}, {"LR Delay Link Enabled", 0.0, 1.0, 1.0},
        {"Model Delay Ping Pong Enabled", 0.0, 1.0, 1.0}, {"Filter Tone Enabled", 0.0, 1.0, 1.0},
        {"Filter Tone Post Mode Enabled", 0.0, 1.0, 1.0}, {"Flanger Mode", 0.0, 1.0, 1.0},
        {"Phaser Sync", 0.0, 1.0, 1.0}, {"Phaser Feedback", 0.0, 1.0, 1.0},
        {"Utility Phase Shift L", 0.0, 1.0, 1.0}, {"Utility Phase Shift R", 0.0, 1.0, 1.0},
        {"Model Delay Model", 0.0, 2.0, 1.0}, {"Phaser Stages", 0.0, 3.0, 1.0},
        {"Utility Output Config", 0.0, 3.0, 1.0}, {"Filter Type", 0.0, 14.0, 1.0},
        {"Model Distortion Kind", 0.0, 24.0, 1.0},
    };
    const auto [defaults, count] = effectDefaults(type);
    std::vector<EffectSetting> result;
    for (std::size_t index = 0; index < count; ++index)
    {
        EffectSetting setting { defaults[index].name, defaults[index].value };
        for (const auto& range : ranges)
            if (range.name == setting.name)
            {
                setting.minimum = range.minimum;
                setting.maximum = range.maximum;
                setting.step = range.step;
            }
        result.push_back(std::move(setting));
    }
    return result;
}

PlanResult planEffectType(const PresetDocument& document, std::size_t slot, EffectType type)
{
    if (slot < 1 || slot > 12 || document.effectSlots().size() != 12 || !document.effectChain())
        return {{}, {blocked("Effect slot or EFFECT_CHAIN data is not in the supported grammar.")}};
    const auto current = parsedEffectType(document, slot);
    const auto* typeParam = parameter(document, effectPrefix(slot) + "Type");
    const auto* enabled = parameter(document, effectPrefix(slot) + "Enabled");
    if (!current || !typeParam || !enabled)
        return {{}, {missing("The effect type or power record is missing.")}};
    if (*current == type)
        return plan(document, {});

    std::vector<Edit> edits;
    appendAttributeEdit(edits, document, typeParam->value,
        std::to_string(static_cast<int>(type)) + ".0", "Effect." + std::to_string(slot) + ".type");
    appendAttributeEdit(edits, document, enabled->value,
        type == EffectType::Empty ? "0.0" : "1.0", "Effect." + std::to_string(slot) + ".enabled");

    const auto slotRecord = std::find_if(document.effectSlots().begin(), document.effectSlots().end(),
        [slot](const EffectSlot& item) { return item.index == slot - 1; });
    if (slotRecord == document.effectSlots().end())
        return {{}, {missing("The effect slot tag is missing.")}};
    appendAttributeEdit(edits, document, slotRecord->categoryId,
        std::to_string(static_cast<int>(type)), "Effect." + std::to_string(slot) + ".category");
    appendAttributeEdit(edits, document, slotRecord->modified, "1",
        "Effect." + std::to_string(slot) + ".modified");
    appendEffectChainModified(edits, document);

    const std::string prefix = effectPrefix(slot);
    for (const auto& record : document.parameters())
    {
        if (record.id == prefix + "Type" || record.id == prefix + "Enabled")
            continue;
        if (effectSetting(slot, *current, record))
        {
            if (!ownedLineRecord(raw(document, record.span), "<PARAM"))
                return {{}, {blocked("An old effect setting shares its line with unknown bytes.")}};
            edits.push_back(replacement(document, record.span, "",
                "PARAM." + record.id + ".remove"));
        }
    }
    const std::string routePrefix = "Effect " + std::to_string(slot) + ":";
    PlanResult::Warning routeWarning = missingDestinationWarning(document,
        [&routePrefix](const ModMatrixConnection& connection) {
            return connection.destination.compare(0, routePrefix.size(), routePrefix) == 0;
        });

    if (type != EffectType::Empty)
    {
        const auto [defaults, count] = effectDefaults(type);
        const std::size_t insertion = rootInsertion(*document.bytes());
        if (insertion == std::string::npos)
            return {{}, {blocked("The root close tag is missing.")}};
        const std::size_t close = document.bytes()->rfind("</EQUATOR_PRESET>");
        if (!standaloneLineIndent(
            *document.bytes(), close, "</EQUATOR_PRESET>"))
            return {{}, {blocked("The root close tag shares its line with unknown bytes.")}};
        const auto indent = effectParameterIndent(document, insertion);
        if (!indent)
            return {{}, {blocked("The parameter insertion has unknown indentation.")}};
        edits.push_back(replacement(document, {insertion, insertion},
            parameterLines(document, prefix, defaults, count, *indent),
            "PARAM.effect.defaults"));
    }
    std::vector<PlanResult::Warning> warnings;
    if (!routeWarning.fields.empty())
        warnings.push_back(std::move(routeWarning));
    return plan(document, std::move(edits), std::move(warnings));
}

namespace
{
PlanResult planEffectSlotLoad(const PresetDocument& document, const ChainSlot& slot, bool preservePower)
{
    const auto fail = [](const std::string& code, const std::string& message, std::size_t offset = 0) {
        return PlanResult{{}, {{code, message, offset}}};
    };
    if (slot.index >= 12)
        return fail("blocked-plan", "The source slot index is not supported.");
    const auto number = slot.index + 1;
    const auto type = chainType(slot.categoryId.value);
    const auto current = parsedEffectType(document, number);
    const auto* enabled = parameter(document, effectPrefix(number) + "Enabled");
    if (!type || !chainCategory(*type, slot.category.value) || !current || !enabled)
        return fail("unsupported-field", "The source or target effect type or power is unsupported.",
            slot.categoryId.valueSpan.start);
    if (preservePower && (*current == EffectType::Empty || *current != *type))
        return fail("unsupported-field", "The effect preset requires a slot of the same type.",
            slot.categoryId.valueSpan.start);
    const auto& targetSlot = document.effectSlots()[slot.index];
    const auto targetCategory = chainType(targetSlot.categoryId.value);
    if (targetSlot.index != slot.index || !targetCategory || *targetCategory != *current)
        return fail("blocked-plan", "The target slot type and category disagree.", targetSlot.categoryId.valueSpan.start);

    const auto typePlan = planEffectType(document, number, *type);
    if (!typePlan.valid())
        return {{}, typePlan.diagnostics};
    if (*current != *type)
    {
        for (const auto& route : document.connections())
        {
            const auto prefix = "Effect " + std::to_string(number) + ":";
            if (route.destination.compare(0, prefix.size(), prefix) != 0)
                continue;
            const auto index = std::string_view(route.destination).substr(prefix.size());
            if (provenEffectRoute(*current, index) && !provenEffectRoute(*type, index))
                return fail("blocked-plan", "The type change invalidates a target modulation route.",
                    route.destinationAttribute.valueSpan.start);
        }
    }
    if (*type == EffectType::Empty && !slot.parameters.empty())
        return fail("unsupported-field", "An empty slot cannot contain settings.", slot.categoryId.valueSpan.start);

    const auto settings = effectSettings(*type);
    std::set<std::string> seen;
    for (const auto& field : slot.parameters)
    {
        const auto name = chainSettingName(field.id.value);
        const auto setting = std::find_if(settings.begin(), settings.end(),
            [&](const EffectSetting& item) { return item.name == name; });
        const auto identity = chainSettingIdentity(*type, name);
        if (setting == settings.end() || !identity || field.kind.value != std::to_string(identity->first)
            || field.subIndex.value != std::to_string(identity->second)
            || !seen.insert(setting->name).second || !chainDecimal(field.value.value)
            || !chainSettingValue(*setting, field.value.value))
            return fail("unsupported-field", "The standalone effect setting or identity is unsupported.",
                field.id.valueSpan.start);
    }

    auto slotEdits = typePlan.plan.edits;
    if (*current != *type)
    {
        for (const auto& setting : settings)
        {
            const auto* existing = parameter(document, effectPrefix(number) + setting.name);
            if (existing && std::none_of(slotEdits.begin(), slotEdits.end(),
                [&](const Edit& edit) {
                    return edit.start == existing->span.start && edit.end == existing->span.end
                        && edit.replacement.empty();
                }))
                return fail("blocked-plan", "A target setting conflicts with a new effect default.",
                    existing->span.start);
        }
    }
    const auto targetPower = storedNumber(enabled->value.value);
    if (preservePower)
    {
        if (!targetPower || (*targetPower != 0 && *targetPower != 1))
            return fail("unsupported-field", "The target effect power is unsupported.", enabled->value.valueSpan.start);
    }
    else
    {
        const auto power = *type == EffectType::Empty ? "0.0" : slot.enabled.value + ".0";
        const auto powerEdit = std::find_if(slotEdits.begin(), slotEdits.end(),
            [&](const Edit& edit) { return edit.fieldId == "Effect." + std::to_string(number) + ".enabled"; });
        if (powerEdit != slotEdits.end())
        {
            if (targetPower && *targetPower == (power == "1.0" ? 1.0 : 0.0))
                slotEdits.erase(powerEdit);
            else
                powerEdit->replacement = power;
        }
        else if (enabled->value.value != power)
        {
            const auto powerPlan = planParamValue(document, enabled->id, power);
            if (!powerPlan.valid())
                return {{}, powerPlan.diagnostics};
            for (const auto& edit : powerPlan.plan.edits)
                if (!appendChainEdit(slotEdits, edit))
                    return fail("blocked-plan", "Two effect edits overlap.");
        }
    }
    for (const auto& field : slot.parameters)
    {
        const auto id = effectPrefix(number) + std::string(chainSettingName(field.id.value));
        const auto value = chainDecimal(field.value.value);
        if (!value)
            return fail("unsupported-field", "The standalone effect value is unsupported.",
                field.value.valueSpan.start);
        if (*current != *type)
        {
            const auto defaults = std::find_if(slotEdits.begin(), slotEdits.end(),
                [](const Edit& edit) { return edit.fieldId == "PARAM.effect.defaults"; });
            if (defaults == slotEdits.end() || !setChainDefault(*defaults, id, *value))
                return fail("blocked-plan", "The new effect setting is not in the generated records.",
                    field.id.valueSpan.start);
            continue;
        }
        const auto fieldPlan = parameter(document, id)
            ? planParamValue(document, id, *value)
            : chainParameterAdd(document, id, *value);
        if (!fieldPlan.valid())
            return {{}, fieldPlan.diagnostics};
        for (const auto& edit : fieldPlan.plan.edits)
            if (!appendChainEdit(slotEdits, edit))
                return fail("blocked-plan", "Two effect edits overlap.");
    }
    return plan(document, std::move(slotEdits));
}
} // namespace

PlanResult planEffectChainLoad(const PresetDocument& document, const EffectChainFile& chain)
{
    const auto fail = [](const std::string& code, const std::string& message, std::size_t offset = 0) {
        return PlanResult{{}, {{code, message, offset}}};
    };
    if (!document.valid() || document.version().value != "2.0.11")
        return fail("unsupported-format", "The target must be a valid 2.0.11 full preset.");
    if (!chain.valid() || chain.slots.size() != 12 || chain.version.value != "2.0.11")
        return fail("unsupported-format", "The chain must be valid and use version 2.0.11.");
    if (!document.effectChain() || document.effectSlots().size() != 12)
        return fail("blocked-plan", "The target effect chain is not in the supported grammar.");
    if (std::count_if(document.blocks().begin(), document.blocks().end(),
        [](const TopLevelBlock& block) { return block.name == "EFFECT_CHAIN"; }) != 1)
        return fail("blocked-plan", "The target must have one effect chain.");
    const auto* routing = parameter(document, "Effect Routing Type");
    const auto chainRouting = chainType(chain.routingKind.value);
    const auto targetRouting = routing ? storedNumber(routing->value.value) : std::nullopt;
    if (!chainRouting || static_cast<int>(*chainRouting) > 3 || !targetRouting
        || *targetRouting != static_cast<int>(*chainRouting))
        return fail("blocked-plan", "Loading a different routing configuration is not supported.",
            chain.routingKind.valueSpan.start);

    std::vector<Edit> edits;
    for (std::size_t index = 0; index < chain.slots.size(); ++index)
    {
        const auto& slot = chain.slots[index];
        if (slot.index != index)
            return fail("blocked-plan", "The source slots must have their original indexes.");
        const auto result = planEffectSlotLoad(document, slot, false);
        if (!result.valid())
            return result;
        for (const auto& edit : result.plan.edits)
            if (!appendChainEdit(edits, edit))
                return fail("blocked-plan", "Two effect edits overlap.");
    }
    return plan(document, std::move(edits));
}

PlanResult planEffectPresetLoad(const PresetDocument& document, std::size_t slot, const EffectPreset& effect)
{
    const auto fail = [](const std::string& message) {
        return PlanResult{{}, {{"unsupported-field", message}}};
    };
    if (!document.valid() || document.version().value != "2.0.11" || slot < 1 || slot > 12
        || !document.effectChain() || document.effectSlots().size() != 12
        || std::count_if(document.blocks().begin(), document.blocks().end(),
            [](const TopLevelBlock& block) { return block.name == "EFFECT_CHAIN"; }) != 1)
        return fail("The target must be a valid 2.0.11 full preset with twelve effect slots.");
    if (effect.version != "2.0.11" || effect.categoryId == 0 || effect.categoryId > 16
        || effect.parameters.empty())
        return fail("The effect preset has no supported effect settings.");
    const auto type = chainType(effect.categoryIdText);
    if (!type || static_cast<unsigned int>(*type) != effect.categoryId)
        return fail("The effect preset type does not match its category ID.");
    ChainSlot target;
    target.index = slot - 1;
    target.category.value = effect.category;
    target.categoryId.value = effect.categoryIdText;
    for (const auto& field : effect.parameters)
        target.parameters.push_back({{field.id, {}}, {field.pKind, {}}, {field.pSubIndex, {}}, {field.value, {}}});
    return planEffectSlotLoad(document, target, true);
}

std::optional<std::string> emitEffectChain(const PresetDocument& document, const std::string& uuid)
{
    if (!document.valid() || document.version().value != "2.0.11" || !validEffectExportUuid(uuid)
        || !document.effectChain() || document.effectSlots().size() != 12)
        return std::nullopt;
    const auto* routing = parameter(document, "Effect Routing Type");
    const auto routingValue = routing ? storedNumber(routing->value.value) : std::nullopt;
    if (!routingValue || *routingValue < 0 || *routingValue > 3 || std::floor(*routingValue) != *routingValue)
        return std::nullopt;
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
        "<EQUATOR_EFFECT_CHAIN_PRESET routingKind=\"" + std::to_string(static_cast<int>(*routingValue))
        + "\" uuid=\"" + uuid + "\" version=\"2.0.11\">\r\n";
    for (std::size_t index = 0; index < 12; ++index)
    {
        const auto slot = exportEffectSlot(document, index + 1);
        if (!slot)
            return std::nullopt;
        const auto tag = "EFFECT_SLOT" + std::to_string(index);
        text += "  <" + tag + " category=\"" + slot->category.value + "\" categoryId=\""
            + slot->categoryId.value + "\" enabled=\"" + slot->enabled.value + "\"";
        if (slot->categoryId.value == "0")
        {
            text += "/>\r\n";
            continue;
        }
        text += ">\r\n";
        for (const auto& setting : slot->parameters)
            text += "    <PARAM id=\"" + setting.id.value + "\" pKind=\"" + setting.kind.value
                + "\" pSubIndex=\"" + setting.subIndex.value + "\" value=\"" + setting.value.value + "\"/>\r\n";
        text += "  </" + tag + ">\r\n";
    }
    text += "</EQUATOR_EFFECT_CHAIN_PRESET>\r\n";
    return text;
}

std::optional<std::string> emitEffectPreset(const PresetDocument& document, std::size_t slot,
    const std::string& uuid)
{
    if (!validEffectExportUuid(uuid))
        return std::nullopt;
    const auto selected = exportEffectSlot(document, slot);
    if (!selected || selected->categoryId.value == "0")
        return std::nullopt;
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
        "<EQUATOR_EFFECT_PRESET version=\"2.0.11\" uuid=\"" + uuid + "\" category=\""
        + selected->category.value + "\" categoryId=\"" + selected->categoryId.value + "\">\r\n";
    for (const auto& setting : selected->parameters)
        text += "  <PARAM id=\"" + setting.id.value + "\" value=\"" + setting.value.value + "\" pKind=\""
            + setting.kind.value + "\" pSubIndex=\"" + setting.subIndex.value + "\"/>\r\n";
    text += "</EQUATOR_EFFECT_PRESET>\r\n";
    const auto parsed = parseEffectPreset(std::move(text));
    if (!parsed.valid())
        return std::nullopt;
    return emitEffectPreset(*parsed.effect);
}

PlanResult planEffectMove(const PresetDocument& document, std::size_t fromSlot, std::size_t toSlot)
{
    if (fromSlot < 1 || fromSlot > 12 || toSlot < 1 || toSlot > 12
        || document.effectSlots().size() != 12)
        return {{}, {blocked("Effect slot numbers must be from 1 to 12.")}};
    if (fromSlot == toSlot)
        return plan(document, {});
    const auto fromType = parsedEffectType(document, fromSlot);
    const auto toType = parsedEffectType(document, toSlot);
    const auto* fromEnabled = parameter(document, effectPrefix(fromSlot) + "Enabled");
    const auto* toEnabled = parameter(document, effectPrefix(toSlot) + "Enabled");
    if (!fromType || !toType || !fromEnabled || !toEnabled || *fromType == EffectType::Empty)
        return {{}, {missing("The move requires two valid slots and a loaded source effect.")}};
    const auto fromSlotRecord = std::find_if(document.effectSlots().begin(), document.effectSlots().end(),
        [fromSlot](const EffectSlot& item) { return item.index == fromSlot - 1; });
    const auto toSlotRecord = std::find_if(document.effectSlots().begin(), document.effectSlots().end(),
        [toSlot](const EffectSlot& item) { return item.index == toSlot - 1; });
    if (fromSlotRecord == document.effectSlots().end() || toSlotRecord == document.effectSlots().end())
        return {{}, {missing("The effect slot tag is missing.")}};

    std::vector<Edit> edits;
    const auto* fromTypeRecord = parameter(document, effectPrefix(fromSlot) + "Type");
    const auto* toTypeRecord = parameter(document, effectPrefix(toSlot) + "Type");
    if (!fromTypeRecord || !toTypeRecord)
        return {{}, {missing("The effect type record is missing.")}};
    appendAttributeEdit(edits, document, fromTypeRecord->value, toTypeRecord->value.value,
        "Effect." + std::to_string(fromSlot) + ".type");
    appendAttributeEdit(edits, document, toTypeRecord->value, fromTypeRecord->value.value,
        "Effect." + std::to_string(toSlot) + ".type");
    appendAttributeEdit(edits, document, fromEnabled->value, toEnabled->value.value,
        "Effect." + std::to_string(fromSlot) + ".enabled");
    appendAttributeEdit(edits, document, toEnabled->value, fromEnabled->value.value,
        "Effect." + std::to_string(toSlot) + ".enabled");
    appendAttributeEdit(edits, document, fromSlotRecord->categoryId, toSlotRecord->categoryId.value,
        "Effect." + std::to_string(fromSlot) + ".category");
    appendAttributeEdit(edits, document, toSlotRecord->categoryId, fromSlotRecord->categoryId.value,
        "Effect." + std::to_string(toSlot) + ".category");
    appendAttributeEdit(edits, document, fromSlotRecord->modified,
        toType == EffectType::Empty ? "0" : toSlotRecord->modified.value,
        "Effect." + std::to_string(fromSlot) + ".modified");
    appendAttributeEdit(edits, document, toSlotRecord->modified, "1",
        "Effect." + std::to_string(toSlot) + ".modified");
    if (!document.effectChain())
        return {{}, {missing("The EFFECT_CHAIN tag is missing.")}};
    appendEffectChainModified(edits, document);

    const std::map<std::size_t, std::size_t> slotMap = {{fromSlot, toSlot}, {toSlot, fromSlot}};
    std::map<std::size_t, std::vector<const ParameterRecord*>> settings;
    for (std::size_t source : {fromSlot, toSlot})
    {
        for (const auto* record : parametersWithPrefix(document, effectPrefix(source)))
        {
            if (record->id == effectPrefix(source) + "Type"
                || record->id == effectPrefix(source) + "Enabled")
                continue;
            const auto type = parsedEffectType(document, source);
            if (!type || !effectSetting(source, *type, *record))
                continue;
            if (!ownedLineRecord(raw(document, record->span), "<PARAM"))
                return {{}, {blocked("An effect setting shares its line with unknown bytes.")}};
            settings[slotMap.at(source)].push_back(record);
            edits.push_back(replacement(document, record->span, "", "PARAM.effect.move"));
        }
    }
    std::string appended;
    for (const auto& [target, records] : settings)
    {
        for (const auto* record : records)
        {
            std::string text = raw(document, record->span);
            const std::string oldPrefix = "Effect " + std::to_string(slotMap.at(target)) + " ";
            const std::size_t prefixOffset = text.find(oldPrefix);
            if (prefixOffset == std::string::npos)
                return {{}, {blocked("An effect setting ID cannot be moved without changing unknown bytes.")}};
            text.replace(prefixOffset, oldPrefix.size(), effectPrefix(target));
            appended += text;
        }
    }
    if (!appended.empty())
    {
        const std::size_t insertion = rootInsertion(*document.bytes());
        if (insertion == std::string::npos)
            return {{}, {blocked("The root close tag is missing.")}};
        edits.push_back(replacement(document, {insertion, insertion}, std::move(appended),
            "PARAM.effect.move.append"));
    }
    if (const auto routeError = appendRouteMoves(edits, document, slotMap))
        return {{}, {*routeError}};
    return plan(document, std::move(edits));
}

PlanResult planModMatrixAdd(const PresetDocument& document, std::string source, std::string destination,
    std::string weight)
{
    if (!validText(source) || !validText(destination) || source.find(':') == std::string::npos)
        return {{}, {{"invalid-metadata", "Route source and destination use quoted route text."}}};
    const auto weightValue = number(weight);
    if (!weightValue || *weightValue < -2.0L || *weightValue > 2.0L)
        return {{}, {{"invalid-number", "The route weight must be a number from -2 to 2."}}};
    const auto rank = destinationRank(destination);
    if (!rank)
        return {{}, {blocked("The destination \"" + destination + "\" is not proven in structural fixtures.")}};
    if (destination.compare(0, 7, "Effect ") == 0)
    {
        const std::size_t colon = destination.find(':');
        const auto slotValue = number(std::string_view(destination).substr(7, colon - 7));
        if (!slotValue || std::floor(*slotValue) != *slotValue)
            return {{}, {blocked("The effect route slot is invalid.")}};
        const std::size_t slot = static_cast<std::size_t>(*slotValue);
        const auto type = parsedEffectType(document, slot);
        const std::string index = destination.substr(colon + 1);
        if (!provenEffectRoute(type, index))
            return {{}, {blocked("The effect route index is not proven for the effect type in slot "
                + std::to_string(slot) + ".")}};
    }
    else if (!provenRoute(destination) && !provenGlideRoute(source, destination))
        return {{}, {blocked("The destination \"" + destination + "\" is not proven in route evidence.")}};
    if (routePairExists(document, source, destination))
        return plan(document, {});
    const std::size_t insertion = routeInsertionPoint(document, *rank, {}, true);
    if (insertion == std::string::npos)
        return {{}, {blocked("The MODMATRIX insertion point is not available.")}};
    std::vector<Edit> edits{replacement(document, {insertion, insertion},
        nativeRoute(document, source, destination, weight), "MODMATRIX.connection.add")};
    if (destination.compare(0, 7, "Effect ") == 0)
    {
        const std::size_t colon = destination.find(':');
        const std::size_t slot = static_cast<std::size_t>(
            *number(std::string_view(destination).substr(7, colon - 7)));
        const auto* enabled = parameter(document, effectPrefix(slot) + "Enabled");
        if (!enabled)
            return {{}, {missing("The routed effect power record is missing.")}};
        appendAttributeEdit(edits, document, enabled->value, "1.0",
            "Effect." + std::to_string(slot) + ".enabled");
    }
    return plan(document, std::move(edits));
}

PlanResult planModMatrixRemove(const PresetDocument& document, std::size_t connectionIndex)
{
    if (connectionIndex >= document.connections().size())
        return {{}, {missing("The selected modulation connection is not present.")}};
    const auto& connection = document.connections()[connectionIndex];
    if (!knownConnection(document, connection))
        return {{}, {blocked("The selected modulation connection contains an unsupported attribute or child.")}};
    return plan(document, {replacement(document, connection.span, "",
        "MODMATRIX.connection." + std::to_string(connectionIndex) + ".remove")});
}

std::optional<RouteDestinationField> routeDestinationField(std::string_view destination)
{
    const auto colon = destination.rfind(':');
    if (colon == std::string_view::npos)
        return std::nullopt;
    const auto module = destination.substr(0, colon);
    const auto indexText = destination.substr(colon + 1);
    if (indexText.empty() || indexText.size() > 4 || indexText.find_first_not_of("0123456789") != std::string_view::npos
        || (indexText.size() > 1 && indexText.front() == '0'))
        return std::nullopt;
    const auto index = static_cast<std::size_t>(std::stoul(std::string(indexText)));

    // Splits "<prefix><N><suffix>" and returns N as text.
    const auto instance = [module](std::string_view prefix, std::string_view suffix) -> std::optional<std::string>
    {
        if (module.size() <= prefix.size() + suffix.size() || module.substr(0, prefix.size()) != prefix
            || module.substr(module.size() - suffix.size()) != suffix)
            return std::nullopt;
        const auto number = module.substr(prefix.size(), module.size() - prefix.size() - suffix.size());
        if (number.find_first_not_of("0123456789") != std::string_view::npos || number.front() == '0')
            return std::nullopt;
        return std::string(number);
    };
    const auto scale = [](bool half) { return half ? 0.5 : 1.0; };

    if (const auto slot = instance("Effect ", ""))
    {
        for (const auto& route : provenEffectRoutes)
            if (route.index == index)
                return RouteDestinationField { "Effect " + *slot + " " + std::string(route.setting), scale(route.half) };
        return std::nullopt;
    }

    using Names = std::vector<std::string_view>;
    static const Names envelope { "Attack", "Decay", "Sustain", "Release", "Level", "Pluck Off Level", "Pluck Off Width" };
    static const Names lfo { "Frequency", "Level", "Fade" };
    static const Names math { "Source 1 Amount", "Source 2 Amount", "Scale Factor", "Quantise Resolution", "Lag Amount" };
    static const Names multiMod { "Frequency", "Level" };
    // Equator2 shows other names for some of these settings. For example, index 4 shows Wavetable Offset,
    // 10 shows Wavetable FM Amount 1, 17 shows Granular Grain Width, and 20 shows Granular Frequency Random Depth.
    static const Names source { "Level", "Coarse", "Fine", "Pan", "Wavetable Position", "Wavetable Pulse Width",
        "Wavetable Symmetry", "Wavetable Unison", "Wavetable Detune", "Wavetable Stereo Spread", "FM Source Amount 1",
        "FM Source Amount 2", "Ring Mod Amount", "Noise Width", "Noise Density", "Granular Rate",
        "Granular Position", "Granular Grain Size", "Granular Grain Tilt", "Granular Grain Shape",
        "Granular Pitch Random Depth", "Granular Start Position Random Depth", "Granular Stereo Width",
        "Granular Sampler Index", "Granular Scan Rate", "Granular Grain Direction", "Sampler Start Offset" };
    static const Names filter { "Cutoff", "Resonance", "Drive", "Comb Delay", "Comb Mix", "Comb Feedback",
        "Waveshaper Bias", "Waveshaper Level", "Tone HPF", "Tone LPF" };
    static const Names fiveOutputs { "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" };
    static const Names threeOutputs { "FX 1", "FX 2", "Dry" };

    // proven is the instance in the route index evidence. owner and names give the PARAM ID.
    struct Family
    {
        std::string proven;
        std::string owner;
        const Names* names;
        bool mixer;
    };
    std::optional<Family> family;
    if (module == "Amp Envelope")
        family = Family { "Amp Envelope", "Amp Envelope", &envelope, false };
    else if (module == "Ring Modulator Mixer Gain")
        family = Family { "Ring Modulator Mixer Gain", "Ring Mod", &fiveOutputs, true };
    else if (module == "Output Mixer Gain")
        family = Family { "Output Mixer Gain", "Output", &threeOutputs, true };
    else if (const auto n = instance("Source ", " Mixer Gain"))
        family = Family { "Source 1 Mixer Gain", "Source " + *n, &fiveOutputs, true };
    else if (const auto n = instance("Filter ", " Mixer Gain"))
        family = Family { "Filter 1 Mixer Gain", "Input " + *n, &threeOutputs, true };
    else if (const auto n = instance("Source ", " Filter"))
        family = Family { "Source 1 Filter", "Source " + *n + " Filter", &filter, false };
    else if (const auto n = instance("Envelope ", ""))
        family = Family { "Envelope 2", "Envelope " + *n, &envelope, false };
    else if (const auto n = instance("LFO ", ""))
        family = Family { "LFO 2", "LFO " + *n, &lfo, false };
    else if (const auto n = instance("Math ", ""))
        family = Family { "Math 1", "Math " + *n, &math, false };
    else if (const auto n = instance("Multi-mod ", ""))
        family = Family { "Multi-mod 1", "Multi-mod " + *n, &multiMod, false };
    else if (const auto n = instance("Source ", ""))
        family = Family { "Source 1", "Source " + *n, &source, false };
    else if (const auto n = instance("Filter ", ""))
        family = Family { "Filter 1", "Filter " + *n, &filter, false };

    const auto provenHalf = [](const std::string& proven) -> std::optional<bool>
    {
        for (const auto& route : provenRoutes)
            if (route.destination == proven)
                return route.half;
        return std::nullopt;
    };
    if (module == "FX Routing Gain")
    {
        const auto half = provenHalf("FX Routing Gain:" + std::to_string(index));
        if (!half || index != 0)
            return std::nullopt;
        return RouteDestinationField { "Effect Routing Feedback", scale(*half) };
    }
    if (!family || index >= family->names->size())
        return std::nullopt;
    const auto half = provenHalf(family->proven + ":" + std::to_string(index));
    if (!half)
        return std::nullopt;
    const auto name = std::string((*family->names)[index]);
    return RouteDestinationField {
        family->mixer ? family->owner + " to " + name + " Mixer Gain" : family->owner + " " + name, scale(*half)
    };
}

std::pair<const ParameterDefault*, std::size_t> sourceDefaults(SourceType type)
{
    switch (type)
    {
    case SourceType::Wavetable: return {wavetableDefaults, std::size(wavetableDefaults)};
    case SourceType::Noise: return {noiseDefaults, std::size(noiseDefaults)};
    case SourceType::Sampler: return {samplerDefaults, std::size(samplerDefaults)};
    case SourceType::Granular: return {granularDefaults, std::size(granularDefaults)};
    }
    return {nullptr, 0};
}

bool sourceTypeRoute(SourceType type, std::size_t index)
{
    if (index <= 3)
        return true;
    switch (type)
    {
    case SourceType::Wavetable: return index <= 12;
    case SourceType::Sampler: return index == 26;
    case SourceType::Noise: return index == 13 || index == 14;
    case SourceType::Granular: return index >= 15 && index <= 25;
    }
    return false;
}

bool knownSamplerBlock(const PresetDocument& document);

PlanResult planSourceType(const PresetDocument& document, std::size_t source, SourceType type)
{
    if (source < 1 || source > 6)
        return {{}, {blocked("Source numbers must be from 1 to 6.")}};
    const std::string prefix = "Source " + std::to_string(source) + " ";
    const auto* typeRecord = parameter(document, prefix + "Type");
    if (!typeRecord)
        return {{}, {missing("The source type record is missing.")}};
    const auto currentValue = storedNumber(typeRecord->value.value);
    if (!currentValue || std::floor(*currentValue) != *currentValue
        || *currentValue < static_cast<int>(SourceType::Wavetable)
        || *currentValue > static_cast<int>(SourceType::Granular))
        return {{}, {blocked("The current source type is not supported.")}};
    const auto current = static_cast<SourceType>(static_cast<int>(*currentValue));
    const bool usesSample = type == SourceType::Sampler || type == SourceType::Granular
        || current == SourceType::Sampler || current == SourceType::Granular;
    if (usesSample)
    {
        if (!knownSamplerBlock(document))
            return {{}, {blocked("The SAMPLER block contains unknown bytes or duplicate modules.")}};
        const std::size_t module = source - 1;
        const auto found = std::find_if(
            document.samplerInstruments().begin(), document.samplerInstruments().end(),
            [module](const SamplerInstrument& instrument) {
                return instrument.source == module;
            });
        if (found == document.samplerInstruments().end()
            || !validInstrumentUuid(found->uuid.value)
            || std::count_if(document.samplerInstruments().begin(),
                document.samplerInstruments().end(),
                [module](const SamplerInstrument& instrument) {
                    return instrument.source == module;
                }) != 1)
            return {{}, {blocked(
                "The source needs one selected sampler instrument with a hyphenated UUID.")}};
    }
    if (current == type)
        return plan(document, {});
    const auto [newDefaults, newCount] = sourceDefaults(type);
    if (!newDefaults)
        return {{}, {blocked("The source type is not supported.")}};

    std::vector<Edit> edits;
    appendAttributeEdit(edits, document, typeRecord->value,
        std::to_string(static_cast<int>(type)) + ".0", "Source." + std::to_string(source) + ".type");
    const auto [oldDefaults, oldCount] = sourceDefaults(current);
    std::vector<std::string> resetFields;
    const std::string routeGroup = "Source " + std::to_string(source) + ":";
    const PlanResult::Warning routeWarning = missingDestinationWarning(document,
        [&routeGroup, type](const ModMatrixConnection& connection) {
            if (connection.destination.compare(0, routeGroup.size(), routeGroup) != 0)
                return false;
            const auto index = number(connection.destination.substr(routeGroup.size()));
            return !index || std::floor(*index) != *index || *index < 0 || *index > 26
                || !sourceTypeRoute(type, static_cast<std::size_t>(*index));
        });
    for (std::size_t index = 0; index < oldCount; ++index)
    {
        const std::string id = prefix + oldDefaults[index].name;
        const bool alsoNew = std::any_of(newDefaults, newDefaults + newCount,
            [&id, &prefix](const ParameterDefault& target) {
                return id == prefix + target.name;
            });
        if (alsoNew)
            continue;
        if (const auto* record = parameter(document, id))
        {
            if (!ownedLineRecord(raw(document, record->span), "<PARAM"))
                return {{}, {blocked("A source setting shares its line with unknown bytes.")}};
            edits.push_back(replacement(document, record->span, "", "PARAM." + id + ".remove"));
            resetFields.push_back(id);
        }
    }
    std::vector<const ParameterDefault*> missingDefaults;
    for (std::size_t index = 0; index < newCount; ++index)
    {
        const std::string id = prefix + newDefaults[index].name;
        if (const auto* record = parameter(document, id))
        {
            if (!ownedLineRecord(raw(document, record->span), "<PARAM"))
                return {{}, {blocked("A target source setting shares its line with unknown bytes.")}};
            appendAttributeEdit(edits, document, record->value, newDefaults[index].value,
                "PARAM." + id + ".value");
        }
        else
            missingDefaults.push_back(&newDefaults[index]);
        resetFields.push_back(id);
    }
    if (!missingDefaults.empty())
    {
        const std::size_t insertion = rootInsertion(*document.bytes());
        const std::size_t close = document.bytes()->rfind("</EQUATOR_PRESET>");
        if (insertion == std::string::npos || close == std::string::npos)
            return {{}, {blocked("The root close tag is missing.")}};
        if (!standaloneLineIndent(
            *document.bytes(), close, "</EQUATOR_PRESET>"))
            return {{}, {blocked("The root close tag shares its line with unknown bytes.")}};
        const auto indent = parameterInsertionIndent(
            *document.bytes(), insertion);
        if (!indent)
            return {{}, {blocked("The parameter insertion has unknown indentation.")}};
        const std::string lineEnd = newline(*document.bytes(), insertion);
        std::string output;
        for (const auto* defaultValue : missingDefaults)
            output += *indent + "<PARAM id=\"" + prefix + defaultValue->name
                + "\" value=\"" + defaultValue->value + "\"/>" + lineEnd;
        edits.push_back(replacement(document, {insertion, insertion},
            std::move(output), "PARAM.source.defaults"));
    }
    std::vector<PlanResult::Warning> warnings{{
        "settings-reset",
        "The source type change resets source settings to native defaults.",
        std::move(resetFields),
    }};
    if (!routeWarning.fields.empty())
        warnings.push_back(routeWarning);
    return plan(document, std::move(edits), std::move(warnings));
}

PlanResult planWavetableChoice(const PresetDocument& document, std::size_t source,
    std::string id, std::optional<std::string> name)
{
    if (source < 1 || source > 6 || !validText(id) || (name && !validText(*name)))
        return {{}, {{"invalid-metadata", "Wavetable ID and name use the observed quoted text form."}}};
    const auto slot = std::find_if(document.wavetableSlots().begin(), document.wavetableSlots().end(),
        [source](const WavetableSlot& item) { return item.source == source - 1; });
    if (slot == document.wavetableSlots().end())
        return {{}, {missing("The wavetable slot is missing.")}};
    std::vector<Edit> edits;
    appendAttributeEdit(edits, document, slot->id, id, "WAVETABLE.slot." + std::to_string(source) + ".id");
    if (name && slot->name)
        appendAttributeEdit(edits, document, *slot->name, *name,
            "WAVETABLE.slot." + std::to_string(source) + ".name");
    else if (name)
    {
        const std::string line = raw(document, slot->span);
        const std::size_t close = line.rfind("/>");
        if (close == std::string::npos)
            return {{}, {blocked("The wavetable slot is not self-closing.")}};
        edits.push_back(replacement(document,
            {slot->span.start + close, slot->span.start + close},
            " name=\"" + *name + "\"", "WAVETABLE.slot." + std::to_string(source) + ".name"));
    }
    else if (slot->name)
    {
        std::size_t start = slot->name->valueSpan.start;
        while (start > slot->span.start && (*document.bytes())[start - 1] != ' '
            && (*document.bytes())[start - 1] != '\t')
            --start;
        --start;
        const std::size_t end = slot->name->valueSpan.end + 1;
        edits.push_back(replacement(document, {start, end}, "",
            "WAVETABLE.slot." + std::to_string(source) + ".name"));
    }
    return plan(document, std::move(edits));
}

std::string_view trimHorizontal(std::string_view text)
{
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos)
        return {};
    const std::size_t last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

bool knownSamplerBlock(const PresetDocument& document)
{
    const auto block = std::find_if(document.blocks().begin(), document.blocks().end(),
        [](const TopLevelBlock& item) { return item.name == "SAMPLER"; });
    if (block == document.blocks().end())
        return false;
    const std::string rawBlock = raw(document, block->span);
    std::istringstream lines(rawBlock);
    std::string line;
    bool sawOpen = false;
    bool sawClose = false;
    std::optional<std::size_t> module;
    std::set<std::size_t> modules;
    bool sawInstrument = false;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const std::string_view text = trimHorizontal(line);
        if (text.empty())
            continue;
        if (!sawOpen)
        {
            if (text != "<SAMPLER>")
                return false;
            sawOpen = true;
            continue;
        }
        if (sawClose)
            return false;
        if (!module)
        {
            if (text == "</SAMPLER>")
            {
                sawClose = true;
                continue;
            }
            if (text.size() != 9 || text.substr(0, 7) != "<MODULE"
                || text[7] < '0' || text[7] > '5' || text[8] != '>')
                return false;
            const std::size_t next = static_cast<std::size_t>(text[7] - '0');
            if (!modules.insert(next).second)
                return false;
            module = next;
            sawInstrument = false;
            continue;
        }
        const std::string closeModule = "</MODULE" + std::to_string(*module) + ">";
        if (!sawInstrument)
        {
            const auto instrument = std::find_if(
                document.samplerInstruments().begin(),
                document.samplerInstruments().end(),
                [&module](const SamplerInstrument& item) {
                    return item.source == *module;
                });
            if (instrument == document.samplerInstruments().end()
                || !validText(instrument->name.value))
                return false;
            const std::string expected = "<INSTRUMENT uuid=\"" + instrument->uuid.value
                + "\" name=\"" + instrument->name.value + "\"/>";
            if (text != expected)
                return false;
            sawInstrument = true;
            continue;
        }
        if (text != closeModule)
            return false;
        module.reset();
    }
    return sawOpen && sawClose && !module;
}

PlanResult planSamplerInstrumentChoice(const PresetDocument& document, std::size_t source,
    std::string uuid, std::string name)
{
    if (source < 1 || source > 6 || !validInstrumentUuid(uuid) || !validText(name))
        return {{}, {{"invalid-metadata", "Sampler UUID and name use the observed quoted text form."}}};
    const std::size_t module = source - 1;
    const auto sampler = std::find_if(document.blocks().begin(), document.blocks().end(),
        [](const TopLevelBlock& block) { return block.name == "SAMPLER"; });
    if (sampler != document.blocks().end() && !knownSamplerBlock(document))
        return {{}, {blocked("The sampler block contains unknown bytes.")}};
    const auto instrument = std::find_if(
        document.samplerInstruments().begin(), document.samplerInstruments().end(),
        [module](const SamplerInstrument& item) { return item.source == module; });
    if (instrument != document.samplerInstruments().end())
    {
        std::vector<Edit> edits;
        appendAttributeEdit(edits, document, instrument->uuid, uuid,
            "SAMPLER.module." + std::to_string(source) + ".uuid");
        appendAttributeEdit(edits, document, instrument->name, std::move(name),
            "SAMPLER.module." + std::to_string(source) + ".name");
        return plan(document, std::move(edits));
    }

    if (sampler != document.blocks().end())
        return {{}, {missing("The sampler instrument record is missing.")}};
    return {{}, {missing("The SAMPLER block is missing.")}};
}

const ExpressionCurve* expressionCurve(const PresetDocument& document, std::string_view name)
{
    const auto curve = std::find_if(document.expressionCurves().begin(), document.expressionCurves().end(),
        [name](const ExpressionCurve& item) { return item.name == name; });
    return curve == document.expressionCurves().end() ? nullptr : &*curve;
}

bool orderedExpression(const ExpressionCurve& curve)
{
    if (curve.points.size() > 1)
    {
        std::optional<long double> previous;
        for (const auto& point : curve.points)
        {
            const auto x = number(point.x.value);
            if (!x || (previous && *x <= *previous))
                return false;
            previous = x;
        }
    }
    else if (curve.points.size() == 1 && !number(curve.points.front().x.value))
        return false;
    return !curve.points.empty();
}

static std::string curveNodeText(const ModMatrixCurvePoint& point)
{
    return "<NODE x=\"" + point.x + "\" y=\"" + point.y + "\""
        + (point.coef ? " coef=\"" + *point.coef + "\"" : "") + "/>";
}

std::string expressionNodeTag(const CurvePoint& point)
{
    std::string result = "<NODE x=\"" + point.x.value + "\" y=\"" + point.y.value + "\"";
    if (point.coef)
        result += " coef=\"" + point.coef->value + "\"";
    return result + "/>";
}

bool knownExpressionBlock(const PresetDocument& document, const ExpressionCurve& curve)
{
    std::vector<std::string> actual;
    std::istringstream lines(raw(document, curve.span));
    std::string line;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const std::string_view text = trimHorizontal(line);
        if (!text.empty())
            actual.emplace_back(text);
    }

    std::vector<std::string> expected{"<" + curve.name + ">"};
    if (curve.points.empty())
        expected.emplace_back("<CURVE_STATE/>");
    else
    {
        expected.emplace_back("<CURVE_STATE>");
        for (const auto& point : curve.points)
            expected.push_back(expressionNodeTag(point));
        expected.emplace_back("</CURVE_STATE>");
    }
    expected.push_back("</" + curve.name + ">");
    return actual == expected;
}

bool ownedExpressionPointLine(const PresetDocument& document, const CurvePoint& point)
{
    const std::string line = raw(document, point.span);
    const std::size_t start = line.find('<');
    const std::size_t end = line.find('>', start == std::string::npos ? 0 : start);
    if (start == std::string::npos || end == std::string::npos
        || line.substr(0, start).find_first_not_of(" \t\r\n") != std::string::npos
        || line.substr(end + 1).find_first_not_of(" \t\r\n") != std::string::npos)
        return false;
    const std::string expected = expressionNodeTag(point);
    return line.substr(start, end - start + 1) == expected;
}

enum class ExpressionDomain { Unipolar, Bipolar };

std::optional<ExpressionDomain> expressionDomain(std::string_view curve)
{
    if (!curve.empty() && curve.back() >= '0' && curve.back() <= '3')
    {
        const auto family = curve.substr(0, curve.size() - 1);
        if (family == "STRIKE" || family == "PRESS" || family == "LIFT")
            return ExpressionDomain::Unipolar;
        if (family == "GLIDE")
            return ExpressionDomain::Bipolar;
    }
    return std::nullopt;
}

std::optional<ExpressionDomain> expressionTargetDomain(const PresetDocument& document, std::string_view curve)
{
    if (curve.size() == 6 && curve.front() == 'S' && curve.substr(0, 5) == "SLIDE"
        && curve.back() >= '0' && curve.back() <= '3')
    {
        const auto* mode = parameter(document, "Slide Absolute To Relative Mode Enabled");
        if (!mode)
            return std::nullopt;
        const auto value = storedNumber(mode->value.value);
        if (!value || (*value != 0 && *value != 1))
            return std::nullopt;
        return *value == 0 ? ExpressionDomain::Unipolar : ExpressionDomain::Bipolar;
    }
    return expressionDomain(curve);
}

bool expressionPointValue(const std::string& value, ExpressionDomain domain)
{
    return validNumber(value) && compareCurveTokens(value, domain == ExpressionDomain::Bipolar ? "-1" : "0") >= 0
        && compareCurveTokens(value, "1") <= 0;
}

bool expressionBend(const std::optional<std::string>& value)
{
    return !value || (validNumber(*value) && compareCurveTokens(*value, "-1") >= 0
        && compareCurveTokens(*value, "1") <= 0);
}

bool expressionPointsValid(const std::vector<ModMatrixCurvePoint>& points, ExpressionDomain domain)
{
    if (points.size() < 2 || points.size() > 16)
        return false;
    std::optional<std::string_view> previous;
    for (const auto& point : points)
    {
        if (!expressionPointValue(point.x, domain) || !expressionPointValue(point.y, domain)
            || !expressionBend(point.coef) || (previous && compareCurveTokens(*previous, point.x) > 0))
            return false;
        previous = point.x;
    }
    return true;
}

bool expressionHasNegative(const std::vector<ModMatrixCurvePoint>& points)
{
    return std::any_of(points.begin(), points.end(), [](const auto& point) {
        return compareCurveTokens(point.x, "0") < 0 || compareCurveTokens(point.y, "0") < 0;
    });
}

bool expressionSlideBoundary(const std::vector<ModMatrixCurvePoint>& points, ExpressionDomain domain)
{
    return !points.empty() && validNumber(points.front().x)
        && compareCurveTokens(points.front().x, domain == ExpressionDomain::Bipolar ? "-1" : "0") == 0;
}

std::optional<ExpressionDomain> expressionStoredDomain(std::string_view curve,
    const std::vector<ModMatrixCurvePoint>& points, ExpressionDomain selected)
{
    if (curve.rfind("SLIDE", 0) != 0 || points.empty())
        return selected;
    if (expressionSlideBoundary(points, ExpressionDomain::Unipolar))
        return ExpressionDomain::Unipolar;
    if (expressionSlideBoundary(points, ExpressionDomain::Bipolar))
        return ExpressionDomain::Bipolar;
    return std::nullopt;
}

bool strikeToGlideShape(const std::vector<ModMatrixCurvePoint>& points)
{
    return points.size() == 2 && compareCurveTokens(points[0].x, "0") == 0
        && compareCurveTokens(points[0].y, "0") == 0 && compareCurveTokens(points[1].x, "1") == 0
        && compareCurveTokens(points[1].y, "1") == 0 && points[0].coef
        && compareCurveTokens(*points[0].coef, "0") != 0 && !points[1].coef;
}

std::vector<ModMatrixCurvePoint> expressionFilePoints(const CurveFileDocument& file)
{
    std::vector<ModMatrixCurvePoint> points;
    for (const auto& node : file.nodes)
        points.push_back({node.x.value, node.y.value,
            node.coef ? std::optional<std::string>(node.coef->value) : std::nullopt});
    return points;
}

bool expressionFileMetadata(const CurveFileDocument& file)
{
    return file.valid() && file.category && file.category->value == "5D"
        && file.version && file.version->value == "2.0.11";
}

std::optional<std::pair<std::string, std::string>> expressionBounds(
    const PresetDocument& document, std::string_view curve)
{
    if (curve.rfind("STRIKE", 0) == 0 || curve.rfind("PRESS", 0) == 0
        || curve.rfind("LIFT", 0) == 0)
        return std::pair<std::string, std::string>{"0.0", "1.0"};
    if (curve.rfind("GLIDE", 0) == 0)
        return std::pair<std::string, std::string>{"-1.0", "1.0"};
    if (curve.rfind("SLIDE", 0) != 0)
        return std::nullopt;
    const auto* mode = parameter(document, "Slide Absolute To Relative Mode Enabled");
    if (!mode)
        return std::nullopt;
    const auto value = storedNumber(mode->value.value);
    if (!value || (*value != 0 && *value != 1))
        return std::nullopt;
    return *value == 0
        ? std::pair<std::string, std::string>{"0.0", "1.0"}
        : std::pair<std::string, std::string>{"-1.0", "1.0"};
}

std::optional<std::string> emitExpressionCurveFile(const PresetDocument& document, const std::string& curve)
{
    const auto* expression = expressionCurve(document, curve);
    const auto domain = expressionTargetDomain(document, curve);
    if (!document.valid() || !expression || !domain || !knownExpressionBlock(document, *expression))
        return std::nullopt;
    std::vector<ModMatrixCurvePoint> points;
    for (const auto& point : expression->points)
        points.push_back({point.x.value, point.y.value,
            point.coef ? std::optional<std::string>(point.coef->value) : std::nullopt});
    const auto storedDomain = expressionStoredDomain(curve, points, *domain);
    if (!storedDomain || (!points.empty() && !expressionPointsValid(points, *storedDomain)))
        return std::nullopt;
    std::string text = "<EQUATOR_CURVE_PRESET category=\"5D\" uuid=\"" + newPresetUuid()
        + "\" version=\"2.0.11\">\n";
    for (const auto& point : expression->points)
        text += expressionNodeTag(point) + "\n";
    text += "</EQUATOR_CURVE_PRESET>\n";
    return emitCurveFile(parseCurveFile(std::move(text)));
}

PlanResult planExpressionCurveFileApply(const PresetDocument& document, const std::string& curve,
    const CurveFileDocument& file, std::optional<std::string> source)
{
    if (!document.valid() || !expressionFileMetadata(file))
        return {{}, {blocked("The file must be a valid 2.0.11 / 5D Expression curve.")}};
    const auto* expression = expressionCurve(document, curve);
    const auto domain = expressionTargetDomain(document, curve);
    if (!expression || !domain)
        return {{}, {missing("The MPE Expression slot or Slide mode is missing.")}};
    const auto sourceDomain = source ? expressionTargetDomain(document, *source) : std::nullopt;
    if (source && (!sourceDomain || !expressionCurve(document, *source)))
        return {{}, {missing("The known Expression source slot is missing.")}};
    auto points = expressionFilePoints(file);
    if (points.empty())
        return {{}, {blocked("An empty file has no proven Expression target domain.")}};
    if (!expressionPointsValid(points, ExpressionDomain::Bipolar))
        return {{}, {{"invalid-number", "Expression curve values, order or point count are invalid."}}};
    const bool negative = expressionHasNegative(points);
    if (*domain == ExpressionDomain::Unipolar && (negative || (sourceDomain && *sourceDomain != *domain)))
        return {{}, {blocked("The file has no proven mapping to this Expression domain.")}};
    if (curve.rfind("SLIDE", 0) == 0 && !expressionSlideBoundary(points, *domain))
        return {{}, {blocked("The file does not match the selected Slide domain.")}};
    if (curve.rfind("GLIDE", 0) == 0 && !negative)
    {
        const bool knownGlide = source && source->rfind("GLIDE", 0) == 0;
        if (!knownGlide)
        {
            if ((source && source->rfind("STRIKE", 0) != 0) || !strikeToGlideShape(points))
                return {{}, {blocked("The file has no proven mapping to Glide.")}};
            points.insert(points.begin(), {"-1.0", "-1.0", points[0].coef});
            points[1].coef = "0.0";
        }
    }
    if (!expressionPointsValid(points, *domain))
        return {{}, {blocked("The file has no proven mapping to this Expression domain.")}};
    if (!knownExpressionBlock(document, *expression))
        return {{}, {blocked("The Expression curve contains unknown bytes.")}};
    std::vector<ModMatrixCurvePoint> stored;
    for (const auto& point : expression->points)
        stored.push_back({point.x.value, point.y.value,
            point.coef ? std::optional<std::string>(point.coef->value) : std::nullopt});
    const auto storedDomain = expressionStoredDomain(curve, stored, *domain);
    if (!storedDomain || (!stored.empty() && !expressionPointsValid(stored, *storedDomain)))
        return {{}, {blocked("The Expression target contains an unsupported stored shape.")}};
    const std::string field = expression->name + ".curve.replace";
    const auto& bytes = *document.bytes();
    if (stored.empty())
    {
        const auto indent = standaloneLineIndent(bytes, expression->curveStateSpan.start, "<CURVE_STATE/>");
        if (raw(document, expression->curveStateSpan) != "<CURVE_STATE/>" || !indent)
            return {{}, {blocked("The Expression curve shares its line with unknown bytes.")}};
        const auto lineEnd = newline(bytes, expression->curveStateSpan.start);
        std::string output = "<CURVE_STATE>" + lineEnd;
        for (const auto& point : points)
            output += *indent + "  " + curveNodeText(point) + lineEnd;
        output += *indent + "</CURVE_STATE>";
        return plan(document, {replacement(document, expression->curveStateSpan, output, field)});
    }

    return detail::replaceCurvePoints(document, expression->points, points, field, {});
}

PlanResult detail::replaceCurvePoints(const PresetDocument& document, const std::vector<CurvePoint>& old,
    const std::vector<ModMatrixCurvePoint>& points, const std::string& field, std::vector<Edit> edits)
{
    const auto& bytes = *document.bytes();
    const auto set = [&](const AttributeValue& attribute, const std::string& value) {
        if (compareCurveTokens(attribute.value, value) != 0)
            edits.push_back(attributeReplacement(document, attribute, value, field));
    };
    const auto update = [&](const CurvePoint& old, const ModMatrixCurvePoint& point) {
        set(old.x, point.x);
        set(old.y, point.y);
        const std::string bend = point.coef ? *point.coef : "0";
        if (old.coef)
            set(*old.coef, bend);
        else if (compareCurveTokens(bend, "0") != 0)
        {
            const auto quote = old.y.valueSpan.end;
            if (quote >= bytes.size() || bytes[quote] != '"')
                return false;
            edits.push_back(replacement(document, {quote + 1, quote + 1},
                " coef=\"" + bend + "\"", field));
        }
        return true;
    };
    const auto shared = std::min(old.size(), points.size());
    if (old.size() == points.size())
    {
        for (std::size_t i = 0; i < shared; ++i)
            if (!update(old[i], points[i]))
                return {{}, {blocked("The curve node has unknown bytes.")}};
    }
    else
    {
        for (std::size_t i = 0; i + 1 < shared; ++i)
            if (!update(old[i], points[i]))
                return {{}, {blocked("The curve node has unknown bytes.")}};
        if (!update(old.back(), points.back()))
            return {{}, {blocked("The curve node has unknown bytes.")}};
        if (old.size() > points.size())
        {
            for (std::size_t i = shared - 1; i + 1 < old.size(); ++i)
            {
                if (!ownedExpressionPointLine(document, old[i]))
                    return {{}, {blocked("The curve node shares its line with unknown bytes.")}};
                edits.push_back(replacement(document, old[i].span, "", field));
            }
        }
        else
        {
            if (!ownedExpressionPointLine(document, old.back()))
                return {{}, {blocked("The curve node shares its line with unknown bytes.")}};
            const auto indent = standaloneLineIndent(bytes, old.back().span.start + raw(document, old.back().span).find('<'),
                expressionNodeTag(old.back()));
            if (!indent)
                return {{}, {blocked("The curve node shares its line with unknown bytes.")}};
            std::string inserted;
            for (std::size_t i = shared - 1; i + 1 < points.size(); ++i)
                inserted += *indent + curveNodeText(points[i]) + newline(bytes, old.back().span.start);
            edits.push_back(replacement(document, {old.back().span.start, old.back().span.start}, inserted, field));
        }
    }
    return plan(document, std::move(edits));
}

PlanResult planExpressionPointMove(const PresetDocument& document, std::string curve,
    std::size_t pointIndex, std::string x, std::string y)
{
    const auto* expression = expressionCurve(document, curve);
    if (!expression)
        return {{}, {missing("The MPE Expression curve is missing.")}};
    const auto xValue = number(x);
    const auto yValue = number(y);
    if (!xValue || !yValue)
        return {{}, {{"invalid-number", "Expression point values must be decimal tokens."}}};
    if (!knownExpressionBlock(document, *expression))
        return {{}, {blocked("The Expression curve contains unknown bytes.")}};
    if (!orderedExpression(*expression))
        return {{}, {blocked("The Expression points do not have a strictly increasing x order.")}};
    if (pointIndex >= expression->points.size() || pointIndex == 0
        || pointIndex + 1 == expression->points.size())
        return {{}, {blocked("Only an interior Expression point can move.")}};
    const auto previous = number(expression->points[pointIndex - 1].x.value);
    const auto next = number(expression->points[pointIndex + 1].x.value);
    if (!previous || !next || *previous >= *xValue || *xValue >= *next)
        return {{}, {blocked("The moved Expression point must remain between its neighbors.")}};
    const auto& point = expression->points[pointIndex];
    std::vector<Edit> edits;
    appendAttributeEdit(edits, document, point.x, std::move(x),
        expression->name + ".point." + std::to_string(pointIndex) + ".x");
    appendAttributeEdit(edits, document, point.y, std::move(y),
        expression->name + ".point." + std::to_string(pointIndex) + ".y");
    return plan(document, std::move(edits));
}

PlanResult planExpressionPointAdd(const PresetDocument& document, std::string curve,
    std::string x, std::string y)
{
    const auto* expression = expressionCurve(document, curve);
    if (!expression)
        return {{}, {missing("The MPE Expression curve is missing.")}};
    const auto xValue = number(x);
    const auto yValue = number(y);
    if (!xValue || !yValue)
        return {{}, {{"invalid-number", "Expression point values must be decimal tokens."}}};
    if (!knownExpressionBlock(document, *expression))
        return {{}, {blocked("The Expression curve contains unknown bytes.")}};

    if (expression->points.empty())
    {
        const auto bounds = expressionBounds(document, expression->name);
        if (!bounds)
            return {{}, {blocked("The empty Expression curve has no proven linear domain.")}};
        const auto minimum = number(bounds->first);
        const auto maximum = number(bounds->second);
        if (!minimum || !maximum || *xValue <= *minimum || *xValue >= *maximum)
            return {{}, {blocked("A new Expression point must be between the boundary points.")}};
        const std::string empty = raw(document, expression->curveStateSpan);
        if (empty != "<CURVE_STATE/>")
            return {{}, {blocked("The empty Expression curve has unknown bytes.")}};
        const std::string& bytes = *document.bytes();
        const auto indent = standaloneLineIndent(
            bytes, expression->curveStateSpan.start, "<CURVE_STATE/>");
        if (!indent)
            return {{}, {blocked("The Expression curve state shares its line with unknown bytes.")}};
        const std::string lineEnd = newline(bytes, expression->curveStateSpan.start);
        const std::string output = "<CURVE_STATE>" + lineEnd
            + *indent + "  <NODE x=\"" + bounds->first + "\" y=\"" + bounds->first + "\" coef=\"0.0\"/>" + lineEnd
            + *indent + "  <NODE x=\"" + x + "\" y=\"" + y + "\" coef=\"0.0\"/>" + lineEnd
            + *indent + "  <NODE x=\"" + bounds->second + "\" y=\"" + bounds->second + "\"/>" + lineEnd
            + *indent + "</CURVE_STATE>";
        return plan(document, {replacement(document, expression->curveStateSpan,
            output, expression->name + ".point.add")});
    }

    if (!orderedExpression(*expression) || expression->points.size() < 2)
        return {{}, {blocked("The Expression points do not have a valid ordered boundary pair.")}};
    if (expression->points.size() >= 16)
        return {{}, {blocked("An Expression curve can have at most 16 points.")}};
    if (std::any_of(expression->points.begin(), expression->points.end(),
        [&xValue](const CurvePoint& point) { return number(point.x.value) == xValue; }))
        return {{}, {blocked("A new Expression point needs a distinct x value.")}};
    auto destination = expression->points.end();
    for (auto point = expression->points.begin(); point != expression->points.end(); ++point)
    {
        const auto pointX = number(point->x.value);
        if (!pointX)
            return {{}, {{"invalid-number", "A stored Expression x value is invalid."}}};
        if (*xValue < *pointX)
        {
            destination = point;
            break;
        }
    }
    if (destination == expression->points.begin() || destination == expression->points.end())
        return {{}, {blocked("A new Expression point must be between the boundary points.")}};
    const std::string targetLine = raw(document, destination->span);
    const std::size_t tag = targetLine.find("<NODE");
    if (tag == std::string::npos)
        return {{}, {blocked("The Expression point has an unknown line.")}};
    const auto lineIndent = standaloneLineIndent(*document.bytes(),
        destination->span.start + tag, expressionNodeTag(*destination));
    if (!lineIndent)
        return {{}, {blocked("The Expression point shares its line with unknown bytes.")}};
    const std::string record = *lineIndent + "<NODE x=\"" + x + "\" y=\"" + y
        + "\" coef=\"0.0\"/>" + newline(*document.bytes(), destination->span.start);
    return plan(document, {replacement(document, {destination->span.start, destination->span.start},
        record, expression->name + ".point.add")});
}

PlanResult planExpressionPointRemove(const PresetDocument& document, std::string curve,
    std::size_t pointIndex)
{
    const auto* expression = expressionCurve(document, curve);
    if (!expression)
        return {{}, {missing("The MPE Expression curve is missing.")}};
    if (!orderedExpression(*expression))
        return {{}, {blocked("The Expression points do not have a strictly increasing x order.")}};
    if (!knownExpressionBlock(document, *expression))
        return {{}, {blocked("The Expression curve contains unknown bytes.")}};
    if (expression->points.size() <= 2)
        return {{}, {blocked("An Expression curve must keep its two boundary points.")}};
    if (pointIndex >= expression->points.size() || pointIndex == 0
        || pointIndex + 1 == expression->points.size())
        return {{}, {blocked("Only an interior Expression point can be removed.")}};
    const auto& point = expression->points[pointIndex];
    if (!ownedExpressionPointLine(document, point))
        return {{}, {blocked("The Expression point shares its line with unknown bytes.")}};
    return plan(document, {replacement(document, point.span, "",
        expression->name + ".point.remove")});
}

PlanResult planExpressionPointCoef(const PresetDocument& document, std::string curve,
    std::size_t pointIndex, std::string coef)
{
    const auto* expression = expressionCurve(document, curve);
    if (!expression)
        return {{}, {missing("The MPE Expression curve is missing.")}};
    const auto bend = number(coef);
    if (!bend || *bend < -1 || *bend > 1)
        return {{}, {{"invalid-number", "An Expression bend must be a decimal token from -1 to 1."}}};
    if (!knownExpressionBlock(document, *expression))
        return {{}, {blocked("The Expression curve contains unknown bytes.")}};
    const std::string field = expression->name + ".point." + std::to_string(pointIndex) + ".coef";
    const PlanResult unchanged{{document.revision(), {}}, {}, {}};

    if (expression->points.empty())
    {
        if (pointIndex != 0)
            return {{}, {blocked("An empty Expression curve has one segment.")}};
        if (*bend == 0)
            return unchanged;
        const auto bounds = expressionBounds(document, expression->name);
        if (!bounds)
            return {{}, {blocked("The empty Expression curve has no proven linear domain.")}};
        if (raw(document, expression->curveStateSpan) != "<CURVE_STATE/>")
            return {{}, {blocked("The empty Expression curve has unknown bytes.")}};
        const std::string& bytes = *document.bytes();
        const auto indent = standaloneLineIndent(
            bytes, expression->curveStateSpan.start, "<CURVE_STATE/>");
        if (!indent)
            return {{}, {blocked("The Expression curve state shares its line with unknown bytes.")}};
        const std::string lineEnd = newline(bytes, expression->curveStateSpan.start);
        const std::string output = "<CURVE_STATE>" + lineEnd
            + *indent + "  <NODE x=\"" + bounds->first + "\" y=\"" + bounds->first + "\" coef=\"" + coef + "\"/>" + lineEnd
            + *indent + "  <NODE x=\"" + bounds->second + "\" y=\"" + bounds->second + "\"/>" + lineEnd
            + *indent + "</CURVE_STATE>";
        return plan(document, {replacement(document, expression->curveStateSpan, output, field)});
    }

    if (!orderedExpression(*expression))
        return {{}, {blocked("The Expression points do not have a strictly increasing x order.")}};
    if (pointIndex + 1 >= expression->points.size())
        return {{}, {blocked("Only a point with a following segment can bend.")}};
    const auto& point = expression->points[pointIndex];
    if (point.coef)
    {
        if (number(point.coef->value) == bend)
            return unchanged;
        return plan(document, {attributeReplacement(document, *point.coef, std::move(coef), field)});
    }
    if (*bend == 0)
        return unchanged;
    const std::size_t quote = point.y.valueSpan.end;
    if (quote >= document.bytes()->size() || (*document.bytes())[quote] != '"')
        return {{}, {blocked("The Expression point y value has no closing quote.")}};
    return plan(document, {replacement(document, {quote + 1, quote + 1},
        " coef=\"" + coef + "\"", field)});
}

std::optional<std::string> ownedNodeLineIndent(const PresetDocument& document, ByteSpan line)
{
    const std::string text = raw(document, line);
    const std::size_t tag = text.find('<');
    if (tag == std::string::npos || text.compare(tag, 5, "<NODE") != 0
        || text.find('<', tag + 1) != std::string::npos)
        return std::nullopt;
    const std::size_t close = text.find("/>", tag);
    if (close == std::string::npos)
        return std::nullopt;
    return standaloneLineIndent(*document.bytes(), line.start + tag,
        std::string_view(text).substr(tag, close + 2 - tag));
}

PlanResult planModMatrixNodeAdd(const PresetDocument& document, std::size_t connectionIndex,
    std::string x, std::string y)
{
    if (connectionIndex >= document.connections().size())
        return {{}, {missing("The selected modulation connection is not present.")}};
    const auto& connection = document.connections()[connectionIndex];
    const auto xValue = number(x);
    if (!xValue || !number(y))
        return {{}, {{"invalid-number", "Route curve node values must be decimal tokens."}}};
    if (!knownConnection(document, connection, true) || connection.nodes.size() < 2)
        return {{}, {blocked("The route curve contains unknown bytes.")}};
    // Equator2 route curves hold at most 16 nodes.
    if (connection.nodes.size() >= 16)
        return {{}, {blocked("A route curve can have at most 16 nodes.")}};
    std::optional<std::size_t> destination;
    for (std::size_t index = 1; index < connection.nodes.size(); ++index)
    {
        const auto previous = number(connection.nodes[index - 1].x.value);
        const auto next = number(connection.nodes[index].x.value);
        if (!previous || !next || *next < *previous)
            return {{}, {blocked("The route curve nodes do not have an increasing x order.")}};
        if (!destination && *previous < *xValue && *xValue < *next)
            destination = index;
    }
    if (!destination)
        return {{}, {blocked("A new route node must be inside a curve segment.")}};
    const auto& next = connection.nodes[*destination];
    const auto indent = ownedNodeLineIndent(document, next.span);
    if (!indent)
        return {{}, {blocked("The route curve node shares its line with unknown bytes.")}};
    const std::string record = *indent + "<NODE x=\"" + x + "\" y=\"" + y
        + "\" coef=\"0.0\"/>" + newline(*document.bytes(), next.span.start);
    return plan(document, {replacement(document, {next.span.start, next.span.start}, record,
        "MODMATRIX.connection." + std::to_string(connectionIndex) + ".node.add")});
}

PlanResult planModMatrixNodeRemove(const PresetDocument& document, std::size_t connectionIndex,
    std::size_t nodeIndex)
{
    if (connectionIndex >= document.connections().size())
        return {{}, {missing("The selected modulation connection is not present.")}};
    const auto& connection = document.connections()[connectionIndex];
    if (!knownConnection(document, connection, true))
        return {{}, {blocked("The route curve contains unknown bytes.")}};
    if (connection.nodes.size() <= 2 || nodeIndex == 0 || nodeIndex + 1 >= connection.nodes.size())
        return {{}, {blocked("Only an interior route curve node can be removed.")}};
    const auto& node = connection.nodes[nodeIndex];
    if (!ownedNodeLineIndent(document, node.span))
        return {{}, {blocked("The route curve node shares its line with unknown bytes.")}};
    return plan(document, {replacement(document, node.span, "",
        "MODMATRIX.connection." + std::to_string(connectionIndex) + ".node.remove")});
}

PlanResult planModMatrixCurveReset(const PresetDocument& document, std::size_t connectionIndex)
{
    if (connectionIndex >= document.connections().size())
        return {{}, {missing("The selected modulation connection is not present.")}};
    const auto& connection = document.connections()[connectionIndex];
    if (!knownConnection(document, connection, true))
        return {{}, {blocked("The route curve contains unknown bytes.")}};
    if (connection.nodes.size() < 2)
        return {{}, {blocked("The route curve has no nodes to reset.")}};
    const std::string prefix = "MODMATRIX.connection." + std::to_string(connectionIndex) + ".curve.reset";
    std::vector<Edit> edits;
    const auto set = [&](const AttributeValue& value, double target, const char* text)
    {
        const auto stored = number(value.value);
        if (!stored || *stored != target)
            edits.push_back(attributeReplacement(document, value, text, prefix));
    };
    const auto& first = connection.nodes.front();
    const auto& last = connection.nodes.back();
    set(first.x, 0.0, "0.0");
    set(first.y, 0.0, "0.0");
    if (first.coef)
        set(*first.coef, 0.0, "0.0");
    set(last.x, 1.0, "1.0");
    set(last.y, 1.0, "1.0");
    if (last.coef)
        set(*last.coef, 0.0, "0.0");
    for (std::size_t index = 1; index + 1 < connection.nodes.size(); ++index)
    {
        const auto& node = connection.nodes[index];
        if (!ownedNodeLineIndent(document, node.span))
            return {{}, {blocked("The route curve node shares its line with unknown bytes.")}};
        edits.push_back(replacement(document, node.span, "", prefix));
    }
    if (edits.empty())
        return {{document.revision(), {}}, {}, {}};
    return plan(document, std::move(edits));
}

PlanResult planModMatrixCurveReplace(const PresetDocument& document, std::size_t connectionIndex,
    const std::vector<ModMatrixCurvePoint>& points)
{
    if (!document.valid())
        return {{}, {blocked("The preset contains invalid data.")}};
    if (connectionIndex >= document.connections().size())
        return {{}, {missing("The selected modulation connection is not present.")}};
    if (points.size() < 2 || points.size() > 16)
        return {{}, {{"invalid-number", "A route curve must have 2 to 16 points."}}};
    std::optional<std::string_view> previous;
    for (const auto& point : points)
    {
        if (!validNumber(point.x) || !validNumber(point.y)
            || compareCurveTokens(point.x, "0") < 0 || compareCurveTokens(point.x, "1") > 0
            || compareCurveTokens(point.y, "0") < 0 || compareCurveTokens(point.y, "1") > 0
            || (point.coef && (!validNumber(*point.coef) || compareCurveTokens(*point.coef, "-1") < 0
                || compareCurveTokens(*point.coef, "1") > 0)))
            return {{}, {{"invalid-number", "Route curve values must be decimal tokens in their native ranges."}}};
        if (previous && compareCurveTokens(*previous, point.x) > 0)
            return {{}, {{"invalid-number", "Route curve x values must not decrease."}}};
        previous = point.x;
    }
    const auto& connection = document.connections()[connectionIndex];
    if (!knownConnection(document, connection, true))
        return {{}, {blocked("The route curve contains unknown bytes.")}};
    const auto wrapper = routeCurveWrapper(document, connection);
    if (!wrapper)
        return {{}, {blocked("The route curve contains unknown bytes.")}};
    previous.reset();
    for (const auto& node : connection.nodes)
    {
        if (!validNumber(node.x.value) || !validNumber(node.y.value)
            || compareCurveTokens(node.x.value, "0") < 0 || compareCurveTokens(node.x.value, "1") > 0
            || compareCurveTokens(node.y.value, "0") < 0 || compareCurveTokens(node.y.value, "1") > 0
            || (node.coef && (!validNumber(node.coef->value) || compareCurveTokens(node.coef->value, "-1") < 0
                || compareCurveTokens(node.coef->value, "1") > 0))
            || (previous && compareCurveTokens(*previous, node.x.value) > 0))
            return {{}, {blocked("The route curve has invalid stored points.")}};
        previous = node.x.value;
    }
    const std::string field = "MODMATRIX.connection." + std::to_string(connectionIndex) + ".curve.replace";
    const auto& bytes = *document.bytes();
    const auto nodeText = [](const ModMatrixCurvePoint& point) {
        return "<NODE x=\"" + point.x + "\" y=\"" + point.y + "\""
            + (point.coef ? " coef=\"" + *point.coef + "\"" : "") + "/>";
    };
    if (connection.nodes.empty())
    {
        const auto indent = standaloneLineIndent(bytes, wrapper->first, "<CURVE_STATE/>");
        if (!indent)
            return {{}, {blocked("The route curve shares its line with unknown bytes.")}};
        const auto lineEnd = newline(bytes, wrapper->first);
        std::string output = "<CURVE_STATE>" + lineEnd;
        for (const auto& point : points)
            output += *indent + "  " + nodeText(point) + lineEnd;
        output += *indent + "</CURVE_STATE>";
        return plan(document, {replacement(document, {wrapper->first, wrapper->second}, output, field)});
    }

    std::vector<Edit> edits;
    const auto set = [&](const AttributeValue& attribute, const std::string& value) {
        if (compareCurveTokens(attribute.value, value) != 0)
            edits.push_back(attributeReplacement(document, attribute, value, field));
    };
    const auto update = [&](const ModMatrixNode& node, const ModMatrixCurvePoint& point) {
        set(node.x, point.x);
        set(node.y, point.y);
        const std::string value = point.coef ? *point.coef : "0.0";
        if (node.coef)
            set(*node.coef, value);
        else if (compareCurveTokens(value, "0") != 0)
        {
            const auto quote = node.y.valueSpan.end;
            if (quote >= bytes.size() || bytes[quote] != '"')
                return false;
            edits.push_back(replacement(document, {quote + 1, quote + 1},
                " coef=\"" + value + "\"", field));
        }
        return true;
    };
    const auto& old = connection.nodes;
    const auto shared = std::min(old.size(), points.size());
    if (shared == old.size() && shared == points.size())
    {
        for (std::size_t i = 0; i < shared; ++i)
            if (!update(old[i], points[i]))
                return {{}, {blocked("The route curve node has unknown bytes.")}};
    }
    else
    {
        for (std::size_t i = 0; i < shared - 1; ++i)
            if (!update(old[i], points[i]))
                return {{}, {blocked("The route curve node has unknown bytes.")}};
        if (!update(old.back(), points.back()))
            return {{}, {blocked("The route curve node has unknown bytes.")}};
        if (old.size() > points.size())
        {
            for (std::size_t i = shared - 1; i + 1 < old.size(); ++i)
            {
                if (!ownedNodeLineIndent(document, old[i].span))
                    return {{}, {blocked("The route curve node shares its line with unknown bytes.")}};
                edits.push_back(replacement(document, old[i].span, "", field));
            }
        }
        else
        {
            const auto indent = ownedNodeLineIndent(document, old.back().span);
            if (!indent)
                return {{}, {blocked("The route curve node shares its line with unknown bytes.")}};
            std::string inserted;
            for (std::size_t i = shared - 1; i + 1 < points.size(); ++i)
                inserted += *indent + nodeText(points[i]) + newline(bytes, old.back().span.start);
            edits.push_back(replacement(document, {old.back().span.start, old.back().span.start}, inserted, field));
        }
    }
    return plan(document, std::move(edits));
}

std::vector<const KeytrackingPoint*> keytrackingCurve(
    const PresetDocument& document, std::size_t curve)
{
    std::vector<const KeytrackingPoint*> result;
    for (const auto& point : document.keytrackingPoints())
        if (point.curve == curve)
            result.push_back(&point);
    return result;
}

bool orderedKeytracking(const std::vector<const KeytrackingPoint*>& points)
{
    std::optional<long double> previous;
    for (const auto* point : points)
    {
        const auto value = number(point->pitch.value);
        if (!value || (previous && *value <= *previous))
            return false;
        previous = value;
    }
    return true;
}

std::optional<int> KeytrackingCurve::modeIndex() const
{
    double value = 0.0;
    const auto* end = mode.value.data() + mode.value.size();
    const auto [stop, error] = std::from_chars(mode.value.data(), end, value, std::chars_format::fixed);
    if (error != std::errc{} || stop != end || !(value >= 0 && value <= 3) || std::trunc(value) != value)
        return std::nullopt;
    return static_cast<int>(value);
}

PlanResult planKeytrackingMode(const PresetDocument& document, std::size_t curve, int mode)
{
    if (curve < 1 || curve > 4 || mode < 0 || mode > 3)
        return {{}, {blocked("The Keytracking curve or mode is invalid.")}};
    const KeytrackingCurve* target = nullptr;
    for (const auto& entry : document.keytrackingCurves())
    {
        if (entry.curve != curve)
            continue;
        if (target)
            return {{}, {blocked("The preset repeats the Keytracking curve.")}};
        target = &entry;
    }
    if (!target || target->points.empty() || target->mode.valueSpan.start == target->mode.valueSpan.end)
        return {{}, {missing("The Keytracking curve or its mode is missing.")}};
    const auto stored = target->modeIndex();
    if (!stored)
        return {{}, {blocked("The stored Keytracking mode is unknown.")}};
    if (*stored == mode)
        return plan(document, {});
    return plan(document, {attributeReplacement(document, target->mode, std::to_string(mode),
        "KEYTRACKING" + std::to_string(curve) + ".mode")});
}

PlanResult planKeytrackingPointAdd(const PresetDocument& document, std::size_t curve,
    std::string pitch, std::string amount)
{
    const auto pitchValue = number(pitch);
    const auto amountValue = number(amount);
    if (!pitchValue || !amountValue || curve < 1 || curve > 4)
        return {{}, {{"invalid-number", "Keytracking point values and curve numbers are invalid."}}};
    const auto points = keytrackingCurve(document, curve);
    if (points.size() < 2)
        return {{}, {missing("The Keytracking curve needs two boundary points.")}};
    if (!orderedKeytracking(points))
        return {{}, {blocked("The Keytracking points do not have a strictly increasing pitch order.")}};
    if (std::any_of(points.begin(), points.end(), [&pitchValue](const KeytrackingPoint* point) {
            return number(point->pitch.value) == pitchValue;
        }))
        return {{}, {blocked("A new Keytracking point needs a distinct pitch.")}};
    auto destination = points.end();
    for (auto point = points.begin(); point != points.end(); ++point)
    {
        const auto value = number((*point)->pitch.value);
        if (!value)
            return {{}, {{"invalid-number", "A stored Keytracking pitch is invalid."}}};
        if (*pitchValue < *value)
        {
            destination = point;
            break;
        }
    }
    if (destination == points.begin() || destination == points.end())
        return {{}, {blocked("A new Keytracking point must be between the boundary points.")}};
    const auto& target = **destination;
    const std::string targetLine = raw(document, target.span);
    const std::string lineIndent = targetLine.substr(0, targetLine.find("<NODE"));
    const std::string lineEnd = newline(*document.bytes(), target.span.start);
    const std::string record = lineIndent + "<NODE pitch=\"" + pitch + "\" amount=\"" + amount
        + "\"/>" + lineEnd;
    return plan(document, {replacement(document, {target.span.start, target.span.start},
        record, "KEYTRACKING." + std::to_string(curve) + ".point.add")});
}

PlanResult planMultiModPointMove(const PresetDocument& document, std::size_t instance,
    std::size_t pointIndex, double x, double y)
{
    const auto& curves = document.multiModCurves();
    const auto matches = [instance](const MultiModCurve& curve) { return curve.instance == instance; };
    if (instance < 1 || instance > 2 || std::count_if(curves.begin(), curves.end(), matches) != 1)
        return {{}, {blocked("The preset must have one curve for the selected Multi-mod.")}};
    const auto& points = std::find_if(curves.begin(), curves.end(), matches)->points;
    if (points.size() < 2 || pointIndex >= points.size())
        return {{}, {blocked("The point is not in the Multi-mod curve.")}};
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || x > 1 || y < 0 || y > 1)
        return {{}, {blocked("Multi-mod coordinates must be between 0 and 1.")}};

    const auto previous = pointIndex == 0 ? 0.0 : number(points[pointIndex - 1].x.value);
    const auto next = pointIndex + 1 == points.size() ? 1.0 : number(points[pointIndex + 1].x.value);
    if (!previous || !next || x < *previous || x > *next)
        return {{}, {blocked("The Multi-mod point must stay between its neighbors.")}};

    std::vector<Edit> edits;
    const auto field = "MM_INSTANCE" + std::to_string(instance) + ".point." + std::to_string(pointIndex);
    const auto move = [&](const AttributeValue& attribute, double value, const char* axis)
    {
        if (number(attribute.value) == value)
            return;
        // The native curve reader requires fixed notation, even for points near zero.
        char buffer[350];
        const auto result = std::to_chars(std::begin(buffer), std::end(buffer), value, std::chars_format::fixed);
        appendAttributeEdit(edits, document, attribute, std::string(buffer, result.ptr), field + axis);
    };
    move(points[pointIndex].x, x, ".x");
    move(points[pointIndex].y, y, ".y");
    return plan(document, std::move(edits));
}

PlanResult planKeytrackingPointMove(const PresetDocument& document, std::size_t curve,
    std::size_t pointIndex, std::string pitch, std::string amount)
{
    const auto pitchValue = number(pitch);
    const auto amountValue = number(amount);
    if (!pitchValue || !amountValue)
        return {{}, {{"invalid-number", "Keytracking point values must be decimal tokens."}}};
    const auto points = keytrackingCurve(document, curve);
    if (!orderedKeytracking(points))
        return {{}, {blocked("The Keytracking points do not have a strictly increasing pitch order.")}};
    if (pointIndex >= points.size() || pointIndex == 0 || pointIndex + 1 == points.size())
        return {{}, {blocked("Only an interior Keytracking point can move.")}};
    const auto previous = number(points[pointIndex - 1]->pitch.value);
    const auto next = number(points[pointIndex + 1]->pitch.value);
    if (!previous || !next || *previous >= *pitchValue || *pitchValue >= *next)
        return {{}, {blocked("The moved Keytracking point must remain between its neighbors.")}};
    std::vector<Edit> edits;
    appendAttributeEdit(edits, document, points[pointIndex]->pitch, std::move(pitch),
        "KEYTRACKING." + std::to_string(curve) + ".point." + std::to_string(pointIndex) + ".pitch");
    appendAttributeEdit(edits, document, points[pointIndex]->amount, std::move(amount),
        "KEYTRACKING." + std::to_string(curve) + ".point." + std::to_string(pointIndex) + ".amount");
    return plan(document, std::move(edits));
}

PlanResult planKeytrackingPointRemove(const PresetDocument& document, std::size_t curve,
    std::size_t pointIndex)
{
    const auto points = keytrackingCurve(document, curve);
    if (!orderedKeytracking(points))
        return {{}, {blocked("The Keytracking points do not have a strictly increasing pitch order.")}};
    if (points.size() <= 2)
        return {{}, {blocked("A Keytracking curve must keep its two boundary points.")}};
    if (pointIndex >= points.size() || pointIndex == 0 || pointIndex + 1 == points.size())
        return {{}, {blocked("Only an interior Keytracking point can be removed.")}};
    if (!ownedLineRecord(raw(document, points[pointIndex]->span), "<NODE"))
        return {{}, {blocked("The Keytracking point shares its line with unknown bytes.")}};
    return plan(document, {replacement(document, points[pointIndex]->span, "",
        "KEYTRACKING." + std::to_string(curve) + ".point.remove")});
}

PlanResult planParamAdd(const PresetDocument& document, const std::string& id, std::string value)
{
    if (id.empty() || !validText(id))
        return {{}, {blocked("The parameter ID is not valid.")}};
    if (!validNumber(value))
        return {{}, {{"invalid-number", "The value is not a decimal token.", 0}}};
    if (parameter(document, id)
        || std::find(document.placeholders().begin(), document.placeholders().end(), id)
            != document.placeholders().end())
        return {{}, {blocked("The preset already stores this parameter.")}};
    const std::size_t insertion = rootInsertion(*document.bytes());
    const std::size_t close = document.bytes()->rfind("</EQUATOR_PRESET>");
    if (insertion == std::string::npos || close == std::string::npos)
        return {{}, {blocked("The root close tag is missing.")}};
    if (!standaloneLineIndent(*document.bytes(), close, "</EQUATOR_PRESET>"))
        return {{}, {blocked("The root close tag shares its line with unknown bytes.")}};
    const auto indent = parameterInsertionIndent(*document.bytes(), insertion);
    if (!indent)
        return {{}, {blocked("The parameter insertion has unknown indentation.")}};
    return plan(document, {replacement(document, {insertion, insertion},
        *indent + "<PARAM id=\"" + id + "\" value=\"" + value + "\"/>"
            + newline(*document.bytes(), insertion),
        "PARAM." + id + ".add")});
}

std::string emitInitMpe(const std::string& uuid)
{
    const auto parsed = parse(emitCanonical(baseline(), uuid));
    auto document = parsed.document;
    for (std::size_t source = 1; parsed.valid() && source <= 2; ++source)
    {
        auto planned = planWavetableChoice(*document, source, "sine", std::string("Sine"));
        if (!planned.diagnostics.empty())
            break;
        auto applied = apply(*document, std::move(planned.plan));
        if (!applied.valid())
            break;
        document = applied.document;
        if (source == 2)
            return *document->bytes();
    }
    throw std::runtime_error("The built-in init MPE preset could not be made.");
}

std::shared_ptr<const PresetDocument> makeDreamyPreset()
{
    const auto init = parse(emitInitMpe(newPresetUuid()));
    if (!init.valid())
        return {};
    auto effect = planEffectType(*init.document, 1, EffectType::BigReverb);
    if (!effect.diagnostics.empty())
        return {};
    const auto base = apply(*init.document, std::move(effect.plan));
    if (!base.valid())
        return {};

    const auto& doc = *base.document;
    EditPlan edits { doc.revision(), {} };
    const auto add = [&edits](PlanResult result) {
        if (!result.diagnostics.empty())
            return false;
        std::move(result.plan.edits.begin(), result.plan.edits.end(), std::back_inserter(edits.edits));
        return true;
    };
    const auto set = [&](const std::string& id, const char* value) {
        return add(planParamValue(doc, id, value));
    };
    if (!add(planRootTags(doc, "Pad,5D"))
        || !add(planRootDescription(doc, "Dreamy - Sampled Rhodes and VP330 strings with a soft stereo tail."))
        || !add(planSamplerInstrumentChoice(doc, 1, "20179ba3-e2b8-4fad-805d-878f061dfd82", "Rhodes - Sustain"))
        || !add(planSamplerInstrumentChoice(doc, 2, "0e2402ac-56d7-419c-833b-e042208c5858", "VP330 - Strings"))
        || !set("Effect 1 Enabled", "1.0") || !set("Effect 1 Big Reverb Dry / Wet", "0.29")
        || !set("Amp Envelope Attack", "0.022") || !set("Amp Envelope Decay", "0.19")
        || !set("Amp Envelope Sustain", "0.71") || !set("Amp Envelope Release", "0.133"))
        return {};

    for (std::size_t source = 1; source <= 2; ++source)
    {
        const auto prefix = "Source " + std::to_string(source) + " ";
        if (!add(planWavetableChoice(doc, source, "sawtooth", std::string("Sawtooth")))
            || !set(prefix + "Type", "1") || !set(prefix + "Enabled", "1")
            || !set(prefix + "Pan", "0") || !set(prefix + "Fine", "0")
            || !set(prefix + "Level", source == 1 ? "0.54" : "0.25")
            || !set(prefix + "Filter Enabled", "1") || !set(prefix + "Filter Keytracking", "0.25")
            || !set(prefix + "Filter Resonance", "0.12") || !set(prefix + "Filter Cutoff", source == 1 ? "0.66" : "0.5"))
            return {};
    }
    auto result = apply(doc, std::move(edits));
    return result.valid() ? result.document : nullptr;
}

} // namespace solstice::preset
