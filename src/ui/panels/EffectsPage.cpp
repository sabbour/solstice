#include "panels/EffectsPage.h"

namespace solstice::ui
{
EffectsPage::EffectsPage() : EditorPage("Effects")
{
    // A slot selection or the advanced area can change the inspector height. The page measures the chain again.
    chain_.setActionCallback([this](const SchemaPanelAction& action)
    {
        if (action.kind == SchemaPanelAction::Kind::Control)
        {
            if (callback_)
                callback_(action.control);
            return;
        }

        relayout();
    });
    content().addAndMakeVisible(chain_);
}

void EffectsPage::setModel(EffectChainModel model)
{
    chain_.setModel(std::move(model));
}

void EffectsPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

int EffectsPage::layoutContent(juce::Rectangle<int> area, bool apply)
{
    return layoutPageRow({ { &chain_, 1.0f, [this](int width) { return chain_.heightForWidth(width); } } }, area, false,
                         apply);
}
} // namespace solstice::ui
