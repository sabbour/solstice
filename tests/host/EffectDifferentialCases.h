#pragma once

#include "Preset.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace differential
{
using solstice::preset::EffectType;
using Values = std::map<std::string, std::string>;

struct EffectCase
{
    std::string family, field, value;
    std::size_t slot = 1;
    EffectType type = EffectType::Empty;
    Values context;

    std::string id() const
    {
        return family + "/slot-" + std::to_string (slot) + "/" + field + "/" + value;
    }
};

// Offline case generation. The result owns its case definitions. Invalid schema data throws.
inline std::vector<EffectCase> effectCases (const juce::File& root)
{
    const auto read = [&] (const char* path, const char* key)
    {
        auto data = juce::JSON::parse (root.getChildFile (path));
        auto records = data[key];
        if (! records.isArray() || records.size() == 0)
            throw std::runtime_error (std::string ("Missing matrix records in ") + path);
        return records;
    };
    const auto settings = read ("test-data/equator2-2.0.11/evidence/vst3-effect-readback/readback.json", "settings");
    const auto globals = read ("preset-schema/2.0.11.field-values.json", "fields");
    const auto tokens = [] (double minimum, double maximum, bool stepped)
    {
        std::vector<std::string> result;
        if (stepped)
            for (int value = static_cast<int> (minimum); value <= static_cast<int> (maximum); ++value)
                result.push_back (std::to_string (value));
        else
            for (double value : {minimum, (minimum + maximum) / 2, maximum})
                result.push_back (juce::String (value, 8).trimCharactersAtEnd ("0").trimCharactersAtEnd (".").toStdString());
        return result;
    };
    const auto prefixFor = [] (std::size_t slot) { return "Effect " + std::to_string (slot) + " "; };
    std::vector<EffectCase> result;
    std::vector<EffectCase> settingCases;
    for (const auto* routing : {"0", "1"})
    {
        result.push_back ({"Rack FX 1 control", "Effect Routing Type", routing});
        result.push_back ({"Rack FX 1 to FX 2 control", "Effect Routing Type", routing, 1, EffectType::Empty,
                           {{"Effect 7 Utility Gain", "0"}}});
    }
    std::set<std::pair<int, std::string>> seen;
    const auto& records = *settings.getArray();
    for (const auto& entry : records)
    {
        const auto number = static_cast<int> (entry["type"]);
        const auto type = static_cast<EffectType> (number);
        const auto family = entry["typeLabel"].toString().toStdString();
        const auto name = entry["id"].toString().toStdString();
        if (number < 1 || number > 16 || ! seen.emplace (number, name).second)
            throw std::runtime_error ("Invalid or duplicate effect setting: " + name);
        if (result.back().family != family)
            result.push_back ({family, "Effect 1 Type", std::to_string (number), 1, type});
        const auto field = prefixFor (1) + name;
        Values context;
        if (type == EffectType::Eq && name.find ("EQ Gain ") != 0)
            context["Effect 1 EQ Gain " + name.substr (name.size() - 1)] = "0.5";
        if (name == "Delay Left Length" || name == "Delay Right Length" || name == "LR Delay Link Enabled")
        {
            context["Effect 1 LR Delay Link Enabled"] = "0";
            context["Effect 1 Delay Left Length"] = "0.125";
            context["Effect 1 Delay Right Length"] = "0.375";
        }
        if (name.find ("Filter Comb ") == 0)
        {
            context["Effect 1 Filter Type"] = "6";
            context["Effect 1 Filter Comb Mix"] = "0.5";
        }
        if (name.find ("Filter Waveshaper ") == 0)
            context["Effect 1 Filter Type"] = "14";
        if (name.find ("Filter Tone ") == 0)
        {
            context["Effect 1 Filter Tone Enabled"] = "1";
            context["Effect 1 Filter Tone LPF"] = "0.5";
        }
        if (name == "Model Delay Crossover" || name == "Model Delay Ping Pong Enabled")
            context["Effect 1 Model Delay Feedback"] = "0.5";
        if (name == "Model Delay Tone" || name == "Model Delay Slew")
            context["Effect 1 Model Delay Model"] = "1";
        if (name == "Phaser Feedback")
            context["Effect 1 Phaser Resonance"] = "0.6";
        context.erase (field);
        auto range = &entry;
        if (const auto shared = static_cast<int> (entry["sharedWithType"]); shared != 0)
            range = std::find_if (records.begin(), records.end(), [&] (const auto& candidate)
            {
                return static_cast<int> (candidate["type"]) == shared && candidate["id"] == entry["id"];
            });
        const auto minimum = range != records.end() ? static_cast<double> ((*range)["min"]) : 0.0;
        const auto maximum = range != records.end() ? static_cast<double> ((*range)["max"]) : 0.0;
        if (minimum >= maximum)
            throw std::runtime_error ("Missing effect setting range: " + name);
        for (const auto& token : tokens (minimum, maximum, static_cast<bool> ((*range)["stepped"])))
            settingCases.push_back ({family, field, token, 1, type, context});
    }
    for (auto& item : settingCases)
        result.push_back (std::move (item));

    const auto utility = EffectType::UtilityGain;
    for (std::size_t slot = 1; slot <= 12; ++slot)
    {
        const auto prefix = prefixFor (slot);
        for (const auto* value : {"0", "1"})
            result.push_back ({"Rack", prefix + "Enabled", value, slot, utility,
                               {{prefix + "Utility Gain", "0.4"}}});
        if (slot != 1)
            for (const auto* value : {"0", "16"})
                result.push_back ({"Rack", prefix + "Type", value, slot, value[0] == '0' ? EffectType::Empty : utility});
    }
    for (const auto* field : {"Effects Bypass", "Effect Routing Type", "Effect Routing Feedback",
                              "Effect Modulation Mode", "Output to FX 1 Mixer Gain", "Output to FX 2 Mixer Gain",
                              "Output to Dry Mixer Gain", "Preset Level"})
    {
        const auto& fields = *globals.getArray();
        const auto entry = std::find_if (fields.begin(), fields.end(), [&] (const auto& item)
        {
            return item["id"].toString() == field;
        });
        if (entry == fields.end())
            throw std::runtime_error (std::string ("Missing field range: ") + field);
        Values context {{"Effect 1 Utility Gain", "0.4"}};
        const std::string_view id (field);
        if (id == "Effect Routing Type" || id == "Effect Routing Feedback")
        {
            context["Effect 7 Utility Gain"] = "0.6";
            context["Source 1 to FX 2 Mixer Gain"] = "0.5";
            context["Output to FX 2 Mixer Gain"] = "1";
            context["Effect Routing Feedback"] = "0.5";
        }
        if (id == "Output to FX 2 Mixer Gain" || id == "Output to Dry Mixer Gain")
        {
            const auto bus = id == "Output to Dry Mixer Gain" ? "Dry" : "FX 2";
            context["Source 1 to FX 1 Mixer Gain"] = "0";
            context[std::string ("Source 1 to ") + bus + " Mixer Gain"] = "1";
        }
        const auto values = tokens (static_cast<double> ((*entry)["rawMin"]), static_cast<double> ((*entry)["rawMax"]),
                                    static_cast<double> ((*entry)["step"]) != 0.0);
        if (id == "Effect Routing Feedback")
            for (const auto* mode : {"2", "3"})
            {
                context["Effect Routing Type"] = mode;
                for (const auto& value : values)
                    result.push_back ({std::string ("Rack feedback mode ") + mode, field, value, 1, utility, context});
            }
        else
            for (const auto& value : values)
                result.push_back ({"Rack", field, value, 1, utility, context});
    }
    result.push_back ({"Rack", "Effect 1 Type", "0", 1, EffectType::Empty});
    return result;
}
} // namespace differential
