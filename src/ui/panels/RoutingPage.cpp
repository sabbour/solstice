#include "panels/RoutingPage.h"

namespace solstice::ui
{
RoutingPage::RoutingPage()
{
    setTitle("Routing");
    // The advanced area changes the matrix height. The page measures it again and keeps the other actions local.
    matrix_.setActionCallback([this](const SchemaPanelAction& action)
    {
        if (action.kind == SchemaPanelAction::Kind::ShowAdvanced)
            panel_.relayout();
        else if (action.kind == SchemaPanelAction::Kind::Control && callback_)
            callback_(action.control);
    });
    addAndMakeVisible(panel_);
}

void RoutingPage::setModel(RoutingMatrixModel model)
{
    matrix_.setModel(std::move(model));
}

void RoutingPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

void RoutingPage::resized()
{
    panel_.setBounds(getLocalBounds());
    panel_.relayout();
}
} // namespace solstice::ui