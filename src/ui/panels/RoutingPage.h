#pragma once

#include "panels/EditorPage.h"
#include "panels/RoutingMatrix.h"

namespace solstice::ui
{
/**
 * ROUTING page. It shows the RoutingMatrix at the full page width. The
 * shared SYNTH workspace does not repeat here, because each control has one
 * page. The page lays out again when the advanced area opens or closes.
 *
 * Each ControlEvent of the matrix goes to the callback. The page does not
 * store a value. The owner sends a new model. The app owns the page.
 * Construct, update, and use it on the JUCE message thread. It writes no disk
 * state. Allocation can throw an exception. Other operations cannot fail.
 */
class RoutingPage final : public EditorPage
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

protected:
    /** Places the matrix at the full content width. */
    int layoutContent(juce::Rectangle<int> area, bool apply) override;

private:
    RoutingMatrix matrix_;
    ControlEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingPage)
};
} // namespace solstice::ui
