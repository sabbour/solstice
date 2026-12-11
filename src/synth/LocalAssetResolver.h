#pragma once

#include "RuntimePreset.h"

#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace solstice::synth
{
/**
 * Resolves exact preset IDs from local Wavetable and instrument files.
 * The resolver owns decoded tables, samples, and region maps until it is destroyed.
 * Call scanning and resolution off the audio thread. File and identity errors return no asset.
 * Allocation errors propagate. Do not destroy the resolver while a processor borrows its assets.
 */
class LocalAssetResolver final : public AssetResolver
{
public:
    /**
     * Scans the standard factory and installed Soundpack roots under Public Documents.
     * Call this constructor only on a worker thread. It scans the catalogs synchronously.
     * A missing folder or an unreadable file produces no index entry. Allocation errors propagate.
     */
    LocalAssetResolver();

    /**
     * Scans wavetableRoots, then instrumentRoots, and keeps the first file for each exact ID.
     * Call this constructor only off the audio thread because it scans the catalogs synchronously.
     * Root order sets duplicate-ID priority. File errors produce no index entry. Allocation errors propagate.
     */
    LocalAssetResolver(std::vector<std::filesystem::path> wavetableRoots,
                       std::vector<std::filesystem::path> instrumentRoots);

    ~LocalAssetResolver() override;

    LocalAssetResolver(const LocalAssetResolver&) = delete;
    LocalAssetResolver& operator=(const LocalAssetResolver&) = delete;
    LocalAssetResolver(LocalAssetResolver&&) = delete;
    LocalAssetResolver& operator=(LocalAssetResolver&&) = delete;

    /**
     * Returns an owned immutable table for id, or null when the file is missing, changed, or invalid.
     * Call this off the audio thread. Allocation and decoder exceptions propagate.
     */
    [[nodiscard]] const DecodedWavetable* resolveWavetable(std::string_view id) const override;

    /**
     * Returns owned audio and a complete region map for id, or an empty value when resolution fails.
     * Call this off the audio thread. Allocation and decoder exceptions propagate.
     */
    [[nodiscard]] ResolvedSample resolveSample(std::string_view id) const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace solstice::synth
