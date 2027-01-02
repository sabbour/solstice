#include "SetupService.h"

#ifdef _WIN32
#include <Windows.h>
#include <Shellapi.h>
#include <objbase.h>
#endif

#include "Win.h"

#include <algorithm>
#include <utility>

namespace solstice::app
{
namespace
{
HelperRunResult failed(setup::SetupError error, std::string message,
                       unsigned long launchError = 0)
{
    return { false, false, launchError, error, std::move(message) };
}

#ifdef _WIN32
class ComScope
{
public:
    ComScope() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComScope()
    {
        if (SUCCEEDED(result_))
            CoUninitialize();
    }

    bool ok() const
    {
        return SUCCEEDED(result_);
    }

private:
    HRESULT result_;
};
#endif

// Exit codes cross the process boundary. Unknown protocol values become the app's I/O error.
setup::SetupError setupError(setup::HelperExitCode code)
{
    using Exit = setup::HelperExitCode;
    using Error = setup::SetupError;

    switch (code)
    {
        case Exit::Success: return Error::None;
        case Exit::Io: return Error::Io;
        case Exit::Missing: return Error::Missing;
        case Exit::Busy: return Error::Busy;
        case Exit::Unsupported: return Error::Unsupported;
        case Exit::BackupMismatch: return Error::BackupMismatch;
        case Exit::BackupMissing: return Error::BackupMissing;
        case Exit::Locked: return Error::Locked;
        case Exit::PatchMismatch: return Error::PatchMismatch;
        case Exit::JournalInvalid: return Error::JournalInvalid;
        case Exit::FaultInjected: return Error::FaultInjected;
        case Exit::RollbackFailed: return Error::RollbackFailed;
        case Exit::ReparsePoint: return Error::ReparsePoint;
        case Exit::InternalError:
        case Exit::InvalidArguments:
            return Error::Io;
    }

    return Error::Io;
}

std::string errorText(setup::SetupError error)
{
    using Error = setup::SetupError;

    switch (error)
    {
        case Error::None: return {};
        case Error::Missing: return "A ROLI Studio Player file is missing.";
        case Error::Busy: return busyMessage({});
        case Error::Unsupported: return "A ROLI Studio Player file is not supported.";
        case Error::BackupMismatch: return "A backup hash does not match the original file.";
        case Error::BackupMissing: return "An original backup is missing.";
        case Error::Locked: return "Another setup operation is in progress.";
        case Error::PatchMismatch: return "The patched file hash is not valid.";
        case Error::JournalInvalid: return "The setup journal is not valid.";
        case Error::FaultInjected: return "The setup operation stopped.";
        case Error::RollbackFailed: return "The patch failed and rollback failed.";
        case Error::ReparsePoint: return "A setup path uses a reparse point.";
        case Error::Io: return "Solstice did not complete the setup operation.";
    }

    return "Solstice did not complete the setup operation.";
}
} // namespace

SetupService::SetupService(std::filesystem::path helperPath)
    : helperPath_(std::move(helperPath))
{
}

setup::SetupPathsResult SetupService::resolvePaths() const
{
    return setup::defaultSetupPaths();
}

setup::SetupPathsResult SetupService::resolveProtectedPaths() const
{
    return setup::protectedSetupPaths();
}

setup::SetupPathResult SetupService::resolveUserPresetsPath() const
{
    return setup::defaultUserPresetsPath();
}

setup::SetupPathResult SetupService::resolveSoundpacksPath() const
{
    return setup::defaultSoundpacksPath();
}

setup::PairJournalReport SetupService::inspectPairJournal() const
{
    return setup::inspectPairJournal();
}

setup::FolderReport SetupService::ensureFolder(const std::filesystem::path& path) const
{
    return setup::ensureFolder(path);
}

setup::SetupReport SetupService::inspect(const setup::SetupPaths& paths) const
{
    return setup::inspect(paths, setup::kCompatibilityTable);
}

setup::SetupReport SetupService::ensureFolders(const setup::SetupPaths& paths) const
{
    return setup::ensureFolders(paths, setup::kCompatibilityTable);
}

HelperRunResult SetupService::runHelper(setup::HelperOperation operation, const setup::SetupPaths& paths) const
{
#ifndef _WIN32
    (void) operation;
    (void) paths;
    return failed(setup::SetupError::Io, "ROLI Studio Player patching is supported on Windows only.");
#else
    // ShellExecuteExW must use one COM apartment because it starts the elevated helper.
    ComScope com;
    if (!com.ok())
        return failed(setup::SetupError::Io, "Windows did not prepare the setup helper.");

    const auto arguments = setup::helperArgument(operation);
    // The helper accepts one operation flag and resolves fixed targets under elevation.
    const auto directory = helperPath_.parent_path().wstring();
    SHELLEXECUTEINFOW information {};
    information.cbSize = sizeof(information);
    // Keep the process handle open so the UI job waits for the real exit code.
    information.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    information.lpVerb = L"runas";
    // The runas verb requests Administrator approval without granting the editor elevation.
    information.lpFile = helperPath_.c_str();
    information.lpParameters = arguments.c_str();
    information.lpDirectory = directory.c_str();
    information.nShow = SW_HIDE;

    if (!ShellExecuteExW(&information))
    {
        const auto error = GetLastError();
        // A canceled ShellExecuteExW call did not start the helper or change a target.
        if (error == ERROR_CANCELLED)
            return { false, true, error, setup::SetupError::None,
                     "Administrator approval was canceled. No setup file changed." };
        return failed(setup::SetupError::Io, "Windows did not start the setup helper.", error);
    }

    HANDLE process = information.hProcess;
    if (process == nullptr)
        return failed(setup::SetupError::Io, "Windows did not return the setup process.");

    const auto wait = WaitForSingleObject(process, INFINITE);
    DWORD exitCode = 0;
    const auto readExit = GetExitCodeProcess(process, &exitCode);
    CloseHandle(process);

    if (wait != WAIT_OBJECT_0 || !readExit)
        return failed(setup::SetupError::Io, "Solstice did not read the setup result.");

    const auto error = setupError(static_cast<setup::HelperExitCode>(exitCode));
    // Stable helper exit codes carry the setup failure across the process boundary.
    if (error == setup::SetupError::None)
        return { true, false, 0, setup::SetupError::None, {} };

    // The helper reports Busy only when it must write a target. Windows can name the process that holds it.
    if (error == setup::SetupError::Busy)
        return failed(error, busyMessage(win::processesUsing({ paths.targets[0], paths.targets[1] })));
    return failed(error, errorText(error));
#endif
}

std::string busyMessage(const std::vector<std::string>& processNames)
{
    std::vector<std::string> names;
    for (const auto& name : processNames)
        if (std::find(names.begin(), names.end(), name) == names.end())
            names.push_back(name);

    if (names.empty())
        return "A ROLI Studio Player file is in use. Close the app that uses it and retry.";
    if (names.size() == 1)
        return names.front() + " uses a ROLI Studio Player file. Close " + names.front() + " and retry.";

    std::string list;
    for (const auto& name : names)
        list += (list.empty() ? "" : ", ") + name;
    return "These apps use ROLI Studio Player files: " + list + ". Close them and retry.";
}
} // namespace solstice::app
