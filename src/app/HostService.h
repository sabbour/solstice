#pragma once

#include "PerformanceParameters.h"
#include "PresetReload.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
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
    /** Replaces parameter discovery. The message thread calls it. */
    using ParameterListStep = std::function<host::ParameterResult()>;
    /** Replaces plugin state reads. The message thread calls it. */
    using StateStep = std::function<host::PluginStateBlob()>;
    /** Replaces plugin state writes. The message thread calls it. */
    using SetStateStep =
        std::function<host::HostResult(const host::PluginStateBlob&)>;
    /** Replaces live audio opening. The message thread calls it. */
    using OpenAudioStep = std::function<host::HostResult()>;

    /**
     * Replaces host work in app tests. The message thread calls each step,
     * except the hash step. The service borrows the call targets until
     * destruction. Each result reports its own failure.
     */
    struct TestHooks
    {
        HashStep hash;
        LoadStep load;
        ParameterListStep parameterList;
        StateStep state;
        SetStateStep setState;
        OpenAudioStep openAudio;
    };

    /** Borrows settings. Construction performs no I/O and cannot report a failure. */
    explicit HostService(juce::ApplicationProperties& settings);
    /**
     * Borrows settings and test steps. The message thread creates the service.
     * A test can observe load requests without a plugin. Empty steps use production work.
     */
    HostService(juce::ApplicationProperties& settings,
                HashStep hashStep,
                LoadStep loadStep);
    /**
     * Borrows settings and host test steps. The message thread creates and
     * destroys the service. Hook errors follow the production failure path.
     */
    HostService(juce::ApplicationProperties& settings, TestHooks hooks);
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
    /**
     * Returns the current performance parameter result. The service owns it.
     * The message thread reads it. The optional is empty before discovery.
     */
    [[nodiscard]] const std::optional<host::PerformanceParameters>&
        performanceParameters() const noexcept;
    /**
     * Delivers one timer step for a test revision. The message thread calls it.
     * A stale or inactive revision has no effect.
     */
    void timerStepForTesting(std::uint64_t revision);
    /**
     * Delivers one reload action for a test revision. The service copies the
     * action. The message thread calls it. A stale action has no effect.
     */
    void reloadActionForTesting(std::uint64_t revision,
                                const host::PresetReloadAction& action);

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
    void stepTimer(std::uint64_t revision);
    void stopAndClose();
    void finishPluginLoad(std::uint64_t revision,
                          const std::filesystem::path& bundle,
                          bool saveSelection);
    [[nodiscard]] host::ParameterResult listParameters();
    [[nodiscard]] host::PluginStateBlob readState();
    [[nodiscard]] host::HostResult writeState(const host::PluginStateBlob& state);
    [[nodiscard]] host::HostResult openAudio();
    [[nodiscard]] bool hasSession() const noexcept;
    void showError(std::string detail);
    void showStatus(ui::HostState state, juce::String text, juce::String detail = {});

    juce::ApplicationProperties& settings_;
    juce::ThreadPool worker_ { 1 };
    HashStep hashStep_;
    LoadStep loadStep_;
    ParameterListStep parameterListStep_;
    StateStep stateStep_;
    SetStateStep setStateStep_;
    OpenAudioStep openAudioStep_;
    RevisionGuard revisions_;
    std::uint64_t timerRevision_ = 0;
    bool started_ = false;
    bool saveSelection_ = false;
    std::filesystem::path loadingBundle_;
    std::unique_ptr<host::HostSession> session_;
    bool testSessionLoaded_ = false;
    std::unique_ptr<host::PresetReload> reload_;
    std::unique_ptr<host::LiveAudio> liveAudio_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::function<void(const ui::HostStatusModel&)> statusCallback_;
    std::optional<host::PerformanceParameters> performanceParameters_;
    std::shared_ptr<int> lifetime_ { std::make_shared<int>(0) };
};
} // namespace solstice::app
