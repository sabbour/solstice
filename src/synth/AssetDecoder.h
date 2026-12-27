#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace solstice::synth
{
/**
 * Identifies a local asset decode failure.
 * The value owns no data. Any thread can copy it.
 */
enum class AssetDecodeError
{
    None,
    Io,
    InvalidFormat,
    OutOfBounds,
    Unsupported,
    PathEscape,
    DecodeFailed
};

/**
 * Holds one decoded value or an error.
 * The caller owns the value and message. A worker thread creates the result.
 * A result never contains a value when ok() is false.
 */
template <class T>
struct AssetDecodeResult
{
    T value {};
    AssetDecodeError error = AssetDecodeError::None;
    std::string message;

    /** Returns true for a successful value. Any thread can call. It cannot fail. */
    [[nodiscard]] bool ok() const noexcept
    {
        return error == AssetDecodeError::None;
    }
};

/**
 * Holds decoded planar floating-point sample data.
 * The caller owns every sample buffer. A worker thread creates the value.
 * The audio thread can read it after construction. Decoding failure leaves no value.
 */
struct DecodedAudio
{
    std::uint32_t version = 0;
    std::uint32_t bitsPerSample = 0;
    double sampleRate = 0.0;
    std::uint64_t loopStart = 0;
    std::uint64_t loopEnd = 0;
    std::vector<std::vector<float>> channels;

    /** Returns the channel frame count. Any thread can call. It cannot fail. */
    [[nodiscard]] std::uint64_t frameCount() const noexcept
    {
        return channels.empty() ? 0U : channels.front().size();
    }
};

/**
 * Holds one decoded Equator wavetable.
 * The caller owns the strings and samples. A worker thread creates the value.
 * The audio thread can read it after construction. Decoding failure leaves no value.
 */
struct DecodedWavetable
{
    std::string id;
    std::string category;
    std::uint32_t cycleLength = 0;
    std::uint32_t bitsPerSample = 0;
    double sampleRate = 0.0;
    std::vector<float> samples;

    /** Returns the number of complete cycles. Any thread can call. It cannot fail. */
    [[nodiscard]] std::size_t waveformCount() const noexcept
    {
        return cycleLength == 0 ? 0U : samples.size() / cycleLength;
    }
};

enum class InstrumentPropertyType
{
    Integer,
    Boolean,
    Double,
    String
};

/**
 * Holds one typed Region property.
 * The caller owns the value. Any thread can copy it. It cannot fail.
 */
struct InstrumentProperty
{
    InstrumentPropertyType type = InstrumentPropertyType::Integer;
    std::int64_t integer = 0;
    double number = 0.0;
    bool boolean = false;
    std::string text;
};

/**
 * Holds one Region from a ROLI instrument.
 * The caller owns the confined path and scalar values. A worker thread creates it.
 * The audio thread can read it after construction. Decoding rejects an unsafe path.
 */
struct InstrumentRegion
{
    std::filesystem::path sampleFile;
    std::string sampleName;
    std::int32_t lowKey = 0;
    std::int32_t highKey = 127;
    std::int32_t lowVelocity = 0;
    std::int32_t highVelocity = 127;
    std::int32_t pitchKeyCenter = 60;
    std::int32_t tune = 0;
    std::int32_t transpose = 0;
    double volume = 0.0;
    double pan = 0.0;
    std::uint64_t offset = 0;
    std::int32_t loopMode = 0;
    std::uint64_t loopStart = 0;
    std::uint64_t loopEnd = 0;
    std::uint64_t end = 0;
    std::int32_t loopCrossfadeMode = 0;
    std::uint64_t loopCrossfadeLength = 0;
    std::int32_t sequencePosition = 0;
    std::int32_t sequenceLength = 0;
    std::int32_t roundRobinGroup = 0;
    std::int32_t roundRobinPosition = 0;
    std::int32_t roundRobinLength = 0;
    double lowRandom = 0.0;
    double highRandom = 1.0;
    std::string layerName;
    std::map<std::string, InstrumentProperty> properties;
};

/**
 * Holds the UUID and Regions from a ROLI instrument.
 * The caller owns all strings, paths, and Regions. A worker thread creates it.
 * The audio thread can read it after construction. Decoding rejects invalid records.
 */
struct DecodedInstrument
{
    std::uint32_t version = 0;
    std::string uuid;
    // True when the version 2 header marks a Granular instrument (kind 1). Sampler instruments use kind 2.
    bool granular = false;
    std::vector<InstrumentRegion> regions;
};

/**
 * Decodes a .roliaudio version 1 or 2 file.
 * The caller owns the returned buffers. Call it on a worker thread, never the audio thread.
 * It returns an error for invalid headers, unsupported data, or corrupt audio.
 */
AssetDecodeResult<DecodedAudio> decodeRoliAudio(const std::filesystem::path& file);

/**
 * Decodes an .equatorwavetable version 1 file.
 * The caller owns the returned buffers. Call it on a worker thread, never the audio thread.
 * It returns an error for invalid headers, unsupported data, or corrupt samples.
 */
AssetDecodeResult<DecodedWavetable> decodeEquatorWavetable(
    const std::filesystem::path& file);

/**
 * Decodes the UUID and simple Region records from a .roliinstrument file.
 * The caller owns the returned paths and values. Call it on a worker thread.
 * It rejects nested trees, absolute sample paths, path traversal, and malformed records.
 */
AssetDecodeResult<DecodedInstrument> decodeRoliInstrument(
    const std::filesystem::path& file);

/**
 * Decodes a Soundpack .sfz instrument and the UUID in the .uuid file next to it.
 * It reads <group> and <region> headers and the opcodes sample, lokey, hikey, lovel, hivel, pitch_keycenter,
 * loop_start, loop_end and loop_mode=no_loop. A Region with loop points and no loop_mode loops, as in the ROLI
 * converter. Each sample must be a .flac file in the instrument folder. The caller owns the returned paths and
 * values. Call it on a worker thread. It rejects other headers and opcodes, a missing UUID, and unsafe paths.
 */
AssetDecodeResult<DecodedInstrument> decodeSfzInstrument(
    const std::filesystem::path& file);

/**
 * Decodes a plain FLAC file with no loop points. The caller owns the returned buffers.
 * Call it on a worker thread, never the audio thread. It returns an error for a missing, invalid or corrupt file.
 */
AssetDecodeResult<DecodedAudio> decodeFlacFile(const std::filesystem::path& file);

/**
 * Encodes one .equatorwavetable version 1 file with one 16-bit mono audio block.
 * id must be 32 hexadecimal digits. samples holds whole cycles of cycleLength frames, from -1 to 1.
 * Values outside that range are clipped. decodeEquatorWavetable reads the result back.
 * The caller owns the bytes. Any thread off the audio thread can call it.
 * An invalid argument throws std::invalid_argument. Allocation can throw an exception.
 */
std::vector<std::uint8_t> encodeEquatorWavetable(
    const std::string& id,
    const std::string& category,
    std::uint32_t cycleLength,
    std::uint32_t sampleRate,
    const std::vector<float>& samples);

/**
 * Encodes one .roliaudio version 1 file with 16-bit samples and no loop.
 * Each channel must have the same frame count, from 1 to the decoder limit. Values outside -1 to 1 are clipped.
 * decodeRoliAudio reads the result back. The caller owns the bytes. Any thread off the audio thread can call it.
 * An invalid argument throws std::invalid_argument. Allocation can throw an exception.
 */
std::vector<std::uint8_t> encodeRoliAudio(
    const std::vector<std::vector<float>>& channels,
    std::uint32_t sampleRate);

/**
 * Encodes one .roliinstrument version 1 file with one Region. The Region plays sampleName over all keys and
 * velocities, with its root at pitchKeyCenter and no loop. id must be 32 hexadecimal digits. sampleName must be a
 * plain file name. decodeRoliInstrument reads the result back. The caller owns the bytes. Any thread off the audio
 * thread can call it. An invalid argument throws std::invalid_argument. Allocation can throw an exception.
 */
std::vector<std::uint8_t> encodeRoliInstrument(
    const std::string& id,
    const std::string& sampleName,
    int pitchKeyCenter);
} // namespace solstice::synth
