#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <variant>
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
    bool upgrade = false;
    std::string error;
};

/// The panel asks the app for a new model after a change of the name, the
/// description, the type, or a tag. The request holds all panel values.
struct EditSaveAs
{
    SaveAsRequest request;
};

/// The panel asks the app to write the request. mode is the action that the
/// user clicked: `Save As` or `Update`. The app writes over an existing file
/// only when mode is Update.
struct SubmitSaveAs
{
    SaveAsRequest request;
    SaveAsMode mode = SaveAsMode::SaveAs;
};

/// The panel asks the app to close it without a write. Cancel and Escape send it.
struct CancelSaveAs
{
};

/// One typed action from the Save As panel. A value type. Any thread can copy it.
/// Copy can throw an allocation exception.
using SaveAsAction = std::variant<EditSaveAs, SubmitSaveAs, CancelSaveAs>;
/// Gets each action of the Save As panel on the JUCE message thread.
using SaveAsActionCallback = std::function<void(const SaveAsAction&)>;

} // namespace solstice::ui
