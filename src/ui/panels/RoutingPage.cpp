#include "panels/RoutingPage.h"

namespace solstice::ui
{
RoutingPage::RoutingPage() : EditorPage("Routing")
{
    // The advanced area changes the matrix height. The page measures it again and keeps the other actions local.
    matrix_.setActionCallback([this](const SchemaPanelAction& action)
    {
        if (action.kind == SchemaPanelAction::Kind::ShowAdvanced)
            relayout();
        else if (action.kind == SchemaPanelAction::Kind::Control && callback_)
            callback_(action.control);
    });
    content().addAndMakeVisible(matrix_);
}

void RoutingPage::setModel(RoutingMatrixModel model)
{
    matrix_.setModel(std::move(model));
}

void RoutingPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

int RoutingPage::layoutContent(juce::Rectangle<int> area, bool apply)
{
    return layoutPageRow({ { &matrix_, 1.0f, [this](int width) { return matrix_.heightForWidth(width); } } }, area, false,
                         apply);
}
} // namespace solstice::ui
