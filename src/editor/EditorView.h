#pragma once

#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/LowerWorkspace.h"
#include "panels/PerformancePanel.h"
#include "panels/PresetBrowserPage.h"
#include "panels/RoutingPage.h"
#include "panels/SaveAsPanel.h"
#include "panels/SeaboardPage.h"
#include "panels/SynthPage.h"
#include "panels/UnsavedDialog.h"
#include "shell/AppShell.h"

namespace solstice::editor
{
/**
 * The shared editor window content: the app shell, the SYNTH, ROUTING,
 * EFFECTS, and SEABOARD pages, the PERFORM view of the SEABOARD tab, the lower workspace, GLOBAL, the unsaved
 * dialog, the preset browser, and SAVE AS.
 *
 * The product window owns one view and shows shell() as its content. The view
 * owns every component. An EditorController connects the components in
 * attach and must detach before the view is destroyed. Construct, use, and
 * destroy the view on the JUCE message thread. Allocation can throw an
 * exception.
 */
class EditorView final
{
public:
    /** Makes the components. The shell shows one fixed canvas, so the help and the tooltip scale with it. */
    EditorView();

    EditorView(const EditorView&) = delete;
    EditorView& operator=(const EditorView&) = delete;

    [[nodiscard]] ui::AppShell& shell() noexcept { return shell_; }
    [[nodiscard]] ui::SynthPage& synth() noexcept { return synth_; }
    [[nodiscard]] ui::RoutingPage& routing() noexcept { return routing_; }
    [[nodiscard]] ui::EffectsPage& effects() noexcept { return effects_; }
    [[nodiscard]] ui::LowerWorkspace& workspace() noexcept { return workspace_; }
    [[nodiscard]] ui::GlobalPanel& global() noexcept { return global_; }
    [[nodiscard]] ui::UnsavedDialog& unsaved() noexcept { return unsaved_; }
    [[nodiscard]] ui::PresetBrowserPage& browser() noexcept { return browser_; }
    [[nodiscard]] ui::SaveAsPanel& saveAs() noexcept { return saveAs_; }
    [[nodiscard]] ui::SeaboardPage& seaboard() noexcept { return seaboard_; }
    [[nodiscard]] ui::PerformancePanel& perform() noexcept { return perform_; }

private:
    ui::AppShell shell_;
    ui::SynthPage synth_;
    ui::RoutingPage routing_;
    ui::EffectsPage effects_;
    ui::LowerWorkspace workspace_;
    ui::GlobalPanel global_;
    ui::UnsavedDialog unsaved_;
    ui::PresetBrowserPage browser_;
    ui::SaveAsPanel saveAs_;
    ui::SeaboardPage seaboard_;
    ui::PerformancePanel perform_;
};
} // namespace solstice::editor
