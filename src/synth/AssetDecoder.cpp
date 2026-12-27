#include "AssetDecoder.h"

#define FLAC__NO_DLL 1
#include <juce_audio_formats/codecs/flac/all.h>
#undef FLAC__NO_DLL

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace solstice::synth
{
namespace
{
constexpr std::array<std::uint32_t, 8> kMaskTable {
    0x4B6146D4U, 0x9261F82EU, 0x36D44E00U, 0xB08618EAU,
    0x95E7150CU, 0x6BA02406U, 0x6D817EF8U, 0x51868082U
};
constexpr std::uint32_t kMaskMultiplier = 0x727AC02DU;
constexpr std::uint64_t kMaxAudioBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaxWavetableBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaxInstrumentBytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxDecodedFrames = 100'000'000U;
constexpr std::size_t kMaxDecodedSamples = 64'000'000U;
constexpr std::size_t kMaxRegions = 4096;
constexpr std::size_t kMaxProperties = 64;

template <class T>
AssetDecodeResult<T> fail(AssetDecodeError error, std::string message)
{
    return { {}, error, std::move(message) };
}

bool readFile(
    const std::filesystem::path& path,
    const std::uint64_t maxBytes,
    std::vector<std::uint8_t>& bytes,
    std::string& message)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error)
    {
        message = "The asset is not a regular file.";
        return false;
    }

    const auto size = std::filesystem::file_size(path, error);
    if (error)
    {
        message = "The asset size is unavailable.";
        return false;
    }
    if (size > maxBytes || size > std::numeric_limits<std::size_t>::max())
    {
        message = "The asset exceeds the size limit.";
        return false;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        message = "The asset cannot open for reading.";
        return false;
    }

    bytes.resize(static_cast<std::size_t>(size));
    if (!bytes.empty()
        && !input.read(
            reinterpret_cast<char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size())))
    {
        message = "The asset cannot be read completely.";
        return false;
    }
    return true;
}

class ByteReader final
{
public:
    explicit ByteReader(const std::vector<std::uint8_t>& bytes)
        : bytes_(bytes)
    {
    }

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - position_; }
    [[nodiscard]] bool finished() const noexcept { return position_ == bytes_.size(); }

    bool skip(const std::size_t count)
    {
        if (count > remaining())
            return false;
        position_ += count;
        return true;
    }

    bool byte(std::uint8_t& value)
    {
        if (remaining() < 1)
            return false;
        value = bytes_[position_++];
        return true;
    }

    bool u16(std::uint16_t& value)
    {
        std::array<std::uint8_t, 2> data {};
        if (!copy(data.data(), data.size()))
            return false;
        value = static_cast<std::uint16_t>(data[0])
            | static_cast<std::uint16_t>(data[1] << 8U);
        return true;
    }

    bool u32(std::uint32_t& value)
    {
        std::array<std::uint8_t, 4> data {};
        if (!copy(data.data(), data.size()))
            return false;
        value = static_cast<std::uint32_t>(data[0])
            | (static_cast<std::uint32_t>(data[1]) << 8U)
            | (static_cast<std::uint32_t>(data[2]) << 16U)
            | (static_cast<std::uint32_t>(data[3]) << 24U);
        return true;
    }

    bool u64(std::uint64_t& value)
    {
        std::array<std::uint8_t, 8> data {};
        if (!copy(data.data(), data.size()))
            return false;
        value = 0;
        for (std::size_t index = 0; index < data.size(); ++index)
            value |= static_cast<std::uint64_t>(data[index]) << (index * 8U);
        return true;
    }

    bool magic(const char* expected)
    {
        const auto length = std::strlen(expected);
        if (remaining() < length
            || std::memcmp(bytes_.data() + position_, expected, length) != 0)
            return false;
        position_ += length;
        return true;
    }

    bool cString(std::string& value, const std::size_t maxLength)
    {
        const auto available = std::min(remaining(), maxLength + 1U);
        const auto begin = bytes_.data() + position_;
        const auto end = begin + available;
        const auto terminator = std::find(begin, end, std::uint8_t { 0 });
        if (terminator == end || terminator == begin)
            return false;
        value.assign(reinterpret_cast<const char*>(begin), terminator - begin);
        position_ += static_cast<std::size_t>(terminator - begin) + 1U;
        return true;
    }

private:
    bool copy(void* destination, const std::size_t count)
    {
        if (count > remaining())
            return false;
        std::memcpy(destination, bytes_.data() + position_, count);
        position_ += count;
        return true;
    }

    const std::vector<std::uint8_t>& bytes_;
    std::size_t position_ = 0;
};

std::uint32_t mask(std::uint32_t wordIndex)
{
    const std::uint32_t scaled = wordIndex * kMaskMultiplier;
    return scaled ^ kMaskTable[wordIndex & 7U];
}

std::uint32_t installedMask(std::uint32_t wordIndex)
{
    // Installed 2.x assets use the low scaled bits to select the table entry.
    const std::uint32_t scaled = wordIndex * kMaskMultiplier;
    return scaled ^ kMaskTable[scaled & 7U];
}

std::int16_t signed16(const std::uint16_t value)
{
    std::int16_t result {};
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

bool validUuid(std::string_view value)
{
    if (value.size() != 32U)
        return false;
    return std::all_of(value.begin(), value.end(), [](const char character) {
        return (character >= '0' && character <= '9')
            || (character >= 'a' && character <= 'f')
            || (character >= 'A' && character <= 'F');
    });
}

std::vector<std::uint8_t> transformV2(const std::vector<std::uint8_t>& bytes)
{
    std::vector<std::uint8_t> result(bytes.size() - 16U);
    for (std::size_t logical = 0; logical < result.size(); ++logical)
    {
        const auto physical = logical + 16U;
        const auto word = mask(static_cast<std::uint32_t>(physical >> 2U));
        const auto selected = static_cast<std::uint8_t>(
            word >> (static_cast<unsigned>(physical & 3U) * 8U));
        result[logical] = static_cast<std::uint8_t>(bytes[physical] ^ selected);
    }
    return result;
}

std::vector<std::uint8_t> transformInstalledV2(
    const std::vector<std::uint8_t>& bytes)
{
    std::vector<std::uint8_t> result(bytes.size() - 16U);
    for (std::size_t logical = 0; logical < result.size(); ++logical)
    {
        const auto physical = logical + 16U;
        const auto word = installedMask(static_cast<std::uint32_t>(physical >> 2U));
        const auto selected = static_cast<std::uint8_t>(
            word >> (static_cast<unsigned>(physical & 3U) * 8U));
        result[logical] = static_cast<std::uint8_t>(bytes[physical] ^ selected);
    }
    return result;
}

bool looksLikeFlac(const std::vector<std::uint8_t>& bytes)
{
    return bytes.size() >= 4U
        && bytes[0] == 'f'
        && bytes[1] == 'L'
        && bytes[2] == 'a'
        && bytes[3] == 'C';
}

struct FlacDecodeContext
{
    const std::vector<std::uint8_t>& bytes;
    std::size_t position = 0;
    std::uint64_t expectedFrames = 0;
    std::uint64_t decodedFrames = 0;
    std::uint32_t channels = 0;
    std::uint32_t bitsPerSample = 0;
    double sampleRate = 0.0;
    std::vector<std::vector<float>> samples;
    bool failed = false;
    bool haveMetadata = false;
};

FLAC__StreamDecoderReadStatus flacReadCallback(
    const FLAC__StreamDecoder*,
    FLAC__byte buffer[],
    std::size_t* bytes,
    void* clientData)
{
    auto& context = *static_cast<FlacDecodeContext*>(clientData);
    const auto requested = *bytes;
    const auto count = std::min(requested, context.bytes.size() - context.position);
    if (count > 0U)
        std::memcpy(buffer, context.bytes.data() + context.position, count);
    context.position += count;
    *bytes = count;
    return count == 0U
        ? FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM
        : FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

FLAC__StreamDecoderSeekStatus flacSeekCallback(
    const FLAC__StreamDecoder*,
    FLAC__uint64 absoluteByteOffset,
    void* clientData)
{
    auto& context = *static_cast<FlacDecodeContext*>(clientData);
    if (absoluteByteOffset > context.bytes.size())
        return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
    context.position = static_cast<std::size_t>(absoluteByteOffset);
    return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}

FLAC__StreamDecoderTellStatus flacTellCallback(
    const FLAC__StreamDecoder*,
    FLAC__uint64* absoluteByteOffset,
    void* clientData)
{
    *absoluteByteOffset = static_cast<FLAC__uint64>(
        static_cast<FlacDecodeContext*>(clientData)->position);
    return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

FLAC__StreamDecoderLengthStatus flacLengthCallback(
    const FLAC__StreamDecoder*,
    FLAC__uint64* streamLength,
    void* clientData)
{
    *streamLength = static_cast<FLAC__uint64>(
        static_cast<FlacDecodeContext*>(clientData)->bytes.size());
    return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

FLAC__bool flacEofCallback(const FLAC__StreamDecoder*, void* clientData)
{
    const auto& context = *static_cast<FlacDecodeContext*>(clientData);
    return context.position == context.bytes.size();
}

FLAC__StreamDecoderWriteStatus flacWriteCallback(
    const FLAC__StreamDecoder*,
    const FLAC__Frame* frame,
    const FLAC__int32* const buffers[],
    void* clientData)
{
    auto& context = *static_cast<FlacDecodeContext*>(clientData);
    const auto count = static_cast<std::uint64_t>(frame->header.blocksize);
    if (!context.haveMetadata
        || context.channels == 0U
        || context.channels != frame->header.channels
        || count > context.expectedFrames
        || context.decodedFrames > context.expectedFrames - count
        || context.samples.size() != context.channels)
    {
        context.failed = true;
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }

    const auto start = static_cast<std::size_t>(context.decodedFrames);
    for (std::uint32_t channel = 0; channel < context.channels; ++channel)
    {
        const auto* input = buffers[channel];
        if (input == nullptr)
        {
            context.failed = true;
            return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
        }
        auto& output = context.samples[channel];
        for (std::size_t sample = 0; sample < static_cast<std::size_t>(count); ++sample)
            output[start + sample] = std::ldexp(
                static_cast<float>(input[sample]),
                1 - static_cast<int>(context.bitsPerSample));
    }
    context.decodedFrames += count;
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

void flacMetadataCallback(
    const FLAC__StreamDecoder*,
    const FLAC__StreamMetadata* metadata,
    void* clientData)
{
    auto& context = *static_cast<FlacDecodeContext*>(clientData);
    if (metadata->type != FLAC__METADATA_TYPE_STREAMINFO)
        return;
    const auto& info = metadata->data.stream_info;
    context.expectedFrames = info.total_samples;
    context.channels = info.channels;
    context.bitsPerSample = info.bits_per_sample;
    context.sampleRate = info.sample_rate;
    if (context.expectedFrames == 0U
        || context.expectedFrames > kMaxDecodedFrames
        || context.channels == 0U
        || context.channels > 8U
        || context.expectedFrames > kMaxDecodedSamples / context.channels
        || context.bitsPerSample == 0U
        || context.bitsPerSample > 32U
        || context.sampleRate <= 0.0
        || context.sampleRate > 384'000.0)
    {
        context.failed = true;
        return;
    }
    context.samples.resize(context.channels);
    for (auto& channel : context.samples)
        channel.resize(static_cast<std::size_t>(context.expectedFrames));
    context.haveMetadata = true;
}

void flacErrorCallback(
    const FLAC__StreamDecoder*,
    FLAC__StreamDecoderErrorStatus,
    void* clientData)
{
    static_cast<FlacDecodeContext*>(clientData)->failed = true;
}

AssetDecodeResult<DecodedAudio> decodeFlac(
    const std::vector<std::uint8_t>& bytes,
    const std::uint64_t loopStart,
    const std::uint64_t loopEnd)
{
    auto decoder = std::unique_ptr<
        FLAC__StreamDecoder,
        decltype(&FLAC__stream_decoder_delete)>(
            FLAC__stream_decoder_new(),
            FLAC__stream_decoder_delete);
    if (!decoder)
        return fail<DecodedAudio>(
            AssetDecodeError::DecodeFailed,
            "The FLAC decoder cannot start.");

    FlacDecodeContext context { bytes };
    const auto init = FLAC__stream_decoder_init_stream(
        decoder.get(),
        flacReadCallback,
        flacSeekCallback,
        flacTellCallback,
        flacLengthCallback,
        flacEofCallback,
        flacWriteCallback,
        flacMetadataCallback,
        flacErrorCallback,
        &context);
    if (init != FLAC__STREAM_DECODER_INIT_STATUS_OK)
        return fail<DecodedAudio>(
            AssetDecodeError::DecodeFailed,
            "The FLAC payload cannot open.");

    FLAC__stream_decoder_process_until_end_of_stream(decoder.get());
    if (context.failed
        || !context.haveMetadata
        || context.decodedFrames != context.expectedFrames
        || FLAC__stream_decoder_get_state(decoder.get())
            != FLAC__STREAM_DECODER_END_OF_STREAM)
    {
        return fail<DecodedAudio>(
            AssetDecodeError::DecodeFailed,
            "The FLAC payload cannot decode completely.");
    }
    if (loopStart > context.expectedFrames
        || loopEnd > context.expectedFrames
        || loopStart > loopEnd)
    {
        return fail<DecodedAudio>(
            AssetDecodeError::OutOfBounds,
            "The loop points exceed the audio.");
    }

    DecodedAudio result;
    result.version = 2;
    result.bitsPerSample = context.bitsPerSample;
    result.sampleRate = context.sampleRate;
    result.loopStart = loopStart;
    result.loopEnd = loopEnd;
    result.channels = std::move(context.samples);
    return { std::move(result), AssetDecodeError::None, {} };
}

std::string lowercaseExtension(const std::filesystem::path& path)
{
    auto extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return extension;
}

bool confinedPath(
    const std::filesystem::path& instrumentFile,
    const std::filesystem::path& sampleName,
    std::string_view extension,
    std::filesystem::path& resolved)
{
    if (sampleName.empty()
        || sampleName.is_absolute()
        || sampleName.has_root_name()
        || sampleName.has_root_directory()
        || sampleName.has_parent_path()
        || lowercaseExtension(sampleName) != extension)
        return false;

    std::error_code error;
    if (!instrumentFile.has_parent_path())
        return false;
    // Windows trims the last component's trailing space. Keep the filename
    // until after the path is absolute so that the folder name stays intact.
    const auto absoluteInstrumentParent = std::filesystem::absolute(
        instrumentFile, error).parent_path();
    if (error || !absoluteInstrumentParent.is_absolute())
        return false;
    const auto root = std::filesystem::weakly_canonical(
        absoluteInstrumentParent, error);
    if (error || root.empty() || !root.is_absolute())
        return false;
    const auto candidate = std::filesystem::weakly_canonical(root / sampleName, error);
    if (error)
        return false;

    auto expected = root.begin();
    for (auto actual = candidate.begin(); expected != root.end(); ++expected, ++actual)
    {
        if (actual == candidate.end() || *actual != *expected)
            return false;
    }
    resolved = candidate;
    return true;
}

bool readPropertyValue(ByteReader& reader, InstrumentProperty& value)
{
    std::uint8_t length = 0;
    std::uint8_t marker = 0;
    if (!reader.byte(length) || length == 0U || !reader.byte(marker))
        return false;

    const auto payloadLength = static_cast<std::size_t>(length - 1U);
    switch (marker)
    {
    case 1:
    {
        if (payloadLength != 4U)
            return false;
        std::uint32_t bits = 0;
        if (!reader.u32(bits))
            return false;
        value.type = InstrumentPropertyType::Integer;
        value.integer = bits < 0x80000000U
            ? static_cast<std::int64_t>(bits)
            : static_cast<std::int64_t>(bits) - 0x100000000LL;
        return true;
    }
    case 2:
    case 3:
        if (payloadLength != 0U)
            return false;
        value.type = InstrumentPropertyType::Boolean;
        value.boolean = marker == 2;
        return true;
    case 4:
    {
        if (payloadLength != 8U)
            return false;
        std::uint64_t bits = 0;
        if (!reader.u64(bits))
            return false;
        value.type = InstrumentPropertyType::Double;
        std::memcpy(&value.number, &bits, sizeof(value.number));
        return std::isfinite(value.number);
    }
    case 5:
    {
        if (payloadLength == 0U || payloadLength > 4096U)
            return false;
        if (!reader.cString(value.text, payloadLength - 1U))
            return false;
        value.type = InstrumentPropertyType::String;
        return true;
    }
    case 6:
    {
        if (payloadLength != 8U)
            return false;
        std::uint64_t bits = 0;
        if (!reader.u64(bits))
            return false;
        std::int64_t integer = 0;
        std::memcpy(&integer, &bits, sizeof(integer));
        value.type = InstrumentPropertyType::Integer;
        value.integer = integer;
        return true;
    }
    case 9:
        return false;
    default:
        return false;
    }
}

bool integerProperty(
    const std::map<std::string, InstrumentProperty>& properties,
    const std::string& name,
    const std::int64_t minimum,
    const std::int64_t maximum,
    std::int64_t& value)
{
    const auto property = properties.find(name);
    if (property == properties.end()
        || property->second.type != InstrumentPropertyType::Integer
        || property->second.integer < minimum
        || property->second.integer > maximum)
        return false;
    value = property->second.integer;
    return true;
}

bool doubleProperty(
    const std::map<std::string, InstrumentProperty>& properties,
    const std::string& name,
    const double minimum,
    const double maximum,
    double& value)
{
    const auto property = properties.find(name);
    if (property == properties.end()
        || property->second.type != InstrumentPropertyType::Double
        || property->second.number < minimum
        || property->second.number > maximum)
        return false;
    value = property->second.number;
    return true;
}

bool optionalIntegerProperty(
    const std::map<std::string, InstrumentProperty>& properties,
    const std::string& name,
    const std::int64_t minimum,
    const std::int64_t maximum,
    std::int64_t& value)
{
    return properties.find(name) == properties.end()
        || integerProperty(properties, name, minimum, maximum, value);
}

bool optionalDoubleProperty(
    const std::map<std::string, InstrumentProperty>& properties,
    const std::string& name,
    const double minimum,
    const double maximum,
    double& value)
{
    return properties.find(name) == properties.end()
        || doubleProperty(properties, name, minimum, maximum, value);
}
} // namespace

AssetDecodeResult<DecodedAudio> decodeRoliAudio(const std::filesystem::path& file)
{
    std::vector<std::uint8_t> bytes;
    std::string message;
    if (!readFile(file, kMaxAudioBytes, bytes, message))
        return fail<DecodedAudio>(AssetDecodeError::Io, std::move(message));

    ByteReader reader(bytes);
    std::uint32_t version = 0;
    if (!reader.magic("ROLI") || !reader.u32(version))
        return fail<DecodedAudio>(AssetDecodeError::InvalidFormat, "The ROLI audio header is invalid.");

    if (version == 1U)
    {
        std::uint32_t channelCount = 0;
        std::uint32_t bitsPerSample = 0;
        std::uint32_t sampleRate = 0;
        std::uint64_t frameCount = 0;
        std::uint64_t loopStart = 0;
        std::uint32_t loopStart32 = 0;
        std::uint32_t loopEnd = 0;
        if (!reader.u32(channelCount)
            || !reader.u32(bitsPerSample)
            || !reader.u32(sampleRate)
            || !reader.u64(frameCount)
            || !reader.u32(loopStart32)
            || !reader.u32(loopEnd))
        {
            return fail<DecodedAudio>(
                AssetDecodeError::OutOfBounds,
                "The ROLI audio version 1 header is incomplete.");
        }
        loopStart = loopStart32;
        if (channelCount == 0U
            || channelCount > 8U
            || bitsPerSample != 16U
            || sampleRate == 0U
            || sampleRate > 384'000U
            || frameCount == 0U
            || frameCount > kMaxDecodedFrames
            || loopStart > frameCount
            || loopEnd > frameCount
            || loopStart > loopEnd)
        {
            return fail<DecodedAudio>(
                AssetDecodeError::InvalidFormat,
                "The ROLI audio version 1 metadata is invalid.");
        }
        if (frameCount != 0U
            && (frameCount > std::numeric_limits<std::size_t>::max() / channelCount
                || reader.remaining() != frameCount * channelCount * 2U))
        {
            return fail<DecodedAudio>(
                AssetDecodeError::OutOfBounds,
                "The ROLI audio version 1 sample count is invalid.");
        }

        DecodedAudio result;
        result.version = version;
        result.bitsPerSample = bitsPerSample;
        result.sampleRate = sampleRate;
        result.loopStart = loopStart;
        result.loopEnd = loopEnd;
        result.channels.resize(channelCount);
        for (auto& channel : result.channels)
            channel.resize(static_cast<std::size_t>(frameCount));
        for (std::size_t frame = 0; frame < static_cast<std::size_t>(frameCount); ++frame)
        {
            const auto maskWord = static_cast<std::uint16_t>(
                mask(static_cast<std::uint32_t>(frame)) >> 16U);
            for (auto& channel : result.channels)
            {
                std::uint16_t encoded = 0;
                if (!reader.u16(encoded))
                    return fail<DecodedAudio>(
                        AssetDecodeError::OutOfBounds,
                        "The ROLI audio sample data is incomplete.");
                channel[frame] = static_cast<float>(signed16(encoded ^ maskWord)) / 32768.0F;
            }
        }
        return { std::move(result), AssetDecodeError::None, {} };
    }

    if (version == 2U)
    {
        std::uint32_t loopStart = 0;
        std::uint32_t loopEnd = 0;
        if (!reader.u32(loopStart) || !reader.u32(loopEnd) || bytes.size() <= 16U)
            return fail<DecodedAudio>(
                AssetDecodeError::OutOfBounds,
                "The ROLI audio version 2 header is incomplete.");

        const auto payload = transformV2(bytes);
        if (looksLikeFlac(payload))
        {
            const auto decoded = decodeFlac(payload, loopStart, loopEnd);
            if (decoded.ok())
                return decoded;
        }

        const auto installedPayload = transformInstalledV2(bytes);
        if (looksLikeFlac(installedPayload))
            return decodeFlac(installedPayload, loopStart, loopEnd);
        return fail<DecodedAudio>(
            AssetDecodeError::DecodeFailed,
            "The ROLI audio version 2 payload is not FLAC.");
    }

    return fail<DecodedAudio>(
        AssetDecodeError::Unsupported,
        "The ROLI audio version is not supported.");
}

AssetDecodeResult<DecodedWavetable> decodeEquatorWavetable(
    const std::filesystem::path& file)
{
    std::vector<std::uint8_t> bytes;
    std::string message;
    if (!readFile(file, kMaxWavetableBytes, bytes, message))
        return fail<DecodedWavetable>(AssetDecodeError::Io, std::move(message));

    ByteReader reader(bytes);
    std::uint32_t outerVersion = 0;
    std::uint32_t formatFlag = 0;
    std::uint32_t firstBlockFrames = 0;
    std::string id;
    std::string category;
    if (!reader.magic("ROLI")
        || !reader.u32(outerVersion)
        || !reader.cString(id, 64U)
        || !validUuid(id)
        || !reader.u32(formatFlag)
        || formatFlag != 1U
        || !reader.cString(category, 256U)
        || !reader.u32(firstBlockFrames)
        || firstBlockFrames == 0U
        || firstBlockFrames > kMaxDecodedFrames)
    {
        return fail<DecodedWavetable>(
            AssetDecodeError::InvalidFormat,
            "The Equator wavetable header is invalid.");
    }

    if (outerVersion != 1U)
        return fail<DecodedWavetable>(
            AssetDecodeError::InvalidFormat,
            "The Equator wavetable audio header is invalid.");

    DecodedWavetable result;
    result.id = std::move(id);
    result.category = std::move(category);
    result.cycleLength = firstBlockFrames;
    std::size_t blockIndex = 0;
    std::size_t tableBytes = 0;
    while (!reader.finished())
    {
        // Some Glitch files repeat the entire table with a new UUID after the audio.
        if (blockIndex > 0 && reader.remaining() >= tableBytes)
        {
            const auto* next = bytes.data() + reader.position();
            constexpr std::size_t uuidStart = 8, uuidEnd = uuidStart + 32;
            if (std::memcmp(next, bytes.data(), uuidStart) == 0
                && validUuid({reinterpret_cast<const char*>(next + uuidStart), 32})
                && std::memcmp(next + uuidEnd, bytes.data() + uuidEnd, tableBytes - uuidEnd) == 0)
            {
                reader.skip(tableBytes);
                continue;
            }
        }
        std::uint32_t audioVersion = 0;
        std::uint32_t channelCount = 0;
        std::uint32_t bitsPerSample = 0;
        std::uint32_t sampleRate = 0;
        std::uint32_t blockFrames = 0;
        std::uint32_t loopStart = 0;
        std::uint32_t loopEnd = 0;
        std::uint32_t reserved = 0;
        if (!reader.magic("ROLI")
            || !reader.u32(audioVersion)
            || !reader.u32(channelCount)
            || !reader.u32(bitsPerSample)
            || !reader.u32(sampleRate)
            || !reader.u32(blockFrames)
            || !reader.u32(loopStart)
            || !reader.u32(loopEnd)
            || !reader.u32(reserved)
            || audioVersion != 1U
            || channelCount != 1U
            || bitsPerSample != 16U
            || sampleRate == 0U
            || sampleRate > 384'000U
            || blockFrames == 0U
            || blockFrames > kMaxDecodedFrames
            || loopStart != 0U
            || loopEnd != 0U
            || reserved != 0U
            || reader.remaining() < static_cast<std::size_t>(blockFrames) * 2U)
        {
            return fail<DecodedWavetable>(
                AssetDecodeError::InvalidFormat,
                "The Equator wavetable audio block is invalid.");
        }
        if (blockIndex == 0)
        {
            result.bitsPerSample = bitsPerSample;
            result.sampleRate = sampleRate;
        }
        else if (result.bitsPerSample != bitsPerSample || result.sampleRate != sampleRate)
        {
            return fail<DecodedWavetable>(
                AssetDecodeError::InvalidFormat,
                "The Equator wavetable audio blocks do not match.");
        }
        if (result.samples.size() > std::numeric_limits<std::size_t>::max() - blockFrames)
            return fail<DecodedWavetable>(
                AssetDecodeError::OutOfBounds,
                "The Equator wavetable sample count is invalid.");
        result.samples.reserve(result.samples.size() + blockFrames);
        for (std::size_t frame = 0; frame < blockFrames; ++frame)
        {
            std::uint16_t encoded = 0;
            if (!reader.u16(encoded))
                return fail<DecodedWavetable>(
                    AssetDecodeError::OutOfBounds,
                    "The Equator wavetable sample data is incomplete.");
            const auto key = static_cast<std::uint16_t>(
                installedMask(static_cast<std::uint32_t>(frame)) >> 16U);
            result.samples.push_back(
                static_cast<float>(signed16(encoded ^ key)) / 32768.0F);
        }
        ++blockIndex;
        tableBytes = reader.position();
    }
    if (blockIndex == 0 || result.samples.size() % result.cycleLength != 0U)
    {
        return fail<DecodedWavetable>(
            AssetDecodeError::OutOfBounds,
            "The Equator wavetable cycle length is invalid.");
    }
    return { std::move(result), AssetDecodeError::None, {} };
}

namespace
{
// Validates one Region from its properties. A .roliinstrument and an .sfz file use the same property names.
AssetDecodeResult<InstrumentRegion> regionFromProperties(
    const std::filesystem::path& file,
    const std::map<std::string, InstrumentProperty>& properties,
    std::string_view sampleExtension)
{
    const auto sample = properties.find("sample");
    std::int64_t lowKey = 0;
    std::int64_t highKey = 0;
    std::int64_t pitchKeyCenter = 0;
    std::int64_t loopMode = 0;
    if (sample == properties.end()
        || sample->second.type != InstrumentPropertyType::String
        || !integerProperty(properties, "lokey", 0, 127, lowKey)
        || !integerProperty(properties, "hikey", 0, 127, highKey)
        || !integerProperty(properties, "pitch_keycenter", 0, 127, pitchKeyCenter)
        || !integerProperty(properties, "loop_mode", 0, 3, loopMode)
        || lowKey > highKey)
    {
        return fail<InstrumentRegion>(
            AssetDecodeError::InvalidFormat,
            "The ROLI instrument Region values are invalid.");
    }

    InstrumentRegion region;
    region.properties = properties;
    region.sampleName = sample->second.text;
    if (!confinedPath(file, sample->second.text, sampleExtension, region.sampleFile))
        return fail<InstrumentRegion>(
            AssetDecodeError::PathEscape,
            "The Region sample path leaves the instrument folder.");
    region.lowKey = static_cast<std::int32_t>(lowKey);
    region.highKey = static_cast<std::int32_t>(highKey);
    region.pitchKeyCenter = static_cast<std::int32_t>(pitchKeyCenter);
    region.loopMode = static_cast<std::int32_t>(loopMode);

    std::int64_t lowVelocity = 0;
    std::int64_t highVelocity = 127;
    std::int64_t tune = 0;
    std::int64_t transpose = 0;
    std::int64_t offset = 0;
    std::int64_t loopCrossfadeMode = 0;
    std::int64_t loopCrossfadeLength = 0;
    std::int64_t sequencePosition = 0;
    std::int64_t sequenceLength = 0;
    std::int64_t roundRobinGroup = 0;
    std::int64_t roundRobinPosition = 0;
    std::int64_t roundRobinLength = 0;
    double volume = 0.0;
    double pan = 0.0;
    double lowRandom = 0.0;
    double highRandom = 1.0;
    const auto layer = properties.find("layer_name");
    if ((layer != properties.end()
            && layer->second.type != InstrumentPropertyType::String)
        || !optionalIntegerProperty(properties, "lovel", 0, 127, lowVelocity)
        || !optionalIntegerProperty(properties, "hivel", 0, 127, highVelocity)
        || !optionalIntegerProperty(properties, "tune", -10'000, 10'000, tune)
        || !optionalIntegerProperty(properties, "transpose", -127, 127, transpose)
        || !optionalIntegerProperty(
            properties,
            "offset",
            0,
            std::numeric_limits<std::int64_t>::max(),
            offset)
        || !optionalDoubleProperty(properties, "volume", -144.0, 48.0, volume)
        || !optionalDoubleProperty(properties, "pan", -100.0, 100.0, pan)
        || !optionalIntegerProperty(
            properties,
            "loop_crossfade_mode",
            0,
            3,
            loopCrossfadeMode)
        || !optionalIntegerProperty(
            properties,
            "loop_crossfade_length",
            0,
            std::numeric_limits<std::int64_t>::max(),
            loopCrossfadeLength)
        || !optionalIntegerProperty(
            properties,
            "seq_position",
            0,
            65'535,
            sequencePosition)
        || !optionalIntegerProperty(
            properties,
            "seq_length",
            0,
            65'535,
            sequenceLength)
        || !optionalIntegerProperty(
            properties,
            "rr_group",
            0,
            65'535,
            roundRobinGroup)
        || !optionalIntegerProperty(
            properties,
            "rr_position",
            0,
            65'535,
            roundRobinPosition)
        || !optionalIntegerProperty(
            properties,
            "rr_length",
            0,
            65'535,
            roundRobinLength)
        || !optionalDoubleProperty(properties, "lorand", 0.0, 1.0, lowRandom)
        || !optionalDoubleProperty(properties, "hirand", 0.0, 1.0, highRandom)
        || lowVelocity > highVelocity
        || lowRandom > highRandom)
    {
        return fail<InstrumentRegion>(
            AssetDecodeError::InvalidFormat,
            "The ROLI instrument Region scalar values are invalid.");
    }
    region.lowVelocity = static_cast<std::int32_t>(lowVelocity);
    region.highVelocity = static_cast<std::int32_t>(highVelocity);
    region.tune = static_cast<std::int32_t>(tune);
    region.transpose = static_cast<std::int32_t>(transpose);
    region.volume = volume;
    region.pan = pan;
    region.offset = static_cast<std::uint64_t>(offset);
    region.loopCrossfadeMode = static_cast<std::int32_t>(loopCrossfadeMode);
    region.loopCrossfadeLength = static_cast<std::uint64_t>(loopCrossfadeLength);
    region.sequencePosition = static_cast<std::int32_t>(sequencePosition);
    region.sequenceLength = static_cast<std::int32_t>(sequenceLength);
    region.roundRobinGroup = static_cast<std::int32_t>(roundRobinGroup);
    region.roundRobinPosition = static_cast<std::int32_t>(roundRobinPosition);
    region.roundRobinLength = static_cast<std::int32_t>(roundRobinLength);
    region.lowRandom = lowRandom;
    region.highRandom = highRandom;
    if (layer != properties.end())
        region.layerName = layer->second.text;

    std::int64_t loopStart = 0;
    std::int64_t loopEnd = 0;
    std::int64_t end = 0;
    const bool hasLoopStart = properties.find("loop_start") != properties.end();
    const bool hasLoopEnd = properties.find("loop_end") != properties.end();
    const bool hasEnd = properties.find("end") != properties.end();
    if (hasLoopStart != hasLoopEnd
        || (hasLoopStart
            && (!integerProperty(
                    properties,
                    "loop_start",
                    0,
                    std::numeric_limits<std::int64_t>::max(),
                    loopStart)
                || !integerProperty(
                    properties,
                    "loop_end",
                    0,
                    std::numeric_limits<std::int64_t>::max(),
                    loopEnd)
                || loopStart > loopEnd)))
    {
        return fail<InstrumentRegion>(
            AssetDecodeError::InvalidFormat,
            "The Region loop points are invalid.");
    }
    if (hasEnd
        && !integerProperty(
            properties,
            "end",
            0,
            std::numeric_limits<std::int64_t>::max(),
            end))
    {
        return fail<InstrumentRegion>(
            AssetDecodeError::InvalidFormat,
            "The Region end point is invalid.");
    }
    if (hasEnd && hasLoopEnd && loopEnd > end)
        return fail<InstrumentRegion>(
            AssetDecodeError::InvalidFormat,
            "The Region loop point exceeds the end point.");

    region.loopStart = static_cast<std::uint64_t>(loopStart);
    region.loopEnd = static_cast<std::uint64_t>(loopEnd);
    region.end = static_cast<std::uint64_t>(end);
    return { std::move(region), AssetDecodeError::None, {} };
}
} // namespace

AssetDecodeResult<DecodedInstrument> decodeRoliInstrument(
    const std::filesystem::path& file)
{
    std::vector<std::uint8_t> bytes;
    std::string message;
    if (!readFile(file, kMaxInstrumentBytes, bytes, message))
        return fail<DecodedInstrument>(AssetDecodeError::Io, std::move(message));

    ByteReader reader(bytes);
    std::uint32_t version = 0;
    std::string uuid;
    if (!reader.magic("ROLI")
        || !reader.u32(version)
        || (version != 1U && version != 2U)
        || !reader.cString(uuid, 64U)
        || !validUuid(uuid))
    {
        return fail<DecodedInstrument>(
            AssetDecodeError::InvalidFormat,
            "The ROLI instrument header is invalid.");
    }

    std::uint32_t kind = 0;
    if (version == 2U && (!reader.u32(kind) || !reader.skip(12U)))
        return fail<DecodedInstrument>(
            AssetDecodeError::OutOfBounds,
            "The ROLI instrument version 2 header is incomplete.");

    DecodedInstrument result;
    result.version = version;
    result.granular = kind == 1U;
    result.uuid = std::move(uuid);
    static const auto allowedProperty = [](const std::string& name) {
        return name == "sample"
            || name == "lokey"
            || name == "hikey"
            || name == "lovel"
            || name == "hivel"
            || name == "pitch_keycenter"
            || name == "tune"
            || name == "transpose"
            || name == "volume"
            || name == "pan"
            || name == "offset"
            || name == "loop_mode"
            || name == "loop_start"
            || name == "loop_end"
            || name == "end"
            || name == "loop_crossfade_mode"
            || name == "loop_crossfade_length"
            || name == "seq_position"
            || name == "seq_length"
            || name == "rr_group"
            || name == "rr_position"
            || name == "rr_length"
            || name == "lorand"
            || name == "hirand"
            || name == "layer_name";
    };

    while (!reader.finished())
    {
        if (result.regions.size() >= kMaxRegions)
            return fail<DecodedInstrument>(
                AssetDecodeError::OutOfBounds,
                "The ROLI instrument has too many Regions.");

        std::uint32_t nodeKind = 0;
        std::uint8_t nodeVersion = 0;
        std::uint8_t propertyCount = 0;
        std::string nodeType;
        if (!reader.u32(nodeKind)
            || nodeKind != 4U
            || !reader.cString(nodeType, 64U)
            || nodeType != "Region"
            || !reader.byte(nodeVersion)
            || nodeVersion != 1U
            || !reader.byte(propertyCount)
            || propertyCount == 0U
            || propertyCount > kMaxProperties)
        {
            return fail<DecodedInstrument>(
                AssetDecodeError::InvalidFormat,
                "The ROLI instrument Region header is invalid.");
        }

        std::map<std::string, InstrumentProperty> properties;
        for (std::uint8_t index = 0; index < propertyCount; ++index)
        {
            std::string name;
            std::uint8_t present = 0;
            InstrumentProperty value;
            if (!reader.cString(name, 128U)
                || !allowedProperty(name)
                || !reader.byte(present)
                || present != 1U
                || !readPropertyValue(reader, value)
                || !properties.emplace(std::move(name), std::move(value)).second)
            {
                return fail<DecodedInstrument>(
                    AssetDecodeError::InvalidFormat,
                    "The ROLI instrument Region property is invalid.");
            }
        }

        std::uint8_t childCount = 0;
        if (!reader.byte(childCount) || childCount != 0U)
            return fail<DecodedInstrument>(
                AssetDecodeError::Unsupported,
                "Nested ROLI instrument Regions are not supported.");

        auto region = regionFromProperties(file, properties, ".roliaudio");
        if (!region.ok())
            return fail<DecodedInstrument>(region.error, std::move(region.message));
        result.regions.push_back(std::move(region.value));
    }

    if (result.regions.empty())
        return fail<DecodedInstrument>(
            AssetDecodeError::InvalidFormat,
            "The ROLI instrument contains no Regions.");
    return { std::move(result), AssetDecodeError::None, {} };
}

AssetDecodeResult<DecodedInstrument> decodeSfzInstrument(
    const std::filesystem::path& file)
{
    std::vector<std::uint8_t> uuidBytes;
    std::string message;
    auto uuidFile = file;
    uuidFile.replace_extension(".uuid");
    if (!readFile(uuidFile, 1024U, uuidBytes, message))
        return fail<DecodedInstrument>(AssetDecodeError::Io, "The SFZ instrument has no UUID file.");
    std::string uuid(uuidBytes.begin(), uuidBytes.end());
    const auto first = uuid.find_first_not_of(std::string_view(" \t\r\n\0", 5));
    const auto last = uuid.find_last_not_of(std::string_view(" \t\r\n\0", 5));
    uuid = first == std::string::npos ? std::string() : uuid.substr(first, last - first + 1U);
    if (!validUuid(uuid))
        return fail<DecodedInstrument>(AssetDecodeError::InvalidFormat, "The SFZ instrument UUID is invalid.");

    std::vector<std::uint8_t> bytes;
    if (!readFile(file, kMaxInstrumentBytes, bytes, message))
        return fail<DecodedInstrument>(AssetDecodeError::Io, std::move(message));

    using Properties = std::map<std::string, InstrumentProperty>;
    Properties group;
    std::vector<Properties> regions;
    Properties* target = nullptr;
    const std::string text(bytes.begin(), bytes.end());
    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        auto lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string::npos)
            lineEnd = text.size();
        auto line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1U;
        if (const auto comment = line.find("//"); comment != std::string::npos)
            line.resize(comment);
        std::size_t at = 0;
        while (true)
        {
            at = line.find_first_not_of(" \t\r", at);
            if (at == std::string::npos)
                break;
            if (line[at] == '<')
            {
                const auto close = line.find('>', at);
                if (close == std::string::npos)
                    return fail<DecodedInstrument>(AssetDecodeError::InvalidFormat, "An SFZ header is incomplete.");
                const auto header = line.substr(at, close + 1U - at);
                at = close + 1U;
                if (header == "<group>")
                {
                    group.clear();
                    target = &group;
                }
                else if (header == "<region>")
                {
                    if (regions.size() >= kMaxRegions)
                        return fail<DecodedInstrument>(AssetDecodeError::OutOfBounds, "The SFZ instrument has too many Regions.");
                    regions.push_back(group);
                    target = &regions.back();
                }
                else
                {
                    return fail<DecodedInstrument>(AssetDecodeError::Unsupported, "The SFZ header " + header + " is not supported.");
                }
                continue;
            }
            const auto equals = line.find('=', at);
            if (equals == std::string::npos || target == nullptr)
                return fail<DecodedInstrument>(AssetDecodeError::InvalidFormat, "An SFZ opcode is invalid.");
            const auto name = line.substr(at, equals - at);
            // A sample name can contain spaces, so it continues to the end of the line.
            const auto valueEnd = name == "sample" ? line.find_last_not_of(" \t\r") + 1U
                                                   : std::min(line.find_first_of(" \t\r", equals), line.size());
            const auto value = line.substr(equals + 1U, valueEnd - equals - 1U);
            at = valueEnd;
            InstrumentProperty property;
            if (name == "sample")
            {
                property.type = InstrumentPropertyType::String;
                property.text = value;
            }
            else if (name == "loop_mode")
            {
                if (value != "no_loop")
                    return fail<DecodedInstrument>(AssetDecodeError::Unsupported, "The SFZ loop_mode " + value + " is not supported.");
                property.integer = 0;
            }
            else if (name == "lokey" || name == "hikey" || name == "lovel" || name == "hivel"
                     || name == "pitch_keycenter" || name == "loop_start" || name == "loop_end")
            {
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), property.integer);
                if (value.empty() || parsed.ec != std::errc() || parsed.ptr != value.data() + value.size())
                    return fail<DecodedInstrument>(AssetDecodeError::InvalidFormat, "The SFZ opcode " + name + " has an invalid value.");
            }
            else
            {
                return fail<DecodedInstrument>(AssetDecodeError::Unsupported, "The SFZ opcode " + name + " is not supported.");
            }
            (*target)[name] = std::move(property);
        }
    }
    if (regions.empty())
        return fail<DecodedInstrument>(AssetDecodeError::InvalidFormat, "The SFZ instrument contains no Regions.");

    DecodedInstrument result;
    result.uuid = std::move(uuid);
    for (auto& properties : regions)
    {
        const auto setDefault = [&properties] (const char* name, std::int64_t value)
        {
            InstrumentProperty property;
            property.integer = value;
            properties.emplace(name, property);
        };
        setDefault("lokey", 0);
        setDefault("hikey", 127);
        setDefault("pitch_keycenter", 60);
        // The ROLI converter writes loop_mode 2 when an SFZ Region has loop points and no loop_mode.
        setDefault("loop_mode", properties.count("loop_start") != 0U ? 2 : 0);
        auto region = regionFromProperties(file, properties, ".flac");
        if (!region.ok())
            return fail<DecodedInstrument>(region.error, std::move(region.message));
        result.regions.push_back(std::move(region.value));
    }
    return { std::move(result), AssetDecodeError::None, {} };
}

AssetDecodeResult<DecodedAudio> decodeFlacFile(const std::filesystem::path& file)
{
    std::vector<std::uint8_t> bytes;
    std::string message;
    if (!readFile(file, kMaxAudioBytes, bytes, message))
        return fail<DecodedAudio>(AssetDecodeError::Io, std::move(message));
    if (!looksLikeFlac(bytes))
        return fail<DecodedAudio>(AssetDecodeError::InvalidFormat, "The file is not FLAC audio.");
    return decodeFlac(bytes, 0U, 0U);
}
namespace
{
class ByteWriter final
{
public:
    void text(std::string_view value)
    {
        bytes.insert(bytes.end(), value.begin(), value.end());
    }

    void cString(std::string_view value)
    {
        text(value);
        bytes.push_back(0U);
    }

    void byte(std::uint8_t value) { bytes.push_back(value); }

    void u16(std::uint16_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
    }

    void u32(std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32U; shift += 8U)
            bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }

    void u64(std::uint64_t value)
    {
        u32(static_cast<std::uint32_t>(value & 0xFFFFFFFFU));
        u32(static_cast<std::uint32_t>(value >> 32U));
    }

    std::vector<std::uint8_t> bytes;
};

std::uint16_t encodedSample(float value, std::uint16_t key)
{
    const auto clipped = std::clamp(std::isfinite(value) ? value : 0.0F, -1.0F, 32767.0F / 32768.0F);
    const auto integer = static_cast<std::int16_t>(std::lround(clipped * 32768.0F));
    std::uint16_t bits {};
    std::memcpy(&bits, &integer, sizeof(bits));
    return static_cast<std::uint16_t>(bits ^ key);
}

bool plainFileName(const std::string& name)
{
    return !name.empty() && name.size() < 256U && name.find_first_of("/\\:\"<>|?*") == std::string::npos
        && name != "." && name != "..";
}
} // namespace

std::vector<std::uint8_t> encodeEquatorWavetable(
    const std::string& id,
    const std::string& category,
    const std::uint32_t cycleLength,
    const std::uint32_t sampleRate,
    const std::vector<float>& samples)
{
    if (!validUuid(id) || category.find('\0') != std::string::npos || category.size() > 255U || cycleLength == 0U
        || samples.empty() || samples.size() % cycleLength != 0U || samples.size() > kMaxDecodedFrames
        || sampleRate == 0U || sampleRate > 384'000U)
        throw std::invalid_argument("The wavetable cannot be encoded.");

    ByteWriter writer;
    writer.text("ROLI");
    writer.u32(1U);
    writer.cString(id);
    writer.u32(1U);
    writer.cString(category);
    writer.u32(cycleLength);
    writer.text("ROLI");
    writer.u32(1U);
    writer.u32(1U);
    writer.u32(16U);
    writer.u32(sampleRate);
    writer.u32(static_cast<std::uint32_t>(samples.size()));
    writer.u32(0U);
    writer.u32(0U);
    writer.u32(0U);
    for (std::size_t frame = 0; frame < samples.size(); ++frame)
        writer.u16(encodedSample(samples[frame],
                                 static_cast<std::uint16_t>(installedMask(static_cast<std::uint32_t>(frame)) >> 16U)));
    return std::move(writer.bytes);
}

std::vector<std::uint8_t> encodeRoliAudio(
    const std::vector<std::vector<float>>& channels,
    const std::uint32_t sampleRate)
{
    if (channels.empty() || channels.size() > 8U || channels.front().empty()
        || channels.front().size() > kMaxDecodedFrames || sampleRate == 0U || sampleRate > 384'000U
        || std::any_of(channels.begin(), channels.end(),
                       [&channels](const auto& channel) { return channel.size() != channels.front().size(); }))
        throw std::invalid_argument("The audio cannot be encoded.");

    const auto frames = channels.front().size();
    ByteWriter writer;
    writer.bytes.reserve(36U + frames * channels.size() * 2U);
    writer.text("ROLI");
    writer.u32(1U);
    writer.u32(static_cast<std::uint32_t>(channels.size()));
    writer.u32(16U);
    writer.u32(sampleRate);
    writer.u64(frames);
    writer.u32(0U);
    writer.u32(0U);
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        const auto key = static_cast<std::uint16_t>(mask(static_cast<std::uint32_t>(frame)) >> 16U);
        for (const auto& channel : channels)
            writer.u16(encodedSample(channel[frame], key));
    }
    return std::move(writer.bytes);
}

std::vector<std::uint8_t> encodeRoliInstrument(
    const std::string& id,
    const std::string& sampleName,
    const int pitchKeyCenter)
{
    if (!validUuid(id) || !plainFileName(sampleName) || sampleName.size() > 250U || pitchKeyCenter < 0
        || pitchKeyCenter > 127)
        throw std::invalid_argument("The instrument cannot be encoded.");

    ByteWriter writer;
    writer.text("ROLI");
    writer.u32(1U);
    writer.cString(id);
    writer.u32(4U);
    writer.cString("Region");
    writer.byte(1U);
    writer.byte(5U);
    writer.cString("sample");
    writer.byte(1U);
    writer.byte(static_cast<std::uint8_t>(sampleName.size() + 2U));
    writer.byte(5U);
    writer.cString(sampleName);
    const auto integer = [&writer](std::string_view name, std::uint32_t value)
    {
        writer.cString(name);
        writer.byte(1U);
        writer.byte(5U);
        writer.byte(1U);
        writer.u32(value);
    };
    integer("lokey", 0U);
    integer("hikey", 127U);
    integer("pitch_keycenter", static_cast<std::uint32_t>(pitchKeyCenter));
    integer("loop_mode", 0U);
    writer.byte(0U);
    return std::move(writer.bytes);
}
} // namespace solstice::synth