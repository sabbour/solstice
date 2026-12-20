#include "SoundpackController.h"

#include "CoverImage.h"
#include "DefaultCovers.h"
#include "PresetFolder.h"

#include "Preset.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <utility>

namespace solstice::app
{
namespace sp = soundpacks;
using std::filesystem::path;

namespace
{
constexpr std::uintmax_t maxPresetScanSize { 16 * 1024 * 1024 };
constexpr int coverPreviewEdge { 256 };
constexpr int cropDisplayEdge { 1024 };
static_assert(ui::cropShape::width == sp::coverAspectWidth && ui::cropShape::height == sp::coverAspectHeight,
              "The crop editor and the cover writer must use one cover shape.");
const juce::String fileRowPrefix { "file:" };

juce::String text(const std::string& value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

std::string utf8(const juce::String& value)
{
    return value.toStdString();
}

juce::String pathText(const path& value)
{
    return juce::String(value.wstring().c_str());
}

// The ROLI folder is the parent of the Soundpacks root in Public Documents. Returns an empty string after File
// Explorer opens it, or the error text. It makes only the missing ROLI folder and changes no file.
std::string openRoliFolder(const path& folder, const editor::FolderOpener& open)
{
    if (folder.empty())
        return "Windows did not report the Public Documents folder, so Solstice cannot find the ROLI folder.";
    const auto name = folder.u8string();
    std::error_code error;
    const auto status = std::filesystem::status(folder, error);
    if (status.type() == std::filesystem::file_type::not_found)
    {
        std::filesystem::create_directory(folder, error);
        if (error)
            return "Solstice cannot make the ROLI folder " + name + ". " + error.message();
    }
    else if (error)
        return "Solstice cannot read the ROLI folder " + name + ". " + error.message();
    else if (status.type() != std::filesystem::file_type::directory)
        return "The ROLI path is not a folder: " + name + ".";

    const auto opened = open ? open(folder) : editor::openFolderInExplorer(folder);
    return opened.empty() ? std::string() : "File Explorer did not open the ROLI folder " + name + ". " + opened;
}

path pathFrom(const juce::String& value)
{
    return path(value.toWideCharPointer());
}

ui::PresetType uiType(sp::PresetType type)
{
    return type == sp::PresetType::Mpe ? ui::PresetType::Mpe : ui::PresetType::Standard;
}

sp::PresetType packType(ui::PresetType type)
{
    return type == ui::PresetType::Mpe ? sp::PresetType::Mpe : sp::PresetType::Standard;
}

ui::PackInstallState installState(sp::PackStatus status)
{
    switch (status)
    {
        case sp::PackStatus::Installed: return ui::PackInstallState::Installed;
        case sp::PackStatus::Skipped: return ui::PackInstallState::Skipped;
        case sp::PackStatus::InvalidInput: return ui::PackInstallState::Invalid;
        case sp::PackStatus::PreviewChanged: return ui::PackInstallState::PreviewChanged;
        case sp::PackStatus::StageError: return ui::PackInstallState::StageFailed;
        case sp::PackStatus::RolledBack: return ui::PackInstallState::RolledBack;
        case sp::PackStatus::RecoveryRequired: return ui::PackInstallState::RecoveryRequired;
    }
    return ui::PackInstallState::RecoveryRequired;
}

juce::String detailText(const sp::PackErrorDetail& detail)
{
    auto result = text(detail.message);
    if (!detail.path.empty())
        result << " " << pathText(detail.path);
    return result;
}

juce::String resultText(const sp::PackResult& result)
{
    if (result.details.empty())
        return {};
    return detailText(result.details.front());
}

std::string workspaceMessage(const sp::DraftStoreOpenResult& opened)
{
    if (opened.error == sp::WorkspaceError::Busy)
        return "Another Solstice window uses the Soundpack workspace. Close it and start Solstice again.";
    return "Solstice cannot open the Soundpack workspace. " + opened.message;
}

bool sameCrop(const std::optional<sp::CoverCrop>& left, const std::optional<sp::CoverCrop>& right)
{
    if (left.has_value() != right.has_value())
        return false;
    return !left
        || (left->x == right->x && left->y == right->y && left->width == right->width && left->height == right->height);
}

std::string lowerExtension(const path& file)
{
    auto extension = file.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return extension;
}

std::vector<ui::PackageNode> packagePreviewNodes(const path& relativeTargetPath,
                                                 const std::vector<std::string>& files)
{
    const auto root = relativeTargetPath.filename().u8string();
    if (root.empty())
        return {};

    struct Directory
    {
        std::string path;
        std::vector<std::string> files;
    };
    std::vector<std::string> rootFiles;
    std::vector<Directory> directories;
    for (const auto& file : files)
    {
        const auto slash = file.find_last_of('/');
        if (slash == std::string::npos)
        {
            rootFiles.push_back(file);
            continue;
        }
        const auto directory = file.substr(0, slash);
        auto found = std::find_if(directories.begin(), directories.end(), [&directory](const Directory& value)
        {
            return value.path == directory;
        });
        if (found == directories.end())
            found = directories.insert(found, { directory, {} });
        found->files.push_back(file.substr(slash + 1));
    }

    const auto priority = [](const std::string& directory)
    {
        if (directory == "CoverArt")
            return 0;
        if (directory == "Equator2/Presets/MPE")
            return 1;
        if (directory == "Equator2/Presets/Standard")
            return 2;
        return 3;
    };
    std::stable_sort(directories.begin(), directories.end(), [&priority](const Directory& left, const Directory& right)
    {
        const auto leftPriority = priority(left.path);
        const auto rightPriority = priority(right.path);
        return leftPriority == rightPriority ? left.path < right.path : leftPriority < rightPriority;
    });

    std::vector<ui::PackageNode> nodes { { text(root) + "\\", 0, true } };
    for (const auto& file : rootFiles)
        nodes.push_back({ text(file), 1, false });
    for (const auto& directory : directories)
    {
        auto shownDirectory = directory.path;
        std::replace(shownDirectory.begin(), shownDirectory.end(), '/', '\\');
        nodes.push_back({ text(shownDirectory) + "\\", 1, true });
        for (const auto& file : directory.files)
            nodes.push_back({ text(file), 2, false });
    }
    return nodes;
}
} // namespace

SerialWorker::SerialWorker() : thread_([this] { run(); }) {}

SerialWorker::~SerialWorker()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

void SerialWorker::post(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
}

void SerialWorker::run()
{
    for (;;)
    {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            // The queue drains before the thread stops, so a queued draft write is not lost at exit.
            if (jobs_.empty())
                return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        try
        {
            job();
        }
        catch (...)
        {
        }
    }
}

struct SoundpackController::WorkerState
{
    std::function<sp::DraftStoreOpenResult()> openStore;
    std::unique_ptr<sp::DraftStore> store;
    std::string error;
    std::map<sp::WorkspaceId, sp::PackDraft> drafts;

    sp::DraftStore* open()
    {
        if (store == nullptr && error.empty())
        {
            auto opened = openStore ? openStore() : sp::DraftStore::openDefault();
            if (opened.ok())
                store = std::move(opened.store);
            else
                error = workspaceMessage(opened);
        }
        return store.get();
    }

    sp::WorkspaceResult<sp::PackDraft> remember(sp::WorkspaceResult<sp::PackDraft> result)
    {
        if (result.ok())
            drafts[result.value.workspaceId] = result.value;
        return result;
    }

    sp::WorkspaceResult<sp::PackDraft> unavailable() const
    {
        return { sp::WorkspaceError::Io, error, {} };
    }
};

// Install jobs read the snapshot on the install worker. Pins leave the store only on a worker thread.
struct SoundpackController::PreviewStore
{
    std::mutex mutex;
    std::map<int, sp::InstallSnapshot> snapshots;

    void put(int id, sp::InstallSnapshot snapshot)
    {
        std::lock_guard<std::mutex> lock(mutex);
        snapshots[id] = std::move(snapshot);
    }

    std::optional<sp::InstallSnapshot> take(int id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = snapshots.find(id);
        if (found == snapshots.end())
            return std::nullopt;
        auto snapshot = std::move(found->second);
        snapshots.erase(found);
        return snapshot;
    }
};

SoundpackController::SoundpackController(SoundpackOptions options, SoundpackCallbacks callbacks)
    : options_(std::move(options)),
      callbacks_(std::move(callbacks)),
      alive_(std::make_shared<bool>(true)),
      worker_(std::make_shared<WorkerState>()),
      previews_(std::make_shared<PreviewStore>()),
      coverRandom_(options_.coverSeed ? *options_.coverSeed : std::random_device {}())
{
    worker_->openStore = options_.openStore;
}

SoundpackController::~SoundpackController()
{
    *alive_ = false;
    workspaceWorker_.post([previews = previews_]
    {
        std::lock_guard<std::mutex> lock(previews->mutex);
        previews->snapshots.clear();
    });
}

template <typename Work, typename Done>
void SoundpackController::workspaceJob(Work work, Done done)
{
    ++pendingJobs_;
    workspaceWorker_.post([this, state = worker_, work = std::move(work), done = std::move(done)]() mutable
    {
        auto result = work(*state);
        dispatch([this, done = std::move(done), result = std::move(result)]() mutable
        {
            --pendingJobs_;
            done(std::move(result));
        });
    });
}

void SoundpackController::dispatch(std::function<void()> result)
{
    // Workers call this function. options_ and alive_ do not change until the workers join.
    options_.dispatch([alive = alive_, result = std::move(result)]
    {
        if (*alive)
            result();
    });
}

void SoundpackController::notify()
{
    if (callbacks_.changed)
        callbacks_.changed();
}

void SoundpackController::message(const std::string& value)
{
    if (!value.empty() && callbacks_.message)
        callbacks_.message(value);
}

void SoundpackController::start(const sp::SoundpackInstallPaths& paths, const path& userPresets)
{
    if (started_)
        return;
    started_ = true;
    paths_ = paths;
    userPresets_ = userPresets;

    struct Loaded
    {
        std::string error;
        std::vector<sp::DraftLoadEntry> entries;
    };
    workspaceJob(
        [](WorkerState& state)
        {
            auto* store = state.open();
            if (store == nullptr)
                return Loaded { state.error, {} };
            auto listed = store->list();
            if (!listed.ok())
                return Loaded { listed.message, {} };
            for (const auto& entry : listed.value)
                if (entry.draft)
                    state.drafts[entry.workspaceId] = *entry.draft;
            return Loaded { {}, std::move(listed.value) };
        },
        [this](Loaded loaded)
        {
            workspaceError_ = loaded.error;
            message(loaded.error);
            // The library keeps the user's order by name. A new draft goes to the end until the next start.
            std::stable_sort(loaded.entries.begin(), loaded.entries.end(), [](const auto& left, const auto& right)
            {
                const auto leftName = left.draft ? text(left.draft->name) : juce::String();
                const auto rightName = right.draft ? text(right.draft->name) : juce::String();
                return leftName.compareNatural(rightName) < 0;
            });
            packs_ = std::move(loaded.entries);
            if (active_.empty() && !packs_.empty())
                active_ = packs_.front().workspaceId;
            for (const auto& entry : packs_)
                if (entry.draft)
                    requestCover(*entry.draft);
            requestActivePlan();
            notify();
        });

    runRecovery();
    scanPresets();
}

void SoundpackController::setUserPresets(const path& userPresets)
{
    userPresets_ = userPresets;
    scanPresets();
}

void SoundpackController::refreshPresets()
{
    if (started_)
        scanPresets();
}

void SoundpackController::setTargetError(const std::string& error)
{
    targetError_ = error;
    notify();
}

void SoundpackController::setPatchBadges(std::vector<ui::PatchBadge> badges)
{
    patchBadges_ = std::move(badges);
    notify();
}

void SoundpackController::runRecovery()
{
    installing_ = true;
    ++pendingJobs_;
    installWorker_.post([this, paths = paths_, fault = options_.installFault]
    {
        std::vector<sp::PackResult> results;
        // A root with no journal folder has no interrupted pack. Recovery then creates no folder.
        std::error_code error;
        if (std::filesystem::exists(paths.holdingRoot / "journals", error))
            results = sp::recoverSoundpacks(paths, fault);
        dispatch([this, results]
        {
            --pendingJobs_;
            installing_ = false;
            activePlan_.reset();
            if (!results.empty())
                progress_.clear();
            for (const auto& result : results)
            {
                progress_.push_back({ text(result.workspaceId), packName(result.workspaceId, &result),
                                      installState(result.status), 1.0, resultText(result) });
                if (!result.workspaceId.empty())
                    applyInstallResult(result);
            }
            requestActivePlan();
            notify();
            if (std::exchange(packsInstalled_, false) && callbacks_.installed)
                callbacks_.installed();
        });
    });
}

void SoundpackController::scanPresets()
{
    const auto generation = ++scanGeneration_;
    workspaceJob(
        [root = userPresets_](WorkerState&)
        {
            std::vector<MyPreset> found;
            std::error_code error;
            if (root.empty() || !std::filesystem::is_directory(root, error))
                return found;
            const auto options = std::filesystem::directory_options::skip_permission_denied;
            for (std::filesystem::recursive_directory_iterator item(root, options, error), end;
                 !error && item != end; item.increment(error))
            {
                std::error_code fileError;
                if (!item->is_regular_file(fileError) || lowerExtension(item->path()) != ".equatorpreset")
                    continue;
                if (item->file_size(fileError) > maxPresetScanSize || fileError)
                    continue;
                std::ifstream input(item->path(), std::ios::binary);
                std::string bytes { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
                const auto parsed = preset::parse(std::move(bytes));
                if (!parsed.valid())
                    continue;
                const auto type = preset::rootPresetType(*parsed.document);
                found.push_back({ item->path(), item->path().stem().u8string(), parsed.document->uuid().value,
                                  type && *type == preset::PresetType::Standard ? sp::PresetType::Standard
                                                                                 : sp::PresetType::Mpe });
            }
            std::sort(found.begin(), found.end(), [](const MyPreset& left, const MyPreset& right)
            {
                return text(left.name).compareNatural(text(right.name)) < 0;
            });
            return found;
        },
        [this, generation](std::vector<MyPreset> found)
        {
            // A slow older scan must not replace the list of a newer scan.
            if (generation != scanGeneration_)
                return;
            myPresets_ = std::move(found);
            notify();
        });
}

const sp::PackDraft* SoundpackController::findDraft(const sp::WorkspaceId& id) const
{
    for (const auto& entry : packs_)
        if (entry.workspaceId == id && entry.draft)
            return &*entry.draft;
    return nullptr;
}

std::vector<sp::DraftLoadEntry> SoundpackController::drafts() const
{
    return packs_;
}

void SoundpackController::applyDraft(const sp::PackDraft& draft)
{
    const auto found = std::find_if(packs_.begin(), packs_.end(), [&draft](const sp::DraftLoadEntry& entry)
    {
        return entry.workspaceId == draft.workspaceId;
    });
    if (found == packs_.end())
        packs_.push_back({ draft.workspaceId, draft, sp::WorkspaceError::None, {} });
    else
        *found = { draft.workspaceId, draft, sp::WorkspaceError::None, {} };
    requestCover(draft);
    if (draft.workspaceId == active_)
        requestActivePlan();
}

void SoundpackController::applyDraftResult(const sp::WorkspaceResult<sp::PackDraft>& result, bool activate)
{
    if (!result.ok())
    {
        message(result.message);
        notify();
        return;
    }
    applyDraft(result.value);
    if (activate)
    {
        active_ = result.value.workspaceId;
        search_.clear();
        requestActivePlan();
    }
    notify();
}

void SoundpackController::editDraft(const sp::WorkspaceId& id, std::function<bool(sp::PackDraft&)> change)
{
    ++pendingEdits_[id];
    workspaceJob(
        [id, change = std::move(change)](WorkerState& state)
        {
            auto* store = state.open();
            if (store == nullptr)
                return state.unavailable();
            const auto current = state.drafts.find(id);
            if (current == state.drafts.end())
                return sp::WorkspaceResult<sp::PackDraft> { sp::WorkspaceError::NotFound,
                                                            "The pack is no longer in the workspace.", {} };
            // The worker applies each edit to the newest revision, so quick edits do not fail as stale.
            // An edit that stores the same value is not a new draft revision.
            auto draft = current->second;
            if (!change(draft))
                return sp::WorkspaceResult<sp::PackDraft> { sp::WorkspaceError::None, {}, current->second };
            return state.remember(store->update(std::move(draft)));
        },
        [this, id](sp::WorkspaceResult<sp::PackDraft> result)
        {
            if (--pendingEdits_[id] == 0)
                pendingEdits_.erase(id);
            applyDraftResult(result, false);
        });
}

void SoundpackController::copyPresets(const sp::WorkspaceId& id,
                                      std::vector<path> files,
                                      std::optional<sp::PresetType> type)
{
    workspaceJob(
        [id, files = std::move(files), type](WorkerState& state)
        {
            CopyResult result;
            auto* store = state.open();
            if (store == nullptr)
            {
                result.errors.push_back(state.error);
                return result;
            }
            for (const auto& file : files)
            {
                const auto current = state.drafts.find(id);
                const auto presetCount = current == state.drafts.end() ? 0 : current->second.presets.size();
                auto copied = state.remember(store->copyPreset(id, file));
                if (!copied.ok())
                {
                    result.errors.push_back(file.filename().u8string() + ": " + copied.message);
                    continue;
                }
                result.draft = copied.value;
                if (type && copied.value.presets.size() > presetCount
                    && copied.value.presets.back().type != *type)
                {
                    auto changed = copied.value;
                    changed.presets.back().type = *type;
                    auto updated = state.remember(store->update(std::move(changed)));
                    if (updated.ok())
                        result.draft = updated.value;
                    else
                        result.errors.push_back(file.filename().u8string() + ": " + updated.message);
                }
            }
            return result;
        },
        [this](CopyResult result)
        {
            if (result.draft)
                applyDraft(*result.draft);
            std::string errors;
            for (const auto& error : result.errors)
                errors += (errors.empty() ? "" : "\n") + error;
            message(errors);
            notify();
        });
}

void SoundpackController::requestCover(const sp::PackDraft& draft)
{
    const auto id = draft.workspaceId;
    if (!draft.cover)
    {
        covers_.erase(id);
        return;
    }
    const auto existing = covers_.find(id);
    if (existing != covers_.end() && existing->second.digest == draft.cover->digest
        && sameCrop(existing->second.crop, draft.cover->crop))
        return;

    auto& view = covers_[id];
    view = { draft.cover->digest, draft.cover->crop, {}, {}, true };
    const auto cover = *draft.cover;
    workspaceJob(
        [id, cover](WorkerState& state)
        {
            auto* store = state.open();
            if (store == nullptr)
                return CoverImageResult { false, state.error };
            const auto file = store->assetPath(id, std::filesystem::u8path(cover.relativePath));
            if (file.empty())
                return CoverImageResult { false, "The cover copy is missing." };
            return decodeCoverImage(file, coverPreviewEdge, cover.crop, true);
        },
        [this, id, cover](CoverImageResult decoded)
        {
            auto found = covers_.find(id);
            // A newer cover or crop replaced this request while the worker decoded it.
            if (found == covers_.end() || found->second.digest != cover.digest || !sameCrop(found->second.crop, cover.crop))
                return;
            found->second.pending = false;
            found->second.image = decoded.image;
            auto format = std::filesystem::u8path(cover.displayName).extension().u8string();
            if (!format.empty())
                format.erase(0, 1);
            found->second.detail = decoded.ok
                ? juce::String(decoded.sourceWidth) + " x " + juce::String(decoded.sourceHeight) + " "
                      + text(format).toUpperCase()
                : text(decoded.message);
            notify();
        });
}

void SoundpackController::requestActivePlan()
{
    if (installing_)
        return;

    const auto* draft = findDraft(active_);
    if (!started_ || draft == nullptr)
    {
        activePlan_.reset();
        activePlanRequest_.reset();
        return;
    }

    const auto request = std::make_pair(draft->workspaceId, draft->draftRevision);
    if ((activePlanRequest_ && *activePlanRequest_ == request)
        || (activePlan_ && activePlan_->workspaceId == request.first && activePlan_->revision == request.second))
        return;
    activePlanRequest_ = request;

    workspaceJob(
        [this, id = request.first, revision = request.second, paths = paths_](WorkerState& state)
        {
            if (options_.activePlanStarted)
                options_.activePlanStarted();
            ActivePlanResult result;
            result.workspaceId = id;
            result.revision = revision;
            const auto problem = [&result](sp::PackStatus status, const std::string& field,
                                           const std::string& message)
            {
                result.problem = sp::PackResult {
                    result.workspaceId, result.revision, status, { { field, message, {}, {} } } };
            };

            auto* store = state.open();
            if (store == nullptr)
            {
                problem(sp::PackStatus::InvalidInput, "workspace", state.error);
                return result;
            }
            auto pinned = store->pin(id, revision);
            if (!pinned.ok())
            {
                problem(sp::PackStatus::PreviewChanged, "pin", pinned.message);
                return result;
            }

            const auto plan = sp::planPackageBatch(
                { std::move(pinned.value) }, paths.installRoot, paths.holdingRoot);
            if (!plan.results.empty())
            {
                result.problem = plan.results.front();
                return result;
            }
            if (plan.snapshot.plans.size() != 1)
            {
                problem(sp::PackStatus::InvalidInput, "plan", "The package plan is unavailable.");
                return result;
            }

            const auto& frozen = plan.snapshot.plans.front();
            result.relativeTargetPath = frozen.relativeTargetPath;
            result.files.reserve(frozen.files.size());
            for (const auto& file : frozen.files)
                result.files.push_back(file.relativePath);
            return result;
        },
        [this](ActivePlanResult result) { applyActivePlan(std::move(result)); });
}

void SoundpackController::applyActivePlan(ActivePlanResult result)
{
    const auto request = std::make_pair(result.workspaceId, result.revision);
    if (activePlanRequest_ && *activePlanRequest_ == request)
        activePlanRequest_.reset();

    const auto* draft = findDraft(result.workspaceId);
    if (active_ != result.workspaceId || draft == nullptr || draft->draftRevision != result.revision)
        return;

    activePlan_ = std::move(result);
    notify();
}

juce::String SoundpackController::uniqueName(const juce::String& base) const
{
    const auto used = [this](const juce::String& name)
    {
        return std::any_of(packs_.begin(), packs_.end(), [&name](const sp::DraftLoadEntry& entry)
        {
            return entry.draft && text(entry.draft->name).equalsIgnoreCase(name);
        });
    };
    if (!used(base))
        return base;
    for (int number = 2;; ++number)
        if (const auto name = base + " " + juce::String(number); !used(name))
            return name;
}

void SoundpackController::handle(const ui::InstallPageAction& action)
{
    if (const auto* library = std::get_if<ui::LibraryEvent>(&action))
        handleLibrary(*library);
    else if (const auto* details = std::get_if<ui::PackDetailsEvent>(&action))
        handleDetails(*details);
    else if (const auto* presets = std::get_if<ui::PresetListEvent>(&action))
        handlePresets(*presets);
    else
        handleTarget(std::get<ui::InstallTargetEvent>(action));
    // An ignored action also gets a new model, so a blank rename shows the stored name again.
    notify();
}

void SoundpackController::handleLibrary(const ui::LibraryEvent& event)
{
    const auto id = utf8(event.packId);
    switch (event.action)
    {
        case ui::LibraryAction::Select:
            if (std::none_of(packs_.begin(), packs_.end(), [&id](const auto& entry) { return entry.workspaceId == id; }))
                return;
            active_ = id;
            search_.clear();
            requestActivePlan();
            return;
        case ui::LibraryAction::Check:
            if (event.checked)
                checked_.insert(id);
            else
                checked_.erase(id);
            return;
        case ui::LibraryAction::New:
        {
            const auto& covers = defaultCovers();
            const auto& cover = covers[std::uniform_int_distribution<std::size_t>(0, covers.size() - 1)(coverRandom_)];
            workspaceJob(
                [name = utf8(uniqueName("Untitled Pack")), cover](WorkerState& state)
                {
                    auto* store = state.open();
                    return store == nullptr ? state.unavailable()
                                            : state.remember(store->createWithCover(name, cover.fileName, cover.bytes()));
                },
                [this](sp::WorkspaceResult<sp::PackDraft> result) { applyDraftResult(result, true); });
            return;
        }
        case ui::LibraryAction::Duplicate:
        {
            const auto* source = findDraft(id);
            if (source == nullptr)
                return;
            workspaceJob(
                [id, name = utf8(uniqueName(text(source->name) + " Copy"))](WorkerState& state)
                {
                    auto* store = state.open();
                    if (store == nullptr)
                        return state.unavailable();
                    auto copy = state.remember(store->duplicate(id));
                    if (!copy.ok())
                        return copy;
                    // The copy gets its own name, so it can install beside the source.
                    auto renamed = copy.value;
                    renamed.name = name;
                    auto updated = state.remember(store->update(std::move(renamed)));
                    return updated.ok() ? updated : copy;
                },
                [this](sp::WorkspaceResult<sp::PackDraft> result) { applyDraftResult(result, true); });
            return;
        }
        case ui::LibraryAction::Delete:
            workspaceJob(
                [id](WorkerState& state)
                {
                    auto* store = state.open();
                    if (store == nullptr)
                        return state.unavailable();
                    auto removed = store->remove(id);
                    if (removed.ok())
                        state.drafts.erase(id);
                    return removed;
                },
                [this, id](sp::WorkspaceResult<sp::PackDraft> result)
                {
                    if (!result.ok())
                    {
                        message(result.message);
                        notify();
                        return;
                    }
                    const auto found = std::find_if(packs_.begin(), packs_.end(),
                                                    [&id](const auto& entry) { return entry.workspaceId == id; });
                    if (found != packs_.end())
                    {
                        const auto index = static_cast<std::size_t>(found - packs_.begin());
                        packs_.erase(found);
                        // The next pack becomes active, so the details do not go empty while packs remain.
                        if (active_ == id)
                            active_ = packs_.empty() ? sp::WorkspaceId()
                                                     : packs_[std::min(index, packs_.size() - 1)].workspaceId;
                    }
                    checked_.erase(id);
                    covers_.erase(id);
                    requestActivePlan();
                    notify();
                });
            return;
        case ui::LibraryAction::Import:
            if (callbacks_.choose)
                callbacks_.choose({ ChooserKind::ImportFolder, {} });
            return;
    }
}

void SoundpackController::handleDetails(const ui::PackDetailsEvent& event)
{
    const auto id = utf8(event.packId);
    const auto* draft = findDraft(id);
    if (draft == nullptr)
        return;

    auto value = event.text.trim();
    std::function<bool(sp::PackDraft&)> change;
    switch (event.action)
    {
        case ui::PackDetailsAction::Rename:
            if (value.isEmpty())
                return;
            change = [value = utf8(value)](sp::PackDraft& next) { return std::exchange(next.name, value) != value; };
            break;
        case ui::PackDetailsAction::SetManifestId:
            change = [value = utf8(value)](sp::PackDraft& next) { return std::exchange(next.manifestId, value) != value; };
            break;
        case ui::PackDetailsAction::SetVersion:
            change = [value = utf8(value)](sp::PackDraft& next) { return std::exchange(next.version, value) != value; };
            break;
        case ui::PackDetailsAction::SetAuthor:
            change = [value = utf8(value)](sp::PackDraft& next) { return std::exchange(next.author, value) != value; };
            break;
        case ui::PackDetailsAction::SetDescription:
            // The description keeps its line breaks and spaces.
            value = event.text;
            change = [value = utf8(value)](sp::PackDraft& next) { return std::exchange(next.description, value) != value; };
            break;
        case ui::PackDetailsAction::SavePack:
            workspaceJob(
                [id](WorkerState& state)
                {
                    auto* store = state.open();
                    if (store == nullptr)
                        return state.unavailable();
                    const auto current = state.drafts.find(id);
                    if (current == state.drafts.end())
                        return sp::WorkspaceResult<sp::PackDraft> { sp::WorkspaceError::NotFound,
                                                                    "The pack is no longer in the workspace.", {} };
                    // The worker runs jobs in order. The newest revision holds each edit that the user
                    // committed before Save Pack and no later edit.
                    return state.remember(store->save(id, current->second.draftRevision));
                },
                [this](sp::WorkspaceResult<sp::PackDraft> result) { applyDraftResult(result, false); });
            return;
        case ui::PackDetailsAction::SelectImage:
            if (callbacks_.choose)
                callbacks_.choose({ ChooserKind::CoverImage, id });
            return;
        case ui::PackDetailsAction::Crop:
            openCrop(id);
            return;
    }

    editDraft(id, std::move(change));
}

void SoundpackController::handlePresets(const ui::PresetListEvent& event)
{
    if (event.action == ui::PresetAction::Search)
    {
        search_ = event.text;
        return;
    }

    const auto id = utf8(event.packId);
    if (findDraft(id) == nullptr)
        return;

    if (event.action == ui::PresetAction::AddFromFile)
    {
        if (callbacks_.choose)
            callbacks_.choose({ ChooserKind::PresetFiles, id });
        return;
    }

    std::set<std::string> entries;
    std::vector<path> files;
    for (const auto& presetId : event.presetIds)
    {
        if (presetId.startsWith(fileRowPrefix))
            files.push_back(pathFrom(presetId.substring(fileRowPrefix.length())));
        else
            entries.insert(utf8(presetId));
    }

    if (event.action == ui::PresetAction::Check)
    {
        if (!entries.empty())
            editDraft(id, [entries, checked = event.checked](sp::PackDraft& draft)
            {
                auto changed = false;
                for (auto& entry : draft.presets)
                    if (entries.count(entry.entryId) != 0)
                        changed = std::exchange(entry.selected, checked) != checked || changed;
                return changed;
            });
        // The first selection copies the saved file. A cleared row keeps its copy in the pack.
        if (event.checked && !files.empty())
            copyPresets(id, std::move(files), std::nullopt);
        return;
    }

    const auto type = packType(event.type);
    if (!entries.empty())
        editDraft(id, [entries, type](sp::PackDraft& draft)
        {
            auto changed = false;
            for (auto& entry : draft.presets)
                if (entries.count(entry.entryId) != 0)
                    changed = std::exchange(entry.type, type) != type || changed;
            return changed;
        });
    if (!files.empty())
        copyPresets(id, std::move(files), type);
}

void SoundpackController::handleTarget(const ui::InstallTargetEvent& event)
{
    if (event.action == ui::InstallAction::OpenRoliSetup)
        return;
    if (event.action == ui::InstallAction::OpenRoliFolder)
    {
        const auto roli = paths_.installRoot.empty() ? path() : paths_.installRoot.parent_path();
        message(openRoliFolder(roli, options_.openFolder));
        return;
    }
    if (event.action == ui::InstallAction::SetPolicy)
    {
        if (findDraft(active_) == nullptr)
            return;
        const auto policy = event.policy == ui::CollisionPolicy::Skip ? sp::CollisionPolicy::Skip
                                                                      : sp::CollisionPolicy::Replace;
        editDraft(active_, [policy](sp::PackDraft& draft) { return std::exchange(draft.collisionPolicy, policy) != policy; });
        return;
    }

    std::vector<sp::WorkspaceId> ids;
    for (const auto& id : event.packIds)
        ids.push_back(utf8(id));
    requestPreview(ids);
}

void SoundpackController::presetFilesChosen(const ChooserRequest& request, const std::vector<path>& files)
{
    if (files.empty())
        return;
    copyPresets(request.packId, files, std::nullopt);
}

void SoundpackController::imageChosen(const ChooserRequest& request, const path& file)
{
    workspaceJob(
        [id = request.packId, file](WorkerState& state)
        {
            auto* store = state.open();
            if (store == nullptr)
                return state.unavailable();
            // A source that the cover writer cannot read fails here, so a bad copy never enters the draft.
            const auto decoded = decodeCoverImage(file, 1, std::nullopt, true);
            if (!decoded.ok)
                return sp::WorkspaceResult<sp::PackDraft> { sp::WorkspaceError::InvalidInput,
                                                            file.filename().u8string() + ": " + decoded.message, {} };
            return state.remember(store->copyCover(id, file));
        },
        [this](sp::WorkspaceResult<sp::PackDraft> result) { applyDraftResult(result, false); });
}

void SoundpackController::importChosen(const path& folder)
{
    workspaceJob(
        [folder](WorkerState& state)
        {
            auto* store = state.open();
            return store == nullptr ? state.unavailable() : state.remember(store->importPack(folder));
        },
        [this](sp::WorkspaceResult<sp::PackDraft> result) { applyDraftResult(result, true); });
}

void SoundpackController::openCrop(const sp::WorkspaceId& id)
{
    const auto* draft = findDraft(id);
    if (draft == nullptr || !draft->cover)
        return;
    const auto cover = *draft->cover;
    workspaceJob(
        [id, cover](WorkerState& state)
        {
            auto* store = state.open();
            if (store == nullptr)
                return CoverImageResult { false, state.error };
            const auto file = store->assetPath(id, std::filesystem::u8path(cover.relativePath));
            if (file.empty())
                return CoverImageResult { false, "The cover copy is missing." };
            return decodeCoverImage(file, cropDisplayEdge, std::nullopt, false);
        },
        [this, id, cover](CoverImageResult decoded)
        {
            const auto* current = findDraft(id);
            // The image changed while the worker read it. The crop editor must not show an old source.
            if (current == nullptr || !current->cover || current->cover->digest != cover.digest)
                return;
            if (!decoded.ok)
            {
                message(decoded.message);
                return;
            }
            ui::CoverCropModel model;
            model.id = "install.crop";
            model.packId = text(id);
            model.sourceRevision = text(cover.digest);
            model.sourceName = text(cover.displayName);
            model.sourceWidth = decoded.sourceWidth;
            model.sourceHeight = decoded.sourceHeight;
            model.image = decoded.image;
            const auto crop = current->cover->crop.value_or(sp::largestCoverCrop(decoded.sourceWidth, decoded.sourceHeight));
            model.crop = { crop.x, crop.y, crop.width, crop.height };
            model.packName = text(current->name);
            model.author = text(current->author);
            crop_ = model;
            if (callbacks_.modal)
                callbacks_.modal(SoundpackModal::Crop);
        });
}

void SoundpackController::handle(const ui::CoverCropEvent& event)
{
    const auto open = crop_.has_value();
    crop_.reset();
    if (open && callbacks_.modal)
        callbacks_.modal(SoundpackModal::None);
    if (event.action == ui::CoverCropAction::Cancel)
        return notify();

    const auto id = utf8(event.packId);
    const auto* draft = findDraft(id);
    if (draft == nullptr || !draft->cover || text(draft->cover->digest) != event.sourceRevision)
    {
        message("The cover image changed while the crop editor was open. Select Crop again.");
        return notify();
    }
    const auto crop = sp::CoverCrop { event.crop.x, event.crop.y, event.crop.width, event.crop.height };
    const auto source = utf8(event.sourceRevision);
    editDraft(id, [crop, source](sp::PackDraft& next)
    {
        // The worker checks the source again, because an image change can wait in the queue.
        if (!next.cover || next.cover->digest != source)
            return false;
        next.cover->crop = crop;
        return true;
    });
    notify();
}

const sp::PackResult* SoundpackController::problemsFor(const sp::WorkspaceId& id) const
{
    if (!preview_ || !previewCurrent())
        return nullptr;
    for (const auto& problem : preview_->problems)
        if (problem.workspaceId == id)
            return &problem;
    return nullptr;
}

bool SoundpackController::activePlanCurrent() const
{
    if (!activePlan_)
        return false;
    const auto* draft = findDraft(activePlan_->workspaceId);
    return active_ == activePlan_->workspaceId && draft != nullptr
        && draft->draftRevision == activePlan_->revision;
}

const sp::PackResult* SoundpackController::activePlanProblem() const
{
    if (!activePlanCurrent() || !activePlan_->problem)
        return nullptr;
    return &*activePlan_->problem;
}

bool SoundpackController::previewCurrent() const
{
    if (!preview_ || preview_->revisions.size() != checked_.size())
        return false;
    return std::all_of(preview_->revisions.begin(), preview_->revisions.end(), [this](const auto& revision)
    {
        const auto* draft = findDraft(revision.first);
        return checked_.count(revision.first) != 0 && draft != nullptr && draft->draftRevision == revision.second;
    });
}

void SoundpackController::requestPreview(const std::vector<sp::WorkspaceId>& ids)
{
    if (installing_)
        return message("Solstice is installing packs. Wait for the job to end.");

    Preview request;
    request.id = ++previewSerial_;
    std::vector<sp::WorkspaceId> known;
    for (const auto& id : ids)
        if (findDraft(id) != nullptr)
            known.push_back(id);
    if (known.empty())
        return;

    workspaceJob(
        [request, ids = std::move(known), paths = paths_, previews = previews_](WorkerState& state)
        {
            auto preview = request;
            auto* store = state.open();
            if (store == nullptr)
            {
                for (const auto& id : ids)
                    preview.problems.push_back({ id, 0, sp::PackStatus::InvalidInput,
                                                 { { "workspace", state.error, {}, {} } } });
                return preview;
            }

            // The worker pins its newest revision. An edit that waited in the queue before this job is
            // part of the preview, and its result reaches the message thread before the preview does.
            std::vector<sp::PinnedDraft> pinned;
            for (const auto& id : ids)
            {
                const auto current = state.drafts.find(id);
                const auto revision = current == state.drafts.end() ? 0 : current->second.draftRevision;
                preview.revisions.emplace_back(id, revision);
                auto pin = current == state.drafts.end()
                    ? sp::WorkspaceResult<sp::PinnedDraft> { sp::WorkspaceError::NotFound,
                                                             "The pack is no longer in the workspace.", {} }
                    : store->pin(id, revision);
                if (pin.ok())
                    pinned.push_back(std::move(pin.value));
                else
                    preview.problems.push_back({ id, revision, sp::PackStatus::PreviewChanged,
                                                 { { "pin", pin.message, {}, {} } } });
            }
            if (!preview.problems.empty())
                return preview;

            auto plan = sp::planPackageBatch(pinned, paths.installRoot, paths.holdingRoot);
            preview.problems = plan.results;
            if (!preview.problems.empty())
                return preview;

            for (const auto& frozen : plan.snapshot.plans)
            {
                PlannedRow row;
                row.workspaceId = frozen.workspaceId;
                row.revision = frozen.revision;
                row.installPath = (paths.installRoot.filename() / frozen.relativeTargetPath).u8string();
                const auto installed = sp::inspectInstalledPack(paths.installRoot / frozen.relativeTargetPath);
                row.installedVersion = installed.version;
                if (frozen.expectedTargetIdentity)
                {
                    row.action = ui::PlannedAction::Replace;
                    row.identity = *frozen.expectedTargetIdentity;
                    if (frozen.plannedBackupPath)
                        row.backupPath = (paths.holdingRoot / "backups" / *frozen.plannedBackupPath).u8string();
                }
                else if (installed.exists)
                {
                    row.action = ui::PlannedAction::Skip;
                }
                preview.rows.push_back(std::move(row));
            }
            previews->put(preview.id, std::move(plan.snapshot));
            return preview;
        },
        [this](Preview preview) { applyPreview(std::move(preview)); });
}

void SoundpackController::releasePreview(int id)
{
    workspaceWorker_.post([previews = previews_, id] { previews->take(id); });
}

void SoundpackController::applyPreview(Preview preview)
{
    // A newer Install Selected replaced this preview. Its pins go back on the worker.
    if (preview.id != previewSerial_)
    {
        releasePreview(preview.id);
        return;
    }
    preview_ = preview;
    if (!preview.problems.empty())
    {
        releasePreview(preview.id);
        // A preview that no longer matches the library shows no validation rows. The user still sees why.
        if (!previewCurrent() && !preview.problems.front().details.empty())
            message(preview.problems.front().details.front().message);
        notify();
        return;
    }

    ui::InstallConfirmationModel model;
    model.id = "install.confirm";
    model.previewId = juce::String(preview.id);
    model.target = pathText(paths_.installRoot);
    for (const auto& row : preview.rows)
    {
        const auto* draft = findDraft(row.workspaceId);
        ui::PlannedPack pack;
        pack.packId = text(row.workspaceId);
        pack.revision = row.revision;
        if (draft != nullptr)
        {
            pack.name = text(draft->name);
            pack.manifestId = text(draft->manifestId);
            pack.version = text(draft->version);
            for (const auto& entry : draft->presets)
                if (entry.selected)
                    ++(entry.type == sp::PresetType::Mpe ? pack.mpeCount : pack.standardCount);
        }
        if (const auto cover = covers_.find(row.workspaceId); cover != covers_.end())
            pack.coverArt = cover->second.image;
        pack.action = row.action;
        pack.installPath = text(row.installPath);
        pack.installedVersion = text(row.installedVersion);
        pack.backupPath = text(row.backupPath);
        model.packs.push_back(std::move(pack));
    }
    model.validation.id = "install.confirm.validation";
    model.validation.tone = ui::StatusTone::Success;
    model.validation.text = juce::String(preview.rows.size()) + (preview.rows.size() == 1 ? " pack is valid" : " packs are valid");
    model.validation.statusText = "OK";
    confirmation_ = std::move(model);
    if (callbacks_.modal)
        callbacks_.modal(SoundpackModal::Confirmation);
    notify();
}

void SoundpackController::handle(const ui::ConfirmationEvent& event)
{
    if (!confirmation_ || !preview_ || event.previewId != confirmation_->previewId)
        return;

    switch (event.action)
    {
        case ui::ConfirmationAction::Approve:
            for (auto& pack : confirmation_->packs)
                if (pack.packId == event.packId)
                    pack.approved = event.approved;
            if (callbacks_.modal)
                callbacks_.modal(SoundpackModal::Confirmation);
            return;
        case ui::ConfirmationAction::Cancel:
            confirmation_.reset();
            releasePreview(preview_->id);
            if (callbacks_.modal)
                callbacks_.modal(SoundpackModal::None);
            notify();
            return;
        case ui::ConfirmationAction::Install:
            break;
    }

    const auto preview = *preview_;
    confirmation_.reset();
    if (callbacks_.modal)
        callbacks_.modal(SoundpackModal::None);

    const auto unchanged = std::all_of(preview.rows.begin(), preview.rows.end(), [this](const PlannedRow& row)
    {
        const auto* draft = findDraft(row.workspaceId);
        return draft != nullptr && draft->draftRevision == row.revision;
    });
    if (!unchanged)
    {
        // A pack changed after the preview. The user must approve the plan of the new revision.
        releasePreview(preview.id);
        std::vector<sp::WorkspaceId> ids;
        for (const auto& entry : packs_)
            if (checked_.count(entry.workspaceId) != 0)
                ids.push_back(entry.workspaceId);
        requestPreview(ids);
        return;
    }
    startInstall(preview, event.approvedPackIds);
    notify();
}

void SoundpackController::setProgress(const sp::WorkspaceId& id, ui::PackInstallState state, double progress)
{
    for (auto& row : progress_)
        if (row.packId == text(id))
        {
            row.state = state;
            row.progress = progress;
        }
    notify();
}

void SoundpackController::startInstall(const Preview& preview, const juce::StringArray& approved)
{
    installing_ = true;
    jobPacks_.clear();
    progress_.clear();
    std::vector<sp::ReplacementApproval> approvals;
    for (const auto& row : preview.rows)
    {
        jobPacks_.insert(row.workspaceId);
        progress_.push_back({ text(row.workspaceId), packName(row.workspaceId, nullptr),
                              ui::PackInstallState::Waiting, 0.0, {} });
        if (row.action == ui::PlannedAction::Replace)
            approvals.push_back({ row.workspaceId, row.revision, row.identity,
                                  approved.contains(text(row.workspaceId)) });
    }

    ++pendingJobs_;
    installWorker_.post([this, id = preview.id, approvals, paths = paths_, previews = previews_,
                         hook = options_.jobHook, fault = options_.installFault]
    {
        auto snapshot = previews->take(id);
        if (!snapshot)
        {
            dispatch([this]
            {
                --pendingJobs_;
                installing_ = false;
                jobPacks_.clear();
                progress_.clear();
                activePlan_.reset();
                requestActivePlan();
                message("The package preview is no longer available. Select Install Selected again.");
                notify();
            });
            return;
        }
        snapshot->replacementApprovals = approvals;
        if (hook)
            hook(InstallJobPoint::SnapshotReady, *snapshot);

        const auto changed = sp::validateInstallSnapshot(*snapshot, paths.installRoot, paths.holdingRoot);
        for (const auto& plan : snapshot->plans)
        {
            const auto workspaceId = plan.workspaceId;
            const auto stale = std::find_if(changed.begin(), changed.end(), [&workspaceId](const sp::PackResult& result)
            {
                return result.workspaceId == workspaceId;
            });
            sp::PackResult result;
            if (stale != changed.end())
                result = *stale;
            else
            {
                dispatch([this, workspaceId] { setProgress(workspaceId, ui::PackInstallState::Staging, 0.25); });
                // One plan for each call gives a progress row for each pack. Each pack has its own journal.
                sp::InstallSnapshot single;
                single.plans = { plan };
                single.replacementApprovals = snapshot->replacementApprovals;
                const auto results = sp::installSoundpacks(paths, single, [this, workspaceId, fault](sp::InstallFault point)
                {
                    if (point == sp::InstallFault::BeforeBackupMove)
                        dispatch([this, workspaceId] { setProgress(workspaceId, ui::PackInstallState::BackingUp, 0.5); });
                    else if (point == sp::InstallFault::BeforePublishMove)
                        dispatch([this, workspaceId] { setProgress(workspaceId, ui::PackInstallState::Installing, 0.75); });
                    else if (point == sp::InstallFault::BeforeRestoreMove)
                        dispatch([this, workspaceId] { setProgress(workspaceId, ui::PackInstallState::RollingBack, 0.75); });
                    return fault && fault(point);
                });
                if (results.empty())
                    result = { workspaceId, plan.revision, sp::PackStatus::StageError,
                               { { "install", "The installer returned no result.", {}, {} } } };
                else
                    result = results.front();
            }
            dispatch([this, result] { applyInstallResult(result); notify(); });
        }

        if (hook)
            hook(InstallJobPoint::BeforeRelease, *snapshot);
        // The pins end here, on the install worker. A deleted draft folder goes away with its last pin.
        snapshot.reset();
        dispatch([this]
        {
            --pendingJobs_;
            installing_ = false;
            jobPacks_.clear();
            activePlan_.reset();
            requestActivePlan();
            notify();
            if (std::exchange(packsInstalled_, false) && callbacks_.installed)
                callbacks_.installed();
        });
    });
}

void SoundpackController::applyInstallResult(const sp::PackResult& result)
{
    if (result.status == sp::PackStatus::Installed)
        packsInstalled_ = true;
    for (auto& row : progress_)
        if (row.packId == text(result.workspaceId))
        {
            row.state = installState(result.status);
            row.progress = 1.0;
            row.detail = resultText(result);
        }
    sessionResults_[result.workspaceId] = result;
    workspaceJob(
        [result](WorkerState& state)
        {
            auto* store = state.open();
            return store == nullptr ? state.unavailable() : state.remember(store->recordInstallResult(result));
        },
        [this](sp::WorkspaceResult<sp::PackDraft> recorded)
        {
            // A draft that the user deleted keeps no result. The progress row still shows it.
            if (recorded.ok())
                applyDraft(recorded.value);
            notify();
        });
}

juce::String SoundpackController::packName(const sp::WorkspaceId& id, const sp::PackResult* result) const
{
    if (const auto* draft = findDraft(id))
        return text(draft->name);
    if (result != nullptr)
        for (const auto& detail : result->details)
            if (!detail.path.empty())
                return pathText(detail.path.filename());
    return "Deleted pack";
}

ui::PackStatus SoundpackController::packStatus(const sp::DraftLoadEntry& entry) const
{
    if (!entry.draft)
        return ui::PackStatus::Invalid;
    const auto& draft = *entry.draft;
    if (installing_ && jobPacks_.count(draft.workspaceId) != 0)
        return ui::PackStatus::Installing;
    if (problemsFor(draft.workspaceId) != nullptr)
        return ui::PackStatus::Invalid;

    const sp::PackResult* result = nullptr;
    if (const auto session = sessionResults_.find(draft.workspaceId); session != sessionResults_.end())
        result = &session->second;
    else if (draft.lastInstallResult)
        result = &*draft.lastInstallResult;
    // A result belongs to the revision that the job installed. A newer edit is a draft again.
    if (result != nullptr && result->revision == draft.draftRevision)
    {
        if (result->status == sp::PackStatus::Installed)
            return ui::PackStatus::Installed;
        if (result->status != sp::PackStatus::Skipped)
            return ui::PackStatus::Failed;
    }
    if (previewCurrent())
        return ui::PackStatus::Valid;
    return ui::PackStatus::Draft;
}

ui::InstallPageModel SoundpackController::pageModel() const
{
    ui::InstallPageModel model;
    model.library.id = "install.library";
    model.library.activePackId = text(active_);
    model.library.enabled = workspaceError_.empty();
    for (const auto& entry : packs_)
    {
        ui::PackItem item;
        item.id = text(entry.workspaceId);
        item.name = entry.draft ? text(entry.draft->name) : juce::String("Unreadable pack");
        if (entry.draft)
            for (const auto& preset : entry.draft->presets)
                if (preset.selected)
                    ++(preset.type == sp::PresetType::Mpe ? item.mpeCount : item.standardCount);
        item.status = packStatus(entry);
        item.checked = checked_.count(entry.workspaceId) != 0;
        model.library.packs.push_back(std::move(item));
    }

    model.details.id = "install.details";
    model.presets.id = "install.presets";
    model.presets.searchText = search_;
    model.target.id = "install.target";
    model.target.destination = pathText(paths_.installRoot);
    model.target.destinationError = text(targetError_);
    model.target.selectedPackIds = ui::checkedPackIds(model.library);
    model.target.installing = installing_;
    model.target.progress = progress_;
    model.target.patchBadges = patchBadges_;
    model.target.roliFolder = paths_.installRoot.empty() ? juce::String() : pathText(paths_.installRoot.parent_path());

    const auto active = std::find_if(packs_.begin(), packs_.end(),
                                     [this](const auto& entry) { return entry.workspaceId == active_; });
    if (active != packs_.end() && !active->draft)
    {
        model.details.packId = text(active->workspaceId);
        model.details.name = "Unreadable pack";
        model.details.nameError = text(active->message);
        model.details.enabled = false;
    }
    else if (active != packs_.end())
    {
        const auto& draft = *active->draft;
        model.details.packId = text(draft.workspaceId);
        model.details.draftRevision = draft.draftRevision;
        model.details.name = text(draft.name);
        model.details.manifestId = text(draft.manifestId);
        model.details.version = text(draft.version);
        model.details.author = text(draft.author);
        model.details.description = text(draft.description);
        model.details.canSave = draft.draftRevision != draft.savedRevision || pendingEdits_.count(draft.workspaceId) != 0;
        if (const auto cover = covers_.find(draft.workspaceId); cover != covers_.end())
        {
            model.details.coverArt = cover->second.image;
            model.details.coverArtDetail = cover->second.detail;
        }
        const auto* problems = problemsFor(draft.workspaceId);
        if (problems == nullptr)
            problems = activePlanProblem();
        if (problems != nullptr)
            for (const auto& detail : problems->details)
            {
                const auto field = text(detail.field);
                if (field.endsWith(":name") && model.details.nameError.isEmpty())
                    model.details.nameError = text(detail.message);
                else if (field.endsWith(":manifestId") && model.details.manifestIdError.isEmpty())
                    model.details.manifestIdError = text(detail.message);
                else if (field.endsWith(":version") && model.details.versionError.isEmpty())
                    model.details.versionError = text(detail.message);
            }

        model.presets.packId = text(draft.workspaceId);
        std::set<std::string> uuids;
        for (const auto& entry : draft.presets)
        {
            uuids.insert(entry.uuid);
            ui::PresetItem item { text(entry.entryId), text(entry.displayName), text(entry.uuid),
                                  uiType(entry.type), entry.selected };
            model.presets.presets.push_back(item);
        }
        // A My presets file with a copy in the pack shows once, as the copy.
        for (const auto& file : myPresets_)
            if (uuids.count(file.uuid) == 0)
                model.presets.presets.push_back({ fileRowPrefix + pathText(file.file), text(file.name),
                                                  text(file.uuid), uiType(file.type), false });

        model.target.policy = draft.collisionPolicy == sp::CollisionPolicy::Skip ? ui::CollisionPolicy::Skip
                                                                                 : ui::CollisionPolicy::BackUpAndReplace;
        if (activePlanCurrent() && !activePlan_->problem)
            model.target.preview = packagePreviewNodes(activePlan_->relativeTargetPath, activePlan_->files);
    }

    if (const auto* problem = activePlanProblem(); problem && problemsFor(active_) == nullptr)
    {
        int index = 0;
        for (const auto& detail : problem->details)
            model.target.previewValidation.push_back(
                { "install.validation.preview." + juce::String(index++), ui::StatusTone::Error,
                  text(detail.message), pathText(detail.path), "Error" });
    }

    if (previewCurrent())
    {
        if (preview_->problems.empty())
            model.target.validation.push_back({ "install.validation.batch", ui::StatusTone::Success,
                                                "Selected packs are valid", {}, "OK" });
        int index = 0;
        for (const auto& problem : preview_->problems)
            for (const auto& detail : problem.details)
                model.target.validation.push_back({ "install.validation." + juce::String(index++),
                                                    ui::StatusTone::Error, text(detail.message),
                                                    pathText(detail.path), "Error" });
    }
    return model;
}
} // namespace solstice::app
