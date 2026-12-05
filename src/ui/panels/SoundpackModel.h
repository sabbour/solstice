#pragma once

#include "components/WorkflowModel.h"
#include "theme/Tokens.h"

#include <juce_graphics/juce_graphics.h>

#include <cstddef>
#include <functional>
#include <vector>

/**
 * Fixture view models, typed actions, and pure rules for the Soundpack
 * composites: PresetList, SoundpackLibrary, PackDetails, and InstallTarget.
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
    juce::String packId; // empty means no active pack. The controls are then disabled.
    juce::String name;
    juce::String nameError;      // text under the name field. Empty means the name is valid.
    juce::Image coverArt;        // in-memory fixture image. A null image means no cover art.
    juce::String coverArtDetail; // caption under the well, for example "1024 x 1024 PNG"
    bool enabled { true };       // false during an install
};

/** Kind of action in a PackDetailsEvent. */
enum class PackDetailsAction
{
    Rename,      // PackDetailsEvent::text has the committed name
    SelectImage, // ask the owner to select an image. The composite opens no dialog.
    Crop         // ask the owner to crop the cover art
};

/** One action from PackDetails. */
struct PackDetailsEvent
{
    PackDetailsAction action { PackDetailsAction::Rename };
    juce::String packId;
    juce::String text;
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

/** View model for InstallTarget. */
struct InstallTargetModel
{
    juce::String id;               // automation ID of the composite
    juce::String destination;      // Soundpacks folder
    juce::String destinationError; // text under the path field. Empty means the path is valid.
    CollisionPolicy policy { CollisionPolicy::BackUpAndReplace };
    std::vector<ValidationModel> validation; // results for the selected packs
    std::vector<PackageNode> preview;        // package of the active pack. Use packagePreview.
    juce::StringArray selectedPackIds;       // checked packs, in library order
    bool installing { false };
    double progress { 0.0 }; // 0 to 1 while installing
    juce::String progressText;
};

/** Kind of action in an InstallTargetEvent. */
enum class InstallAction
{
    SetDestination,    // InstallTargetEvent::text has the committed path
    BrowseDestination, // ask the owner to select a folder. The composite opens no dialog.
    SetPolicy,         // InstallTargetEvent::policy has the new policy
    InstallSelected    // ask the owner to validate and install packIds
};

/** One action from InstallTarget. */
struct InstallTargetEvent
{
    InstallAction action { InstallAction::InstallSelected };
    juce::String text;
    CollisionPolicy policy { CollisionPolicy::BackUpAndReplace };
    juce::StringArray packIds;
};

/** Receives each InstallTarget event. */
using InstallTargetCallback = std::function<void(const InstallTargetEvent&)>;

/** Enabled state of Install Selected and the line of text under it. */
struct InstallReadiness
{
    bool enabled { false };
    juce::String text;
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

/**
 * Returns the package tree of one pack: the pack folder, the manifest, the
 * cover art folder, and the MPE and Standard preset folders with their
 * checked presets. An empty pack name gives an empty tree.
 */
std::vector<PackageNode> packagePreview(const juce::String& packName,
                                        const std::vector<PresetItem>& presets,
                                        bool hasCoverArt);

/** Returns the visible option text of a collision policy. */
juce::String collisionPolicyText(CollisionPolicy policy);

/** Returns the enabled state of Install Selected and the reason text under it. */
InstallReadiness installReadiness(const InstallTargetModel& model);
} // namespace solstice::ui
