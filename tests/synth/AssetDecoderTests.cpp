#include "AssetDecoder.h"
#include "ContentImport.h"
#include "LocalAssetResolver.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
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

void writeText(const std::filesystem::path& file, std::string_view text)
{
    writeBytes(file, std::vector<std::uint8_t>(text.begin(), text.end()));
}

TEST_CASE("decodeSfzInstrument reads Soundpack Regions in the ROLI converter form")
{
    TempAssetRoot root;
    const auto file = root.path() / "Voice.sfz";
    writeText(root.path() / "Voice.uuid", "0123456789abcdef0123456789abcdef \r\n");
    writeText(file,
        "// comment\r\n"
        "<group> // ff\r\nlovel=0\r\nhivel=90\r\n\r\n"
        "<region> sample=Voice Low-036.flac\r\nlokey=0\r\nhikey=40\r\npitch_keycenter=36\r\n"
        "loop_start=2\r\nloop_end=6\r\n"
        "<region> sample=Voice High.flac\r\nlokey=41\r\nhikey=127\r\npitch_keycenter=48\r\nloop_mode=no_loop\r\n"
        "<group>\r\n<region> sample=Voice Low-036.flac\r\n");

    const auto result = synth::decodeSfzInstrument(file);
    REQUIRE_MESSAGE(result.ok(), result.message);
    CHECK(result.value.uuid == "0123456789abcdef0123456789abcdef");
    REQUIRE(result.value.regions.size() == 3);
    const auto& low = result.value.regions[0];
    CHECK(low.sampleFile == root.path() / "Voice Low-036.flac");
    CHECK(low.lowKey == 0);
    CHECK(low.highKey == 40);
    CHECK(low.pitchKeyCenter == 36);
    CHECK(low.lowVelocity == 0);
    CHECK(low.highVelocity == 90);
    // The ROLI converter keeps the SFZ loop points and writes loop_mode 2.
    CHECK(low.loopMode == 2);
    CHECK(low.loopStart == 2);
    CHECK(low.loopEnd == 6);
    CHECK(result.value.regions[1].loopMode == 0);
    CHECK(result.value.regions[1].highVelocity == 90);
    const auto& defaults = result.value.regions[2];
    CHECK(defaults.lowKey == 0);
    CHECK(defaults.highKey == 127);
    CHECK(defaults.pitchKeyCenter == 60);
    CHECK(defaults.highVelocity == 127);
    CHECK(defaults.loopMode == 0);

    for (const auto* text : {"<region> sample=Voice.flac\nvolume=-3\n",
                             "<control>\n<region> sample=Voice.flac\n",
                             "<region> sample=Voice.flac\nloop_mode=one_shot\n"})
    {
        CAPTURE(text);
        writeText(file, text);
        CHECK(synth::decodeSfzInstrument(file).error == synth::AssetDecodeError::Unsupported);
    }
    writeText(file, "<region> sample=../Voice.flac\n");
    CHECK(synth::decodeSfzInstrument(file).error == synth::AssetDecodeError::PathEscape);
    writeText(file, "<region> sample=Voice.flac\nlokey=c4\n");
    CHECK(synth::decodeSfzInstrument(file).error == synth::AssetDecodeError::InvalidFormat);
    std::filesystem::remove(root.path() / "Voice.uuid");
    writeText(file, "<region> sample=Voice.flac\n");
    CHECK(synth::decodeSfzInstrument(file).error == synth::AssetDecodeError::Io);
}

TEST_CASE("the local resolver plays a Soundpack SFZ instrument by UUID and an instrument by its file name")
{
    TempAssetRoot root;
    const auto pack = root.path() / "Pack" / "Equator" / "Samples";
    const auto folder = pack / "Festive Voice";
    std::filesystem::create_directories(folder);
    makeFlac(folder / "Voice 60.flac", {0.25F, -0.25F, 0.5F, -0.5F});
    // Soundpack UUID files end with a NUL byte.
    writeText(folder / "Festive Voice.uuid", std::string_view("00112233445566778899aabbccddeeff\0", 33));
    writeText(folder / "Festive Voice.sfz", "<region> sample=Voice 60.flac\nlokey=0\nhikey=127\npitch_keycenter=60\nloop_start=1\nloop_end=3\n");

    const synth::LocalAssetResolver resolver({}, {pack});
    const auto byId = resolver.resolveSample("00112233-4455-6677-8899-aabbccddeeff");
    REQUIRE(byId.regionCount == 1);
    CHECK(byId.regions[0].loop);
    CHECK(byId.regions[0].loopStart == 1);
    CHECK(byId.regions[0].loopEnd == 3);
    REQUIRE(byId.regions[0].audio != nullptr);
    CHECK(byId.regions[0].audio->sampleRate == doctest::Approx(48'000.0));
    REQUIRE(byId.regions[0].audio->channels.size() == 1);
    CHECK(byId.regions[0].audio->channels[0][2] == doctest::Approx(0.5F).epsilon(0.001));

    const auto byName = resolver.resolveSampleByName("Festive Voice");
    REQUIRE(byName.regionCount == 1);
    CHECK(byName.regions == byId.regions);
    CHECK(resolver.resolveSampleByName("Festive").regionCount == 0);
    CHECK(resolver.resolveSample("ffffffff-4455-6677-8899-aabbccddeeff").regionCount == 0);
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

namespace
{
void writeWav(const std::filesystem::path& file, const std::vector<std::vector<float>>& channels, double sampleRate)
{
    std::filesystem::create_directories(file.parent_path());
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(juce::File(file.wstring().c_str()));
    const auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions {}
                                                           .withSampleRate(sampleRate)
                                                           .withNumChannels(static_cast<int>(channels.size()))
                                                           .withBitsPerSample(24));
    REQUIRE(writer != nullptr);
    juce::AudioBuffer<float> buffer(static_cast<int>(channels.size()), static_cast<int>(channels.front().size()));
    for (std::size_t channel = 0; channel < channels.size(); ++channel)
        for (std::size_t frame = 0; frame < channels[channel].size(); ++frame)
            buffer.setSample(static_cast<int>(channel), static_cast<int>(frame), channels[channel][frame]);
    REQUIRE(writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()));
}
} // namespace

TEST_CASE("encoded wavetables, audio, and instruments decode to the same values")
{
    TempAssetRoot root;
    std::vector<float> cycles(4096);
    for (std::size_t index = 0; index < cycles.size(); ++index)
        cycles[index] = std::sin(static_cast<float>(index) * 0.01F) * 0.9F;
    cycles[7] = 2.0F;
    const auto table = root.path() / "table.equatorwavetable";
    const auto tableBytes = synth::encodeEquatorWavetable("0123456789abcdef0123456789abcdef", "User", 2048, 44100,
                                                          cycles);
    std::ofstream(table, std::ios::binary).write(reinterpret_cast<const char*>(tableBytes.data()),
                                                 static_cast<std::streamsize>(tableBytes.size()));
    const auto decodedTable = synth::decodeEquatorWavetable(table);
    REQUIRE(decodedTable.ok());
    CHECK(decodedTable.value.id == "0123456789abcdef0123456789abcdef");
    CHECK(decodedTable.value.category == "User");
    CHECK(decodedTable.value.cycleLength == 2048);
    CHECK(decodedTable.value.waveformCount() == 2);
    CHECK(decodedTable.value.samples[100] == doctest::Approx(cycles[100]).epsilon(0.0001));
    CHECK(decodedTable.value.samples[7] == doctest::Approx(32767.0F / 32768.0F));

    const std::vector<std::vector<float>> channels { { 0.5F, -0.25F, 0.0F }, { -1.0F, 0.125F, 0.75F } };
    const auto audio = root.path() / "Set" / "Set.roliaudio";
    std::filesystem::create_directories(audio.parent_path());
    const auto audioBytes = synth::encodeRoliAudio(channels, 48000);
    std::ofstream(audio, std::ios::binary).write(reinterpret_cast<const char*>(audioBytes.data()),
                                                 static_cast<std::streamsize>(audioBytes.size()));
    const auto decodedAudio = synth::decodeRoliAudio(audio);
    REQUIRE(decodedAudio.ok());
    CHECK(decodedAudio.value.sampleRate == 48000.0);
    REQUIRE(decodedAudio.value.channels.size() == 2);
    CHECK(decodedAudio.value.channels[0] == channels[0]);
    CHECK(decodedAudio.value.channels[1] == channels[1]);

    const auto instrument = root.path() / "Set" / "Set.roliinstrument";
    const auto instrumentBytes = synth::encodeRoliInstrument("abcdef0123456789abcdef0123456789", "Set.roliaudio", 60);
    std::ofstream(instrument, std::ios::binary).write(reinterpret_cast<const char*>(instrumentBytes.data()),
                                                      static_cast<std::streamsize>(instrumentBytes.size()));
    const auto decodedInstrument = synth::decodeRoliInstrument(instrument);
    REQUIRE(decodedInstrument.ok());
    CHECK(decodedInstrument.value.uuid == "abcdef0123456789abcdef0123456789");
    REQUIRE(decodedInstrument.value.regions.size() == 1);
    const auto& region = decodedInstrument.value.regions.front();
    CHECK(region.sampleName == "Set.roliaudio");
    CHECK(region.lowKey == 0);
    CHECK(region.highKey == 127);
    CHECK(region.pitchKeyCenter == 60);
    CHECK(region.loopMode == 0);

    CHECK_THROWS_AS(synth::encodeRoliInstrument("abcdef0123456789abcdef0123456789", "..\\x.roliaudio", 60),
                    std::invalid_argument);
    CHECK_THROWS_AS(synth::encodeEquatorWavetable("bad", "User", 2048, 44100, cycles), std::invalid_argument);
}

TEST_CASE("user imports convert audio files into Equator2 wavetables and sample sets")
{
    TempAssetRoot root;
    std::vector<float> cycle(512);
    for (std::size_t index = 0; index < cycle.size(); ++index)
        cycle[index] = std::sin(6.2831853F * static_cast<float>(index) / 512.0F) * 0.5F;
    const auto wav = root.path() / "in" / "My Wave.wav";
    writeWav(wav, { cycle }, 44100.0);

    const auto folder = root.path() / "User" / "Wavetables";
    const auto first = synth::importUserWavetable(wav, folder);
    REQUIRE(first.ok);
    CHECK(first.name == "My Wave");
    CHECK(first.file == folder / "My Wave.equatorwavetable");
    const auto decoded = synth::decodeEquatorWavetable(first.file);
    REQUIRE(decoded.ok());
    CHECK(decoded.value.id == first.id);
    CHECK(decoded.value.cycleLength == 2048);
    CHECK(decoded.value.waveformCount() == 1);
    CHECK(decoded.value.samples[512] == doctest::Approx(0.5F).epsilon(0.001));

    // A second import keeps the first file and gets a new name and ID.
    const auto second = synth::importUserWavetable(wav, folder);
    REQUIRE(second.ok);
    CHECK(second.name == "My Wave 2");
    CHECK(second.id != first.id);

    const auto odd = root.path() / "in" / "Odd.wav";
    writeWav(odd, { std::vector<float>(3000, 0.1F) }, 44100.0);
    const auto rejected = synth::importUserWavetable(odd, folder);
    CHECK_FALSE(rejected.ok);
    CHECK_FALSE(rejected.message.empty());
    CHECK_FALSE(std::filesystem::exists(folder / "Odd.equatorwavetable"));
    CHECK_FALSE(synth::importUserWavetable(root.path() / "in" / "notes.txt", folder).ok);

    const auto samples = root.path() / "User";
    const auto set = synth::importUserSample(wav, samples);
    REQUIRE(set.ok);
    CHECK(set.file == samples / "My Wave" / "My Wave.roliinstrument");
    CHECK(set.id.size() == 36);
    const auto instrument = synth::decodeRoliInstrument(set.file);
    REQUIRE(instrument.ok());
    REQUIRE(instrument.value.regions.size() == 1);
    const auto sampleAudio = synth::decodeRoliAudio(samples / "My Wave" / "My Wave.roliaudio");
    REQUIRE(sampleAudio.ok());
    REQUIRE(sampleAudio.value.channels.size() == 1);
    CHECK(sampleAudio.value.channels[0][128] == doctest::Approx(0.5F).epsilon(0.001));
}
