#pragma once

#include "PresetSession.h"
#include "panels/PresetBrowserModel.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace solstice::editor
{

/** The dispatcher sends worker results to the owner thread. A call must not run inline. */
using LibraryMessageDispatch = std::function<void(std::function<void()>)>;

/**
 * One value-owned scan result from the two preset roots.
 *
 * A caller owns its rows and status. Any thread can copy the result. Read
 * failures become row errors or root states, and the scan does not return a
 * separate failure value.
 */
struct LibraryScan
{
    std::vector<ui::PresetRowModel> rows;
    ui::LibraryStatus status;
    std::uint64_t durationMilliseconds = 0;
    std::vector<std::int64_t> modifiedTicks;
    std::vector<ui::PackTileModel> soundpacks;
};

/**
 * Scans both roots without writes. A worker thread calls this function.
 *
 * The function owns its result. It reports file and folder errors in the
 * result. Allocation and standard filesystem exceptions can propagate.
 */
LibraryScan scanLibrary(const std::filesystem::path& factoryPresets,
                        const std::filesystem::path& myPresets);
/**
 * Runs scanLibrary and checks cancel between files and folders.
 *
 * A cancelled scan returns partial data. The caller discards that result.
 */
LibraryScan scanLibrary(const std::filesystem::path& factoryPresets,
                        const std::filesystem::path& myPresets,
                        const std::atomic<bool>& cancel);

/**
 * Optional test hooks for the library worker.
 *
 * The owner thread supplies each callback. dispatch receives a result
 * callback and must not call it on the worker. scan runs on the worker and
 * must return promptly after cancel becomes true. The owner keeps log alive
 * after this value. A null log disables scan records.
 */
struct PresetLibraryOptions
{
    LibraryMessageDispatch dispatch;
    std::function<LibraryScan(const std::filesystem::path&, const std::filesystem::path&,
                              const std::atomic<bool>&)> scan;
    std::function<void()> changed;
    solstice::win::RuntimeLog* log = nullptr;
};

/**
 * Owns the latest preset scan and one background scan worker.
 *
 * Construct, use, and destroy this value on the message thread. Results
 * arrive through dispatch. A newer generation replaces an older result.
 * Destruction cancels the running scan, drops queued work, and joins the
 * worker. Disk and format failures stay in LibraryScan, while allocation and
 * worker creation exceptions can propagate.
 */
class PresetLibrary final
{
public:
    /** Starts one stopped worker. The operation can throw std::system_error. */
    explicit PresetLibrary(PresetLibraryOptions options = {});
    /** Cancels the running scan, drops pending work, and joins the worker. */
    ~PresetLibrary();
    PresetLibrary(const PresetLibrary&) = delete;
    PresetLibrary& operator=(const PresetLibrary&) = delete;

    /**
     * Stores the roots and starts a read-only background scan. A non-empty
     * soundpacks root also gives Soundpack tiles from discoverSoundpackTiles.
     */
    void scan(const std::filesystem::path& factoryPresets,
              const std::filesystem::path& myPresets,
              const std::filesystem::path& soundpacks = {});
    /** Starts a new scan with the stored roots. It does nothing before the first scan call. */
    void refresh();

    /** Returns the latest completed result. The copy remains owned by the caller. */
    const LibraryScan& result() const;
    /** Sets the path that supplies loadedId for browser models. The value is copied. */
    void setLoadedPath(const std::optional<std::filesystem::path>& path);
    /** Copies favorite UUIDs for row models and query filtering on the message thread.
     *  The values have no external lifetime. Allocation can throw an exception.
     */
    void setFavorites(std::vector<std::string> uuids);
    /** Creates copied, filtered, and sorted browser data for the current result. */
    ui::PresetBrowserModel browserModel(ui::PresetQuery query) const;
    /** Returns copied rows that match query in display order. The function cannot fail. */
    std::vector<ui::PresetRowModel> visibleRows(const ui::PresetQuery& query) const;
    /** Returns the next selectable row ID, or nullopt when query has no selectable rows. */
    std::optional<std::string> adjacent(
        const std::optional<std::string>& id, int step,
        const ui::PresetQuery& query) const;
    /** Finds the row ID for path without regard to Windows path letter case. */
    std::optional<std::string> rowId(const std::filesystem::path& path) const;

private:
    void workerLoop();
    void applyScan(std::uint64_t generation, LibraryScan scan);

    struct Work
    {
        std::uint64_t generation = 0;
        std::filesystem::path factoryPresets;
        std::filesystem::path myPresets;
        std::filesystem::path soundpacks;
        std::shared_ptr<std::atomic<bool>> cancel;
    };

    LibraryMessageDispatch dispatch_;
    std::function<LibraryScan(const std::filesystem::path&, const std::filesystem::path&,
                              const std::atomic<bool>&)> scan_;
    std::function<void()> changed_;
    std::filesystem::path factoryPresets_;
    std::filesystem::path myPresets_;
    std::filesystem::path soundpacks_;
    std::optional<std::filesystem::path> loadedPath_;
    LibraryScan result_;
    std::vector<std::string> favorites_;
    bool favoritesLoaded_ = false;
    std::uint64_t generation_ = 0;
    std::optional<Work> pending_;
    std::shared_ptr<std::atomic<bool>> runningCancel_;
    bool stopping_ = false;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread worker_;
    std::shared_ptr<bool> lifetime_;
    solstice::win::RuntimeLog* log_ = nullptr;
};

} // namespace solstice::editor
