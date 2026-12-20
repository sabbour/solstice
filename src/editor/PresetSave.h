#pragma once

#include "panels/SaveAsModel.h"
#include "PresetSession.h"

#include <filesystem>
#include <functional>
#include <memory>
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
    const std::optional<std::filesystem::path>& openFile = std::nullopt);

/// A document that is not the open preset, for example a PRISM candidate, and
/// its Save As request. The caller owns the values on the message thread.
/// nameSuffix goes after the open preset name to make the first name.
/// current returns false when the document is old, so the panel refuses the
/// write. saved gets the new file after a successful write. Empty functions
/// mean an always current document and no notice.
struct CandidateSaveAs
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::string nameSuffix;
    std::function<bool()> current;
    std::function<void(const std::filesystem::path&)> saved;
};

/// Writes candidate as a new preset at file with a new UUID and metadata.
/// The open session does not change. The message thread calls it. An existing
/// file, a Factory Library target, a null or read-only candidate, or a write
/// error returns a failure and writes nothing. log can be null.
PresetSessionResult saveCandidateAs(
    std::shared_ptr<const preset::PresetDocument> candidate,
    const std::filesystem::path& factoryRoot,
    const std::filesystem::path& file,
    const PresetMetadata& metadata,
    solstice::win::RuntimeLog* log = nullptr);

} // namespace solstice::editor
