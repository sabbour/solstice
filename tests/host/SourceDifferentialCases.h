#pragma once

#include "DifferentialCampaign.h"

#include <map>
#include <stdexcept>

namespace differential
{
// The runner owns the recipes. Load them on the test thread before the render.
// The frozen preset hashes reject changes to the original source sweep.
inline std::vector<DifferentialCase> sourceCases (const juce::File& root)
{
    const auto frozen = juce::JSON::parse (root.getChildFile (
        R"(test-data\equator2-2.0.11\evidence\equator2-source-differential.json)"));
    const auto* rows = frozen["cases"].getArray();
    if (! rows || rows->size() != 124)
        throw std::runtime_error ("The frozen source sweep needs 124 cases.");
    const std::map<std::string, std::string> names {
        {"51e4c29db49544c3970d13482978978b", "Digital"},
        {"e7ff4dda3cd04881a168687e9e7248a8", "Harmonic Back and Forth"},
        {"c8c04bbba8794d2ca6d16180b69f8206", "Artficial String Res"},
        {"cb273f52-b8b0-4a0b-af1f-beb53bfba576", "Nylon Guitar"},
        {"d2f5670e-0d83-4b11-a596-434aa19e6a73", "Analog Monster"},
        {"2c2f60ac-7f5c-43d6-8f61-01013ffa8ace", "OBXa - Big Unison Stack"},
        {"818b302d-dcb9-420d-a70f-1b5bc78559b5", "Granular - Textures"},
        {"f86d093c-8576-485c-96aa-f630d7afebb6", "Granular - Abstract"},
        {"8847392d-d27a-4625-8fa8-5f0a8e52e2e2", "Granular - Vocoder"}};
    std::vector<DifferentialCase> result;
    std::map<std::string, std::string> controls;
    for (const auto& row : *rows)
    {
        const auto label = row["case"].toString();
        const auto parts = juce::StringArray::fromTokens (label, "/", "");
        const auto group = parts[0].toStdString();
        const auto field = parts[1].toStdString();
        const auto value = parts[2].toStdString();
        DifferentialCase item;
        item.id = "source-matrix/" + label.toStdString();
        item.midi = MidiFixture::SourceSweep;
        auto& fixture = item.sourceFixture.emplace();
        fixture.uuid = row["presetUuid"].toString().toStdString();
        fixture.hash = row["presetSha256"].toString().toStdString();
        fixture.expectedSilence = row["status"].toString() == "expected-silence";
        if (group == "wavetable")
        {
            item.source = CaseSource::Wavetable;
            fixture.assetId = "51e4c29db49544c3970d13482978978b";
        }
        else if (group == "sampler")
        {
            item.source = CaseSource::Sampler;
            fixture.assetId = "cb273f52-b8b0-4a0b-af1f-beb53bfba576";
        }
        else if (group == "granular")
        {
            item.source = CaseSource::Granular;
            fixture.assetId = "818b302d-dcb9-420d-a70f-1b5bc78559b5";
        }
        else if (group == "noise")
        {
            if (field == "Noise Density" || (field == "Noise Type" && value == "2"))
                item.source = CaseSource::CrackleNoise;
            else if (field == "Noise Type" && value == "0")
                item.source = CaseSource::WhiteNoise;
        }
        else
            throw std::runtime_error ("Unknown source group: " + group);
        if (field == "asset")
            fixture.assetId = value;
        if (! fixture.assetId.empty())
            fixture.assetName = names.at (fixture.assetId);
        item.routes = {{"Strike 1:0", "Amp Envelope:4", "0.5"},
                       {"Amp Envelope:0", "Output Mixer Gain:2", "1"}};
        const auto set = [&] (std::string id, std::string token)
        {
            item.fieldIds.push_back (id);
            item.parameters.push_back ({std::move (id), std::move (token)});
        };
        if (field == "Wavetable Morph")
            set ("Source 1 Wavetable Position", "0.37");
        if (field == "Wavetable Detune" || field == "Wavetable Stereo Spread")
            set ("Source 1 Wavetable Unison", "0.5");
        if (field == "Solo")
        {
            set ("Source 2 Enabled", "1");
            set ("Source 2 to Dry Mixer Gain", "1");
        }
        if (field.rfind ("FM ", 0) == 0 || field.rfind ("Ring Mod ", 0) == 0)
        {
            set ("Source 2 Enabled", "1");
            set ("Source 2 Coarse", "0.25");
            set ("Source 6 Enabled", "1");
            if (field.rfind ("FM ", 0) == 0)
            {
                set ("FMEnabled", "1");
                if (field.rfind ("FM Modulator", 0) == 0)
                    set (std::string ("Source 1 FM Source Amount ") + field.back(), "0.5");
                else
                    set (std::string ("Source 1 FM Modulator ") + field.back(), "2");
            }
            else
            {
                set ("Ring Mod Enabled", "1");
                set ("Ring Mod to Filter 1 Mixer Gain", "0");
                set ("Ring Mod to Filter 2 Mixer Gain", "0");
                set ("Ring Mod to Dry Mixer Gain", "1");
                if (field == "Ring Mod Source")
                    set ("Source 1 Ring Mod Amount", "0.5");
                else
                    set ("Source 1 Ring Mod Source", "1");
            }
        }
        if (field == "Noise Density")
            set ("Source 1 Noise Type", "2");
        if (field == "Granular Note or Index")
            set ("Source 1 Granular Sampler Index", "0");
        if (field == "Granular Sampler Index")
            set ("Source 1 Granular Note or Index", "1");
        if (field == "Granular Update Grain Pitch")
            item.routes.push_back ({"Glidetracking:0", "Source 1:1", "1"});
        if (field != "baseline" && field != "asset")
            set ("Source 1 " + field, value);
        item.fieldIds.push_back ("Source 1 Type");
        item.fieldIds.push_back ("Source 1 to Dry Mixer Gain");
        const auto key = group + "/" + field;
        if (fixture.expectedSilence)
        {
            if (const auto control = controls.find (key); control != controls.end())
                item.controlCaseId = control->second;
        }
        else
        {
            const auto [control, first] = controls.emplace (key, item.id);
            if (! first)
                item.controlCaseId = control->second;
        }
        result.push_back (item);
    }
    const auto slots = juce::JSON::parse (root.getChildFile (
        R"(test-data\equator2-2.0.11\evidence\equator2-source-slots.json)"));
    const auto appendSlot = [&] (DifferentialCase item)
    {
        const auto hash = slots[juce::Identifier (juce::String (item.id))].toString();
        if (hash.length() != 64)
            throw std::runtime_error ("Missing frozen source hash for " + item.id);
        item.sourceFixture->hash = hash.toStdString();
        result.push_back (std::move (item));
    };
    const auto originalCount = result.size();
    for (std::size_t i = 0; i < originalCount; ++i)
    {
        const auto baseline = result[i];
        if (! juce::String (baseline.id).endsWith ("/baseline"))
            continue;
        for (int slot = 1; slot <= 6; ++slot)
        {
            auto item = baseline;
            const auto number = std::to_string (slot);
            const auto prefix = "Source " + number + " ";
            auto& fixture = *item.sourceFixture;
            fixture.slot = slot;
            item.fieldIds = {prefix + "Type", prefix + "to Dry Mixer Gain", prefix + "Enabled"};
            if (slot != 1)
            {
                item.id += "/slot-" + number;
                appendSlot (item);
            }
            if (item.source == CaseSource::Wavetable)
            {
                item.id = "source-matrix/wavetable/no-send/slot-" + number;
                item.parameters = {{prefix + "to Dry Mixer Gain", "0"}};
                item.sourceFixture->expectedSilence = true;
                appendSlot (std::move (item));
            }
        }
    }
    return result;
}
} // namespace differential
