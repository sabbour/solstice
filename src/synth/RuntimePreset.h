#pragma once

#include "SourceProcessor.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::synth
{
/**
 * A borrowed sample or region map. A nonempty map takes priority over the single sample.
 * Any thread can copy this value without failure.
 */
struct ResolvedSample
{
    const DecodedAudio* audio = nullptr;
    const SampleRegion* regions = nullptr;
    std::size_t regionCount = 0;
};

/**
 * Finds immutable decoded assets by their exact preset IDs. Empty results mean unavailable.
 * Only the control thread calls the resolver. The caller owns the resolver and its assets.
 * Keep region maps alive through processor construction. Keep decoded assets alive until the processor stops and is destroyed.
 */
class AssetResolver
{
public:
    virtual ~AssetResolver() = default;

    // The resolver must not retain the ID views. Resolver exceptions propagate to the control thread.
    [[nodiscard]] virtual const DecodedWavetable* resolveWavetable (std::string_view id) const = 0;
    [[nodiscard]] virtual ResolvedSample resolveSample (std::string_view instrumentId) const = 0;
};

/**
 * One source slot. This value owns its IDs and scalar values and borrows its decoded assets.
 * The sends give linear gains in order: Filter 1, Filter 2, FX 1, FX 2, Dry.
 * This value contains no voice state. An ID can remain unresolved on an inactive signal path.
 */
struct RuntimeSource
{
    SourceProcessorConfig config;
    bool enabled = false;
    bool muted = false;
    bool solo = false;
    float coarseSemitones = 0.0F;
    float fineCents = 0.0F;
    std::string wavetableId;
    std::string instrumentId;
    std::array<float, 5> sends {};
};

/**
 * The control thread owns these compiled values. The preset does not retain the document or resolver.
 * Filter sends use Filter 1 then Filter 2, each with gains for FX 1, FX 2, and Dry.
 * Copying the preset can throw std::bad_alloc. Copies borrow the same assets.
 */
struct RuntimePreset
{
    std::array<RuntimeSource, 6> sources;
    std::array<std::array<float, 3>, 2> filterSends {};
};

/** Identifies a compile error. Any thread can copy this value without failure. */
enum class RuntimePresetError
{
    InvalidDocument,
    UnsupportedSourceType,
    MissingAsset
};

/**
 * The compile result owns its diagnostics and, on success, its runtime preset.
 * A diagnostic names a one-based source slot. Zero identifies a document error.
 * The asset ID is empty if the preset has no reference. Copying can throw std::bad_alloc.
 */
struct RuntimePresetResult
{
    struct Diagnostic
    {
        RuntimePresetError error;
        std::size_t source;
        std::string assetId;
    };

    std::optional<RuntimePreset> preset;
    std::vector<Diagnostic> diagnostics;
};

/**
 * Compiles one valid preset on the control thread. It reads no files.
 * The compiler applies mute and solo before it resolves assets on audible paths.
 * If compilation reports an error, the result has no runtime preset.
 * Allocation and resolver exceptions propagate.
 */
[[nodiscard]] RuntimePresetResult compileRuntimePreset (
    const preset::PresetDocument& document, const AssetResolver& assets);

/**
 * One stereo block of 512 frames. The caller owns both channels.
 * Any thread can copy the block without failure. Do not read it during writes.
 */
struct StereoBlock
{
    static constexpr std::size_t frames = 512;
    std::array<float, frames> left {};
    std::array<float, frames> right {};
};

/**
 * Six source processors and five pass-through buses. This object owns the copied
 * configuration, voices, and buffers. The caller owns the immutable decoded assets.
 * The caller must stop callbacks before reset or destruction.
 */
class PresetProcessor
{
public:
    // Control thread. Copies the runtime configuration and prepares the sources at sampleRate.
    // Rates below 1 Hz or nonfinite rates use 48 kHz. Construction can throw std::bad_alloc.
    explicit PresetProcessor (const RuntimePreset& preset, double sampleRate);

    // Control thread. Clears the voices and their random state. It cannot fail.
    void reset() noexcept;

    // Audio thread. Overwrites the block. It borrows sorted MIDI events for this call.
    // It ignores invalid events and events outside the block. It cannot fail or allocate.
    void processBlock (StereoBlock& output, const MidiEvent* events = nullptr,
                       std::size_t eventCount = 0) noexcept;

private:
    std::array<SourceProcessor, 6> sources;
    std::array<StereoBlock, 6> sourceBuffers;
    std::array<StereoBlock, 5> buses;
    std::array<std::array<float, 5>, 6> sourceSends {};
    std::array<std::array<float, 3>, 2> filterSends;
};
} // namespace solstice::synth
