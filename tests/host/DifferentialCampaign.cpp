#include "DifferentialCampaign.h"

#include <algorithm>
#include <array>
#include <exception>
#include <memory>
#include <unordered_map>
#include <utility>

namespace differential
{
namespace
{
DifferentialCase base (std::string id, CaseFamily family,
                       std::vector<std::string> fieldIds)
{
    return {std::move (id), family, CaseSource::PinkNoise, CaseEffect::None,
            MidiFixture::Velocity, std::move (fieldIds), {}, {}, {}};
}

std::vector<DifferentialCase> makeManifest()
{
    std::vector<DifferentialCase> cases;
    const auto addSource = [&] (std::string id, CaseSource source,
                                std::vector<std::string> fields,
                                std::vector<ParameterEdit> parameters = {},
                                std::vector<RouteEdit> routes = {})
    {
        auto item = base (std::move (id), CaseFamily::Sources, std::move (fields));
        item.source = source;
        item.parameters = std::move (parameters);
        item.routes = std::move (routes);
        cases.push_back (std::move (item));
    };
    addSource ("source-wavetable-digital", CaseSource::Wavetable,
               {"Source 1 Type", "Source 1 Wavetable Position"});
    addSource ("source-sampler-nylon-guitar", CaseSource::Sampler,
               {"Source 1 Type", "Source 1 Sampler Start Offset"});
    addSource ("source-noise-white", CaseSource::WhiteNoise,
               {"Source 1 Type", "Source 1 Noise Type"});
    addSource ("pink-noise-dry-strike", CaseSource::PinkNoise,
               {"Source 1 Type", "Source 1 Noise Type", "Source 1 Noise Width",
                "Amp Envelope Level"},
               {{"Source 1 Noise Width", "0"}},
               {{"Strike 1:0", "Amp Envelope:4", "0.5"}});
    addSource ("source-noise-crackle", CaseSource::CrackleNoise,
               {"Source 1 Type", "Source 1 Noise Type"});
    addSource ("source-granular-textures", CaseSource::Granular,
               {"Source 1 Type", "Source 1 Granular Position"});

    constexpr std::array<std::string_view, 15> filterNames {
        "lp12", "lp24", "bp", "notch", "hp12", "hp24", "comb",
        "sv-lp12", "sv-bp12", "sv-hp12", "sv-lp24", "sv-bp24",
        "sv-hp24", "saturation", "wavefolder"
    };
    for (std::size_t type = 0; type < filterNames.size(); ++type)
    {
        auto item = base ("filter-" + std::string (filterNames[type]),
                          CaseFamily::Filters,
                          {"Filter 1 Type", "Filter 1 Cutoff", "Filter 1 Resonance"});
        item.parameters = {
            {"Source 1 to Dry Mixer Gain", "0"},
            {"Source 1 to Filter 1 Mixer Gain", "1"},
            {"Input 1 to Dry Mixer Gain", "1"},
            {"Filter 1 Enabled", "1"},
            {"Filter 1 Type", std::to_string (type)},
            {"Filter 1 Cutoff", "0.55"},
            {"Filter 1 Resonance", "0.35"}
        };
        if (type == 6)
            item.parameters.insert (item.parameters.end(),
                {{"Filter 1 Comb Delay", "0.5"}, {"Filter 1 Comb Mix", "1"},
                 {"Filter 1 Comb Feedback", "0.35"}});
        if (type >= 13)
            item.parameters.insert (item.parameters.end(),
                {{"Filter 1 Drive", "0.5"},
                 {"Filter 1 Waveshaper Bias", "0.2"},
                 {"Filter 1 Waveshaper Level", "0.75"}});
        cases.push_back (std::move (item));
    }

    const auto routing = [&] (std::string id, std::vector<std::string> fields,
                              std::vector<ParameterEdit> parameters,
                              std::vector<RouteEdit> routes = {},
                              CaseEffect effect = CaseEffect::None)
    {
        auto item = base (std::move (id), CaseFamily::Routing, std::move (fields));
        item.parameters = std::move (parameters);
        item.routes = std::move (routes);
        item.effect = effect;
        cases.push_back (std::move (item));
    };
    routing ("routing-direct-dry", {"Source 1 to Dry Mixer Gain"},
             {{"Source 1 to Dry Mixer Gain", "1"}});
    routing ("routing-filter-1-dry",
             {"Source 1 to Filter 1 Mixer Gain", "Input 1 to Dry Mixer Gain"},
             {{"Source 1 to Dry Mixer Gain", "0"},
              {"Source 1 to Filter 1 Mixer Gain", "1"},
              {"Input 1 to Dry Mixer Gain", "1"}});
    routing ("routing-filter-2-dry",
             {"Source 1 to Filter 2 Mixer Gain", "Input 2 to Dry Mixer Gain"},
             {{"Source 1 to Dry Mixer Gain", "0"},
              {"Source 1 to Filter 2 Mixer Gain", "1"},
              {"Input 2 to Dry Mixer Gain", "1"}});
    routing ("routing-fx1-parallel", {"Source 1 to FX 1 Mixer Gain"},
             {{"Source 1 to Dry Mixer Gain", "0"},
              {"Source 1 to FX 1 Mixer Gain", "1"},
              {"Effect Routing Type", "1"}},
             {{"Amp Envelope:0", "Output Mixer Gain:0"}});
    routing ("routing-fx2-parallel", {"Source 1 to FX 2 Mixer Gain"},
             {{"Source 1 to Dry Mixer Gain", "0"},
              {"Source 1 to FX 2 Mixer Gain", "1"},
              {"Effect Routing Type", "1"}},
             {{"Amp Envelope:0", "Output Mixer Gain:1"}});
    routing ("routing-fx1-to-fx2-mixed",
             {"Source 1 to FX 1 Mixer Gain", "Effect Routing Type"},
             {{"Source 1 to Dry Mixer Gain", "0"},
              {"Source 1 to FX 1 Mixer Gain", "1"},
              {"Effect Routing Type", "0"}},
             {{"Amp Envelope:0", "Output Mixer Gain:1"}});

    const auto effect = [&] (std::string id, CaseEffect type,
                             std::vector<std::string> fields,
                             std::vector<ParameterEdit> parameters)
    {
        auto item = base (std::move (id), CaseFamily::Effects, std::move (fields));
        item.effect = type;
        item.parameters = {
            {"Source 1 to Dry Mixer Gain", "0"},
            {"Source 1 to FX 1 Mixer Gain", "1"},
            {"Effect Routing Type", "1"}
        };
        item.parameters.insert (item.parameters.end(),
                                parameters.begin(), parameters.end());
        item.routes = {{"Amp Envelope:0", "Output Mixer Gain:0"}};
        cases.push_back (std::move (item));
    };
    effect ("effect-bitcrusher", CaseEffect::Bitcrusher,
            {"Effect 1 Type", "Effect 1 Bitcrusher Drive"},
            {{"Effect 1 Bitcrusher Drive", "0.35"},
             {"Effect 1 Bitcrusher Crush", "0.45"},
             {"Effect 1 Bitcrusher Reduce", "0.4"}});
    effect ("effect-simple-distortion", CaseEffect::SimpleDistortion,
            {"Effect 1 Type", "Effect 1 Simple Distortion Drive"},
            {{"Effect 1 Simple Distortion Drive", "0.45"},
             {"Effect 1 Simple Distortion Fuzz", "0.6"}});
    effect ("effect-equalizer", CaseEffect::Equalizer,
            {"Effect 1 Type", "Effect 1 EQ Gain 2"},
            {{"Effect 1 EQ Frequency 2", "0.45"},
             {"Effect 1 EQ Gain 2", "0.5"},
             {"Effect 1 EQ Q 2", "0.3"}});
    effect ("effect-filter", CaseEffect::Filter,
            {"Effect 1 Type", "Effect 1 Filter Type"},
            {{"Effect 1 Filter Type", "6"},
             {"Effect 1 Filter Comb Delay", "0.4"},
             {"Effect 1 Filter Comb Mix", "1"},
             {"Effect 1 Filter Dry / Wet", "1"}});
    effect ("effect-utility-gain", CaseEffect::UtilityGain,
            {"Effect 1 Type", "Effect 1 Utility Gain"},
            {{"Effect 1 Utility Gain", "0.35"}});

    {
        auto item = base ("modulation-amp-envelope-output",
                          CaseFamily::Modulation,
                          {"Amp Envelope Level", "Amp Envelope Attack",
                           "Amp Envelope Release"});
        cases.push_back (std::move (item));
    }
    for (std::size_t macro = 1; macro <= 5; ++macro)
    {
        auto item = base ("modulation-macro-" + std::to_string (macro),
                          CaseFamily::Modulation,
                          {"Source 1 Coarse"});
        item.routes = {{"Macro:" + std::to_string (macro - 1), "Source 1:1", "0.25"}};
        PerformanceFixture performance;
        const std::array<float PerformanceFixture::*, 5> slots {
            &PerformanceFixture::macro1, &PerformanceFixture::macro2,
            &PerformanceFixture::macro3, &PerformanceFixture::macro4,
            &PerformanceFixture::macro5
        };
        performance.*slots[macro - 1] = 0.75F;
        item.performance = performance;
        cases.push_back (std::move (item));
    }

    {
        auto item = base ("mpe-strike-amp-envelope", CaseFamily::Mpe,
                          {"Amp Envelope Level"});
        item.routes = {{"Strike 1:0", "Amp Envelope:4", "0.5"}};
        cases.push_back (std::move (item));
    }
    {
        auto item = base ("mpe-glide-source-pitch", CaseFamily::Mpe,
                          {"Source 1 Coarse"});
        item.midi = MidiFixture::Glide;
        item.routes = {{"Glidetracking:0", "Source 1:1", "0.5"}};
        cases.push_back (std::move (item));
    }

    {
        auto item = base ("global-preset-level", CaseFamily::Global,
                          {"Preset Level"});
        item.parameters = {{"Preset Level", "0.5"}};
        cases.push_back (std::move (item));
    }
    {
        auto item = base ("global-master-level", CaseFamily::Global,
                          {"Master Level"});
        item.performance = PerformanceFixture {0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.5F};
        cases.push_back (std::move (item));
    }
    return cases;
}

bool hasProperty (const juce::DynamicObject& object, std::string_view name)
{
    return object.hasProperty (juce::String (name.data(), static_cast<int> (name.size())));
}

bool validCaseEvidence (const juce::var& value)
{
    const auto* object = value.getDynamicObject();
    if (object == nullptr)
        return false;
    for (const auto key : {"id", "family", "status", "fieldIds", "firstFailure"})
        if (! hasProperty (*object, key))
            return false;
    for (const auto key : {"preset", "assets", "midi", "audio", "engines",
                           "requested", "readback", "runs", "metrics"})
        if (! hasProperty (*object, key))
            return false;
    if (object->getProperty ("fieldIds").getArray() == nullptr
        || object->getProperty ("assets").getArray() == nullptr
        || object->getProperty ("midi").getArray() == nullptr
        || object->getProperty ("preset").getDynamicObject() == nullptr
        || object->getProperty ("metrics").getDynamicObject() == nullptr)
        return false;
    const auto status = object->getProperty ("status").toString().toStdString();
    if (status == "pass")
        return true;
    if (status != "mismatch" && status != "blocked")
        return false;
    const auto* failure = object->getProperty ("firstFailure").getDynamicObject();
    return failure != nullptr
        && hasProperty (*failure, "stage")
        && hasProperty (*failure, "message");
}
} // namespace

const std::vector<DifferentialCase>& differentialManifest()
{
    static const auto cases = makeManifest();
    return cases;
}

std::string_view familyName (CaseFamily family) noexcept
{
    switch (family)
    {
        case CaseFamily::Sources: return "sources";
        case CaseFamily::Filters: return "filters";
        case CaseFamily::Routing: return "routing";
        case CaseFamily::Effects: return "effects";
        case CaseFamily::Modulation: return "modulation";
        case CaseFamily::Mpe: return "mpe";
        case CaseFamily::Global: return "global";
    }
    return "unknown";
}

std::string_view statusName (CaseStatus status) noexcept
{
    switch (status)
    {
        case CaseStatus::Match: return "pass";
        case CaseStatus::Mismatch: return "mismatch";
        case CaseStatus::Blocked: return "blocked";
    }
    return "blocked";
}

std::string_view sourceName (CaseSource source) noexcept
{
    switch (source)
    {
        case CaseSource::Wavetable: return "wavetable";
        case CaseSource::Sampler: return "sampler";
        case CaseSource::WhiteNoise: return "white-noise";
        case CaseSource::PinkNoise: return "pink-noise";
        case CaseSource::CrackleNoise: return "crackle-noise";
        case CaseSource::Granular: return "granular";
    }
    return "unknown";
}

BatchResult executeBatch (const std::vector<DifferentialCase>& manifest,
                          const CaseExecutor& executor)
{
    BatchResult batch;
    batch.cases.reserve (manifest.size());
    for (const auto& definition : manifest)
    {
        CaseResult result;
        try
        {
            result = executor (definition);
        }
        catch (const std::exception& exception)
        {
            result = {CaseStatus::Blocked, "exception", exception.what(), {}};
        }
        catch (...)
        {
            result = {CaseStatus::Blocked, "exception",
                      "The case executor stopped with an unknown exception.", {}};
        }
        batch.cases.push_back ({definition, std::move (result)});
    }
    return batch;
}

juce::var campaignEvidence (const BatchResult& result)
{
    auto report = std::make_unique<juce::DynamicObject>();
    report->setProperty ("schema", "solstice.differential-campaign");
    report->setProperty ("schemaVersion", 1);
    report->setProperty ("caseCount", static_cast<int> (result.cases.size()));
    std::unordered_map<CaseStatus, int> counts {
        {CaseStatus::Match, 0}, {CaseStatus::Mismatch, 0}, {CaseStatus::Blocked, 0}
    };
    juce::Array<juce::var> cases;
    for (const auto& completed : result.cases)
    {
        ++counts[completed.result.status];
        auto evidence = std::make_unique<juce::DynamicObject>();
        evidence->setProperty ("id", juce::String (completed.definition.id));
        evidence->setProperty ("family",
            juce::String (familyName (completed.definition.family).data()));
        evidence->setProperty ("status",
            juce::String (statusName (completed.result.status).data()));
        juce::Array<juce::var> fields;
        for (const auto& field : completed.definition.fieldIds)
            fields.add (juce::String (field));
        evidence->setProperty ("fieldIds", fields);
        if (completed.result.status != CaseStatus::Match)
        {
            auto failure = std::make_unique<juce::DynamicObject>();
            failure->setProperty ("stage",
                juce::String (completed.result.firstFailureStage));
            failure->setProperty ("message",
                juce::String (completed.result.firstFailure));
            evidence->setProperty ("firstFailure", juce::var (failure.release()));
        }
        else
        {
            evidence->setProperty ("firstFailure", juce::var {});
        }
        if (const auto* details = completed.result.evidence.getDynamicObject())
            for (const auto& property : details->getProperties())
                if (! hasProperty (*evidence, property.name.toString().toStdString()))
                    evidence->setProperty (property.name, property.value);
        for (const auto key : {"preset", "audio", "engines", "requested",
                               "readback", "runs", "metrics"})
            if (! hasProperty (*evidence, key))
                evidence->setProperty (
                    key, juce::var (std::make_unique<juce::DynamicObject>().release()));
        for (const auto key : {"assets", "midi"})
            if (! hasProperty (*evidence, key))
                evidence->setProperty (key, juce::Array<juce::var> {});
        cases.add (juce::var (evidence.release()));
    }
    auto totals = std::make_unique<juce::DynamicObject>();
    totals->setProperty ("pass", counts[CaseStatus::Match]);
    totals->setProperty ("mismatch", counts[CaseStatus::Mismatch]);
    totals->setProperty ("blocked", counts[CaseStatus::Blocked]);
    report->setProperty ("statusCounts", juce::var (totals.release()));
    report->setProperty ("cases", cases);
    return juce::var (report.release());
}

bool validCampaignEvidence (const juce::var& evidence)
{
    const auto* report = evidence.getDynamicObject();
    if (report == nullptr
        || report->getProperty ("schema").toString() != "solstice.differential-campaign"
        || static_cast<int> (report->getProperty ("schemaVersion")) != 1)
        return false;
    const auto* cases = report->getProperty ("cases").getArray();
    if (cases == nullptr
        || static_cast<int> (cases->size())
            != static_cast<int> (report->getProperty ("caseCount")))
        return false;
    return std::all_of (cases->begin(), cases->end(), validCaseEvidence);
}
} // namespace differential
