#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/PathField.h"
#include "components/ProgressBar.h"
#include "components/SectionTile.h"
#include "components/ValidationMessage.h"
#include "panels/SoundpackModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Install target of the selected packs. It shows the target folder, the
 * collision policy, the validation results, the package preview tree, the
 * install progress, and the Install Selected button with the reason text
 * under it. installReadiness gives the enabled state and the reason text.
 *
 * Tab moves from the target field to Browse, the policy, and Install
 * Selected. The tree and the messages take no focus.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. While installing, it sends no event. An enabled Install Selected
 * sends the model selectedPackIds. A disabled one sends nothing. It opens
 * no dialog and starts no install job. It does not store the path or the
 * policy. The owner sends a new model. It cannot fail and writes no disk
 * state. Allocation can throw an exception.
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
     * messages hide and stay alive.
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

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    class PackageTree;

    void send(InstallTargetEvent event);
    int validationHeight() const;
    int progressHeight() const;

    InstallTargetModel model_;
    InstallReadiness readiness_;
    InstallTargetCallback callback_;
    PathField destination_;
    ComboBox policy_;
    std::vector<std::unique_ptr<ValidationMessage>> messages_;
    std::unique_ptr<PackageTree> tree_;
    ProgressBar progress_;
    ActionButton install_ { "Install Selected", ActionButton::Variant::Primary };
    juce::Rectangle<int> validationTitle_;
    juce::Rectangle<int> treeTitle_;
    juce::Rectangle<int> progressText_;
    juce::Rectangle<int> reasonText_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstallTarget)
};
} // namespace solstice::ui
