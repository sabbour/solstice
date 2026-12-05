#include "panels/LfoEditor.h"

namespace solstice::ui
{
LfoShape lfoShapeFromFixtureIndex(int index)
{
    // Placeholder order until #6 adds evidence for the real index of each shape.
    switch (index)
    {
        case 0:
            return LfoShape::Sine;
        case 1:
            return LfoShape::Triangle;
        case 2:
            return LfoShape::RampUp;
        case 3:
            return LfoShape::RampDown;
        case 4:
            return LfoShape::Square;
        default:
            break;
    }

    return LfoShape::None;
}

LfoEditor::LfoEditor()
    : editor_("LFO and Multi-mod", { "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "Multi-mod 1", "Multi-mod 2" })
{
    auto graph = std::make_unique<CurveGraph>();
    graph_ = graph.get();
    // The graph has no nodes, so a keyboard focus stop on it has no action.
    graph_->setWantsKeyboardFocus(false);
    editor_.setGraph(std::move(graph), [this] { return graph_->preferredHeight(); });

    editor_.setActionCallback([this](const EditorAction& action)
    {
        if (callback_)
            callback_(action);
    });
    editor_.setSelectionCallback([this] { syncGraph(); });

    addAndMakeVisible(editor_);
    syncGraph();
}

void LfoEditor::setModel(PanelModel model)
{
    editor_.setModel(std::move(model));
    syncGraph();
}

void LfoEditor::setActionCallback(EditorActionCallback callback)
{
    callback_ = std::move(callback);
}

void LfoEditor::resized()
{
    editor_.setBounds(getLocalBounds());
}

void LfoEditor::syncGraph()
{
    const auto instance = editor_.selectedInstance();
    LfoModel lfo;
    lfo.id = specText(editor_.sections()[static_cast<std::size_t>(instance)]);
    lfo.label = lfo.id;
    lfo.enabled = editor_.model().enabled;
    
    const auto* shape = editor_.findSpec(instance, "Wave Shape");
    lfo.shape = shape != nullptr ? lfoShapeFromFixtureIndex(juce::roundToInt(controlValue(editor_.model().values, *shape)))
                                 : LfoShape::None;

    // The LFO primitive gives the cycle trace and the axis labels. The Phase node is removed, because no
    // schema field stores it.
    auto curve = lfoCurve(lfo);
    curve.nodes.clear();
    graph_->setModel(std::move(curve));
}
} // namespace solstice::ui
