#include "CrashCapture.h"
#include "RuntimeLog.h"

#include <Windows.h>

#include <filesystem>
#include <string>

int main(int argc, char* argv[])
{
    if (argc != 4)
        return 2;
    const std::filesystem::path directory(argv[1]);
    const std::filesystem::path helper(argv[2]);
    const std::string mode(argv[3]);
    solstice::win::RuntimeLog log(directory);
    solstice::win::CrashMonitor monitor(helper, directory, log);
    log.write("crash_probe", {{ "mode", mode }});
    if (mode == "host")
        solstice::win::setHostCrashContext(42, "setStateInformation");
    if (mode == "terminate")
        std::terminate();
    *reinterpret_cast<volatile int*>(1) = 1;
    return 3;
}
