#include "panels/PianoKeytracking.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
// A graph cell keeps one well height and some margin for its nodes. Four cells fit in a 1024 px editor.
constexpr int minimumGraphWidth { tokens::size::graphHeight + tokens::space::xxl };

int nameLineHeight()
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs;
}
} // namespace

CurveModel keytrackingCurveModel(const KeytrackingCurve& curve)
{
    CurveModel model;
    model.id = curve.id;
    model.label = curve.name;
    // C3 is note 60, the middle of the 0 to 120 range.
    model.xLabels = { { 0.0, "C-2" }, { 0.5, "C3" }, { 1.0, "C8" } };

    const auto& points = curve.points;
    for (std::size_t index = 0; index < points.size(); ++index)
        model.nodes.push_back({ curve.name + " point " + juce::String(static_cast<int>(index) + 1),
                                points[index],
                                { index > 0 ? points[index - 1].x : 0.0, 0.0 },
                                { index + 1 < points.size() ? points[index + 1].x : 1.0, 1.0 } });

    return model;
}

PianoKeytracking::PianoKeytracking() : SectionTile("Keytracking")
{
    setComponentID("Keytracking");
    keyboard_.setGestureCallback([this](const PianoGestureAction& action) { send(action); });
    addAndMakeVisible(keyboard_);
    setModel({});
}

void PianoKeytracking::setModel(PianoKeytrackingModel model)
{
    model_ = std::move(model);

    // Graphs stay while the curve count stays, so a node drag and the focus survive a model update.
    if (graphs_.size() != model_.curves.size())
    {
        graphs_.clear();
        for (std::size_t index = 0; index < model_.curves.size(); ++index)
        {
            auto graph = std::make_unique<CurveGraph>();
            graph->setEventCallback([this](const NodeEvent& event) { send(event); });
            addAndMakeVisible(*graph);
            graphs_.push_back(std::move(graph));
        }
    }

    for (std::size_t index = 0; index < graphs_.size(); ++index)
    {
        auto curve = keytrackingCurveModel(model_.curves[index]);
        curve.enabled = model_.enabled;
        curve.readOnly = model_.readOnly;
        graphs_[index]->setModel(std::move(curve));
    }

    // The piano edits no curve, so a read-only model leaves it playable.
    auto keyboard = model_.keyboard;
    keyboard.enabled = keyboard.enabled && model_.enabled && model_.pianoEnabled;
    if (!keyboard.enabled && keyboard.statusCaption.isEmpty())
        keyboard.statusCaption = model_.pianoStatus;
    keyboard_.setModel(std::move(keyboard));
    setSelected(model_.selected);
    setModified(model_.modified);

    resized();
    repaint();
}

void PianoKeytracking::setFeedback(std::vector<PianoNoteFeedback> feedback)
{
    keyboard_.setFeedback(std::move(feedback));
}

void PianoKeytracking::setActionCallback(PianoKeytrackingCallback callback)
{
    callback_ = std::move(callback);
}

CurveGraph* PianoKeytracking::graph(int curve) const
{
    return curve >= 0 && curve < static_cast<int>(graphs_.size()) ? graphs_[static_cast<std::size_t>(curve)].get() : nullptr;
}

int PianoKeytracking::heightForWidth(int width)
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int PianoKeytracking::layout(juce::Rectangle<int> content, bool apply)
{
    auto y = content.getY();
    const auto count = static_cast<int>(graphs_.size());

    if (apply)
        names_.assign(graphs_.size(), {});

    if (count > 0)
    {
        // Spread the graphs over the fewest rows with an equal count in each row, so four graphs give one or two rows.
        const auto fit = juce::jlimit(1, count, (content.getWidth() + tokens::space::gutter)
                                                    / (minimumGraphWidth + tokens::space::gutter));
        const auto rows = (count + fit - 1) / fit;
        const auto columns = (count + rows - 1) / rows;
        const auto cellWidth = (content.getWidth() - tokens::space::gutter * (columns - 1)) / columns;
        const auto cellHeight = nameLineHeight() + graphs_.front()->preferredHeight();

        for (int index = 0; index < count; ++index)
        {
            const auto x = content.getX() + (index % columns) * (cellWidth + tokens::space::gutter);
            const auto top = y + (index / columns) * (cellHeight + tokens::space::md);

            if (apply)
            {
                const auto slot = static_cast<std::size_t>(index);
                names_[slot] = { x, top, cellWidth, tokens::type::controlLabel.lineHeight };
                graphs_[slot]->setBounds(x, top + nameLineHeight(), cellWidth, graphs_[slot]->preferredHeight());
            }
        }

        y += rows * cellHeight + (rows - 1) * tokens::space::md + tokens::space::md;
    }

    if (apply)
        keyboard_.setBounds(content.getX(), y, content.getWidth(), keyboard_.preferredHeight());
    y += keyboard_.preferredHeight();

    return y - content.getY();
}

void PianoKeytracking::send(PianoKeytrackingAction action)
{
    // An End always passes. The keyboard ends its gestures when the model disables it, and the owner must hear it.
    const auto* gesture = std::get_if<PianoGestureAction>(&action);
    const auto release = gesture != nullptr && gesture->phase == PianoGesturePhase::End;

    if (callback_ && (model_.enabled || release))
        callback_(action);
}

void PianoKeytracking::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);

    for (std::size_t index = 0; index < names_.size() && index < model_.curves.size(); ++index)
        drawText(graphics, model_.curves[index].name, names_[index], tokens::type::controlLabel,
                 colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk));

}

void PianoKeytracking::resized()
{
    layout(contentBounds(), true);
}

void PianoKeytracking::mouseDown(const juce::MouseEvent& event)
{
    // A graph and the piano take their own clicks. Only a click on the tile background selects the tile.
    if (event.eventComponent == this)
        send(SelectEvent { getComponentID() });
}
} // namespace solstice::ui
