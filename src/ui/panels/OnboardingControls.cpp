#include "panels/OnboardingControls.h"

#include <algorithm>
#include <cctype>

namespace solstice::ui
{
namespace
{
const std::string separator { " \xC2\xB7 " };

std::string withVersion(const OnboardingTargetViewModel& target, std::string stateText)
{
    if (target.version.empty())
    {
        stateText.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(stateText.front())));
        return stateText;
    }

    return "Version " + target.version + separator + stateText;
}
} // namespace

StatusPresentation presentTarget(const OnboardingTargetViewModel& target)
{
    // A backup mismatch is an error even when the executable hash is otherwise supported.
    const auto mismatch = target.backupState == BackupState::Mismatch;
    const std::string mismatchText { "backup does not match" };

    switch (target.state)
    {
        case TargetState::Missing:
            return { "Not found", StatusTone::Error };
        case TargetState::Original:
            if (mismatch)
                return { withVersion(target, "original" + separator + mismatchText), StatusTone::Error };
            return { withVersion(target, "original" + separator + "ready to patch"), StatusTone::Warning };
        case TargetState::Patched:
            if (mismatch)
                return { withVersion(target, "patched" + separator + mismatchText), StatusTone::Error };
            return { withVersion(target, "patched"), StatusTone::Success };
        case TargetState::Unsupported:
            return { withVersion(target, "not supported"), StatusTone::Error };
        case TargetState::Busy:
            return { withVersion(target, "in use" + separator + "close ROLI Studio Player"), StatusTone::Warning };
        case TargetState::Unreadable:
            return { withVersion(target, "cannot read" + separator + "check the file permissions"), StatusTone::Error };
    }

    return { "Not found", StatusTone::Error };
}

StatusPresentation presentFolder(const OnboardingFolderViewModel& folder)
{
    switch (folder.state)
    {
        case FolderState::Ready:
            return { "Ready", StatusTone::Success };
        case FolderState::Missing:
            return { "Not found", StatusTone::Error };
        case FolderState::Invalid:
            return { "Path is not valid", StatusTone::Error };
    }

    return { "Not found", StatusTone::Error };
}

OnboardingControls deriveControls(const OnboardingViewModel& viewModel)
{
    OnboardingControls result;
    const auto& exe = viewModel.exeTarget;
    const auto& vst3 = viewModel.vst3Target;
    const auto blocked = [](TargetState state)
    {
        // Missing, unknown, and live files cannot enter the patch transaction.
        return state == TargetState::Missing || state == TargetState::Unsupported || state == TargetState::Busy
            || state == TargetState::Unreadable;
    };
    const auto folderIs = [&viewModel](FolderState state)
    {
        return std::any_of(viewModel.folders.begin(),
                           viewModel.folders.end(),
                           [state](const auto& folder) { return folder.state == state; });
    };

    const auto blockedTarget = blocked(exe.state) || blocked(vst3.state);
    const auto backupMismatch = exe.backupState == BackupState::Mismatch
        || vst3.backupState == BackupState::Mismatch;
    const auto originalTarget = exe.state == TargetState::Original || vst3.state == TargetState::Original;
    const auto idle = !viewModel.busy;

    // A pending recovery owns incomplete pair state and blocks a new patch.
    // Patch applies only while one recognized original target still exists.
    result.patchEnabled = idle && !viewModel.journalCheckFailed && !viewModel.pendingRecovery
        && !blockedTarget && !backupMismatch && originalTarget;
    result.recoverShown = viewModel.pendingRecovery;
    result.recoverEnabled = viewModel.pendingRecovery && idle;
    result.changeFolderEnabled = idle;
    result.createFoldersShown = folderIs(FolderState::Missing);
    result.createFoldersEnabled = idle && result.createFoldersShown && !folderIs(FolderState::Invalid);
    result.retryShown = viewModel.journalCheckFailed;
    result.retryEnabled = viewModel.journalCheckFailed && idle;
    result.continueEnabled = idle && !viewModel.pendingRecovery && !viewModel.journalCheckFailed;

    // The editor return never depends on ROLI setup. Recovery and a failed journal check still own the startup route.
    if (result.recoverEnabled)
        result.primaryAction = OnboardingAction::RecoverPair;
    else if (result.patchEnabled)
        result.primaryAction = OnboardingAction::PatchPair;
    else if (result.createFoldersEnabled)
        result.primaryAction = OnboardingAction::CreateFolders;
    else if (result.retryEnabled)
        result.primaryAction = OnboardingAction::RetryInspection;
    else if (result.continueEnabled)
        result.primaryAction = OnboardingAction::Continue;

    // Continue has no hint when all navigation prerequisites hold.
    if (result.continueEnabled)
        result.continueHint.clear();
    else if (viewModel.pendingRecovery)
        result.continueHint = "Available after recovery is complete.";
    else if (viewModel.journalCheckFailed)
        result.continueHint = "Check the setup recovery journal before returning.";
    else
        result.continueHint = "Available after the current task is complete.";

    return result;
}
} // namespace solstice::ui
