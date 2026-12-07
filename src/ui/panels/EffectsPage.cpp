#include "panels/EffectsPage.h"

namespace solstice::ui
{
EffectsPage::EffectsPage()
{
    setTitle("Effects");
    // A slot selection or the advanced area can change the inspector height. The page measures the chain again.
    chain_.setActionCallback([this](const SchemaPanelAction& action)
    {
        if (action.kind == SchemaPanelAction::Kind::Control)
        {
            if (callback_)
                callback_(action.control);
            return;
        }

        panel_.relayout();
    });
    addAndMakeVisible(panel_);
}

void EffectsPage::setModel(EffectChainModel model)
{
    chain_.setModel(std::move(model));
}

void EffectsPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

void EffectsPage::resized()
{
    panel_.setBounds(getLocalBounds());
    panel_.relayout();
}
} // namespace solstice::ui