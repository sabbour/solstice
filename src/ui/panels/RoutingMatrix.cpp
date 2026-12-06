#include "panels/RoutingMatrix.h"

#include <optional>

namespace solstice::ui
{
namespace
{
constexpr std::string_view sectionName { "Routing" };
const juce::String routeJoin { " to " };
const juce::String gainSuffix { " Mixer Gain" };
const juce::String otherGroup { "Other" };

struct Route
{
    juce::String source;
    juce::String destination;
};

// A gain label has the form "<source> to <destination> Mixer Gain". The two names give the graph row and column.
std::optional<Route> parseRoute(const ControlSpec& spec)
{
    if (spec.kind != ControlKind::Knob)
        return std::nullopt;

    const auto label = specText(spec.label);
    const auto join = label.indexOf(routeJoin);
    if (join <= 0)
        return std::nullopt;

    auto destination = label.substring(join + routeJoin.length());
    if (destination.endsWith(gainSuffix))
        destination = destination.dropLastCharacters(gainSuffix.length());

    return Route { label.substring(0, join), destination };
}

// A control that is not a gain goes to the source whose name starts its label. "Ring Mod Enabled" goes to "Ring Mod".
juce::String groupOf(const ControlSpec& spec, const juce::StringArray& sources)
{
    if (const auto route = parseRoute(spec))
        return route->source;

    const auto label = specText(spec.label);
    juce::String match;
    for (const auto& source : sources)
        if (label.startsWith(source + " ") && source.length() > match.length())
            match = source;

    return match.isNotEmpty() ? match : otherGroup;
}

// The tile title names the source, so the label keeps only the destination. The tile is also the accessible group.
juce::String shortLabel(const ControlSpec& spec, const juce::StringArray& sources)
{
    if (const auto route = parseRoute(spec))
        return "To " + route->destination;

    const auto label = specText(spec.label);
    const auto group = groupOf(spec, sources);
    return group != otherGroup ? label.substring(group.length() + 1) : label;
}

double normalised(const ControlSpec& spec, double value)
{
    const auto range = spec.maximum - spec.minimum;
    return range > 0.0 ? juce::jlimit(0.0, 1.0, (value - spec.minimum) / range) : 0.0;
}
} // namespace

RoutingMatrix::RoutingMatrix()
    : specs_(visibleControls(sectionName))
{
    setTitle(specText(sectionName));

    std::vector<const ControlSpec*> primary;
    std::vector<const ControlSpec*> advancedSpecs;
    for (const auto* spec : specs_)
        (spec->placement == ControlPlacement::Advanced ? advancedSpecs : primary).push_back(spec);

    // The rows and columns come from the gain labels in catalog order. No ID list is in the code.
    for (const auto* spec : primary)
        if (const auto route = parseRoute(*spec))
        {
            sources_.addIfNotAlreadyThere(route->source);
            destinations_.addIfNotAlreadyThere(route->destination);
        }

    // The graph shows only Primary gains. An Advanced gain keeps its one control in the advanced area.
    cells_.assign(static_cast<std::size_t>(sources_.size() * destinations_.size()), nullptr);
    for (const auto* spec : primary)
        if (const auto route = parseRoute(*spec))
            cells_[static_cast<std::size_t>(sources_.indexOf(route->source) * destinations_.size()
                                            + destinations_.indexOf(route->destination))] = spec;

    juce::StringArray groups;
    std::vector<std::vector<const ControlSpec*>> groupSpecs;
    for (const auto* spec : primary)
    {
        const auto group = groupOf(*spec, sources_);
        if (!groups.contains(group))
        {
            groups.add(group);
            groupSpecs.emplace_back();
        }
        groupSpecs[static_cast<std::size_t>(groups.indexOf(group))].push_back(spec);
    }

    const auto forward = [this](const ControlEvent& event) { send(event); };
    const auto label = [sources = sources_](const ControlSpec& spec) { return shortLabel(spec, sources); };

    auto graph = std::make_unique<RoutingGraph>();
    graph_ = graph.get();
    graph_->setEventCallback([this](const RoutingEvent& event) { sendRoute(event); });
    graphTile_ = std::make_unique<PanelTile>(
        "Routing matrix", std::move(graph), [this] { return graph_->preferredWidth(); },
        [this](int) { return graph_->preferredHeight(); });
    addAndMakeVisible(*graphTile_);

    for (std::size_t index = 0; index < groupSpecs.size(); ++index)
    {
        auto grid = std::make_unique<SchemaControlGrid>(groupSpecs[index], forward, label);
        auto* raw = grid.get();
        grids_.push_back(raw);
        groupTiles_.push_back(std::make_unique<PanelTile>(
            groups[static_cast<int>(index)], std::move(grid), [raw] { return raw->preferredWidth(); },
            [raw](int width) { return raw->heightForWidth(width); }));
        addAndMakeVisible(*groupTiles_.back());
    }

    advanced_ = std::make_unique<AdvancedArea>(
        advancedSpecs, forward,
        [this](bool open)
        {
            resized();
            if (callback_)
                callback_({ SchemaPanelAction::Kind::ShowAdvanced, {}, -1, open });
        },
        label);
    addChildComponent(*advanced_);
    advanced_->setVisible(!advanced_->isEmpty());

    setModel({});
}

RoutingMatrix::~RoutingMatrix() = default;

void RoutingMatrix::setModel(RoutingMatrixModel model)
{
    model_ = std::move(model);

    for (auto* grid : grids_)
        grid->setValues(model_.values, model_.enabled);
    advanced_->grid().setValues(model_.values, model_.enabled);
    advanced_->disclosure().setEnabled(model_.enabled);
    graph_->setModel(graphModel());
}

void RoutingMatrix::setActionCallback(SchemaPanelCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* RoutingMatrix::control(const juce::String& schemaId) const
{
    for (auto* grid : grids_)
        if (auto* found = grid->control(schemaId))
            return found;

    return advanced_->grid().control(schemaId);
}

juce::String RoutingMatrix::cellSchemaId(RoutingIndex index) const
{
    const auto* spec = cellSpec(index);
    return spec != nullptr ? specText(spec->schemaId) : juce::String();
}

const ControlSpec* RoutingMatrix::cellSpec(RoutingIndex index) const
{
    if (index.source < 0 || index.destination < 0 || index.source >= sources_.size()
        || index.destination >= destinations_.size())
        return nullptr;

    return cells_[static_cast<std::size_t>(index.source * destinations_.size() + index.destination)];
}

void RoutingMatrix::setAdvancedOpen(bool open)
{
    advanced_->setOpen(open);
    resized();
}

RoutingGraphModel RoutingMatrix::graphModel() const
{
    RoutingGraphModel graph;
    graph.id = "Routing matrix";
    graph.label = "Routing matrix";
    graph.sources = sources_;
    graph.destinations = destinations_;
    graph.enabled = model_.enabled;

    for (const auto* spec : cells_)
    {
        if (spec == nullptr)
        {
            graph.cells.push_back({ 0.0, false, MpeDimension::None, false });
            continue;
        }

        const auto field = fieldValue(model_.values, *spec);
        const auto active = field.present && field.raw > spec->minimum;
        // An off cell keeps amount 1, so a click turns the route on at full gain and not at zero gain.
        // A field that the preset does not have shows no route and no substitute gain.
        RoutingCell cell { active ? normalised(*spec, field.raw) : 1.0, active, MpeDimension::None, field.present };
        cell.readOnly = !fieldEditable(*spec, field);
        graph.cells.push_back(cell);
    }

    return graph;
}

void RoutingMatrix::send(const ControlEvent& event) const
{
    if (callback_)
        callback_({ SchemaPanelAction::Kind::Control, event, -1, false });
}

void RoutingMatrix::sendRoute(const RoutingEvent& event) const
{
    const auto* spec = cellSpec({ event.source, event.destination });
    if (spec == nullptr || !fieldEditable(*spec, fieldValue(model_.values, *spec)))
        return;

    // An inactive cell is gain zero. An active cell maps its 0 to 1 amount onto the rule range of the gain.
    const auto value = event.active ? spec->minimum + juce::jlimit(0.0, 1.0, event.amount) * (spec->maximum - spec->minimum)
                                    : spec->minimum;
    send({ specText(spec->schemaId), event.gesture, value });
}

std::vector<PanelTile*> RoutingMatrix::tiles() const
{
    std::vector<PanelTile*> result { graphTile_.get() };
    for (const auto& tile : groupTiles_)
        result.push_back(tile.get());
    return result;
}

int RoutingMatrix::heightForWidth(int width) const
{
    const auto tilesHeight = layoutTileRows(tiles(), { 0, 0, width, 0 }, false);
    const auto advancedHeight = advanced_->heightForWidth(width);
    return tilesHeight + (advancedHeight > 0 ? tokens::space::gutter + advancedHeight : 0);
}

void RoutingMatrix::resized()
{
    const auto tilesHeight = layoutTileRows(tiles(), getLocalBounds(), true);
    advanced_->setBounds(0, tilesHeight + tokens::space::gutter, getWidth(), advanced_->heightForWidth(getWidth()));
}
} // namespace solstice::ui
