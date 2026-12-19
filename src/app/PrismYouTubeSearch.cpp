#include "PrismYouTubeSearch.h"

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

namespace solstice::app {
namespace {

constexpr std::size_t kMaximumQueryLength = 200;
constexpr std::size_t kMaximumResults = 8;
constexpr std::size_t kMaximumOutputBytes = 256 * 1024;

bool validVideoId(std::string_view value)
{
    if (value.size() != 11)
        return false;
    return std::all_of(value.begin(), value.end(), [](const char part) {
        return (part >= 'a' && part <= 'z')
            || (part >= 'A' && part <= 'Z')
            || (part >= '0' && part <= '9')
            || part == '-' || part == '_';
    });
}

bool validQuery(std::string_view query)
{
    return ! query.empty() && query.size() <= kMaximumQueryLength
        && std::all_of(query.begin(), query.end(), [](const unsigned char part) {
            return part >= 0x20 && part != 0x7F;
        });
}

std::string textProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    if (! property.isString())
        return {};
    return property.toString().toStdString();
}

double numericProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    if (! property.isDouble() && ! property.isInt() && ! property.isInt64())
        return 0.0;
    return static_cast<double>(property);
}

std::optional<std::vector<PrismYouTubeSearchItem>> parseItems(
    const std::string& output)
{
    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(output.data(), static_cast<int>(output.size())));
    const auto* entries = parsed["entries"].getArray();
    if (entries == nullptr || entries->size() > static_cast<int>(kMaximumResults))
        return std::nullopt;

    std::vector<PrismYouTubeSearchItem> result;
    result.reserve(static_cast<std::size_t>(entries->size()));
    for (const auto& entry : *entries) {
        if (entry.getDynamicObject() == nullptr)
            return std::nullopt;
        const auto videoId = textProperty(entry, "id");
        const auto title = textProperty(entry, "title");
        auto channel = textProperty(entry, "channel");
        if (channel.empty())
            channel = textProperty(entry, "uploader");
        const auto duration = numericProperty(entry, "duration");
        if (! validVideoId(videoId) || title.empty() || channel.empty()
            || ! std::isfinite(duration) || duration <= 0.0)
            return std::nullopt;
        result.push_back({
            videoId, title, channel, duration
        });
    }
    return result;
}

} // namespace

PrismYouTubeSearch::PrismYouTubeSearch(
    std::filesystem::path ytDlpPath,
    std::filesystem::path denoPath,
    PrismProcessRunner runner)
    : ytDlpPath_(std::move(ytDlpPath)),
      denoPath_(std::move(denoPath)),
      runner_(std::move(runner))
{
    if (! runner_)
        runner_ = [](const win::ProcessRequest& request,
                     const std::function<bool()>& cancellation) {
            return win::runProcess(request, cancellation);
        };
}

PrismYouTubeSearchResult PrismYouTubeSearch::search(
    std::string_view query,
    const std::function<bool()>& cancellation) const
{
    if (! validQuery(query))
        return { PrismYouTubeSearchStatus::InvalidQuery, {},
                 "The YouTube search text is invalid." };
    if (ytDlpPath_.empty() || denoPath_.empty())
        return { PrismYouTubeSearchStatus::ProcessError, {},
                 "The PRISM YouTube tools are unavailable." };
    if (cancellation && cancellation())
        return { PrismYouTubeSearchStatus::Cancelled, {}, {} };

    win::ProcessRequest request;
    request.executable = ytDlpPath_;
    request.arguments = {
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
        (L"deno:" + denoPath_.wstring()),
        juce::String(std::string("ytsearch8:") + std::string(query)).toWideCharPointer()
    };
    request.timeout = std::chrono::seconds(30);
    request.maximumOutputBytes = kMaximumOutputBytes;
    const auto process = runner_(request, cancellation);
    if (process.status == win::ProcessStatus::Cancelled)
        return { PrismYouTubeSearchStatus::Cancelled, {}, {} };
    if (process.status != win::ProcessStatus::Completed || process.exitCode != 0)
        return { PrismYouTubeSearchStatus::ProcessError, {},
                 "The YouTube search process failed." };
    if (process.output.size() > kMaximumOutputBytes || process.output.empty())
        return { PrismYouTubeSearchStatus::InvalidOutput, {},
                 "The YouTube search output is invalid." };

    const auto items = parseItems(process.output);
    if (! items)
        return { PrismYouTubeSearchStatus::InvalidOutput, {},
                 "The YouTube search output is invalid." };
    return { PrismYouTubeSearchStatus::Ready, *items, {} };
}

std::string PrismYouTubeSearch::watchUrl(std::string_view videoId)
{
    if (! validVideoId(videoId))
        return {};
    return "https://www.youtube.com/watch?v=" + std::string(videoId);
}

} // namespace solstice::app
