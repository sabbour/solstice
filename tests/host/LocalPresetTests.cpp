#include "LiveAudioEngine.h"
#include "Preset.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace
{
namespace host = solstice::host;
namespace preset = solstice::preset;

struct Render
{
    std::uint64_t hash = 14695981039346656037ULL;
    double rms = 0.0;
};

std::optional<std::string> readFile(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(file), {});
}

// The editor session opens an older factory preset as its 2.0.11 copy, so the engine gets the same document here.
std::shared_ptr<const preset::PresetDocument> sessionDocument(std::string bytes)
{
    auto parsed = preset::parse(std::move(bytes));
    if (parsed.document == nullptr || parsed.document->valid() || !preset::canUpgradeTo2011(*parsed.document))
        return parsed.document;
    return preset::upgradeTo2011(*parsed.document).document;
}

Render render(host::LiveAudioEngine& engine)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;
    constexpr int blocks = 94;
    engine.prepare(sampleRate, block);
    juce::AudioBuffer<float> buffer(2, block);
    Render result;
    double energy = 0.0;
    for (int index = 0; index < blocks; ++index)
    {
        juce::MidiBuffer midi;
        if (index == 0)
            midi.addEvent(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), 0);
        if (index == blocks / 2)
            midi.addEvent(juce::MidiMessage::noteOff(2, 60), 0);
        buffer.clear();
        engine.processBlock(buffer, midi);
        for (int channel = 0; channel < 2; ++channel)
            for (int frame = 0; frame < block; ++frame)
            {
                const auto sample = buffer.getSample(channel, frame);
                energy += static_cast<double>(sample) * sample;
                std::uint32_t bits = 0;
                std::memcpy(&bits, &sample, sizeof(bits));
                result.hash = (result.hash ^ bits) * 1099511628211ULL;
            }
    }
    engine.release();
    result.rms = std::sqrt(energy / (2.0 * block * blocks));
    return result;
}
} // namespace

TEST_CASE("named local presets compile to different sounds or name the blocked rule")
{
    const auto publicDocuments = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::Documents);
    if (!publicDocuments.status.ok || !documents.status.ok)
        std::exit(77);
    const auto factory = publicDocuments.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    struct Case
    {
        std::filesystem::path path;
        std::string blockedBy;
    };
    const std::vector<Case> cases {
        { documents.path / "ROLI" / "Equator2" / "Presets" / "init MPE.equatorpreset", {} },
        { factory / "Electric Himalaya" / "MPE" / "Alumin Sub Bass.equatorpreset",
          "Effect 10 (Compressor) is unsupported." },
        { factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
          "Effect 12 (Compressor) is unsupported." },
    };

    std::vector<Render> renders;
    for (const auto& item : cases)
    {
        auto bytes = readFile(item.path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        INFO(item.path.filename().u8string());
        INFO(compiled.error);
        MESSAGE(item.path.filename().u8string() << ": " << (compiled.ok() ? "compiled" : compiled.error));
        if (!compiled.ok())
        {
            // A blocked preset must name the exact rule, so the editor can show why the previous sound continues.
            REQUIRE_FALSE(item.blockedBy.empty());
            CHECK(compiled.error == item.blockedBy);
            continue;
        }
        const auto rendered = render(*compiled.engine);
        MESSAGE("hash " << rendered.hash << " rms " << rendered.rms);
        CHECK(rendered.rms > 1.0e-4);
        for (const auto& earlier : renders)
        {
            CHECK(rendered.hash != earlier.hash);
            CHECK(std::abs(rendered.rms - earlier.rms) > 1.0e-6);
        }
        renders.push_back(rendered);
    }
    CHECK_FALSE(renders.empty());
}
