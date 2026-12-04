#include "SetupHelperCommand.h"

#include <doctest/doctest.h>

namespace
{
namespace setup = solstice::setup;
} // namespace

TEST_CASE("helper parses one operation")
{
    const auto apply = setup::parseHelperCommandLine({ L"--apply-pair" });
    REQUIRE(apply.ok);
    CHECK(apply.operation == setup::HelperOperation::ApplyPair);
    CHECK(setup::helperArgument(apply.operation) == L"--apply-pair");

    const auto recover = setup::parseHelperCommandLine({ L"--recover" });
    REQUIRE(recover.ok);
    CHECK(recover.operation == setup::HelperOperation::Recover);
    CHECK(setup::helperArgument(recover.operation) == L"--recover");
}

TEST_CASE("helper parser rejects every other command line")
{
    CHECK_FALSE(setup::parseHelperCommandLine({}).ok);
    CHECK_FALSE(setup::parseHelperCommandLine({ L"--unknown" }).ok);
    CHECK_FALSE(setup::parseHelperCommandLine(
        { L"--apply-pair", L"--recover" }).ok);
    CHECK_FALSE(setup::parseHelperCommandLine(
        { L"--apply-pair", L"--exe", L"ignored.exe" }).ok);
}

TEST_CASE("helper exit codes map every setup error")
{
    CHECK(setup::helperExitCode(setup::SetupError::None) == setup::HelperExitCode::Success);
    CHECK(setup::helperExitCode(setup::SetupError::Io) == setup::HelperExitCode::Io);
    CHECK(setup::helperExitCode(setup::SetupError::Missing) == setup::HelperExitCode::Missing);
    CHECK(setup::helperExitCode(setup::SetupError::Busy) == setup::HelperExitCode::Busy);
    CHECK(setup::helperExitCode(setup::SetupError::Unsupported) == setup::HelperExitCode::Unsupported);
    CHECK(setup::helperExitCode(setup::SetupError::BackupMismatch)
          == setup::HelperExitCode::BackupMismatch);
    CHECK(setup::helperExitCode(setup::SetupError::BackupMissing)
          == setup::HelperExitCode::BackupMissing);
    CHECK(setup::helperExitCode(setup::SetupError::Locked) == setup::HelperExitCode::Locked);
    CHECK(setup::helperExitCode(setup::SetupError::PatchMismatch)
          == setup::HelperExitCode::PatchMismatch);
    CHECK(setup::helperExitCode(setup::SetupError::JournalInvalid)
          == setup::HelperExitCode::JournalInvalid);
    CHECK(setup::helperExitCode(setup::SetupError::FaultInjected)
          == setup::HelperExitCode::FaultInjected);
    CHECK(setup::helperExitCode(setup::SetupError::RollbackFailed)
          == setup::HelperExitCode::RollbackFailed);
    CHECK(setup::helperExitCode(setup::SetupError::ReparsePoint)
          == setup::HelperExitCode::ReparsePoint);
}
