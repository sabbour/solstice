#include "RuntimeLog.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
std::filesystem::path testDirectory(const std::string& name)
{
    const auto path = std::filesystem::current_path()
        / ("runtime-log-" + name + "-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    return path;
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

std::size_t matchingCount(
    const std::filesystem::path& directory, const std::wstring& suffix)
{
    return static_cast<std::size_t>(std::count_if(
        std::filesystem::directory_iterator(directory),
        std::filesystem::directory_iterator(),
        [&suffix](const auto& entry) {
            const auto name = entry.path().filename().wstring();
            return name.rfind(L"solstice-", 0) == 0
                && name.size() >= suffix.size()
                && name.substr(name.size() - suffix.size()) == suffix;
        }));
}

} // namespace

TEST_CASE("runtime log creates one capped UTF-8 session file")
{
    const auto directory = testDirectory("cap");
    {
        solstice::win::RuntimeLog log(directory, 4096);
        for (int index = 0; index < 100; ++index)
            CHECK(log.write("event", {
                { "text", "line\n" + std::string(80, 'x') + u8"音" },
                { "index", std::to_string(index) }
            }));
        CHECK(std::filesystem::file_size(log.path()) <= 4096);
        const auto text = readFile(log.path());
        CHECK(text.find("\\n") != std::string::npos);
        CHECK(text.find("\"event\":\"log_rollover\"") != std::string::npos);
        CHECK(text.find('\n') != std::string::npos);
    }
    std::filesystem::remove_all(directory);
}

TEST_CASE("runtime log serializes concurrent writers")
{
    const auto directory = testDirectory("threads");
    std::filesystem::path path;
    {
        solstice::win::RuntimeLog log(directory, 128U * 1024U);
        path = log.path();
        std::vector<std::thread> writers;
        for (int threadIndex = 0; threadIndex < 8; ++threadIndex)
            writers.emplace_back([&log, threadIndex] {
                for (int record = 0; record < 100; ++record)
                    CHECK(log.write("thread_event", {
                        { "thread", std::to_string(threadIndex) },
                        { "record", std::to_string(record) }
                    }));
            });
        for (auto& writer : writers)
            writer.join();
    }
    const auto text = readFile(path);
    CHECK(std::count(text.begin(), text.end(), '\n') > 700);
    CHECK(text.find("\\n") == std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("runtime log startup keeps ten newest session files")
{
    const auto directory = testDirectory("retention");
    for (int index = 0; index < 12; ++index)
    {
        std::ofstream(directory / (
            L"solstice-20000101T0000" + std::to_wstring(index + 10)
            + L".000Z-1.log")).put('x');
    }
    {
        solstice::win::RuntimeLog log(directory);
        CHECK(log.path().filename().wstring().find(L"solstice-") == 0);
    }
    CHECK(matchingCount(directory, L".log") == 10);
    std::filesystem::remove_all(directory);
}

TEST_CASE("runtime log retries after an unwritable path")
{
    const auto parent = testDirectory("unwritable");
    const auto file = parent / "not-a-directory";
    std::ofstream(file).put('x');
    solstice::win::RuntimeLog log(file);
    CHECK_FALSE(log.write("event", {{ "outcome", "attempt" }}));
    std::filesystem::remove_all(parent);
}

TEST_CASE("crash monitor captures a marker and minidump")
{
    const auto directory = testDirectory("crash");
    for (const std::string mode : { "access", "terminate", "host" })
    {
        std::filesystem::path childDirectory = directory / mode;
        std::filesystem::create_directories(childDirectory);
        std::wstring command = L"\"";
        command += SOLSTICE_WIN_CRASH_PROBE;
        command += L"\" \"";
        command += childDirectory.wstring();
        command += L"\" \"";
        command += SOLSTICE_WIN_CRASH_HELPER;
        command += L"\" ";
        command += std::wstring(mode.begin(), mode.end());
        std::vector<wchar_t> mutableCommand(command.begin(), command.end());
        mutableCommand.push_back(L'\0');
        STARTUPINFOW startup {};
        PROCESS_INFORMATION process {};
        startup.cb = sizeof(startup);
        REQUIRE(CreateProcessW(
            SOLSTICE_WIN_CRASH_PROBE, mutableCommand.data(),
            nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, nullptr, &startup, &process));
        CloseHandle(process.hThread);
        REQUIRE(WaitForSingleObject(process.hProcess, 15000) == WAIT_OBJECT_0);
        CloseHandle(process.hProcess);

        std::filesystem::path marker;
        std::filesystem::path dump;
        for (const auto& entry : std::filesystem::directory_iterator(childDirectory))
        {
            if (entry.path().extension() == ".txt")
                marker = entry.path();
            else if (entry.path().extension() == ".dmp")
                dump = entry.path();
        }
        REQUIRE_FALSE(marker.empty());
        REQUIRE_FALSE(dump.empty());
        const auto markerText = readFile(marker);
        CHECK(markerText.find("session-log=solstice-") != std::string::npos);
        if (mode == "host")
        {
            CHECK(markerText.find("host-operation=42") != std::string::npos);
            CHECK(markerText.find("host-step=setStateInformation")
                  != std::string::npos);
        }
        CHECK(markerText.find("dump-status=ok") != std::string::npos);
        const auto dumpBytes = readFile(dump);
        REQUIRE(dumpBytes.size() >= 4);
        CHECK(dumpBytes.substr(0, 4) == "MDMP");
    }
    std::filesystem::remove_all(directory);
}

TEST_CASE("crash monitor exits after a stalled helper")
{
    const auto directory = testDirectory("stalled-crash");
    std::wstring command = L"\"";
    command += SOLSTICE_WIN_CRASH_PROBE;
    command += L"\" \"";
    command += directory.wstring();
    command += L"\" \"";
    command += SOLSTICE_WIN_CRASH_STALL_HELPER;
    command += L"\" terminate";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup {};
    PROCESS_INFORMATION process {};
    startup.cb = sizeof(startup);
    REQUIRE(CreateProcessW(
        SOLSTICE_WIN_CRASH_PROBE, mutableCommand.data(),
        nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, directory.wstring().c_str(), &startup, &process));
    CloseHandle(process.hThread);
    const auto started = std::chrono::steady_clock::now();
    const auto wait = WaitForSingleObject(process.hProcess, 12000);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    CloseHandle(process.hProcess);
    CHECK(wait == WAIT_OBJECT_0);
    CHECK(elapsed.count() >= 4500);
    CHECK(elapsed.count() <= 11000);
    std::filesystem::remove_all(directory);
}
