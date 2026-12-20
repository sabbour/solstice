#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/ProgressBar.h"
#include "components/SectionTile.h"
#include "components/StatusBadge.h"
#include "components/TextLine.h"
#include "components/TextField.h"
#include "components/ValidationMessage.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Install target of the selected packs. It shows the resolved Soundpacks
 * root as read-only text, the collision policy, the validation results, the
 * active package plan and its errors, one progress row for each pack of the install job,
 * the Install Selected button with the reason text under it, and the
 * read-only ROLI Studio Player patch badges. The ROLI FOLDER group at the end
 * shows the resolved ROLI folder, the steps to restore a ROLI backup into it,
 * Open ROLI folder, and ROLI Setup.
 * installReadiness gives the enabled state and the reason text. A row with a
 * result shows its detail, for example the path and the error that stopped a
 * recovery.
 *
 * Tab moves from the read-only Target text to the policy and Install
 * Selected. The tree, the messages, and the progress rows take no focus.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. While installing, it sends no event. An enabled Install Selected
 * sends the model selectedPackIds. A disabled one sends nothing. It sends no
 * path, because the owner resolves the root. ROLI Setup and Open ROLI folder
 * send their events also while installing, because they do not change the
 * job. It opens no dialog or folder and starts no install job. It does not store the policy. The owner sends a new model. It
 * cannot fail and writes no disk state. Allocation can throw an exception.
 */
class InstallTarget final : public SectionTile
{
public:
    /** Construction cannot fail. */
    InstallTarget();
    /** Destruction cannot fail. */
    ~InstallTarget() override;

    /**
     * Shows a model. The model ID is the component ID. Surplus validation
     * messages and progress rows hide and stay alive.
     */
    void setModel(InstallTargetModel model);
    /** Returns the last model. */
    const InstallTargetModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(InstallTargetCallback callback);
    /** Returns the height for the current model. The height does not depend on the width. */
    int preferredHeight() const;
    /** Returns the enabled state and the reason text of the current model. */
    const InstallReadiness& readiness() const noexcept { return readiness_; }

    /** Sends InstallSelected with the selected pack IDs if Install Selected is enabled. */
    void installSelected();
    /** Sends OpenRoliSetup without changing the install job. */
    void openRoliSetup();
    /** Sends OpenRoliFolder without changing the install job. */
    void openRoliFolder();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class PackageTree;
    class ProgressRow;

    void send(InstallTargetEvent event);
    int validationHeight() const;
    int progressHeight() const;
    int badgeHeight() const;

    InstallTargetModel model_;
    std::vector<ValidationModel> shownValidation_;
    InstallReadiness readiness_;
    InstallTargetCallback callback_;
    TextField destination_;
    ComboBox policy_;
    std::vector<std::unique_ptr<ValidationMessage>> messages_;
    std::unique_ptr<PackageTree> tree_;
    std::vector<std::unique_ptr<ProgressRow>> rows_;
    std::vector<std::unique_ptr<StatusBadge>> badges_;
    ActionButton install_ { "Install Selected", ActionButton::Variant::Primary };
    ActionButton roliSetup_ { "ROLI Setup", ActionButton::Variant::Secondary };
    TextLine roliPath_ { tokens::type::detail };
    TextLine roliSteps_ { tokens::type::detail, juce::Justification::topLeft };
    ActionButton openRoliFolder_ { "Open ROLI folder", ActionButton::Variant::Secondary };
    juce::Rectangle<int> validationTitle_;
    juce::Rectangle<int> treeTitle_;
    juce::Rectangle<int> progressTitle_;
    juce::Rectangle<int> reasonText_;
    juce::Rectangle<int> badgeTitle_;
    juce::Rectangle<int> roliTitle_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstallTarget)
};
} // namespace solstice::ui
