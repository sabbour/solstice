#pragma once

#include "EditorEngine.h"
#include "SolsticeAudioProcessor.h"

#include <juce_events/juce_events.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::editor
{
class EditorController;
}

namespace solstice::plugin
{
/**
 * The shared editor sound boundary of one VST3 instance.
 *
 * The processor owns the engine and keeps it alive while its editor
 * controller lives. The engine borrows the processor. It sends edits as exact
 * preset bytes, sets the six performance parameters with host automation
 * edges, and queues piano MIDI for the audio thread. Construct, call, and
 * destroy it on the JUCE message thread. Allocation can throw an exception.
 * Preset compile failures appear in status, not in a CommitResult.
 */
class PluginEditorEngine final
    : public editor::EditorEngine,
      private juce::Timer
{
public:
    explicit PluginEditorEngine (SolsticeAudioProcessor& processor);
    ~PluginEditorEngine() override;

    PluginEditorEngine (const PluginEditorEngine&) = delete;
    PluginEditorEngine& operator= (const PluginEditorEngine&) = delete;

    editor::EngineStatus status() const override;
    void setStatusCallback (
        std::function<void (const editor::EngineStatus&)> callback) override;
    editor::CommitResult applyPreset (
        editor::DocumentCommit commit,
        std::vector<std::string> changedFields,
        bool keepLiveValues) override;
    void documentSaved (const editor::DocumentCommit& commit) override;
    void retry() override;
    ui::LiveMacros liveMacros() const override;
    editor::CommitResult setPerformance (
        editor::PerformanceControl control,
        double value,
        editor::GestureEdge edge) override;
    editor::CommitResult setPerformanceConfig (const synth::PerformanceConfig& config) override;
    synth::PerformanceConfig performanceConfig() const override;
    std::optional<synth::ClockSettings> projectClock() const override;
    editor::CommitResult setProjectClock (synth::ClockSettings settings) override;
    synth::PerformanceActivity performanceActivity() const override;
    editor::CommitResult pianoGesture (
        const ui::PianoGestureAction& action) override;
    void resetNotes() override;
    void releaseInput() noexcept override;
    editor::EngineFeedback feedback() const override;
    synth::LiveOutputSnapshot output() const override;
    bool sourceOutput (synth::LiveSourceSnapshot& out) const override { return processor_.readSources (out); }
    editor::MpeLayout mpe() const override;
    editor::CommitResult setMpe (const editor::MpeLayout& layout) override;
    synth::TuningSettings tuning() const override;
    editor::CommitResult setTuning (const synth::TuningSettings& settings) override;
    std::uint64_t generation() const noexcept override;
    std::optional<std::uint64_t> documentRevision() const noexcept override;
    std::optional<double> masterLevel() const override;
    bool pianoReady() const override;
    /** The plugin always plays the native Solstice synth. */
    bool nativeAudio() const override { return true; }

    /**
     * Sets the function that runs when the processor document revision is
     * not the revision that the editor shows, for example after a host state
     * restore. It runs on the message thread from the engine timer.
     */
    void setRestoreCallback (std::function<void()> callback);
    /**
     * Opens the processor document in the controller with its path, source,
     * and saved digest, and starts the history again. It does nothing when
     * the controller already shows that revision. A preset that does not
     * parse leaves the controller unchanged.
     */
    void showProcessorPreset (editor::EditorController& controller);
    /** Returns the processor document revision that the editor shows. */
    [[nodiscard]] std::uint64_t shownRevision() const noexcept { return shownRevision_; }

private:
    struct ChannelState
    {
        int pressure = 0;
        int pitchBend = 8192;
        int slide = 64;
    };

    void timerCallback() override;
    void endGestures() noexcept;
    void updateStatus();
    void drainMidi() const;
    bool sendLocal (std::uint8_t status, int data1, int data2, bool quarterToneOffset = false);
    int allocateChannel() const;

    SolsticeAudioProcessor& processor_;
    std::function<void (const editor::EngineStatus&)> statusCallback_;
    std::function<void()> restoreCallback_;
    editor::EngineStatus status_;
    std::uint64_t restoreCount_ = 0;
    // Zero is never a processor revision, so the first showProcessorPreset always restores.
    std::uint64_t shownRevision_ = 0;
    std::array<bool, 6> gestureActive_ {};
    // Key: gesture pointer. Value: the 1-based MIDI channel and the note.
    std::map<int, std::pair<int, int>> pianoVoices_;
    // True for each channel whose last played editor note-on started on the +50 cent row. Index: channel - 1.
    mutable std::array<bool, 16> raisedChannels_ {};
    // Message-thread copy of the MIDI that the audio thread played.
    // The first table is DAW-owned MIDI, and the second is editor-owned MIDI.
    mutable std::array<
        std::array<std::array<std::uint8_t, 128>, 16>, 2> velocity_ {};
    mutable std::array<ChannelState, 16> channels_ {};
    mutable std::vector<editor::EngineFeedbackNote> released_;
    mutable std::unique_ptr<synth::LiveOutputSnapshot> output_;
};
} // namespace solstice::plugin
