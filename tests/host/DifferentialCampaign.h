#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace differential
{
enum class CaseFamily
{
    Sources,
    Filters,
    Routing,
    Effects,
    Modulation,
    Mpe,
    Global
};

enum class CaseSource
{
    Wavetable,
    Sampler,
    WhiteNoise,
    PinkNoise,
    CrackleNoise,
    Granular
};

enum class CaseEffect
{
    None,
    Bitcrusher,
    SimpleDistortion,
    Equalizer,
    Filter,
    UtilityGain
};

enum class MidiFixture
{
    Velocity,
    Glide
};

struct ParameterEdit
{
    std::string id;
    std::string value;
    [[nodiscard]] bool operator== (const ParameterEdit& other) const
    {
        return id == other.id && value == other.value;
    }
};

struct RouteEdit
{
    std::string source;
    std::string destination;
    std::string weight = "1.0";
};

struct PerformanceFixture
{
    float macro1 = 0.0F;
    float macro2 = 0.0F;
    float macro3 = 0.0F;
    float macro4 = 0.0F;
    float macro5 = 0.0F;
    float master = 1.0F;
};

struct DifferentialCase
{
    std::string id;
    CaseFamily family = CaseFamily::Sources;
    CaseSource source = CaseSource::PinkNoise;
    CaseEffect effect = CaseEffect::None;
    MidiFixture midi = MidiFixture::Velocity;
    std::vector<std::string> fieldIds;
    std::vector<ParameterEdit> parameters;
    std::vector<RouteEdit> routes;
    std::optional<PerformanceFixture> performance;
};

enum class CaseStatus
{
    Match,
    Mismatch,
    Blocked
};

struct CaseResult
{
    CaseStatus status = CaseStatus::Blocked;
    std::string firstFailureStage;
    std::string firstFailure;
    juce::var evidence;
};

struct CompletedCase
{
    DifferentialCase definition;
    CaseResult result;
};

struct BatchResult
{
    std::vector<CompletedCase> cases;
};

using CaseExecutor = std::function<CaseResult (const DifferentialCase&)>;

[[nodiscard]] const std::vector<DifferentialCase>& differentialManifest();
[[nodiscard]] std::string_view familyName (CaseFamily family) noexcept;
[[nodiscard]] std::string_view statusName (CaseStatus status) noexcept;
[[nodiscard]] std::string_view sourceName (CaseSource source) noexcept;
[[nodiscard]] BatchResult executeBatch (const std::vector<DifferentialCase>& manifest,
                                         const CaseExecutor& executor);
[[nodiscard]] juce::var campaignEvidence (const BatchResult& result);
[[nodiscard]] bool validCampaignEvidence (const juce::var& evidence);
} // namespace differential
