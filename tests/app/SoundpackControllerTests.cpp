#include "SoundpackController.h"

#include "DefaultCovers.h"
#include "Preset.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace
{
namespace app = solstice::app;
namespace sp = solstice::soundpacks;
namespace ui = solstice::ui;
using std::filesystem::path;

std::string readText(const path& file)
{
    std::ifstream input(file, std::ios::binary);
    REQUIRE(input.good());
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

void writeText(const path& file, const std::string& bytes)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(output.good());
}

// A copy of the init MPE fixture with a new root UUID and the requested type tag.
std::string presetBytes(const std::string& uuid, solstice::preset::PresetType type)
{
    auto parsed = solstice::preset::parse(readText(path(SOLSTICE_SOURCE_DIR) / "test-data" / "equator2-2.0.11"
                                                   / "init-mpe.equatorpreset"));
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    const auto typed = solstice::preset::planRootPresetType(*document, type);
    if (typed.valid())
    {
        auto applied = solstice::preset::apply(*document, typed.plan);
        REQUIRE(applied.valid());
        document = applied.document;
    }
    const auto renamed = solstice::preset::planRootUuid(*document, uuid);
    REQUIRE(renamed.valid());
    const auto applied = solstice::preset::apply(*document, renamed.plan);
    REQUIRE(applied.valid());
    return *applied.document->bytes();
}

void put(std::string& bytes, std::uint32_t value, int size)
{
    for (int index = 0; index < size; ++index)
        bytes.push_back(static_cast<char>((value >> (index * 8)) & 0xff));
}

std::string bmp(int width, int height)
{
    const int row = ((width * 3 + 3) / 4) * 4;
    std::string bytes = "BM";
    put(bytes, 54 + static_cast<std::uint32_t>(row * height), 4);
    put(bytes, 0, 4);
    put(bytes, 54, 4);
    put(bytes, 40, 4);
    put(bytes, static_cast<std::uint32_t>(width), 4);
    put(bytes, static_cast<std::uint32_t>(height), 4);
    put(bytes, 1, 2);
    put(bytes, 24, 2);
    put(bytes, 0, 4);
    put(bytes, static_cast<std::uint32_t>(row * height), 4);
    put(bytes, 2835, 4);
    put(bytes, 2835, 4);
    put(bytes, 0, 4);
    put(bytes, 0, 4);
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            bytes.push_back(static_cast<char>(40 + 20 * x));
            bytes.push_back(static_cast<char>(80 + 10 * y));
            bytes.push_back(static_cast<char>(120 + 15 * (x + y)));
        }
        bytes.append(static_cast<std::size_t>(row - width * 3), '\0');
    }
    return bytes;
}

std::map<std::string, std::string> tree(const path& directory)
{
    std::map<std::string, std::string> files;
    if (!std::filesystem::exists(directory))
        return files;
    for (const auto& item : std::filesystem::recursive_directory_iterator(directory))
        if (item.is_regular_file())
            files[std::filesystem::relative(item.path(), directory).generic_u8string()] = readText(item.path());
    return files;
}

std::vector<std::string> names(const path& directory)
{
    std::vector<std::string> result;
    if (std::filesystem::exists(directory))
        for (const auto& item : std::filesystem::directory_iterator(directory))
            result.push_back(item.path().filename().u8string());
    std::sort(result.begin(), result.end());
    return result;
}

bool sameDigest(std::string left, std::string right)
{
    const auto lower = [](std::string& value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    };
    lower(left);
    lower(right);
    return left == right;
}

// Results wait in this queue until the test thread runs them, as the JUCE message queue does.
struct ResultQueue
{
    std::mutex mutex;
    std::deque<std::function<void()>> items;

    void push(std::function<void()> item)
    {
        std::lock_guard<std::mutex> lock(mutex);
        items.push_back(std::move(item));
    }

    bool runFirst()
    {
        std::function<void()> item;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (items.empty())
                return false;
            item = std::move(items.front());
            items.pop_front();
        }
        item();
        return true;
    }

    bool runLast()
    {
        std::function<void()> item;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (items.empty())
                return false;
            item = std::move(items.back());
            items.pop_back();
        }
        item();
        return true;
    }

    std::size_t size()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return items.size();
    }
};

// A gate that an install job hook waits on until the test opens it.
struct Gate
{
    std::mutex mutex;
    std::condition_variable changed;
    bool reached { false };
    bool open { false };

    void wait()
    {
        std::unique_lock<std::mutex> lock(mutex);
        reached = true;
        changed.notify_all();
        changed.wait(lock, [this] { return open; });
    }

    bool wasReached()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return reached;
    }

    void release()
    {
        std::lock_guard<std::mutex> lock(mutex);
        open = true;
        changed.notify_all();
    }
};

struct Harness
{
    // A short folder keeps the staged paths below the Windows MAX_PATH limit.
    path directory = path(SOLSTICE_SOURCE_DIR) / "build" / "t" / solstice::preset::newPresetUuid().substr(0, 8);
    path workspace = directory / "workspace";
    path root = directory / "Public" / "ROLI" / "Soundpacks";
    path presets = directory / "My Presets";
    std::shared_ptr<ResultQueue> queue = std::make_shared<ResultQueue>();
    std::vector<app::SoundpackModal> modals;
    std::vector<app::ChooserRequest> choosers;
    std::vector<std::string> messages;
    int installedCalls = 0;
    std::optional<sp::InstallFault> stopAt;
    app::InstallJobHook jobHook;
    std::optional<std::uint32_t> coverSeed { 7 };
    sp::WorkspaceFaultHook storeFault;
    std::function<void()> activePlanStarted;
    std::function<std::string(const path&)> openFolder = [](const path&) { return std::string(); };
    std::unique_ptr<app::SoundpackController> controller;

    Harness()
    {
        std::filesystem::create_directories(root);
        std::filesystem::create_directories(presets);
    }

    ~Harness()
    {
        controller.reset();
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    void open()
    {
        app::SoundpackOptions options;
        options.openStore = [this] { return sp::DraftStore::open(workspace, [this](sp::WorkspaceFault point)
                                                                 { return storeFault && storeFault(point); }); };
        options.coverSeed = coverSeed;
        options.openFolder = [this](const path& folder) { return openFolder(folder); };
        options.dispatch = [queue = queue](std::function<void()> result) { queue->push(std::move(result)); };
        options.installFault = [this](sp::InstallFault point) { return stopAt && *stopAt == point; };
        options.jobHook = [this](app::InstallJobPoint point, const sp::InstallSnapshot& snapshot)
        {
            if (jobHook)
                jobHook(point, snapshot);
        };
        options.activePlanStarted = [this]
        {
            if (activePlanStarted)
                activePlanStarted();
        };
        app::SoundpackCallbacks callbacks;
        callbacks.changed = [] {};
        callbacks.choose = [this](const app::ChooserRequest& request) { choosers.push_back(request); };
        callbacks.modal = [this](app::SoundpackModal modal) { modals.push_back(modal); };
        callbacks.message = [this](const std::string& text) { messages.push_back(text); };
        callbacks.installed = [this] { ++installedCalls; };
        controller = std::make_unique<app::SoundpackController>(options, callbacks);
        controller->start(sp::installPaths(root), presets);
        settle();
    }

    void restart()
    {
        controller.reset();
        while (queue->runFirst())
        {
        }
        open();
    }

    template <typename Predicate>
    void pumpUntil(Predicate predicate)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!predicate())
        {
            if (!queue->runFirst())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            REQUIRE(std::chrono::steady_clock::now() < end);
        }
    }

    // Waits without running results, so the test can choose their order.
    template <typename Predicate>
    void waitUntil(Predicate predicate)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!predicate())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            REQUIRE(std::chrono::steady_clock::now() < end);
        }
    }

    void settle()
    {
        pumpUntil([this] { return controller->idle() && queue->size() == 0; });
    }

    ui::InstallPageModel model() const { return controller->pageModel(); }

    juce::String active() const { return model().library.activePackId; }

    sp::PackDraft draft(const juce::String& id) const
    {
        const auto entries = controller->drafts();
        const auto found = std::find_if(entries.begin(), entries.end(), [&id](const sp::DraftLoadEntry& entry)
        {
            return entry.workspaceId == id.toStdString() && entry.draft;
        });
        REQUIRE(found != entries.end());
        return *found->draft;
    }

    bool hasDraft(const juce::String& id) const
    {
        const auto entries = controller->drafts();
        return std::any_of(entries.begin(), entries.end(), [&id](const sp::DraftLoadEntry& entry)
        {
            return entry.workspaceId == id.toStdString();
        });
    }

    void act(const ui::InstallPageAction& action)
    {
        controller->handle(action);
        settle();
    }

    path writePreset(const std::string& name, solstice::preset::PresetType type = solstice::preset::PresetType::Mpe)
    {
        const auto file = presets / std::filesystem::u8path(name + ".equatorpreset");
        writeText(file, presetBytes(solstice::preset::newPresetUuid(), type));
        return file;
    }

    path writeImage(const std::string& name, int width = 8, int height = 5)
    {
        const auto file = directory / "images" / std::filesystem::u8path(name + ".bmp");
        writeText(file, bmp(width, height));
        return file;
    }

    // Makes a pack that passes validation: a name, a pack ID, one preset, and a cover.
    juce::String readyPack(const std::string& name, const std::string& manifestId)
    {
        act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
        const auto id = active();
        act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, juce::String(name), 0 });
        act(ui::PackDetailsEvent { ui::PackDetailsAction::SetManifestId, id, juce::String(manifestId), 0 });
        controller->presetFilesChosen({ app::ChooserKind::PresetFiles, id.toStdString() },
                                      { writePreset(name + " Lead") });
        controller->imageChosen({ app::ChooserKind::CoverImage, id.toStdString() }, writeImage(name));
        settle();
        return id;
    }

    void check(const juce::String& id, bool checked = true)
    {
        act(ui::LibraryEvent { ui::LibraryAction::Check, id, checked });
    }

    void installSelected()
    {
        const auto ids = model().target.selectedPackIds;
        act(ui::InstallTargetEvent { ui::InstallAction::InstallSelected, ui::CollisionPolicy::BackUpAndReplace, ids });
    }

    void confirm()
    {
        const auto& confirmation = controller->confirmationModel();
        REQUIRE(confirmation.has_value());
        juce::StringArray approved;
        for (const auto& pack : confirmation->packs)
            if (pack.action == ui::PlannedAction::Replace)
                approved.add(pack.packId);
        controller->handle(ui::ConfirmationEvent { ui::ConfirmationAction::Install, confirmation->previewId, {}, false,
                                                   approved });
    }

    ui::PackProgressItem progress(const juce::String& id) const
    {
        const auto current = model();
        const auto found = std::find_if(current.target.progress.begin(), current.target.progress.end(),
                                        [&id](const ui::PackProgressItem& item) { return item.packId == id; });
        REQUIRE(found != current.target.progress.end());
        return *found;
    }
};

std::vector<ui::PresetItem> fileRows(const ui::InstallPageModel& model)
{
    std::vector<ui::PresetItem> rows;
    for (const auto& item : model.presets.presets)
        if (item.id.startsWith("file:"))
            rows.push_back(item);
    return rows;
}

juce::String previewFolder(const std::vector<ui::PackageNode>& nodes, const juce::String& file)
{
    auto shown = std::find_if(nodes.begin(), nodes.end(), [&file](const ui::PackageNode& node)
    {
        return !node.folder && node.name == file;
    });
    while (shown != nodes.end() && shown != nodes.begin())
    {
        --shown;
        if (shown->folder && shown->depth == 1)
            return shown->name;
    }
    return {};
}
} // namespace

TEST_CASE("the active package preview uses the frozen plan paths")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Plan", "com.solstice.test.plan");
    const auto presetFile = juce::String("Solstice Test Plan Lead.equatorpreset");

    auto model = harness.model();
    CHECK(previewFolder(model.target.preview, presetFile) == "Equator2\\Presets\\MPE\\");
    CHECK(std::any_of(model.target.preview.begin(), model.target.preview.end(),
                      [](const ui::PackageNode& node) { return node.name == "Solstice Test Plan.jpg"; }));
    CHECK(std::any_of(model.target.preview.begin(), model.target.preview.end(),
                      [](const ui::PackageNode& node) {
                          return node.name == "Solstice Test Plan Thumbnail.jpg";
                      }));

    const auto entry = harness.draft(id).presets.front().entryId;
    harness.act(ui::PresetListEvent {
        ui::PresetAction::SetType, id, { juce::String(entry) }, false, ui::PresetType::Standard, {} });
    model = harness.model();
    CHECK(previewFolder(model.target.preview, presetFile) == "Equator2\\Presets\\Standard\\");
}

TEST_CASE("a stale active package plan result is dropped")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Stale", "com.solstice.test.stale");

    harness.controller->handle(
        ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Stale One", 0 });
    harness.waitUntil([&harness] { return harness.queue->size() == 1; });
    REQUIRE(harness.queue->runFirst());
    const auto firstRevision = harness.draft(id).draftRevision;
    harness.waitUntil([&harness] { return harness.queue->size() == 1; });

    harness.controller->handle(
        ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Stale Two", 0 });
    harness.waitUntil([&harness] { return harness.queue->size() == 2; });
    REQUIRE(harness.queue->runLast());
    CHECK(harness.draft(id).draftRevision > firstRevision);
    REQUIRE(harness.queue->runFirst());
    CHECK(harness.model().target.preview.empty());

    harness.settle();
    CHECK(harness.model().target.preview.front().name == "Solstice Test Stale Two\\");
}

TEST_CASE("an active package planning error shows in the preview")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Error", "com.solstice.test.error");

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SetManifestId, id, "invalid pack id", 0 });
    const auto model = harness.model();
    CHECK(model.target.preview.empty());
    REQUIRE_FALSE(model.target.previewValidation.empty());
    CHECK(model.target.previewValidation.front().tone == ui::StatusTone::Error);
    CHECK(model.target.previewValidation.front().text.isNotEmpty());
}

TEST_CASE("an active checked package planning error shows once")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Error", "com.solstice.test.error");

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SetManifestId, id, "invalid pack id", 0 });
    harness.check(id);
    harness.installSelected();

    const auto model = harness.model();
    const auto errors = [&model]
    {
        std::size_t count = 0;
        for (const auto& rows : { model.target.validation, model.target.previewValidation })
            for (const auto& row : rows)
                if (row.tone == ui::StatusTone::Error)
                    ++count;
        return count;
    }();
    CHECK(errors == 2);
    CHECK(model.target.previewValidation.empty());
}

TEST_CASE("selection from My presets copies the saved file once and keeps the copy")
{
    Harness harness;
    const auto lead = harness.writePreset("Lead");
    harness.writePreset("Pad", solstice::preset::PresetType::Standard);
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();

    auto rows = fileRows(harness.model());
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].name == "Lead");
    CHECK(rows[0].type == ui::PresetType::Mpe);
    CHECK(rows[1].type == ui::PresetType::Standard);
    CHECK_FALSE(rows[0].checked);

    harness.act(ui::PresetListEvent { ui::PresetAction::Check, id, { rows[0].id }, true, {}, {} });
    const auto copied = harness.draft(id);
    REQUIRE(copied.presets.size() == 1);
    CHECK(copied.presets[0].selected);
    CHECK(copied.presets[0].uuid == rows[0].uuid.toStdString());
    const auto entryId = juce::String(copied.presets[0].entryId);
    // The copy replaces the My presets row, so the file shows once.
    CHECK(fileRows(harness.model()).size() == 1);

    // A later change to the source does not reach the copy.
    writeText(lead, presetBytes(solstice::preset::newPresetUuid(), solstice::preset::PresetType::Mpe));
    harness.controller->refreshPresets();
    harness.settle();
    harness.act(ui::PresetListEvent { ui::PresetAction::Check, id, { entryId }, false, {}, {} });
    harness.act(ui::PresetListEvent { ui::PresetAction::Check, id, { entryId }, true, {}, {} });
    const auto reselected = harness.draft(id);
    REQUIRE(reselected.presets.size() == 1);
    CHECK(reselected.presets[0].entryId == copied.presets[0].entryId);
    CHECK(reselected.presets[0].digest == copied.presets[0].digest);
    CHECK(reselected.presets[0].selected);
}

TEST_CASE("a preset UUID that is already in the pack copies only once")
{
    Harness harness;
    harness.writePreset("Lead");
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();

    Gate gate;
    harness.storeFault = [&gate](sp::WorkspaceFault point)
    {
        if (point == sp::WorkspaceFault::AfterAssetPublish)
            gate.wait();
        return false;
    };
    const auto sourceRow = fileRows(harness.model()).front();
    const auto row = sourceRow.id;
    const auto uuid = sourceRow.uuid.toStdString();
    harness.controller->handle(ui::PresetListEvent {
        ui::PresetAction::Check, id, { row }, true, ui::PresetType::Mpe, {} });
    harness.waitUntil([&gate] { return gate.wasReached(); });
    harness.controller->handle(ui::PresetListEvent {
        ui::PresetAction::Check, id, { row }, true, ui::PresetType::Mpe, {} });
    gate.release();
    harness.settle();

    const auto copied = harness.draft(id);
    REQUIRE(copied.presets.size() == 1);
    CHECK(copied.presets[0].selected);
    CHECK(copied.presets[0].uuid == uuid);
    CHECK(harness.messages.empty());
}

TEST_CASE("an older My presets scan does not replace a newer scan")
{
    Harness harness;
    harness.writePreset("First");
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });

    harness.controller->refreshPresets();
    harness.waitUntil([&harness] { return harness.queue->size() == 1; });
    harness.writePreset("Second");
    harness.controller->refreshPresets();
    harness.waitUntil([&harness] { return harness.queue->size() == 2; });

    // The newer scan result arrives first. The older one must not hide Second.
    harness.queue->runLast();
    harness.queue->runFirst();
    harness.settle();
    const auto rows = fileRows(harness.model());
    REQUIRE(rows.size() == 2);
    CHECK(rows[1].name == "Second");
}

TEST_CASE("a chooser result goes to the pack that opened the chooser")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto first = harness.active();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto second = harness.active();

    harness.act(ui::LibraryEvent { ui::LibraryAction::Select, first, false });
    harness.act(ui::PresetListEvent { ui::PresetAction::AddFromFile, first, {}, false, {}, {} });
    REQUIRE(harness.choosers.size() == 1);
    CHECK(harness.choosers[0].packId == first.toStdString());

    harness.act(ui::LibraryEvent { ui::LibraryAction::Select, second, false });
    harness.controller->presetFilesChosen(harness.choosers[0], { harness.writePreset("Chosen") });
    harness.settle();
    CHECK(harness.draft(first).presets.size() == 1);
    CHECK(harness.draft(second).presets.empty());
    CHECK(harness.active() == second);

    // A chooser that ends after its pack is gone changes no pack.
    const auto firstCover = harness.draft(first).cover;
    REQUIRE(firstCover.has_value());
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SelectImage, second, {}, 0 });
    REQUIRE(harness.choosers.size() == 2);
    harness.act(ui::LibraryEvent { ui::LibraryAction::Delete, second, false });
    harness.controller->imageChosen(harness.choosers[1], harness.writeImage("Late"));
    harness.settle();
    CHECK_FALSE(harness.hasDraft(second));
    CHECK_FALSE(harness.messages.empty());
    CHECK(harness.draft(first).cover->digest == firstCover->digest);
}

TEST_CASE("Save Pack saves the edits that wait on the workspace worker")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SavePack, id, {}, harness.draft(id).draftRevision });
    REQUIRE_FALSE(harness.model().details.canSave);

    // PackDetails commits a dirty field and then sends Save Pack in one call, before the edit returns.
    const auto oldRevision = harness.model().details.draftRevision;
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Saved", oldRevision });
    CHECK(harness.model().details.canSave);
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::SavePack, id, {}, oldRevision });
    harness.settle();

    const auto saved = harness.draft(id);
    CHECK(saved.name == "Solstice Test Saved");
    CHECK(saved.savedRevision == saved.draftRevision);
    CHECK_FALSE(harness.model().details.canSave);
}

TEST_CASE("an edit back to the stored value after a queued edit keeps the last value")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Bar", 0 });
    const auto revision = harness.draft(id).draftRevision;

    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Foo", 0 });
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Bar", 0 });
    harness.settle();
    CHECK(harness.draft(id).name == "Bar");

    // A commit of the stored value adds no revision.
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Bar ", 0 });
    CHECK(harness.draft(id).draftRevision == revision + 2);
}

TEST_CASE("a draft opens again after a restart")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Reopen", "com.solstice.test.reopen");
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SetAuthor, id, "Synthetic Author", 0 });
    const auto before = harness.draft(id);

    harness.restart();
    const auto after = harness.draft(id);
    CHECK(after.name == "Solstice Test Reopen");
    CHECK(after.author == "Synthetic Author");
    CHECK(after.draftRevision == before.draftRevision);
    REQUIRE(after.presets.size() == 1);
    CHECK(after.presets[0].digest == before.presets[0].digest);
    REQUIRE(after.cover.has_value());
    CHECK(after.cover->digest == before.cover->digest);
}

TEST_CASE("a canceled crop keeps the draft crop and Apply saves a new crop")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Crop", "com.solstice.test.crop");
    const auto before = harness.draft(id);

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Crop, id, {}, before.draftRevision });
    REQUIRE(harness.controller->cropModel().has_value());
    CHECK(harness.modals.back() == app::SoundpackModal::Crop);
    const auto crop = *harness.controller->cropModel();
    CHECK(crop.sourceWidth == 8);
    CHECK(crop.sourceHeight == 5);
    CHECK(crop.crop == ui::CropRect { 2, 0, 3, 4 });
    CHECK(crop.packName == "Solstice Test Crop");

    harness.controller->handle(ui::CoverCropEvent { ui::CoverCropAction::Cancel, crop.packId, crop.sourceRevision, crop.crop });
    harness.settle();
    CHECK(harness.modals.back() == app::SoundpackModal::None);
    CHECK_FALSE(harness.controller->cropModel().has_value());
    CHECK(harness.draft(id).draftRevision == before.draftRevision);
    CHECK_FALSE(harness.draft(id).cover->crop.has_value());

    // A result for an older source image is dropped.
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Crop, id, {}, before.draftRevision });
    harness.controller->handle(ui::CoverCropEvent { ui::CoverCropAction::Apply, crop.packId, "old", { 0, 0, 3, 4 } });
    harness.settle();
    CHECK_FALSE(harness.draft(id).cover->crop.has_value());

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Crop, id, {}, before.draftRevision });
    harness.controller->handle(ui::CoverCropEvent { ui::CoverCropAction::Apply, crop.packId, crop.sourceRevision, { 1, 1, 3, 4 } });
    harness.settle();
    REQUIRE(harness.draft(id).cover->crop.has_value());
    CHECK(harness.draft(id).cover->crop->x == 1);
    CHECK(harness.draft(id).cover->crop->width == 3);
    CHECK(harness.draft(id).cover->crop->height == 4);
}

TEST_CASE("a canceled confirmation installs nothing")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Cancel", "com.solstice.test.cancel");
    harness.check(id);
    harness.installSelected();
    REQUIRE(harness.controller->confirmationModel().has_value());
    CHECK(harness.modals.back() == app::SoundpackModal::Confirmation);
    CHECK(harness.controller->confirmationModel()->packs[0].action == ui::PlannedAction::New);

    const auto previewId = harness.controller->confirmationModel()->previewId;
    harness.controller->handle(ui::ConfirmationEvent { ui::ConfirmationAction::Cancel, previewId, {}, false, {} });
    harness.settle();
    CHECK(harness.modals.back() == app::SoundpackModal::None);
    CHECK_FALSE(harness.controller->confirmationModel().has_value());
    CHECK(names(harness.root).empty());
}

TEST_CASE("a change after the preview needs a new confirmation")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Changed", "com.solstice.test.changed");
    harness.check(id);
    harness.installSelected();
    const auto first = *harness.controller->confirmationModel();

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Renamed", 0 });
    harness.controller->handle(ui::ConfirmationEvent { ui::ConfirmationAction::Install, first.previewId, {}, false, {} });
    harness.settle();
    CHECK(names(harness.root).empty());
    REQUIRE(harness.controller->confirmationModel().has_value());
    const auto second = *harness.controller->confirmationModel();
    CHECK(second.previewId != first.previewId);
    CHECK(second.packs[0].name == "Solstice Test Renamed");
    CHECK(second.packs[0].revision == harness.draft(id).draftRevision);

    harness.confirm();
    harness.settle();
    CHECK(names(harness.root) == std::vector<std::string> { "Solstice Test Renamed" });
}

TEST_CASE("an invalid batch writes no installed files")
{
    Harness harness;
    harness.open();
    const auto valid = harness.readyPack("Solstice Test Valid", "com.solstice.test.valid");
    const auto invalid = harness.readyPack("Solstice Test Invalid", "not a pack id");
    harness.check(valid);
    harness.check(invalid);
    harness.installSelected();

    CHECK_FALSE(harness.controller->confirmationModel().has_value());
    CHECK(names(harness.root).empty());
    const auto model = harness.model();
    const auto hasError = std::any_of(model.target.validation.begin(), model.target.validation.end(),
                                      [](const ui::ValidationModel& row) { return row.tone == ui::StatusTone::Error; });
    CHECK(hasError);
    CHECK_FALSE(ui::installReadiness(model.target).enabled);
    const auto row = std::find_if(model.library.packs.begin(), model.library.packs.end(),
                                  [&invalid](const ui::PackItem& item) { return item.id == invalid; });
    REQUIRE(row != model.library.packs.end());
    CHECK(row->status == ui::PackStatus::Invalid);
    harness.act(ui::LibraryEvent { ui::LibraryAction::Select, invalid, false });
    CHECK(harness.model().details.manifestIdError.isNotEmpty());
}

TEST_CASE("a draft edit after confirmation leaves the running job intact")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Running", "com.solstice.test.running");
    harness.check(id);
    harness.installSelected();

    Gate gate;
    harness.jobHook = [&gate](app::InstallJobPoint point, const sp::InstallSnapshot&)
    {
        if (point == app::InstallJobPoint::SnapshotReady)
            gate.wait();
    };
    harness.confirm();
    harness.pumpUntil([&gate] { return gate.wasReached(); });

    // The workspace worker saves the edit while the install worker holds the frozen plan.
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Edited", 0 });
    harness.pumpUntil([&harness, &id] { return harness.draft(id).name == "Solstice Test Edited"; });
    CHECK(harness.controller->installing());

    gate.release();
    harness.settle();
    CHECK(names(harness.root) == std::vector<std::string> { "Solstice Test Running" });
    CHECK(harness.progress(id).state == ui::PackInstallState::Installed);
    CHECK(harness.draft(id).name == "Solstice Test Edited");
    // The installed result belongs to the older revision, so the edited draft is not shown as installed.
    CHECK(harness.model().library.packs[0].status != ui::PackStatus::Installed);
}

TEST_CASE("a running install pauses active plans and refreshes the preview at the end")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Plan Pause", "com.solstice.test.plan.pause");
    harness.check(id);
    harness.installSelected();

    Gate gate;
    harness.jobHook = [&gate](app::InstallJobPoint point, const sp::InstallSnapshot&)
    {
        if (point == app::InstallJobPoint::SnapshotReady)
            gate.wait();
    };
    harness.confirm();
    harness.pumpUntil([&gate] { return gate.wasReached(); });

    int activePlanStarts = 0;
    harness.activePlanStarted = [&activePlanStarts] { ++activePlanStarts; };
    harness.controller->handle(
        ui::PackDetailsEvent { ui::PackDetailsAction::SetAuthor, id, "Solstice Author Edited", 0 });
    harness.pumpUntil([&harness, &id] { return harness.draft(id).author == "Solstice Author Edited"; });
    harness.controller->handle(
        ui::PackDetailsEvent { ui::PackDetailsAction::SetAuthor, id, "Solstice Author Edited Again", 0 });
    harness.pumpUntil([&harness, &id] { return harness.draft(id).author == "Solstice Author Edited Again"; });
    CHECK(activePlanStarts == 0);
    CHECK(harness.model().target.preview.empty());

    gate.release();
    harness.settle();
    CHECK(activePlanStarts > 0);
    REQUIRE_FALSE(harness.model().target.preview.empty());
    CHECK(harness.model().target.preview.front().name == "Solstice Test Plan Pause\\");
}

TEST_CASE("each pack reports its own result after a partial success")
{
    Harness harness;
    harness.open();
    const auto first = harness.readyPack("Solstice Test First", "com.solstice.test.first");
    const auto second = harness.readyPack("Solstice Test Second", "com.solstice.test.second");
    harness.check(first);
    harness.check(second);
    harness.installSelected();

    // A folder appears at the second target after the preview.
    harness.jobHook = [&harness](app::InstallJobPoint point, const sp::InstallSnapshot&)
    {
        if (point == app::InstallJobPoint::SnapshotReady)
            std::filesystem::create_directories(harness.root / "Solstice Test Second");
    };
    harness.confirm();
    harness.settle();

    CHECK(harness.progress(first).state == ui::PackInstallState::Installed);
    CHECK(harness.progress(second).state == ui::PackInstallState::PreviewChanged);
    CHECK(harness.progress(second).detail.isNotEmpty());
    CHECK(std::filesystem::exists(harness.root / "Solstice Test First" / "Solstice Test First.manifest"));
    CHECK(names(harness.root / "Solstice Test Second").empty());
    CHECK(harness.draft(first).lastInstallResult->status == sp::PackStatus::Installed);
    // One rescan for the job, because one pack installed.
    CHECK(harness.installedCalls == 1);
}

TEST_CASE("startup recovery restores an interrupted replacement without the setup helper")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Recover", "com.solstice.test.recover");
    harness.check(id);
    harness.installSelected();
    harness.confirm();
    harness.settle();
    const auto original = tree(harness.root / "Solstice Test Recover");
    REQUIRE_FALSE(original.empty());

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SetAuthor, id, "Second Author", 0 });
    harness.installSelected();
    REQUIRE(harness.controller->confirmationModel().has_value());
    const auto& planned = harness.controller->confirmationModel()->packs[0];
    CHECK(planned.action == ui::PlannedAction::Replace);
    CHECK(planned.installedVersion == "1.0.0");
    CHECK(planned.backupPath.contains(".solstice-soundpacks"));

    // The job stops between the backup move and the publish move.
    harness.stopAt = sp::InstallFault::AfterBackupMove;
    harness.confirm();
    harness.settle();
    CHECK_FALSE(std::filesystem::exists(harness.root / "Solstice Test Recover"));
    CHECK_FALSE(names(harness.directory / "Public" / "ROLI" / ".solstice-soundpacks" / "journals").empty());

    harness.stopAt.reset();
    harness.restart();
    CHECK(harness.progress(id).state == ui::PackInstallState::RolledBack);
    CHECK(tree(harness.root / "Solstice Test Recover") == original);
    CHECK(names(harness.directory / "Public" / "ROLI" / ".solstice-soundpacks" / "journals").empty());
    // Only the first install changed the installed packs. The stopped job and the rollback ask for no rescan.
    CHECK(harness.installedCalls == 1);
}

TEST_CASE("Install Selected previews the newest revision when an edit waits on the worker")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Queued", "com.solstice.test.queued");
    harness.check(id);

    // The click arrives before the result of the edit returns to the message thread.
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Queued Two", 0 });
    harness.controller->handle(ui::InstallTargetEvent { ui::InstallAction::InstallSelected,
                                                        ui::CollisionPolicy::BackUpAndReplace, { id } });
    harness.settle();
    REQUIRE(harness.controller->confirmationModel().has_value());
    auto confirmation = *harness.controller->confirmationModel();
    CHECK(confirmation.packs[0].name == "Solstice Test Queued Two");
    CHECK(confirmation.packs[0].revision == harness.draft(id).draftRevision);

    // The new preview after a change also uses the newest revision, also with an edit in the queue.
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Queued Three", 0 });
    harness.controller->handle(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Queued Four", 0 });
    harness.controller->handle(ui::ConfirmationEvent { ui::ConfirmationAction::Install, confirmation.previewId, {}, false, {} });
    harness.settle();
    CHECK(names(harness.root).empty());
    REQUIRE(harness.controller->confirmationModel().has_value());
    confirmation = *harness.controller->confirmationModel();
    CHECK(confirmation.packs[0].name == "Solstice Test Queued Four");
    CHECK(confirmation.packs[0].revision == harness.draft(id).draftRevision);
}

TEST_CASE("a paused install keeps the pinned assets of a deleted draft until it releases them")
{
    Harness harness;
    harness.open();
    const auto id = harness.readyPack("Solstice Test Pinned", "com.solstice.test.pinned");
    harness.check(id);
    harness.installSelected();
    const auto packFolder = harness.workspace / "packs" / std::filesystem::u8path(id.toStdString());
    REQUIRE(std::filesystem::exists(packFolder / "pack.json"));

    Gate gate;
    std::atomic<bool> pinsReadable { false };
    std::atomic<bool> digestsMatch { false };
    harness.jobHook = [&](app::InstallJobPoint point, const sp::InstallSnapshot& snapshot)
    {
        if (point == app::InstallJobPoint::SnapshotReady)
        {
            gate.wait();
            return;
        }
        auto readable = !snapshot.pins.empty();
        for (const auto& pin : snapshot.pins)
            readable = readable && pin.valid() && std::filesystem::is_regular_file(pin.path());
        pinsReadable = readable;
        auto match = !snapshot.plans.empty();
        for (const auto& plan : snapshot.plans)
            for (const auto& file : plan.files)
            {
                const auto hash = solstice::win::sha256File(harness.root / plan.relativeTargetPath
                                                            / std::filesystem::u8path(file.relativePath));
                match = match && hash.status.ok && sameDigest(hash.sha256, file.digest);
            }
        digestsMatch = match;
    };
    harness.confirm();
    harness.pumpUntil([&gate] { return gate.wasReached(); });

    harness.controller->handle(ui::LibraryEvent { ui::LibraryAction::Delete, id, false });
    harness.pumpUntil([&harness, &id] { return !harness.hasDraft(id); });
    const auto rows = harness.model().library.packs;
    CHECK(std::none_of(rows.begin(), rows.end(), [&id](const ui::PackItem& item) { return item.id == id; }));
    // The deleted draft keeps its assets while the job holds the pins.
    CHECK(std::filesystem::exists(packFolder / "deleted.json"));
    CHECK_FALSE(names(packFolder / "presets").empty());

    gate.release();
    harness.settle();
    CHECK(pinsReadable);
    CHECK(digestsMatch);
    CHECK(harness.progress(id).state == ui::PackInstallState::Installed);
    CHECK(harness.progress(id).name == "Solstice Test Pinned");
    CHECK_FALSE(std::filesystem::exists(packFolder));

    harness.restart();
    CHECK_FALSE(harness.hasDraft(id));
}

TEST_CASE("the default covers fit the budget and render as Soundpack covers")
{
    const auto& covers = app::defaultCovers();
    REQUIRE(covers.size() == 12);
    std::size_t total = 0;
    std::set<std::string> fileNames;
    const auto directory = path(SOLSTICE_SOURCE_DIR) / "build" / "t" / solstice::preset::newPresetUuid().substr(0, 8);
    for (const auto& cover : covers)
    {
        INFO(cover.fileName);
        fileNames.insert(cover.fileName);
        total += cover.size;
        const auto image = juce::ImageFileFormat::loadFrom(cover.data, cover.size);
        CHECK(image.getWidth() == 520);
        CHECK(image.getHeight() == 800);
        const auto file = directory / std::filesystem::u8path(cover.fileName);
        const auto bytes = cover.bytes();
        writeText(file, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        CHECK(sp::renderCover(file, std::nullopt).ok);
    }
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);
    CHECK(fileNames.size() == covers.size());
    CHECK(std::is_sorted(covers.begin(), covers.end(), [](const app::DefaultCover& left, const app::DefaultCover& right)
    {
        return left.fileName < right.fileName;
    }));
    // docs/design/default-covers.md sets this budget for the executable size and the build time.
    CHECK(total <= 1677721);
}

TEST_CASE("New copies a default cover that a fixed seed selects")
{
    const auto newCover = []
    {
        Harness harness;
        harness.open();
        harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
        const auto id = harness.active();
        const auto draft = harness.draft(id);
        REQUIRE(draft.cover.has_value());
        CHECK(draft.draftRevision == 1);
        CHECK(harness.model().details.coverArt.isValid());
        return draft.cover->displayName;
    };
    const auto first = newCover();
    CHECK(newCover() == first);

    const auto& covers = app::defaultCovers();
    const auto found = std::find_if(covers.begin(), covers.end(),
                                    [&first](const app::DefaultCover& cover) { return cover.fileName == first; });
    CHECK(found != covers.end());
}

TEST_CASE("the default cover copy survives a restart")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();
    const auto before = harness.draft(id);
    REQUIRE(before.cover.has_value());

    harness.coverSeed = 99;
    harness.restart();
    const auto after = harness.draft(id);
    REQUIRE(after.cover.has_value());
    CHECK(after.cover->displayName == before.cover->displayName);
    CHECK(after.cover->digest == before.cover->digest);
    const auto& covers = app::defaultCovers();
    const auto embedded = std::find_if(covers.begin(), covers.end(), [&after](const app::DefaultCover& cover)
    {
        return cover.fileName == after.cover->displayName;
    });
    REQUIRE(embedded != covers.end());
    const auto bytes = embedded->bytes();
    CHECK(readText(harness.workspace / "packs" / id.toStdString() / std::filesystem::u8path(after.cover->relativePath))
          == std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

TEST_CASE("a failed default cover copy adds no pack")
{
    for (const auto point : { sp::WorkspaceFault::AfterAssetPublish, sp::WorkspaceFault::BeforeRecordPublish })
    {
        Harness harness;
        harness.open();
        harness.storeFault = [point](sp::WorkspaceFault reached) { return reached == point; };
        harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
        CHECK_FALSE(harness.messages.empty());
        CHECK(harness.controller->drafts().empty());
        CHECK(names(harness.workspace / "packs").empty());

        harness.storeFault = {};
        harness.restart();
        CHECK(harness.controller->drafts().empty());
    }
}

TEST_CASE("Select Image and Crop replace the default cover")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();
    const auto before = harness.draft(id);

    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Crop, id, {}, before.draftRevision });
    REQUIRE(harness.controller->cropModel().has_value());
    CHECK(harness.controller->cropModel()->sourceWidth == 520);
    CHECK(harness.controller->cropModel()->sourceHeight == 800);
    const auto crop = *harness.controller->cropModel();
    harness.controller->handle(ui::CoverCropEvent { ui::CoverCropAction::Apply, crop.packId, crop.sourceRevision, { 0, 0, 520, 800 } });
    harness.settle();
    REQUIRE(harness.draft(id).cover->crop.has_value());
    CHECK(harness.draft(id).cover->crop->width == 520);

    harness.controller->imageChosen({ app::ChooserKind::CoverImage, id.toStdString() }, harness.writeImage("Mine"));
    harness.settle();
    const auto after = harness.draft(id);
    REQUIRE(after.cover.has_value());
    CHECK(after.cover->displayName == "Mine.bmp");
    CHECK(after.cover->digest != before.cover->digest);
    CHECK_FALSE(after.cover->crop.has_value());
}

TEST_CASE("a new pack installs with its default cover")
{
    Harness harness;
    harness.open();
    harness.act(ui::LibraryEvent { ui::LibraryAction::New, {}, false });
    const auto id = harness.active();
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::Rename, id, "Solstice Test Default", 0 });
    harness.act(ui::PackDetailsEvent { ui::PackDetailsAction::SetManifestId, id, "com.solstice.test.default", 0 });
    harness.controller->presetFilesChosen({ app::ChooserKind::PresetFiles, id.toStdString() },
                                          { harness.writePreset("Default Lead") });
    harness.settle();
    harness.check(id);
    harness.installSelected();
    harness.confirm();
    harness.settle();

    CHECK(harness.progress(id).state == ui::PackInstallState::Installed);
    const auto pack = harness.root / "Solstice Test Default";
    const auto main = juce::ImageFileFormat::loadFrom(juce::File(juce::String((pack / "CoverArt" / "Solstice Test Default.jpg").wstring().c_str())));
    CHECK(main.getWidth() == 1040);
    CHECK(main.getHeight() == 1600);
    CHECK(std::filesystem::exists(pack / "CoverArt" / "Solstice Test Default Thumbnail.jpg"));
    CHECK(readText(pack / "Solstice Test Default.manifest").find("<CoverArt") != std::string::npos);
}

TEST_CASE("Open ROLI folder opens the parent of the Soundpacks root and changes no file")
{
    Harness harness;
    const auto roli = harness.root.parent_path();
    writeText(roli / "Equator2" / "kept.txt", "backup");
    std::vector<path> opened;
    harness.openFolder = [&opened](const path& folder)
    {
        opened.push_back(folder);
        return std::string();
    };
    harness.open();
    CHECK(harness.model().target.roliFolder == juce::String(roli.wstring().c_str()));
    const auto before = names(roli);

    harness.act(ui::InstallTargetEvent { ui::InstallAction::OpenRoliFolder, {}, {} });
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == roli);
    CHECK(harness.messages.empty());
    CHECK(readText(roli / "Equator2" / "kept.txt") == "backup");
    CHECK(names(roli) == before);
}

TEST_CASE("Open ROLI folder makes only a missing ROLI folder and reports a failed open with the path")
{
    Harness harness;
    const auto roli = harness.root.parent_path();
    std::vector<path> opened;
    harness.openFolder = [&opened](const path& folder)
    {
        opened.push_back(folder);
        return std::string("Access is denied.");
    };
    harness.open();
    std::filesystem::remove_all(roli);

    harness.act(ui::InstallTargetEvent { ui::InstallAction::OpenRoliFolder, {}, {} });
    CHECK(std::filesystem::is_directory(roli));
    CHECK(names(roli).empty());
    REQUIRE(opened.size() == 1);
    REQUIRE(harness.messages.size() == 1);
    CHECK(harness.messages[0] == "File Explorer did not open the ROLI folder " + roli.u8string() + ". Access is denied.");

    std::filesystem::remove_all(roli);
    writeText(roli, "not a folder");
    harness.act(ui::InstallTargetEvent { ui::InstallAction::OpenRoliFolder, {}, {} });
    REQUIRE(harness.messages.size() == 2);
    CHECK(harness.messages[1] == "The ROLI path is not a folder: " + roli.u8string() + ".");
    CHECK(opened.size() == 1);
}
