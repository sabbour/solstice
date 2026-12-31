#pragma once

#include "PluginState.h"
#include "PerformanceConfig.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace solstice::editor
{
class EditorController;
}

namespace solstice::synth
{
struct LiveOutputSnapshot;
struct LiveDestinationSnapshot;
struct LiveDestinationStamp;
struct LiveSourceSnapshot;
}

namespace solstice::plugin
{
class PluginEditorEngine;

/**
 * One short MIDI message. Any thread can copy it. quarterToneOffset asks for
 * +50 cents on a local note-on. The engine applies it only while Quarter tones
 * is on, and it does not change the CC 119 selection of the channel. In the
 * played MIDI, it reports the request of each local note-on that the audio
 * thread played.
 */
struct PluginMidiEvent
{
    std::array<std::uint8_t, 3> bytes {};
    std::uint8_t size = 0;
    bool local = false;
    bool quarterToneOffset = false;
};

/**
 * A copy of the processor state that the plug-in editor shows.
 * The control thread reads and copies it. The value owns each string.
 */
struct PluginEditorState
{
    std::string requestedPresetUuid;
    std::string acceptedPresetUuid;
    std::string error;
    PluginMpeLayout mpe;
    bool candidatePending = false;
};

/**
 * One copy of the open editor document: the exact requested bytes, their
 * document facts, and the state revision of that pair. The value owns each
 * string. Any thread can copy it.
 */
struct PluginDocumentSnapshot
{
    std::string bytes;
    PluginDocument document;
    std::uint64_t revision = 0;
};

/**
 * A Windows VST3 instrument around the shared Solstice preset processor.
 * The instance owns its preset candidates and decoded local assets.
 * The JUCE control thread owns state and preset calls. The audio thread calls
 * processBlock only. State and compile allocation errors become editor errors.
 */
class SolsticeAudioProcessor final : public juce::AudioProcessor
{
public:
    // Message thread. Installs an original Noise preset without external assets.
    SolsticeAudioProcessor();
    // Message thread. Stops all JUCE callbacks before it releases candidates.
    ~SolsticeAudioProcessor() override;

    SolsticeAudioProcessor (const SolsticeAudioProcessor&) = delete;
    SolsticeAudioProcessor& operator= (
        const SolsticeAudioProcessor&) = delete;

    /**
     * Message thread. Queues exact preset bytes for worker compilation.
     * The audio thread adopts one complete candidate at a block boundary.
     * It returns true after the request is stored. A compile error appears in editorState.
     */
    [[nodiscard]] bool loadPresetBytes (
        std::string bytes, bool keepPerformance = false);
    /**
     * Message thread. Stores one editor document change: the exact bytes and
     * their path, source, and saved digest, as one state revision. New bytes
     * start a worker compile. baseRevision is the revision that the editor
     * shows. A different current revision means that a host restore came
     * first, so the call changes nothing and returns no value. The same
     * bytes and facts keep the revision. The stored editor scale stays.
     */
    [[nodiscard]] std::optional<std::uint64_t> setDocument (
        std::string bytes,
        PluginDocument document,
        bool keepPerformance,
        std::uint64_t baseRevision);
    /** Any thread. Copies the document and its revision under the state lock. */
    [[nodiscard]] PluginDocumentSnapshot documentSnapshot() const;
    /** Any thread. Returns the current document revision. It cannot fail. */
    [[nodiscard]] std::uint64_t documentRevision() const;
    /** Any thread. Returns the stored canvas scale of the plug-in window. */
    [[nodiscard]] float editorScale() const;
    /**
     * Message thread. Stores the canvas scale of the plug-in window for the
     * host project. The value is held between the state scale limits. A
     * value that is not finite is ignored. The document revision stays.
     */
    void setEditorScale (float scale);
    /** Message thread. Tries the current requested preset again. */
    [[nodiscard]] bool retryPreset();
    /** Message thread. Stores the layout for host project state. */
    void setMpeLayout (const PluginMpeLayout& layout);
    /** Message thread. Copies the stored MPE layout. It cannot fail. */
    [[nodiscard]] PluginMpeLayout mpeLayout() const noexcept;
    /**
     * Message thread. Stores the Quarter tones switch for host project state.
     * The next audio block reads it. Held notes keep their offsets. It does
     * not change the preset bytes or the document revision.
     */
    void setQuarterTones (bool enabled);
    /** Any thread. Copies the stored Quarter tones switch under the state lock. */
    [[nodiscard]] bool quarterTones() const;
    /**
     * Control thread, one writer. Publishes a complete resolved pitch table for
     * new strikes. Invalid values return false. Project state and preset bytes stay unchanged.
     */
    [[nodiscard]] bool setTuning (const synth::TuningSettings& settings) noexcept;
    /**
     * Control thread, one writer. Stores a resolved pitch table in project state
     * and publishes it for new strikes. Invalid values return false.
     */
    [[nodiscard]] bool setStoredTuning (const synth::TuningSettings& settings) noexcept;
    /** Any thread. Copies the stored resolved pitch table under the state lock. */
    [[nodiscard]] synth::TuningSettings tuning() const;
    /** Any thread. Copies the exact requested preset bytes under the state lock. */
    [[nodiscard]] std::string requestedPresetBytes() const;
    /**
     * Any thread. Grows by one for each host state restore. The editor uses
     * it to show the restored preset. It cannot fail.
     */
    [[nodiscard]] std::uint64_t stateRestoreCount() const noexcept;
    /** Any thread. Returns true while the host prepared the processor. */
    [[nodiscard]] bool isPrepared() const noexcept;
    /** Message thread. Returns one performance parameter. Index 0 to 5. */
    [[nodiscard]] juce::AudioParameterFloat& performanceParameter (
        std::size_t index);
    /** Message thread. Stores native note and pad settings without a preset reload. Invalid values return false. */
    [[nodiscard]] bool setPerformanceConfig (const synth::PerformanceConfig& config) noexcept;
    /** Message thread. Copies the current native settings, including transient pad contact. */
    [[nodiscard]] synth::PerformanceConfig performanceConfig() const;
    /** Message thread. Invalid tempo returns false and leaves the instance unchanged. */
    [[nodiscard]] bool setClockSettings (synth::ClockSettings settings);
    /** Non-audio threads. Returns a copy of the project clock under the state lock. */
    [[nodiscard]] synth::ClockSettings clockSettings() const;
    /**
     * Message thread, one writer. Queues one local editor MIDI message. The
     * audio thread adds it at the start of the next block. Returns false
     * when the queue is full.
     */
    [[nodiscard]] bool queueLocalMidi (const PluginMidiEvent& event) noexcept;
    /**
     * Message thread, one writer. Stops one editor note when its Note Off did
     * not fit in the local queue. The audio thread plays the owned Note Off
     * with velocity after the local MIDI that was queued before this call.
     * It stops no DAW voice and no effect tail. It cannot fail. It ignores an
     * invalid channel, note, or velocity.
     */
    void stopLocalNote (int channel, int note, int velocity) noexcept;
    /**
     * Message thread, one reader. Moves the MIDI that the audio thread
     * played into out and returns the count. overflow becomes true when the
     * audio thread dropped messages. It does not allocate.
     */
    std::size_t readPlayedMidi (
        PluginMidiEvent* out, std::size_t capacity, bool& overflow) noexcept;
    /** Message thread. Copies the latest output. Returns false before the first block. */
    bool readOutput (synth::LiveOutputSnapshot& out) noexcept;
    /**
     * Message thread. Copies the latest live destination snapshot. Each
     * nonempty block publishes one. Returns false before the first block.
     */
    bool readLiveDestination (synth::LiveDestinationSnapshot& out) noexcept;
    /**
     * Message thread. Copies the latest source traces of the native engine.
     * Returns false and leaves out unchanged before the first publish.
     */
    bool readSources (synth::LiveSourceSnapshot& out) noexcept;
    /**
     * Any thread. Returns the stamp that a snapshot has when the audio plays
     * the latest requested preset after the latest reset. A waiting,
     * rejected, or canceled compile gives a stamp that no snapshot has yet.
     * It cannot fail.
     */
    [[nodiscard]] synth::LiveDestinationStamp liveDestinationStamp() const noexcept;
    /** Any thread. Returns what the native note tools played in the latest block. It cannot fail. */
    [[nodiscard]] synth::PerformanceActivity performanceActivity() const noexcept;
    /** Message thread. Stops all voices at the next block. It cannot fail. */
    void stopNotes() noexcept;
    /**
     * Message thread. Returns the editor controller that keeps the open
     * preset, history, and library while the editor window closes. The
     * processor makes it on the first call and owns it. Allocation can throw.
     */
    [[nodiscard]] editor::EditorController& editorController();
    /**
     * Test control. Pauses one completed compile on the worker before publication.
     * The hook owns no plugin lifetime. The test must keep its state alive.
     */
    void setCompilePublishHookForTesting (
        std::function<void (std::uint64_t)> hook);
    /**
     * Test control. Pauses one editor document commit after its revision is
     * stored and before its compile is queued.
     */
    void setDocumentCommitHookForTesting (
        std::function<void (std::uint64_t)> hook);
    /**
     * Test thread. Runs once after local MIDI collection and before a block reset.
     * The callback must not throw. Production processors never set it.
     */
    void setAfterLocalCollectionHookForTesting (std::function<void()> hook);
    /** Test control. Returns true after the worker publishes a ready candidate. */
    [[nodiscard]] bool candidateReadyForTesting() const noexcept;
    /** Test control. Returns DAW events after layout expansion in the last block. */
    [[nodiscard]] std::size_t
    processedDawMidiEventCountForTesting() const noexcept;
    /** Test control. Returns local events after layout expansion in the last block. */
    [[nodiscard]] std::size_t
    processedLocalMidiEventCountForTesting() const noexcept;
    /** Test control. Reports equal-offset DAW-before-local merge order. */
    [[nodiscard]] bool
    mergedDawBeforeLocalAtEqualOffsetForTesting() const noexcept;
    /** Message thread. Returns an independent editor state snapshot. */
    [[nodiscard]] PluginEditorState editorState();

    /** Any thread. Returns the stable processor name. It cannot fail. */
    const juce::String getName() const override;
    /** Message thread. Rebuilds native processors at the host sample rate. */
    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    /** Message thread. Stops the prepared state after the host stops callbacks. */
    void releaseResources() override;
    /** Message thread. Clears voices and effect state. It cannot fail. */
    void reset() override;
    /** Any thread. Accepts no audio input and one stereo output. */
    bool isBusesLayoutSupported (
        const BusesLayout& layouts) const override;
    /** Audio thread. Renders MIDI without allocation or preset parsing. */
    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi) override;
    /** Any thread. Returns true. */
    bool hasEditor() const override;
    /** Message thread. Makes the shared Solstice editor window. */
    juce::AudioProcessorEditor* createEditor() override;
    /** Any thread. Returns true. It cannot fail. */
    bool acceptsMidi() const override;
    /** Any thread. Returns false. It cannot fail. */
    bool producesMidi() const override;
    /** Any thread. Returns false. It cannot fail. */
    bool isMidiEffect() const override;
    /** Any thread. Returns one conservative effect tail length. */
    double getTailLengthSeconds() const override;
    /** Any thread. Returns one program. It cannot fail. */
    int getNumPrograms() override;
    /** Any thread. Returns program zero. It cannot fail. */
    int getCurrentProgram() override;
    /** Message thread. Ignores a program selection because the target has one program. */
    void setCurrentProgram (int index) override;
    /** Any thread. Returns the single Solstice program name. */
    const juce::String getProgramName (int index) override;
    /** Message thread. Ignores a name change. */
    void changeProgramName (int index, const juce::String& name) override;
    /** Control thread. Writes a copy of the versioned state. */
    void getStateInformation (juce::MemoryBlock& destination) override;
    /** Control thread. Keeps the last sound when state compilation fails. */
    void setStateInformation (
        const void* data, int sizeInBytes) override;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
    // The editor parts are destroyed before impl_, so no editor call reaches a freed processor.
    std::unique_ptr<PluginEditorEngine> editorEngine_;
    std::unique_ptr<editor::EditorController> editorController_;
};
} // namespace solstice::plugin
