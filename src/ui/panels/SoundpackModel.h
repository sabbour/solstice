#pragma once

#include "components/WorkflowModel.h"
#include "theme/Tokens.h"

#include <juce_graphics/juce_graphics.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

/**
 * Fixture view models, typed actions, and pure rules for the Soundpack
 * composites: PresetList, SoundpackLibrary, PackDetails, InstallTarget, and\r
 * InstallConfirmation.
 *
 * Each model is plain data. The owner makes a copy for each update and sends
 * it with setModel. The composite keeps its copy until the next update. Any
 * thread can make or copy a model or an event. They cannot fail.
 *
 * A composite sends each event on the JUCE message thread. The event is a
 * copy. The receiver can keep it. The callback can send a new model to the
 * composite. The callback must not delete the composite. A composite does not
 * store the result of an event. It opens no file, dialog, or install job. The
 * owner changes its fixture data and sends a new model.
 *
 * The free functions are pure. Any thread can call them. They cannot fail.
 */
namespace solstice::ui
{
/** Preset folder in the package. ROLI Studio Player shows MPE and Standard presets in different lists. */
enum class PresetType
{
    Mpe,
    Standard
};

/** One preset of the active pack. */
struct PresetItem
{
    juce::String id;   // stable preset ID in the pack workspace
    juce::String name; // display name. The package file name uses it.
    juce::String uuid; // 32 lowercase hexadecimal characters
    PresetType type { PresetType::Mpe };
    bool checked { false }; // true puts the preset into the package
};

/** View model for PresetList. */
struct PresetListModel
{
    juce::String id;     // automation ID of the composite
    juce::String packId; // workspace ID of the active pack. Each event carries it.
    std::vector<PresetItem> presets; // display order
    juce::String searchText;
    bool enabled { true }; // false during an install
};

/** Kind of action in a PresetListEvent. */
enum class PresetAction
{
    Search,     // the search text changed. PresetListEvent::text has the new text.
    Check,      // change the checkbox of each preset in presetIds to checked
    SetType,    // move the one preset in presetIds to type
    AddFromFile // ask the owner to select preset files. The composite opens no dialog.
};

/** One action from PresetList. */
struct PresetListEvent
{
    PresetAction action { PresetAction::Check };
    juce::String packId;
    juce::StringArray presetIds;
    bool checked { false };
    PresetType type { PresetType::Mpe };
    juce::String text;
};

/** Receives each PresetList event. */
using PresetListCallback = std::function<void(const PresetListEvent&)>;

/** Install state of one pack. ListRow selection and check state show "selected". */
enum class PackStatus
{
    Draft,
    Valid,
    Invalid,
    Installing,
    Installed,
    Failed
};

/** One pack in the library. */
struct PackItem
{
    juce::String id;   // stable workspace ID. It stays the same after a rename.
    juce::String name;
    int mpeCount { 0 };
    int standardCount { 0 };
    PackStatus status { PackStatus::Draft };
    bool checked { false }; // batch selection for Install Selected
};

/** View model for SoundpackLibrary. */
struct SoundpackLibraryModel
{
    juce::String id;           // automation ID of the composite
    std::vector<PackItem> packs; // display order
    juce::String activePackId; // the pack that the other composites edit. Empty means no active pack.
    bool enabled { true };     // false during an install
};

/** Kind of action in a LibraryEvent. */
enum class LibraryAction
{
    Select,    // make packId the active pack
    Check,     // change the batch checkbox of packId to checked
    New,       // ask the owner to make an empty draft pack
    Duplicate, // ask the owner to copy packId
    Delete,    // ask the owner to remove packId from the workspace
    Import     // ask the owner to select a pack to import. The composite opens no dialog.
};

/** One action from SoundpackLibrary. packId is empty for New and Import. */
struct LibraryEvent
{
    LibraryAction action { LibraryAction::Select };
    juce::String packId;
    bool checked { false };
};

/** Receives each SoundpackLibrary event. */
using LibraryCallback = std::function<void(const LibraryEvent&)>;

/** View model for PackDetails. */
struct PackDetailsModel
{
    juce::String id;     // automation ID of the composite
    juce::String packId; // workspace ID of the active pack. Empty means no active pack. The controls are then disabled.
    std::uint64_t draftRevision { 0 }; // revision of the draft that the fields show. Each event carries it.
    juce::String name;
    juce::String nameError;       // text under the Name field. Empty means the name is valid.
    juce::String manifestId;      // Pack ID in the manifest. It is not the workspace ID.
    juce::String manifestIdError; // text under the Pack ID field. Empty means the ID is valid.
    juce::String version;
    juce::String versionError; // text under the Version field. Empty means the version is valid.
    juce::String author;
    juce::String description;    // can contain line breaks
    juce::Image coverArt;        // in-memory fixture image. A null image means no cover art.
    juce::String coverArtDetail; // caption under the well, for example "1024 x 1024 PNG"
    bool canSave { false };      // true when the draft revision has changes that Save Pack did not mark as saved
    bool enabled { true };       // false during an install
};

/** Kind of action in a PackDetailsEvent. */
enum class PackDetailsAction
{
    Rename,         // PackDetailsEvent::text has the committed name
    SetManifestId,  // PackDetailsEvent::text has the committed Pack ID
    SetVersion,     // PackDetailsEvent::text has the committed version
    SetAuthor,      // PackDetailsEvent::text has the committed author
    SetDescription, // PackDetailsEvent::text has the committed description with its line breaks
    SelectImage,    // ask the owner to select an image. The composite opens no dialog.
    Crop,           // ask the owner to crop the cover art
    SavePack        // mark PackDetailsEvent::revision of the pack as saved
};

/** One action from PackDetails. packId is the workspace ID and revision is the model draftRevision. */
struct PackDetailsEvent
{
    PackDetailsAction action { PackDetailsAction::Rename };
    juce::String packId;
    juce::String text;
    std::uint64_t revision { 0 };
};

/** Receives each PackDetails event. */
using PackDetailsCallback = std::function<void(const PackDetailsEvent&)>;

/** What Install Selected does when the target folder has a pack with the same name. */
enum class CollisionPolicy
{
    BackUpAndReplace,
    Skip
};

/** One row of the package preview tree. */
struct PackageNode
{
    juce::String name; // a folder name ends with a backslash
    int depth { 0 };   // 0 is the pack folder
    bool folder { false };
};

/** State of one pack in an install job. The first five states are running states. The others are results. */
enum class PackInstallState
{
    Waiting,          // the job installs an earlier pack first
    Staging,          // the job writes the pack to its stage folder
    BackingUp,        // the job moves the installed pack to its backup
    Installing,       // the job moves the staged pack to the target
    RollingBack,      // the job moves the backup back to the target
    Installed,        // the pack is in place
    Skipped,          // the Skip policy kept the installed pack
    Invalid,          // the frozen pack failed validation. No file changed.
    PreviewChanged,   // the pack or its target changed after the preview. No file changed.
    StageFailed,      // staging failed. The installed pack did not change.
    RolledBack,       // the old pack is back in place
    RecoveryRequired  // Solstice kept the journal and the copies. The detail gives the path and the error.
};

/** Progress or result of one pack in an install job. */
struct PackProgressItem
{
    juce::String packId; // workspace ID
    juce::String name;
    PackInstallState state { PackInstallState::Waiting };
    double progress { 0.0 }; // 0 to 1. Only a running state shows it.
    juce::String detail;     // operation, path, and reason of a result. Empty shows no detail line.
};

/** One read-only ROLI Studio Player patch badge. Onboarding owns the patch. INSTALL only shows the state. */
struct PatchBadge
{
    juce::String text; // for example "Studio Player EXE 1.4.1 patched"
    StatusTone tone { StatusTone::Caption };
};

/** View model for InstallTarget. */
struct InstallTargetModel
{
    juce::String id;               // automation ID of the composite
    juce::String destination;      // resolved Soundpacks root. The user cannot edit it.
    juce::String destinationError; // text under the Target text. Empty means the root is available.
    CollisionPolicy policy { CollisionPolicy::BackUpAndReplace };
    std::vector<ValidationModel> validation;        // results for the selected packs
    std::vector<ValidationModel> previewValidation; // results from the active pack plan
    std::vector<PackageNode> preview;               // planned files of the active pack
    juce::StringArray selectedPackIds;       // checked packs, in library order
    bool installing { false };
    std::vector<PackProgressItem> progress; // one row for each pack of the current or last job, in job order
    std::vector<PatchBadge> patchBadges;    // the EXE and VST3 patch state. Empty shows no badge group.
    juce::String roliFolder;                // ROLI folder in Public Documents. Empty means Windows did not report it.
};

/** Kind of action in an InstallTargetEvent. */
enum class InstallAction
{
    SetPolicy,      // InstallTargetEvent::policy has the new policy for the active pack
    InstallSelected,// ask the owner to validate packIds and show the confirmation
    OpenRoliSetup,  // open the optional ROLI file and folder setup page
    OpenRoliFolder  // open the ROLI folder in Public Documents in File Explorer
};

/** One action from InstallTarget. The owner uses its resolved root as the target. */
struct InstallTargetEvent
{
    InstallAction action { InstallAction::InstallSelected };
    CollisionPolicy policy { CollisionPolicy::BackUpAndReplace };
    juce::StringArray packIds;
};

/** Receives each InstallTarget event. */
using InstallTargetCallback = std::function<void(const InstallTargetEvent&)>;

/** Enabled state of Install Selected, the line of text under it, and the help notice when it is disabled. */
struct InstallReadiness
{
    bool enabled { false };
    juce::String text;
    std::optional<HelpNotice> notice; // the reason and the next action. An enabled button has no notice.
};

/** What the install job will do with one pack of the confirmed batch. */
enum class PlannedAction
{
    New,     // no pack is at the target
    Replace, // the installed pack moves to a backup. The user must approve it.
    Skip,    // the Skip policy keeps the installed pack
    Blocked  // the target cannot take the pack. errorText gives the path and the reason.
};

/** One pack in the batch confirmation. */
struct PlannedPack
{
    juce::String packId;        // workspace ID
    std::uint64_t revision { 0 }; // draft revision of the preview
    juce::String name;
    juce::Image coverArt; // a null image shows an empty well
    int mpeCount { 0 };
    int standardCount { 0 };
    juce::String manifestId;
    juce::String version;
    PlannedAction action { PlannedAction::New };
    juce::String installPath;      // target folder relative to the Soundpacks parent, for example "Soundpacks\Night Keys"
    juce::String installedVersion; // version of the installed pack for Replace and Skip
    juce::String backupPath;       // planned backup folder for Replace
    juce::String errorText;        // reason for Blocked
    bool approved { false };       // the user approved the replacement
};

/** View model for InstallConfirmation. */
struct InstallConfirmationModel
{
    juce::String id;        // automation ID of the panel
    juce::String previewId; // preview that made the plan. Each event carries it.
    juce::String target;    // resolved Soundpacks root
    std::vector<PlannedPack> packs; // library order
    ValidationModel validation;     // batch validation summary
};

/** Kind of action in a ConfirmationEvent. */
enum class ConfirmationAction
{
    Approve, // ConfirmationEvent::approved has the new approval of packId
    Cancel,  // close the confirmation and release the preview
    Install  // start the job. approvedPackIds has each approved replacement.
};

/** One action from InstallConfirmation. */
struct ConfirmationEvent
{
    ConfirmationAction action { ConfirmationAction::Cancel };
    juce::String previewId;
    juce::String packId;
    bool approved { false };
    juce::StringArray approvedPackIds;
};

/** Receives each InstallConfirmation event. */
using ConfirmationCallback = std::function<void(const ConfirmationEvent&)>;

/** Enabled state and text of the confirmation install button. */
struct ConfirmationReadiness
{
    bool enabled { false };
    int installCount { 0 }; // packs that the job will install: New and Replace
    juce::String buttonText; // for example "Install 2 Packs"
    juce::String text;       // the next step or the result of the install
};

/** Returns "MPE" or "Standard". */
juce::String presetTypeName(PresetType type);

/**
 * Returns the indices of the presets that match a search text, in display
 * order. Empty text matches each preset.
 */
std::vector<std::size_t> filterPresets(const std::vector<PresetItem>& presets, const juce::String& searchText);

/** Returns the badge text of a pack status, for example "Installed". */
juce::String packStatusText(PackStatus status);

/** Returns the badge tone of a pack status. */
StatusTone packStatusTone(PackStatus status);

/** Returns the detail line of a pack row, for example "3 MPE · 2 Standard". */
juce::String packContentsText(const PackItem& pack);

/** Returns the IDs of the checked packs in library order. */
juce::StringArray checkedPackIds(const SoundpackLibraryModel& library);

/** Returns true if Duplicate and Delete accept the active pack. */
bool canChangeActivePack(const SoundpackLibraryModel& library);

/** Returns the help notice of a control that waits for the install job to end. */
HelpNotice installRunningNotice();

/** Returns the visible option text of a collision policy. */
juce::String collisionPolicyText(CollisionPolicy policy);

/** Returns the enabled state of Install Selected and the reason text under it. */
InstallReadiness installReadiness(const InstallTargetModel& model);

/** Returns the badge text of an install state, for example "Recovery required". */
juce::String packInstallStateText(PackInstallState state);

/** Returns the badge tone of an install state. */
StatusTone packInstallStateTone(PackInstallState state);

/** Returns true for a state of a pack that the job still works on. Its row shows a progress bar. */
bool isRunningState(PackInstallState state);

/** Returns the status text of a planned action, for example "Replaces installed pack". */
juce::String plannedActionText(PlannedAction action);

/** Returns the status tone of a planned action. */
StatusTone plannedActionTone(PlannedAction action);

/**
 * Returns the state of the confirmation install button. A blocked pack, a
 * replacement without approval, or a batch with no pack to install disables
 * it. The text gives the first reason, so the user sees the next step.
 */
ConfirmationReadiness confirmationReadiness(const InstallConfirmationModel& model);
} // namespace solstice::ui
