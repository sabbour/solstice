#include "Setup.h"
#include "SetupHelperCommand.h"

#include <Windows.h>
#include <Shellapi.h>

#include <string>
#include <string_view>
#include <vector>

namespace
{
int exitValue(solstice::setup::HelperExitCode code)
{
    return static_cast<int>(code);
}
} // namespace

int CALLBACK wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
    // The helper takes operations only. It resolves every protected path again.
    int argc = 0;
    auto** arguments = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (arguments == nullptr)
        return exitValue(solstice::setup::HelperExitCode::InternalError);

    std::vector<std::wstring_view> values;
    values.reserve(static_cast<std::size_t>(argc - 1));
    for (int index = 1; index < argc; ++index)
        values.emplace_back(arguments[index]);

    const auto command = solstice::setup::parseHelperCommandLine(values);
    LocalFree(arguments);
    if (!command.ok)
        return exitValue(solstice::setup::HelperExitCode::InvalidArguments);

    const auto defaults = solstice::setup::protectedSetupPaths();
    if (!defaults.ok)
        return exitValue(solstice::setup::HelperExitCode::Io);

    const auto result = command.operation == solstice::setup::HelperOperation::ApplyPair
        ? solstice::setup::applyPair(defaults.paths,
                                     solstice::setup::kCompatibilityTable,
                                     { true })
        : solstice::setup::recoverPair(defaults.paths,
                                       solstice::setup::kCompatibilityTable);
    return exitValue(solstice::setup::helperExitCode(result.error));
}
