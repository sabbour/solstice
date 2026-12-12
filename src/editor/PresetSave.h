#pragma once

#include "panels/SaveAsModel.h"
#include "PresetSession.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace solstice::editor
{

/// Returns a Windows file-name error for one preset name.
/// The caller owns the input and result. Any thread can call it. The empty result
/// means that the name is valid. Text conversion errors return a reason.
std::string presetNameError(std::string_view name);

/// Builds root metadata from one panel request and puts the type tag last.
/// The caller owns the result. The message thread can call it. Invalid metadata
/// reaches saveAs, which returns planner diagnostics without changing the session.
PresetMetadata saveAsMetadata(const ui::SaveAsRequest& request);

/// Builds the target and action for the Save As panel.
/// The app owns returned paths and strings. The message thread calls this function.
/// File-system errors return an unavailable model with a reason in error.
ui::SaveAsModel saveAsModel(
    const std::filesystem::path& myPresets,
    const ui::SaveAsRequest& request,
    const std::optional<std::filesystem::path>& openFile = std::nullopt,
    bool upgrade = false);

} // namespace solstice::editor
