#include "OnboardingState.h"

#include <algorithm>
#include <string>

namespace solstice::app
{
namespace
{
std::string pathText(const std::filesystem::path& path)
{
    return path.lexically_normal().u8string();
}

ui::TargetState targetState(setup::TargetState state)
{
    switch (state)
    {
        case setup::TargetState::Missing: return ui::TargetState::Missing;
        case setup::TargetState::Original: return ui::TargetState::Original;
        case setup::TargetState::Patched: return ui::TargetState::Patched;
        case setup::TargetState::Unsupported: return ui::TargetState::Unsupported;
        case setup::TargetState::Busy: return ui::TargetState::Busy;
    }

    return ui::TargetState::Unsupported;
}

ui::BackupState backupState(setup::BackupState state)
{
    switch (state)
    {
        case setup::BackupState::None: return ui::BackupState::None;
        case setup::BackupState::ValidOriginal: return ui::BackupState::ValidOriginal;
        case setup::BackupState::Mismatch: return ui::BackupState::Mismatch;
    }

    return ui::BackupState::Mismatch;
}

ui::FolderState folderState(setup::FolderState state)
{
    switch (state)
    {
        case setup::FolderState::Ready: return ui::FolderState::Ready;
        case setup::FolderState::Missing: return ui::FolderState::Missing;
        case setup::FolderState::NotDirectory:
        case setup::FolderState::ReparsePoint:
        case setup::FolderState::Unreadable:
            return ui::FolderState::Invalid;
    }

    return ui::FolderState::Invalid;
}

std::string shortHash(std::string hash)
{
    constexpr std::size_t length = 8;
    hash.resize(std::min(hash.size(), length));
    return hash;
}

ui::OnboardingTargetViewModel target(const setup::TargetReport& report,
                                     std::string label)
{
    // The row shows the containing folder. The label separately names the file.
    return { std::move(label),
             pathText(report.path.parent_path()),
             "1.4.1",
             targetState(report.state),
             shortHash(report.sha256),
             backupState(report.backup) };
}
} // namespace

ui::OnboardingViewModel makeOnboardingViewModel(const setup::SetupReport& report)
{
    ui::OnboardingViewModel result;
    result.exeTarget = target(report.targets[0], "ROLI Studio Player.exe");
    result.vst3Target = target(report.targets[1], "ROLI Studio Player.vst3");
    // The page places Soundpacks first, while setup reports the user preset folder first.
    // Only the preset folder offers Change. Solstice resolves the Soundpacks root.
    result.folders = {{
        { "Soundpacks", pathText(report.folders[1].path), folderState(report.folders[1].state), false },
        { "Equator2 presets", pathText(report.folders[0].path), folderState(report.folders[0].state), true }
    }};
    result.pendingRecovery = report.pendingJournal;
    result.errorText = report.ok ? std::string() : report.message;
    return result;
}

bool canEnterEditor(const ui::OnboardingViewModel& viewModel)
{
    // The Continue gate of the onboarding page is the one rule for the editor, so startup and Continue agree.
    return ui::deriveControls(viewModel).continueEnabled;
}
} // namespace solstice::app