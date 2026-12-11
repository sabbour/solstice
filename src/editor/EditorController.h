#pragma once

#include "EditorEngine.h"
#include "EditorPlatform.h"
#include "PresetHistory.h"
#include "PresetSession.h"
#include "PresetWiring.h"

namespace solstice::editor
{
/**
 * Owns the production session and edit wiring for one editor instance.
 *
 * The product keeps the engine and controller alive in message-thread storage.
 * The controller borrows the engine. It owns the platform value, session,
 * state, history, and wiring. Constructor allocation can throw. Each method
 * runs on the JUCE message thread.
 */
class EditorController
{
public:
    EditorController(
        EditorEngine& engine,
        EditorPlatform platform,
        solstice::win::RuntimeLog* log = nullptr);
    ~EditorController();

    EditorController(const EditorController&) = delete;
    EditorController& operator=(const EditorController&) = delete;

    [[nodiscard]] PresetSession& session() noexcept { return session_; }
    [[nodiscard]] const PresetSession& session() const noexcept { return session_; }
    [[nodiscard]] PresetHistory& history() noexcept { return history_; }
    [[nodiscard]] EditorViewState& state() noexcept { return state_; }
    [[nodiscard]] const EditorViewState& state() const noexcept { return state_; }
    [[nodiscard]] PresetWiring& wiring() noexcept { return wiring_; }
    [[nodiscard]] const EditorPlatform& platform() const noexcept { return platform_; }

private:
    EditorEngine& engine_;
    EditorPlatform platform_;
    PresetSession session_;
    EditorViewState state_;
    PresetHistory history_;
    PresetWiring wiring_;
};
} // namespace solstice::editor
