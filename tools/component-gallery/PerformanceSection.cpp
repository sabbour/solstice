#include "GallerySection.h"

#include "components/PianoKeyboard.h"
#include "components/RoutingGraph.h"
#include "components/XyPad.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

// The fixtures play real mouse events into the controls, so each state comes from the production input path.
juce::MouseEvent fixtureEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                              bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             down,
             now,
             1,
             dragged };
}

void hoverAt(juce::Component& component, juce::Point<float> position)
{
    component.mouseMove(fixtureEvent(component, position, position, false));
}

void dragFromTo(juce::Component& component, juce::Point<float> from, juce::Point<float> to)
{
    component.mouseDown(fixtureEvent(component, from, from, false));
    component.mouseDrag(fixtureEvent(component, to, from, true));
}

/**
 * One control with a caption under it. The cell owns the control. The width
 * function gives the minimum control width. A fill cell gives the control its
 * full width. The fixture function runs after each layout, when the control
 * geometry is final.
 */
class PerformanceCell final : public juce::Component
{
public:
    PerformanceCell(juce::String caption,
                    std::unique_ptr<juce::Component> control,
                    std::function<int()> width,
                    std::function<int()> height,
                    std::function<void(juce::Component&)> fixture = {})
        : caption_(std::move(caption)),
          control_(std::move(control)),
          width_(std::move(width)),
          height_(std::move(height)),
          fixture_(std::move(fixture))
    {
        addAndMakeVisible(*control_);
    }

    bool focus { false };
    bool fill { false };

    int minimumWidth() const { return width_(); }
    int preferredHeight() const { return height_() + tokens::space::sm + tokens::type::caption.lineHeight; }
    juce::Component& control() const { return *control_; }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics, caption_,
                     control_->getBounds().withY(getHeight() - tokens::type::caption.lineHeight)
                         .withHeight(tokens::type::caption.lineHeight),
                     tokens::type::caption, juce::Justification::centred);
    }

    void resized() override
    {
        const auto width = fill ? getWidth() : juce::jmin(getWidth(), width_());
        control_->setBounds(0, 0, width, height_());

        if (fixture_)
            fixture_(*control_);
    }

private:
    juce::String caption_;
    std::unique_ptr<juce::Component> control_;
    std::function<int()> width_;
    std::function<int()> height_;
    std::function<void(juce::Component&)> fixture_;
};

/** Section tile with a grid of cells. The widest control sets the column count. */
class PerformanceTile final : public ui::SectionTile
{
public:
    explicit PerformanceTile(juce::String title) : ui::SectionTile(std::move(title)) {}

    void addCell(std::unique_ptr<PerformanceCell> cell)
    {
        addAndMakeVisible(*cell);
        cells_.push_back(std::move(cell));
    }

    int heightForWidth(int width) const
    {
        const auto columns = columnCount(width - tokens::space::tilePaddingX * 2);
        auto total = 0;

        for (std::size_t first = 0; first < cells_.size(); first += static_cast<std::size_t>(columns))
            total += rowHeight(first, columns) + (first > 0 ? tokens::space::lg : 0);

        return heightForContent(total);
    }

    void resized() override
    {
        const auto content = contentBounds();
        const auto columns = columnCount(content.getWidth());
        const auto cellWidth = (content.getWidth() - tokens::space::gutter * (columns - 1)) / columns;
        auto top = content.getY();

        for (std::size_t first = 0; first < cells_.size(); first += static_cast<std::size_t>(columns))
        {
            const auto row = rowHeight(first, columns);

            for (auto index = first; index < juce::jmin(cells_.size(), first + static_cast<std::size_t>(columns)); ++index)
            {
                const auto column = static_cast<int>(index - first);
                cells_[index]->setBounds(content.getX() + column * (cellWidth + tokens::space::gutter), top, cellWidth, row);
            }

            top += row + tokens::space::lg;
        }
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        for (const auto& cell : cells_)
            if (cell->focus)
                ui::drawFocusRing(graphics, getLocalArea(&cell->control(), cell->control().getLocalBounds()).toFloat(), false);
    }

private:
    int columnCount(int contentWidth) const
    {
        auto widest = 1;
        for (const auto& cell : cells_)
            widest = juce::jmax(widest, cell->minimumWidth());

        const auto cells = juce::jmax(1, static_cast<int>(cells_.size()));
        const auto fit = juce::jlimit(1, cells, (contentWidth + tokens::space::gutter) / (widest + tokens::space::gutter));
        // Spread the cells over the fewest rows with an equal count in each row.
        const auto rows = (cells + fit - 1) / fit;
        return (cells + rows - 1) / rows;
    }

    int rowHeight(std::size_t first, int columns) const
    {
        auto row = 0;
        for (auto index = first; index < juce::jmin(cells_.size(), first + static_cast<std::size_t>(columns)); ++index)
            row = juce::jmax(row, cells_[index]->preferredHeight());
        return row;
    }

    std::vector<std::unique_ptr<PerformanceCell>> cells_;
};

class PerformanceSection final : public GallerySection
{
public:
    PerformanceSection()
    {
        setTitle(title_);
        addTile(routingTile());
        addTile(xyTile());
        addTile(pianoTile());
    }

    int heightForWidth(int width) override
    {
        const auto tileWidth = width - tokens::space::pageMinMargin * 2;
        auto total = tokens::space::xl + titleHeight() + tokens::space::xl;

        for (const auto& tile : tiles_)
            total += tile->heightForWidth(tileWidth) + tokens::space::gutter;

        return total;
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics, title_,
                     getLocalBounds()
                         .reduced(tokens::space::pageMinMargin, 0)
                         .withTrimmedTop(tokens::space::xl)
                         .withHeight(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl + titleHeight());

        for (const auto& tile : tiles_)
        {
            tile->setBounds(area.removeFromTop(tile->heightForWidth(area.getWidth())));
            area.removeFromTop(tokens::space::gutter);
        }
    }

private:
    static int titleHeight() { return tokens::type::pageTitle.lineHeight + tokens::space::md; }

    void addTile(std::unique_ptr<PerformanceTile> tile)
    {
        addAndMakeVisible(*tile);
        tiles_.push_back(std::move(tile));
    }

    static ui::RoutingGraphModel routingModel()
    {
        using ui::MpeDimension;
        ui::RoutingGraphModel model;
        model.id = "performance.routing";
        model.label = "Routing";
        model.sources = { "Env 1", "LFO 1", "Strike", "Glide", "Slide", "Press", "Lift", "Macro 1" };
        model.destinations = { "Osc 1", "Osc 2", "Osc 3", "Filt", "Amp", "FX" };
        model.cells.resize(static_cast<std::size_t>(model.sources.size() * model.destinations.size()));

        const auto set = [&model](int source, int destination, double amount, MpeDimension dimension)
        {
            model.cells[static_cast<std::size_t>(source * model.destinations.size() + destination)] = { amount, true, dimension };
        };
        set(0, 0, 1.0, MpeDimension::None);
        set(0, 1, 0.45, MpeDimension::None);
        set(1, 3, 0.6, MpeDimension::None);
        set(2, 4, 0.8, MpeDimension::Strike);
        set(3, 1, 0.35, MpeDimension::Glide);
        set(4, 2, 0.7, MpeDimension::Slide);
        set(5, 3, 1.0, MpeDimension::Press);
        set(6, 5, 0.55, MpeDimension::Lift);
        set(7, 2, 0.25, MpeDimension::None);
        return model;
    }

    static std::unique_ptr<PerformanceCell> routingCell(juce::String caption, ui::RoutingGraphModel model,
                                                        std::function<void(ui::RoutingGraph&)> fixture = {})
    {
        auto graph = std::make_unique<ui::RoutingGraph>();
        auto* raw = graph.get();
        raw->setModel(std::move(model));
        // The gallery is the owner. It stores each committed cell and sends the new model back.
        raw->setEventCallback([raw](const ui::RoutingEvent& event)
        {
            if (event.gesture != ui::ControlGesture::Commit)
                return;

            auto next = raw->model();
            const auto index = static_cast<std::size_t>(event.source * next.destinations.size() + event.destination);
            if (index >= next.cells.size())
                next.cells.resize(index + 1);
            next.cells[index].active = event.active;
            next.cells[index].amount = event.amount;
            raw->setModel(next);
        });

        std::function<void(juce::Component&)> run;
        if (fixture)
            run = [fixture](juce::Component& control) { fixture(static_cast<ui::RoutingGraph&>(control)); };

        return std::make_unique<PerformanceCell>(std::move(caption), std::move(graph),
                                                 [raw] { return raw->preferredWidth(); },
                                                 [raw] { return raw->preferredHeight(); }, std::move(run));
    }

    static std::unique_ptr<PerformanceTile> routingTile()
    {
        auto tile = std::make_unique<PerformanceTile>("Routing graph");
        const auto base = routingModel();

        tile->addCell(routingCell("Normal", base));
        tile->addCell(routingCell("Hover", base, [](ui::RoutingGraph& graph)
                                  { hoverAt(graph, graph.cellBounds({ 2, 1 }).getCentre()); }));

        auto focus = routingCell("Focus", base);
        focus->focus = true;
        tile->addCell(std::move(focus));

        auto selectedCell = routingCell("Selected", base);
        static_cast<ui::RoutingGraph&>(selectedCell->control()).setSelectedCell({ 5, 3 });
        tile->addCell(std::move(selectedCell));

        auto disabled = base;
        disabled.enabled = false;
        tile->addCell(routingCell("Disabled", disabled));

        tile->addCell(routingCell("Dragging", base, [](ui::RoutingGraph& graph)
        {
            const auto centre = graph.cellBounds({ 1, 3 }).getCentre();
            dragFromTo(graph, centre, centre.translated(0.0f, -static_cast<float>(tokens::space::xl)));
        }));

        auto empty = base;
        empty.sources.clear();
        empty.cells.clear();
        tile->addCell(routingCell("Empty", empty));

        auto compact = base;
        compact.compact = true;
        tile->addCell(routingCell("Compact", compact));
        return tile;
    }

    static std::unique_ptr<PerformanceCell> xyCell(juce::String caption, ui::XyPadModel model,
                                                   std::function<void(ui::XyPad&)> fixture = {})
    {
        auto pad = std::make_unique<ui::XyPad>();
        auto* raw = pad.get();
        raw->setModel(std::move(model));
        raw->setEventCallback([raw](const ui::XyEvent& event)
        {
            if (event.gesture == ui::ControlGesture::Preview)
                return;

            auto next = raw->model();
            next.x = event.x;
            next.y = event.y;
            raw->setModel(next);
        });

        std::function<void(juce::Component&)> run;
        if (fixture)
            run = [fixture](juce::Component& control) { fixture(static_cast<ui::XyPad&>(control)); };

        return std::make_unique<PerformanceCell>(std::move(caption), std::move(pad),
                                                 [raw] { return raw->preferredWidth(); },
                                                 [raw] { return raw->preferredHeight(); }, std::move(run));
    }

    static std::unique_ptr<PerformanceTile> xyTile()
    {
        auto tile = std::make_unique<PerformanceTile>("X/Y pad");
        ui::XyPadModel base;
        base.id = "performance.xy";
        base.label = "Macro pad";
        base.xLabel = "Macro 1";
        base.yLabel = "Macro 2";
        base.x = 0.46;
        base.y = 0.52;

        tile->addCell(xyCell("Normal", base));

        auto hover = xyCell("Hover", base);
        hover->control().getProperties().set(ui::property::visualState, "hover");
        tile->addCell(std::move(hover));

        auto focus = xyCell("Focus", base);
        focus->focus = true;
        tile->addCell(std::move(focus));

        auto disabled = base;
        disabled.enabled = false;
        tile->addCell(xyCell("Disabled", disabled));

        tile->addCell(xyCell("Dragging", base, [](ui::XyPad& pad)
                             { dragFromTo(pad, pad.pointForValue(0.46, 0.52), pad.pointForValue(0.75, 0.8)); }));

        auto compact = base;
        compact.compact = true;
        tile->addCell(xyCell("Compact", compact));
        return tile;
    }

    static std::unique_ptr<PerformanceCell> pianoCell(juce::String caption, ui::PianoKeyboardModel model,
                                                      std::function<void(ui::PianoKeyboard&)> fixture = {})
    {
        auto keyboard = std::make_unique<ui::PianoKeyboard>();
        auto* raw = keyboard.get();
        raw->setModel(std::move(model));
        // The gallery is the owner. It marks each note that sounds, as a preview host will.
        raw->setEventCallback([raw](const ui::NoteEvent& event)
        {
            auto next = raw->model();
            auto& notes = next.highlightedNotes;
            notes.erase(std::remove(notes.begin(), notes.end(), event.note), notes.end());
            if (event.action == ui::NoteAction::NoteOn)
                notes.push_back(event.note);
            raw->setModel(next);
        });

        std::function<void(juce::Component&)> run;
        if (fixture)
            run = [fixture](juce::Component& control) { fixture(static_cast<ui::PianoKeyboard&>(control)); };

        // The keyboard fills the tile. The minimum width gives each white key one small space, so the tile uses one column.
        auto cell = std::make_unique<PerformanceCell>(std::move(caption), std::move(keyboard),
                                                      [] { return ui::PianoKeyboard::whiteKeyCount * tokens::space::sm; },
                                                      [raw] { return raw->preferredHeight(); }, std::move(run));
        cell->fill = true;
        return cell;
    }

    static std::unique_ptr<PerformanceTile> pianoTile()
    {
        auto tile = std::make_unique<PerformanceTile>("Piano keyboard");
        ui::PianoKeyboardModel base;
        base.id = "performance.piano";
        base.label = "Keytracking";
        base.rangeLow = 24;
        base.rangeHigh = 96;
        base.highlightedNotes = { 48, 52, 55 };

        tile->addCell(pianoCell("Normal", base));
        tile->addCell(pianoCell("Hover", base, [](ui::PianoKeyboard& keyboard)
                                { hoverAt(keyboard, keyboard.keyBounds(63).getCentre()); }));

        auto focus = pianoCell("Focus and selected", base);
        focus->focus = true;
        static_cast<ui::PianoKeyboard&>(focus->control()).setSelectedNote(67);
        tile->addCell(std::move(focus));

        auto pressed = base;
        pressed.highlightedNotes.clear();
        tile->addCell(pianoCell("Pressed", pressed, [](ui::PianoKeyboard& keyboard)
        {
            const auto key = keyboard.keyBounds(64);
            keyboard.mouseDown(fixtureEvent(keyboard, key.getCentre(), key.getCentre(), false));
        }));

        auto disabled = base;
        disabled.enabled = false;
        tile->addCell(pianoCell("Disabled", disabled));

        auto compact = base;
        compact.compact = true;
        tile->addCell(pianoCell("Compact", compact));
        return tile;
    }

    const juce::String title_ { "Routing and performance" };
    std::vector<std::unique_ptr<PerformanceTile>> tiles_;
};
} // namespace

std::unique_ptr<GallerySection> makePerformanceSection()
{
    return std::make_unique<PerformanceSection>();
}
} // namespace solstice::gallery
