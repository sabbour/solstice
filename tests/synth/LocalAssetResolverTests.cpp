#include "AssetDecoder.h"
#include "LocalAssetResolver.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
namespace synth = solstice::synth;

constexpr auto wavetableId = "11111111111111111111111111111111";
constexpr auto instrumentId = "22222222-2222-2222-2222-222222222222";
constexpr auto instrumentHeaderId = "22222222222222222222222222222222";
constexpr auto escapingInstrumentId = "33333333-3333-3333-3333-333333333333";
constexpr std::array<std::uint32_t, 8> maskTable {
    0x4B6146D4U, 0x9261F82EU, 0x36D44E00U, 0xB08618EAU,
    0x95E7150CU, 0x6BA02406U, 0x6D817EF8U, 0x51868082U
};

class TempRoot final
{
public:
    TempRoot()
        : path_(std::filesystem::temp_directory_path()
                / ("solstice-local-assets-"
                   + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
                   + "-"
                   + std::to_string(sequence_.fetch_add(1, std::memory_order_relaxed))))
    {
        std::filesystem::create_directories(path_);
    }

    ~TempRoot()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    inline static std::atomic<unsigned> sequence_ { 0 };
    std::filesystem::path path_;
};

void append(std::vector<std::uint8_t>& bytes, std::string_view text)
{
    bytes.insert(bytes.end(), text.begin(), text.end());
}

void appendU16(std::vector<std::uint8_t>& bytes, std::uint16_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void appendU32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    for (std::uint32_t shift = 0; shift < 32U; shift += 8U)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

void appendU64(std::vector<std::uint8_t>& bytes, std::uint64_t value)
{
    for (std::uint32_t shift = 0; shift < 64U; shift += 8U)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

void writeBytes(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary);
    REQUIRE(output.good());
    output.write(
        reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    REQUIRE(output.good());
}

std::uint16_t mask(std::uint32_t frame)
{
    const auto scaled = frame * 0x727AC02DU;
    return static_cast<std::uint16_t>((scaled ^ maskTable[frame & 7U]) >> 16U);
}

std::uint32_t installedMask(std::uint32_t frame)
{
    const auto scaled = frame * 0x727AC02DU;
    return scaled ^ maskTable[scaled & 7U];
}

void writeAudio(const std::filesystem::path& file)
{
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    appendU32(bytes, 1);
    appendU32(bytes, 16);
    appendU32(bytes, 48'000);
    appendU64(bytes, 4);
    appendU32(bytes, 1);
    appendU32(bytes, 4);
    const std::array<std::int16_t, 4> samples {1000, 2000, 3000, 4000};
    for (std::size_t index = 0; index < samples.size(); ++index)
    {
        std::uint16_t value = 0;
        const auto sample = samples[index];
        std::memcpy(&value, &sample, sizeof(value));
        appendU16(bytes, value ^ mask(static_cast<std::uint32_t>(index)));
    }
    writeBytes(file, bytes);
}

void writeWavetable(const std::filesystem::path& file, std::string_view id)
{
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    append(bytes, id);
    bytes.push_back(0);
    appendU32(bytes, 1);
    append(bytes, "Synthetic");
    bytes.push_back(0);
    appendU32(bytes, 4);
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    appendU32(bytes, 1);
    appendU32(bytes, 16);
    appendU32(bytes, 44'100);
    appendU32(bytes, 4);
    appendU32(bytes, 0);
    appendU32(bytes, 0);
    appendU32(bytes, 0);
    for (std::uint32_t frame = 0; frame < 4; ++frame)
        appendU16(bytes, static_cast<std::uint16_t>(frame * 4000) ^ static_cast<std::uint16_t>(installedMask(frame) >> 16U));
    writeBytes(file, bytes);
}

void appendProperty(
    std::vector<std::uint8_t>& bytes,
    std::string_view name,
    std::string_view value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(static_cast<std::uint8_t>(value.size() + 2U));
    bytes.push_back(5);
    append(bytes, value);
    bytes.push_back(0);
}

void appendProperty(
    std::vector<std::uint8_t>& bytes,
    std::string_view name,
    std::int32_t value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(5);
    bytes.push_back(1);
    appendU32(bytes, static_cast<std::uint32_t>(value));
}

void appendProperty(
    std::vector<std::uint8_t>& bytes,
    std::string_view name,
    double value)
{
    append(bytes, name);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(9);
    bytes.push_back(4);
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    appendU64(bytes, bits);
}

void appendRegion(
    std::vector<std::uint8_t>& bytes,
    std::string_view sample,
    std::int32_t lowKey,
    std::int32_t highKey,
    std::int32_t end = 4)
{
    appendU32(bytes, 4);
    append(bytes, "Region");
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.push_back(15);
    appendProperty(bytes, "sample", sample);
    appendProperty(bytes, "lokey", lowKey);
    appendProperty(bytes, "hikey", highKey);
    appendProperty(bytes, "lovel", 10);
    appendProperty(bytes, "hivel", 110);
    appendProperty(bytes, "pitch_keycenter", 60);
    appendProperty(bytes, "offset", 1);
    appendProperty(bytes, "loop_mode", 1);
    appendProperty(bytes, "loop_start", 1);
    appendProperty(bytes, "loop_end", 4);
    appendProperty(bytes, "end", end);
    appendProperty(bytes, "tune", 17);
    appendProperty(bytes, "transpose", 2);
    appendProperty(bytes, "volume", -6.0);
    appendProperty(bytes, "pan", 25.0);
    bytes.push_back(0);
}

void writeInstrument(
    const std::filesystem::path& file,
    std::string_view id,
    std::string_view sample,
    std::int32_t lowKey = 24)
{
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    append(bytes, id);
    bytes.push_back(0);
    appendRegion(bytes, sample, lowKey, 59);
    appendRegion(bytes, sample, 60, 96);
    writeBytes(file, bytes);
}
} // namespace

TEST_CASE("all named built-in tables have stable distinct cycles without a catalog file")
{
    synth::LocalAssetResolver resolver({}, {});
    std::vector<const synth::DecodedWavetable*> tables;
    for (const char* id : {"sine", "sawtooth", "square", "triangle", "pulse", "digital_3",
        "digital_4", "digital_8", "digital_9", "digital_12", "digital_19", "digital_21",
        "digital_22", "digital_23", "digital_29"})
    {
        INFO(id);
        const auto* table = resolver.resolveWavetable(id);
        REQUIRE(table != nullptr);
        REQUIRE(table->waveformCount() == 1);
        CHECK(table->id == id);
        CHECK(resolver.resolveWavetable(id) == table);
        CHECK(std::any_of(table->samples.begin(), table->samples.end(),
            [](float sample) { return std::abs(sample) > 0.01F; }));
        tables.push_back(table);
    }
    REQUIRE(tables.size() == 15);
    CHECK(tables[0]->samples.at(tables[0]->cycleLength / 4) == doctest::Approx(1.0));
    CHECK(tables[0]->samples.at(3 * tables[0]->cycleLength / 4) == doctest::Approx(-1.0));
    for (std::size_t left = 0; left < tables.size(); ++left)
        for (std::size_t right = left + 1; right < tables.size(); ++right)
            CHECK(tables[left]->samples != tables[right]->samples);
    CHECK(resolver.resolveWavetable("unknown") == nullptr);
    CHECK(resolver.resolveWavetable("Square") == nullptr);
    CHECK(resolver.resolveWavetable("pulse ") == nullptr);
    CHECK(resolver.resolveWavetable("digital_13") == nullptr);
    for (const auto& [code, id] : std::initializer_list<std::pair<const char*, const char*>> {
             {"0", "pulse"}, {"1", "sine"}, {"2", "square"}, {"3", "triangle"}, {"4", "sawtooth"}})
    {
        INFO(code);
        const auto& legacy = resolver.resolveWavetable(code)->samples;
        const auto& named = resolver.resolveWavetable(id)->samples;
        REQUIRE(legacy.size() == named.size());
        for (std::size_t index = 0; index < legacy.size(); ++index)
            CHECK(legacy[index] == doctest::Approx(named[index]));
    }
    for (const auto& [code, id] : std::initializer_list<std::pair<const char*, const char*>> {
             {"7", "digital_3"}, {"8", "digital_4"}, {"12", "digital_8"}, {"13", "digital_9"},
             {"23", "digital_19"}, {"25", "digital_21"}, {"26", "digital_22"},
             {"27", "digital_23"}, {"33", "digital_29"}})
    {
        INFO(code);
        CHECK(resolver.resolveWavetable(code)->samples == resolver.resolveWavetable(id)->samples);
    }
    for (const char* code : {"6", "15", "16", "17", "18", "19", "20", "21", "22",
                             "40", "41", "42", "43", "44", "45", "46", "47", "48"})
        CHECK(resolver.resolveWavetable(code) == nullptr);
    for (const char* id : {"Analog - Pro-1 Hard Sync", "Cyberentix", "Hard-to-Comb"})
    {
        const auto* silent = resolver.resolveWavetable(id);
        REQUIRE(silent != nullptr);
        CHECK(std::all_of(silent->samples.begin(), silent->samples.end(),
            [](float sample) { return sample == 0.0F; }));
    }
}

TEST_CASE("the scratch morph table has eight stable distinct cycles without assets")
{
    synth::LocalAssetResolver resolver({}, {});
    const auto* table = resolver.resolveWavetable("scratch-morph");
    REQUIRE(table != nullptr);
    CHECK(resolver.resolveWavetable("scratch-morph") == table);
    CHECK(table->id == "scratch-morph");
    CHECK(table->cycleLength == 2048);
    CHECK(table->waveformCount() == 8);
    REQUIRE(table->samples.size() == 8 * 2048);
    CHECK(table->samples[2048 / 4] == doctest::Approx(1.0));
    for (std::size_t cycle = 1; cycle < table->waveformCount(); ++cycle)
    {
        for (std::size_t index : {0U, 256U, 512U, 1024U, 1536U})
            CHECK(std::abs(table->samples[cycle * table->cycleLength + index]) <= 1.0F);
        CHECK(table->samples[cycle * table->cycleLength + 256]
              != doctest::Approx(table->samples[(cycle - 1) * table->cycleLength + 256]));
    }
    CHECK(table->samples[7 * 2048 + 256] != doctest::Approx(table->samples[256]));
}

TEST_CASE("the last named digital tables keep their measured compatibility cycles")
{
    synth::LocalAssetResolver resolver({}, {});
    constexpr auto tau = 6.2831853071795864769;
    const auto checkCycle = [&](const char* id, const double amplitude,
                                const std::initializer_list<std::size_t> harmonics)
    {
        const auto* table = resolver.resolveWavetable(id);
        REQUIRE(table != nullptr);
        for (const auto index : {19U, 257U, 1024U, 1701U})
        {
            const auto phase = static_cast<double>(index) / table->cycleLength;
            double expected = 0.0;
            for (const auto harmonic : harmonics)
                expected += amplitude * std::sin(tau * phase * harmonic) / harmonic;
            CHECK(table->samples.at(index) == doctest::Approx(expected).epsilon(0.000001));
        }
    };

    checkCycle("digital_3", 0.25059, {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32
    });
    checkCycle("digital_23", 0.4305, {1, 4, 9});
    checkCycle("digital_29", 1.344, {4, 6, 16});
}

TEST_CASE("Equator 1 oscillator codes select the cycles that Studio Player plays")
{
    synth::LocalAssetResolver resolver({}, {});
    constexpr auto tau = 6.2831853071795864769;
    struct Partial
    {
        int harmonic;
        double amplitude;
        bool cosine;
    };
    const auto check = [&](const char* code, std::vector<Partial> partials, double gain)
    {
        INFO(code);
        const auto* table = resolver.resolveWavetable(code);
        REQUIRE(table != nullptr);
        std::vector<double> cycle(table->cycleLength);
        for (std::size_t index = 0; index < cycle.size(); ++index)
            for (const auto& partial : partials)
            {
                const auto angle = tau * partial.harmonic * index / table->cycleLength;
                cycle[index] += partial.amplitude * (partial.cosine ? std::cos(angle) : std::sin(angle));
            }
        if (gain == 0.0)
        {
            double peak = 0.0;
            for (const auto sample : cycle)
                peak = std::max(peak, std::abs(sample));
            gain = 0.5 / peak;
        }
        for (const auto index : {19U, 257U, 1024U, 1701U})
            CHECK(table->samples.at(index) == doctest::Approx(gain * cycle[index]).epsilon(0.000001));
    };
    const auto inverse = [](std::initializer_list<int> harmonics)
    {
        std::vector<Partial> partials;
        for (const auto harmonic : harmonics)
            partials.push_back({harmonic, 1.0 / harmonic, false});
        return partials;
    };

    check("5", {{1, 1.0, false}, {14, 0.5, true}, {18, -0.5, true}}, 0.25);
    check("9", inverse({4, 5, 6, 7, 8}), 0.5);
    check("11", inverse({4, 5, 6, 7, 8}), 0.5);
    check("10", inverse({8, 9, 10, 11, 12, 13, 14, 15}), 0.0);
    std::vector<Partial> evenCosines;
    for (int harmonic = 2; harmonic <= 32; harmonic += 2)
        evenCosines.push_back({harmonic, 1.0, true});
    check("14", evenCosines, 0.0);
    check("24", inverse({1, 2, 5}), 0.0);
    check("28", inverse({1, 5, 6}), 0.0);
    check("29", inverse({1, 7, 8}), 0.0);
    check("38", inverse({12, 32}), 0.0);
    check("39", inverse({16, 32}), 0.0);
    for (const auto& [code, harmonic] : std::initializer_list<std::pair<const char*, int>> {
             {"30", 1}, {"31", 2}, {"32", 3}, {"34", 4}, {"35", 5}, {"36", 6}, {"37", 7}})
        check(code, inverse({harmonic, 32}), 0.0);
}

TEST_CASE("Equator 1 digital codes read cycle n-4 from the vendor plugin block")
{
    TempRoot root;
    synth::LocalAssetResolver formulas({}, {});
    constexpr std::size_t stride = 0x10040U / sizeof(float);
    constexpr std::size_t offset = 3;
    std::vector<float> floats(offset + 44 * stride, 0.0F);
    for (const auto& [table, id] : std::initializer_list<std::pair<std::size_t, const char*>> {
             {18, "digital_19"}, {20, "digital_21"}, {21, "digital_22"}, {22, "digital_23"}})
    {
        const auto& samples = formulas.resolveWavetable(id)->samples;
        for (std::size_t index = 0; index < 1024; ++index)
            floats[offset + table * stride + index] = samples[2 * index];
    }
    for (std::size_t index = 0; index < 1024; ++index)
    {
        floats[offset + 1 * stride + index] = 0.25F;
        floats[offset + 43 * stride + index] = static_cast<float>(index) / 2048.0F;
    }
    std::vector<std::uint8_t> bytes(floats.size() * sizeof(float));
    std::memcpy(bytes.data(), floats.data(), bytes.size());
    const auto plugin = root.path() / "Equator2.vst3";
    writeBytes(plugin, bytes);
    const auto bundle = root.path() / "Studio.vst3";
    writeBytes(bundle / "Contents" / "x86_64-win" / "Studio.vst3", bytes);
    std::vector<std::uint8_t> empty(bytes.size(), 0);
    const auto unrelated = root.path() / "Other.vst3";
    writeBytes(unrelated, empty);

    for (const auto& source : {plugin, bundle})
    {
        INFO(source.u8string());
        synth::LocalAssetResolver resolver(std::make_shared<synth::LocalAssetCatalog>(
            std::vector<std::filesystem::path>{}, std::vector<std::filesystem::path>{},
            synth::defaultRetainedInstrumentBytes,
            std::vector<std::filesystem::path>{unrelated, source}));
        const auto* code48 = resolver.resolveWavetable("48");
        REQUIRE(code48 != nullptr);
        CHECK(code48->id == "48");
        CHECK(code48->cycleLength == 1024);
        CHECK(code48->samples.size() == 1024);
        CHECK(code48->samples[1023] == 1023.0F / 2048.0F);
        const auto* code6 = resolver.resolveWavetable("6");
        REQUIRE(code6 != nullptr);
        CHECK(code6->samples[100] == 0.25F);
        // The content browser offers each cycle by its digital_N ID: digital_44 is table 43, and digital_2 is table 1.
        const auto* digital44 = resolver.resolveWavetable("digital_44");
        REQUIRE(digital44 != nullptr);
        CHECK(digital44->samples[1023] == 1023.0F / 2048.0F);
        const auto* digital2 = resolver.resolveWavetable("digital_2");
        REQUIRE(digital2 != nullptr);
        CHECK(digital2->samples[100] == 0.25F);
        CHECK(resolver.resolveWavetable("digital_45") == nullptr);
        CHECK(resolver.resolveWavetable("digital_02") == nullptr);
    }

    synth::LocalAssetResolver missing(std::make_shared<synth::LocalAssetCatalog>(
        std::vector<std::filesystem::path>{}, std::vector<std::filesystem::path>{},
        synth::defaultRetainedInstrumentBytes, std::vector<std::filesystem::path>{unrelated}));
    CHECK(missing.resolveWavetable("48") == nullptr);
}

TEST_CASE("a region that extends past its sample stops at the last decoded frame")
{
    TempRoot root;
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    append(bytes, instrumentHeaderId);
    bytes.push_back(0);
    appendRegion(bytes, "voice.roliaudio", 24, 96, 240000);
    writeBytes(root.path() / "Voice.roliinstrument", bytes);
    writeAudio(root.path() / "voice.roliaudio");
    synth::LocalAssetResolver resolver({}, {root.path()});
    const auto sample = resolver.resolveSample(instrumentId);
    REQUIRE(sample.regionCount == 1);
    CHECK(sample.regions[0].startFrame == 1);
    CHECK(sample.regions[0].endFrame == 4);
}

TEST_CASE("an idle sample preview reads the selected region and forgets a removed sample")
{
    TempRoot root;
    std::vector<std::uint8_t> bytes;
    append(bytes, "ROLI");
    appendU32(bytes, 1);
    append(bytes, instrumentHeaderId);
    bytes.push_back(0);
    appendRegion(bytes, "low.roliaudio", 0, 47);
    appendRegion(bytes, "middle.roliaudio", 48, 127);
    writeBytes(root.path() / "Voice.roliinstrument", bytes);
    writeAudio(root.path() / "middle.roliaudio");
    writeBytes(root.path() / "low.roliaudio", {});
    synth::LocalAssetResolver resolver({}, {root.path()});
    CHECK(resolver.previewSample(instrumentId, std::nullopt).frameCount() == 4);
    CHECK(resolver.previewSample(instrumentId, 0.0).channels.empty());
    CHECK(resolver.previewSample(instrumentId, 1.0).frameCount() == 4);
    std::filesystem::remove(root.path() / "middle.roliaudio");
    CHECK(resolver.previewSample(instrumentId, 1.0).channels.empty());
}

TEST_CASE("a space at the end of an instrument folder is part of the sample path")
{
    TempRoot root;
#ifdef _WIN32
    const auto folder = std::filesystem::path(LR"(\\?\)" + root.path().wstring()) / "Voice ";
#else
    const auto folder = root.path() / "Voice ";
#endif
    writeInstrument(folder / "Voice.roliinstrument", instrumentHeaderId, "voice.roliaudio");
    writeAudio(folder / "voice.roliaudio");
    synth::LocalAssetResolver resolver({}, {root.path()});
    CHECK(resolver.resolveSample(instrumentId).regionCount == 2);
    std::filesystem::remove_all(folder);
}

TEST_CASE("a shared catalog keeps a decoded sample set across engine candidates")
{
    TempRoot root;
    const auto instruments = root.path() / "Samples";
    const auto instrumentFile =
        instruments / "Voice" / "Voice.roliinstrument";
    const auto audioFile = instrumentFile.parent_path() / "voice.roliaudio";
    writeAudio(audioFile);
    writeInstrument(instrumentFile, instrumentHeaderId, "voice.roliaudio");

    auto catalog = std::make_shared<synth::LocalAssetCatalog>(
        std::vector<std::filesystem::path>{},
        std::vector<std::filesystem::path>{instruments});
    {
        synth::LocalAssetResolver resolver(catalog);
        REQUIRE(resolver.resolveSample(instrumentId).regionCount == 2);
    }
    std::filesystem::remove(audioFile);
    std::filesystem::remove(instrumentFile);

    synth::LocalAssetResolver replacement(catalog);
    const auto cached = replacement.resolveSample(instrumentId);
    REQUIRE(cached.regionCount == 2);
    CHECK(cached.regions[0].audio->frameCount() == 4);
}

TEST_CASE("a shared catalog evicts old samples and keeps oversized active assets weak")
{
    TempRoot root;
    const auto instruments = root.path() / "Samples";
    const auto firstHeader = "44444444444444444444444444444444";
    const auto firstId = "44444444-4444-4444-4444-444444444444";
    const auto secondHeader = "55555555555555555555555555555555";
    const auto secondId = "55555555-5555-5555-5555-555555555555";
    const auto firstInstrument =
        instruments / "First" / "Voice.roliinstrument";
    const auto secondInstrument =
        instruments / "Second" / "Voice.roliinstrument";
    const auto firstAudio = firstInstrument.parent_path() / "voice.roliaudio";
    const auto secondAudio = secondInstrument.parent_path() / "voice.roliaudio";
    writeAudio(firstAudio);
    writeInstrument(firstInstrument, firstHeader, "voice.roliaudio");
    writeAudio(secondAudio);
    writeInstrument(secondInstrument, secondHeader, "voice.roliaudio");

    auto bounded = std::make_shared<synth::LocalAssetCatalog>(
        std::vector<std::filesystem::path>{},
        std::vector<std::filesystem::path>{instruments},
        500);
    {
        synth::LocalAssetResolver first(bounded);
        REQUIRE(first.resolveSample(firstId).regionCount == 2);
    }
    {
        synth::LocalAssetResolver second(bounded);
        REQUIRE(second.resolveSample(secondId).regionCount == 2);
    }
    std::filesystem::remove(firstAudio);
    std::filesystem::remove(firstInstrument);
    std::filesystem::remove(secondAudio);
    std::filesystem::remove(secondInstrument);
    synth::LocalAssetResolver afterEviction(bounded);
    CHECK(afterEviction.resolveSample(firstId).regionCount == 0);
    CHECK(afterEviction.resolveSample(secondId).regionCount == 2);

    const auto activeRoot = root.path() / "Active";
    const auto activeInstrument =
        activeRoot / "Voice.roliinstrument";
    const auto activeAudio = activeRoot / "voice.roliaudio";
    writeAudio(activeAudio);
    writeInstrument(activeInstrument, instrumentHeaderId, "voice.roliaudio");
    auto weak = std::make_shared<synth::LocalAssetCatalog>(
        std::vector<std::filesystem::path>{},
        std::vector<std::filesystem::path>{activeRoot}, 1);
    auto active = std::make_unique<synth::LocalAssetResolver>(weak);
    REQUIRE(active->resolveSample(instrumentId).regionCount == 2);
    std::filesystem::remove(activeAudio);
    std::filesystem::remove(activeInstrument);
    {
        synth::LocalAssetResolver replacement(weak);
        CHECK(replacement.resolveSample(instrumentId).regionCount == 2);
    }
    active.reset();
    synth::LocalAssetResolver released(weak);
    CHECK(released.resolveSample(instrumentId).regionCount == 0);
}

TEST_CASE("local resolver owns exact wavetables and complete sample region maps")
{
    TempRoot root;
    const auto wavetables = root.path() / "Wavetables";
    const auto instruments = root.path() / "Samples";
    const auto tableFile = wavetables / "Synthetic.equatorwavetable";
    const auto digitalFile = wavetables / "Digital.equatorwavetable";
    const auto instrumentFile = instruments / "Voice" / "Voice.roliinstrument";
    writeWavetable(tableFile, wavetableId);
    writeWavetable(digitalFile, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    writeAudio(instrumentFile.parent_path() / "voice.roliaudio");
    writeInstrument(instrumentFile, instrumentHeaderId, "voice.roliaudio");

    synth::LocalAssetResolver resolver({wavetables}, {instruments});
    const auto* table = resolver.resolveWavetable(wavetableId);
    REQUIRE(table != nullptr);
    CHECK(table->id == wavetableId);
    CHECK(table->waveformCount() == 1);
    CHECK(resolver.resolveWavetable("ffffffffffffffffffffffffffffffff") == nullptr);
    const auto* digital = resolver.resolveWavetable("digital_11");
    REQUIRE(digital != nullptr);
    CHECK(digital->id == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    const auto* digitalLegacy = resolver.resolveWavetable("digital_1");
    REQUIRE(digitalLegacy != nullptr);
    CHECK(digitalLegacy->id == digital->id);
    CHECK(digitalLegacy->samples == digital->samples);

    const auto sample = resolver.resolveSample(instrumentHeaderId);
    REQUIRE(sample.regions != nullptr);
    REQUIRE(sample.regionCount == 2);
    CHECK(sample.audio == nullptr);
    CHECK(sample.regions[0].audio == sample.regions[1].audio);
    CHECK(sample.regions[0].audio->frameCount() == 4);
    CHECK(sample.regions[0].lowNote == 24);
    CHECK(sample.regions[0].highNote == 59);
    CHECK(sample.regions[1].lowNote == 60);
    CHECK(sample.regions[1].highNote == 96);
    CHECK(sample.regions[0].lowVelocity == 10);
    CHECK(sample.regions[0].highVelocity == 110);
    CHECK(sample.regions[0].startFrame == 1);
    CHECK(sample.regions[0].endFrame == 4);
    CHECK(sample.regions[0].loop);
    CHECK(sample.regions[0].loopStart == 1);
    CHECK(sample.regions[0].loopEnd == 4);
    CHECK(sample.regions[0].tune == 17);
    CHECK(sample.regions[0].transpose == 2);
    CHECK(sample.regions[0].volume == doctest::Approx(-6.0F));
    CHECK(sample.regions[0].pan == doctest::Approx(25.0F));
    CHECK(resolver.resolveSample(instrumentId).regions == sample.regions);
    CHECK(resolver.resolveSample("2222222222222222222222222222222x").regionCount == 0);
    CHECK(resolver.resolveSample("22222222222222222222222222222222 ").regionCount == 0);
    CHECK(resolver.resolveWavetable(wavetableId) == table);
}

TEST_CASE("local resolver rejects changed identities and escaping sample references")
{
    TempRoot root;
    const auto wavetables = root.path() / "Wavetables";
    const auto instruments = root.path() / "Samples";
    const auto tableFile = wavetables / "Synthetic.equatorwavetable";
    const auto instrumentFile = instruments / "Valid" / "Voice.roliinstrument";
    writeWavetable(tableFile, wavetableId);
    writeAudio(instrumentFile.parent_path() / "voice.roliaudio");
    writeInstrument(instrumentFile, instrumentHeaderId, "voice.roliaudio");
    writeInstrument(
        instruments / "Escaping" / "Voice.roliinstrument",
        "33333333333333333333333333333333",
        "../outside.roliaudio");
    synth::LocalAssetResolver resolver({wavetables}, {instruments});
    CHECK(resolver.resolveSample(escapingInstrumentId).regionCount == 0);

    writeWavetable(
        tableFile,
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CHECK(resolver.resolveWavetable(wavetableId) == nullptr);
    writeInstrument(
        instrumentFile,
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "voice.roliaudio");
    CHECK(resolver.resolveSample(instrumentId).regionCount == 0);
}

TEST_CASE("local resolver tries complete instrument copies in root order for the exact UUID")
{
    TempRoot root;
    const auto first = root.path() / "a-factory";
    const auto second = root.path() / "b-pack";
    const auto third = root.path() / "c-pack";
    const auto firstFile = first / "Voice.roliinstrument";
    const auto secondFile = second / "Voice.roliinstrument";
    const auto thirdFile = third / "Voice.roliinstrument";
    std::vector<std::uint8_t> legacy;
    append(legacy, "ROLI");
    appendU32(legacy, 1);
    append(legacy, instrumentHeaderId);
    legacy.push_back(0);
    appendU32(legacy, 2);
    appendU32(legacy, 0);
    writeBytes(firstFile, legacy);
    writeInstrument(secondFile, instrumentHeaderId, "voice.roliaudio", 20);
    writeAudio(second / "voice.roliaudio");
    writeInstrument(thirdFile, "33333333333333333333333333333333", "voice.roliaudio");
    writeAudio(third / "voice.roliaudio");

    synth::LocalAssetResolver missing({}, {first, third});
    CHECK(missing.resolveSample(instrumentId).regionCount == 0);
    CHECK(missing.resolveSample(escapingInstrumentId).regionCount == 2);

    synth::LocalAssetResolver fallback({}, {first, second, third});
    const auto sample = fallback.resolveSample(instrumentId);
    REQUIRE(sample.regionCount == 2);
    CHECK(sample.regions[0].lowNote == 20);
    CHECK(sample.regions[0].audio == sample.regions[1].audio);
    CHECK(fallback.resolveSample(instrumentHeaderId).regions == sample.regions);

    writeInstrument(firstFile, instrumentHeaderId, "voice.roliaudio");
    writeAudio(first / "voice.roliaudio");
    synth::LocalAssetResolver priority({}, {first, second, third});
    const auto preferred = priority.resolveSample(instrumentId);
    REQUIRE(preferred.regionCount == 2);
    CHECK(preferred.regions[0].lowNote == 24);

    writeBytes(first / "voice.roliaudio", {'b', 'a', 'd'});
    synth::LocalAssetResolver invalidAudio({}, {first, second});
    const auto valid = invalidAudio.resolveSample(instrumentId);
    REQUIRE(valid.regionCount == 2);
    CHECK(valid.regions[0].lowNote == 20);

    writeInstrument(firstFile, instrumentHeaderId, "missing.roliaudio");
    synth::LocalAssetResolver absentAudio({}, {first, second});
    const auto complete = absentAudio.resolveSample(instrumentId);
    REQUIRE(complete.regionCount == 2);
    CHECK(complete.regions[0].lowNote == 20);
    writeInstrument(secondFile, instrumentHeaderId, "missing.roliaudio");
    synth::LocalAssetResolver neither({}, {first, second});
    CHECK(neither.resolveSample(instrumentId).regionCount == 0);
}

TEST_CASE("an instrument copy with an unreadable region does not return a partial map")
{
    TempRoot root;
    const auto first = root.path() / "first";
    const auto second = root.path() / "second";
    std::vector<std::uint8_t> partial;
    append(partial, "ROLI");
    appendU32(partial, 1);
    append(partial, instrumentHeaderId);
    partial.push_back(0);
    appendRegion(partial, "voice.roliaudio", 24, 59);
    appendRegion(partial, "missing.roliaudio", 60, 96);
    writeBytes(first / "Voice.roliinstrument", partial);
    writeAudio(first / "voice.roliaudio");
    writeInstrument(second / "Voice.roliinstrument", instrumentHeaderId, "voice.roliaudio", 20);
    writeAudio(second / "voice.roliaudio");

    synth::LocalAssetResolver fallback({}, {first, second});
    const auto sample = fallback.resolveSample(instrumentId);
    REQUIRE(sample.regionCount == 2);
    CHECK(sample.regions[0].lowNote == 20);
    synth::LocalAssetResolver incomplete({}, {first});
    CHECK(incomplete.resolveSample(instrumentId).regionCount == 0);
}
