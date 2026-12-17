#pragma once

#include "Setup.h"
#include "SetupHelperCommand.h"

#include <filesystem>
#include <string>
#include <vector>

namespace solstice::app
{
/**
 * Owns no process handle. The caller owns the result. Any thread can construct
 * or inspect it. runHelper waits for the helper, so the app must call it on a
 * background thread. Failure returns an error result without a live process.
 */
struct HelperRunResult
{
    bool ok { false };
    bool cancelled { false };
    unsigned long launchError { 0 };
    setup::SetupError error { setup::SetupError::Io };
    std::string message;
};

/**
 * Runs disk setup services for the app. The caller owns the service and paths.
 * Setup inspection and folder creation can run on a background thread.
 * Helper execution must run on a background thread and waits for process exit.
 */
class SetupService final
{
public:
    /** Copies the helper path. Construction performs no I/O and cannot fail. */
    explicit SetupService(std::filesystem::path helperPath);

    /** Resolves fixed setup paths. Any thread can call. Failure changes no files. */
    setup::SetupPathsResult resolvePaths() const;
    /** Resolves protected target and journal paths without ROLI content folders. */
    setup::SetupPathsResult resolveProtectedPaths() const;
    /** Resolves the default My presets path through Documents. */
    setup::SetupPathResult resolveUserPresetsPath() const;
    /** Resolves the Public Documents Soundpacks path. */
    setup::SetupPathResult resolveSoundpacksPath() const;
    /** Checks the protected pair journal without inspecting targets or folders. */
    setup::PairJournalReport inspectPairJournal() const;
    /** Creates one missing folder with normal access and returns its state. */
    setup::FolderReport ensureFolder(const std::filesystem::path& path) const;
    /** Inspects files and folders without writes. Any thread can call. */
    setup::SetupReport inspect(const setup::SetupPaths& paths) const;
    /** Creates missing folders and inspects again. Any background thread can call. */
    setup::SetupReport ensureFolders(const setup::SetupPaths& paths) const;

    /**
     * Starts the helper with UAC elevation and waits for it. A caller must use a
     * background thread. UAC cancellation returns cancelled true. Other launch
     * and process errors return ok false with a message. A Busy result names the
     * processes that hold the targets in paths, if Windows reports them.
     */
    HelperRunResult runHelper(setup::HelperOperation operation, const setup::SetupPaths& paths) const;

private:
    std::filesystem::path helperPath_;
};

/**
 * Makes the UTF-8 message for a target that a patch or a recovery cannot write.
 * processNames can be empty or hold duplicates. It is pure. Any thread can call it.
 * It cannot fail.
 */
std::string busyMessage(const std::vector<std::string>& processNames);
} // namespace solstice::app
