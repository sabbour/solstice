#pragma once

#include "components/ActionButton.h"
#include "components/MessageBanner.h"
#include "components/PageLayout.h"
#include "components/ProgressBar.h"
#include "components/SectionTile.h"
#include "components/TextLine.h"
#include "panels/OnboardingControls.h"

#include <array>
#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * Onboarding page. The app owns it and shows it inside AppShell. Construct
 * and call every method on the JUCE message thread. The page sends user
 * actions to the callback. It calls no service and writes no disk state.
 *
 * Each file row, folder row, and button has its catalog help. A disabled
 * button keeps its help with a notice that gives the reason, so the pointer
 * can show why it is disabled. Most notices also give the next action.
 */
class OnboardingView final : public juce::Component
{
public:
    /** Page name for the AppShell top bar. */
    static constexpr const char* pageName { "ROLI Setup" };

    /** Construction calls no service. */
    OnboardingView();
    /** Destruction releases child components. */
    ~OnboardingView() override;

    /** Copies the display data and updates the controls. It cannot fail. */
    void setViewModel(const OnboardingViewModel& viewModel);
    /** Stores the callback. The page calls it on the message thread for each user action. */
    void setActionCallback(std::function<void(const OnboardingActionEvent&)> callback);
    /**
     * Returns the page topic for the Help strip. When Return to Editor is
     * disabled, the topic names the recovery check that remains. It sends no
     * action. An empty result means that the catalog has no topic.
     */
    std::optional<HelpModel> pageHelp() const;

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class TargetRow;
    class FolderRow;

    void updateControls();
    void emit(OnboardingActionEvent event) const;

    OnboardingViewModel viewModel_;
    OnboardingControls controls_;
    std::function<void(const OnboardingActionEvent&)> actionCallback_;
    PageHeader header_;
    MessageBanner banner_;
    ProgressBar progressBar_;
    SectionTile patchTile_;
    SectionTile folderTile_;
    std::unique_ptr<TargetRow> exeRow_;
    std::unique_ptr<TargetRow> vst3Row_;
    std::array<std::unique_ptr<FolderRow>, 2> folderRows_;
    TextLine backupNote_;
    TextLine continueHint_;
    ActionButton patchButton_;
    ActionButton recoverButton_;
    ActionButton createFoldersButton_;
    ActionButton retryButton_;
    ActionButton continueButton_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OnboardingView)
};
} // namespace solstice::ui
