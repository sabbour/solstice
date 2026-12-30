#pragma once

#include "EditorEngine.h"
#include "HostService.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::app
{
/**
 * Adapts the desktop host service to the shared editor engine boundary.
 *
 * The owner keeps the host service alive longer than this adapter. The JUCE
 * message thread calls each function. Normal host failures return in
 * CommitResult. Allocation errors may propagate.
 */
class DesktopEditorEngine final : public solstice::editor::EditorEngine
{
public:
    explicit DesktopEditorEngine(
        HostService& host,
        std::function<void(const std::string&)> showMessage = {});

    solstice::editor::EngineStatus status() const override;
    void setStatusCallback(
        std::function<void(const solstice::editor::EngineStatus&)> callback) override;
    solstice::editor::CommitResult applyPreset(
        solstice::editor::DocumentCommit commit,
        std::vector<std::string> changedFields,
        bool keepLiveValues) override;
    void retry() override;
    ui::LiveMacros liveMacros() const override;
    solstice::editor::CommitResult setPerformance(
        solstice::editor::PerformanceControl control,
        double value,
        solstice::editor::GestureEdge edge) override;
    solstice::editor::CommitResult setPerformanceConfig(const synth::PerformanceConfig& config) override;
    synth::PerformanceConfig performanceConfig() const override { return performanceConfig_; }
    synth::PerformanceActivity performanceActivity() const override { return host_.performanceActivity(); }
    bool standaloneClockAvailable() const override;
    solstice::editor::CommitResult setStandaloneTempo(double value) override;
    solstice::editor::CommitResult pianoGesture(
        const ui::PianoGestureAction& action) override;
    void resetNotes() override;
    solstice::editor::EngineFeedback feedback() const override;
    synth::LiveOutputSnapshot output() const override;
    bool sourceOutput(synth::LiveSourceSnapshot& out) const override { return host_.readSources(out); }
    solstice::editor::MpeLayout mpe() const override;
    solstice::editor::CommitResult setMpe(
        const solstice::editor::MpeLayout& layout) override;
    std::uint64_t generation() const noexcept override;
    std::optional<double> masterLevel() const override;
    std::string masterText(double value) const override;
    bool pianoReady() const override;
    int pitchBendRange() const override;
    /** Returns the stored native tuning shared by Settings and the playing views. */
    solstice::synth::TuningSettings tuning() const override;
    /** Stores and applies tuning through HostService. Unavailable or invalid tuning returns an error. */
    solstice::editor::CommitResult setTuning(const synth::TuningSettings& settings) override;
    /** True while the Solstice engine plays or loads. */
    bool nativeAudio() const override;
    /** True while the Solstice engine plays or loads, because it applies each edit to the held notes. */
    bool livePreview() const override;
    /** Solstice before the first engine starts, the requested engine while a change loads, else the active engine. */
    solstice::editor::EngineChoice engineChoice() const override;
    /** Sends the change to HostService::switchAudioEngine. */
    solstice::editor::CommitResult selectEngine(
        solstice::editor::EngineChoice engine) override;
    /** Opens the VST3 picker of the host service. */
    void chooseVst3() override;

private:
    HostService& host_;
    std::function<void(const std::string&)> showMessage_;
    solstice::editor::EngineStatus status_;
    std::optional<solstice::editor::DocumentCommit> lastCommit_;
    std::vector<std::string> lastChangedFields_;
    bool lastKeepLiveValues_ { true };
    synth::PerformanceConfig performanceConfig_;
};
} // namespace solstice::app
