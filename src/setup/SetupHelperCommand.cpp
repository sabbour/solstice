#include "SetupHelperCommand.h"

namespace solstice::setup
{
HelperCommand parseHelperCommandLine(const std::vector<std::wstring_view>& arguments)
{
    // One flag gives no room for caller-supplied paths or extra operation state.
    if (arguments.size() != 1)
        return { false, HelperOperation::ApplyPair, "The helper command needs one operation." };
    if (arguments[0] == L"--apply-pair")
        return { true, HelperOperation::ApplyPair, {} };
    if (arguments[0] == L"--recover")
        return { true, HelperOperation::Recover, {} };
    return { false, HelperOperation::ApplyPair, "The helper command contains an unknown argument." };
}

std::wstring helperArgument(HelperOperation operation)
{
    return operation == HelperOperation::ApplyPair
        ? L"--apply-pair"
        : L"--recover";
}
} // namespace solstice::setup
