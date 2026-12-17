#include "OnboardingState.h"

#include <algorithm>
#include <string>
#include <utility>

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
        case setup::TargetState::Unreadable: return ui::TargetState::Unreadable;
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

StartupRoute startupRoute(setup::PairJournalState journalState)
{
    switch (journalState)
    {
        case setup::PairJournalState::Missing: return StartupRoute::Synth;
        case setup::PairJournalState::Present: return StartupRoute::Recovery;
        case setup::PairJournalState::Error: return StartupRoute::Error;
    }
    return StartupRoute::Error;
}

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
    result.journalCheckFailed = report.journalState == setup::PairJournalState::Error && !report.ok;
    return result;
}

bool canEnterEditor(const ui::OnboardingViewModel& viewModel)
{
    const auto readyTargets =
        viewModel.exeTarget.state == ui::TargetState::Patched
        && viewModel.vst3Target.state == ui::TargetState::Patched;
    const auto readyFolders =
        std::all_of(viewModel.folders.begin(), viewModel.folders.end(),
                    [](const auto& folder) { return folder.state == ui::FolderState::Ready; });
    return readyTargets && readyFolders && !viewModel.pendingRecovery
        && !viewModel.journalCheckFailed && !viewModel.busy;
}

setup::SetupPaths applyStoredFolders(setup::SetupPaths paths, const juce::PropertySet& settings)
{
    const auto presets = settings.getValue("setup.userPresets");
    if (presets.isNotEmpty())
        paths.userPresets = std::filesystem::path(presets.toWideCharPointer());
    return paths;
}

std::vector<ui::PatchBadge> makePatchBadges(const ui::OnboardingViewModel& viewModel)
{
    const auto badge = [](const char* label, const ui::OnboardingTargetViewModel& target)
    {
        const auto [state, tone] = [&target]() -> std::pair<const char*, ui::StatusTone>
        {
            switch (target.state)
            {
                case ui::TargetState::Patched: return { "patched", ui::StatusTone::Success };
                case ui::TargetState::Original: return { "not patched", ui::StatusTone::Warning };
                case ui::TargetState::Busy: return { "busy", ui::StatusTone::Warning };
                case ui::TargetState::Missing: return { "missing", ui::StatusTone::Error };
                case ui::TargetState::Unsupported: return { "unsupported", ui::StatusTone::Error };
                case ui::TargetState::Unreadable: return { "unreadable", ui::StatusTone::Error };
            }
            return { "unsupported", ui::StatusTone::Error };
        }();
        return ui::PatchBadge { juce::String(label) + " " + juce::String(target.version) + " " + state, tone };
    };
    return { badge("Studio Player EXE", viewModel.exeTarget), badge("VST3", viewModel.vst3Target) };
}

std::string soundpackRootError(const ui::OnboardingViewModel& viewModel)
{
    // The page shows the Soundpacks root first.
    switch (viewModel.folders[0].state)
    {
        case ui::FolderState::Ready: return {};
        case ui::FolderState::Missing: return "The Soundpacks folder does not exist. Open ROLI Setup and select Create Folders.";
        case ui::FolderState::Invalid: return "Solstice cannot use the Soundpacks folder.";
    }
    return "Solstice cannot use the Soundpacks folder.";
}
} // namespace solstice::app