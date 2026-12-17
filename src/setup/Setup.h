#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::setup {

// Immutable patch data is owned by the compatibility table. Code on any thread can read
// it. This value type does not fail or mutate disk state.
struct PatchSpec {
    std::uint32_t rva = 0;
    std::array<std::byte, 15> before {};
    std::array<std::byte, 15> after {};
    std::size_t beforeLength = 0;
    std::size_t afterLength = 0;
};

// Immutable target data is owned by the table. Code on any thread can read it. This value
// type does not fail or mutate disk state.
struct TargetSpec {
    std::string_view name;
    std::string_view originalHash;
    std::string_view patchedHash;
    std::array<PatchSpec, 3> patches {};
    std::size_t patchCount = 0;
};

// The caller reads immutable compatibility data. Code on any thread can use it. The
// array has no failure state and performs no I/O.
using CompatibilityTable = std::array<TargetSpec, 2>;

// Returns a value with no owner or resource. Code on any thread can call it.
// The call cannot fail and it performs no I/O.
constexpr std::byte B(unsigned int value)
{
    return static_cast<std::byte>(value);
}

// The process owns this immutable patch truth. Code on any thread can read it.
// The table performs no I/O.
inline constexpr CompatibilityTable kCompatibilityTable {{
    {
        "ROLI Studio Player 1.4.1 (EXE)",
        "E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5",
        "3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928",
        {{
            { 0xD5A417, {{ B(0xE8), B(0x64), B(0x8E), B(0xBB), B(0xFF) }},
              {{ B(0xE8), B(0x55), B(0x02), B(0x00), B(0x00) }}, 5, 5 },
            { 0xD5A671,
              {{ B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC),
                 B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC) }},
              {{ B(0x83), B(0xFE), B(0x02), B(0x75), B(0x03), B(0xB0), B(0x01),
                 B(0xC3), B(0xE9), B(0x02), B(0x8C), B(0xBB), B(0xFF), B(0xCC), B(0xCC) }},
              15, 15 },
            { 0xEB3683, {{ B(0x0F), B(0x85), B(0x99), B(0x00), B(0x00), B(0x00) }},
              {{ B(0x90), B(0x90), B(0x90), B(0x90), B(0x90), B(0x90) }}, 6, 6 }
        }},
        3
    },
    {
        "ROLI Studio Player 1.4.1 (VST3)",
        "6F380C1D473B4AF8007F13CF380DAD5B190896390B06E0DE985FEFAC2C95917A",
        "3A8E62F879649039870902CAB4196ACC39F0C61A7E8E86F066C51AF6111B7EA5",
        {{
            { 0xE93617, {{ B(0xE8), B(0xE4), B(0xF6), B(0xB3), B(0xFF) }},
              {{ B(0xE8), B(0x55), B(0x02), B(0x00), B(0x00) }}, 5, 5 },
            { 0xE93871,
              {{ B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC),
                 B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC), B(0xCC) }},
              {{ B(0x83), B(0xFE), B(0x02), B(0x75), B(0x03), B(0xB0), B(0x01),
                 B(0xC3), B(0xE9), B(0x82), B(0xF4), B(0xB3), B(0xFF), B(0xCC), B(0xCC) }},
              15, 15 },
            { 0xF012E3, {{ B(0x0F), B(0x85), B(0x99), B(0x00), B(0x00), B(0x00) }},
              {{ B(0x90), B(0x90), B(0x90), B(0x90), B(0x90), B(0x90) }}, 6, 6 }
        }},
        3
    }
}};

// Describes PE mapping failure. The caller owns copies. Code on any thread can
// use it. The value cannot fail and it performs no I/O.
enum class PeError {
    None,
    InvalidImage,
    InvalidSectionTable,
    RvaHasNoFileBytes,
    RvaOutsideFile,
    RvaOutsideSections
};

// Owns only a mapped offset and error text. Code on any thread can receive it. Failure
// returns offset zero and leaves all input bytes unchanged.
struct PeOffsetResult {
    bool ok = false;
    PeError error = PeError::InvalidImage;
    std::size_t offset = 0;
    std::string message;
};

// Maps one RVA without touching the filesystem. Code on any thread can call. Failure
// returns a PeError and leaves the bytes unchanged.
PeOffsetResult fileOffset(const std::vector<std::byte>& bytes,
                          std::uint32_t rva,
                          std::size_t length);

// Reports the target file state. The caller owns copies. Code on any thread can
// read it. The value cannot fail and it performs no I/O.
enum class TargetState {
    Missing,
    Original,
    Patched,
    Unsupported,
    Busy,
    // The file ACL denies the read. Closing another app does not change it.
    Unreadable
};

// Reports the backup state. The caller owns copies. Code on any thread can read
// it. The value cannot fail and it performs no I/O.
enum class BackupState {
    None,
    ValidOriginal,
    Mismatch
};

// Reports one folder state. The caller owns copies. Code on any thread can read
// it. The value cannot fail and it performs no I/O.
enum class FolderState {
    Ready,
    Missing,
    NotDirectory,
    ReparsePoint,
    Unreadable
};

// Owns report paths, hash, and states. Inspect creates it on any thread. A
// report only describes disk state and does not claim that the caller owns files.
// The value cannot fail and it performs no I/O.
struct TargetReport {
    std::filesystem::path path;
    std::filesystem::path backupPath;
    TargetState state = TargetState::Missing;
    BackupState backup = BackupState::None;
    std::string sha256;
};

// Owns a path and one observed state. Code on any thread can receive it.
// The value cannot fail and it performs no I/O. It leaves files unchanged.
struct FolderReport {
    std::filesystem::path path;
    FolderState state = FolderState::Missing;
};

// Caller-owned inputs for inspection and helper operations. Paths stay valid for
// the call and are not retained. Inspect and ensureFolders can use any thread.
// Apply and recovery require the elevated helper thread and exclusive setup access.
// The value cannot fail and it performs no I/O.
struct SetupPaths {
    std::array<std::filesystem::path, 2> targets {};
    std::filesystem::path userPresets;
    std::filesystem::path soundpacks;
    std::filesystem::path journalDirectory;
    std::filesystem::path journal;
};

// Caller-owned resolved paths. Code on any thread can receive it. Failure leaves
// paths empty and reports a short message. The function creates no filesystem object.
struct SetupPathsResult {
    bool ok = false;
    std::string message;
    SetupPaths paths;
};

/** One independently resolved path. Failure changes no filesystem object. */
struct SetupPathResult {
    bool ok = false;
    std::string message;
    std::filesystem::path path;
};

/** Result of the read-only pair-journal check. */
enum class PairJournalState {
    Missing,
    Present,
    Error
};

/** Owns the journal path and read-only inspection result. It performs no writes. */
struct PairJournalReport {
    PairJournalState state = PairJournalState::Error;
    std::string message;
    std::filesystem::path path;
};

// Resolves protected target and journal paths. Content folders do not take part.
// The caller owns the result. Code on any thread can call. Failure changes no files.
SetupPathsResult protectedSetupPaths();
// Resolves the default My presets folder independently of protected paths.
SetupPathResult defaultUserPresetsPath();
// Resolves the default Soundpacks folder independently of protected paths.
SetupPathResult defaultSoundpacksPath();
// Resolves all setup paths. The caller owns the result. Failure changes no files.
SetupPathsResult defaultSetupPaths();
/**
 * Checks one journal path without resolving ROLI content folders.
 * A missing file or missing parent directory is Missing. Other attribute errors
 * are Error. Any thread can call. It changes no files.
 */
PairJournalReport inspectPairJournal(const std::filesystem::path& journal);
/**
 * Resolves ProgramData and checks the fixed pair journal. Any thread can call.
 * A failure to resolve or inspect the path returns Error.
 */
PairJournalReport inspectPairJournal();
// Returns the backup sibling name without I/O. The caller owns the path. Any
// thread can call and the function cannot fail.
std::filesystem::path backupPath(const std::filesystem::path& target);

// Caller-owned read-only snapshot. Code on any thread can call inspect to create it.
// Failure sets ok false. Files and backups stay unchanged.
struct SetupReport {
    bool ok = false;
    std::string message;
    std::array<TargetReport, 2> targets {};
    std::array<FolderReport, 2> folders {};
    bool pendingJournal = false;
    PairJournalState journalState = PairJournalState::Error;
    std::string journalError;
};

/**
 * Inspects one folder. Missing and invalid paths get explicit states. Any
 * thread can call. It changes no files.
 */
FolderReport inspectFolder(const std::filesystem::path& folder);
/**
 * Creates one missing folder and its parents, then inspects it. Existing
 * invalid paths stay unchanged. Any thread can call. I/O errors become folder states.
 */
FolderReport ensureFolder(const std::filesystem::path& folder);

// Inspects both targets, backups, folders, and journal without writes. Code on
// any thread can call. Failure returns ok false and leaves disk unchanged.
// The target reads share read, write, and delete access, so a running EXE or a
// loaded VST3 still reports its hash state. A target is Busy only when another
// process locks it against this read. A target is Unreadable when its ACL
// denies the read.
SetupReport inspect(const SetupPaths& paths, const CompatibilityTable& table);
// Creates only missing preset and Soundpack folders, then inspects. The caller
// owns the report. The message-thread service can call it. I/O errors appear as
// report states. Existing files and folders stay in place.
SetupReport ensureFolders(const SetupPaths& paths, const CompatibilityTable& table);

// Classifies operation errors. The result owns each value. The value contains no
// handles or disk resources. Code on any thread can copy it. It performs no I/O.
enum class SetupError {
    None,
    Io,
    Missing,
    Busy,
    Unsupported,
    BackupMismatch,
    BackupMissing,
    Locked,
    PatchMismatch,
    JournalInvalid,
    FaultInjected,
    RollbackFailed,
    ReparsePoint
};

// Fault points for tests and controlled shutdown. The caller owns copies. The
// elevated helper invokes the hook while it holds the exclusive lock. The value
// cannot fail and it performs no I/O.
enum class Step {
    LockAcquired,
    ExeBackupReady,
    Vst3BackupReady,
    JournalWritten,
    ExePatched,
    Vst3Patched
};

// A caller-owned synchronous hook. Elevated setup alone calls it. If the hook
// returns true, setup stops at a recoverable boundary. If a journal exists, it stays.
using FaultHook = std::function<bool(Step)>;

// Caller-owned policy. The elevated helper alone sets secureJournalDirectory.
// The value has no resources or independent failure state. It performs no I/O.
struct SetupOptions {
    bool secureJournalDirectory = false;
};

// Caller-owned result. The message thread can display it. Setup operations
// run in the elevated helper. Each error explains the rollback state.
// If rollback fails, the journal remains for recoverPair.
struct SetupResult {
    bool ok = false;
    SetupError error = SetupError::Io;
    std::string message;
};

// Applies the pair under an exclusive lock. The elevated helper thread must call.
// The caller owns all inputs. A false result leaves both originals restored, or
// a journal that recoverPair can process if rollback fails. A pair that is
// already patched returns ok without a write. Otherwise, the helper opens both
// targets for exclusive write before the first backup or journal write. An open
// handle or a loaded image on either target returns Busy, and no file changes.
SetupResult applyPair(const SetupPaths& paths,
                      const CompatibilityTable& table,
                      const SetupOptions& options = {},
                      const FaultHook& faultHook = {});
// Finishes or rolls back a valid journal under the setup lock. The elevated helper
// thread must call. The caller owns all paths. An unexpected hash is never
// overwritten. Failure leaves the journal and affected file unchanged. Another
// open handle or a loaded image on a target that the rollback must replace
// returns Busy before the first write.
SetupResult recoverPair(const SetupPaths& paths,
                        const CompatibilityTable& table);

} // namespace solstice::setup
