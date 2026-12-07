#pragma once

#include "components/ScrollPanel.h"
#include "panels/RoutingMatrix.h"

namespace solstice::ui
{
/**
 * ROUTING page. It fills the top panel of the fixed editor canvas with the
 * RoutingMatrix. The matrix scrolls in its panel when it needs more height.
 * The lower workspace is a separate component that AppShell places under the
 * page. The page sizes the matrix again when the advanced area opens or
 * closes.
 *
 * Each ControlEvent of the matrix goes to the callback. The page does not
 * store a value. The owner sends a new model. The app owns the page.
 * Construct, update, and use it on the JUCE message thread. It writes no disk
 * state. Allocation can throw an exception. Other operations cannot fail.
 */
class RoutingPage final : public juce::Component
{
public:
    /** Makes the matrix at the fixture values. */
    RoutingPage();

    /** Shows a model in the matrix. */
    void setModel(RoutingMatrixModel model);
    /** Sets the one callback for the control events. An empty callback drops each event. */
    void setControlCallback(ControlEventCallback callback);
    /** Returns the matrix. The page owns it. */
    RoutingMatrix& matrix() noexcept { return matrix_; }
    /** Returns the panel that shows the matrix. The page owns it. */
    ScrollPanel& panel() noexcept { return panel_; }

    /** Gives the panel the page area. JUCE calls it on the message thread. */
    void resized() override;

private:
    RoutingMatrix matrix_;
    ScrollPanel panel_ { matrix_, [this](int width) { return matrix_.heightForWidth(width); } };
    ControlEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingPage)
};
} // namespace solstice::ui