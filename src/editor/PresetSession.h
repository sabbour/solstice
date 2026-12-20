#pragma once

#include "EditorState.h"
#include "Preset.h"
#include "RuntimeLog.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace solstice::editor
{

/// The operations that the preset format allows.
/// The value has no ownership state and cannot fail.
enum class PresetAccess
{
    Editable,
    PlayOnly,
    Unreadable
};

/// Returns the access allowed for one parsed document. A factory preset and a
/// user preset get the same access. A 2.0.11 preset and a supported older
/// preset that upgrades to 2.0.11 are editable. Any thread can call it. It
/// reads immutable state and cannot fail.
PresetAccess presetAccess(const preset::PresetDocument& document);

/// A value-owned result from one session operation.
/// The message thread can inspect it after the operation returns. A failed
/// operation leaves the session unchanged and stores its reason in error or diagnostics.
struct PresetSessionResult
{
    bool ok = false;
    std::string error;
    std::vector<preset::Diagnostic> diagnostics;
    std::vector<preset::PlanResult::Warning> warnings;
};

/// A template document that is read and checked, but not in a session yet.
/// The caller owns the value. A failure has no document.
struct PresetTemplateResult
{
    PresetSessionResult result;
    std::shared_ptr<const preset::PresetDocument> document;
};

/// Root metadata values for a Save As copy or Update.
/// The caller owns the strings. The message thread passes the value. Invalid
/// metadata returns planner diagnostics and leaves the session unchanged.
struct PresetMetadata
{
    std::string tags;
    std::string description;
};

/// One preset template of the Equator2 Factory Library. The value owns the
/// path and the strings. The type is the name of the template folder, for
/// example "MPE" or "Standard". It cannot fail.
struct PresetTemplate
{
    std::filesystem::path file;
    std::string name;
    std::string type;
};

/// Lists the .equatorpreset files in the "Preset Templates" folder of a
/// Factory Library and its subfolders, sorted by type and then by name. Equator2
/// starts a preset FROM TEMPLATE with these files. The message thread calls it.
/// It reads only the folder entries. A missing or unreadable folder gives an
/// empty list. Allocation can throw an exception.
std::vector<PresetTemplate> findPresetTemplates(const std::filesystem::path& factoryRoot);

/// A copy of the document and the file state of one session: the path, the
/// source, the saved bytes and digest, and the exact bytes of an older file
/// that the session upgraded. It shares the document and owns the other
/// values. PresetSession::snapshot makes it, and restoreSnapshot uses it.
/// The message thread uses it. It cannot fail.
class PresetSessionSnapshot
{
public:
    /// Returns the path of the copied state, when it has one.
    const std::optional<std::filesystem::path>& path() const noexcept { return path_; }

private:
    friend class PresetSession;

    std::shared_ptr<const preset::PresetDocument> document_;
    std::optional<std::filesystem::path> path_;
    PresetSource source_ = PresetSource::Draft;
    std::optional<std::string> savedBytes_;
    std::string savedDigest_;
    std::optional<std::string> fileDigest_;
    std::optional<std::string> originalBytes_;
    std::string upgradedFrom_;
};

/// One current preset and its file state.
///
/// EditorController owns the session. Returned documents remain valid while their
/// shared pointers live. Construction and all methods run on the message thread.
/// Methods return errors without changing the session. Allocation exceptions can
/// propagate.
class PresetSession
{
public:
    /// Starts with a clean canonical init MPE document and the system Factory Library.
    PresetSession();
    /// Starts with a clean canonical init MPE document. The caller owns factoryRoot.
    explicit PresetSession(std::filesystem::path factoryRoot);
    /**
     * Starts with a clean document and writes session file events to log.
     *
     * The caller owns log and keeps it alive after the session is destroyed.
     * Construction and file methods run on the message thread. Log errors do
     * not change a file operation.
     */
    explicit PresetSession(solstice::win::RuntimeLog* log);
    PresetSession(std::filesystem::path factoryRoot, solstice::win::RuntimeLog* log);

    /// Returns a current-document snapshot. The caller owns its shared lifetime.
    /// The operation cannot fail.
    std::shared_ptr<const preset::PresetDocument> document() const;
    /// Returns the current path, when the session has one.
    const std::optional<std::filesystem::path>& path() const;
    /// Returns the source of the current document.
    PresetSource source() const;
    /// Returns the resolved root used to classify factory presets.
    const std::filesystem::path& factoryRoot() const;
    /// Returns the message-thread revision of the current session replacement.
    std::uint64_t revision() const;
    /// Returns the monotonic generation of the current document instance.
    /// Increments on every edit, restore, new, open, and save-as replacement.
    std::uint64_t documentGeneration() const noexcept;
    /// Returns the last saved bytes. The result is empty when New has not been saved.
    const std::optional<std::string>& savedBytes() const;
    /// Returns the uppercase SHA-256 hex of the last saved bytes, or the
    /// digest given to restoreDocument. For an upgraded older file, it is the
    /// digest of the file bytes on disk. It is empty when no saved copy exists.
    const std::string& savedDigest() const;
    /// Returns borrowed exact older source bytes while an upgrade has not been saved.
    /// The result is empty for a current file or a converted file. The message
    /// thread can call it while the session lives. The operation cannot fail.
    const std::optional<std::string>& originalBytes() const;
    /// Returns the format version of the open older file that the session
    /// upgraded to 2.0.11. It is empty after Save, Save As, New, or when the
    /// file was already 2.0.11.
    const std::string& upgradedFrom() const;
    /// Returns whether current bytes differ from the saved bytes. After
    /// restoreDocument without the saved bytes, the digest decides.
    bool unsaved() const;
    /// Returns whether the preset version allows document edits.
    bool editable() const;
    /// Returns whether Save can write the current document.
    bool canSave() const;
    /// Returns whether Save As can create a supported editable copy.
    bool canSaveAs() const;

    /// Replaces the current document with an unsaved New document.
    PresetSessionResult newDocument();
    /// Replaces the current document with an unsaved copy of a template file.
    /// The copy has no path. An editable template gets a new UUID. A
    /// supported older template becomes an editable 2.0.11 copy. A play-only
    /// template keeps its bytes and stays play-only. Unreadable bytes leave
    /// the session unchanged.
    PresetSessionResult newFromTemplate(const std::filesystem::path& file);
    /// Reads and checks a template file and makes its copy. The session does
    /// not change. An editable template gets a new UUID. Unreadable bytes
    /// return a failure with no document.
    static PresetTemplateResult readTemplate(const std::filesystem::path& file);
    /// Replaces the current document with a copy from readTemplate. The copy
    /// has no path. A null document leaves the session unchanged.
    PresetSessionResult newFromTemplate(std::shared_ptr<const preset::PresetDocument> document);
    /// Opens one playable preset file. A supported older preset opens as its
    /// 2.0.11 copy, and Save writes format 2.0.11 to the file. The copy is not
    /// unsaved until an edit. Unreadable bytes leave the session unchanged.
    PresetSessionResult open(const std::filesystem::path& file);
    /// Saves to the current path. A factory preset is saved in place and keeps
    /// its UUID. A pathless draft returns need-path. A changed file needs
    /// explicit replaceChangedFile permission.
    PresetSessionResult save(bool replaceChangedFile = false);
    /// Saves a pathless draft to file. Existing files need replaceExisting.
    PresetSessionResult save(
        const std::filesystem::path& file, bool replaceExisting = false,
        bool replaceChangedFile = false);
    /// Writes a copy and makes it current after publication succeeds.
    /// A copy gets a new UUID. Update at the open path keeps its UUID. A copy
    /// cannot go into the Factory Library.
    /// Changed metadata gets a plan; unchanged metadata keeps its exact bytes.
    PresetSessionResult saveAs(
        const std::filesystem::path& file,
        bool replaceExisting = false,
        const std::optional<PresetMetadata>& metadata = std::nullopt);

    /// Plans one parameter edit after checking session revision and editability.
    preset::PlanResult planParamValue(
        std::uint64_t revision, const std::string& id, std::string replacement) const;
    /// Plans one effect type change after checking session revision and editability.
    preset::PlanResult planEffectType(
        std::uint64_t revision, std::size_t slot, preset::EffectType type) const;
    /// Plans one effect move or swap after checking session revision and editability.
    preset::PlanResult planEffectMove(
        std::uint64_t revision, std::size_t fromSlot, std::size_t toSlot) const;
    /// Plans adding one modulation route after checking session revision and editability.
    preset::PlanResult planModMatrixAdd(std::uint64_t revision, std::string source,
        std::string destination, std::string weight = "1.0") const;
    /// Plans removing one modulation route after checking session revision and editability.
    preset::PlanResult planModMatrixRemove(
        std::uint64_t revision, std::size_t connectionIndex) const;
    /// Plans switching one source between Wavetable and Noise after checking session revision and editability.
    preset::PlanResult planSourceType(
        std::uint64_t revision, std::size_t source, preset::SourceType type) const;
    /// Plans choosing one wavetable ID and optional name for one source after checking session revision and editability.
    preset::PlanResult planWavetableChoice(
        std::uint64_t revision, std::size_t source,
        std::string id, std::optional<std::string> name) const;
    /// Plans choosing one sampler instrument UUID and name for one source after checking session revision and editability.
    preset::PlanResult planSamplerInstrumentChoice(
        std::uint64_t revision, std::size_t source,
        std::string uuid, std::string name) const;
    /// Plans adding one MPE Expression point to a named curve after checking session revision and editability.
    preset::PlanResult planExpressionPointAdd(
        std::uint64_t revision, std::string curve, std::string x, std::string y) const;
    /// Plans moving one MPE Expression point after checking session revision and editability.
    preset::PlanResult planExpressionPointMove(
        std::uint64_t revision, std::string curve, std::size_t point,
        std::string x, std::string y) const;
    /// Plans removing one MPE Expression point after checking session revision and editability.
    preset::PlanResult planExpressionPointRemove(
        std::uint64_t revision, std::string curve, std::size_t point) const;
    /// Plans the bend of the segment after one MPE Expression point after checking session revision and editability.
    preset::PlanResult planExpressionPointCoef(
        std::uint64_t revision, std::string curve, std::size_t point, std::string coef) const;
    /// Plans adding one Keytracking point after checking session revision and editability.
    preset::PlanResult planKeytrackingPointAdd(
        std::uint64_t revision, std::size_t curve,
        std::string pitch, std::string amount) const;
    /// Plans moving one Keytracking point after checking session revision and editability.
    preset::PlanResult planKeytrackingPointMove(
        std::uint64_t revision, std::size_t curve, std::size_t point,
        std::string pitch, std::string amount) const;
    /// Plans removing one Keytracking point after checking session revision and editability.
    preset::PlanResult planKeytrackingPointRemove(
        std::uint64_t revision, std::size_t curve, std::size_t point) const;
    /// Applies a plan for the current session revision and leaves failures unchanged.
    PresetSessionResult applyEdit(std::uint64_t revision, const preset::EditPlan& plan);
    /// Applies a successful plan result and leaves planning failures unchanged.
    PresetSessionResult applyEdit(std::uint64_t revision, const preset::PlanResult& plan);
    /// Makes an earlier or later document of the same session revision current
    /// again, for undo and redo. The revision must be current and the preset
    /// editable. The path, source, and saved bytes stay, so the unsaved state
    /// follows the bytes. A stale revision, a read-only preset, or a null
    /// document leaves the session unchanged.
    PresetSessionResult restore(
        std::uint64_t revision, std::shared_ptr<const preset::PresetDocument> document);
    /// Replaces the session with a document that a host project restored,
    /// with its path, source, and saved digest. The session does not read the
    /// path. An empty digest marks the document unsaved. A null or unreadable
    /// document, or a file source without a path, leaves the session unchanged.
    PresetSessionResult restoreDocument(
        std::shared_ptr<const preset::PresetDocument> document,
        std::optional<std::filesystem::path> path,
        PresetSource source,
        std::string savedDigest);
    /// Returns a copy of the current document and file state. The session
    /// revision and document generation are not in the copy. It cannot fail.
    PresetSessionSnapshot snapshot() const;
    /// Makes the copied document and file state current again with all of
    /// their values, also unsaved edits and the exact bytes of an upgraded
    /// older file. It advances the session revision and the document
    /// generation, as each replacement does. A snapshot without a document
    /// leaves the session unchanged and returns a failure.
    PresetSessionResult restoreSnapshot(const PresetSessionSnapshot& snapshot);

private:
    std::shared_ptr<const preset::PresetDocument> document_;
    std::optional<std::filesystem::path> path_;
    PresetSource source_ = PresetSource::Draft;
    std::optional<std::string> savedBytes_;
    std::string savedDigest_;
    std::optional<std::string> fileDigest_;
    std::optional<std::string> originalBytes_;
    std::string upgradedFrom_;
    mutable std::optional<std::pair<std::uint64_t, bool>> digestCheck_;
    std::filesystem::path factoryRoot_;
    std::uint64_t revision_ = 0;
    std::uint64_t documentGeneration_ = 0;
    solstice::win::RuntimeLog* log_ = nullptr;

    void loadInitialDocument();
    void markSaved(std::optional<std::string> bytes);
    void markUpgraded(const preset::PresetDocument& original, std::string fileDigest);
};

} // namespace solstice::editor
