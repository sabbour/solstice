#pragma once

#include "PrismCache.h"
#include "PrismJobRunner.h"
#include "PrismLocalImport.h"
#include "PrismYouTubeSearch.h"

#include "panels/PrismPanel.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace solstice::app {

/**
 * Connects the PRISM panel to the local WAV importer and the YouTube source.
 *
 * The app owns the controller. The shell must outlive it. Construct, call,
 * and destroy it on the JUCE message thread. The controller sets the PRISM
 * callback of the shell and shows or hides its panel. It sends imports, cache
 * reopens, tool checks, tool installs, YouTube searches, and YouTube imports
 * to the job runner and drains their results with a timer, so the message
 * thread never waits for file, process, or network work. One job at a time
 * can use the panel activity row. A result applies only if it belongs to the
 * current job. Errors show in the panel. Destruction hides the panel, cancels
 * pending work, and waits for the active worker.
 */
class PrismController final : private juce::Timer
{
public:
    /**
     * Construction performs no I/O. With an empty cache root, the panel shows an
     * error for each import or reopen, and the controller does no file work.
     * toolManifest is the tracked YouTube tool list that ships next to the
     * app. An empty path or an empty cache root hides the YouTube section. The
     * tools go below cacheRoot/tools, and conversions stage below
     * cacheRoot/staging. Tests can give a process runner, so no real process
     * starts. An empty runner uses the safe Windows process wrapper.
     */
    PrismController(ui::AppShell& shell, std::filesystem::path cacheRoot,
                    std::filesystem::path toolManifest = {}, PrismProcessRunner processRunner = {});
    ~PrismController() override;

    PrismController(const PrismController&) = delete;
    PrismController& operator=(const PrismController&) = delete;

    /** Shows or hides the panel. The first show lists the cached sources. */
    void toggle();
    /** Handles one panel action. The panel callback calls it. Tests can call it. */
    void act(const ui::PrismAction& action);
    /** Drains the finished jobs and updates the panel. The timer calls it. Tests can call it. */
    void drain();
    /**
     * Installs the YouTube tools from a folder that the user chose. The folder
     * chooser calls it. Tests can call it. The call starts a job and returns.
     */
    void installTools(const std::filesystem::path& folder);
    /** Returns the job runner. The controller owns it. Tests can fill its workers to hold a job in the queue. */
    PrismJobRunner& runner() noexcept { return runner_; }
    /** Returns the panel. The controller owns it. */
    ui::PrismPanel& panel() noexcept { return panel_; }

private:
    enum class JobKind
    {
        None,
        Local,
        Tools,
        Search,
        YouTube
    };
    struct Inbox;
    struct Outcome;

    void timerCallback() override;
    void startImport(const std::filesystem::path& path);
    void checkTools();
    void chooseToolFolder();
    void startSearch(const juce::String& query);
    void startYouTubeImport();
    std::uint64_t submit(JobKind kind, std::function<Outcome(const std::function<bool()>&)> work);
    void begin(JobKind kind, const juce::String& activity, const juce::String& detail);
    void applyOutcome(Outcome outcome);
    bool busy() const noexcept { return activeJob_ != 0; }
    void startReopen(const juce::String& sourceId, const juce::String& name);
    bool refuseWithoutCache();
    void listCachedSources();
    void apply(PrismLocalImportResult result);
    void remember(const PrismLocalSource& source, bool front);
    void show(const PrismLocalSource& source);
    void publish();

    ui::AppShell& shell_;
    ui::PrismPanel panel_;
    PrismCache cache_;
    PrismJobRunner runner_;
    PrismLocalImporter importer_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::filesystem::path manifest_;
    PrismProcessRunner process_;
    std::shared_ptr<Inbox> inbox_;
    std::uint64_t activeJob_ = 0;
    JobKind activeKind_ = JobKind::None;
    std::uint64_t activeToken_ = 0;
    std::uint64_t checkToken_ = 0;
    std::uint64_t nextToken_ = 0;
    std::vector<PrismYouTubeSearchItem> results_;
    // Runner job ID to outcome token, for each submitted job without a terminal runner update.
    std::map<std::uint64_t, std::uint64_t> jobTokens_;
    std::set<std::uint64_t> catalogJobs_;
    std::vector<PrismLocalSource> recent_;
    ui::PrismPanelModel model_;
    bool listed_ = false;
};

} // namespace solstice::app
