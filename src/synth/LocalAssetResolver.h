#pragma once

#include "AssetDecoder.h"
#include "RuntimePreset.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace solstice::synth
{
inline constexpr std::size_t defaultRetainedInstrumentBytes = 512U * 1024U * 1024U;

/**
 * The file index of the local Wavetable and instrument catalogs, plus the
 * decoded assets that resolvers share. The index does not change after the
 * scan. A file that a later install adds needs a new catalog. Resolvers share
 * ownership of the catalog. Construct it off the audio thread. Resolvers on
 * different threads can use one catalog at the same time.
 */
class LocalAssetCatalog final
{
public:
    /**
     * Scans the standard factory and installed Soundpack roots under Public Documents.
     * It reads Equator 1 digital waveform cycles from the installed Equator2 or Studio Player VST3.
     * Call this constructor only on a worker thread. It scans the catalogs synchronously.
     * A missing folder or an unreadable file produces no index entry. Allocation errors propagate.
     */
    LocalAssetCatalog();

    /**
     * Scans wavetableRoots, then instrumentRoots. It keeps the first wavetable and all instrument copies for each exact ID.
     * Call this constructor only off the audio thread because it scans the catalogs synchronously.
     * Root order sets duplicate-ID priority. Instruments use the first complete copy for an ID.
     * It strongly retains recent decoded instruments up to retainedInstrumentBytes.
     * A larger instrument stays shared only while an active resolver owns it.
     * File errors produce no index entry. Allocation errors propagate.
     * vendorPlugins lists Equator2 or Studio Player VST3 files or bundles, in priority order.
     * The first use of an Equator 1 digital waveform code reads the digital cycles from them.
     */
    LocalAssetCatalog(std::vector<std::filesystem::path> wavetableRoots,
                      std::vector<std::filesystem::path> instrumentRoots,
                      std::size_t retainedInstrumentBytes
                          = defaultRetainedInstrumentBytes,
                      std::vector<std::filesystem::path> vendorPlugins = {});

    ~LocalAssetCatalog();

    LocalAssetCatalog(const LocalAssetCatalog&) = delete;
    LocalAssetCatalog& operator=(const LocalAssetCatalog&) = delete;

private:
    friend class LocalAssetResolver;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * Resolves exact preset IDs from local Wavetable and instrument files.
 * The resolver keeps each decoded table, sample, and region map that it returns until it is destroyed.
 * Resolvers share active assets. The catalog retains recent sample sets up to
 * its byte limit, so a later resolver can reuse them.
 * Call scanning and resolution off the audio thread. One resolver serves one thread at a time.
 * No usable copy returns no asset. Allocation errors propagate.
 * Do not destroy the resolver while a processor borrows its assets.
 */
class LocalAssetResolver final : public AssetResolver
{
public:
    /** Scans a new standard catalog. See LocalAssetCatalog(). */
    LocalAssetResolver();

    /** Scans a new catalog of explicit roots. See LocalAssetCatalog(wavetableRoots, instrumentRoots). */
    LocalAssetResolver(std::vector<std::filesystem::path> wavetableRoots,
                       std::vector<std::filesystem::path> instrumentRoots);

    /**
     * Uses a scanned catalog and does not scan. Any thread off the audio thread can call it.
     * A null catalog throws std::invalid_argument.
     */
    explicit LocalAssetResolver(std::shared_ptr<LocalAssetCatalog> catalog);

    ~LocalAssetResolver() override;

    LocalAssetResolver(const LocalAssetResolver&) = delete;
    LocalAssetResolver& operator=(const LocalAssetResolver&) = delete;
    LocalAssetResolver(LocalAssetResolver&&) = delete;
    LocalAssetResolver& operator=(LocalAssetResolver&&) = delete;

    /**
     * Returns a named or legacy numeric built-in table, or an owned immutable file table for id.
     * Equator 1 codes 6, 15 to 22 and 40 to 48 return digital cycle n-4 from the first vendor
     * plugin that contains the digital cycle block.
     * A missing, changed, or invalid file returns null.
     * Call this off the audio thread. Allocation and decoder exceptions propagate.
     */
    [[nodiscard]] const DecodedWavetable* resolveWavetable(std::string_view id) const override;

    /**
     * Returns owned audio and a complete region map for id, or an empty value when resolution fails.
     * The UUID can use 32 hexadecimal digits or the same digits with standard hyphens.
     * It tries copies of that exact UUID in scan order and never selects another UUID.
     * Call this off the audio thread. Allocation and decoder exceptions propagate.
     */
    [[nodiscard]] ResolvedSample resolveSample(std::string_view id) const override;

    /**
     * Returns the first instrument in scan order whose .roliinstrument or .sfz file name, without the extension,
     * equals name. It loads that file through its own UUID, as resolveSample does. An unknown name returns an
     * empty value. Call this off the audio thread. Allocation and decoder exceptions propagate.
     */
    [[nodiscard]] ResolvedSample resolveSampleByName(std::string_view name) const override;

    /**
     * Decodes one region for an idle graph without retaining the full instrument.
     * A normalized index selects a granular region. Otherwise it uses middle C at velocity 100,
     * or the first region when no region covers that note. The caller owns the result.
     * Worker thread only. An unreadable asset returns empty audio. Allocation errors propagate.
     */
    [[nodiscard]] DecodedAudio previewSample(std::string_view id, std::optional<double> index) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace solstice::synth
