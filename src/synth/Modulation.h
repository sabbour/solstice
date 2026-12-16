#pragma once

#include <array>
#include <cstddef>

namespace solstice::synth
{
inline constexpr std::size_t maxCurvePoints = 16;

/** Identifies why one modulation curve cannot enter the runtime graph. */
enum class ModulationCurveError
{
    None,
    TooFewPoints,
    TooManyPoints,
    InvalidCoordinate,
    UnorderedPoints,
    UnsupportedCoefficient
};

/**
 * One input point for curve compilation. The caller owns the array and each value.
 * Any thread can copy this value without failure.
 */
struct ModulationCurveInput
{
    float x = 0.0F;
    float y = 0.0F;
    float coefficient = 0.0F;
};

/**
 * One compiled transfer curve in fixed storage.
 * The curve owns all points. The audio thread can evaluate it without allocation or failure.
 */
struct ModulationCurve
{
    std::array<ModulationCurveInput, maxCurvePoints> points {};
    std::size_t pointCount = 0;
};

/** An envelope curve owns its coefficients. Any thread can copy it without failure. */
class EnvelopeCurve
{
public:
    // Control thread. Limits slope to -1 through 1. A nonfinite slope gives a straight line.
    EnvelopeCurve() = default;
    explicit EnvelopeCurve (double slope) noexcept;

    // Audio thread. Maps elapsed time in 0 through 1 to progress without allocation or failure.
    [[nodiscard]] double progress (double fraction) const noexcept;

private:
    double rate = 0.0;
    double scale = 1.0;
};

/** The four Amp Envelope repeat behaviors. */
enum class EnvelopeRepeat
{
    AdsR,
    Adr,
    AdAdr,
    AdsPr
};

/** Copied envelope settings. The compiler bounds values before audio starts. */
struct EnvelopeSettings
{
    float level = 1.0F;
    float attackSeconds = 0.0F;
    float decaySeconds = 0.0F;
    float sustainLevel = 1.0F;
    float releaseSeconds = 0.0F;
    EnvelopeCurve decayCurve;
    EnvelopeCurve releaseCurve;
    float normalizedAttack = 0.0F;
    EnvelopeCurve attackCurve;
    EnvelopeRepeat repeat = EnvelopeRepeat::AdsR;
    float pluckLevel = 1.0F;
    float pluckWidthSeconds = 0.0201F;
    bool sync = false;
    float normalizedDecay = 0.0F;
};

/**
 * Returns the measured musical division for a raw envelope time.
 * Any thread can call it. It clamps finite values to 0 through 1 and treats a
 * nonfinite value as the first division. It cannot fail or allocate.
 */
[[nodiscard]] double envelopeBeats (double raw) noexcept;

/**
 * Returns the envelope time at one tempo. The raw control selects a measured
 * division. A nonfinite or nonpositive tempo selects 120 BPM. It cannot fail.
 */
[[nodiscard]] double syncedEnvelopeSeconds (double raw, double tempoBpm) noexcept;

/** One note owns this envelope. A new note starts with a fresh value. */
class VoiceEnvelope
{
public:
    // Audio thread. Borrows compiled settings for one frame at a positive rate.
    // Returns the unscaled envelope. Release starts at the current value. Cannot fail or allocate.
    [[nodiscard]] float next (const EnvelopeSettings& settings, double rate, bool released) noexcept;

private:
    double elapsed = 0.0;
    double releaseStart = -1.0;
    float previousAttack = -1.0F;
};

/** A copied route. The audio thread evaluates it without allocation. An empty curve adds zero. */
struct WeightedCurve
{
    ModulationCurve curve;
    float weight = 0.0F;
    [[nodiscard]] float offset (float value) const noexcept;
    // Audio thread. Adds the offset in preset units and limits the result to 0 through 1.
    [[nodiscard]] float apply (float base, float value) const noexcept;
    // Audio thread. Converts the adjusted Attack setting to seconds without allocation.
    [[nodiscard]] float attackSeconds (float base, float value) const noexcept;
};

/** Both routes belong to one destination. The audio thread sums them before it limits the result. */
struct ContinuousModulation
{
    WeightedCurve strike, envelope2;
    // Audio thread. Returns a normalized offset without allocation or failure.
    [[nodiscard]] float offset (float strikeValue, float envelopeValue) const noexcept;
};

/**
 * The result of one curve compilation.
 * The result owns copied points and a fixed error. Any thread can copy it without failure.
 */
struct ModulationCurveResult
{
    ModulationCurve curve;
    ModulationCurveError error = ModulationCurveError::None;
    [[nodiscard]] bool valid() const noexcept;
};

/**
 * Compiles points into fixed runtime storage.
 * The caller keeps the input array alive only for this call. No function in this contract allocates.
 * The coordinate range defaults to 0 to 1. MPE Glide and relative Slide curves use -1 to 1.
 * Expression and route curves accept coefficients from -1 to 1.
 * Two points with the same X value make a step.
 * Invalid coefficients, coordinates outside the range, and decreasing X values return an error.
 */
[[nodiscard]] ModulationCurveResult compileModulationCurve (
    const ModulationCurveInput* points, std::size_t pointCount,
    float minimum = 0.0F, float maximum = 1.0F) noexcept;

/**
 * Evaluates one compiled curve. A zero coefficient gives linear interpolation.
 * Values outside the first and last X coordinates use the nearest endpoint.
 * At a step, the X value of the step gives the Y value before the step.
 * The curve must remain valid for this call. This function cannot fail or allocate.
 */
[[nodiscard]] float evaluateModulationCurve (
    const ModulationCurve& curve, float value) noexcept;

/**
 * Applies one route weight to a source value after curve evaluation.
 * The route owns no external state. This function cannot fail or allocate.
 */
[[nodiscard]] float evaluateModulationRoute (
    const ModulationCurve& curve, float weight, float value) noexcept;

/**
 * Converts one normalized mixer value to the Equator2 gain curve.
 * Non-finite values become silence. This function cannot allocate or throw.
 */
[[nodiscard]] float mixerGain (float value) noexcept;
} // namespace solstice::synth
