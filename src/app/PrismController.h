#pragma once

#include "PrismCache.h"
#include "PrismJobRunner.h"
#include "PrismLocalImport.h"

#include "panels/PrismPanel.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <vector>

namespace solstice::app {

/**
 * Connects the PRISM panel to the local WAV importer.
 *
 * The app owns the controller. The shell must outlive it. Construct, call,
 * and destroy it on the JUCE message thread. The controller sets the PRISM
 * callback of the shell and shows or hides its panel. It sends imports and
 * cache reopens to the job runner and drains their results with a timer, so
 * the message thread never waits for file work. Import and cache errors show
 * in the panel. Destruction hides the panel, cancels pending work, and waits
 * for the active worker.
 */
class PrismController final : private juce::Timer
{
public:
    /**
     * Construction performs no I/O. With an empty cache root, the panel shows an
     * error for each import or reopen, and the controller does no file work.
     */
    PrismController(ui::AppShell& shell, std::filesystem::path cacheRoot);
    ~PrismController() override;

    PrismController(const PrismController&) = delete;
    PrismController& operator=(const PrismController&) = delete;

    /** Shows or hides the panel. The first show lists the cached sources. */
    void toggle();
    /** Handles one panel action. The panel callback calls it. Tests can call it. */
    void act(const ui::PrismAction& action);
    /** Drains the finished jobs and updates the panel. The timer calls it. Tests can call it. */
    void drain();
    /** Returns the panel. The controller owns it. */
    ui::PrismPanel& panel() noexcept { return panel_; }

private:
    void timerCallback() override;
    void startImport(const std::filesystem::path& path);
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
    std::uint64_t activeJob_ = 0;
    std::set<std::uint64_t> catalogJobs_;
    std::vector<PrismLocalSource> recent_;
    ui::PrismPanelModel model_;
    bool listed_ = false;
};

} // namespace solstice::app
