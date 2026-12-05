#pragma once

#include "Setup.h"

#include <string>
#include <string_view>
#include <vector>

namespace solstice::setup
{
/**
 * Selects the one operation that the elevated helper performs. The value has no resources.
 * Any thread can copy it. It cannot fail.
 */
enum class HelperOperation
{
    ApplyPair,
    Recover
};

/**
 * Defines stable helper exit codes. The value has no resources. Any thread can copy it.
 * It cannot fail. Success is 0. Invalid arguments are 2.
 * Internal errors are 1. Setup failures are 10 through 21 in SetupError order.
 * The app maps each code to SetupError without a result file.
 */
enum class HelperExitCode
{
    Success = 0,
    InternalError = 1,
    InvalidArguments = 2,
    Io = 10,
    Missing = 11,
    Busy = 12,
    Unsupported = 13,
    BackupMismatch = 14,
    BackupMissing = 15,
    Locked = 16,
    PatchMismatch = 17,
    JournalInvalid = 18,
    FaultInjected = 19,
    RollbackFailed = 20,
    ReparsePoint = 21
};

/**
 * Owns one parsed helper operation. Any thread can parse and read it.
 * Invalid arguments return ok false. Parsing performs no I/O.
 */
struct HelperCommand
{
    bool ok { false };
    HelperOperation operation { HelperOperation::ApplyPair };
    std::string message;
};

/**
 * Parses exactly one helper operation without disk access. Any thread can call it.
 * Unknown, missing, and duplicate arguments return ok false.
 */
HelperCommand parseHelperCommandLine(const std::vector<std::wstring_view>& arguments);

/** Returns one helper operation argument. Any thread can call it. It performs no I/O. */
std::wstring helperArgument(HelperOperation operation);

/** Maps one setup error to a stable process exit code. Any thread can call it. */
constexpr HelperExitCode helperExitCode(SetupError error)
{
    switch (error)
    {
        case SetupError::None: return HelperExitCode::Success;
        case SetupError::Io: return HelperExitCode::Io;
        case SetupError::Missing: return HelperExitCode::Missing;
        case SetupError::Busy: return HelperExitCode::Busy;
        case SetupError::Unsupported: return HelperExitCode::Unsupported;
        case SetupError::BackupMismatch: return HelperExitCode::BackupMismatch;
        case SetupError::BackupMissing: return HelperExitCode::BackupMissing;
        case SetupError::Locked: return HelperExitCode::Locked;
        case SetupError::PatchMismatch: return HelperExitCode::PatchMismatch;
        case SetupError::JournalInvalid: return HelperExitCode::JournalInvalid;
        case SetupError::FaultInjected: return HelperExitCode::FaultInjected;
        case SetupError::RollbackFailed: return HelperExitCode::RollbackFailed;
        case SetupError::ReparsePoint: return HelperExitCode::ReparsePoint;
    }

    return HelperExitCode::InternalError;
}
} // namespace solstice::setup
