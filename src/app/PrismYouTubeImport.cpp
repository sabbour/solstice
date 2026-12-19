#include "PrismYouTubeImport.h"

#include "SafeProcess.h"
#include "Win.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <system_error>
#include <utility>

namespace solstice::app {
namespace {

constexpr std::size_t kMaximumDisplayName = 256;
constexpr std::size_t kMaximumProcessOutputBytes = 256 * 1024;
constexpr std::uintmax_t kMaximumWavBytes = 1024ULL * 1024ULL * 1024ULL;
constexpr auto kProcessTimeout = std::chrono::minutes(10);
std::atomic<std::uint64_t> nextStageNumber { 0 };

class PrivateStage final
{
public:
    explicit PrivateStage(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~PrivateStage()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

bool validDigest(std::string_view digest)
{
    if (digest.size() != 64)
        return false;
    return std::all_of(digest.begin(), digest.end(), [](const char value) {
        return (value >= '0' && value <= '9')
            || (value >= 'A' && value <= 'F')
            || (value >= 'a' && value <= 'f');
    });
}

std::string upperDigest(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) {
                       return static_cast<char>(std::toupper(part));
                   });
    return value;
}

bool completePin(const PrismYouTubeToolPin& pin)
{
    if (pin.executable.empty() || pin.version.empty()
        || pin.architecture != "windows-x64"
        || ! validDigest(pin.sha256)
        || pin.downloadUrl.empty() || pin.license.empty()
        || pin.sourceUrl.empty())
        return false;

    std::error_code error;
    if (! std::filesystem::is_regular_file(pin.executable, error) || error)
        return false;
    const auto digest = win::sha256File(pin.executable);
    return digest.status.ok && digest.sha256 == upperDigest(pin.sha256);
}

bool verifiedTools(const PrismYouTubeToolPins& tools)
{
    return completePin(tools.ytDlp)
        && completePin(tools.deno)
        && completePin(tools.ffmpeg);
}

bool validDisplayName(const std::string& value)
{
    return ! value.empty() && value.size() <= kMaximumDisplayName
        && std::all_of(value.begin(), value.end(), [](const unsigned char part) {
            return part >= 0x20 && part != 0x7F;
        });
}

std::filesystem::path createStagePath(
    const std::filesystem::path& root,
    std::string_view videoId)
{
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error)
        return {};

    const auto tick = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    for (std::uint32_t attempt = 0; attempt < 100; ++attempt) {
        const auto number = nextStageNumber.fetch_add(1);
        auto path = root / (
            "youtube-" + std::string(videoId) + "-"
            + std::to_string(tick) + "-" + std::to_string(number));
        error.clear();
        if (std::filesystem::create_directory(path, error))
            return path;
        if (error && error != std::errc::file_exists)
            return {};
    }
    return {};
}

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

PrismYouTubeImportResult processFailure(win::ProcessStatus status)
{
    if (status == win::ProcessStatus::Cancelled)
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    return { PrismYouTubeImportStatus::ProcessError,
             "The YouTube WAV conversion process failed.", {} };
}

} // namespace

PrismYouTubeImportResult importPrismYouTubeWav(
    PrismCache& cache,
    const std::filesystem::path& privateStagingRoot,
    const PrismYouTubeImportRequest& request,
    const PrismYouTubeToolPins& tools,
    const std::function<bool()>& cancellation,
    PrismProcessRunner processRunner)
{
    const auto watchUrl = PrismYouTubeSearch::watchUrl(request.videoId);
    if (! request.userAuthorized || watchUrl.empty()
        || ! validDisplayName(request.displayName)
        || privateStagingRoot.empty())
        return { PrismYouTubeImportStatus::InvalidRequest,
                 "The authorized YouTube source is invalid.", {} };
    if (cancelled(cancellation))
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    if (! verifiedTools(tools))
        return { PrismYouTubeImportStatus::ToolsUnverified,
                 "The PRISM YouTube tool pins are unavailable or unverified.", {} };

    const auto stagePath = createStagePath(privateStagingRoot, request.videoId);
    if (stagePath.empty())
        return { PrismYouTubeImportStatus::IoError,
                 "The private YouTube staging directory cannot be created.", {} };
    PrivateStage stage(stagePath);
    const auto outputPath = stage.path() / "source.wav";
    const auto outputTemplate = stage.path() / "source.%(ext)s";

    if (! processRunner)
        processRunner = [](const win::ProcessRequest& process,
                           const std::function<bool()>& cancel) {
            return win::runProcess(process, cancel);
        };

    win::ProcessRequest process;
    process.executable = tools.ytDlp.executable;
    process.arguments = {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--no-cache-dir",
        L"--no-progress",
        L"--no-warnings",
        L"--no-overwrites",
        L"--max-filesize",
        L"1G",
        L"--match-filter",
        L"duration <= 600",
        L"--max-downloads",
        L"1",
        L"--retries",
        L"1",
        L"--fragment-retries",
        L"1",
        L"--concurrent-fragments",
        L"1",
        L"--socket-timeout",
        L"30",
        L"--format",
        L"bestaudio/best",
        L"--extract-audio",
        L"--audio-format",
        L"wav",
        L"--audio-quality",
        L"0",
        L"--ffmpeg-location",
        tools.ffmpeg.executable.wstring(),
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_i:-xerror",
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_o:-fs 1073741824 -t 600",
        L"--js-runtimes",
        L"deno:" + tools.deno.executable.wstring(),
        L"--output",
        outputTemplate.wstring(),
        std::wstring(watchUrl.begin(), watchUrl.end())
    };
    process.timeout = kProcessTimeout;
    process.maximumOutputBytes = kMaximumProcessOutputBytes;
    const auto completed = processRunner(process, cancellation);
    if (completed.status != win::ProcessStatus::Completed
        || completed.exitCode != 0)
        return processFailure(completed.status);
    if (completed.output.size() > kMaximumProcessOutputBytes
        || completed.errorOutput.size() > kMaximumProcessOutputBytes
        || cancelled(cancellation))
        return cancelled(cancellation)
            ? PrismYouTubeImportResult {
                  PrismYouTubeImportStatus::Cancelled, {}, {} }
            : PrismYouTubeImportResult {
                  PrismYouTubeImportStatus::InvalidOutput,
                  "The YouTube conversion output is invalid.", {} };

    std::error_code error;
    if (! std::filesystem::is_regular_file(outputPath, error) || error)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The YouTube conversion did not produce one WAV file.", {} };
    const auto size = std::filesystem::file_size(outputPath, error);
    if (error || size == 0 || size >= kMaximumWavBytes)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The converted WAV file exceeds the PRISM size limits.", {} };
    if (cancelled(cancellation))
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };

    auto imported = importPrismWavFile(
        cache, outputPath, request.displayName, cancellation);
    if (imported.status == PrismLocalImportStatus::Cancelled)
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    if (imported.status == PrismLocalImportStatus::InvalidInput)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The converted file is not a valid WAV file.",
                 {} };
    if (imported.status != PrismLocalImportStatus::Ready)
        return { PrismYouTubeImportStatus::IoError, imported.error, {} };
    return { PrismYouTubeImportStatus::Ready,
             {}, std::move(imported.source) };
}

} // namespace solstice::app
