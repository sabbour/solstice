#pragma once

#include "PluginState.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace solstice::plugin
{
/**
 * A copy of the state shown by a future plug-in editor.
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
    [[nodiscard]] bool loadPresetBytes (std::string bytes);
    /** Message thread. Tries the current requested preset again. */
    [[nodiscard]] bool retryPreset();
    /** Message thread. Stores the layout for host project state. */
    void setMpeLayout (const PluginMpeLayout& layout);
    /**
     * Test control. Pauses one completed compile on the worker before publication.
     * The hook owns no plugin lifetime. The test must keep its state alive.
     */
    void setCompilePublishHookForTesting (
        std::function<void (std::uint64_t)> hook);
    /** Test control. Returns true after the worker publishes a ready candidate. */
    [[nodiscard]] bool candidateReadyForTesting() const noexcept;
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
    /** Any thread. Returns false. This slice has no plug-in editor. */
    bool hasEditor() const override;
    /** Message thread. Returns null because this slice has no plug-in editor. */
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
};
} // namespace solstice::plugin
