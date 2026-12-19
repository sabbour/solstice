#include "AssetDecoder.h"
#include "LocalAssetResolver.h"
#include "Preset.h"
#include "RuntimePreset.h"

#include "Win.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace
{
namespace synth = solstice::synth;

double firstHarmonic(const std::vector<float>& samples, const std::size_t length)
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

std::optional<std::filesystem::path> firstFile(
    const std::filesystem::path& root,
    const std::string& extension)
{
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error)
        return std::nullopt;
    const std::filesystem::directory_options options =
        std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator iterator(root, options, error);
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end)
    {
        if (iterator->is_regular_file(error)
            && !error
            && iterator->path().extension() == extension)
        {
            return iterator->path();
        }
        iterator.increment(error);
    }
    return std::nullopt;
}

std::string hyphenateUuid(std::string_view id)
{
    return std::string(id.substr(0, 8)) + "-" + std::string(id.substr(8, 4)) + "-"
        + std::string(id.substr(12, 4)) + "-" + std::string(id.substr(16, 4)) + "-"
        + std::string(id.substr(20));
}

std::optional<std::pair<std::filesystem::path, std::string>> firstLegacyPreset(
    const std::filesystem::path& root, const synth::AssetResolver& resolver)
{
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    for (; !error && iterator != end; iterator.increment(error))
    {
        if (!iterator->is_regular_file(error) || error
            || iterator->path().extension() != ".equatorpreset")
            continue;
        std::ifstream input(iterator->path(), std::ios::binary);
        std::string bytes(
            std::istreambuf_iterator<char>(input), {});
        const auto parsed = solstice::preset::parse(bytes);
        if (solstice::preset::isEquator1Version(
                parsed.document->version().value)
            && synth::compileRuntimePreset(
                *parsed.document, resolver).preset)
            return std::pair {iterator->path(), std::move(bytes)};
    }
    return std::nullopt;
}

std::pair<double, double> renderLegacy(
    const synth::RuntimePreset& preset)
{
    synth::PresetProcessor processor(preset, 48000.0);
    synth::StereoBlock block;
    const synth::MidiEvent on {
        synth::MidiEvent::Type::NoteOn, 0, 60, 100, 1};
    const synth::MidiEvent off {
        synth::MidiEvent::Type::NoteOff, 0, 60, 0, 1};
    constexpr std::size_t frames = 96000;
    double peak = 0.0;
    double energy = 0.0;
    for (std::size_t start = 0; start < frames; start += block.frames)
    {
        const auto count = std::min(block.frames, frames - start);
        const synth::MidiEvent* event = nullptr;
        if (start == 0)
            event = &on;
        else if (start == 48000)
            event = &off;
        processor.processBlock(block, event, event ? 1U : 0U, count);
        for (std::size_t frame = 0; frame < count; ++frame)
        {
            REQUIRE(std::isfinite(block.left[frame]));
            REQUIRE(std::isfinite(block.right[frame]));
            peak = std::max(peak, std::max(
                static_cast<double>(std::abs(block.left[frame])),
                static_cast<double>(std::abs(block.right[frame]))));
            energy += block.left[frame] * block.left[frame]
                + block.right[frame] * block.right[frame];
        }
    }
    return {peak, std::sqrt(energy / (2.0 * frames))};
}
} // namespace

TEST_CASE("local ROLI assets decode")
{
    const auto documents = solstice::win::knownFolder(
        solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        std::exit(77);
    const auto root = documents.path / "ROLI" / "Equator2";
    const auto audio = firstFile(root, ".roliaudio");
    const auto wavetable = firstFile(root, ".equatorwavetable");
    const auto instrument = firstFile(root, ".roliinstrument");
    if (!audio || !wavetable || !instrument)
        std::exit(77);

    const auto decodedAudio = synth::decodeRoliAudio(*audio);
    INFO(decodedAudio.message);
    REQUIRE(decodedAudio.ok());
    CHECK(decodedAudio.value.frameCount() > 0);
    const auto decodedWavetable = synth::decodeEquatorWavetable(*wavetable);
    INFO(wavetable->string());
    INFO(decodedWavetable.message);
    REQUIRE(decodedWavetable.ok());
    CHECK(decodedWavetable.value.waveformCount() > 0);
    REQUIRE(decodedWavetable.value.samples.size()
        >= decodedWavetable.value.cycleLength);
    CHECK(firstHarmonic(
        decodedWavetable.value.samples,
        decodedWavetable.value.cycleLength) > 0.001);
    const auto decodedInstrument = synth::decodeRoliInstrument(*instrument);
    REQUIRE(decodedInstrument.ok());
    CHECK(!decodedInstrument.value.regions.empty());

    std::unique_ptr<synth::LocalAssetResolver> resolver;
    auto worker = std::thread([&] {
        resolver = std::make_unique<synth::LocalAssetResolver>();
    });
    worker.join();
    const auto* resolvedWavetable = resolver->resolveWavetable(
        decodedWavetable.value.id);
    REQUIRE(resolvedWavetable != nullptr);
    CHECK(resolvedWavetable->waveformCount() > 0);
    const auto resolvedSample = resolver->resolveSample(
        hyphenateUuid(decodedInstrument.value.uuid));
    REQUIRE(resolvedSample.regions != nullptr);
    REQUIRE(resolvedSample.regionCount > 0);
    CHECK(resolvedSample.regions[0].audio != nullptr);

    const auto roli = documents.path / "ROLI";
    const std::array<std::filesystem::path, 2> legacyRoots {
        roli / "Equator2" / "Factory Library" / "Presets" / "equator1",
        roli / "Soundpacks"};
    for (const auto& legacyRoot : legacyRoots)
    {
        const auto installed = firstLegacyPreset(legacyRoot, *resolver);
        INFO(legacyRoot);
        REQUIRE(installed);
        const auto parsed = solstice::preset::parse(installed->second);
        REQUIRE(solstice::preset::playable(*parsed.document));
        const auto compiled = synth::compileRuntimePreset(
            *parsed.document, *resolver);
        REQUIRE(compiled.preset);
        const auto [peak, rms] = renderLegacy(*compiled.preset);
        CHECK(peak > 0.0);
        CHECK(rms > 0.0);
        CHECK(*parsed.document->bytes() == installed->second);
    }
}

TEST_CASE("installed Alien Harmonia presets use the exact Synth Pad 1 asset")
{
    const auto documents = solstice::win::knownFolder(
        solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        return;
    const auto root = documents.path / "ROLI" / "Equator2" / "Factory Library" / "Presets"
        / "Geoffrey Gee";
    if (!std::filesystem::exists(root / "MPE" / "Alien Harmonia.equatorpreset"))
        return;
    const synth::LocalAssetResolver resolver;
    constexpr auto id = "772f4792-2df7-4d59-a963-95543a199608";
    const auto sample = resolver.resolveSample(id);
    REQUIRE(sample.regionCount == 7);
    for (std::size_t region = 0; region < sample.regionCount; ++region)
    {
        REQUIRE(sample.regions[region].audio != nullptr);
        CHECK(sample.regions[region].audio->frameCount() > 0);
    }
    for (const auto& mode : {"MPE", "Standard"})
    {
        const auto file = root / mode / "Alien Harmonia.equatorpreset";
        std::ifstream input(file, std::ios::binary);
        REQUIRE(input.good());
        const std::string bytes(std::istreambuf_iterator<char>(input), {});
        const auto parsed = solstice::preset::parse(bytes);
        REQUIRE(solstice::preset::playable(*parsed.document));
        REQUIRE(parsed.document->samplerInstruments().size() == 6);
        const auto& instruments = parsed.document->samplerInstruments();
        const auto found = std::find_if(instruments.begin(), instruments.end(),
            [](const auto& instrument) { return instrument.source == 3; });
        REQUIRE(found != instruments.end());
        CHECK(found->uuid.value == id);
        const auto compiled = synth::compileRuntimePreset(*parsed.document, resolver);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->sources[3].config.sampleRegions == sample.regions);
        CHECK(renderLegacy(*compiled.preset).first > 0.0);
        CHECK(*parsed.document->bytes() == bytes);
    }
}
