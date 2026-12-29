#include "Win.h"
#include "FileWrite.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace {

std::filesystem::path tempDirectory(const char* name)
{
    wchar_t base[MAX_PATH] {};
    REQUIRE(GetTempPathW(MAX_PATH, base) != 0);
    const auto resolvedBase = solstice::win::resolveFinalPath(base);
    REQUIRE(resolvedBase.status.ok);
    const auto path = resolvedBase.path / (std::string("solstice-") + name + "-" +
                                           std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(path);
    REQUIRE(std::filesystem::create_directories(path));
    return path;
}

std::wstring expectedExtendedPath(const std::filesystem::path& path)
{
    const auto name = path.lexically_normal().wstring();
    if (name.rfind(L"\\\\", 0) == 0)
        return L"\\\\?\\UNC\\" + name.substr(2);
    return L"\\\\?\\" + name;
}

std::vector<std::byte> bytes(std::string text)
{
    std::vector<std::byte> result(text.size());
    std::memcpy(result.data(), text.data(), text.size());
    return result;
}

struct OwnedProcess final {
    HANDLE handle;

    ~OwnedProcess()
    {
        if (WaitForSingleObject(handle, 0) == WAIT_TIMEOUT)
            TerminateProcess(handle, 1);
        WaitForSingleObject(handle, 5000);
        CloseHandle(handle);
    }
};

bool startBusyHelper(const std::filesystem::path& image, const std::filesystem::path& directory,
                     HANDLE watched, PROCESS_INFORMATION& process)
{
    const auto command = L"\"" + image.wstring() + L"\" " +
        std::to_wstring(static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(watched)));
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup {};
    startup.cb = sizeof(startup);
    return CreateProcessW(image.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
                          CREATE_NO_WINDOW, nullptr, directory.c_str(), &startup, &process) != FALSE;
}

} // namespace

TEST_CASE("sha256File hashes known bytes")
{
    const auto directory = tempDirectory("hash");
    const auto path = directory / "known.txt";
    const auto status = solstice::win::writeFileDurable(path, bytes("abc"));
    REQUIRE(status.ok);
    const auto hash = solstice::win::sha256File(path);
    REQUIRE(hash.status.ok);
    CHECK(hash.sha256 ==
          "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD");
    std::filesystem::remove_all(directory);
}

TEST_CASE("durable writes and replacements do not leave temporary files")
{
    const auto directory = tempDirectory("replace");
    const auto path = directory / "target.bin";
    REQUIRE(solstice::win::writeFileDurable(path, bytes("first")).ok);
    auto temp = solstice::win::writeTempFile(path, bytes("second"));
    REQUIRE(temp.status.ok);
    REQUIRE(solstice::win::replaceFile(temp.path, path).ok);
    CHECK(std::filesystem::file_size(path) == 6);

    for (const auto& entry : std::filesystem::directory_iterator(directory))
        CHECK(entry.path().filename().wstring().find(L".solstice-") != 0);
    std::filesystem::remove_all(directory);
}

TEST_CASE("Windows extended paths publish and clean up without a long-path manifest")
{
    const auto directory = tempDirectory("long-path");
    auto deep = directory;
    for (int index = 0; index < 4; ++index)
        deep /= std::wstring(55, static_cast<wchar_t>(L'a' + index));
    const auto native = solstice::win::extendedPath(deep);
    const auto target = deep / "stem.wav";
    REQUIRE(target.native().size() > MAX_PATH);
    REQUIRE(native.wstring() == expectedExtendedPath(deep));
    REQUIRE(std::filesystem::create_directories(native));
    CHECK(solstice::win::extendedPath(native) == native);
    CHECK(solstice::win::extendedPath(directory) == directory);
    CHECK(solstice::win::extendedPath(directory, true) == expectedExtendedPath(directory));
    CHECK(solstice::win::extendedPath({}).empty());
    CHECK(solstice::win::extendedPath({}, true).empty());
    CHECK(solstice::win::extendedPath("relative") == "relative");
    CHECK(solstice::win::extendedPath("relative", true)
          == solstice::win::extendedPath(std::filesystem::absolute("relative"), true));
    CHECK(solstice::win::extendedPath(L"\\\\.\\C:\\test") == L"\\\\.\\C:\\test");
    CHECK(solstice::win::extendedPath(L"C:\\test", true) == L"\\\\?\\C:\\test");
    const std::filesystem::path unc = L"\\\\server\\share\\" + std::wstring(260, L'x');
    CHECK(solstice::win::extendedPath(unc) == L"\\\\?\\UNC\\server\\share\\" + std::wstring(260, L'x'));
    CHECK(solstice::win::extendedPath(L"\\\\server\\share") == L"\\\\server\\share");
    CHECK(solstice::win::extendedPath(L"\\\\server\\share", true) == L"\\\\?\\UNC\\server\\share");

    const auto temp = solstice::win::writeTempFile(target, bytes("first"));
    REQUIRE(temp.status.ok);
    REQUIRE(solstice::win::publishNewFile(temp.path, target).ok);
    CHECK_FALSE(std::filesystem::exists(solstice::win::extendedPath(temp.path)));
    const auto existing = solstice::win::writeTempFile(target, bytes("second"));
    REQUIRE(existing.status.ok);
    const auto duplicate = solstice::win::publishNewFile(existing.path, target);
    CHECK_FALSE(duplicate.ok);
    CHECK((duplicate.error == ERROR_FILE_EXISTS || duplicate.error == ERROR_ALREADY_EXISTS));
    CHECK(solstice::win::removeCreatedTemp(existing.path).ok);
    CHECK(solstice::win::sha256File(target).sha256 == solstice::win::sha256Bytes("first").sha256);
    const auto copy = solstice::win::copyFileToTemp(target, deep / "copy.wav");
    REQUIRE(copy.status.ok);
    CHECK(solstice::win::replaceFile(copy.path, target).ok);
    CHECK(solstice::win::HeldReadFile(target).status().ok);
    CHECK(solstice::win::writeFileDurable(target, bytes("replacement")).ok);
    CHECK(solstice::win::sha256File(target).sha256 == solstice::win::sha256Bytes("replacement").sha256);
    std::filesystem::remove_all(native);
    std::filesystem::remove_all(directory);
}

TEST_CASE("file writes continue after successful short chunks and keep native failures")
{
    std::string output;
    const std::string data = "abcdef";
    std::vector<std::pair<std::size_t, DWORD>> requests;
    SetLastError(ERROR_PATH_NOT_FOUND);
    const auto result = solstice::win::detail::writeFileChunks(
        data.size(), [&](std::size_t offset, DWORD length, DWORD& written) {
            requests.emplace_back(offset, length);
            written = length > 2 ? 2 : length;
            output.append(data, offset, written);
            return ERROR_SUCCESS;
        });
    CHECK(result == ERROR_SUCCESS);
    CHECK(output == data);
    CHECK(requests == std::vector<std::pair<std::size_t, DWORD>> { { 0, 6 }, { 2, 4 }, { 4, 2 } });
    CHECK(GetLastError() == ERROR_PATH_NOT_FOUND);

    CHECK(solstice::win::detail::writeFileChunks(
        3, [](std::size_t, DWORD, DWORD& written) { written = 0; return ERROR_SUCCESS; }) == ERROR_WRITE_FAULT);
    CHECK(solstice::win::detail::writeFileChunks(
        3, [](std::size_t, DWORD length, DWORD& written) { written = length + 1; return ERROR_SUCCESS; })
        == ERROR_WRITE_FAULT);
    CHECK(solstice::win::detail::writeFileChunks(
        3, [](std::size_t, DWORD, DWORD& written) { written = 1; return ERROR_ACCESS_DENIED; })
        == ERROR_ACCESS_DENIED);
}

TEST_CASE("reparse detection walks every path component")
{
    const auto directory = tempDirectory("reparse");
    const auto target = directory / "target";
    const auto junction = directory / "junction";
    REQUIRE(std::filesystem::create_directory(target));
    const std::wstring command = L"cmd.exe /d /c mklink /J \"" + junction.wstring() +
                                 L"\" \"" + target.wstring() + L"\" >nul 2>&1";
    const bool created = _wsystem(command.c_str()) == 0;
    if (!created) {
        WARN("The test skipped the junction check because the system did not create one.");
        std::filesystem::remove_all(directory);
        return;
    }

    const auto child = junction / "child";
    const auto result = solstice::win::hasReparsePoint(child);
    REQUIRE(result.status.ok);
    CHECK(result.present);
    std::filesystem::remove_all(directory);
}

TEST_CASE("final paths resolve directory junctions")
{
    const auto directory = tempDirectory("final-path");
    const auto target = directory / "target";
    const auto junction = directory / "junction";
    REQUIRE(std::filesystem::create_directory(target));
    const std::wstring command = L"cmd.exe /d /c mklink /J \"" + junction.wstring() +
                                 L"\" \"" + target.wstring() + L"\" >nul 2>&1";
    if (_wsystem(command.c_str()) != 0) {
        WARN("The test skipped the junction check because the system did not create one.");
        std::filesystem::remove_all(directory);
        return;
    }

    const auto child = junction / "child";
    REQUIRE(std::filesystem::create_directory(child));
    const auto result = solstice::win::resolveFinalPath(child);
    REQUIRE(result.status.ok);
    CHECK(result.path == target / "child");
    std::filesystem::remove_all(directory);
}

TEST_CASE("replaceFile classifies a running copied image as busy")
{
    const auto directory = tempDirectory("busy");
    const auto running = directory / "busy.exe";
    REQUIRE(CopyFileW(SOLSTICE_WIN_BUSY_HELPER, running.c_str(), FALSE));

    // The child inherits this handle so it exits even if the parent never runs cleanup.
    HANDLE parent = nullptr;
    REQUIRE(DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
                            &parent, SYNCHRONIZE, TRUE, 0));
    PROCESS_INFORMATION process {};
    const auto started = startBusyHelper(running, directory, parent, process);
    CloseHandle(parent);
    REQUIRE(started);
    CloseHandle(process.hThread);
    {
        const OwnedProcess child { process.hProcess };
        REQUIRE(WaitForSingleObject(child.handle, 0) == WAIT_TIMEOUT);

        // Inspection must still read a running image, and Windows names the process that holds it.
        const auto original = solstice::win::sha256File(running);
        REQUIRE(original.status.ok);
        const auto holders = solstice::win::processesUsing({ running });
        // Another process, such as a virus scanner, can also hold the file.
        CHECK_FALSE(holders.empty());

        const auto replacement = solstice::win::writeTempFile(running, bytes("new"));
        REQUIRE(replacement.status.ok);
        const auto result = solstice::win::replaceFile(replacement.path, running);
        CHECK(WaitForSingleObject(child.handle, 0) == WAIT_TIMEOUT);
        CHECK_FALSE(result.ok);
        CHECK(result.busy());
        const auto unchanged = solstice::win::sha256File(running);
        REQUIRE(unchanged.status.ok);
        CHECK(unchanged.sha256 == original.sha256);
        CHECK(std::filesystem::exists(replacement.path));
        CHECK(solstice::win::sha256File(replacement.path).sha256
              == solstice::win::sha256Bytes("new").sha256);
        solstice::win::removeCreatedTemp(replacement.path);
    }

    for (int attempt = 0; attempt < 10; ++attempt) {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
        if (!error)
            break;
        Sleep(100);
    }
}

TEST_CASE("busy helper exits when its inherited wait handle is signaled")
{
    SECURITY_ATTRIBUTES security { sizeof(security), nullptr, TRUE };
    const auto watched = CreateEventW(&security, TRUE, FALSE, nullptr);
    REQUIRE(watched != nullptr);
    PROCESS_INFORMATION process {};
    const auto started = startBusyHelper(SOLSTICE_WIN_BUSY_HELPER, std::filesystem::current_path(),
                                         watched, process);
    if (!started) {
        CloseHandle(watched);
        REQUIRE(started);
    }
    CloseHandle(process.hThread);
    const OwnedProcess child { process.hProcess };
    CHECK(WaitForSingleObject(child.handle, 100) == WAIT_TIMEOUT);
    CHECK(SetEvent(watched));
    CHECK(WaitForSingleObject(child.handle, 5000) == WAIT_OBJECT_0);
    CloseHandle(watched);
}
