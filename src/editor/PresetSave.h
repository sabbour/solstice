#pragma once

#include "panels/SaveAsModel.h"
#include "panels/SchemaControls.h"
#include "PresetSession.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::editor
{

/// Returns a Windows file-name error for one preset name.
/// The caller owns the input and result. Any thread can call it. The empty result
/// means that the name is valid. Text conversion errors return a reason.
std::string presetNameError(std::string_view name);

/// Builds root metadata from one panel request and puts the type tag last.
/// The caller owns the result. The message thread can call it. Invalid metadata
/// reaches saveAs, which returns planner diagnostics without changing the session.
PresetMetadata saveAsMetadata(const ui::SaveAsRequest& request);

/// Builds the target and action for the Save As panel.
/// The app owns returned paths and strings. The message thread calls this function.
/// File-system errors return an unavailable model with a reason in error.
ui::SaveAsModel saveAsModel(
    const std::filesystem::path& myPresets,
    const ui::SaveAsRequest& request,
    const std::optional<std::filesystem::path>& openFile = std::nullopt);

/// A document that is not the open preset, for example a PRISM candidate, and
/// its Save As request. The caller owns the values on the message thread.
/// nameSuffix goes after the open preset name to make the first name.
/// current returns false when the document is old, so the panel refuses the
/// write. saved gets the new file after a successful write. Empty functions
/// mean an always current document and no notice.
struct CandidateSaveAs
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::string nameSuffix;
    std::function<bool()> current;
    std::function<void(const std::filesystem::path&)> saved;
};

/// Writes candidate as a new preset at file with a new UUID and metadata.
/// The open session does not change. The message thread calls it. An existing
/// file, a Factory Library target, a null or read-only candidate, or a write
/// error returns a failure and writes nothing. log can be null.
PresetSessionResult saveCandidateAs(
    std::shared_ptr<const preset::PresetDocument> candidate,
    const std::filesystem::path& factoryRoot,
    const std::filesystem::path& file,
    const PresetMetadata& metadata,
    solstice::win::RuntimeLog* log = nullptr);

/// One control that a candidate changed and the reason that PRISM gives for
/// it. A value type. Any thread can copy it.
struct CandidateMark
{
    std::string fieldId;
    std::string reason;
};

/// The help text of a control that the user set in an open candidate.
inline constexpr const char* candidatePinnedText = "You set this. PRISM keeps it.";

/// A candidate document that is open in the editor as a pathless draft, and
/// the editor state from before it. open keeps a full snapshot of that state,
/// so the earlier document, its unsaved edits, and its file state come back
/// unchanged. The candidate owns the editor while the session revision is the
/// revision that open made. An edit keeps that revision, and every other
/// replacement ends the ownership, so a late action never changes a newer
/// document. Each open gives a new attachment number for the caller.
///
/// The candidate keeps the marks of the controls that PRISM changed. A field
/// that the user sets after the open is pinned: its value differs from the
/// document that PRISM put in the editor. update keeps the pins when a new
/// match replaces the candidate. A structural edit must be saved or discarded first.
///
/// EditorController owns the value. Every call runs on the message thread.
/// A failed call leaves the session and this value unchanged. Allocation can
/// throw an exception.
class PresetCandidate
{
public:
    /// Opens candidate as an unsaved pathless draft. The current state becomes
    /// the earlier state. A null or read-only candidate fails. While a
    /// candidate owns the editor, a second open fails and changes nothing, so
    /// the edits of the first candidate stay.
    PresetSessionResult open(PresetSession& session, std::shared_ptr<const preset::PresetDocument> candidate);
    /// Replaces the marks of the controls that PRISM changed. open and restore
    /// clear them.
    void setMarks(std::vector<CandidateMark> marks) { marks_ = std::move(marks); }
    /// Replaces the open candidate of this attachment with a new candidate of
    /// a match that started from it. The earlier state, the attachment, and
    /// the pins stay, so Discard still restores the preset from before the
    /// first open. It fails and changes nothing when the candidate of this
    /// attachment does not own the editor, or for a null or read-only candidate.
    PresetSessionResult update(PresetSession& session, std::uint64_t attachment,
                               std::shared_ptr<const preset::PresetDocument> candidate,
                               std::vector<CandidateMark> marks);
    /// Returns true while the candidate owns the editor.
    bool owns(const PresetSession& session) const noexcept;
    /// Returns true while the candidate of this attachment owns the editor.
    bool owns(const PresetSession& session, std::uint64_t attachment) const noexcept;
    /// Returns true when the candidate owns the editor and the user edited it
    /// or has a pin from before an update.
    bool edited(const PresetSession& session) const noexcept;
    /// Returns the sorted field IDs that the user set in the open candidate,
    /// or nothing when no candidate owns the editor.
    std::vector<std::string> pinned(const PresetSession& session) const;
    /// Puts the PRISM marks on the fields of the open candidate: Pinned with
    /// candidatePinnedText for a pinned field, else Changed with the reason of
    /// its mark. Without an owning candidate, it changes nothing.
    void markFields(const PresetSession& session, ui::ControlValues& values) const;
    /// Returns the attachment number of the last open, or zero.
    std::uint64_t attachment() const noexcept { return attachment_; }
    /// Returns the first Save As name: the earlier preset name and " PRISM".
    const std::string& name() const noexcept { return name_; }
    /// Returns the path of the earlier preset, when it has one.
    std::optional<std::filesystem::path> earlierPath() const;
    /// Makes the earlier state current again and ends the ownership. It fails
    /// and changes nothing when the candidate does not own the editor.
    PresetSessionResult restore(PresetSession& session);
    /// Writes the current edited candidate to a new file with a new UUID and
    /// metadata, then restores the earlier state. An existing file, the path
    /// of the earlier preset, a Factory Library target, or a write error
    /// returns a failure and keeps the candidate open with its edits.
    PresetSessionResult saveAs(PresetSession& session, const std::filesystem::path& file,
                               const PresetMetadata& metadata, solstice::win::RuntimeLog* log = nullptr);

private:
    std::optional<PresetSessionSnapshot> earlier_;
    std::string name_;
    std::uint64_t revision_ = 0;
    std::uint64_t generation_ = 0;
    std::uint64_t attachment_ = 0;
    bool attached_ = false;
    // The document that PRISM put in the editor, the marks of its changes, and the pins from before an update.
    std::shared_ptr<const preset::PresetDocument> baseline_;
    std::vector<CandidateMark> marks_;
    std::vector<std::string> pins_;
};

} // namespace solstice::editor
