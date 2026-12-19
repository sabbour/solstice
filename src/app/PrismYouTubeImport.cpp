#include "PrismYouTubeImport.h"

#include "SafeProcess.h"
#include "Win.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <optional>
#include <system_error>
#include <utility>

namespace solstice::app {
namespace {

constexpr std::size_t kMaximumDisplayName = 256;
constexpr std::size_t kMaximumProcessOutputBytes = 256 * 1024;
constexpr std::uintmax_t kMaximumManifestBytes = 64 * 1024;
constexpr std::uintmax_t kMaximumToolAssetBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t kMaximumWavBytes = 1024ULL * 1024ULL * 1024ULL;
constexpr auto kProcessTimeout = std::chrono::minutes(10);
constexpr auto kProvisionTimeout = std::chrono::minutes(15);
constexpr std::string_view kActiveToolsFile = "youtube-active.json";
constexpr std::string_view kToolGenerationsDirectory = "youtube-versions";
std::atomic<std::uint64_t> nextStageNumber { 0 };
std::atomic<std::uint64_t> nextToolGeneration { 0 };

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

class ToolGeneration final
{
public:
    explicit ToolGeneration(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~ToolGeneration()
    {
        if (! path_.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(path_, ignored);
        }
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

    void activate() noexcept
    {
        path_.clear();
    }

private:
    std::filesystem::path path_;
};

enum class StageToolStatus {
    Ready,
    InvalidBundle,
    Cancelled,
    TimedOut,
    IoError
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
        || pin.assetName.empty() || ! validDigest(pin.assetSha256)
        || pin.checksumUrl.empty() || pin.licenseUrl.empty()
        || pin.sourceUrl.empty() || pin.buildSourceUrl.empty())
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

std::optional<std::string> readManifest(
    const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaximumManifestBytes)
        return std::nullopt;

    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (! stream)
        return std::nullopt;
    return bytes;
}

bool httpsUrl(std::string_view value)
{
    return value.rfind("https://", 0) == 0 && value.size() > 8;
}

bool safeLeaf(std::string_view value)
{
    return ! value.empty() && value != "." && value != ".."
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos
        && value.find(':') == std::string_view::npos;
}

bool safeArchiveEntry(std::string_view value, std::string_view fileName)
{
    if (value.empty() || value.front() == '/' || value.front() == '\\')
        return false;
    std::filesystem::path path(value);
    if (path.empty() || path.is_absolute() || path.has_root_name()
        || path.filename().generic_string() != fileName)
        return false;
    return std::all_of(path.begin(), path.end(), [](const auto& part) {
        return part != L"." && part != L".." && ! part.empty();
    });
}

std::string textProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    if (! property.isString())
        return {};
    return property.toString().toStdString();
}

std::optional<PrismYouTubeToolPin> parseToolPin(
    const juce::var& tools,
    const char* property,
    std::string_view fileName,
    const std::filesystem::path& installedToolsRoot)
{
    const auto value = tools[property];
    if (value.getDynamicObject() == nullptr)
        return std::nullopt;

    const auto actualFileName = textProperty(value, "fileName");
    PrismYouTubeToolPin pin {
        installedToolsRoot / actualFileName,
        textProperty(value, "version"),
        textProperty(value, "architecture"),
        textProperty(value, "sha256"),
        textProperty(value, "downloadUrl"),
        textProperty(value, "assetName"),
        textProperty(value, "archiveEntry"),
        textProperty(value, "assetSha256"),
        textProperty(value, "checksumUrl"),
        textProperty(value, "license"),
        textProperty(value, "licenseUrl"),
        textProperty(value, "sourceUrl"),
        textProperty(value, "buildSourceUrl")
    };
    if (actualFileName != fileName || pin.version.empty()
        || pin.architecture != "windows-x64"
        || ! validDigest(pin.sha256)
        || ! httpsUrl(pin.downloadUrl)
        || ! safeLeaf(pin.assetName) || ! validDigest(pin.assetSha256)
        || ((pin.assetName == actualFileName) != pin.archiveEntry.empty())
        || ! httpsUrl(pin.checksumUrl)
        || pin.license.empty() || ! httpsUrl(pin.licenseUrl)
        || ! httpsUrl(pin.sourceUrl)
        || ! httpsUrl(pin.buildSourceUrl))
        return std::nullopt;
    return pin;
}

struct ParsedManifest {
    PrismYouTubeToolManifestStatus status =
        PrismYouTubeToolManifestStatus::InvalidManifest;
    std::string error;
    PrismYouTubeToolPins tools;
};

ParsedManifest parseManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& installedToolsRoot)
{
    if (manifestPath.empty() || installedToolsRoot.empty())
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest path is invalid.", {} };
    const auto text = readManifest(manifestPath);
    if (! text)
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest cannot be read.", {} };

    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(text->data(), static_cast<int>(text->size())));
    if (parsed.getDynamicObject() == nullptr
        || ! parsed["schemaVersion"].isInt()
        || static_cast<int>(parsed["schemaVersion"]) != 1
        || parsed["tools"].getDynamicObject() == nullptr)
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest format is invalid.", {} };

    const auto& toolsObject = parsed["tools"];
    const auto ytDlp = parseToolPin(
        toolsObject, "ytDlp", "yt-dlp.exe", installedToolsRoot);
    const auto deno = parseToolPin(
        toolsObject, "deno", "deno.exe", installedToolsRoot);
    const auto ffmpeg = parseToolPin(
        toolsObject, "ffmpeg", "ffmpeg.exe", installedToolsRoot);
    if (! ytDlp || ! deno || ! ffmpeg
        || (! deno->archiveEntry.empty()
            && ! safeArchiveEntry(deno->archiveEntry, "deno.exe"))
        || (! ffmpeg->archiveEntry.empty()
            && ! safeArchiveEntry(ffmpeg->archiveEntry, "ffmpeg.exe"))
        || (! ytDlp->archiveEntry.empty()
            && ! safeArchiveEntry(ytDlp->archiveEntry, "yt-dlp.exe")))
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest is incomplete.", {} };

    return { PrismYouTubeToolManifestStatus::Ready, {},
             { *ytDlp, *deno, *ffmpeg } };
}

std::optional<std::string> readSmallFile(
    const std::filesystem::path& path,
    std::uintmax_t maximumBytes)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > maximumBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string result(static_cast<std::size_t>(size), '\0');
    stream.read(result.data(), static_cast<std::streamsize>(result.size()));
    if (! stream)
        return std::nullopt;
    return result;
}

bool validDisplayName(const std::string& value)
{
    return ! value.empty() && value.size() <= kMaximumDisplayName
        && std::all_of(value.begin(), value.end(), [](const unsigned char part) {
            return part >= 0x20 && part != 0x7F;
        });
}

bool cancelled(const std::function<bool()>& cancellation);

bool provisioningStopped(
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    return cancelled(cancellation)
        || std::chrono::steady_clock::now() >= deadline;
}

std::filesystem::path generationPath(
    const std::filesystem::path& privateToolsRoot,
    const std::chrono::steady_clock::time_point now)
{
    const auto tick = static_cast<std::uint64_t>(
        now.time_since_epoch().count());
    const auto number = nextToolGeneration.fetch_add(1);
    return privateToolsRoot / std::string(kToolGenerationsDirectory)
        / ("generation-" + std::to_string(tick)
           + "-" + std::to_string(number));
}

bool regularPrivateFile(const std::filesystem::path& path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    return ! error && status.type() == std::filesystem::file_type::regular;
}

bool boundedFile(const std::filesystem::path& path, std::uintmax_t maximum)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    return ! error && size > 0 && size <= maximum;
}

StageToolStatus copyBounded(
    const std::filesystem::path& source,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    std::ifstream input(source, std::ios::binary);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (! input || ! output)
        return StageToolStatus::IoError;

    std::array<char, 64 * 1024> buffer {};
    std::uintmax_t total = 0;
    while (input) {
        if (provisioningStopped(cancellation, deadline))
            return cancelled(cancellation)
                ? StageToolStatus::Cancelled
                : StageToolStatus::TimedOut;
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = input.gcount();
        if (count <= 0)
            break;
        total += static_cast<std::uintmax_t>(count);
        if (total > kMaximumToolAssetBytes)
            return StageToolStatus::InvalidBundle;
        output.write(buffer.data(), count);
        if (! output)
            return StageToolStatus::IoError;
    }
    output.flush();
    if (! input.eof() || ! output)
        return StageToolStatus::IoError;
    output.close();
    return StageToolStatus::Ready;
}

StageToolStatus extractExactZipEntry(
    const std::filesystem::path& archive,
    const std::filesystem::path& target,
    std::string_view entryName,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    juce::ZipFile zip(juce::File(archive.wstring().c_str()));
    int exactIndex = -1;
    int exactCount = 0;
    const auto expected = juce::String::fromUTF8(
        entryName.data(), static_cast<int>(entryName.size()));
    for (int index = 0; index < zip.getNumEntries(); ++index) {
        const auto* entry = zip.getEntry(index);
        if (entry == nullptr)
            return StageToolStatus::InvalidBundle;
        if (entry->filename != expected)
            continue;
        ++exactCount;
        exactIndex = index;
        if (entry->isSymbolicLink || entry->uncompressedSize <= 0
            || entry->uncompressedSize
                > static_cast<std::int64_t>(kMaximumToolAssetBytes))
            return StageToolStatus::InvalidBundle;
    }
    if (exactCount != 1)
        return StageToolStatus::InvalidBundle;

    std::unique_ptr<juce::InputStream> input(
        zip.createStreamForEntry(exactIndex));
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (input == nullptr || ! output)
        return StageToolStatus::InvalidBundle;
    std::array<char, 64 * 1024> buffer {};
    std::uintmax_t total = 0;
    while (! input->isExhausted()) {
        if (provisioningStopped(cancellation, deadline))
            return cancelled(cancellation)
                ? StageToolStatus::Cancelled
                : StageToolStatus::TimedOut;
        const auto count = input->read(
            buffer.data(), static_cast<int>(buffer.size()));
        if (count <= 0)
            return StageToolStatus::InvalidBundle;
        total += static_cast<std::uintmax_t>(count);
        if (total > kMaximumToolAssetBytes)
            return StageToolStatus::InvalidBundle;
        output.write(buffer.data(), count);
        if (! output)
            return StageToolStatus::IoError;
    }
    output.flush();
    if (! output)
        return StageToolStatus::IoError;
    output.close();
    if (static_cast<std::int64_t>(total)
        != zip.getEntry(exactIndex)->uncompressedSize)
        return StageToolStatus::InvalidBundle;
    return StageToolStatus::Ready;
}

StageToolStatus stageTool(
    const PrismYouTubeToolPin& pin,
    const std::filesystem::path& bundleRoot,
    const std::filesystem::path& generationRoot,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    const auto source = bundleRoot / pin.assetName;
    if (! regularPrivateFile(source)
        || ! boundedFile(source, kMaximumToolAssetBytes))
        return StageToolStatus::InvalidBundle;
    if (provisioningStopped(cancellation, deadline))
        return cancelled(cancellation)
            ? StageToolStatus::Cancelled
            : StageToolStatus::TimedOut;

    const auto assetHash = win::sha256File(source);
    if (! assetHash.status.ok
        || assetHash.sha256 != upperDigest(pin.assetSha256))
        return StageToolStatus::InvalidBundle;

    std::error_code error;
    const auto intermediate =
        generationRoot / (pin.executable.filename().u8string() + ".bundle.tmp");
    StageToolStatus prepared;
    if (pin.archiveEntry.empty())
        prepared = copyBounded(
            source, intermediate, cancellation, deadline);
    else
        prepared = extractExactZipEntry(
            source, intermediate, pin.archiveEntry, cancellation, deadline);
    if (prepared != StageToolStatus::Ready) {
        std::filesystem::remove(intermediate, error);
        return prepared;
    }

    const auto executableHash = win::sha256File(intermediate);
    if (! executableHash.status.ok
        || executableHash.sha256 != upperDigest(pin.sha256)) {
        std::filesystem::remove(intermediate, error);
        return StageToolStatus::InvalidBundle;
    }

    auto staged = win::copyFileToTemp(intermediate, pin.executable);
    std::filesystem::remove(intermediate, error);
    if (! staged.status.ok)
        return StageToolStatus::IoError;
    const auto stagedHash = win::sha256File(staged.path);
    if (! stagedHash.status.ok
        || stagedHash.sha256 != upperDigest(pin.sha256)) {
        win::removeCreatedTemp(staged.path);
        return StageToolStatus::InvalidBundle;
    }
    const auto published = win::publishNewFile(staged.path, pin.executable);
    if (! published.ok) {
        win::removeCreatedTemp(staged.path);
        return StageToolStatus::IoError;
    }
    return StageToolStatus::Ready;
}

std::vector<std::byte> textBytes(std::string_view value)
{
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const auto part : value)
        result.push_back(
            static_cast<std::byte>(static_cast<unsigned char>(part)));
    return result;
}

PrismYouTubeToolProvisionResult provisionFailure(
    PrismYouTubeToolProvisionStatus status,
    std::string error = {})
{
    return { status, std::move(error), {} };
}

std::filesystem::path activeToolsPath(
    const std::filesystem::path& privateToolsRoot)
{
    return privateToolsRoot / std::string(kActiveToolsFile);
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

PrismYouTubeToolManifestResult loadPrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& installedToolsRoot)
{
    const auto parsed = parseManifest(manifestPath, installedToolsRoot);
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return { parsed.status, parsed.error, {} };
    if (! verifiedTools(parsed.tools))
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The installed PRISM YouTube tools do not match the manifest.",
                 {} };
    return { PrismYouTubeToolManifestStatus::Ready, {},
             parsed.tools };
}

PrismYouTubeToolManifestResult describePrismYouTubeToolBundle(
    const std::filesystem::path& manifestPath)
{
    auto parsed = parseManifest(manifestPath, manifestPath.parent_path());
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return { parsed.status, parsed.error, {} };
    for (auto* pin : { &parsed.tools.ytDlp, &parsed.tools.deno, &parsed.tools.ffmpeg })
        pin->executable.clear();
    return { PrismYouTubeToolManifestStatus::Ready, {}, parsed.tools };
}

PrismYouTubeToolManifestResult loadActivePrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot)
{
    if (manifestPath.empty() || privateToolsRoot.empty())
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tools path is invalid.", {} };
    const auto marker = readSmallFile(activeToolsPath(privateToolsRoot), 1024);
    if (! marker)
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The PRISM YouTube tools are not installed.", {} };
    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(
            marker->data(), static_cast<int>(marker->size())));
    const auto generation = textProperty(parsed, "generation");
    if (! parsed["schemaVersion"].isInt()
        || static_cast<int>(parsed["schemaVersion"]) != 1
        || ! safeLeaf(generation)
        || generation.rfind("generation-", 0) != 0)
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The active PRISM YouTube tool generation is invalid.", {} };
    return loadPrismYouTubeToolManifest(
        manifestPath,
        privateToolsRoot / std::string(kToolGenerationsDirectory)
            / generation);
}

PrismYouTubeToolProvisionResult
provisionPrismYouTubeToolsFromLocalBundle(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot,
    const PrismYouTubeToolProvisionRequest& request,
    const std::function<bool()>& cancellation)
{
    if (! request.userAuthorized || manifestPath.empty()
        || privateToolsRoot.empty() || request.localBundleRoot.empty())
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidRequest,
            "An authorized PRISM YouTube tool bundle is required.");
    if (cancelled(cancellation))
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::Cancelled);

    const auto rootCheck = win::hasReparsePoint(privateToolsRoot);
    if (! rootCheck.status.ok || rootCheck.present)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools path is invalid.");
    const auto activeTools =
        loadActivePrismYouTubeToolManifest(manifestPath, privateToolsRoot);
    if (activeTools.status == PrismYouTubeToolManifestStatus::Ready)
        return { PrismYouTubeToolProvisionStatus::Ready, {},
                 activeTools.tools };

    const auto bundleCheck =
        win::hasReparsePoint(request.localBundleRoot);
    if (! bundleCheck.status.ok || bundleCheck.present)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidBundle,
            "The PRISM YouTube tool bundle path is invalid.");

    const auto started = std::chrono::steady_clock::now();
    const auto deadline = started + kProvisionTimeout;
    const auto generationRoot =
        generationPath(privateToolsRoot, started);
    const auto parsed = parseManifest(manifestPath, generationRoot);
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidManifest,
            parsed.error);

    std::error_code error;
    std::filesystem::create_directories(generationRoot, error);
    if (error)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools directory cannot be created.");
    ToolGeneration generation(generationRoot);
    const std::array<const PrismYouTubeToolPin*, 3> pins {
        &parsed.tools.ytDlp,
        &parsed.tools.deno,
        &parsed.tools.ffmpeg
    };
    for (const auto* pin : pins) {
        const auto status = stageTool(
            *pin, request.localBundleRoot, generationRoot,
            cancellation, deadline);
        if (status == StageToolStatus::Cancelled)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::Cancelled);
        if (status == StageToolStatus::InvalidBundle)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::InvalidBundle,
                "The PRISM YouTube tool bundle does not match the manifest.");
        if (status != StageToolStatus::Ready)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::IoError,
                "The PRISM YouTube tools cannot be staged.");
    }

    if (! verifiedTools(parsed.tools)) {
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidBundle,
            "The staged PRISM YouTube tools do not match the manifest.");
    }
    if (provisioningStopped(cancellation, deadline))
        return provisionFailure(
            cancelled(cancellation)
                ? PrismYouTubeToolProvisionStatus::Cancelled
                : PrismYouTubeToolProvisionStatus::IoError);

    const auto marker = "{\"schemaVersion\":1,\"generation\":\""
        + generationRoot.filename().generic_u8string() + "\"}";
    const auto active = win::writeFileDurable(
        activeToolsPath(privateToolsRoot), textBytes(marker));
    if (! active.ok)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The PRISM YouTube tools cannot be activated.");

    generation.activate();
    return { PrismYouTubeToolProvisionStatus::Ready, {},
             parsed.tools };
}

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
