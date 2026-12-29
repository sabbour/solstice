#pragma once

#include "PerformanceParameters.h"
#include "LiveAudio.h"
#include "HostMidi.h"
#include "PresetReload.h"
#include "panels/MacroPad.h"
#include "components/PianoKeyboard.h"
#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <array>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::host
{
class HostSession;
class LiveAudio;
}

namespace solstice::win
{
class RuntimeLog;
}

namespace solstice::app
{
/**
 * Privacy-safe identity for one host operation.
 *
 * The caller owns the strings. The message thread copies the value. It has no
 * failure state and no process resources.
 */
struct HostPresetContext
{
    std::string basename;
    std::string version;
    std::string access;
};

/** Selects one prepared audio implementation. */
enum class AudioEngine
{
    RoliStudioPlayer,
    Solstice
};

/** Reports lifecycle state without changing the active sound. */
enum class AudioEnginePhase
{
    Idle,
    Loading,
    Ready,
    Error
};

/**
 * One backend-only engine status. The message thread owns each copy. A failed
 * candidate keeps activeEngine and generation unchanged and writes error.
 */
struct AudioEngineStatus
{
    AudioEngine activeEngine = AudioEngine::RoliStudioPlayer;
    AudioEngine requestedEngine = AudioEngine::RoliStudioPlayer;
    AudioEnginePhase phase = AudioEnginePhase::Idle;
    std::uint64_t generation = 0;
    std::string error;
};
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
    /** Replaces one live parameter write. The message thread calls it. */
    using ParameterValueStep =
        std::function<host::HostResult(
            const host::PerformanceParameter&, float)>;
    /** Replaces one candidate parameter write in app tests. */
    using CandidateParameterValueStep =
        std::function<host::HostResult(
            const host::PerformanceParameter&, float)>;
    /** Replaces one live parameter read. The message thread calls it. */
    using ParameterReadStep =
        std::function<host::ParameterValueResult(
            const host::PerformanceParameter&)>;
    /** Replaces live audio opening. The message thread calls it. */
    using OpenAudioStep = std::function<host::HostResult()>;
    /** Replaces native live audio opening and takes the engine. */
    using OpenEngineStep =
        std::function<host::HostResult(
            std::unique_ptr<host::LiveAudioEngine>)>;
    /** Observes native performance writes. The message thread calls it. The hook must not throw. */
    using NativePerformanceStep =
        std::function<void(const std::array<float, ui::liveMacroCount>&, float)>;
    /** Replaces live audio refresh after a full-state update. */
    using RefreshAudioStep = std::function<host::HostResult()>;
    /** Replaces local MIDI delivery. The message thread calls it. */
    using MidiStep =
        std::function<host::HostMidiCommandResult(
            const host::HostMidiCommand&)>;
    /** Replaces the live MIDI feedback read. The message thread calls it. */
    using FeedbackStep =
        std::function<host::HostMidiFeedbackSnapshot()>;
    /** Replaces the live output read. The message thread calls it. No value: no output. */
    using OutputStep =
        std::function<std::optional<host::LiveOutputSnapshot>()>;
    /** Compiles one native engine on the worker thread. */
    using CompileEngineStep =
        std::function<host::LiveAudioEngineResult(
            const solstice::preset::PresetDocument&, double)>;
    /** Publishes one engine on the message thread. */
    using PublishEngineStep =
        std::function<host::HostResult(
            std::unique_ptr<host::LiveAudioEngine>,
            std::uint64_t)>;
    /** Reports that the audio callback adopted one generation. */
    using AcceptEngineStep =
        std::function<bool(std::uint64_t)>;
    /** Releases one published candidate that was not adopted. */
    using RejectEngineStep =
        std::function<bool(std::uint64_t)>;
    /** Asks the active engine to reset at the next audio block under one new generation. */
    using ResetEngineStep =
        std::function<host::HostResult(std::uint64_t)>;
    /** Replaces one parameter text read. The message thread calls it. */
    using ParameterTextStep =
        std::function<host::ParameterTextResult(
            const host::PerformanceParameter&, float)>;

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
        ParameterValueStep setParameter;
        CandidateParameterValueStep setCandidateParameter;
        ParameterReadStep readParameter;
        OpenAudioStep openAudio;
        RefreshAudioStep refreshAudio;
        MidiStep midi;
        FeedbackStep feedback;
        ParameterTextStep parameterText;
        OutputStep output;
        CompileEngineStep compileEngine;
        PublishEngineStep publishEngine;
        AcceptEngineStep acceptEngine;
        OpenEngineStep openEngine;
        RejectEngineStep rejectEngine;
        ResetEngineStep resetEngine;
        NativePerformanceStep nativePerformance;
    };

    /** Borrows settings. Construction performs no I/O and cannot report a failure. */
    explicit HostService(juce::ApplicationProperties& settings);
    /** Borrows settings and a session log. The app keeps log alive after this service. */
    HostService(juce::ApplicationProperties& settings, solstice::win::RuntimeLog* log);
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

    /** Starts the native engine once. The message thread calls it. */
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
     * Installs the session log before host work starts.
     *
     * The app keeps log alive after the service. The message thread calls it.
     * It performs no I/O and cannot fail.
     */
    void setRuntimeLog(solstice::win::RuntimeLog* log);
    /**
     * Copies the privacy-safe identity used by the next reload.
     *
     * The message thread calls it before setDocument or reloadDocument. It
     * performs no I/O and cannot fail.
     */
    void setPresetContext(HostPresetContext context);
    /**
     * Sets the document to load after the current plugin becomes ready.
     * The service keeps the shared snapshot for later plugin replacements.
     * The message thread calls it. A null or unreadable document returns an error.
     */
    [[nodiscard]] host::HostResult setDocument(
        std::shared_ptr<const solstice::preset::PresetDocument> document);
    /**
     * Queues one document reload. With the ROLI engine, single-field edits wait
     * 350 ms and merge into one reload. With the Solstice engine, an edit
     * compiles at once and the new engine takes the sounding notes. A newer
     * edit skips an older compile that has not started. Preset replacements
     * cancel pending edits and start after any active reload finishes. The
     * message thread calls it. Missing host state keeps the document.
     */
    [[nodiscard]] host::HostResult reloadDocument(
        std::shared_ptr<const solstice::preset::PresetDocument> document,
        std::vector<host::PresetReadbackField> expectedFields = {},
        bool preserveLiveValues = true);
    /**
     * Starts one engine candidate without closing the active output. The
     * message thread calls it. The request keeps the active engine on compile,
     * prepare, load, or stale-candidate failure. It returns the request error
     * for invalid input only.
     */
    [[nodiscard]] host::HostResult selectAudioEngine(AudioEngine engine);
    /**
     * Changes the engine from the app menu. The message thread calls it. It
     * releases the held notes first and keeps the document. Solstice cancels a
     * VST3 load that has not finished and compiles the document. RoliStudioPlayer
     * reuses the loaded VST3, else loads the configured bundle, else opens the
     * VST3 picker. A change to the active ready engine does nothing. Load
     * failures go to the status callback, and the active engine keeps playing.
     * It returns the request error for invalid input only.
     */
    [[nodiscard]] host::HostResult switchAudioEngine(AudioEngine engine);
    /** Returns the backend engine lifecycle state. It cannot fail. */
    [[nodiscard]] AudioEngineStatus audioEngineStatus() const noexcept;
    /**
     * Sends one normalized macro value to its discovered live parameter.
     * The message thread calls it. Unavailable host state returns an error.
     */
    [[nodiscard]] host::HostResult setMacroValue(int macro, double value);
    /** Message thread. Stores native note and pad settings. Invalid values return an error. */
    [[nodiscard]] host::HostResult setPerformanceConfig (const synth::PerformanceConfig& config);
    /** Message thread. Stores standalone native BPM for the active and future engine. Invalid values return an error. */
    [[nodiscard]] host::HostResult setStandaloneTempo(double value) noexcept;
    /** Returns the five current live values and host availability. */
    [[nodiscard]] ui::LiveMacros liveMacros() const;
    /**
     * Sets the app output level. The level is not part of the preset. The
     * service stores it in settings and writes it to the active engine and
     * any VST3 candidate.
     * The message thread calls it. A value outside 0 to 1 returns an error and
     * changes nothing. A failed parameter write returns its error and keeps the
     * stored level.
     */
    [[nodiscard]] host::HostResult setOutputLevel(double value);
    /**
     * Returns the stored level, native unity at native startup, or the VST3
     * value after its first load. It is empty before a level is available.
     * The message thread calls it.
     */
    [[nodiscard]] std::optional<double> outputLevel() const;
    /**
     * Returns a function that gives the VST3 text of an output level, for
     * example "-6.0 dB". The function returns empty text while no VST3 is
     * active or loading, when it gives no text, and after the service is gone.
     * The caller can keep the function. Call it and the function on the
     * message thread.
     */
    [[nodiscard]] std::function<juce::String(double)> outputLevelFormat() const;
    /**
     * Sends a MIDI reset to the active engine: note-off for each local note, then
     * All Notes Off and All Sound Off on each channel. The active Solstice
     * engine also resets at the next audio block under a new state
     * generation, so destinationStamp changes at once. It changes no preset
     * byte. The message thread calls it. Closed live audio only clears the
     * local notes. It cannot fail.
     */
    void resetMidi();
    /**
     * Returns the device manager of live audio while audio is open, or
     * nullptr. The service owns it. The message thread calls it and keeps the
     * pointer only until the next host call.
     */
    [[nodiscard]] juce::AudioDeviceManager* audioDevices() noexcept;
    /**
     * Turns one MIDI input on or off and stores the choice for the next start.
     * The message thread calls it. Closed live audio only stores the choice.
     */
    void setMidiInputEnabled(const juce::String& identifier, bool enabled);
    /**
     * Returns the stored MPE layout for all MIDI inputs, or the Studio Player
     * default: MPE on, the lower zone, and 15 member channels. The message
     * thread calls it.
     */
    [[nodiscard]] host::MpeLayout mpeLayout() const;
    /**
     * Stores one MPE layout for all MIDI inputs. Live audio sends its MPE
     * Configuration Message, and the plugin gets the same MPE parameters now
     * and after each load, so it does not keep another layout. The message
     * thread calls it. A failed parameter write returns its error and keeps
     * the stored layout.
     */
    [[nodiscard]] host::HostResult setMpeLayout(const host::MpeLayout& layout);
    /** Returns the stored Quarter tones switch, or off. The message thread calls it. */
    [[nodiscard]] bool quarterTones() const;
    /**
     * Stores the Quarter tones switch for the next start. The native engine
     * applies it to new strikes from the next audio block. The hosted Studio
     * Player ignores it and keeps the stored value. The message thread calls it.
     */
    void setQuarterTones(bool enabled);
    /** Returns the stored validated native tuning, or Standard defaults. The message thread calls it. */
    [[nodiscard]] synth::TuningSettings tuning() const;
    /**
     * Stores native tuning for the next start and audio block. Invalid values
     * return false and leave the accepted setting unchanged.
     */
    [[nodiscard]] bool setTuning(const synth::TuningSettings& settings);
    /** Stores the current audio device state for the next start. The message thread calls it. */
    void saveAudioSettings();
    /**
     * Clears the stored audio and MIDI choices and opens the default devices
     * with every MIDI input on, the default MPE layout, and Quarter tones off. The message thread calls it. Closed live
     * audio only clears the choices.
     */
    void resetAudioSettings();
    /**
     * Maps one UI piano gesture into lower-zone member-channel commands.
     * The message thread calls it. Busy channels and invalid gestures return
     * accepted false with an error when available.
     */
    [[nodiscard]] host::HostMidiCommandResult pianoGesture(
        const ui::PianoGestureAction& action);
    /** Returns true when new local piano notes can start. */
    [[nodiscard]] bool pianoReady() const noexcept;
    /** Returns an independent copy of current host MIDI feedback. It cannot fail. */
    [[nodiscard]] host::HostMidiFeedbackSnapshot feedback() const;
    /**
     * Returns a copy of the latest live output snapshot. Closed live audio,
     * or open audio before its first published block, gives no value. The
     * message thread calls it. It cannot fail.
     */
    [[nodiscard]] std::optional<host::LiveOutputSnapshot> outputSnapshot();
    /** Message thread. Returns the native note tool activity, or the idle value without live audio. */
    [[nodiscard]] synth::PerformanceActivity performanceActivity() const;
    /**
     * Returns the latest live destination snapshot of the audio callback.
     * Closed live audio, or open audio before its first block, gives no
     * value. The message thread calls it. It cannot fail.
     */
    [[nodiscard]] std::optional<synth::LiveDestinationSnapshot> destinationSnapshot();
    /**
     * Copies the latest source traces of the audio callback into out. Closed
     * live audio, or no native publish yet, returns false and leaves out
     * unchanged. The message thread calls it. It cannot fail.
     */
    bool readSources(synth::LiveSourceSnapshot& out);
    /**
     * Message thread. Returns the rate of the open audio device, or no value
     * while live audio is closed. A preview clip must use this rate.
     */
    [[nodiscard]] std::optional<double> previewSampleRate() const noexcept;
    /**
     * Message thread. Plays one prepared clip in place of the live output.
     * The live engine keeps its notes. The clip gets the gain of the current
     * output level, and a later level change applies while it plays. Closed
     * live audio and the errors of LiveAudio::playPreview return an error
     * and play nothing. With loop, the clip repeats until stop.
     */
    [[nodiscard]] host::HostResult playPreview(
        std::unique_ptr<const host::LivePreviewClip> clip, std::size_t startFrame, bool loop = false);
    /** Message thread. Stops the preview clip. Closed live audio does nothing. It cannot fail. */
    void stopPreview() noexcept;
    /** Message thread. Moves the preview clip to a device frame. Closed live audio does nothing. It cannot fail. */
    void seekPreview(std::size_t frame) noexcept;
    /** Message thread. Pauses or continues the preview clip. Closed live audio does nothing. It cannot fail. */
    void pausePreview(bool paused) noexcept;
    /** Message thread. Returns the preview state. Closed live audio gives the stopped state. */
    [[nodiscard]] host::LivePreviewStatus previewStatus();
    /**
     * Returns the stamp of the native engine that plays the current
     * document. It gives no value while the hosted engine plays, while a
     * candidate waits, or when the active engine compiled another document,
     * for example after a rejected compile. The message thread calls it. It
     * cannot fail.
     */
    [[nodiscard]] std::optional<synth::LiveDestinationStamp> destinationStamp() const noexcept;
    /**
     * Records synthetic external MIDI through the LiveAudio input path.
     * The call runs on the message thread. Allocation can throw an exception.
     */
    void receiveExternalMidi(
        std::string_view sourceId, const juce::MidiMessage& message);
    /**
     * Returns the current performance parameter result. The service owns it.
     * The message thread reads it. The optional is empty before discovery.
     */
    [[nodiscard]] const std::optional<host::PerformanceParameters>&
        performanceParameters() const noexcept;
    /** Returns the current plugin generation. */
    [[nodiscard]] std::uint64_t generation() const noexcept;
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
    /** Runs one published-engine adoption check in a test. */
    void engineSwapStepForTesting();
    /** Message thread. Delivers one live delay-storage status in a test. */
    void delayStorageStatusForTesting(std::size_t slot);
    /** Returns the bundle owned by the accepted ROLI session. */
    [[nodiscard]] const std::filesystem::path&
        acceptedPluginBundleForTesting() const noexcept;
    /** Returns the bundle used by the current accepted or loading operation. */
    [[nodiscard]] const std::filesystem::path&
        currentPluginBundleForTesting() const noexcept;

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
    void onDebounceTimer();
    host::HostResult requestAudioEngine(AudioEngine engine, bool settingsEdit);
    void publishCompiledEngine(
        std::uint64_t requestRevision,
        AudioEngine engine,
        std::uint64_t documentRevision,
        std::shared_ptr<const solstice::preset::PresetDocument> document,
        host::LiveAudioEngineResult result);
    void pollEngineSwap();
    void completeEngineSwap();
    void clearDebounce();
    void stopAndClose(bool keepLiveAudio = false);
    void startReload(
        std::shared_ptr<const solstice::preset::PresetDocument> document,
        std::vector<host::PresetReadbackField> expectedFields,
        bool preserveLiveValues,
        int settlePolls);
    void finishReload();
    void finishAcceptedReload(
        const std::filesystem::path& bundle,
        bool saveSelection,
        const std::vector<host::PresetFieldMismatch>& mismatches);
    void pollRoliSwap();
    void beginPresetTransition(bool nativeEngine);
    void finishPresetTransition();
    [[nodiscard]] host::HostResult writeMacroValues();
    [[nodiscard]] host::HostResult readMacroValues();
    void updateNativePerformance() noexcept;
    [[nodiscard]] host::HostResult applyOutputLevel();
    // Message thread. Gives the current output level to preview clips, so they follow the master level.
    void syncPreviewLevel();
    [[nodiscard]] host::HostResult applyMpeLayout();
    [[nodiscard]] host::HostResult writeParameter(const host::PerformanceParameter& parameter, double value);
    [[nodiscard]] host::LiveAudioSettings audioSettings() const;
    void finishPluginLoad(std::uint64_t revision,
                          const std::filesystem::path& bundle,
                          bool saveSelection);
    [[nodiscard]] host::ParameterResult listParameters();
    [[nodiscard]] host::PluginStateBlob readState();
    [[nodiscard]] host::HostResult writeState(const host::PluginStateBlob& state);
    [[nodiscard]] host::HostResult openAudio();
    [[nodiscard]] host::HostResult refreshAudio();
    [[nodiscard]] host::HostResult writeActiveParameter(
        const host::PerformanceParameter& parameter, double value);
    [[nodiscard]] host::HostResult writeCandidateParameter(
        const host::PerformanceParameter& parameter, double value);
    [[nodiscard]] bool hasSession() const noexcept;
    [[nodiscard]] bool hasRoliCandidate() const noexcept;
    [[nodiscard]] const std::optional<host::PerformanceParameters>&
        reloadPerformanceParameters() const noexcept;
    [[nodiscard]] const host::MpeParameters&
        reloadMpeParameters() const noexcept;
    void acceptCandidateMetadata();
    void discardCandidateMetadata();
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> logFields(
        const HostPresetContext& context) const;
    void logHostCall(const char* step,
                     const char* outcome,
                     const HostPresetContext& context);
    void showError(std::string detail);
    void showNativeEngineError(std::string detail);
    void showNativeReady();
    void delayStorageStatus(std::size_t slot);
    void showStatus(ui::HostState state, juce::String text, juce::String detail = {}, bool presetBlocked = false);

    juce::ApplicationProperties& settings_;
    solstice::win::RuntimeLog* log_ = nullptr;
    juce::ThreadPool worker_ { 1 };
    HashStep hashStep_;
    LoadStep loadStep_;
    ParameterListStep parameterListStep_;
    StateStep stateStep_;
    SetStateStep setStateStep_;
    OpenAudioStep openAudioStep_;
    RefreshAudioStep refreshAudioStep_;
    ParameterValueStep parameterValueStep_;
    CandidateParameterValueStep candidateParameterValueStep_;
    ParameterReadStep parameterReadStep_;
    MidiStep midiStep_;
    FeedbackStep feedbackStep_;
    ParameterTextStep parameterTextStep_;
    OutputStep outputStep_;
    CompileEngineStep compileEngineStep_;
    PublishEngineStep publishEngineStep_;
    AcceptEngineStep acceptEngineStep_;
    OpenEngineStep openEngineStep_;
    RejectEngineStep rejectEngineStep_;
    ResetEngineStep resetEngineStep_;
    NativePerformanceStep nativePerformanceStep_;
    RevisionGuard revisions_;
    std::uint64_t timerRevision_ = 0;
    bool started_ = false;
    // The VST3 target of onboarding. The VST3 Engine command loads it when the settings have no selected bundle.
    std::filesystem::path setupVst3Target_;
    bool saveSelection_ = false;
    bool activeSaveSelection_ = false;
    std::filesystem::path loadingBundle_;
    std::filesystem::path activeBundle_;
    std::shared_ptr<host::HostSession> session_;
    std::shared_ptr<host::HostSession> candidateSession_;
    bool testSessionLoaded_ = false;
    std::unique_ptr<host::PresetReload> reload_;
    std::unique_ptr<host::LiveAudio> liveAudio_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::function<void(const ui::HostStatusModel&)> statusCallback_;
    std::optional<host::PerformanceParameters> performanceParameters_;
    std::optional<host::PerformanceParameters>
        candidatePerformanceParameters_;
    std::shared_ptr<const solstice::preset::PresetDocument> document_;
    // The documents of the active and the waiting native engine. A live destination value is current
    // only while the active one is document_.
    std::shared_ptr<const solstice::preset::PresetDocument> nativeDocument_;
    std::shared_ptr<const solstice::preset::PresetDocument> pendingNativeDocument_;
    std::vector<host::PresetReadbackField> activeExpectedFields_;
    std::vector<host::PresetReadbackField> pendingExpectedFields_;
    std::shared_ptr<const solstice::preset::PresetDocument> pendingDocument_;
    std::array<double, ui::liveMacroCount> liveMacroValues_ {};
    std::set<std::uint64_t> activePianoVoices_;
    std::set<std::uint64_t> ignoredPianoVoices_;
    bool reloadActive_ = false;
    bool audioOpen_ = false;
    bool preserveAudioOnLoadError_ = false;
    // True while the status shows a Solstice engine error. The next adopted Solstice engine shows Ready again.
    bool nativeErrorShown_ = false;
    std::size_t delayLimitedSlot_ = 0;
    // The file name, without the extension, of the preset of the latest Solstice engine request.
    std::string nativePresetName_;
    bool presetTransitionActive_ = false;
    bool pianoReady_ = false;
    bool activePreservesLiveValues_ = false;
    bool pendingPreservesLiveValues_ = true;
    bool roliSwapPending_ = false;
    std::vector<host::PresetFieldMismatch> roliSwapMismatches_;
    std::uint64_t roliSwapGeneration_ = 0;
    std::uint64_t nextReloadOperation_ = 0;
    std::uint64_t activeReloadOperation_ = 0;
    std::uint64_t engineRequestRevision_ = 0;
    // The worker skips a compile when a newer engine request exists.
    std::atomic<std::uint64_t> latestEngineRequest_ {0};
    // The request revision of the latest native settings edit.
    std::uint64_t nativeEditRequest_ = 0;
    std::uint64_t engineSwapGeneration_ = 0;
    std::uint64_t stateGeneration_ = 0;
    AudioEngine engineSwapTarget_ = AudioEngine::Solstice;
    AudioEngine activeAudioEngine_ = AudioEngine::RoliStudioPlayer;
    AudioEngine requestedAudioEngine_ = AudioEngine::RoliStudioPlayer;
    AudioEnginePhase audioEnginePhase_ = AudioEnginePhase::Idle;
    std::string audioEngineError_;
    HostPresetContext nextPresetContext_;
    HostPresetContext activePresetContext_;
    HostPresetContext pendingPresetContext_;
    class DebounceTimer final : private juce::Timer
    {
    public:
        explicit DebounceTimer(HostService& owner) : owner_(owner) {}

        void schedule(const int delayMs) { startTimer(delayMs); }
        void cancel() { stopTimer(); }
        [[nodiscard]] bool active() const noexcept { return isTimerRunning(); }

    private:
        void timerCallback() override
        {
            stopTimer();
            owner_.onDebounceTimer();
        }

        HostService& owner_;
    };

    std::optional<double> outputLevel_;
    host::MpeParameters mpeParameters_;
    host::MpeParameters candidateMpeParameters_;
    bool debouncePending_ = false;
    std::shared_ptr<const solstice::preset::PresetDocument> debouncedDocument_;
    std::vector<host::PresetReadbackField> debouncedExpectedFields_;
    bool debouncedPreservesLiveValues_ = true;
    HostPresetContext debouncedPresetContext_;
    DebounceTimer debounceTimer_ { *this };
    class EngineSwapTimer final : private juce::Timer
    {
    public:
        explicit EngineSwapTimer(HostService& owner) : owner_(owner) {}
        void schedule() { startTimer(10); }
        void cancel() { stopTimer(); }

    private:
        void timerCallback() override { owner_.pollEngineSwap(); }
        HostService& owner_;
    };
    EngineSwapTimer engineSwapTimer_ { *this };
    std::shared_ptr<int> lifetime_ { std::make_shared<int>(0) };
};
} // namespace solstice::app
