#pragma once

#include "PerformanceConfig.h"
#include "panels/PerformancePanel.h"

namespace solstice::editor
{
/**
 * Converts native performance settings to the PERFORM view and back. The two forms hold the same values, so a
 * round trip returns the same setting. Any thread can call these functions. They own no state and cannot fail.
 */
[[nodiscard]] ui::PerformanceSettings performanceSettings(const synth::PerformanceConfig& config);
/** Converts the view settings. Values outside the native range stay as they are, so validation can refuse them. */
[[nodiscard]] synth::PerformanceConfig performanceConfig(const ui::PerformanceSettings& settings);
/** Copies the clock and note report for the panel. Any thread can call it. It owns no state and cannot fail. */
[[nodiscard]] ui::PerformancePlayback performancePlayback(const synth::PerformanceActivity& activity);
/** Returns the PERFORM view model for the engine settings, the live macros, and the piano state. */
[[nodiscard]] ui::PerformancePanelModel performanceModel(const synth::PerformanceConfig& config,
                                                         const ui::LiveMacros& live,
                                                         bool pianoEnabled,
                                                         const juce::String& pianoStatus);
} // namespace solstice::editor
