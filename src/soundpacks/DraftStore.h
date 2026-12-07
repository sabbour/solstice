#pragma once

#include "SoundpackTypes.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace solstice::soundpacks {

/// The installed folder for one copied preset. The value owns no state.
enum class PresetType {
    Mpe,
    Standard
};

/// Studio Player and Equator2 draw each cover as a portrait card. The factory
/// covers use a 13:20 shape, so a Solstice crop uses the same shape.
inline constexpr int coverAspectWidth = 13;
inline constexpr int coverAspectHeight = 20;

/// Crop rectangle in decoded source-image pixels. The height is
/// coverCropHeight(width). The owner copies the value. A crop worker
/// validates the bounds and the shape.
struct CoverCrop {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

/// Returns the height of a 13:20 crop with this width, rounded down.
/// Any thread can call it. It cannot fail.
constexpr int coverCropHeight(int width) noexcept
{
    return static_cast<int>(static_cast<long long>(width) * coverAspectHeight / coverAspectWidth);
}

/// Returns the largest 13:20 crop at the centre of a source. A source with an
/// edge of 0 or less gives an empty crop. Any thread can call it. It cannot fail.
constexpr CoverCrop largestCoverCrop(int sourceWidth, int sourceHeight) noexcept
{
    if (sourceWidth <= 0 || sourceHeight <= 0)
        return {};
    // The widest crop whose rounded-down height fits the source height.
    const auto narrowest = static_cast<int>(((static_cast<long long>(sourceHeight) + 1) * coverAspectWidth - 1)
                                            / coverAspectHeight);
    const int width = sourceWidth < narrowest ? sourceWidth : narrowest;
    const int height = coverCropHeight(width);
    return { (sourceWidth - width) / 2, (sourceHeight - height) / 2, width, height };
}

/// Returns true if the crop is not empty and its height is within two pixels
/// of the 13:20 shape. Any thread can call it. It cannot fail.
constexpr bool coverCropShape(const CoverCrop& crop) noexcept
{
    const auto difference = static_cast<long long>(crop.width) * coverAspectHeight
                          - static_cast<long long>(crop.height) * coverAspectWidth;
    return crop.width > 0 && crop.height > 0 && difference > -coverAspectHeight
        && difference < coverAspectHeight;
}

/// One immutable cover copy in a draft.
/// The relative path owns no open file or lease.
struct CoverAsset {
    std::string displayName;
    std::string relativePath;
    std::string digest;
    std::optional<CoverCrop> crop;
};

/// One copied preset in a draft.
/// The relative path stays stable across type and selection changes.
struct PresetEntry {
    std::string entryId;
    std::string displayName;
    std::string relativePath;
    std::string uuid;
    std::string digest;
    PresetType type = PresetType::Mpe;
    bool selected = true;
};

/// An editable draft. A background workspace worker owns mutations.
/// A caller can keep value copies on the message thread. Values have no disk lifetime.
/// Unsupported fields in draft JSON fail when the store reads the record.
struct PackDraft {
    WorkspaceId workspaceId;
    std::uint64_t draftRevision = 0;
    std::uint64_t savedRevision = 0;
    std::string name;
    std::string manifestId;
    std::string version;
    std::string author;
    std::string description;
    CollisionPolicy collisionPolicy = CollisionPolicy::Reject;
    std::vector<PresetEntry> presets;
    std::optional<CoverAsset> cover;
    std::optional<PackResult> lastInstallResult;
};

/// Stable workspace failure classes. File errors carry their original message
/// in the associated result.
enum class WorkspaceError {
    None,
    Busy,
    Io,
    NotFound,
    StaleRevision,
    InvalidInput,
    UnsupportedRecord,
    FaultInjected
};

/// The load state for one pack directory.
/// The value owns copied text. It performs no I/O and cannot fail.
struct DraftLoadEntry {
    WorkspaceId workspaceId;
    std::optional<PackDraft> draft;
    WorkspaceError error = WorkspaceError::None;
    std::string message;
};

/// A value-owned operation result.
/// The background worker can move the result to the message thread.
template <typename Value>
struct WorkspaceResult {
    WorkspaceError error = WorkspaceError::None;
    std::string message;
    Value value {};

    /// Returns true when the operation produced a value.
    [[nodiscard]] bool ok() const { return error == WorkspaceError::None; }
};

class DraftStore;

/// An open result that owns the store lock on success.
/// The caller controls store lifetime. Destruction performs no file write.
struct DraftStoreOpenResult {
    std::unique_ptr<DraftStore> store;
    WorkspaceError error = WorkspaceError::None;
    std::string message;

    /// Returns true when store owns the workspace lock.
    [[nodiscard]] bool ok() const;
};

/// A frozen draft and its read leases.
/// The caller owns the value. Leases keep assets readable until the value or
/// its copies leave scope.
struct PinnedDraft {
    PackDraft draft;
    std::vector<PinnedAssetReference> pins;
};

/// Test fault locations in one copy and publish sequence.
enum class WorkspaceFault {
    AfterAssetPublish,
    BeforeRecordPublish
};

/// Returns true to stop at the named point. The hook runs synchronously from
/// the background worker. It must not perform a nested workspace operation.
using WorkspaceFaultHook = std::function<bool(WorkspaceFault)>;

/// The one-writer workspace lock and all draft I/O.
/// Move construction transfers the lock. Copying is disabled.
/// Every operation performs disk work and must run on a background worker.
/// Operations return errors and preserve the last published draft.
class DraftStore {
public:
    /// Opens root and acquires its writer lock.
    /// File and lock failures return no store and preserve existing data.
    static DraftStoreOpenResult open(const std::filesystem::path& root,
                                     WorkspaceFaultHook faultHook = {});

    /// Opens the workspace below the Local App Data Known Folder.
    /// File and lock failures return no store.
    static DraftStoreOpenResult openDefault(WorkspaceFaultHook faultHook = {});

    /// Releases the writer lock. Destruction performs no draft write.
    ~DraftStore();
    /// Transfers the lock and no owned file handles remain in the source.
    DraftStore(DraftStore&& other) noexcept;
    /// Releases the current lock and transfers the source lock. The operation cannot report failure.
    DraftStore& operator=(DraftStore&& other) noexcept;
    DraftStore(const DraftStore&) = delete;
    DraftStore& operator=(const DraftStore&) = delete;

    /// Loads all records. Invalid records produce load entries and stay on disk.
    WorkspaceResult<std::vector<DraftLoadEntry>> list() const;
    /// Creates an empty draft with a stable workspace identity.
    WorkspaceResult<PackDraft> create(std::string name);
    /// Creates a draft whose cover is a copy of coverBytes. coverName is the
    /// cover display name, and its extension names the copy. The store writes
    /// the cover before the draft record. A failure removes the new pack
    /// folder, so no draft and no asset stay on disk.
    WorkspaceResult<PackDraft> createWithCover(std::string name,
                                               std::string coverName,
                                               const std::vector<std::byte>& coverBytes);
    /// Copies one draft and all assets, then gives all identities new values.
    WorkspaceResult<PackDraft> duplicate(const WorkspaceId& source);
    /// Copies and validates one preset format 2.0.11 preset, then publishes a selected entry.
    /// A preset UUID already in the draft leaves the draft unchanged.
    WorkspaceResult<PackDraft> copyPreset(const WorkspaceId& workspaceId,
                                         const std::filesystem::path& source);
    /// Copies one cover source into private draft storage.
    WorkspaceResult<PackDraft> copyCover(const WorkspaceId& workspaceId,
                                        const std::filesystem::path& source);
    /// Prepares and atomically publishes one supported Soundpack import.
    /// Invalid source data leaves the workspace and source unchanged.
    WorkspaceResult<PackDraft> importPack(const std::filesystem::path& source);
    /// Publishes one edited draft when its draft revision matches disk.
    WorkspaceResult<PackDraft> update(PackDraft draft);
    /// Marks the current revision saved when the expected revision is current.
    WorkspaceResult<PackDraft> save(const WorkspaceId& workspaceId,
                                    std::uint64_t expectedRevision);
    /// Hides a draft and defers asset removal until all pins leave scope.
    WorkspaceResult<PackDraft> remove(const WorkspaceId& workspaceId);
    /// Pins one exact revision and all copied preset and cover assets.
    WorkspaceResult<PinnedDraft> pin(const WorkspaceId& workspaceId,
                                     std::uint64_t expectedRevision);
    /// Stores the result of an install job in the draft record.
    /// The draft and saved revisions stay the same, so the result keeps the
    /// revision that it installed. A deleted draft returns NotFound.
    WorkspaceResult<PackDraft> recordInstallResult(const PackResult& result);

    /// Returns the absolute path for one known relative draft asset.
    /// Invalid paths and unknown assets return an empty path.
    std::filesystem::path assetPath(const WorkspaceId& workspaceId,
                                    const std::filesystem::path& relativePath) const;

private:
    struct Impl;
    explicit DraftStore(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace solstice::soundpacks
