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
 * Expression curves accept coefficients from -1 to 1. Route curves require zero.
 * Invalid coefficients, coordinates outside the range, and unordered X values return an error.
 */
[[nodiscard]] ModulationCurveResult compileModulationCurve (
    const ModulationCurveInput* points, std::size_t pointCount,
    float minimum = 0.0F, float maximum = 1.0F, bool expression = false) noexcept;

/**
 * Evaluates one compiled curve. A zero coefficient gives linear interpolation.
 * Values outside the first and last X coordinates use the nearest endpoint.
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
