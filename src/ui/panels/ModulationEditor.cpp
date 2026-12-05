#include "panels/ModulationEditor.h"

#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
constexpr int curveColumns { 5 };

int nameHeight()
{
    return tokens::type::sectionTitle.lineHeight;
}

// The first and last points stay at the ends of the input axis. Each other point moves only between its
// neighbours, so the curve keeps its X order.
CurveModel curveModel(const DimensionCurveModel& curve, bool enabled, bool readOnly)
{
    CurveModel model;
    model.id = curve.id;
    model.label = dimensionName(curve.dimension);
    model.dimension = curve.dimension;
    model.enabled = enabled;
    model.readOnly = readOnly;

    const auto count = curve.points.size();
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto inner = index > 0 && index + 1 < count;
        model.nodes.push_back({ "Point " + juce::String(static_cast<int>(index) + 1),
                                curve.points[index],
                                { index > 0 ? curve.points[index - 1].x : 0.0, 0.0 },
                                { index + 1 < count ? curve.points[index + 1].x : 1.0, 1.0 },
                                inner,
                                true });
    }

    return model;
}
} // namespace

juce::String dimensionName(MpeDimension dimension)
{
    switch (dimension)
    {
        case MpeDimension::Strike:
            return "Strike";
        case MpeDimension::Glide:
            return "Glide";
        case MpeDimension::Slide:
            return "Slide";
        case MpeDimension::Press:
            return "Press";
        case MpeDimension::Lift:
            return "Lift";
        case MpeDimension::None:
            break;
    }

    return {};
}

ModulationModel modulationFixture()
{
    ModulationModel model;
    model.curves = {
        { "modulation.strike", MpeDimension::Strike, { { 0.0, 0.0 }, { 0.5, 0.3 }, { 1.0, 1.0 } } },
        { "modulation.glide", MpeDimension::Glide, { { 0.0, 0.0 }, { 0.5, 0.5 }, { 1.0, 1.0 } } },
        { "modulation.slide", MpeDimension::Slide, { { 0.0, 0.0 }, { 0.5, 0.6 }, { 1.0, 1.0 } } },
        { "modulation.press", MpeDimension::Press, { { 0.0, 0.0 }, { 0.5, 0.25 }, { 1.0, 1.0 } } },
        { "modulation.lift", MpeDimension::Lift, { { 0.0, 0.0 }, { 0.5, 0.5 }, { 1.0, 1.0 } } },
    };
    model.sources = { "Strike", "Glide", "Slide", "Press", "Lift", "LFO 1", "LFO 2", "Envelope 2", "Macro 1", "Macro 2" };
    model.destinations = { "Amp Level", "Filter 1 Cutoff", "Filter 2 Cutoff", "Source 1 Level", "Source 1 Pan", "Pitch" };
    model.connections = {
        { "modulation.connection1", 0, 0, 0.8, { { 0.0, 0.0 }, { 0.5, 0.3 }, { 1.0, 1.0 } } },
        { "modulation.connection2", 3, 1, 0.45, { { 0.0, 0.0 }, { 0.4, 0.6 }, { 1.0, 1.0 } } },
        { "modulation.connection3", 2, 4, 0.3, { { 0.0, 0.0 }, { 1.0, 1.0 } } },
        { "modulation.connection4", 5, 2, -0.25, { { 0.0, 0.5 }, { 0.25, 1.0 }, { 0.75, 0.0 }, { 1.0, 0.5 } } },
    };
    return model;
}

class ModulationEditor::CurvePanel final : public juce::Component
{
public:
    explicit CurvePanel(ModulationEditor& owner)
    {
        // A curve point has no schema field, so the node event goes to the owner unchanged.
        graph_.setEventCallback([&owner](const NodeEvent& event) { owner.send(event); });
        addAndMakeVisible(graph_);
    }

    void setModel(const DimensionCurveModel& curve, bool enabled, bool readOnly)
    {
        dimension_ = curve.dimension;
        enabled_ = enabled;
        setTitle(dimensionName(dimension_));
        graph_.setModel(curveModel(curve, enabled, readOnly));
        repaint();
    }

    CurveGraph& graph() noexcept { return graph_; }
    MpeDimension dimension() const noexcept { return dimension_; }

    int preferredHeight() const { return nameHeight() + tokens::space::xs + graph_.preferredHeight(); }

    void paint(juce::Graphics& graphics) override
    {
        // The name is in the hue, so color and text both identify the dimension. A disabled name uses the
        // disabled ink and keeps the text.
        const auto ink = colour(enabled_ ? dimensionColour(dimension_) : tokens::colour::disabledInk);
        drawText(graphics, dimensionName(dimension_).toUpperCase(), getLocalBounds().withHeight(nameHeight()),
                 tokens::type::sectionTitle, ink);
    }

    void resized() override
    {
        graph_.setBounds(getLocalBounds().withTrimmedTop(nameHeight() + tokens::space::xs));
    }

private:
    CurveGraph graph_;
    MpeDimension dimension_ { MpeDimension::None };
    bool enabled_ { true };
};

class ModulationEditor::ConnectionRow final : public juce::Component
{
public:
    explicit ConnectionRow(ModulationEditor& owner)
    {
        // Row controls have connection IDs, so each event goes to the owner unchanged.
        const auto forward = [&owner](const ControlEvent& event) { owner.send(event); };
        source_.setEventCallback(forward);
        destination_.setEventCallback(forward);
        weight_.setEventCallback(forward);
        addAndMakeVisible(source_);
        addAndMakeVisible(destination_);
        addAndMakeVisible(weight_);
    }

    void setModel(const ModulationConnectionModel& connection, int number, const ModulationModel& owner)
    {
        number_ = number;
        curve_ = connection.curve;
        enabled_ = owner.enabled;
        setTitle("Connection " + juce::String(number));

        // A compact combo box and a normal slider have the same field height, so the row fields align.
        source_.setOptions(owner.sources);
        source_.setModel(choice(connection.id + ".source", "Source", connection.source, owner.sources.size(), owner));
        destination_.setOptions(owner.destinations);
        destination_.setModel(choice(connection.id + ".destination", "Destination", connection.destination,
                                     owner.destinations.size(), owner));

        ControlModel weight;
        weight.id = connection.id + ".weight";
        weight.label = "Weight";
        weight.value = connection.weight;
        weight.minimum = -1.0;
        weight.maximum = 1.0;
        weight.enabled = owner.enabled;
        weight.readOnly = owner.readOnly;
        weight_.setModel(std::move(weight));
        repaint();
    }

    int preferredHeight() const { return juce::jmax(source_.preferredHeight(), weight_.preferredHeight()); }

    void paint(juce::Graphics& graphics) override
    {
        const auto field = fieldRow();
        ControlState state;
        state.enabled = enabled_;
        const auto palette = controlPalette(state);

        drawText(graphics, juce::String(number_), field.withX(0).withWidth(tokens::space::xl), tokens::type::controlValue,
                 palette.ink, juce::Justification::centredLeft);

        const auto thumbnail = thumbnailBounds();
        drawText(graphics, "Curve", thumbnail.withY(0).withHeight(tokens::type::controlLabel.lineHeight),
                 tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);

        // The curve is a static preview in the field row, so it aligns with the row controls.
        drawPreviewWell(graphics, thumbnail.withY(field.getY()).withHeight(field.getHeight()).toFloat(), curve_, enabled_);
    }

    void resized() override
    {
        // Columns: number, source, destination, and weight share the width. The curve preview has a fixed width.
        auto area = getLocalBounds().withTrimmedLeft(tokens::space::xl);
        area.removeFromRight(tokens::size::curveThumbnailWidth + tokens::space::gutter);
        const auto column = (area.getWidth() - tokens::space::gutter * 2) / 3;
        source_.setBounds(area.removeFromLeft(column).withHeight(source_.preferredHeight()));
        area.removeFromLeft(tokens::space::gutter);
        destination_.setBounds(area.removeFromLeft(column).withHeight(destination_.preferredHeight()));
        area.removeFromLeft(tokens::space::gutter);
        weight_.setBounds(area.withHeight(weight_.preferredHeight()));
    }

private:
    static ControlModel choice(juce::String id, juce::String label, int value, int count, const ModulationModel& owner)
    {
        ControlModel model;
        model.id = std::move(id);
        model.label = std::move(label);
        model.value = value;
        model.minimum = 0.0;
        model.maximum = juce::jmax(0, count - 1);
        model.compact = true;
        model.enabled = owner.enabled;
        model.readOnly = owner.readOnly;
        return model;
    }

    // The field row is under the label row, the same as in each value primitive.
    juce::Rectangle<int> fieldRow() const
    {
        const auto top = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        return { 0, top, getWidth(), tokens::size::compactControlHeight };
    }

    juce::Rectangle<int> thumbnailBounds() const
    {
        return getLocalBounds().removeFromRight(tokens::size::curveThumbnailWidth);
    }

    ComboBox source_;
    ComboBox destination_;
    HorizontalSlider weight_;
    std::vector<GraphPoint> curve_;
    int number_ { 0 };
    bool enabled_ { true };
};

ModulationEditor::ModulationEditor()
{
    addAndMakeVisible(curvesTile_);
    addAndMakeVisible(connectionsTile_);
}

ModulationEditor::~ModulationEditor() = default;

void ModulationEditor::setModel(ModulationModel model)
{
    model_ = std::move(model);
    // The structural model has no fixture values to compare, so the owner gives the modified state.
    curvesTile_.setModified(model_.modified);

    // Child components stay while the counts stay, so focus and a node selection survive a value update.
    if (curves_.size() != model_.curves.size())
    {
        curves_.clear();
        for (std::size_t index = 0; index < model_.curves.size(); ++index)
            curvesTile_.addAndMakeVisible(*curves_.emplace_back(std::make_unique<CurvePanel>(*this)));
    }

    if (rows_.size() != model_.connections.size())
    {
        rows_.clear();
        for (std::size_t index = 0; index < model_.connections.size(); ++index)
            connectionsTile_.addAndMakeVisible(*rows_.emplace_back(std::make_unique<ConnectionRow>(*this)));
    }

    for (std::size_t index = 0; index < curves_.size(); ++index)
        curves_[index]->setModel(model_.curves[index], model_.enabled, model_.readOnly);

    for (std::size_t index = 0; index < rows_.size(); ++index)
        rows_[index]->setModel(model_.connections[index], static_cast<int>(index) + 1, model_);

    resized();
    repaint();
}

void ModulationEditor::setActionCallback(EditorActionCallback callback)
{
    callback_ = std::move(callback);
}

CurveGraph* ModulationEditor::curveGraph(MpeDimension dimension) const
{
    for (const auto& curve : curves_)
        if (curve->dimension() == dimension)
            return &curve->graph();

    return nullptr;
}

int ModulationEditor::curvesHeight() const
{
    return SectionTile::heightForContent(curves_.empty() ? 0 : curves_.front()->preferredHeight());
}

int ModulationEditor::connectionsHeight() const
{
    // An empty list keeps one caption line for its empty state.
    if (rows_.empty())
        return SectionTile::heightForContent(tokens::type::caption.lineHeight);

    auto total = 0;
    for (const auto& row : rows_)
        total += row->preferredHeight();

    return SectionTile::heightForContent(total + tokens::space::md * (static_cast<int>(rows_.size()) - 1));
}

// The heights do not depend on the width. The five curves and each row stretch across the tile.
int ModulationEditor::heightForWidth(int) const
{
    return curvesHeight() + tokens::space::gutter + connectionsHeight();
}

void ModulationEditor::resized()
{
    const auto width = getWidth();
    curvesTile_.setBounds(0, 0, width, curvesHeight());
    connectionsTile_.setBounds(0, curvesTile_.getBottom() + tokens::space::gutter, width, connectionsHeight());

    // The five curves always share one row, so the dimensions read left to right in a fixed order.
    const auto content = curvesTile_.contentBounds();
    const auto columns = juce::jmax(curveColumns, static_cast<int>(curves_.size()));
    const auto cellWidth = (content.getWidth() - tokens::space::gutter * (columns - 1)) / columns;
    for (std::size_t index = 0; index < curves_.size(); ++index)
        curves_[index]->setBounds(content.getX() + static_cast<int>(index) * (cellWidth + tokens::space::gutter),
                                  content.getY(),
                                  cellWidth,
                                  curves_[index]->preferredHeight());

    auto rows = connectionsTile_.contentBounds();
    for (const auto& row : rows_)
    {
        row->setBounds(rows.removeFromTop(row->preferredHeight()));
        rows.removeFromTop(tokens::space::md);
    }
}

void ModulationEditor::paintOverChildren(juce::Graphics& graphics)
{
    if (rows_.empty())
        drawText(graphics, "No connections",
                 connectionsTile_.contentBounds().withHeight(tokens::type::caption.lineHeight) + connectionsTile_.getPosition(),
                 tokens::type::caption);
}

void ModulationEditor::send(const EditorAction& action)
{
    if (callback_)
        callback_(action);
}
} // namespace solstice::ui
