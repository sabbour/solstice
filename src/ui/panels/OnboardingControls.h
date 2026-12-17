#pragma once

#include "theme/Tokens.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace solstice::ui
{
/** Value state for one ROLI Studio Player file. It has no resources and any thread can copy it. */
enum class TargetState
{
    Missing,
    Original,
    Patched,
    Unsupported,
    Busy,
    Unreadable
};

/** Value state for one original backup. It has no resources and any thread can copy it. */
enum class BackupState
{
    None,
    ValidOriginal,
    Mismatch
};

/** Value state for one required folder. It has no resources and any thread can copy it. */
enum class FolderState
{
    Ready,
    Missing,
    Invalid
};

/** Value state for one onboarding action. It has no resources and any thread can copy it. */
enum class OnboardingAction
{
    PatchPair,
    RecoverPair,
    ChangeFolder,
    CreateFolders,
    RetryInspection,
    Continue
};

/**
 * One user action from the onboarding page. The page makes the value and
 * passes it to the app callback on the message thread. folderIndex is the
 * index into OnboardingViewModel::folders for ChangeFolder. Only a row with
 * canChange sends ChangeFolder. folderIndex is 0 for the other actions.
 */
struct OnboardingActionEvent
{
    OnboardingAction action;
    std::size_t folderIndex { 0 };
};

/**
 * Data for one target row. The app owns the strings and copies them to the page.
 * Any thread can copy this value. It performs no I/O and cannot fail.
 * label is the file name. path is the folder that contains the file.
 */
struct OnboardingTargetViewModel
{
    std::string label;
    std::string path;
    std::string version;
    TargetState state { TargetState::Missing };
    std::string shortHash;
    BackupState backupState { BackupState::None };
};

/**
 * Data for one folder row. The app owns the strings and copies them to the page.
 * Any thread can copy this value. It performs no I/O and cannot fail.
 * canChange shows the Change button. The Soundpacks row keeps it false,
 * because Solstice resolves the Soundpacks root and shows it as read-only text.
 */
struct OnboardingFolderViewModel
{
    std::string label;
    std::string path;
    FolderState state { FolderState::Missing };
    bool canChange { false };
};

/**
 * Onboarding display state. The app owns and fills the value. The page copies
 * it on the message thread. All strings are UTF-8. folders is in display order.
 */
struct OnboardingViewModel
{
    OnboardingTargetViewModel exeTarget;
    OnboardingTargetViewModel vst3Target;
    std::array<OnboardingFolderViewModel, 2> folders;
    bool pendingRecovery { false };
    bool busy { false };
    double progress { 0.0 };
    std::string progressText;
    std::string errorText;
    bool journalCheckFailed { false };
};

/**
 * Visible and enabled state of each onboarding control. The caller owns this value.
 * Any thread can copy it. It performs no I/O and cannot fail.
 */
struct OnboardingControls
{
    bool patchEnabled { false };
    bool recoverShown { false };
    bool recoverEnabled { false };
    bool changeFolderEnabled { false };
    bool createFoldersShown { false };
    bool createFoldersEnabled { false };
    bool retryShown { false };
    bool retryEnabled { false };
    bool continueEnabled { false };
    std::optional<OnboardingAction> primaryAction;
    std::string continueHint;
};

/**
 * UTF-8 status text and tone for one row. The caller owns this value.
 * Any thread can copy it. It performs no I/O and cannot fail.
 */
struct StatusPresentation
{
    std::string label;
    StatusTone tone;
};

/** Makes the status line of a target row. It is pure. Any thread can call it. It cannot fail. */
StatusPresentation presentTarget(const OnboardingTargetViewModel& target);
/** Makes the status of a folder row. It is pure. Any thread can call it. It cannot fail. */
StatusPresentation presentFolder(const OnboardingFolderViewModel& folder);
/** Makes the control state for a view model. It is pure. Any thread can call it. It cannot fail. */
OnboardingControls deriveControls(const OnboardingViewModel& viewModel);
} // namespace solstice::ui
