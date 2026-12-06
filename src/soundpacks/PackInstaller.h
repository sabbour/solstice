#pragma once

#include "SoundpackTypes.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace solstice::soundpacks {

/// The caller owns these paths. The install worker reads and validates them
/// on a background thread. Each operation returns a PackResult and writes no
/// path outside installRoot and holdingRoot.
struct SoundpackInstallPaths {
    std::filesystem::path installRoot;
    std::filesystem::path holdingRoot;
};

/// Result for path resolution. The caller owns the copied paths. A failure
/// leaves paths empty and performs no install operation.
struct SoundpackInstallPathsResult {
    bool ok = false;
    std::string message;
    SoundpackInstallPaths paths;
};

/// Stop points in a durable Soundpack move. The caller owns the synchronous
/// hook. The background install worker invokes it and stops when it returns
/// true. A stopped operation leaves a journal for restart recovery.
enum class InstallFault {
    BeforeBackupMove,
    AfterBackupMove,
    BeforePublishMove,
    AfterPublishMove,
    BeforeRestoreMove,
    AfterRestoreMove,
    AfterStageCleanupMove
};

using InstallFaultHook = std::function<bool(InstallFault)>;

/// A value-owned tree inspection result. The background worker creates it.
/// The value has no open handles and can move to the message thread. Failure
/// returns an error and no identity.
struct TreeIdentityResult {
    bool ok = false;
    unsigned long error = 0;
    std::string message;
    std::optional<TargetIdentity> identity;
};

/// Resolves the documented Public Documents install root and its holding root.
/// The caller owns the result. A background thread can call. Known Folder
/// failures return no paths and no file changes.
SoundpackInstallPathsResult defaultInstallPaths();

/// Derives the sibling holding root for one install root. The caller owns the
/// value. A background thread can call. The function performs no I/O and does
/// not fail.
SoundpackInstallPaths installPaths(const std::filesystem::path& installRoot);

/// Returns a byte-digest and directory-file identity for one regular tree.
/// The caller owns the result. A background thread must call. Reparse points,
/// unreadable files, and non-regular files return a failure without changes.
TreeIdentityResult inspectTreeIdentity(const std::filesystem::path& directory);

/// Installs every independent frozen pack with normal Windows access.
/// The snapshot owns all pins for the call. A background worker must call.
/// Failures return one result per plan. Safe rollback or a retained journal
/// protects installed data. A damaged journal blocks the affected root.
std::vector<PackResult> installSoundpacks(
    const SoundpackInstallPaths& paths,
    const InstallSnapshot& snapshot,
    const InstallFaultHook& faultHook = {});

/// Recovers every per-pack journal under the holding root.
/// The caller owns the paths and results. A background worker must call.
/// Invalid or unexpected disk state remains in place and returns
/// RecoveryRequired with a path and Windows or validation error.
std::vector<PackResult> recoverSoundpacks(
    const SoundpackInstallPaths& paths,
    const InstallFaultHook& faultHook = {});

} // namespace solstice::soundpacks
