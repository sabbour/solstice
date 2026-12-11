#include "EditorController.h"

#include <utility>

namespace solstice::editor
{
EditorController::EditorController(
    EditorEngine& engine,
    EditorPlatform platform,
    solstice::win::RuntimeLog* log)
    : engine_(engine),
      platform_(std::move(platform)),
      session_(platform_.paths.factoryPresets, log),
      wiring_(session_, state_, engine_)
{
    history_.observe(session_);
}

EditorController::~EditorController() = default;
} // namespace solstice::editor
