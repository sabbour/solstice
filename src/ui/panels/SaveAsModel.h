#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace solstice::ui
{

/// The preset type that the Save As panel writes.
/// The value owns no state, is message-thread data, and cannot fail.
enum class SaveAsPresetType
{
    Mpe,
    Standard
};

/// Values that the Save As panel submits.
/// The request owns its strings on the message thread. It does not validate
/// input and cannot fail.
struct SaveAsRequest
{
    std::string name;
    SaveAsPresetType type = SaveAsPresetType::Mpe;
    std::vector<std::string> tags;
    std::string description;
};

/// The file action that the Save As panel presents.
/// The value owns no state, is message-thread data, and cannot fail.
enum class SaveAsMode
{
    SaveAs,
    Update
};

/// The current target and state for one Save As panel.
/// The app owns the value on the message thread. Validation reports errors in
/// error and leaves an invalid model unavailable. The model performs no file I/O.
struct SaveAsModel
{
    SaveAsRequest request;
    std::filesystem::path target;
    SaveAsMode mode = SaveAsMode::SaveAs;
    bool available = false;
    std::string error;
};

} // namespace solstice::ui
