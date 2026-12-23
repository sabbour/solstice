#include "AssetDecoder.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
namespace synth = solstice::synth;

constexpr std::array<std::uint32_t, 8> kMaskTable {
    0x4B6146D4U, 0x9261F82EU, 0x36D44E00U, 0xB08618EAU,
    0x95E7150CU, 0x6BA02406U, 0x6D817EF8U, 0x51868082U
};

class TempAssetRoot final
{
public:
    TempAssetRoot()
        : path_(std::filesystem::current_path() / "asset-decoder-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TempAssetRoot()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void append(std::vector<std::uint8_t>& bytes, std::string_view text)
{
    bytes.insert(bytes.end(), text.begin(), text.end());
}

void appendU16(std::vector<std::uint8_t>& bytes, const std::uint16_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void appendU32(std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
    for (std::uint32_t shift = 0; shift < 32U; shift += 8U)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

void appendU64(std::vector<std::uint8_t>& bytes, const std::uint64_t value)
{
    for (std::uint32_t shift = 0; shift < 64U; shift += 8U)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

std::uint32_t mask(const std::uint32_t wordIndex)
{
    const auto scaled = wordIndex * 0x727AC02DU;
    return scaled ^ kMaskTable[wordIndex & 7U];
}

std::uint32_t installedMask(const std::uint32_t wordIndex)
{
    const auto scaled = wordIndex * 0x727AC02DU;
    return scaled ^ kMaskTable[scaled & 7U];
}

void writeBytes(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
{
    std::ofstream output(file, std::ios::binary);
    REQUIRE(output.good());
    output.write(
        reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    REQUIRE(output.good());
}

std::vector<std::uint8_t> readBytes(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    REQUIRE(input.good());
    const auto length = static_cast<std::size_t>(input.tellg());
    input.seekg(0);
    std::vector<std::uint8_t> bytes(length);
    if (!bytes.empty())
        REQUIRE(input.read(
            reinterpret_cast<char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size())));
    return bytes;
}

std::uint16_t pcmBits(const std::int16_t value)
{
    std::uint16_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

void appendEncodedWavetableSample(
    std::vector<std::uint8_t>& bytes,
    const std::int16_t value,
    const std::uint32_t frame)
{
    const auto key = static_cast<std::uint16_t>(installedMask(frame) >> 16U);
    appendU16(bytes, pcmBits(value) ^ key);
}

void appendRegionProperty(
    std::vector<std::uint8_t>& bytes,
    const std::string& name,
    const double value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(9);
    bytes.push_back(4);
    appendU64(bytes, [&] {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }());
}

void appendRegionProperty(
    std::vector<std::uint8_t>& bytes,
    const std::string& name,
    const std::string& value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    REQUIRE(value.size() + 2U <= 255U);
    bytes.push_back(static_cast<std::uint8_t>(value.size() + 2U));
    bytes.push_back(5);
    append(bytes, value);
    bytes.push_back(0);
}

void appendRegionProperty(
    std::vector<std::uint8_t>& bytes,
    const std::string& name,
    const std::int32_t value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(5);
    bytes.push_back(1);
    appendU32(bytes, static_cast<std::uint32_t>(value));
}

void appendInstrumentRegion(
    std::vector<std::uint8_t>& bytes,
    const std::string& sample,
    const std::int32_t lowKey,
    const std::int32_t highKey)
{
    appendU32(bytes, 4);
    append(bytes, "Region");
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(25);
    appendRegionProperty(bytes, "sample", sample);
    appendRegionProperty(bytes, "lokey", lowKey);
    appendRegionProperty(bytes, "hikey", highKey);
    appendRegionProperty(bytes, "lovel", 10);
    appendRegionProperty(bytes, "hivel", 110);
    appendRegionProperty(bytes, "pitch_keycenter", 60);
    appendRegionProperty(bytes, "tune", -7);
    appendRegionProperty(bytes, "transpose", 2);
    appendRegionProperty(bytes, "volume", -3.5);
    appendRegionProperty(bytes, "pan", 12.5);
    appendRegionProperty(bytes, "offset", 5);
    appendRegionProperty(bytes, "loop_mode", 2);
    appendRegionProperty(bytes, "loop_start", 2);
    appendRegionProperty(bytes, "loop_end", 6);
    appendRegionProperty(bytes, "end", 8);
    appendRegionProperty(bytes, "loop_crossfade_mode", 1);
    appendRegionProperty(bytes, "loop_crossfade_length", 4);
    appendRegionProperty(bytes, "seq_position", 3);
    appendRegionProperty(bytes, "seq_length", 4);
    appendRegionProperty(bytes, "rr_group", 2);
    appendRegionProperty(bytes, "rr_position", 1);
    appendRegionProperty(bytes, "rr_length", 2);
    appendRegionProperty(bytes, "lorand", 0.1);
    appendRegionProperty(bytes, "hirand", 0.8);
    appendRegionProperty(bytes, "layer_name", "Main Layer");
    bytes.push_back(0);
}

std::vector<std::uint8_t> makeInstrument(const std::string& sample, std::uint32_t kind = 2)
{
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 2);
    append(bytes, "0123456789abcdef0123456789abcdef");
    bytes.push_back(0);
    appendU32(bytes, kind);
    appendU32(bytes, 1);
    appendU32(bytes, 1);
    appendU32(bytes, 2);
    appendInstrumentRegion(bytes, sample, 12, 84);
    return bytes;
}

std::vector<std::uint8_t> makeFlac(
    const std::filesystem::path& file,
    const std::array<float, 4>& samples)
{
    juce::FlacAudioFormat format;
    const juce::File outputFile(juce::String::fromUTF8(file.u8string().c_str()));
    std::unique_ptr<juce::OutputStream> stream(new juce::FileOutputStream(outputFile));
    REQUIRE(dynamic_cast<juce::FileOutputStream*>(stream.get())->openedOk());
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48'000.0)
        .withNumChannels(1U)
        .withBitsPerSample(16);
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream, options));
    REQUIRE(writer);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, static_cast<int>(samples.size())));
    writer.reset();
    return readBytes(file);
}

std::vector<std::uint8_t> transformForV2(const std::vector<std::uint8_t>& flac)
{
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 2);
    appendU32(bytes, 1);
    appendU32(bytes, 3);
    for (std::size_t logical = 0; logical < flac.size(); ++logical)
    {
        const auto physical = logical + 16U;
        const auto selected = static_cast<std::uint8_t>(
            mask(static_cast<std::uint32_t>(physical >> 2U))
            >> (static_cast<unsigned>(physical & 3U) * 8U));
        bytes.push_back(static_cast<std::uint8_t>(flac[logical] ^ selected));
    }
    return bytes;
}

double harmonicEnergy(const std::vector<float>& samples, const std::size_t length)
{
    constexpr double kTau = 6.28318530717958647692;
    double real = 0.0;
    double imaginary = 0.0;
    for (std::size_t index = 0; index < length; ++index)
    {
        const double angle = kTau * static_cast<double>(index)
            / static_cast<double>(length);
        real += samples[index] * std::cos(angle);
        imaginary -= samples[index] * std::sin(angle);
    }
    return std::hypot(real, imaginary) * 2.0 / static_cast<double>(length);
}
} // namespace

TEST_CASE("decodeRoliAudio decodes version 1 PCM16 on a worker thread")
{
    TempAssetRoot root;
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    appendU32(bytes, 2);
    appendU32(bytes, 16);
    appendU32(bytes, 48'000);
    appendU64(bytes, 2);
    appendU32(bytes, 0);
    appendU32(bytes, 2);
    const std::array<std::int16_t, 4> plain { -32'768, 12'345, 7'654, 32'767 };
    for (std::size_t frame = 0; frame < 2; ++frame)
    {
        const auto key = static_cast<std::uint16_t>(
            mask(static_cast<std::uint32_t>(frame)) >> 16U);
        appendU16(bytes, pcmBits(plain[frame * 2U]) ^ key);
        appendU16(bytes, pcmBits(plain[frame * 2U + 1U]) ^ key);
    }
    const auto file = root.path() / "sample.roliaudio";
    writeBytes(file, bytes);

    synth::AssetDecodeResult<synth::DecodedAudio> result;
    auto worker = std::thread([&] { result = synth::decodeRoliAudio(file); });
    worker.join();

    REQUIRE(result.ok());
    REQUIRE(result.value.channels.size() == 2);
    CHECK(result.value.frameCount() == 2);
    CHECK(result.value.channels[0][0] == doctest::Approx(-1.0F));
    CHECK(result.value.channels[0][1] == doctest::Approx(7654.0F / 32768.0F));
    CHECK(result.value.channels[1][1] == doctest::Approx(32767.0F / 32768.0F));
}

TEST_CASE("decodeRoliAudio transforms and decodes version 2 FLAC")
{
    TempAssetRoot root;
    const std::array<float, 4> samples { 0.0F, 0.25F, -0.5F, 0.75F };
    const auto flac = makeFlac(root.path() / "source.flac", samples);
    const auto file = root.path() / "sample.roliaudio";
    writeBytes(file, transformForV2(flac));

    const auto result = synth::decodeRoliAudio(file);
    REQUIRE(result.ok());
    REQUIRE(result.value.channels.size() == 1);
    REQUIRE(result.value.frameCount() == samples.size());
    CHECK(result.value.loopStart == 1);
    CHECK(result.value.loopEnd == 3);
    CHECK(result.value.sampleRate == 48'000.0);
    for (std::size_t index = 0; index < samples.size(); ++index)
        CHECK(
            result.value.channels[0][index]
            == doctest::Approx(samples[index]).epsilon(0.0001));

    auto truncated = flac;
    truncated.resize(truncated.size() - 8U);
    const auto truncatedFile = root.path() / "truncated.roliaudio";
    writeBytes(truncatedFile, transformForV2(truncated));
    CHECK(!synth::decodeRoliAudio(truncatedFile).ok());
}

TEST_CASE("decodeEquatorWavetable reads table-major floats")
{
    TempAssetRoot root;
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    append(bytes, "0123456789abcdef0123456789abcdef");
    bytes.push_back(0);
    appendU32(bytes, 1);
    append(bytes, "Synthetic");
    bytes.push_back(0);
    appendU32(bytes, 8);
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    appendU32(bytes, 1);
    appendU32(bytes, 16);
    appendU32(bytes, 44'100);
    appendU32(bytes, 64);
    appendU32(bytes, 0);
    appendU32(bytes, 0);
    appendU32(bytes, 0);
    for (std::size_t index = 0; index < 64; ++index)
    {
        const auto sample = static_cast<std::int16_t>(
            28'000.0 * std::sin(
                6.28318530717958647692 * static_cast<double>(index % 8U) / 8.0));
        appendEncodedWavetableSample(
            bytes,
            sample,
            static_cast<std::uint32_t>(index));
    }
    const auto file = root.path() / "synthetic.equatorwavetable";
    writeBytes(file, bytes);

    const auto result = synth::decodeEquatorWavetable(file);
    REQUIRE(result.ok());
    CHECK(result.value.id == "0123456789abcdef0123456789abcdef");
    CHECK(result.value.category == "Synthetic");
    CHECK(result.value.cycleLength == 8);
    CHECK(result.value.waveformCount() == 8);
    CHECK(harmonicEnergy(result.value.samples, 8) > 0.8);

    SUBCASE("duplicate tables with new IDs do not add cycles")
    {
        auto duplicate = bytes;
        duplicate[8] = 'a';
        bytes.insert(bytes.end(), duplicate.begin(), duplicate.end());
        duplicate[8] = 'b';
        bytes.insert(bytes.end(), duplicate.begin(), duplicate.end());
        writeBytes(file, bytes);
        const auto repeated = synth::decodeEquatorWavetable(file);
        REQUIRE(repeated.ok());
        CHECK(repeated.value.id == result.value.id);
        CHECK(repeated.value.samples == result.value.samples);

        bytes.back() ^= 1;
        writeBytes(file, bytes);
        CHECK_FALSE(synth::decodeEquatorWavetable(file).ok());
    }
}

TEST_CASE("decodeRoliInstrument reads Regions and confines sample paths")
{
    TempAssetRoot root;
    const auto file = root.path() / "synthetic.roliinstrument";
    writeBytes(file, makeInstrument("voice.roliaudio"));

    const auto result = synth::decodeRoliInstrument(file);
    REQUIRE(result.ok());
    CHECK(result.value.uuid == "0123456789abcdef0123456789abcdef");
    CHECK_FALSE(result.value.granular);
    REQUIRE(result.value.regions.size() == 1);
    CHECK(result.value.regions[0].lowKey == 12);
    CHECK(result.value.regions[0].highKey == 84);
    CHECK(result.value.regions[0].loopStart == 2);
    CHECK(result.value.regions[0].loopEnd == 6);
    CHECK(result.value.regions[0].end == 8);
    CHECK(result.value.regions[0].lowVelocity == 10);
    CHECK(result.value.regions[0].highVelocity == 110);
    CHECK(result.value.regions[0].tune == -7);
    CHECK(result.value.regions[0].transpose == 2);
    CHECK(result.value.regions[0].volume == doctest::Approx(-3.5));
    CHECK(result.value.regions[0].pan == doctest::Approx(12.5));
    CHECK(result.value.regions[0].offset == 5);
    CHECK(result.value.regions[0].loopCrossfadeMode == 1);
    CHECK(result.value.regions[0].loopCrossfadeLength == 4);
    CHECK(result.value.regions[0].sequencePosition == 3);
    CHECK(result.value.regions[0].sequenceLength == 4);
    CHECK(result.value.regions[0].roundRobinGroup == 2);
    CHECK(result.value.regions[0].roundRobinPosition == 1);
    CHECK(result.value.regions[0].roundRobinLength == 2);
    CHECK(result.value.regions[0].lowRandom == doctest::Approx(0.1));
    CHECK(result.value.regions[0].highRandom == doctest::Approx(0.8));
    CHECK(result.value.regions[0].layerName == "Main Layer");
    CHECK(result.value.regions[0].properties.size() == 25);
    CHECK(result.value.regions[0].sampleFile == (root.path() / "voice.roliaudio"));

    writeBytes(file, makeInstrument("voice.roliaudio", 1));
    const auto granular = synth::decodeRoliInstrument(file);
    REQUIRE(granular.ok());
    CHECK(granular.value.granular);

    writeBytes(file, makeInstrument("../escape.roliaudio"));
    const auto escaped = synth::decodeRoliInstrument(file);
    CHECK(!escaped.ok());
    CHECK(escaped.error == synth::AssetDecodeError::PathEscape);

    const std::filesystem::path bareFile = "asset-decoder-empty-root.roliinstrument";
    writeBytes(bareFile, makeInstrument("voice.roliaudio"));
    const auto emptyRoot = synth::decodeRoliInstrument(bareFile.filename());
    std::error_code removeError;
    std::filesystem::remove(bareFile, removeError);
    CHECK(!emptyRoot.ok());
    CHECK(emptyRoot.error == synth::AssetDecodeError::PathEscape);
}

TEST_CASE("asset decoders reject truncated and oversized fields")
{
    TempAssetRoot root;
    const auto audioFile = root.path() / "short.roliaudio";
    writeBytes(audioFile, { 'R', 'O', 'L', 'I', 1, 0 });
    const auto audio = synth::decodeRoliAudio(audioFile);
    CHECK(!audio.ok());

    auto instrument = makeInstrument("voice.roliaudio");
    instrument.resize(80);
    const auto instrumentFile = root.path() / "short.roliinstrument";
    writeBytes(instrumentFile, instrument);
    const auto parsed = synth::decodeRoliInstrument(instrumentFile);
    CHECK(!parsed.ok());
    CHECK(parsed.error != synth::AssetDecodeError::None);
}
