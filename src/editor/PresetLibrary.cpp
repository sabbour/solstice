#include "PresetLibrary.h"

#include "SoundpackTiles.h"
#include "Win.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace solstice::editor
{
namespace
{

constexpr std::uintmax_t maxPresetSize = 1024 * 1024;

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

std::string pathId(const std::filesystem::path& path)
{
    return path.lexically_normal().u8string();
}

bool equalPath(const std::string& left, const std::string& right)
{
    if (left.size() != right.size())
        return false;
    return std::equal(left.begin(), left.end(), right.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a))
                              == std::tolower(static_cast<unsigned char>(b));
                      });
}

std::string extension(const std::filesystem::path& path)
{
    return lower(path.extension().u8string());
}

std::vector<std::string> splitTags(const std::string& tags)
{
    std::vector<std::string> values;
    std::size_t start = 0;
    while (start <= tags.size())
    {
        auto end = tags.find(',', start);
        if (end == std::string::npos)
            end = tags.size();
        auto value = tags.substr(start, end - start);
        const auto first = value.find_first_not_of(" \t");
        const auto last = value.find_last_not_of(" \t");
        if (first != std::string::npos)
            values.push_back(value.substr(first, last - first + 1));
        if (end == tags.size())
            break;
        start = end + 1;
    }
    return values;
}

std::string relativeCollection(
    const std::filesystem::path& root, const std::filesystem::path& file,
    const ui::PresetLocation location)
{
    const auto relative = file.lexically_relative(root);
    if (relative.empty() || relative.begin() == relative.end())
        return {};
    const auto parent = relative.parent_path();
    if (parent.empty() || parent == ".")
        return {};
    if (location == ui::PresetLocation::Factory)
        return relative.begin()->u8string();
    return parent.u8string();
}

std::int64_t timeTicks(const std::filesystem::file_time_type& time)
{
    const auto fileNow = std::filesystem::file_time_type::clock::now();
    const auto systemNow = std::chrono::system_clock::now();
    const auto systemTime = systemNow - (fileNow - time);
    return std::chrono::duration_cast<std::chrono::seconds>(
        systemTime.time_since_epoch()).count();
}

std::string displayDate(const std::filesystem::file_time_type& fileTime)
{
    using namespace std::chrono;
    const auto converted = system_clock::now()
        - (std::filesystem::file_time_type::clock::now() - fileTime);
    const auto systemTime = system_clock::to_time_t(converted);
    std::tm local {};
    if (localtime_s(&local, &systemTime) != 0)
        return {};
    char text[32] {};
    if (std::strftime(text, sizeof(text), "%d %b %Y", &local) == 0)
        return {};
    for (char& character : text)
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    return text;
}

ui::LibraryRootStatus scanRoot(
    const std::filesystem::path& requested,
    ui::PresetLocation location,
    LibraryScan& result,
    const std::string& errorPrefix,
    const std::atomic<bool>& cancel)
{
    ui::LibraryRootStatus root;
    root.location = location;
    if (cancel.load(std::memory_order_relaxed))
        return root;
    if (requested.empty())
    {
        root.state = ui::LibraryRootState::Missing;
        root.error = "The preset folder is missing.";
        return root;
    }
    root.path = pathId(std::filesystem::absolute(requested));

    std::error_code error;
    const bool exists = std::filesystem::exists(requested, error);
    if (error)
    {
        root.state = ui::LibraryRootState::Unreadable;
        root.error = errorPrefix + error.message();
        return root;
    }
    if (!exists)
    {
        root.state = ui::LibraryRootState::Missing;
        root.error = "The preset folder is missing.";
        return root;
    }
    if (!std::filesystem::is_directory(requested, error) || error)
    {
        root.state = ui::LibraryRootState::Unreadable;
        root.error = "The preset folder is unreadable.";
        return root;
    }

    const auto resolved = win::resolveFinalPath(std::filesystem::absolute(requested));
    if (!resolved.status.ok)
    {
        root.state = ui::LibraryRootState::Unreadable;
        root.error = resolved.status.message;
        return root;
    }
    root.path = pathId(resolved.path);
    root.state = ui::LibraryRootState::Ready;

    const auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator item(resolved.path, options, error), end;
    if (error)
    {
        root.error = "The preset folder could not be read completely.";
        root.state = ui::LibraryRootState::Unreadable;
        return root;
    }
    for (; item != end; item.increment(error))
    {
        if (cancel.load(std::memory_order_relaxed))
            return root;
        if (error)
        {
            root.error = "The preset folder could not be read completely.";
            error.clear();
            continue;
        }

        std::error_code fileError;
        if (!item->is_regular_file(fileError) || fileError
            || extension(item->path()) != ".equatorpreset")
            continue;

        ++root.fileCount;
        ui::PresetRowModel row;
        row.id = pathId(item->path());
        row.name = item->path().stem().u8string();
        row.location = location;
        row.collection = relativeCollection(resolved.path, item->path(), location);

        std::int64_t ticks = 0;
        const auto modified = item->last_write_time(fileError);
        if (!fileError)
        {
            row.lastModified = displayDate(modified);
            ticks = timeTicks(modified);
        }

        const auto size = item->file_size(fileError);
        if (fileError)
            row.error = "The preset file did not open.";
        else if (size == 0)
            row.error = "The preset file is empty.";
        else if (size > maxPresetSize)
            row.error = "The preset file is larger than 1 MB.";
        else
        {
            std::ifstream input(item->path(), std::ios::binary);
            if (!input)
                row.error = "The preset file did not open.";
            else
            {
                std::string bytes {
                    std::istreambuf_iterator<char>(input),
                    std::istreambuf_iterator<char>()
                };
                if (input.bad())
                    row.error = "The preset file did not read.";
                else
                {
                    if (cancel.load(std::memory_order_relaxed))
                        return root;
                    const auto parsed = preset::parse(std::move(bytes));
                    row.version = parsed.document->version().value;
                    row.uuid = parsed.document->uuid().value;
                    row.tags = splitTags(parsed.document->tags().value);
                    if (const auto type = preset::rootPresetType(*parsed.document))
                        row.type = *type == preset::PresetType::Mpe
                            ? ui::PresetKind::Mpe
                            : ui::PresetKind::Standard;

                    const auto access = presetAccess(*parsed.document);
                    switch (access)
                    {
                        case PresetAccess::Editable: row.access = ui::PresetAccess::Editable; break;
                        case PresetAccess::PlayOnly: row.access = ui::PresetAccess::PlayOnly; break;
                        case PresetAccess::Unreadable: row.access = ui::PresetAccess::Unreadable; break;
                    }
                    if (access == PresetAccess::Unreadable)
                    {
                        if (row.version.empty() || row.uuid.empty())
                            row.error = "The file is not an Equator2 preset.";
                        else if (row.version == "2.0.11" && !parsed.diagnostics().empty())
                            row.error = parsed.diagnostics().front().message;
                        else
                            row.error = "The preset structure is damaged.";
                    }
                }
            }
        }

        if (!row.error.empty() && row.access != ui::PresetAccess::Unreadable)
            row.access = ui::PresetAccess::Unreadable;
        result.rows.push_back(std::move(row));
        result.modifiedTicks.push_back(ticks);
    }
    return root;
}

int naturalCompare(std::string_view left, std::string_view right)
{
    std::size_t leftAt = 0;
    std::size_t rightAt = 0;
    while (leftAt < left.size() && rightAt < right.size())
    {
        const auto leftDigit = std::isdigit(static_cast<unsigned char>(left[leftAt])) != 0;
        const auto rightDigit = std::isdigit(static_cast<unsigned char>(right[rightAt])) != 0;
        if (leftDigit && rightDigit)
        {
            auto leftEnd = leftAt;
            auto rightEnd = rightAt;
            while (leftEnd < left.size() && std::isdigit(static_cast<unsigned char>(left[leftEnd])))
                ++leftEnd;
            while (rightEnd < right.size() && std::isdigit(static_cast<unsigned char>(right[rightEnd])))
                ++rightEnd;
            auto leftNumberAt = leftAt;
            auto rightNumberAt = rightAt;
            while (leftNumberAt + 1 < leftEnd && left[leftNumberAt] == '0')
                ++leftNumberAt;
            while (rightNumberAt + 1 < rightEnd && right[rightNumberAt] == '0')
                ++rightNumberAt;
            const auto leftLength = leftEnd - leftNumberAt;
            const auto rightLength = rightEnd - rightNumberAt;
            if (leftLength != rightLength)
                return leftLength < rightLength ? -1 : 1;
            const auto leftNumber = left.substr(leftNumberAt, leftLength);
            const auto rightNumber = right.substr(rightNumberAt, rightLength);
            const auto numberOrder = leftNumber.compare(rightNumber);
            if (numberOrder != 0)
                return numberOrder;
            leftAt = leftEnd;
            rightAt = rightEnd;
            continue;
        }
        const auto leftChar = std::tolower(static_cast<unsigned char>(left[leftAt]));
        const auto rightChar = std::tolower(static_cast<unsigned char>(right[rightAt]));
        if (leftChar != rightChar)
            return leftChar < rightChar ? -1 : 1;
        ++leftAt;
        ++rightAt;
    }
    if (leftAt == left.size() && rightAt == right.size())
        return 0;
    return leftAt == left.size() ? -1 : 1;
}

template<class Range, class Value, class Equal>
bool anyEqual(const Range& values, const Value& value, Equal equal)
{
    return std::any_of(values.begin(), values.end(),
                       [&](const auto& candidate) { return equal(candidate, value); });
}

bool containsTag(const ui::PresetRowModel& row, const std::string& tag)
{
    return anyEqual(row.tags, tag, [](const std::string& left, const std::string& right) {
        return lower(left) == lower(right);
    });
}

bool tagGroupMatches(const ui::PresetRowModel& row, const std::vector<std::string>& group)
{
    return group.empty() || std::any_of(group.begin(), group.end(),
        [&row](const std::string& tag) { return containsTag(row, tag); });
}

bool hasName(const std::vector<std::string>& names, const std::string& name)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

// A Factory tile selects its Factory collection by folder name. A Soundpack
// tile selects rows by preset UUID only, so a row with the pack name and a
// different UUID does not match. uuids must be sorted and lowercase.
bool inPacks(const ui::PresetRowModel& row, const std::vector<std::string>& names,
             const std::vector<std::string>& uuids)
{
    if (row.location == ui::PresetLocation::Factory && !row.collection.empty()
        && hasName(names, row.collection))
        return true;
    return !row.uuid.empty() && std::binary_search(uuids.begin(), uuids.end(), lower(row.uuid));
}

std::vector<std::string> packUuids(const std::vector<ui::PackTileModel>& soundpacks,
                                   const std::vector<std::string>& names)
{
    std::vector<std::string> uuids;
    for (const auto& pack : soundpacks)
        if (hasName(names, pack.name))
            uuids.insert(uuids.end(), pack.presetUuids.begin(), pack.presetUuids.end());
    std::sort(uuids.begin(), uuids.end());
    uuids.erase(std::unique(uuids.begin(), uuids.end()), uuids.end());
    return uuids;
}

bool matches(const ui::PresetRowModel& row, const ui::PresetQuery& query,
             const std::vector<std::string>& uuids)
{
    if (query.favoritesOnly && !row.favorite)
        return false;
    if (!query.search.empty()
        && lower(row.name).find(lower(query.search)) == std::string::npos)
        return false;
    if (!query.types.empty()
        && (!row.type || std::find(query.types.begin(), query.types.end(), *row.type)
                         == query.types.end()))
        return false;
    if (!query.engines.empty()
        && std::find(query.engines.begin(), query.engines.end(), ui::PresetEngine::Equator2)
           == query.engines.end())
        return false;
    if (!query.locations.empty()
        && std::find(query.locations.begin(), query.locations.end(), row.location)
           == query.locations.end())
        return false;
    if (!query.collections.empty() && !inPacks(row, query.collections, uuids))
        return false;
    return tagGroupMatches(row, query.tags)
        && tagGroupMatches(row, query.sources)
        && tagGroupMatches(row, query.instruments)
        && tagGroupMatches(row, query.articulations)
        && tagGroupMatches(row, query.timbres);
}

LibraryMessageDispatch defaultDispatch()
{
    return [](std::function<void()> callback) {
        juce::MessageManager::callAsync(std::move(callback));
    };
}

} // namespace

LibraryScan scanLibrary(const std::filesystem::path& factoryPresets,
                        const std::filesystem::path& myPresets)
{
    const std::atomic<bool> cancel { false };
    return scanLibrary(factoryPresets, myPresets, cancel);
}

LibraryScan scanLibrary(const std::filesystem::path& factoryPresets,
                        const std::filesystem::path& myPresets,
                        const std::atomic<bool>& cancel)
{
    const auto started = std::chrono::steady_clock::now();
    LibraryScan result;
    result.status.roots.push_back(
        scanRoot(factoryPresets, ui::PresetLocation::Factory, result,
                 "The Factory Library could not be read: ", cancel));
    if (cancel.load(std::memory_order_relaxed))
        return result;
    result.status.roots.push_back(
        scanRoot(myPresets, ui::PresetLocation::User, result,
                 "My presets could not be read: ", cancel));
    result.status.fileCount = result.rows.size();
    result.status.unreadableCount = static_cast<std::size_t>(std::count_if(
        result.rows.begin(), result.rows.end(),
        [](const ui::PresetRowModel& row) {
            return row.access == ui::PresetAccess::Unreadable;
        }));
    result.status.readableCount =
        result.status.fileCount - result.status.unreadableCount;
    result.durationMilliseconds =
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count());
    return result;
}

PresetLibrary::PresetLibrary(PresetLibraryOptions options)
    : dispatch_(options.dispatch ? std::move(options.dispatch) : defaultDispatch()),
      scan_(options.scan
            ? std::move(options.scan)
            : [](const auto& factory, const auto& user, const auto& cancel) {
                  return scanLibrary(factory, user, cancel);
              }),
      changed_(std::move(options.changed)),
      worker_(),
      lifetime_(std::make_shared<bool>(true)),
      log_(options.log)
{
    worker_ = std::thread([this] { workerLoop(); });
}

PresetLibrary::~PresetLibrary()
{
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
        if (runningCancel_)
            runningCancel_->store(true, std::memory_order_relaxed);
        pending_.reset();
        lifetime_.reset();
        wake_.notify_all();
    }
    worker_.join();
}

void PresetLibrary::scan(
    const std::filesystem::path& factoryPresets,
    const std::filesystem::path& myPresets,
    const std::filesystem::path& soundpacks)
{
    factoryPresets_ = factoryPresets;
    myPresets_ = myPresets;
    soundpacks_ = soundpacks;
    refresh();
}

void PresetLibrary::refresh()
{
    if (factoryPresets_.empty() && myPresets_.empty())
        return;
    const auto generation = ++generation_;
    if (log_ != nullptr)
        log_->write("library_scan", {
            { "generation", std::to_string(generation) },
            { "outcome", "start" }
        });
    result_.status.scanning = true;
    if (changed_)
        changed_();
    {
        std::scoped_lock lock(mutex_);
        if (runningCancel_)
            runningCancel_->store(true, std::memory_order_relaxed);
        pending_ = Work {
            generation,
            factoryPresets_,
            myPresets_,
            soundpacks_,
            std::make_shared<std::atomic<bool>>(false)
        };
    }
    wake_.notify_one();
}

const LibraryScan& PresetLibrary::result() const
{
    return result_;
}

void PresetLibrary::setLoadedPath(const std::optional<std::filesystem::path>& path)
{
    loadedPath_ = path;
}

void PresetLibrary::setFavorites(std::vector<std::string> uuids)
{
    favorites_ = std::move(uuids);
    std::sort(favorites_.begin(), favorites_.end());
    favorites_.erase(std::unique(favorites_.begin(), favorites_.end()), favorites_.end());
    favoritesLoaded_ = true;
}

ui::PresetBrowserModel PresetLibrary::browserModel(ui::PresetQuery query) const
{
    ui::PresetBrowserModel model;
    model.rows = visibleRows(query);
    model.query = std::move(query);
    model.status = result_.status;
    model.packs.reserve(result_.rows.size() + result_.soundpacks.size());
    for (const auto& row : result_.rows)
    {
        if (row.location == ui::PresetLocation::Factory
            && !row.collection.empty()
            && std::none_of(model.packs.begin(), model.packs.end(),
                            [&row](const ui::PackTileModel& pack) { return pack.name == row.collection; }))
            model.packs.push_back({ row.collection, {}, false });
    }
    for (const auto& soundpack : result_.soundpacks)
    {
        const auto found = std::find_if(model.packs.begin(), model.packs.end(),
            [&soundpack](const ui::PackTileModel& pack) { return pack.name == soundpack.name; });
        if (found == model.packs.end())
            model.packs.push_back(soundpack);
        else
        {
            if (!found->art.isValid())
                found->art = soundpack.art;
            found->presetUuids = soundpack.presetUuids;
        }
    }
    for (auto& pack : model.packs)
    {
        const std::vector<std::string> names { pack.name };
        pack.libraryRows = static_cast<std::size_t>(std::count_if(result_.rows.begin(), result_.rows.end(),
            [&](const ui::PresetRowModel& row) { return inPacks(row, names, pack.presetUuids); }));
    }
    std::sort(model.packs.begin(), model.packs.end(),
              [](const ui::PackTileModel& left, const ui::PackTileModel& right) {
                  return naturalCompare(left.name, right.name) < 0;
              });
    if (loadedPath_)
        model.loadedId = rowId(*loadedPath_);
    return model;
}

std::vector<ui::PresetRowModel> PresetLibrary::visibleRows(
    const ui::PresetQuery& query) const
{
    std::vector<std::size_t> indices;
    indices.reserve(result_.rows.size());
    const auto uuids = packUuids(result_.soundpacks, query.collections);
    for (std::size_t index = 0; index < result_.rows.size(); ++index)
    {
        auto row = result_.rows[index];
        row.favorite = favoritesLoaded_
            ? std::binary_search(favorites_.begin(), favorites_.end(), row.uuid)
            : row.favorite;
        if (matches(row, query, uuids))
            indices.push_back(index);
    }

    if (query.sort == ui::PresetSort::Name)
    {
        std::stable_sort(indices.begin(), indices.end(),
            [this](std::size_t left, std::size_t right) {
                return naturalCompare(result_.rows[left].name, result_.rows[right].name) < 0;
            });
    }
    else
    {
        std::stable_sort(indices.begin(), indices.end(),
            [this](std::size_t left, std::size_t right) {
                const auto leftTime = left < result_.modifiedTicks.size()
                    ? result_.modifiedTicks[left] : 0;
                const auto rightTime = right < result_.modifiedTicks.size()
                    ? result_.modifiedTicks[right] : 0;
                if (leftTime != rightTime)
                    return leftTime > rightTime;
                return naturalCompare(result_.rows[left].name, result_.rows[right].name) < 0;
            });
    }

    std::vector<ui::PresetRowModel> rows;
    rows.reserve(indices.size());
    for (const auto index : indices)
    {
        rows.push_back(result_.rows[index]);
        rows.back().favorite = favoritesLoaded_
            ? std::binary_search(favorites_.begin(), favorites_.end(), rows.back().uuid)
            : rows.back().favorite;
    }
    return rows;
}

std::optional<std::string> PresetLibrary::adjacent(
    const std::optional<std::string>& id, const int step,
    const ui::PresetQuery& query) const
{
    const auto rows = visibleRows(query);
    std::vector<std::size_t> selectable;
    for (std::size_t index = 0; index < rows.size(); ++index)
        if (rows[index].access != ui::PresetAccess::Unreadable)
            selectable.push_back(index);
    if (selectable.empty())
        return std::nullopt;

    const auto found = id ? std::find_if(selectable.begin(), selectable.end(),
        [&rows, &id](std::size_t index) { return equalPath(rows[index].id, *id); })
                           : selectable.end();
    if (found == selectable.end())
        return rows[step < 0 ? selectable.back() : selectable.front()].id;

    const auto offset = std::distance(selectable.begin(), found);
    const auto next = offset + (step < 0 ? -1 : 1);
    if (next < 0 || next >= static_cast<std::ptrdiff_t>(selectable.size()))
        return std::nullopt;
    return rows[selectable[static_cast<std::size_t>(next)]].id;
}

std::optional<std::string> PresetLibrary::rowId(
    const std::filesystem::path& path) const
{
    const auto requested = pathId(path);
    for (const auto& row : result_.rows)
        if (equalPath(row.id, requested))
            return row.id;
    const auto resolved = win::resolveFinalPath(std::filesystem::absolute(path));
    if (!resolved.status.ok)
        return std::nullopt;
    const auto finalId = pathId(resolved.path);
    for (const auto& row : result_.rows)
        if (equalPath(row.id, finalId))
            return row.id;
    return std::nullopt;
}

void PresetLibrary::workerLoop()
{
    for (;;)
    {
        Work work;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || pending_; });
            if (stopping_)
                return;
            if (!pending_)
                continue;
            work = std::move(*pending_);
            pending_.reset();
            runningCancel_ = work.cancel;
        }

        LibraryScan scan;
        try
        {
            scan = scan_(work.factoryPresets, work.myPresets, *work.cancel);
            if (!work.soundpacks.empty())
                scan.soundpacks = discoverSoundpackTiles(work.soundpacks, *work.cancel);
        }
        catch (const std::exception& error)
        {
            if (!work.cancel->load(std::memory_order_relaxed))
            {
                scan.status.roots.push_back({
                    ui::PresetLocation::Factory, pathId(work.factoryPresets),
                    ui::LibraryRootState::Unreadable, error.what(), 0 });
                scan.status.roots.push_back({
                    ui::PresetLocation::User, pathId(work.myPresets),
                    ui::LibraryRootState::Unreadable, error.what(), 0 });
            }
        }

        bool cancelled = false;
        {
            std::scoped_lock lock(mutex_);
            cancelled = stopping_ || work.cancel->load(std::memory_order_relaxed);
            if (runningCancel_ == work.cancel)
                runningCancel_.reset();
        }
        if (cancelled)
        {
            if (log_ != nullptr)
                log_->write("library_scan", {
                    { "generation", std::to_string(work.generation) },
                    { "outcome", "canceled" }
                });
            continue;
        }

        std::weak_ptr<bool> lifetime;
        {
            std::scoped_lock lock(mutex_);
            lifetime = lifetime_;
        }
        if (log_ != nullptr)
        {
            std::size_t factory = 0;
            std::size_t user = 0;
            for (const auto& row : scan.rows)
                if (row.location == ui::PresetLocation::Factory)
                    ++factory;
                else if (row.location == ui::PresetLocation::User)
                    ++user;
            log_->write("library_scan", {
                { "generation", std::to_string(work.generation) },
                { "factory_count", std::to_string(factory) },
                { "user_count", std::to_string(user) },
                { "unreadable_count", std::to_string(scan.status.unreadableCount) },
                { "outcome", "finish" }
            });
        }
        dispatch_([this, generation = work.generation,
                   scan = std::move(scan), lifetime]() mutable {
            if (!lifetime.lock())
                return;
            applyScan(generation, std::move(scan));
        });
    }
}

void PresetLibrary::applyScan(const std::uint64_t generation, LibraryScan scan)
{
    if (generation != generation_)
        return;
    scan.status.scanning = false;
    result_ = std::move(scan);
    if (changed_)
        changed_();
}

} // namespace solstice::editor
