#pragma once

#include "panels/WorkflowPage.h"
#include "panels/InstallTarget.h"
#include "panels/PackDetails.h"
#include "panels/PresetList.h"
#include "panels/SoundpackLibrary.h"

#include <functional>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * One in-memory pack of the Phase 2 workspace. The presets and the cover art
 * are fixture data. Phase 2 writes no pack to disk. Plain data. Any thread
 * can make or copy it. Allocation can throw an exception.
 */
struct FixturePack
{
    PackItem item;
    juce::String manifestId;
    juce::String version;
    juce::String author;
    juce::String description;
    std::uint64_t revision { 1 };      // each accepted edit adds one
    std::uint64_t savedRevision { 1 }; // the revision that Save Pack marked as saved
    std::vector<PresetItem> presets;
    juce::Image coverArt; // a null image means no cover art
    juce::String coverArtDetail;
    std::vector<PackageNode> preview;
};

/**
 * In-memory Soundpack workspace of the INSTALL page. The tests and the
 * component gallery use it. The app builds the page model from the persistent
 * workspace. Plain data. Any thread can make or copy it.
 * Allocation can throw an exception.
 */
struct SoundpackWorkspace
{
    std::vector<FixturePack> packs; // library order
    juce::String activePackId;      // empty means no active pack
    juce::String presetSearch;
    juce::String destination; // resolved Soundpacks root. The user cannot change it.
    juce::String roliFolder;  // resolved ROLI folder in Public Documents
    CollisionPolicy policy { CollisionPolicy::BackUpAndReplace };
    std::vector<PatchBadge> patchBadges; // read-only ROLI Studio Player patch state
};

/**
 * Returns the Phase 2 workspace fixture: four packs with presets and cover
 * art drawn with token colors. Call it on the JUCE message thread, because it
 * draws an image. Allocation can throw an exception.
 */
SoundpackWorkspace soundpackWorkspaceFixture();

/** View models of the four INSTALL composites. Plain data. Any thread can make or copy it. */
struct InstallPageModel
{
    SoundpackLibraryModel library;
    PackDetailsModel details;
    PresetListModel presets;
    InstallTargetModel target;
};

/**
 * Makes the INSTALL view models from a workspace. The pack counts come from
 * the preset types. The validation checks the UUIDs and the names of the
 * checked packs. Save Pack is enabled when the active pack revision is not
 * the saved revision. Any thread can call it. Allocation can throw an
 * exception.
 */
InstallPageModel makeInstallPageModel(const SoundpackWorkspace& workspace);

/** One action from InstallPage. The page sends it on the JUCE message thread. The receiver can keep it. */
using InstallPageAction = std::variant<LibraryEvent, PackDetailsEvent, PresetListEvent, InstallTargetEvent>;
/** Receives each action from InstallPage. The callback must not delete the page. */
using InstallPageCallback = std::function<void(const InstallPageAction&)>;

/**
 * INSTALL page. It shows the SoundpackLibrary and PackDetails in the top
 * row and the PresetList and InstallTarget in the bottom row. The wide layout
 * has three columns: the library over the presets, the pack details, and the
 * install target. Thus the editor canvas shows Install Selected and PRESETS
 * with no scroll. The narrow layout has one column. Each event of a
 * composite goes to the callback. The page opens no file or dialog and
 * installs nothing. The owner changes the
 * workspace and sends a new model. The page lays out again after each model,
 * because a search changes the preset list height.
 *
 * Each control of the composites has its catalog help. A disabled control
 * keeps its help with a notice that gives the reason. Most notices also give
 * the next action.
 *
 * The app owns the page. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class InstallPage final : public WorkflowPage
{
public:
    /** Makes the composites with empty models. */
    InstallPage();

    /** Shows a model in each composite. */
    void setModel(InstallPageModel model);
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(InstallPageCallback callback);
    /**
     * Returns the page topic for the Help strip. When Install Selected is
     * disabled, the topic has its notice, so F1 gives the reason without
     * focus on the button. It sends no action. An empty result means that the
     * catalog has no topic.
     */
    std::optional<HelpModel> pageHelp() const;

    /** Returns the library. The page owns it. */
    SoundpackLibrary& library() noexcept { return library_; }
    /** Returns the pack details. The page owns them. */
    PackDetails& details() noexcept { return details_; }
    /** Returns the preset list. The page owns it. */
    PresetList& presets() noexcept { return presets_; }
    /** Returns the install target. The page owns it. */
    InstallTarget& target() noexcept { return target_; }

protected:
    /** Places the four composites in three columns, in two rows of two, or in one column at the narrow width. */
    int layoutContent(juce::Rectangle<int> area, bool apply) override;

private:
    void send(const InstallPageAction& action);

    SoundpackLibrary library_;
    PackDetails details_;
    PresetList presets_;
    InstallTarget target_;
    InstallPageCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstallPage)
};
} // namespace solstice::ui
