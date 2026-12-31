#include "PrismYouTubeSearch.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <windows.h>

namespace
{

namespace app = solstice::app;
namespace win = solstice::win;

win::ProcessResult resultFor(std::string output)
{
    return {
        win::ProcessStatus::Completed, 0, std::move(output), {}, {}
    };
}

} // namespace

TEST_CASE("PRISM searches YouTube with fixed safe process arguments")
{
    win::ProcessRequest captured;
    bool cancelled = false;
    app::PrismYouTubeSearch search(
        std::filesystem::path("C:\\Tools\\yt-dlp.exe"),
        std::filesystem::path("C:\\Tools\\deno.exe"),
        [&](const win::ProcessRequest& request,
            const std::function<bool()>& cancellation) {
            captured = request;
            CHECK(cancellation);
            cancelled = cancellation();
            return resultFor(
                "{\"entries\":["
                "{\"id\":\"AbCdEf123_-\","
                "\"title\":\"A synth sound\","
                "\"channel\":\"Audio Channel\","
                "\"duration\":123.5}]}");
        });

    const auto result = search.search("warm pad", [&] { return false; });
    REQUIRE(result.status == app::PrismYouTubeSearchStatus::Ready);
    REQUIRE(result.items.size() == 1);
    CHECK(result.items.front().videoId == "AbCdEf123_-");
    CHECK(result.items.front().title == "A synth sound");
    CHECK(result.items.front().channel == "Audio Channel");
    CHECK(result.items.front().durationSeconds == doctest::Approx(123.5));
    CHECK_FALSE(cancelled);
    CHECK(captured.executable == std::filesystem::path("C:\\Tools\\yt-dlp.exe"));
    CHECK(captured.arguments == std::vector<std::wstring> {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--flat-playlist",
        L"--skip-download",
        L"--no-cache-dir",
        L"--no-progress",
        L"--dump-single-json",
        L"--playlist-end",
        L"8",
        L"--js-runtimes",
        L"deno:C:\\Tools\\deno.exe",
        L"ytsearch8:warm pad"
    });
    CHECK(captured.timeout == std::chrono::seconds(30));
    CHECK(captured.maximumOutputBytes == 256 * 1024);
}

TEST_CASE("PRISM rejects invalid YouTube search inputs and output")
{
    app::PrismYouTubeSearch search(
        "yt-dlp.exe",
        "deno.exe",
        [](const win::ProcessRequest&, const std::function<bool()>&) {
            return resultFor(
                "{\"entries\":["
                "{\"id\":\"javascript\","
                "\"title\":\"Unsafe\","
                "\"channel\":\"Channel\","
                "\"duration\":1}]}");
        });

    CHECK(search.search("").status == app::PrismYouTubeSearchStatus::InvalidQuery);
    CHECK(search.search(std::string(201, 'q')).status
          == app::PrismYouTubeSearchStatus::InvalidQuery);
    CHECK(search.search("line\nbreak").status
          == app::PrismYouTubeSearchStatus::InvalidQuery);
    CHECK(search.search("pad").status
          == app::PrismYouTubeSearchStatus::InvalidOutput);
    CHECK(app::PrismYouTubeSearch::watchUrl("javascript").empty());
    CHECK(app::PrismYouTubeSearch::watchUrl("AbCdEf123_-")
          == "https://www.youtube.com/watch?v=AbCdEf123_-");

    app::PrismYouTubeSearch emptyResults(
        "yt-dlp.exe",
        "deno.exe",
        [](const win::ProcessRequest&, const std::function<bool()>&) {
            return resultFor("{\"entries\":[]}");
        });
    const auto empty = emptyResults.search("rare pad");
    CHECK(empty.status == app::PrismYouTubeSearchStatus::Ready);
    CHECK(empty.items.empty());
}

TEST_CASE("PRISM cancels YouTube search and keeps process output bounded")
{
    bool processCalled = false;
    app::PrismYouTubeSearch search(
        "yt-dlp.exe",
        "deno.exe",
        [&](const win::ProcessRequest&, const std::function<bool()>&) {
            processCalled = true;
            return resultFor(
                "{\"entries\":["
                "{\"id\":\"AbCdEf123_-\","
                "\"title\":\"A synth sound\","
                "\"channel\":\"Audio Channel\","
                "\"duration\":123}]}");
        });

    const auto cancelled = search.search("pad", [] { return true; });
    CHECK(cancelled.status == app::PrismYouTubeSearchStatus::Cancelled);
    CHECK_FALSE(processCalled);

    app::PrismYouTubeSearch failed(
        "yt-dlp.exe",
        "deno.exe",
        [](const win::ProcessRequest&, const std::function<bool()>&) {
            return win::ProcessResult {
                win::ProcessStatus::OutputLimit, 0, {}, {}, {}
            };
        });
    CHECK(failed.search("pad").status
          == app::PrismYouTubeSearchStatus::ProcessError);

    app::PrismYouTubeSearch processCancelled(
        "yt-dlp.exe",
        "deno.exe",
        [](const win::ProcessRequest&, const std::function<bool()>&) {
            return win::ProcessResult {
                win::ProcessStatus::Cancelled, 0, {}, {}, {}
            };
        });
    CHECK(processCancelled.search("pad").status
          == app::PrismYouTubeSearchStatus::Cancelled);
}

TEST_CASE("SafeProcess reports overflow from the final pipe drain")
{
    CHECK(win::completeProcessStatus(
              win::ProcessStatus::Completed, true, false)
          == win::ProcessStatus::OutputLimit);
    CHECK(win::completeProcessStatus(
              win::ProcessStatus::Completed, false, true)
          == win::ProcessStatus::OutputLimit);
    CHECK(win::completeProcessStatus(
              win::ProcessStatus::Completed, false, false)
          == win::ProcessStatus::Completed);
    CHECK(win::completeProcessStatus(
              win::ProcessStatus::Cancelled, true, true)
          == win::ProcessStatus::Cancelled);
    CHECK(win::completeProcessStatus(
              win::ProcessStatus::TimedOut, true, false)
          == win::ProcessStatus::TimedOut);
}

TEST_CASE("SafeProcess replaces named variables in the child environment")
{
    win::ProcessRequest request;
    wchar_t system[MAX_PATH] {};
    REQUIRE(GetSystemDirectoryW(system, MAX_PATH) > 0);
    request.executable = std::filesystem::path(system) / "cmd.exe";
    request.arguments = { L"/d", L"/c", L"echo %TEMP%^|%TMP%^|%OS%" };
    request.environment = { { L"temp", L"C:\\Solstice\\one" }, { L"TMP", L"C:\\Solstice\\two" } };
    std::vector<std::string> lines;
    request.onLine = [&](std::string_view line) { lines.emplace_back(line); };
    const auto result = win::runProcess(request);
    REQUIRE(result.status == win::ProcessStatus::Completed);
    CHECK(result.exitCode == 0);
    CHECK(result.output == "C:\\Solstice\\one|C:\\Solstice\\two|Windows_NT\r\n");
    REQUIRE(lines.size() == 1);
    CHECK(lines.front() == "C:\\Solstice\\one|C:\\Solstice\\two|Windows_NT");
}
