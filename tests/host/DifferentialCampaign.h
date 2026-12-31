#pragma once

#include "DifferentialMetrics.h"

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
    Sine,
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
    Chorus,
    RoomReverb,
    ModelDistortion,
    Flanger,
    Phaser,
    Filter,
    UtilityGain
};

enum class MidiFixture
{
    Velocity,
    Glide,
    Bass,
    SourceSweep,
    Slide,
    Press,
    PressSoft,
    MusicalPluck,
    MusicalBass,
    MusicalChord,
    MusicalPad,
    GrainPitch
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
    [[nodiscard]] bool operator== (const RouteEdit& other) const
    {
        return source == other.source && destination == other.destination
            && weight == other.weight;
    }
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
    // A case whose Equator2 output must differ from this case to prove that the
    // edited fields are audible. Empty when the case has no control.
    std::string controlCaseId;
    struct SourceFixture
    {
        int slot = 1;
        std::string assetId, assetName, uuid, hash;
        bool expectedSilence = false;
    };
    std::optional<SourceFixture> sourceFixture;
};

enum class CaseStatus
{
    SilencePass,
    MetricPass,
    AudiblePass,
    Mismatch,
    Blocked
};

// Scalar features of every repeat of one case. Both engines use the same
// repeat count. The object owns all values.
struct CaseMeasurement
{
    std::vector<Features> equator2;
    std::vector<Features> solstice;
    bool exactSolsticeRepeats = false;
    bool stochastic = false;
    bool independentStochasticRepeats = false;
    // The campaign runner owns these buffers only when local WAV export is enabled.
    std::vector<solstice::host::RenderResult> equator2Renders;
    std::vector<solstice::host::RenderResult> solsticeRenders;
    std::vector<int> equator2Latencies;
    std::vector<int> solsticeLatencies;
};

struct CaseResult
{
    CaseStatus status = CaseStatus::Blocked;
    std::string firstFailureStage;
    std::string firstFailure;
    juce::var evidence;
    // Set when both engines rendered. The batch decides the final status.
    std::optional<CaseMeasurement> measurement;
    juce::var provenance;
};

struct CompletedCase
{
    DifferentialCase definition;
    CaseResult result;
};

// One anchor run. position is the number of manifest cases before it.
struct AnchorRun
{
    std::size_t position = 0;
    CaseResult result;
};

struct BatchResult
{
    std::vector<CompletedCase> cases;
    std::vector<AnchorRun> anchors;
    History equator2History;
    History solsticeHistory;
};

struct Judgement
{
    CaseStatus status = CaseStatus::Blocked;
    std::string stage;
    std::string message;
    std::vector<MetricResult> metrics;
};

using CaseExecutor = std::function<CaseResult (const DifferentialCase&)>;
// Called on the test thread after each completed case or anchor.
using BatchObserver = std::function<void (const BatchResult&)>;

inline constexpr std::size_t anchorInterval = 10;
inline constexpr std::size_t preRollFrames = 4096;
inline constexpr std::size_t mpeSetupFrame = solstice::host::HostSession::blockSize;
inline constexpr int mpeMemberChannels = 15, mpeMemberBend = 48, mpeMasterBend = 2;
static_assert (preRollFrames >= 2048 && preRollFrames % solstice::host::HostSession::blockSize == 0);

// Offline only. Returns owned MIDI events with pre-roll and MPE setup.
// Allocation errors propagate.
[[nodiscard]] std::vector<solstice::host::MidiRenderEvent> fixedMidi (MidiFixture fixture);
// Offline only. Borrows renders for the call. Returns false for missing,
// failed, incomplete, or bit-different renders.
[[nodiscard]] bool exactRepeats (const std::vector<solstice::host::RenderResult>& renders);
[[nodiscard]] const std::vector<DifferentialCase>& differentialManifest();
// Offline only. Returns the four asset-free listening recipes in report order.
[[nodiscard]] const std::vector<DifferentialCase>& musicalManifest();
// The fixed load-history anchor: the default Wavetable patch.
[[nodiscard]] const DifferentialCase& anchorCase();
[[nodiscard]] bool stochasticSource (CaseSource source) noexcept;
[[nodiscard]] std::string_view familyName (CaseFamily family) noexcept;
[[nodiscard]] std::string_view statusName (CaseStatus status) noexcept;
[[nodiscard]] std::string_view sourceName (CaseSource source) noexcept;
[[nodiscard]] std::string manifestFingerprint (
    const std::vector<DifferentialCase>& manifest);
// Runs the anchor first, after every anchorInterval cases, and last. Then it
// judges every measured case with the anchor load history and upgrades a
// metric pass to an audible pass when the Equator2 control differs.
[[nodiscard]] BatchResult executeBatch (const std::vector<DifferentialCase>& manifest,
                                         const CaseExecutor& executor,
                                         const BatchObserver& observer = {});
// Runs a validated interrupted prefix without calling executor for restored
// cases or anchors. The suffix renders normally, then the full batch is judged.
// Offline only. Invalid prefix structure throws std::runtime_error.
[[nodiscard]] BatchResult executeRecoveredBatch (
    const std::vector<DifferentialCase>& manifest, const BatchResult& completed,
    const CaseExecutor& executor, const BatchObserver& observer = {});
// Offline only. Rejudges scalar inputs owned by batch. It does not render,
// recover a worker, or write output. Allocation failures propagate.
void judgeBatch (BatchResult& batch);
// Offline only. Returns owned JSON. It writes no files and fails by throwing on
// allocation failure.
[[nodiscard]] juce::var caseJudgementInput (
    const CompletedCase& completed, std::size_t position,
    std::string_view sourceFingerprint, const juce::var& provenance);
// Offline only. Returns owned JSON. It writes no files and fails by throwing on
// allocation failure.
[[nodiscard]] juce::var anchorJudgementInput (
    const AnchorRun& anchor, std::size_t number,
    std::string_view sourceFingerprint, const juce::var& provenance);
// Offline only. Borrows input and provenance for the call. Returns false for a
// malformed, missing, wrong-fingerprint, or wrong-shard input.
[[nodiscard]] bool loadJudgementInput (
    const juce::var& input, const DifferentialCase& expected,
    std::string_view sourceFingerprint, std::size_t expectedPosition,
    CompletedCase& completed, std::string& error);
// Offline only. Borrows input and provenance for the call. Returns false for a
// malformed, missing, wrong-fingerprint, or wrong-anchor input.
[[nodiscard]] bool loadAnchorJudgementInput (
    const juce::var& input, std::string_view sourceFingerprint,
    std::size_t expectedNumber, std::size_t expectedPosition,
    AnchorRun& anchor, std::string& error);
[[nodiscard]] Judgement judgeCase (const CaseMeasurement& measurement,
                                   const History& equator2History,
                                   const History& solsticeHistory);
// Returns the first metric where the Equator2 case output differs from the
// Equator2 control output, or no value when no metric differs. A source-matrix
// call can exclude a silent control; other campaigns keep the default.
[[nodiscard]] std::optional<MetricResult> audibleChange (const CaseMeasurement& measurement,
                                                         const CaseMeasurement& control,
                                                         const History& equator2History,
                                                         bool allowSilentControl = true);
[[nodiscard]] juce::var campaignEvidence (const BatchResult& result);
[[nodiscard]] bool validCampaignEvidence (const juce::var& evidence);
} // namespace differential
