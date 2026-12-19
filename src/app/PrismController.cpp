#include "PrismController.h"

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

namespace solstice::app {
namespace {

constexpr int kDrainIntervalMs = 33;
constexpr std::size_t kDrainLimit = 8;
const juce::String kNoCacheError { "PRISM cannot find the LocalAppData folder, so it cannot store sources." };

juce::String fromUtf8(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size()));
}

double durationSeconds(const PrismLocalSource& source)
{
    return source.sampleRate > 0.0 ? static_cast<double>(source.frameCount) / source.sampleRate : 0.0;
}

juce::String clockText(double seconds)
{
    const auto total = std::max(0, static_cast<int>(std::lround(seconds)));
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

juce::String detailText(const PrismLocalSource& source)
{
    const auto channels = source.channels == 1 ? juce::String("mono")
        : source.channels == 2                 ? juce::String("stereo")
                                               : juce::String(static_cast<int>(source.channels)) + " channels";
    return clockText(durationSeconds(source)) + ", "
        + juce::String(source.sampleRate / 1000.0, 1) + " kHz, " + channels;
}

} // namespace

PrismController::PrismController(ui::AppShell& shell, std::filesystem::path cacheRoot)
    : shell_(shell),
      cache_(std::move(cacheRoot)),
      runner_(static_cast<std::uint32_t>(juce::SystemStats::getNumCpus())),
      importer_(cache_, runner_)
{
    panel_.setActionCallback([this](const ui::PrismAction& action) { act(action); });
    shell_.setPrismCallback([this] { toggle(); });
}

PrismController::~PrismController()
{
    stopTimer();
    shell_.setPrismCallback({});
    if (shell_.sidePanel() == &panel_)
        shell_.setSidePanel(nullptr);
}

void PrismController::toggle()
{
    if (shell_.sidePanel() == &panel_) {
        shell_.setSidePanel(nullptr);
        return;
    }
    if (!listed_)
        listCachedSources();
    shell_.setSidePanel(&panel_);
}

void PrismController::act(const ui::PrismAction& action)
{
    switch (action.kind) {
    case ui::PrismActionKind::OpenFile: {
        chooser_ = std::make_unique<juce::FileChooser>("Open a WAV file", juce::File(), "*.wav");
        const auto safe = juce::Component::SafePointer<ui::PrismPanel>(&panel_);
        chooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, safe](const juce::FileChooser& chooser) {
                const auto file = chooser.getResult();
                if (safe != nullptr && file != juce::File())
                    startImport(std::filesystem::u8path(file.getFullPathName().toStdString()));
            });
        return;
    }
    case ui::PrismActionKind::DropFile:
        startImport(std::filesystem::u8path(action.value.toStdString()));
        return;
    case ui::PrismActionKind::Cancel:
        if (activeJob_ != 0) {
            importer_.cancel(activeJob_);
            model_.activity = "Cancelling the import";
            publish();
        }
        return;
    case ui::PrismActionKind::SelectSource: {
        const auto found = std::find_if(recent_.begin(), recent_.end(), [&action](const PrismLocalSource& source) {
            return fromUtf8(source.sourceId) == action.value;
        });
        if (found != recent_.end())
            startReopen(action.value, fromUtf8(found->displayName));
        return;
    }
    case ui::PrismActionKind::Close:
        if (shell_.sidePanel() == &panel_)
            shell_.setSidePanel(nullptr);
        return;
    }
}

void PrismController::startImport(const std::filesystem::path& path)
{
    if (activeJob_ != 0 || refuseWithoutCache())
        return;
    activeJob_ = importer_.import(path);
    model_.state = ui::PrismImportState::Importing;
    model_.activity = "Importing " + juce::String(path.filename().wstring().c_str());
    model_.error.clear();
    publish();
    startTimer(kDrainIntervalMs);
}

void PrismController::startReopen(const juce::String& sourceId, const juce::String& name)
{
    if (activeJob_ != 0 || refuseWithoutCache())
        return;
    activeJob_ = importer_.reopen(sourceId.toStdString());
    model_.state = ui::PrismImportState::Importing;
    model_.activity = "Opening " + name;
    model_.error.clear();
    publish();
    startTimer(kDrainIntervalMs);
}

// An empty root would make the cache paths relative to the working folder.
bool PrismController::refuseWithoutCache()
{
    if (!cache_.root().empty())
        return false;
    model_.state = ui::PrismImportState::Failed;
    model_.activity.clear();
    model_.error = kNoCacheError;
    publish();
    return true;
}

void PrismController::listCachedSources()
{
    listed_ = true;
    std::error_code error;
    const auto root = cache_.root() / "sources";
    if (cache_.root().empty() || !std::filesystem::is_directory(root, error))
        return;

    // The newest folders come first. Each reopen reads its record on a worker.
    std::vector<std::pair<std::filesystem::file_time_type, std::string>> folders;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::error_code entryError;
        if (it->is_directory(entryError))
            folders.emplace_back(it->last_write_time(entryError), it->path().filename().u8string());
    }
    std::sort(folders.begin(), folders.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (folders.size() > static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows))
        folders.resize(static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows));
    for (const auto& folder : folders)
        catalogJobs_.insert(importer_.reopen(folder.second));
    if (!catalogJobs_.empty())
        startTimer(kDrainIntervalMs);
}

void PrismController::timerCallback()
{
    drain();
}

void PrismController::drain()
{
    for (auto& result : importer_.drainResults(kDrainLimit))
        apply(std::move(result));
    if (activeJob_ == 0 && catalogJobs_.empty())
        stopTimer();
}

void PrismController::apply(PrismLocalImportResult result)
{
    if (catalogJobs_.erase(result.jobId) != 0) {
        // A cached source that cannot open stays out of the list.
        if (result.status == PrismLocalImportStatus::Ready && result.source != nullptr)
            remember(*result.source, false);
        publish();
        return;
    }
    if (result.jobId != activeJob_)
        return;

    activeJob_ = 0;
    model_.activity.clear();
    switch (result.status) {
    case PrismLocalImportStatus::Ready:
        model_.state = ui::PrismImportState::Idle;
        if (result.source != nullptr) {
            remember(*result.source, true);
            show(*result.source);
        }
        break;
    case PrismLocalImportStatus::Cancelled:
        model_.state = ui::PrismImportState::Idle;
        break;
    case PrismLocalImportStatus::InvalidInput:
    case PrismLocalImportStatus::IoError:
        model_.state = ui::PrismImportState::Failed;
        model_.error = fromUtf8(result.error);
        break;
    }
    publish();
}

void PrismController::remember(const PrismLocalSource& source, bool front)
{
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&source](const PrismLocalSource& entry) {
        return entry.sourceId == source.sourceId;
    });
    if (found != recent_.end()) {
        if (!front)
            return;
        recent_.erase(found);
    }
    if (front)
        recent_.insert(recent_.begin(), source);
    else
        recent_.push_back(source);
    if (recent_.size() > static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows))
        recent_.resize(static_cast<std::size_t>(ui::PrismPanel::maximumRecentRows));
}

void PrismController::show(const PrismLocalSource& source)
{
    model_.sourceId = fromUtf8(source.sourceId);
    model_.sourceName = fromUtf8(source.displayName);
    model_.sourceDetail = detailText(source);
    model_.durationSeconds = durationSeconds(source);
    model_.waveform.clear();
    model_.waveform.reserve(source.waveform.size());
    for (const auto& point : source.waveform)
        model_.waveform.push_back({ point.minimum, point.maximum });
}

void PrismController::publish()
{
    model_.recent.clear();
    for (const auto& source : recent_)
        model_.recent.push_back({ fromUtf8(source.sourceId), fromUtf8(source.displayName), detailText(source) + ", cached" });
    panel_.setModel(model_);
}

} // namespace solstice::app
