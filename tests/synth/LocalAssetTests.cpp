#include "AssetDecoder.h"
#include "LocalAssetResolver.h"

#include "Win.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <cmath>
#include <filesystem>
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
}
