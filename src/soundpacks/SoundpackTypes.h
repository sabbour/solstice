#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace solstice::soundpacks {
namespace detail {
struct PinnedAssetFactory;
}

/// The workspace identity is opaque. The owner stores the string and must not
/// derive display text or paths from it.
using WorkspaceId = std::string;

/// A directory identity from Slice D. The value owns no open directory handle.
/// The install thread can compare it with a later disk observation.
struct TargetIdentity {
    std::string value;
};

/// A read lease for one immutable workspace asset.
/// Copies keep the asset folder readable until the last reference leaves scope.
/// Release of the last copy can remove a deleted folder, so a Soundpack worker
/// must own and release references on its background thread.
/// The Soundpack worker can call path() on a background thread.
/// Construction is internal to the workspace; failure is represented by an
/// empty reference, which has an empty path.
class PinnedAssetReference {
public:
    PinnedAssetReference() = default;

    /// Returns the leased absolute path. The path remains readable while this
    /// value or one of its copies lives.
    [[nodiscard]] const std::filesystem::path& path() const;

    /// Returns true when this value owns a readable workspace asset.
    [[nodiscard]] bool valid() const;

private:
    struct State;
    explicit PinnedAssetReference(std::shared_ptr<const State> state);

    std::shared_ptr<const State> state_;
    static const std::filesystem::path emptyPath_;

    friend struct detail::PinnedAssetFactory;
};

/// One immutable file in a package plan. relativePath uses '/' separators.
/// Either generatedBytes or pinnedAsset must exist, never both. The owner can
/// copy the value. A worker thread can read its data. Invalid content is rejected
/// by the package validator and is not a construction failure.
struct FrozenFile {
    std::string relativePath;
    std::string digest;
    std::optional<std::vector<std::byte>> generatedBytes;
    PinnedAssetReference pinnedAsset;
};

/// Policy to apply when the approved install target exists.
enum class CollisionPolicy {
    Reject,
    Replace,
    Skip
};

/// One complete immutable package plan.
/// The snapshot owner keeps the value until installation finishes. A background
/// install worker reads it. All paths are relative to the validated install
/// roots. Plan validation reports invalid relative paths or identities.
struct FrozenPackPlan {
    WorkspaceId workspaceId;
    std::uint64_t revision = 0;
    std::vector<FrozenFile> files;
    CollisionPolicy collisionPolicy = CollisionPolicy::Reject;
    std::filesystem::path relativeTargetPath;
    std::optional<TargetIdentity> expectedTargetIdentity;
    std::optional<std::filesystem::path> plannedBackupPath;
};

/// One approved replacement from a frozen batch preview.
/// The snapshot owner stores this value. The approval must match the plan
/// workspace identity and target identity. A mismatch is an install failure.
struct ReplacementApproval {
    WorkspaceId workspaceId;
    std::uint64_t revision = 0;
    TargetIdentity targetIdentity;
    bool approved = false;
};

/// An immutable batch handed to installation.
/// The value owns plans, approvals, and leases for every pinned asset.
/// The background install worker reads it until all pack results exist.
/// Validation reports stale revisions, missing leases, or mismatched approvals.
struct InstallSnapshot {
    std::vector<FrozenPackPlan> plans;
    std::vector<ReplacementApproval> replacementApprovals;
    std::vector<PinnedAssetReference> pins;
};

/// Stable result states for one package operation.
enum class PackStatus {
    Installed,
    Skipped,
    InvalidInput,
    PreviewChanged,
    StageError,
    RolledBack,
    RecoveryRequired
};

/// One actionable error or recovery detail.
/// The result owner controls the lifetime. The message thread can display the
/// copied text. Empty path and field values mean that the detail has no such
/// location. The detail performs no I/O and cannot fail.
struct PackErrorDetail {
    std::string code;
    std::string message;
    std::filesystem::path path;
    std::string field;
};

/// The owned result for one frozen plan.
/// The worker returns a value to the message thread after disk work ends.
/// The result identifies the exact workspace revision and reports all errors
/// through details.
struct PackResult {
    WorkspaceId workspaceId;
    std::uint64_t revision = 0;
    PackStatus status = PackStatus::InvalidInput;
    std::vector<PackErrorDetail> details;
};

} // namespace solstice::soundpacks
