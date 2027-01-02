#include "DifferentialArtifacts.h"
#include "DifferentialCampaign.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iomanip>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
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
            MidiFixture::Velocity, std::move (fieldIds), {}, {}, {}, {}};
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
        item.controlCaseId = "routing-direct-dry";
        cases.push_back (std::move (item));
    };
    addSource ("source-wavetable-digital", CaseSource::Wavetable,
               {"Source 1 Type", "Source 1 Wavetable Position"});
    cases.back().midi = MidiFixture::Bass;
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
        item.controlCaseId = "routing-filter-1-dry";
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
        if (item.id != "routing-direct-dry")
            item.controlCaseId = "routing-direct-dry";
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
        item.controlCaseId = "routing-fx1-parallel";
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
    {
        auto item = base ("modulation-amp-envelope-attack-slope",
                          CaseFamily::Modulation,
                          {"Amp Envelope Attack", "Amp Envelope Attack Slope"});
        item.parameters = {
            {"Amp Envelope Attack", "0.15"},
            {"Amp Envelope Attack Slope", "0.5"},
            {"Amp Envelope Decay", "0"}
        };
        item.controlCaseId = "modulation-amp-envelope-output";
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
        item.controlCaseId = "routing-direct-dry";
        cases.push_back (std::move (item));
    }

    {
        auto item = base ("mpe-strike-amp-envelope", CaseFamily::Mpe,
                          {"Amp Envelope Level"});
        item.routes = {{"Strike 1:0", "Amp Envelope:4", "0.5"}};
        item.controlCaseId = "routing-direct-dry";
        cases.push_back (std::move (item));
    }
    {
        auto item = base ("mpe-glide-source-pitch", CaseFamily::Mpe,
                          {"Source 1 Coarse"});
        item.midi = MidiFixture::Glide;
        item.routes = {{"Glidetracking:0", "Source 1:1", "0.5"}};
        item.controlCaseId = "routing-direct-dry";
        cases.push_back (std::move (item));
    }

    const auto closePair = [&] (
        std::string id, std::vector<std::string> fields,
        std::vector<ParameterEdit> parameters,
        std::vector<RouteEdit> routes, MidiFixture midi,
        std::optional<PerformanceFixture> performance = std::nullopt)
    {
        auto control = base (
            id + "-control", CaseFamily::Modulation, fields);
        control.source = CaseSource::Wavetable;
        control.midi = midi;
        control.parameters = parameters;
        control.routes = routes;
        if (performance)
            control.performance = PerformanceFixture {};
        else if (! control.routes.empty())
            control.routes.front().weight = "0";
        cases.push_back (control);

        auto active = base (
            id + "-active", CaseFamily::Modulation, std::move (fields));
        active.source = CaseSource::Wavetable;
        active.midi = midi;
        active.parameters = std::move (parameters);
        active.routes = std::move (routes);
        active.performance = performance;
        active.controlCaseId = control.id;
        cases.push_back (std::move (active));
    };
    closePair (
        "modulation-274-macro-amp-attack",
        {"Amp Envelope Attack"},
        {{"Amp Envelope Attack", "0"}},
        {{"Macro:0", "Amp Envelope:0"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    closePair (
        "modulation-274-press-math-level",
        {"Math 1 Source 1 Amount", "Source 1 Level"},
        {{"Source 1 Level", "0.25"}, {"Math 1 Mode", "0"},
         {"Math 1 Source 1 Amount", "0"}, {"Math 1 Source 2 Amount", "0"},
         {"Math 1 Scale Factor", "1"}},
        {{"Press 1:0", "Math 1:0"},
         {"Math 1:0", "Source 1:0"}},
        MidiFixture::Press);
    closePair (
        "modulation-274-slide-lfo-level",
        {"LFO 1 Level", "Source 1 Fine"},
        {{"LFO 1 Level", "0"}, {"LFO 1 Frequency", "0.1"},
         {"LFO 1 Wave Shape", "4"}, {"LFO 1 Polarity", "1"},
         {"LFO 1 Trigger", "1"}, {"LFO 1 BPM Sync Enabled", "0"},
         {"LFO 1 Fade", "0"}},
        {{"Slide 1:0", "LFO 1:1"},
         {"LFO 1:0", "Source 1:2"}},
        MidiFixture::Slide);
    closePair (
        "modulation-274-lfo-fine",
        {"Source 1 Fine"},
        {{"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.1"},
         {"LFO 1 Wave Shape", "4"}, {"LFO 1 Polarity", "1"},
         {"LFO 1 Trigger", "1"}, {"LFO 1 BPM Sync Enabled", "0"},
         {"LFO 1 Fade", "0"}},
        {{"LFO 1:0", "Source 1:2"}},
        MidiFixture::Velocity);
    closePair (
        "modulation-274-macro-lfo-level",
        {"LFO 2 Level", "Source 1 Fine"},
        {{"LFO 2 Level", "0"}, {"LFO 2 Frequency", "0.1"},
         {"LFO 2 Wave Shape", "4"}, {"LFO 2 Polarity", "1"},
         {"LFO 2 Trigger", "1"}, {"LFO 2 BPM Sync Enabled", "0"},
         {"LFO 2 Fade", "0"}},
        {{"Macro:4", "LFO 2:1"}, {"LFO 2:0", "Source 1:2"}},
        MidiFixture::Velocity, PerformanceFixture {0, 0, 0, 0, 1});
    closePair (
        "modulation-274-macro-amp-release",
        {"Amp Envelope Release"},
        {{"Amp Envelope Release", "1"}},
        {{"Macro:0", "Amp Envelope:3", "-0.75"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    closePair (
        "modulation-274-press-amp-attack",
        {"Amp Envelope Attack"},
        {{"Amp Envelope Attack", "0"}},
        {{"Press 1:0", "Amp Envelope:0", "0.25"}},
        MidiFixture::PressSoft);
    closePair (
        "modulation-274-macro-envelope-sustain",
        {"Envelope 4 Sustain", "Source 1 Level"},
        {{"Source 1 Level", "0"}, {"Envelope 4 Sustain", "0.25"},
         {"Envelope 4 Level", "1"}},
        {{"Macro:0", "Envelope 4:2"},
         {"Envelope 4:0", "Source 1:0"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    closePair (
        "modulation-274-macro-lfo-frequency",
        {"LFO 3 Frequency", "Source 1 Fine"},
        {{"LFO 3 Frequency", "0"}, {"LFO 3 Level", "1"},
         {"LFO 3 Wave Shape", "4"}, {"LFO 3 Polarity", "1"},
         {"LFO 3 Trigger", "1"}, {"LFO 3 BPM Sync Enabled", "0"},
         {"LFO 3 Fade", "0"}},
        {{"Macro:3", "LFO 3:0"},
         {"LFO 3:0", "Source 1:2"}},
        MidiFixture::Velocity, PerformanceFixture {0, 0, 0, 1, 0});
    closePair (
        "modulation-274-macro-source-level",
        {"Source 1 Level"},
        {{"Source 1 Level", "0.25"}},
        {{"Macro:3", "Source 1:0"}},
        MidiFixture::Velocity, PerformanceFixture {0, 0, 0, 1, 0});
    closePair (
        "modulation-274-macro-multi-level",
        {"Multi-mod 1 Level", "Source 1 Level"},
        {{"Source 1 Level", "0"}, {"Multi-mod 1 Level", "0.25"},
         {"Multi-mod 1 Frequency", "0.25"},
         {"Multi-mod 1 Mode", "2"},
         {"Multi-mod 1 Trigger Enabled", "1"}},
        {{"Macro:3", "Multi-mod 1:1"},
         {"Multi-mod 1:0", "Source 1:0"}},
        MidiFixture::Velocity, PerformanceFixture {0, 0, 0, 1, 0});

    closePair (
        "modulation-398-slot-chorus-width",
        {"Effect 1 Chorus Stereo Width"},
        {{"Source 1 to Dry Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
         {"Output to FX 1 Mixer Gain", "1"}, {"Output to FX 2 Mixer Gain", "0"},
         {"Output to Dry Mixer Gain", "0"}, {"Effect Routing Type", "1"},
         {"Effect 1 Chorus Depth", "0.25"}, {"Effect 1 Chorus Stereo Width", "0.25"},
         {"Effect 1 Chorus Dry / Wet", "1"}},
        {{"Macro:0", "Effect 1:15", "0.5"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    cases[cases.size() - 2].effect = cases.back().effect = CaseEffect::Chorus;

    closePair (
        "modulation-398-group-fm-zero",
        {"Source 2 Enabled", "Source 1 FM Source Amount 1"},
        {{"Source 2 Enabled", "1"}, {"Source 2 to Dry Mixer Gain", "0"},
         {"Source 1 FM Modulator 1", "2"}, {"Source 1 FM Source Amount 1", "0"}},
        {{"Macro:0", "Source 1:10", "0.5"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    closePair (
        "modulation-398-group-filter2-dry-gain",
        {"Input 2 to Dry Mixer Gain"},
        {{"Source 1 to Dry Mixer Gain", "0"},
         {"Source 1 to Filter 2 Mixer Gain", "1"},
         {"Input 2 to Dry Mixer Gain", "0.25"}},
        {{"Macro:0", "Filter 2 Mixer Gain:2", "0.5"}},
        MidiFixture::Velocity, PerformanceFixture {1, 0, 0, 0, 0});
    closePair (
        "modulation-398-group-math-quantise",
        {"Math 1 Quantise Resolution", "Source 1 Pan"},
        {{"Source 1 Pan", "0"}, {"Math 1 Mode", "2"},
         {"Math 1 Source 1 Amount", "0.35"},
         {"Math 1 Source 2 Amount", "0.5"},
         {"Math 1 Quantise Resolution", "0"},
         {"Math 1 Lag Amount", "0"}},
        {{"Macro:0", "Math 1:3", "0.5"},
         {"Press 1:0", "Math 1:0", "0.5"},
         {"Math 1:0", "Source 1:3", "0.8"}},
        MidiFixture::Press, PerformanceFixture {1, 0, 0, 0, 0});

    // One Equator2 pair for each #398 route group that has only native tests.
    const PerformanceFixture routeMacro {1, 0, 0, 0, 0};
    const auto routePair = [&] (
        std::string name, std::vector<std::string> fields,
        std::vector<ParameterEdit> parameters, std::vector<RouteEdit> routes,
        CaseSource source = CaseSource::Wavetable, CaseEffect effect = CaseEffect::None,
        bool macroGate = true)
    {
        // A macro-gated pair turns Macro 1 off in the control. Other pairs set the first route
        // weight to 0 in the control.
        closePair ("modulation-398-route-" + name, std::move (fields), std::move (parameters),
                   std::move (routes), MidiFixture::Velocity,
                   macroGate ? std::optional {routeMacro} : std::nullopt);
        for (auto* item : {&cases[cases.size() - 2], &cases.back()})
        {
            item->source = source;
            item->effect = effect;
        }
    };
    routePair ("envelope2-attack", {"Envelope 2 Attack", "Source 1 Level"},
               {{"Source 1 Level", "0"}, {"Envelope 2 Level", "1"},
                {"Envelope 2 Attack", "0.25"}},
               {{"Macro:0", "Envelope 2:0", "0.5"}, {"Envelope 2:0", "Source 1:0"}});
    routePair ("envelope3-release", {"Envelope 3 Release", "Source 1 Level"},
               {{"Source 1 Level", "0"}, {"Envelope 3 Level", "1"},
                {"Envelope 3 Release", "0.25"}},
               {{"Macro:0", "Envelope 3:3", "0.5"}, {"Envelope 3:0", "Source 1:0"}});
    routePair ("envelope5-level", {"Envelope 5 Level", "Source 1 Level"},
               {{"Source 1 Level", "0"}, {"Envelope 5 Level", "0.5"}},
               {{"Macro:0", "Envelope 5:4", "0.5"}, {"Envelope 5:0", "Source 1:0"}});
    routePair ("amp-pluck-level", {"Amp Envelope Pluck Off Level"},
               {{"Amp Envelope Repeat Type", "3"}, {"Amp Envelope Decay", "0"},
                {"Amp Envelope Sustain", "0.25"},
                {"Amp Envelope Pluck Off Level", "0.25"}},
               {{"Macro:0", "Amp Envelope:5", "0.5"}});
    routePair ("filter2-cutoff", {"Filter 2 Cutoff"},
               {{"Source 1 to Dry Mixer Gain", "0"}, {"Source 1 to Filter 2 Mixer Gain", "1"},
                {"Filter 2 Enabled", "1"}, {"Filter 2 Cutoff", "0.5"},
                {"Input 2 to Dry Mixer Gain", "1"}},
               {{"Macro:0", "Filter 2:0", "0.25"}});
    const std::vector<ParameterEdit> effectInput {
        {"Source 1 to Dry Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "1"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}, {"Effect Routing Type", "1"}};
    routePair ("slot-filter-cutoff", {"Effect 1 Type"}, effectInput,
               {{"Macro:0", "Effect 1:58", "-0.5"}}, CaseSource::Wavetable, CaseEffect::Filter);
    routePair ("slot-utility-pan", {"Effect 1 Type"}, effectInput,
               {{"Macro:0", "Effect 1:119", "0.5"}}, CaseSource::Wavetable,
               CaseEffect::UtilityGain);
    routePair ("slot-equalizer-gain", {"Effect 1 Type"}, effectInput,
               {{"Macro:0", "Effect 1:82", "0.5"}}, CaseSource::Wavetable,
               CaseEffect::Equalizer);
    routePair ("noise-width", {"Source 1 Noise Width"}, {{"Source 1 Noise Width", "0"}},
               {{"Macro:0", "Source 1:13", "0.5"}}, CaseSource::WhiteNoise);
    routePair ("ring-dry", {"Ring Mod to Dry Mixer Gain"},
               {{"Source 2 Enabled", "1"}, {"Source 1 to Dry Mixer Gain", "0"},
                {"Source 2 to Dry Mixer Gain", "0"}, {"Ring Mod Enabled", "1"},
                {"Source 1 Ring Mod Source", "1"}, {"Source 1 Ring Mod Amount", "1"},
                {"Ring Mod to Dry Mixer Gain", "0.25"}},
               {{"Macro:0", "Ring Modulator Mixer Gain:4", "0.5"}});
    routePair ("amp-wavetable-position", {"Source 1 Wavetable Position"},
               {{"Source 1 Wavetable Position", "0"}},
               {{"Amp Envelope:0", "Source 1:4", "0.5"},
                {"Amp Envelope:0", "Output Mixer Gain:2", "1"}}, CaseSource::Wavetable,
               CaseEffect::None, false);

    {
        const PerformanceFixture macro1 {1, 0, 0, 0, 0};
        const std::vector<ParameterEdit> settings {
            {"LFO 1 Fade", "0"}, {"LFO 1 Frequency", "0.1"},
            {"LFO 1 Level", "1"}, {"LFO 1 Wave Shape", "4"},
            {"LFO 1 Polarity", "1"}, {"LFO 1 Trigger", "1"},
            {"LFO 1 BPM Sync Enabled", "0"}, {"Source 1 Level", "0.25"}};
        const std::vector<RouteEdit> output {
            {"LFO 1:0", "Source 1:0", "0.5"}};
        auto control = base (
            "modulation-398-lfo-fade-control", CaseFamily::Modulation,
            {"LFO 1 Fade", "Source 1 Level"});
        control.source = CaseSource::Sine;
        control.parameters = settings;
        control.routes = output;
        cases.push_back (std::move (control));

        auto anchor = base (
            "modulation-398-lfo-fade-static", CaseFamily::Modulation,
            {"LFO 1 Fade", "Source 1 Level"});
        anchor.source = CaseSource::Sine;
        anchor.parameters = settings;
        anchor.parameters.front().value = "0.08";
        anchor.routes = output;
        anchor.controlCaseId = "modulation-398-lfo-fade-control";
        cases.push_back (std::move (anchor));

        auto active = base (
            "modulation-398-lfo-fade-active", CaseFamily::Modulation,
            {"LFO 1 Fade", "Source 1 Level"});
        active.source = CaseSource::Sine;
        active.parameters = settings;
        active.routes = output;
        active.routes.push_back ({"Macro:0", "LFO 1:2", "0.08"});
        active.performance = macro1;
        active.controlCaseId = "modulation-398-lfo-fade-control";
        cases.push_back (std::move (active));

        auto weightControl = base (
            "modulation-398-lfo-fade-weight-control", CaseFamily::Modulation,
            {"LFO 1 Fade", "Source 1 Level"});
        weightControl.source = CaseSource::Sine;
        weightControl.parameters = settings;
        weightControl.routes = output;
        weightControl.routes.push_back ({"Macro:0", "LFO 1:2", "1"});
        weightControl.performance = PerformanceFixture {0.08F, 0, 0, 0, 0};
        weightControl.controlCaseId = "modulation-398-lfo-fade-control";
        cases.push_back (std::move (weightControl));
    }

    {
        const auto attack = [&] (std::string id, std::vector<ParameterEdit> parameters,
                                 std::vector<RouteEdit> routes = {},
                                 std::optional<PerformanceFixture> performance = std::nullopt)
        {
            auto item = base (std::move (id), CaseFamily::Modulation, {"Amp Envelope Attack"});
            item.source = CaseSource::Sine;
            item.parameters = std::move (parameters);
            item.routes = std::move (routes);
            item.performance = performance;
            if (item.id != "modulation-583-attack-fixed")
                item.controlCaseId = "modulation-583-attack-fixed";
            cases.push_back (std::move (item));
        };
        attack ("modulation-583-attack-fixed", {{"Amp Envelope Attack", "0.0395"}});
        attack ("modulation-583-attack-macro", {{"Amp Envelope Attack", "0"}},
                {{"Macro:0", "Amp Envelope:0", "0.0395"}}, PerformanceFixture {1, 0, 0, 0, 0});
        attack ("modulation-583-attack-fixed-fx1-base",
                {{"Amp Envelope Attack", "0.0395"}, {"Output to FX 1 Mixer Gain", "0.5"}});
        attack ("modulation-583-attack-zero", {{"Amp Envelope Attack", "0"}});
    }

    {
        // Each envelope mode case uses the ADS-R case of its envelope as the control.
        // Each ADS-R case uses the default Amp Envelope as the control.
        const auto mode = [&] (std::string id, const std::string& prefix, int repeat,
                               std::vector<ParameterEdit> extra, std::string control)
        {
            auto item = base ("modulation-629-" + id, CaseFamily::Modulation,
                              {prefix + " Repeat Type"});
            item.source = CaseSource::Sine;
            item.parameters = {
                {prefix + " Attack", "0.04"}, {prefix + " Decay", "0.07"},
                {prefix + " Sustain", "0.55"}, {prefix + " Release", "0.075"},
                {prefix + " Repeat Type", std::to_string (repeat)}};
            if (prefix != "Amp Envelope")
            {
                item.parameters.push_back ({"Source 1 Level", "0"});
                item.parameters.push_back ({prefix + " Level", "1"});
                item.routes = {{prefix + ":0", "Source 1:0"}};
            }
            for (auto& edit : extra)
            {
                item.fieldIds.push_back (edit.id);
                item.parameters.push_back (std::move (edit));
            }
            item.controlCaseId = "modulation-629-" + control;
            cases.push_back (std::move (item));
        };
        auto defaults = base ("modulation-629-amp-default", CaseFamily::Modulation,
                              {"Amp Envelope Repeat Type"});
        defaults.source = CaseSource::Sine;
        cases.push_back (std::move (defaults));
        for (const auto& [name, prefix] : {std::pair {"amp", "Amp Envelope"},
                                           std::pair {"env2", "Envelope 2"}})
        {
            const std::string key = name;
            mode (key + "-ads-r", prefix, 0, {}, "amp-default");
            mode (key + "-adr", prefix, 1, {}, key + "-ads-r");
            mode (key + "-adadr", prefix, 2, {}, key + "-ads-r");
            mode (key + "-ads-pr", prefix, 3, {}, key + "-ads-r");
            mode (key + "-pluck-level-0", prefix, 3,
                  {{std::string (prefix) + " Pluck Off Level", "0"}}, key + "-ads-pr");
            mode (key + "-pluck-width-0.5", prefix, 3,
                  {{std::string (prefix) + " Pluck Off Width", "0.5"}}, key + "-ads-pr");
        }
    }

    {
        auto item = base ("global-preset-level", CaseFamily::Global,
                          {"Preset Level"});
        item.parameters = {{"Preset Level", "0.5"}};
        item.controlCaseId = "routing-direct-dry";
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

std::vector<DifferentialCase> makeMusicalManifest()
{
    const auto recipe = [] (
        std::string id, MidiFixture midi,
        std::vector<ParameterEdit> parameters, CaseEffect effect = CaseEffect::None,
        std::vector<RouteEdit> routes = {})
    {
        std::vector<std::string> fields;
        for (const auto& parameter : parameters)
            fields.push_back (parameter.id);
        auto item = base (
            std::move (id), CaseFamily::Sources, std::move (fields));
        item.source = CaseSource::Wavetable;
        item.effect = effect;
        item.midi = midi;
        item.parameters = std::move (parameters);
        item.routes = std::move (routes);
        return item;
    };
    return {
        recipe (
            "musical-sine-pluck", MidiFixture::MusicalPluck,
            {{"Amp Envelope Attack", "0"},
             {"Amp Envelope Decay", "0.08"},
             {"Amp Envelope Sustain", "0.08"},
             {"Amp Envelope Release", "0.12"}}),
        recipe (
            "musical-sine-bass", MidiFixture::MusicalBass,
            {{"Amp Envelope Attack", "0"},
             {"Amp Envelope Decay", "0.2"},
             {"Amp Envelope Sustain", "0.75"},
             {"Amp Envelope Release", "0.18"}}),
        recipe (
            "musical-sine-room-reverb-chord", MidiFixture::MusicalChord,
            {{"Source 1 to Dry Mixer Gain", "0"},
             {"Source 1 to FX 1 Mixer Gain", "1"},
             {"Effect Routing Type", "1"},
             {"Effect 1 Type", "8"},
             {"Effect 1 Room Reverb Delay", "0.15"},
             {"Effect 1 Room Reverb Size", "0.65"},
             {"Effect 1 Room Reverb Damping", "0.4"},
             {"Effect 1 Room Reverb Dry / Wet", "0.4"},
             {"Amp Envelope Attack", "0.02"},
             {"Amp Envelope Decay", "0.2"},
             {"Amp Envelope Sustain", "0.8"},
             {"Amp Envelope Release", "0.45"}},
            CaseEffect::RoomReverb,
            {{"Amp Envelope:0", "Output Mixer Gain:0", "1"}}),
        recipe (
            "musical-sine-pad", MidiFixture::MusicalPad,
            {{"Amp Envelope Attack", "0.35"},
             {"Amp Envelope Decay", "0.25"},
             {"Amp Envelope Sustain", "0.85"},
             {"Amp Envelope Release", "0.65"}})
    };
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
                           "requested", "readback", "runs", "metrics", "audioFiles"})
        if (! hasProperty (*object, key))
            return false;
    const auto* fields = object->getProperty ("fieldIds").getArray();
    if (fields == nullptr || fields->isEmpty())
        return false;
    std::set<juce::String> unique;
    for (const auto& field : *fields)
        if (! field.isString() || field.toString().isEmpty()
            || ! unique.insert (field.toString()).second)
            return false;
    if (object->getProperty ("assets").getArray() == nullptr
        || object->getProperty ("midi").getArray() == nullptr
        || object->getProperty ("preset").getDynamicObject() == nullptr
        || object->getProperty ("metrics").getDynamicObject() == nullptr
        || object->getProperty ("audioFiles").getDynamicObject() == nullptr)
        return false;
    const auto* audioFiles = object->getProperty ("audioFiles").getDynamicObject();
    if (audioFiles == nullptr
        || audioFiles->getProperty ("equator2").getArray() == nullptr
        || audioFiles->getProperty ("solstice").getArray() == nullptr)
        return false;
    const auto status = object->getProperty ("status").toString().toStdString();
    if (status == "silence-pass" || status == "metric-pass" || status == "audible-pass")
        return true;
    if (status != "mismatch" && status != "blocked")
        return false;
    const auto* failure = object->getProperty ("firstFailure").getDynamicObject();
    return failure != nullptr
        && hasProperty (*failure, "stage")
        && hasProperty (*failure, "message");
}

std::string inputFingerprint (const std::string& text)
{
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto byte : text)
    {
        hash ^= static_cast<unsigned char> (byte);
        hash *= 1099511628211ULL;
    }
    std::ostringstream output;
    output << std::hex << std::setfill ('0') << std::setw (16) << hash;
    return output.str();
}

std::string definitionText (const DifferentialCase& definition)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("id", juce::String (definition.id));
    object->setProperty ("family", juce::String (familyName (definition.family).data()));
    object->setProperty ("source", juce::String (sourceName (definition.source).data()));
    object->setProperty ("effect", static_cast<int> (definition.effect));
    object->setProperty ("midi", static_cast<int> (definition.midi));
    object->setProperty ("controlCaseId", juce::String (definition.controlCaseId));
    juce::Array<juce::var> fields, parameters, routes;
    for (const auto& field : definition.fieldIds)
        fields.add (juce::String (field));
    for (const auto& parameter : definition.parameters)
        parameters.add (juce::String (parameter.id + "=" + parameter.value));
    for (const auto& route : definition.routes)
        routes.add (juce::String (
            route.source + "->" + route.destination + "=" + route.weight));
    object->setProperty ("fields", fields);
    object->setProperty ("parameters", parameters);
    object->setProperty ("routes", routes);
    if (definition.performance)
    {
        juce::Array<juce::var> performance {
            definition.performance->macro1, definition.performance->macro2,
            definition.performance->macro3, definition.performance->macro4,
            definition.performance->macro5, definition.performance->master};
        object->setProperty ("performance", performance);
    }
    if (definition.sourceFixture)
    {
        auto fixture = std::make_unique<juce::DynamicObject>();
        fixture->setProperty ("slot", definition.sourceFixture->slot);
        fixture->setProperty ("assetId", juce::String (definition.sourceFixture->assetId));
        fixture->setProperty ("assetName", juce::String (definition.sourceFixture->assetName));
        fixture->setProperty ("uuid", juce::String (definition.sourceFixture->uuid));
        fixture->setProperty ("hash", juce::String (definition.sourceFixture->hash));
        fixture->setProperty ("expectedSilence", definition.sourceFixture->expectedSilence);
        object->setProperty ("sourceFixture", juce::var (fixture.release()));
    }
    return juce::JSON::toString (juce::var (object.release())).toStdString();
}

juce::var valueEvidence (const Value& value)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("value", value.value);
    object->setProperty ("minimumTolerance", value.minimumTolerance);
    return juce::var (object.release());
}

juce::var featuresEvidence (const Features& features)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("silent", features.silent);
    object->setProperty ("fingerprint", juce::String (std::to_string (features.fingerprint)));
    object->setProperty ("peak", features.peak);
    auto paired = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, value] : features.paired)
        paired->setProperty (juce::String (name), valueEvidence (value));
    object->setProperty ("paired", juce::var (paired.release()));
    auto windows = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, values] : features.windows)
    {
        juce::Array<juce::var> items;
        for (const auto& value : values)
            items.add (valueEvidence (value));
        windows->setProperty (juce::String (name), items);
    }
    object->setProperty ("windows", juce::var (windows.release()));
    return juce::var (object.release());
}

juce::var measurementEvidence (const CaseMeasurement& measurement)
{
    auto object = std::make_unique<juce::DynamicObject>();
    juce::Array<juce::var> equator2, solstice;
    for (const auto& features : measurement.equator2)
        equator2.add (featuresEvidence (features));
    for (const auto& features : measurement.solstice)
        solstice.add (featuresEvidence (features));
    object->setProperty ("equator2", equator2);
    object->setProperty ("solstice", solstice);
    object->setProperty ("exactSolsticeRepeats", measurement.exactSolsticeRepeats);
    object->setProperty ("stochastic", measurement.stochastic);
    object->setProperty (
        "independentStochasticRepeats", measurement.independentStochasticRepeats);
    return juce::var (object.release());
}

juce::var resultEvidence (const CaseResult& result)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("status", juce::String (statusName (result.status).data()));
    object->setProperty ("firstFailureStage", juce::String (result.firstFailureStage));
    object->setProperty ("firstFailure", juce::String (result.firstFailure));
    object->setProperty ("evidence", result.evidence);
    object->setProperty (
        "measurement", result.measurement ? measurementEvidence (*result.measurement)
                                          : juce::var {});
    return juce::var (object.release());
}

juce::var judgementInput (
    const juce::var& payload, std::string_view sourceFingerprint,
    const juce::var& provenance)
{
    auto body = std::make_unique<juce::DynamicObject>();
    body->setProperty ("sourceFingerprint",
        juce::String (sourceFingerprint.data(), static_cast<int> (sourceFingerprint.size())));
    body->setProperty ("provenance", provenance);
    body->setProperty ("input", payload);
    const auto text = juce::JSON::toString (juce::var (body.release())).toStdString();
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("schema", "solstice.differential-judgement-input");
    object->setProperty ("schemaVersion", 1);
    object->setProperty ("payload", juce::String (text));
    object->setProperty ("fingerprint", juce::String (inputFingerprint (text)));
    return juce::var (object.release());
}

bool objectPayload (
    const juce::var& input, std::string_view sourceFingerprint,
    juce::var& payload, juce::var& provenance, std::string& error)
{
    const auto* object = input.getDynamicObject();
    if (object == nullptr
        || object->getProperty ("schema").toString()
            != "solstice.differential-judgement-input"
        || static_cast<int> (object->getProperty ("schemaVersion")) != 1)
    {
        error = "The judgement input schema is invalid.";
        return false;
    }
    const auto text = object->getProperty ("payload").toString().toStdString();
    if (text.empty()
        || object->getProperty ("fingerprint").toString().toStdString()
            != inputFingerprint (text))
    {
        error = "The judgement input fingerprint is invalid.";
        return false;
    }
    const auto body = juce::JSON::parse (juce::String (text));
    const auto* bodyObject = body.getDynamicObject();
    if (bodyObject == nullptr)
    {
        error = "The judgement input payload is malformed.";
        return false;
    }
    if (bodyObject->getProperty ("sourceFingerprint").toString().toStdString()
        != sourceFingerprint)
    {
        error = "The judgement input source fingerprint is wrong.";
        return false;
    }
    payload = bodyObject->getProperty ("input");
    provenance = bodyObject->getProperty ("provenance");
    if (! payload.isObject() || ! provenance.isObject())
    {
        error = "The judgement input or provenance is missing.";
        return false;
    }
    return true;
}

bool finiteNumber (const juce::var& value)
{
    return (value.isInt() || value.isDouble() || value.isInt64())
        && std::isfinite (static_cast<double> (value));
}

bool integerNumber (const juce::var& value)
{
    return value.isInt() || value.isInt64();
}

bool loadValue (const juce::var& input, Value& value)
{
    const auto* object = input.getDynamicObject();
    if (object == nullptr
        || ! finiteNumber (object->getProperty ("value"))
        || ! finiteNumber (object->getProperty ("minimumTolerance")))
        return false;
    value.value = static_cast<double> (object->getProperty ("value"));
    value.minimumTolerance =
        static_cast<double> (object->getProperty ("minimumTolerance"));
    return value.minimumTolerance >= 0.0;
}

bool loadFeatures (const juce::var& input, Features& features)
{
    const auto* object = input.getDynamicObject();
    if (object == nullptr || ! object->getProperty ("silent").isBool()
        || ! finiteNumber (object->getProperty ("peak")))
        return false;
    const auto fingerprint = object->getProperty ("fingerprint").toString().toStdString();
    std::size_t consumed = 0;
    try
    {
        features.fingerprint = std::stoull (fingerprint, &consumed);
    }
    catch (...)
    {
        return false;
    }
    if (consumed != fingerprint.size() || features.fingerprint == 0)
        return false;
    features.silent = static_cast<bool> (object->getProperty ("silent"));
    features.peak = static_cast<double> (object->getProperty ("peak"));
    if (features.peak < 0.0)
        return false;
    const auto* paired = object->getProperty ("paired").getDynamicObject();
    const auto* windows = object->getProperty ("windows").getDynamicObject();
    if (paired == nullptr || windows == nullptr)
        return false;
    for (const auto& property : paired->getProperties())
    {
        Value value;
        if (property.name.toString().isEmpty() || ! loadValue (property.value, value))
            return false;
        features.paired[property.name.toString().toStdString()] = value;
    }
    for (const auto& property : windows->getProperties())
    {
        const auto* items = property.value.getArray();
        if (property.name.toString().isEmpty() || items == nullptr || items->isEmpty())
            return false;
        std::vector<Value> values;
        for (const auto& item : *items)
        {
            Value value;
            if (! loadValue (item, value))
                return false;
            values.push_back (value);
        }
        features.windows[property.name.toString().toStdString()] = std::move (values);
    }
    return features.silent ? features.paired.empty() && features.windows.empty()
                           : ! features.paired.empty() || ! features.windows.empty();
}

bool loadMeasurement (const juce::var& input, CaseMeasurement& measurement)
{
    const auto* object = input.getDynamicObject();
    if (object == nullptr)
        return false;
    const auto* equator2 = object->getProperty ("equator2").getArray();
    const auto* solstice = object->getProperty ("solstice").getArray();
    if (equator2 == nullptr || solstice == nullptr
        || ! object->getProperty ("exactSolsticeRepeats").isBool()
        || ! object->getProperty ("stochastic").isBool()
        || ! object->getProperty ("independentStochasticRepeats").isBool()
        || equator2->isEmpty() || solstice->isEmpty()
        || equator2->size() != solstice->size())
        return false;
    measurement.exactSolsticeRepeats =
        static_cast<bool> (object->getProperty ("exactSolsticeRepeats"));
    measurement.stochastic = static_cast<bool> (object->getProperty ("stochastic"));
    measurement.independentStochasticRepeats =
        static_cast<bool> (object->getProperty ("independentStochasticRepeats"));
    for (const auto& item : *equator2)
    {
        Features features;
        if (! loadFeatures (item, features))
            return false;
        measurement.equator2.push_back (std::move (features));
    }
    for (const auto& item : *solstice)
    {
        Features features;
        if (! loadFeatures (item, features))
            return false;
        measurement.solstice.push_back (std::move (features));
    }
    return true;
}

bool loadResult (const juce::var& input, CaseResult& result)
{
    const auto* object = input.getDynamicObject();
    if (object == nullptr || ! object->getProperty ("status").isString()
        || ! object->getProperty ("firstFailureStage").isString()
        || ! object->getProperty ("firstFailure").isString()
        || ! object->getProperty ("evidence").isObject())
        return false;
    constexpr std::array statuses {
        CaseStatus::SilencePass, CaseStatus::MetricPass, CaseStatus::AudiblePass,
        CaseStatus::Mismatch, CaseStatus::Blocked
    };
    const auto status = object->getProperty ("status").toString().toStdString();
    const auto found = std::find_if (
        statuses.begin(), statuses.end(),
        [&] (const auto candidate) { return statusName (candidate) == status; });
    if (found == statuses.end())
        return false;
    result.status = *found;
    result.firstFailureStage =
        object->getProperty ("firstFailureStage").toString().toStdString();
    result.firstFailure =
        object->getProperty ("firstFailure").toString().toStdString();
    result.evidence = object->getProperty ("evidence");
    const auto& measurement = object->getProperty ("measurement");
    if (measurement.isVoid())
        return true;
    result.measurement = CaseMeasurement {};
    return loadMeasurement (measurement, *result.measurement);
}
} // namespace

const std::vector<DifferentialCase>& differentialManifest()
{
    static const auto cases = makeManifest();
    return cases;
}

const std::vector<DifferentialCase>& musicalManifest()
{
    static const auto cases = makeMusicalManifest();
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
        case CaseStatus::SilencePass: return "silence-pass";
        case CaseStatus::MetricPass: return "metric-pass";
        case CaseStatus::AudiblePass: return "audible-pass";
        case CaseStatus::Mismatch: return "mismatch";
        case CaseStatus::Blocked: return "blocked";
    }
    return "blocked";
}

std::string_view sourceName (CaseSource source) noexcept
{
    switch (source)
    {
        case CaseSource::Sine: return "sine";
        case CaseSource::Wavetable: return "wavetable";
        case CaseSource::Sampler: return "sampler";
        case CaseSource::WhiteNoise: return "white-noise";
        case CaseSource::PinkNoise: return "pink-noise";
        case CaseSource::CrackleNoise: return "crackle-noise";
        case CaseSource::Granular: return "granular";
    }
    return "unknown";
}

std::string manifestFingerprint (const std::vector<DifferentialCase>& manifest)
{
    std::string text = definitionText (anchorCase());
    for (const auto& definition : manifest)
        text += "\n" + definitionText (definition);
    return inputFingerprint (text);
}

const DifferentialCase& anchorCase()
{
    static const DifferentialCase anchor {
        "anchor-wavetable-default", CaseFamily::Sources, CaseSource::Wavetable,
        CaseEffect::None, MidiFixture::Velocity, {"Source 1 Type"}, {}, {}, {}, {}
    };
    return anchor;
}

bool stochasticSource (CaseSource source) noexcept
{
    return source != CaseSource::Sine
        && source != CaseSource::Wavetable && source != CaseSource::Sampler;
}

std::vector<solstice::host::MidiRenderEvent> fixedMidi (MidiFixture fixture)
{
    std::vector<solstice::host::MidiRenderEvent> events;
    const auto setup = juce::MPEMessages::setLowerZone (mpeMemberChannels, mpeMemberBend, mpeMasterBend);
    for (const auto message : setup)
        events.push_back ({mpeSetupFrame + static_cast<std::size_t> (message.samplePosition),
                           message.getMessage()});
    const auto add = [&] (std::size_t frame, juce::MidiMessage message)
    {
        events.push_back ({preRollFrames + frame, std::move (message)});
    };
    if (fixture == MidiFixture::MusicalPluck)
    {
        add (1024, juce::MidiMessage::noteOn (2, 60, juce::uint8 (112)));
        add (32768, juce::MidiMessage::noteOff (2, 60, juce::uint8 (64)));
        add (40960, juce::MidiMessage::noteOn (2, 67, juce::uint8 (96)));
        add (53248, juce::MidiMessage::noteOff (2, 67, juce::uint8 (64)));
        add (61440, juce::MidiMessage::noteOn (2, 72, juce::uint8 (80)));
        add (81920, juce::MidiMessage::noteOff (2, 72, juce::uint8 (64)));
        return events;
    }
    if (fixture == MidiFixture::MusicalBass)
    {
        add (1024, juce::MidiMessage::noteOn (2, 36, juce::uint8 (112)));
        add (40960, juce::MidiMessage::noteOff (2, 36, juce::uint8 (64)));
        add (49152, juce::MidiMessage::noteOn (2, 43, juce::uint8 (104)));
        add (73728, juce::MidiMessage::noteOff (2, 43, juce::uint8 (64)));
        return events;
    }
    if (fixture == MidiFixture::MusicalChord
        || fixture == MidiFixture::MusicalPad)
    {
        const std::array<int, 3> notes = fixture == MidiFixture::MusicalChord
            ? std::array {60, 64, 67} : std::array {55, 60, 64};
        const auto release = fixture == MidiFixture::MusicalChord
            ? std::size_t {65536} : std::size_t {81920};
        for (const auto value : notes)
            add (1024, juce::MidiMessage::noteOn (2, value, juce::uint8 (88)));
        for (const auto value : notes)
            add (release, juce::MidiMessage::noteOff (2, value, juce::uint8 (64)));
        return events;
    }
    const bool grainPitch = fixture == MidiFixture::GrainPitch;
    const auto note = fixture == MidiFixture::Bass ? 36
        : (fixture == MidiFixture::SourceSweep || grainPitch) ? 62 : 60;
    if (fixture == MidiFixture::Press)
        add (512, juce::MidiMessage::channelPressureChange (2, 120));
    if (fixture == MidiFixture::PressSoft)
        add (512, juce::MidiMessage::channelPressureChange (2, 32));
    add (1024,
         juce::MidiMessage::noteOn (2, note, juce::uint8 (48)));
    if (fixture == MidiFixture::Glide)
        add (4096, juce::MidiMessage::pitchWheel (2, 12288));
    if (grainPitch)
        add (4096, juce::MidiMessage::pitchWheel (2, 10240));
    if (fixture == MidiFixture::SourceSweep)
        add (12288, juce::MidiMessage::pitchWheel (2, 9216));
    if (fixture == MidiFixture::Slide)
        add (4096, juce::MidiMessage::controllerEvent (2, 74, 127));
    if (fixture == MidiFixture::Press)
        add (4096, juce::MidiMessage::channelPressureChange (2, 120));
    if (fixture == MidiFixture::PressSoft)
        add (4096, juce::MidiMessage::channelPressureChange (2, 32));
    add (24576, juce::MidiMessage::noteOff (2, note, juce::uint8 (64)));
    if (fixture == MidiFixture::SourceSweep || grainPitch)
        add (32768, juce::MidiMessage::pitchWheel (2, 8192));
    add (50176, juce::MidiMessage::noteOn (2, note, juce::uint8 (112)));
    if (fixture == MidiFixture::Glide)
        add (53248, juce::MidiMessage::pitchWheel (2, 4096));
    if (grainPitch)
        add (53248, juce::MidiMessage::pitchWheel (2, 10240));
    add (73728, juce::MidiMessage::noteOff (2, note, juce::uint8 (64)));
    return events;
}

bool exactRepeats (const std::vector<solstice::host::RenderResult>& renders)
{
    if (renders.size() < 2)
        return false;
    const auto& first = renders.front();
    const auto& samples = first.interleavedSamples;
    if (first.channels == 0 || samples.empty() || samples.size() % first.channels != 0
        || samples.size() / first.channels != first.frames)
        return false;
    return std::all_of (renders.begin(), renders.end(), [&] (const auto& render)
    {
        return render.ok() && render.sampleRate == first.sampleRate && render.frames == first.frames
            && render.channels == first.channels && render.interleavedSamples.size() == samples.size()
            && std::memcmp (render.interleavedSamples.data(), samples.data(),
                            samples.size() * sizeof (float)) == 0;
    });
}

Judgement judgeCase (const CaseMeasurement& measurement,
                     const History& equator2History,
                     const History& solsticeHistory)
{
    const auto& equator2 = measurement.equator2;
    const auto& solstice = measurement.solstice;
    if (equator2.size() < 2 || equator2.size() != solstice.size())
        return {CaseStatus::Blocked, "repeat-policy",
                "Both engines need the same repeat count of two or more.", {}};
    if (! measurement.independentStochasticRepeats && ! measurement.exactSolsticeRepeats)
        return {CaseStatus::Mismatch, "determinism",
                "Solstice repeats are not sample-equal.", {}};
    if (measurement.independentStochasticRepeats)
    {
        const auto distinct = [] (const std::vector<Features>& renders)
        {
            std::set<std::uint64_t> fingerprints;
            for (const auto& render : renders)
                if (! fingerprints.insert (render.fingerprint).second)
                    return false;
            return fingerprints.size() >= 2;
        };
        if (! distinct (equator2) || ! distinct (solstice))
            return {CaseStatus::Blocked, "statistical-independence",
                    "Stochastic repeats must have distinct independent render fingerprints.", {}};
    }
    const auto silentCount = [] (const std::vector<Features>& renders)
    {
        return static_cast<std::size_t> (std::count_if (renders.begin(), renders.end(),
            [] (const Features& render) { return render.silent; }));
    };
    const auto equator2Silent = silentCount (equator2);
    const auto solsticeSilent = silentCount (solstice);
    if ((equator2Silent != 0 && equator2Silent != equator2.size())
        || (solsticeSilent != 0 && solsticeSilent != solstice.size()))
        return {CaseStatus::Blocked, "repeat-silence",
                "Repeats disagree about silence.", {}};
    if (equator2Silent != 0 && solsticeSilent != 0)
        return {CaseStatus::SilencePass, {}, {}, {}};
    if (equator2Silent != 0 || solsticeSilent != 0)
        return {CaseStatus::Mismatch, "silence",
                equator2Silent != 0 ? "Equator2 is silent and Solstice is audible."
                                    : "Solstice is silent and Equator2 is audible.", {}};
    Judgement judgement {CaseStatus::MetricPass, {}, {},
                         compareRenders (equator2, solstice, equator2History,
                                         solsticeHistory, measurement.stochastic,
                                         measurement.independentStochasticRepeats)};
    if (judgement.metrics.empty())
        return {CaseStatus::Blocked, "measurement", "No comparable metrics.", {}};
    for (const auto& metric : judgement.metrics)
        if (! metric.matches())
        {
            judgement.status = CaseStatus::Mismatch;
            judgement.stage = "metric";
            judgement.message = metric.name;
            break;
        }
    return judgement;
}

std::optional<MetricResult> audibleChange (const CaseMeasurement& measurement,
                                           const CaseMeasurement& control,
                                           const History& equator2History,
                                           bool allowSilentControl)
{
    const auto audible = [] (const Features& feature) { return ! feature.silent; };
    if (control.equator2.empty() || measurement.equator2.empty()
        || ! std::all_of (measurement.equator2.begin(), measurement.equator2.end(), audible))
        return std::nullopt;
    if (std::none_of (control.equator2.begin(), control.equator2.end(), audible))
    {
        if (! allowSilentControl)
            return std::nullopt;
        return MetricResult {"audibleSignal", false, 1.0, 0.0};
    }
    if (! std::all_of (control.equator2.begin(), control.equator2.end(), audible))
        return std::nullopt;
    // Both sides are Equator2 renders, so the load history counts once.
    const auto metrics = compareRenders (measurement.equator2, control.equator2,
                                         equator2History, {},
                                         measurement.stochastic || control.stochastic,
                                         measurement.independentStochasticRepeats
                                             && control.independentStochasticRepeats);
    for (const auto& metric : metrics)
        if (! metric.matches())
            return metric;
    return std::nullopt;
}

namespace
{
CaseResult runCase (const DifferentialCase& definition, const CaseExecutor& executor)
{
    try
    {
        return executor (definition);
    }
    catch (const std::exception& exception)
    {
        return {CaseStatus::Blocked, "exception", exception.what(), {}, {}};
    }
    catch (...)
    {
        return {CaseStatus::Blocked, "exception",
                "The case executor stopped with an unknown exception.", {}, {}};
    }
}

juce::DynamicObject& evidenceObject (CaseResult& result)
{
    if (result.evidence.getDynamicObject() == nullptr)
        result.evidence = juce::var (std::make_unique<juce::DynamicObject>().release());
    return *result.evidence.getDynamicObject();
}

juce::var metricEvidence (const std::vector<MetricResult>& metrics)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& metric : metrics)
        object->setProperty (juce::String (metric.name), scalarEvidence (metric));
    return juce::var (object.release());
}

juce::var historyEvidence (const History& history)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, spread] : history)
        object->setProperty (juce::String (name), spread);
    return juce::var (object.release());
}

bool endToEndCloseMetric (const MetricResult& metric)
{
    if (metric.matches())
        return true;
    if (metric.name == "onsetFrame")
        return metric.difference() <= 2048.0;
    if (metric.name == "sideToMidDb")
        return metric.difference() <= 3.0;
    if (metric.name == "softLevelDb")
        return metric.difference() <= 1.5;
    return false;
}

bool endToEndCloseJudgement (const Judgement& judgement)
{
    if (judgement.status != CaseStatus::Mismatch)
        return judgement.status == CaseStatus::MetricPass
            || judgement.status == CaseStatus::SilencePass
            || judgement.status == CaseStatus::AudiblePass;
    std::size_t failures = 0;
    for (const auto& metric : judgement.metrics)
        if (! metric.matches())
            ++failures;
    return failures > 0 && failures <= 2
        && std::all_of (
            judgement.metrics.begin(), judgement.metrics.end(), endToEndCloseMetric);
}

bool sourceCloseMetric (const MetricResult& metric)
{
    if (metric.matches())
        return true;
    if (metric.name == "onsetFrame")
        return metric.difference() <= 2048.0;
    if (metric.name.size() >= 2
        && metric.name.compare (metric.name.size() - 2, 2, "Db") == 0)
        return metric.difference() <= 4.0;
    return false;
}

bool sourceCloseJudgement (const Judgement& judgement)
{
    if (judgement.status == CaseStatus::Mismatch && judgement.metrics.empty())
        return false;
    return judgement.status != CaseStatus::Blocked
        && std::all_of (
            judgement.metrics.begin(), judgement.metrics.end(), sourceCloseMetric);
}

void applySourceSilencePolicy (Judgement& judgement, const DifferentialCase& definition,
                               const CaseMeasurement& measurement)
{
    if (! definition.sourceFixture)
        return;
    const auto allSilent = [] (const std::vector<Features>& renders)
    {
        return ! renders.empty() && std::all_of (renders.begin(), renders.end(),
            [] (const Features& render) { return render.silent; });
    };
    const auto referenceSilent = allSilent (measurement.equator2);
    const auto nativeSilent = allSilent (measurement.solstice);
    if (referenceSilent && nativeSilent && ! definition.sourceFixture->expectedSilence)
    {
        judgement.status = CaseStatus::Mismatch;
        judgement.stage = "silence";
        judgement.message = "The source matrix reference is unexpectedly silent.";
    }
    else if (definition.sourceFixture->expectedSilence && ! referenceSilent && ! nativeSilent
             && judgement.status != CaseStatus::Blocked)
    {
        judgement.status = CaseStatus::Mismatch;
        judgement.stage = "silence";
        judgement.message = "The source matrix expected silence but both engines are audible.";
    }
}

bool sourceCloseCampaign (const BatchResult& batch)
{
    return ! batch.cases.empty()
        && std::all_of (
            batch.cases.begin(), batch.cases.end(),
            [] (const CompletedCase& item)
            {
                return item.definition.family == CaseFamily::Sources;
            });
}

bool routingFilterCloseCampaign (const BatchResult& batch)
{
    if (batch.cases.size() != 15 && batch.cases.size() != 6)
        return false;
    const auto family = batch.cases.front().definition.family;
    return (batch.cases.size() == 15 && family == CaseFamily::Filters
            || batch.cases.size() == 6 && family == CaseFamily::Routing)
        && std::all_of (
            batch.cases.begin(), batch.cases.end(),
            [family] (const CompletedCase& item)
            {
                return item.definition.family == family;
            });
}

struct PhaserAudibleDirection
{
    double reference = 0.0;
    double solstice = 0.0;
    double referenceResidualRms = 0.0;
    double solsticeResidualRms = 0.0;
};

double alignedRms (const solstice::host::RenderResult& render, int latency) noexcept
{
    if (! render.ok() || render.channels != 2 || latency < 0)
        return 0.0;
    const auto start = preRollFrames + static_cast<std::size_t> (latency);
    if (start >= render.frames)
        return 0.0;
    double sum = 0.0;
    std::size_t samples = 0;
    for (auto frame = start; frame < render.frames; ++frame)
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto value = static_cast<double> (
                render.interleavedSamples[frame * 2 + channel]);
            sum += value * value;
            ++samples;
        }
    return samples == 0 ? 0.0 : std::sqrt (sum / static_cast<double> (samples));
}

double alignedResidualRms (
    const solstice::host::RenderResult& first, int firstLatency,
    const solstice::host::RenderResult& second, int secondLatency) noexcept
{
    if (! first.ok() || ! second.ok() || first.channels != 2 || second.channels != 2
        || firstLatency < 0 || secondLatency < 0)
        return 0.0;
    const auto firstStart = preRollFrames + static_cast<std::size_t> (firstLatency);
    const auto secondStart = preRollFrames + static_cast<std::size_t> (secondLatency);
    if (firstStart >= first.frames || secondStart >= second.frames)
        return 0.0;
    const auto count = std::min (
        first.frames - firstStart, second.frames - secondStart);
    double sum = 0.0;
    for (std::size_t frame = 0; frame < count; ++frame)
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto firstValue = static_cast<double> (
                first.interleavedSamples[(firstStart + frame) * 2 + channel]);
            const auto secondValue = static_cast<double> (
                second.interleavedSamples[(secondStart + frame) * 2 + channel]);
            const auto delta = firstValue - secondValue;
            sum += delta * delta;
        }
    return count == 0 ? 0.0
                      : std::sqrt (sum / static_cast<double> (count * 2));
}

std::optional<PhaserAudibleDirection> phaserAudibleDirection (
    const CaseMeasurement& target, const CaseMeasurement& control)
{
    const auto pairCount = std::min ({
        target.equator2Renders.size(), target.solsticeRenders.size(),
        control.equator2Renders.size(), control.solsticeRenders.size(),
        target.equator2Latencies.size(), target.solsticeLatencies.size(),
        control.equator2Latencies.size(), control.solsticeLatencies.size()});
    if (pairCount < 2)
        return std::nullopt;
    double referenceRms = 0.0, referenceControlRms = 0.0;
    double solsticeRms = 0.0, solsticeControlRms = 0.0;
    double referenceResidual = 0.0, solsticeResidual = 0.0;
    for (std::size_t run = 0; run < pairCount; ++run)
    {
        referenceRms += alignedRms (
            target.equator2Renders[run], target.equator2Latencies[run]);
        referenceControlRms += alignedRms (
            control.equator2Renders[run], control.equator2Latencies[run]);
        solsticeRms += alignedRms (
            target.solsticeRenders[run], target.solsticeLatencies[run]);
        solsticeControlRms += alignedRms (
            control.solsticeRenders[run], control.solsticeLatencies[run]);
        referenceResidual = std::max (
            referenceResidual, alignedResidualRms (
                target.equator2Renders[run], target.equator2Latencies[run],
                control.equator2Renders[run], control.equator2Latencies[run]));
        solsticeResidual = std::max (
            solsticeResidual, alignedResidualRms (
                target.solsticeRenders[run], target.solsticeLatencies[run],
                control.solsticeRenders[run], control.solsticeLatencies[run]));
    }
    const auto divisor = static_cast<double> (pairCount);
    const auto reference = levelDb (std::max (
        referenceRms / divisor, silenceFloor))
        - levelDb (std::max (referenceControlRms / divisor, silenceFloor));
    const auto solstice = levelDb (std::max (
        solsticeRms / divisor, silenceFloor))
        - levelDb (std::max (solsticeControlRms / divisor, silenceFloor));
    if (! std::isfinite (reference) || ! std::isfinite (solstice)
        || referenceResidual <= silenceFloor || solsticeResidual <= silenceFloor
        || std::abs (reference) < 0.001 || std::abs (solstice) < 0.001
        || std::signbit (reference) != std::signbit (solstice))
        return std::nullopt;
    return PhaserAudibleDirection {
        reference, solstice, referenceResidual, solsticeResidual};
}

void judgeBatchInternal (BatchResult& batch)
{
    const bool sourceClose = sourceCloseCampaign (batch);
    const bool routingFilterClose = routingFilterCloseCampaign (batch);
    std::vector<Features> equator2Anchors, solsticeAnchors;
    for (const auto& anchor : batch.anchors)
        if (anchor.result.measurement)
        {
            const auto& renders = *anchor.result.measurement;
            equator2Anchors.insert (equator2Anchors.end(), renders.equator2.begin(), renders.equator2.end());
            solsticeAnchors.insert (solsticeAnchors.end(), renders.solstice.begin(), renders.solstice.end());
        }
    const auto isAudible = [] (const Features& render) { return ! render.silent; };
    const bool hasHistory = std::all_of (batch.anchors.begin(), batch.anchors.end(), [&] (const AnchorRun& anchor)
    {
        if (! anchor.result.measurement)
            return false;
        const auto& measurement = *anchor.result.measurement;
        return measurement.exactSolsticeRepeats && measurement.equator2.size() >= 2
            && measurement.equator2.size() == measurement.solstice.size()
            && std::all_of (measurement.equator2.begin(), measurement.equator2.end(), isAudible)
            && std::all_of (measurement.solstice.begin(), measurement.solstice.end(), isAudible);
    });
    if (hasHistory)
    {
        batch.equator2History = loadHistory (equator2Anchors);
        batch.solsticeHistory = loadHistory (solsticeAnchors);
    }
    for (auto& completed : batch.cases)
    {
        auto& result = completed.result;
        if (! result.measurement)
            continue;
        if (! hasHistory)
        {
            result.status = CaseStatus::Blocked;
            result.firstFailureStage = "load-history";
            result.firstFailure = "At least one load-history anchor did not produce valid audible repeats.";
            continue;
        }
        const auto master = completed.definition.id == "global-master-level";
        auto judgement = judgeCase (
            *result.measurement,
            master ? History {} : batch.equator2History,
            master ? History {} : batch.solsticeHistory);
        applySourceSilencePolicy (judgement, completed.definition, *result.measurement);
        if (completed.definition.effect == CaseEffect::Phaser
            && endToEndCloseJudgement (judgement))
        {
            auto close = std::make_unique<juce::DynamicObject>();
            juce::Array<juce::var> closeMetrics;
            for (const auto& metric : judgement.metrics)
                if (! metric.matches())
                {
                    auto value = scalarEvidence (metric);
                    value.getDynamicObject()->setProperty (
                        "name", juce::String (metric.name));
                    closeMetrics.add (std::move (value));
                }
            close->setProperty ("pass", true);
            close->setProperty ("metrics", closeMetrics);
            evidenceObject (result).setProperty (
                "phaserClose", juce::var (close.release()));
            judgement.status = CaseStatus::MetricPass;
            judgement.stage.clear();
            judgement.message.clear();
        }
        if (sourceClose && judgement.status != CaseStatus::Blocked)
        {
            const auto close = ! (completed.definition.sourceFixture
                                  && judgement.stage == "silence")
                && sourceCloseJudgement (judgement);
            auto closeEvidence = std::make_unique<juce::DynamicObject>();
            closeEvidence->setProperty ("pass", close);
            closeEvidence->setProperty (
                "strictStatus", juce::String (statusName (judgement.status).data()));
            juce::Array<juce::var> closeMetrics;
            for (const auto& metric : judgement.metrics)
                if (! metric.matches())
                {
                    auto value = scalarEvidence (metric);
                    value.getDynamicObject()->setProperty (
                        "name", juce::String (metric.name));
                    closeMetrics.add (std::move (value));
                }
            closeEvidence->setProperty ("metrics", closeMetrics);
            evidenceObject (result).setProperty (
                "sourceClose", juce::var (closeEvidence.release()));
            if (close && judgement.status == CaseStatus::Mismatch)
            {
                judgement.status = CaseStatus::MetricPass;
                judgement.stage.clear();
                judgement.message.clear();
            }
        }
        if (routingFilterClose && judgement.status != CaseStatus::Blocked)
        {
            const auto close = endToEndCloseJudgement (judgement);
            auto closeEvidence = std::make_unique<juce::DynamicObject>();
            closeEvidence->setProperty ("pass", close);
            closeEvidence->setProperty (
                "strictStatus", juce::String (statusName (judgement.status).data()));
            juce::Array<juce::var> closeMetrics;
            for (const auto& metric : judgement.metrics)
                if (! metric.matches())
                {
                    auto value = scalarEvidence (metric);
                    value.getDynamicObject()->setProperty (
                        "name", juce::String (metric.name));
                    closeMetrics.add (std::move (value));
                }
            closeEvidence->setProperty ("metrics", closeMetrics);
            evidenceObject (result).setProperty (
                "routingFilterClose", juce::var (closeEvidence.release()));
            if (close && judgement.status == CaseStatus::Mismatch)
            {
                judgement.status = CaseStatus::MetricPass;
                judgement.stage.clear();
                judgement.message.clear();
            }
        }
        result.status = judgement.status;
        result.firstFailureStage = judgement.stage;
        result.firstFailure = judgement.message;
        auto& evidence = evidenceObject (result);
        auto* metrics = evidence.getProperty ("metrics").getDynamicObject();
        if (metrics == nullptr)
        {
            evidence.setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
            metrics = evidence.getProperty ("metrics").getDynamicObject();
        }
        for (const auto& metric : judgement.metrics)
            metrics->setProperty (juce::String (metric.name), scalarEvidence (metric));
    }
    for (auto& completed : batch.cases)
    {
        auto& result = completed.result;
        if (result.status != CaseStatus::MetricPass || ! result.measurement
            || (completed.definition.sourceFixture
                && completed.definition.sourceFixture->expectedSilence))
            continue;
        auto& evidence = evidenceObject (result);
        const auto& controlId = completed.definition.controlCaseId;
        const auto control = std::find_if (batch.cases.begin(), batch.cases.end(),
            [&] (const CompletedCase& item) { return item.definition.id == controlId; });
        auto audible = std::make_unique<juce::DynamicObject>();
        audible->setProperty ("controlCaseId", juce::String (controlId));
        const auto referenceIdentity = [] (const CaseResult& item)
        {
            if (const auto* details = item.evidence.getDynamicObject())
                return details->getProperty ("referenceEngine").toString();
            return juce::String {};
        };
        if (controlId.empty() || control == batch.cases.end()
            || ! control->result.measurement)
        {
            audible->setProperty ("reason", controlId.empty()
                ? "The case has no control." : "The control case did not render.");
        }
        else if (completed.definition.sourceFixture
                 && ! control->result.measurement->equator2.empty()
                 && std::all_of (
                     control->result.measurement->equator2.begin(),
                     control->result.measurement->equator2.end(),
                     [] (const Features& render) { return render.silent; }))
        {
            audible->setProperty ("reason", "The source matrix control is silent.");
        }
        else if (referenceIdentity (result) != referenceIdentity (control->result))
        {
            audible->setProperty (
                "reason", "The case and control use different reference engines.");
        }
        else if (completed.definition.effect == CaseEffect::Phaser)
        {
            const auto direction = phaserAudibleDirection (
                *result.measurement, *control->result.measurement);
            if (! direction)
            {
                audible->setProperty (
                    "reason",
                    "The Phaser control has no audible same-direction RMS movement.");
            }
            else
            {
                result.status = CaseStatus::AudiblePass;
                audible->setProperty ("metric", "outputRmsDb");
                audible->setProperty ("caseValue", direction->reference);
                audible->setProperty ("controlValue", direction->solstice);
                audible->setProperty (
                    "difference",
                    std::abs (direction->reference - direction->solstice));
                audible->setProperty ("tolerance", 0.001);
                audible->setProperty (
                    "direction", juce::String (
                        direction->reference > 0.0 ? "higher" : "lower"));
                audible->setProperty (
                    "referenceResidualRms", direction->referenceResidualRms);
                audible->setProperty (
                    "solsticeResidualRms", direction->solsticeResidualRms);
            }
        }
        else if (const auto change = audibleChange (*result.measurement,
                                                    *control->result.measurement,
                                                    batch.equator2History,
                                                    ! completed.definition.sourceFixture))
        {
            result.status = CaseStatus::AudiblePass;
            audible->setProperty ("metric", juce::String (change->name));
            audible->setProperty ("caseValue", change->equator2);
            audible->setProperty ("controlValue", change->solstice);
            audible->setProperty ("difference", change->difference());
            audible->setProperty ("tolerance", change->tolerance());
            const auto signedDifference = change->equator2 - change->solstice;
            audible->setProperty ("direction",
                juce::String (signedDifference > 0.0 ? "higher" : "lower"));
        }
        else
        {
            audible->setProperty ("reason", "Equator2 output does not differ from the control.");
        }
        evidence.setProperty ("audibleChange", juce::var (audible.release()));
    }
}
} // namespace

juce::var caseJudgementInput (
    const CompletedCase& completed, std::size_t position,
    std::string_view sourceFingerprint, const juce::var& provenance)
{
    auto input = std::make_unique<juce::DynamicObject>();
    input->setProperty ("kind", "case");
    input->setProperty ("position", static_cast<juce::int64> (position));
    input->setProperty ("caseId", juce::String (completed.definition.id));
    input->setProperty (
        "definitionFingerprint", juce::String (inputFingerprint (
            definitionText (completed.definition))));
    input->setProperty ("result", resultEvidence (completed.result));
    return judgementInput (juce::var (input.release()), sourceFingerprint, provenance);
}

juce::var anchorJudgementInput (
    const AnchorRun& anchor, std::size_t number,
    std::string_view sourceFingerprint, const juce::var& provenance)
{
    auto input = std::make_unique<juce::DynamicObject>();
    input->setProperty ("kind", "anchor");
    input->setProperty ("number", static_cast<juce::int64> (number));
    input->setProperty ("position", static_cast<juce::int64> (anchor.position));
    input->setProperty (
        "definitionFingerprint", juce::String (inputFingerprint (
            definitionText (anchorCase()))));
    input->setProperty ("result", resultEvidence (anchor.result));
    return judgementInput (juce::var (input.release()), sourceFingerprint, provenance);
}

bool loadJudgementInput (
    const juce::var& input, const DifferentialCase& expected,
    std::string_view sourceFingerprint, std::size_t expectedPosition,
    CompletedCase& completed, std::string& error)
{
    juce::var payload, provenance;
    if (! objectPayload (input, sourceFingerprint, payload, provenance, error))
        return false;
    const auto* object = payload.getDynamicObject();
    if (object == nullptr || object->getProperty ("kind").toString() != "case"
        || ! integerNumber (object->getProperty ("position"))
        || static_cast<std::int64_t> (static_cast<juce::int64> (object->getProperty ("position")))
            != static_cast<std::int64_t> (expectedPosition)
        || object->getProperty ("caseId").toString().toStdString() != expected.id)
    {
        error = "The judgement case is from the wrong shard or position.";
        return false;
    }
    if (object->getProperty ("definitionFingerprint").toString().toStdString()
        != inputFingerprint (definitionText (expected)))
    {
        error = "The judgement case definition is from the wrong manifest.";
        return false;
    }
    CaseResult result;
    if (! loadResult (object->getProperty ("result"), result))
    {
        error = "The judgement case result is malformed.";
        return false;
    }
    completed = {expected, std::move (result)};
    completed.result.provenance = provenance;
    return true;
}

bool loadAnchorJudgementInput (
    const juce::var& input, std::string_view sourceFingerprint,
    std::size_t expectedNumber, std::size_t expectedPosition,
    AnchorRun& anchor, std::string& error)
{
    juce::var payload, provenance;
    if (! objectPayload (input, sourceFingerprint, payload, provenance, error))
        return false;
    const auto* object = payload.getDynamicObject();
    if (object == nullptr || object->getProperty ("kind").toString() != "anchor"
        || ! integerNumber (object->getProperty ("number"))
        || ! integerNumber (object->getProperty ("position"))
        || static_cast<std::int64_t> (static_cast<juce::int64> (object->getProperty ("number")))
            != static_cast<std::int64_t> (expectedNumber)
        || static_cast<std::int64_t> (static_cast<juce::int64> (object->getProperty ("position")))
            != static_cast<std::int64_t> (expectedPosition))
    {
        error = "The judgement anchor is missing or from the wrong position.";
        return false;
    }
    if (object->getProperty ("definitionFingerprint").toString().toStdString()
        != inputFingerprint (definitionText (anchorCase())))
    {
        error = "The judgement anchor definition is wrong.";
        return false;
    }
    CaseResult result;
    if (! loadResult (object->getProperty ("result"), result))
    {
        error = "The judgement anchor result is malformed.";
        return false;
    }
    anchor = {expectedPosition, std::move (result)};
    anchor.result.provenance = provenance;
    return true;
}

void judgeBatch (BatchResult& batch)
{
    judgeBatchInternal (batch);
}

BatchResult executeBatch (const std::vector<DifferentialCase>& manifest,
                          const CaseExecutor& executor,
                          const BatchObserver& observer)
{
    BatchResult batch;
    batch.cases.reserve (manifest.size());
    std::optional<CaseResult> masterResult;
    const auto master = std::find_if (
        manifest.begin(), manifest.end(),
        [] (const auto& item) { return item.id == "global-master-level"; });
    batch.anchors.push_back ({0, runCase (anchorCase(), executor)});
    if (observer)
        observer (batch);
    if (master != manifest.end())
        masterResult = runCase (*master, executor);
    for (const auto& definition : manifest)
    {
        batch.cases.push_back ({
            definition,
            masterResult && definition.id == "global-master-level"
                ? std::move (*masterResult)
                : runCase (definition, executor)});
        if (observer)
            observer (batch);
        if (batch.cases.size() % anchorInterval == 0 && batch.cases.size() < manifest.size())
        {
            batch.anchors.push_back ({batch.cases.size(), runCase (anchorCase(), executor)});
            if (observer)
                observer (batch);
        }
    }
    batch.anchors.push_back ({batch.cases.size(), runCase (anchorCase(), executor)});
    if (observer)
        observer (batch);
    judgeBatch (batch);
    return batch;
}

BatchResult executeRecoveredBatch (
    const std::vector<DifferentialCase>& manifest, const BatchResult& completed,
    const CaseExecutor& executor, const BatchObserver& observer)
{
    if (completed.cases.size() > manifest.size()
        || ! std::equal (
            completed.cases.begin(), completed.cases.end(), manifest.begin(),
            [] (const CompletedCase& item, const DifferentialCase& definition)
            {
                return item.definition.id == definition.id
                    && definitionText (item.definition) == definitionText (definition);
            }))
        throw std::runtime_error (
            "The recovered source cases do not match the manifest prefix.");
    const auto anchorPositions = [&]
    {
        std::vector<std::size_t> positions {0};
        for (std::size_t position = anchorInterval;
             position < manifest.size(); position += anchorInterval)
            positions.push_back (position);
        positions.push_back (manifest.size());
        return positions;
    }();
    if (completed.anchors.size() > anchorPositions.size())
        throw std::runtime_error ("The recovered batch has extra anchors.");
    for (std::size_t index = 0; index < completed.anchors.size(); ++index)
        if (completed.anchors[index].position != anchorPositions[index])
            throw std::runtime_error (
                "The recovered anchors do not match the manifest positions.");
    std::size_t caseIndex = 0, anchorIndex = 0;
    const auto recover = [&] (const DifferentialCase& definition)
    {
        if (definition.id == anchorCase().id)
        {
            if (anchorIndex < completed.anchors.size())
                return completed.anchors[anchorIndex++].result;
            ++anchorIndex;
            return executor (definition);
        }
        if (caseIndex < completed.cases.size())
        {
            const auto result = completed.cases[caseIndex++].result;
            return result;
        }
        ++caseIndex;
        return executor (definition);
    };
    return executeBatch (manifest, recover, observer);
}

juce::var campaignEvidence (const BatchResult& result)
{
    constexpr std::array statuses {
        CaseStatus::SilencePass, CaseStatus::MetricPass, CaseStatus::AudiblePass,
        CaseStatus::Mismatch, CaseStatus::Blocked
    };
    auto report = std::make_unique<juce::DynamicObject>();
    report->setProperty ("schema", "solstice.differential-campaign");
    report->setProperty ("schemaVersion", 2);
    report->setProperty ("caseCount", static_cast<int> (result.cases.size()));
    std::unordered_map<CaseStatus, int> counts;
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
        evidence->setProperty ("controlCaseId", juce::String (completed.definition.controlCaseId));
        if (completed.definition.sourceFixture)
            evidence->setProperty (
                "expectedSilence", completed.definition.sourceFixture->expectedSilence);
        evidence->setProperty ("stochastic", stochasticSource (completed.definition.source));
        evidence->setProperty (
            "independentStochasticRepeats",
            completed.result.measurement
                && completed.result.measurement->independentStochasticRepeats);
        evidence->setProperty (
            "stochasticSource", stochasticSource (completed.definition.source));
        juce::Array<juce::var> fields;
        for (const auto& field : completed.definition.fieldIds)
            fields.add (juce::String (field));
        evidence->setProperty ("fieldIds", fields);
        const auto passed = completed.result.status == CaseStatus::SilencePass
            || completed.result.status == CaseStatus::MetricPass
            || completed.result.status == CaseStatus::AudiblePass;
        if (! passed)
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
        if (completed.result.provenance.isObject())
            evidence->setProperty ("provenance", completed.result.provenance);
        if (const auto* details = completed.result.evidence.getDynamicObject())
            for (const auto& property : details->getProperties())
                if (! hasProperty (*evidence, property.name.toString().toStdString()))
                    evidence->setProperty (property.name, property.value);
        for (const auto key : {"preset", "audio", "engines", "requested",
                               "readback", "runs", "metrics"})
            if (! hasProperty (*evidence, key))
                evidence->setProperty (
                    key, juce::var (std::make_unique<juce::DynamicObject>().release()));
        if (! hasProperty (*evidence, "audioFiles"))
            evidence->setProperty ("audioFiles", emptyAudioEvidence());
        for (const auto key : {"assets", "midi"})
            if (! hasProperty (*evidence, key))
                evidence->setProperty (key, juce::Array<juce::var> {});
        cases.add (juce::var (evidence.release()));
    }
    auto totals = std::make_unique<juce::DynamicObject>();
    for (const auto status : statuses)
        totals->setProperty (juce::String (statusName (status).data()), counts[status]);
    report->setProperty ("statusCounts", juce::var (totals.release()));
    juce::Array<juce::var> anchors;
    for (const auto& anchor : result.anchors)
    {
        auto item = std::make_unique<juce::DynamicObject>();
        item->setProperty ("id", juce::String (anchorCase().id));
        item->setProperty ("position", static_cast<int> (anchor.position));
        item->setProperty ("measured", anchor.result.measurement.has_value());
        if (! anchor.result.measurement)
        {
            item->setProperty ("stage", juce::String (anchor.result.firstFailureStage));
            item->setProperty ("message", juce::String (anchor.result.firstFailure));
        }
        if (const auto* details = anchor.result.evidence.getDynamicObject())
        {
            item->setProperty (
                "referenceEngine", details->getProperty ("referenceEngine"));
            item->setProperty ("engines", details->getProperty ("engines"));
            item->setProperty ("runs", details->getProperty ("runs"));
            item->setProperty ("metrics", details->getProperty ("metrics"));
            item->setProperty ("audioFiles", details->getProperty ("audioFiles"));
            item->setProperty ("preset", details->getProperty ("preset"));
            item->setProperty ("assets", details->getProperty ("assets"));
            item->setProperty ("midi", details->getProperty ("midi"));
            item->setProperty ("audio", details->getProperty ("audio"));
            item->setProperty ("status", anchor.result.measurement ? "rendered" : "blocked");
        }
        else
        {
            item->setProperty ("audioFiles", emptyAudioEvidence());
            item->setProperty ("status", "blocked");
        }
        if (anchor.result.provenance.isObject())
            item->setProperty ("provenance", anchor.result.provenance);
        anchors.add (juce::var (item.release()));
    }
    report->setProperty ("anchors", anchors);
    auto history = std::make_unique<juce::DynamicObject>();
    history->setProperty ("equator2", historyEvidence (result.equator2History));
    history->setProperty ("solstice", historyEvidence (result.solsticeHistory));
    report->setProperty ("loadHistory", juce::var (history.release()));
    report->setProperty ("cases", cases);
    return juce::var (report.release());
}

bool validCampaignEvidence (const juce::var& evidence)
{
    const auto* report = evidence.getDynamicObject();
    if (report == nullptr
        || report->getProperty ("schema").toString() != "solstice.differential-campaign"
        || static_cast<int> (report->getProperty ("schemaVersion")) != 2
        || report->getProperty ("anchors").getArray() == nullptr
        || report->getProperty ("loadHistory").getDynamicObject() == nullptr)
        return false;
    const auto* cases = report->getProperty ("cases").getArray();
    if (cases == nullptr
        || static_cast<int> (cases->size())
            != static_cast<int> (report->getProperty ("caseCount")))
        return false;
    return std::all_of (cases->begin(), cases->end(), validCaseEvidence);
}
} // namespace differential
