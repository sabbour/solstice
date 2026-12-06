#pragma once

#include "PresetReload.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace solstice::host
{
class HostSession;
class LiveAudio;
}

namespace solstice::app
{
/**
 * Resolves one configured bundle without I/O. Any thread can call it. The
 * caller owns the returned path. It returns an empty path when no source exists.
 */
[[nodiscard]] std::filesystem::path resolvePluginPath(
    const std::filesystem::path& settingValue,
    const std::filesystem::path& setupVst3Target);

/**
 * Maps a selected path to its VST3 bundle without I/O. Any thread can call it.
 * The caller owns the path. The function returns the input when no bundle exists.
 */
[[nodiscard]] std::filesystem::path pluginBundleFromSelection(
    const std::filesystem::path& selectedPath);

/**
 * Builds the x86-64 binary path without I/O. Any thread can call it. The
 * caller owns the path. The file can be missing.
 */
[[nodiscard]] std::filesystem::path bundleBinary(
    const std::filesystem::path& bundle);

/**
 * Checks the VST3 binary hash. A background thread can call it. A read failure
 * or hash mismatch returns an error string. The bundle stays unchanged.
 */
[[nodiscard]] std::string checkPatchedBundle(
    const std::filesystem::path& bundle);

/**
 * Tracks the current request revision. The message thread owns and calls it.
 * Revision overflow starts a new nonzero series. It has no failure state.
 */
class RevisionGuard final
{
public:
    /** Advances and returns one request revision. */
    [[nodiscard]] std::uint64_t advance() noexcept;
    /** Returns true when the revision is current. */
    [[nodiscard]] bool accepts(std::uint64_t revision) const noexcept;

private:
    std::uint64_t current_ = 0;
};

/**
 * Owns one host session, reload machine, live audio connection, and hash
 * worker. The creator must keep the service and settings alive on the JUCE
 * message thread.
 *
 * The creator must keep callback targets alive until destruction. Destruction
 * stops the timer, closes live audio, and waits for hash work. Host and device
 * errors go to the status callback.
 */
class HostService final : private juce::Timer
{
public:
    /** Replaces the hash step. The worker calls it on its background thread. */
    using HashStep = std::function<std::string(const std::filesystem::path&)>;
    /** Replaces the plugin load step. The message thread calls it for one revision. */
    using LoadStep = std::function<void(std::uint64_t,
                                        const std::filesystem::path&,
                                        bool)>;

    /** Borrows settings. Construction performs no I/O and cannot report a failure. */
    explicit HostService(juce::ApplicationProperties& settings);
    /**
     * Borrows settings and test steps. The message thread creates the service.
     * A test can observe load requests without a plugin. Empty steps use production work.
     */
    HostService(juce::ApplicationProperties& settings,
                HashStep hashStep,
                LoadStep loadStep);
    /** Closes live audio and waits for hash work on the message thread. */
    ~HostService() override;

    HostService(const HostService&) = delete;
    HostService& operator=(const HostService&) = delete;

    /** Starts the configured host once. The message thread calls it. */
    void start(const std::filesystem::path& setupVst3Target);
    /** Opens the VST3 selector. The message thread calls it. */
    void selectPlugin();
    /**
     * Loads one selected bundle. The message thread calls it. Errors go to the
     * status callback. The setting changes only after the bundle is ready.
     */
    void loadBundle(const std::filesystem::path& bundle, bool saveSelection);
    /** Installs one status callback. The message thread calls it. */
    void setStatusCallback(std::function<void(const ui::HostStatusModel&)> callback);

private:
    void beginLoad(const std::filesystem::path& selectedBundle, bool saveSelection);
    void publishHashResult(std::uint64_t revision,
                           const std::filesystem::path& bundle,
                           bool saveSelection,
                           std::string error);
    void loadPlugin(std::uint64_t revision,
                    const std::filesystem::path& bundle,
                    bool saveSelection);
    void runReloadAction(std::uint64_t revision,
                         const std::filesystem::path& bundle,
                         bool saveSelection,
                         const host::PresetReloadAction& action);
    void timerCallback() override;
    void stopAndClose();
    void showError(std::string detail);
    void showStatus(ui::HostState state, juce::String text, juce::String detail = {});

    juce::ApplicationProperties& settings_;
    juce::ThreadPool worker_ { 1 };
    HashStep hashStep_;
    LoadStep loadStep_;
    RevisionGuard revisions_;
    std::uint64_t timerRevision_ = 0;
    bool started_ = false;
    bool saveSelection_ = false;
    std::filesystem::path loadingBundle_;
    std::unique_ptr<host::HostSession> session_;
    std::unique_ptr<host::PresetReload> reload_;
    std::unique_ptr<host::LiveAudio> liveAudio_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::function<void(const ui::HostStatusModel&)> statusCallback_;
    std::shared_ptr<int> lifetime_ { std::make_shared<int>(0) };
};
} // namespace solstice::app
