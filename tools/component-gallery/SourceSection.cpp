#include "GallerySection.h"

#include "panels/FilterCard.h"
#include "panels/MacroPad.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/SourcePanel.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;
using ui::GraphPoint;

enum class Wave
{
    Sine,
    Saw,
    Noise,
    Digital,
    Harmonic,
    Formant
};

// Fixture waves for the previews. They are drawn shapes, not audio. A fixed seed keeps the noise the same in each render.
std::vector<GraphPoint> wave(Wave shape, double cycles)
{
    constexpr int samples { 96 };
    juce::Random random { 7 };
    std::vector<GraphPoint> points;

    for (int index = 0; index < samples; ++index)
    {
        const auto x = static_cast<double>(index) / (samples - 1);
        const auto phase = x * cycles;
        const auto angle = phase * juce::MathConstants<double>::twoPi;
        auto value = 0.0;

        switch (shape)
        {
            case Wave::Sine:
                value = std::sin(angle);
                break;
            case Wave::Saw:
                value = 2.0 * (phase - std::floor(phase)) - 1.0;
                break;
            case Wave::Noise:
                value = random.nextDouble() * 2.0 - 1.0;
                break;
            case Wave::Digital:
                value = 0.6 * std::sin(angle) + 0.3 * std::sin(angle * 3.0) + 0.25 * std::sin(angle * 7.0);
                break;
            case Wave::Harmonic:
                value = 0.5 * std::sin(angle) + 0.35 * std::sin(angle * 2.0) + 0.2 * std::sin(angle * 5.0);
                break;
            case Wave::Formant:
                value = std::sin(angle) * std::sin(angle * 4.0);
                break;
        }

        points.push_back({ x, 0.5 + 0.42 * juce::jlimit(-1.0, 1.0, value) });
    }

    return points;
}

/** One composite with a caption under it. The height function gives the composite height for a width. */
struct Cell
{
    juce::String caption;
    std::unique_ptr<juce::Component> component;
    std::function<int(int)> height;
};

/** Composites of one kind in a grid. The composite tiles have their own titles. The minimum width sets the column count. */
struct Group
{
    int minimumWidth;
    std::vector<Cell> cells;
};

constexpr int oneColumn { std::numeric_limits<int>::max() / 2 };

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

int columnCount(const Group& group, int width)
{
    const auto cells = juce::jmax(1, static_cast<int>(group.cells.size()));
    const auto fit = juce::jlimit(1, cells, (width + tokens::space::gutter) / (group.minimumWidth + tokens::space::gutter));
    // Spread the cells over the fewest rows with an equal count in each row.
    const auto rows = (cells + fit - 1) / fit;
    return (cells + rows - 1) / rows;
}

class SourceSection final : public GallerySection
{
public:
    SourceSection()
    {
        setTitle(title_);
        groups_.push_back(sourceGroup());
        groups_.push_back(expandedGroup());
        groups_.push_back(filterGroup());
        groups_.push_back(macroGroup());
        groups_.push_back(keytrackingGroup());

        for (auto& group : groups_)
            for (auto& cell : group.cells)
                addAndMakeVisible(*cell.component);
    }

    int heightForWidth(int width) override
    {
        return layout(width, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics, title_,
                     getLocalBounds()
                         .reduced(tokens::space::pageMinMargin, 0)
                         .withTrimmedTop(tokens::space::xl)
                         .withHeight(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle);

        for (const auto& group : groups_)
            for (const auto& cell : group.cells)
                ui::drawText(graphics, cell.caption,
                             cell.component->getBounds()
                                 .withY(cell.component->getBottom() + tokens::space::sm)
                                 .withHeight(tokens::type::caption.lineHeight),
                             tokens::type::caption, juce::Justification::centred);
    }

    void resized() override
    {
        layout(getWidth(), true);
    }

private:
    // One pass measures and places, so heightForWidth and resized always agree.
    int layout(int width, bool apply)
    {
        const auto area = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::pageMinMargin, 0);
        auto y = tokens::space::xl + titleHeight();

        for (auto& group : groups_)
        {
            const auto columns = columnCount(group, area.getWidth());
            const auto cellWidth = (area.getWidth() - tokens::space::gutter * (columns - 1)) / columns;

            for (std::size_t first = 0; first < group.cells.size(); first += static_cast<std::size_t>(columns))
            {
                const auto last = juce::jmin(group.cells.size(), first + static_cast<std::size_t>(columns));
                auto row = 0;
                for (auto cell = first; cell < last; ++cell)
                    row = juce::jmax(row, group.cells[cell].height(cellWidth));

                if (apply)
                    for (auto cell = first; cell < last; ++cell)
                    {
                        auto& item = group.cells[cell];
                        const auto column = static_cast<int>(cell - first);
                        item.component->setBounds(area.getX() + column * (cellWidth + tokens::space::gutter), y, cellWidth,
                                                  item.height(cellWidth));
                    }

                y += row + tokens::space::sm + tokens::type::caption.lineHeight + tokens::space::lg;
            }

            // A larger space separates the composite kinds.
            y += tokens::space::lg;
        }

        return y;
    }

    // A composite that opens or closes its advanced area changes height. The gallery page then lays out all sections again.
    void relayout()
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            if (auto* page = viewport->getParentComponent())
            {
                page->resized();
                return;
            }

        resized();
    }

    // The gallery is the owner of each composite. It stores each committed value and sends the new model back.
    template <typename Model>
    static bool applyControl(Model& model, const ui::ControlEvent& event)
    {
        if (event.gesture != ui::ControlGesture::Commit && event.gesture != ui::ControlGesture::Reset)
            return false;

        model.values[event.id] = event.value;
        return true;
    }

    template <typename Card, typename Model>
    Cell cardCell(juce::String caption, std::unique_ptr<Card> card, Model model)
    {
        auto* raw = card.get();
        raw->setModel(std::move(model));
        raw->setActionCallback([this, raw](const auto& action)
        {
            auto next = raw->model();
            auto layoutChanged = false;

            if (const auto* control = std::get_if<ui::ControlEvent>(&action))
            {
                if (!applyControl(next, *control))
                    return;
            }
            else if (const auto* advanced = std::get_if<ui::AdvancedEvent>(&action))
            {
                next.advancedOpen = advanced->open;
                layoutChanged = true;
            }
            else if (std::get_if<ui::SelectEvent>(&action) != nullptr)
            {
                next.selected = true;
            }

            raw->setModel(next);
            if (layoutChanged)
                relayout();
        });

        return { std::move(caption), std::move(card), [raw](int width) { return raw->heightForWidth(width); } };
    }

    // A source row also sends content and selection actions. The gallery applies them to its own model.
    static bool applyAction(ui::SourceCardModel& next, const ui::SourceCardAction& action)
    {
        if (const auto* control = std::get_if<ui::ControlEvent>(&action))
            return applyControl(next, *control);
        if (const auto* content = std::get_if<ui::ContentEvent>(&action))
        {
            next.content = content->content;
            next.preview = wave(content->content % 2 == 0 ? Wave::Saw : Wave::Harmonic, 4.0);
            return true;
        }
        next.selected = !next.selected;
        return true;
    }

    template <typename Model>
    static bool applyAction(Model& next, const ui::ControlEvent& event)
    {
        return applyControl(next, event);
    }

    // The source rows, the expanded panels, and the filter strips have the fixed size of their canvas rectangles.
    template <typename Component, typename Model>
    Cell fixedCell(juce::String caption, std::unique_ptr<Component> component, Model model, int height)
    {
        auto* raw = component.get();
        raw->setModel(std::move(model));
        raw->setActionCallback([raw](const auto& action)
        {
            auto next = raw->model();
            if (applyAction(next, action))
                raw->setModel(next);
        });
        return { std::move(caption), std::move(component), [height](int) { return height; } };
    }

    static ui::ControlValues sourceValues(int source, double kind, bool on)
    {
        const auto prefix = "Source " + juce::String(source) + " ";
        return { { prefix + "Type", kind }, { prefix + "Enabled", on ? 1.0 : 0.0 } };
    }

    Group sourceGroup()
    {
        // Two rows fit side by side at the editor width, as the left and right source stacks do.
        Group group { tokens::canvas::sourceRowWidth, {} };
        const auto row = tokens::canvas::sourceRowHeight;
        const juce::StringArray contents { "Basic Saw", "Digital", "Harmonic Back and Forth" };

        ui::SourceCardModel expanded;
        expanded.values = sourceValues(1, 0.0, true);
        expanded.contents = contents;
        expanded.content = 1;
        expanded.preview = wave(Wave::Digital, 2.0);
        expanded.selected = true;
        group.cells.push_back(fixedCell("Wavetable, expanded", std::make_unique<ui::SourceCard>(1), expanded, row));

        ui::SourceCardModel sampler;
        sampler.values = sourceValues(4, 1.0, true);
        sampler.contentName = "Nylon Guitar";
        sampler.preview = wave(Wave::Noise, 1.0);
        group.cells.push_back(fixedCell("Sampler, mirrored", std::make_unique<ui::SourceCard>(4), sampler, row));

        ui::SourceCardModel off;
        off.values = sourceValues(2, 0.0, false);
        off.contents = contents;
        off.content = 2;
        off.preview = wave(Wave::Harmonic, 4.0);
        group.cells.push_back(fixedCell("Powered off", std::make_unique<ui::SourceCard>(2), off, row));

        ui::SourceCardModel noise;
        noise.values = sourceValues(6, 2.0, true);
        noise.preview = wave(Wave::Noise, 1.0);
        group.cells.push_back(fixedCell("Noise", std::make_unique<ui::SourceCard>(6), noise, row));

        ui::SourceCardModel disabled;
        disabled.values = sourceValues(3, 3.0, true);
        disabled.contentName = "Granular - Textures";
        disabled.preview = wave(Wave::Noise, 1.0);
        disabled.enabled = false;
        group.cells.push_back(fixedCell("Disabled", std::make_unique<ui::SourceCard>(3), disabled, row));

        ui::SourceCardModel modified;
        modified.values = sourceValues(5, 0.0, true);
        modified.values["Source 5 Level"] = 0.82;
        modified.values["Source 5 Mute"] = 1.0;
        modified.contents = contents;
        modified.preview = wave(Wave::Saw, 4.0);
        group.cells.push_back(fixedCell("Modified", std::make_unique<ui::SourceCard>(5), modified, row));
        return group;
    }

    Group expandedGroup()
    {
        // Each expanded panel has the size of the SYNTH center.
        Group group { tokens::canvas::synthCenter.width, {} };
        const auto height = tokens::canvas::synthCenter.height;

        ui::SourcePanelModel wavetable;
        wavetable.values = sourceValues(1, 0.0, true);
        wavetable.display = wave(Wave::Digital, 2.0);
        group.cells.push_back(fixedCell("Wavetable", std::make_unique<ui::SourcePanel>(1), wavetable, height));

        ui::SourcePanelModel noise;
        noise.values = sourceValues(6, 2.0, true);
        noise.display = wave(Wave::Noise, 1.0);
        group.cells.push_back(fixedCell("Noise", std::make_unique<ui::SourcePanel>(6), noise, height));

        ui::SourcePanelModel sampler;
        sampler.values = sourceValues(4, 1.0, true);
        sampler.display = wave(Wave::Noise, 1.0);
        sampler.contentName = "Nylon Guitar";
        group.cells.push_back(fixedCell("Sampler, read-only", std::make_unique<ui::SourcePanel>(4), sampler, height));
        return group;
    }

    Group filterGroup()
    {
        Group group { tokens::canvas::filter1.width, {} };
        const auto height = tokens::canvas::filter1.height;

        ui::FilterCardModel on;
        on.values = { { "Filter 1 Enabled", 1.0 } };
        group.cells.push_back(fixedCell("Filter 1 on", std::make_unique<ui::FilterCard>(ui::FilterCard::Style::Shared, 1),
                                        on, height));

        ui::FilterCardModel comb;
        comb.values = { { "Filter 2 Type", 6.0 }, { "Filter 2 Tone Enabled", 1.0 }, { "Filter 2 Tone Post Mode Enabled", 1.0 } };
        group.cells.push_back(fixedCell("COMB, tone after the filter",
                                        std::make_unique<ui::FilterCard>(ui::FilterCard::Style::Shared, 2), comb, height));

        ui::FilterCardModel disabled;
        disabled.enabled = false;
        group.cells.push_back(fixedCell("Disabled", std::make_unique<ui::FilterCard>(ui::FilterCard::Style::Shared, 1),
                                        disabled, height));

        ui::FilterCardModel source;
        source.values = { { "Source 1 Filter Enabled", 1.0 }, { "Source 1 Filter Type", 13.0 } };
        group.cells.push_back(fixedCell("Source filter, SATURATION",
                                        std::make_unique<ui::FilterCard>(ui::FilterCard::Style::Source, 1), source,
                                        tokens::canvas::sourceFilter.height));
        return group;
    }

    Cell macroCell(juce::String caption, ui::MacroPadModel model)
    {
        auto pad = std::make_unique<ui::MacroPad>();
        auto* raw = pad.get();
        auto cell = cardCell(std::move(caption), std::move(pad), std::move(model));

        // The macro pad also sends live MacroAction values. The gallery plays the host and keeps each final value.
        raw->setActionCallback([this, raw](const ui::MacroPadAction& action)
        {
            auto next = raw->model();
            auto layoutChanged = false;

            if (const auto* live = std::get_if<ui::MacroAction>(&action))
            {
                if (live->gesture == ui::ControlGesture::Preview)
                    return;
                next.live.values[static_cast<std::size_t>(live->macro)] = live->value;
            }
            else if (const auto* control = std::get_if<ui::ControlEvent>(&action))
            {
                if (!applyControl(next, *control))
                    return;
            }
            else if (const auto* advanced = std::get_if<ui::AdvancedEvent>(&action))
            {
                next.advancedOpen = advanced->open;
                layoutChanged = true;
            }
            else
            {
                next.selected = true;
            }

            raw->setModel(next);
            if (layoutChanged)
                relayout();
        });

        return cell;
    }

    Group macroGroup()
    {
        Group group { oneColumn, {} };

        ui::MacroPadModel base;
        base.descriptions = { { "Macro 1", "Filter Motion" }, { "Macro 2", "Harmonic Brightness" }, { "Macro 3", "Spatial Width" } };
        base.pad.id = "Macros XY";
        base.pad.label = "Macro X/Y pad";
        base.pad.xLabel = "X";
        base.pad.yLabel = "Y";
        base.live.values = { 0.25, 0.5, 0.75, 0.46, 0.52 };

        group.cells.push_back(macroCell("Normal", base));

        auto selected = base;
        selected.selected = true;
        group.cells.push_back(macroCell("Selected", selected));

        auto disabled = base;
        disabled.enabled = false;
        group.cells.push_back(macroCell("Disabled", disabled));

        // The VST3 host cannot take live values. The live controls are disabled, and the document controls stay available.
        auto unavailable = base;
        unavailable.live.available = false;
        group.cells.push_back(macroCell("Host unavailable", unavailable));

        auto modified = base;
        modified.values = { { "Randomise 1", 0.4 }, { "Randomise 2", 0.6 } };
        modified.live.values = { 0.62, 0.38, 0.71, 0.7, 0.3 };
        group.cells.push_back(macroCell("Modified", modified));
        return group;
    }

    static ui::PianoKeytrackingModel keytrackingModel()
    {
        ui::PianoKeytrackingModel model;
        model.curves = { { "Keytracking Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } },
                         { "Keytracking Curve 2", "Curve 2", { { 0.0, 0.5 }, { 0.5, 0.5 }, { 1.0, 0.9 } } },
                         { "Keytracking Curve 3", "Curve 3", { { 0.0, 1.0 }, { 0.4, 0.6 }, { 1.0, 0.2 } } },
                         { "Keytracking Curve 4", "Curve 4", { { 0.0, 0.2 }, { 0.3, 0.3 }, { 0.7, 0.75 }, { 1.0, 0.8 } } } };
        model.keyboard.id = "Keytracking Piano";
        model.keyboard.label = "Keytracking piano";
        model.keyboard.rangeLow = 24;
        model.keyboard.rangeHigh = 96;
        return model;
    }

    // Feedback from both input paths. C3 has one note from each path, so its key shows two lanes.
    static std::vector<ui::PianoNoteFeedback> gestureFeedback()
    {
        using ui::PianoInput;
        return { { 52, PianoInput::Local, 2, 80, 127, -2.0, 12, false, 0, 0 },
                 { 60, PianoInput::Local, 3, 100, 90, 1.5, 100, false, 0, 0 },
                 { 60, PianoInput::External, 4, 64, 40, -1.0, 30, false, 0, 0 },
                 { 66, PianoInput::External, 5, 120, 70, 0.5, 64, false, 0, 0 },
                 { 69, PianoInput::Local, 6, 90, 0, 0.0, 64, true, 110, 40 },
                 { 72, PianoInput::External, 7, 70, 0, 0.0, 64, true, 60, 120 },
                 // The Lift display time is over, so the piano hides this note.
                 { 76, PianoInput::External, 8, 70, 0, 0.0, 64, true, 90, ui::pianoLiftDisplayMs } };
    }

    Cell keytrackingCell(juce::String caption, ui::PianoKeytrackingModel model,
                         std::vector<ui::PianoNoteFeedback> feedback = {})
    {
        auto tile = std::make_unique<ui::PianoKeytracking>();
        auto* raw = tile.get();
        raw->setModel(std::move(model));
        raw->setFeedback(std::move(feedback));
        raw->setActionCallback([raw](const ui::PianoKeytrackingAction& action)
        {
            auto next = raw->model();

            if (const auto* node = std::get_if<ui::NodeEvent>(&action))
            {
                if (node->gesture != ui::ControlGesture::Commit)
                    return;

                for (auto& curve : next.curves)
                    if (curve.id == node->id && node->node >= 0 && node->node < static_cast<int>(curve.points.size()))
                        curve.points[static_cast<std::size_t>(node->node)] = node->position;
                next.modified = true;
            }
            else if (std::holds_alternative<ui::PianoGestureAction>(action))
            {
                // The keyboard lights the keys of its own gestures. The gallery has no host to play them.
                return;
            }
            else
            {
                next.selected = true;
            }

            raw->setModel(next);
        });
        return { std::move(caption), std::move(tile), [raw](int width) { return raw->heightForWidth(width); } };
    }

    Group keytrackingGroup()
    {
        Group group { oneColumn, {} };
        group.cells.push_back(keytrackingCell("Normal", keytrackingModel()));

        auto selected = keytrackingModel();
        selected.selected = true;
        selected.keyboard.highlightedNotes = { 48, 52, 55 };
        group.cells.push_back(keytrackingCell("Selected", selected));

        auto disabled = keytrackingModel();
        disabled.enabled = false;
        group.cells.push_back(keytrackingCell("Disabled", disabled));

        auto modified = keytrackingModel();
        modified.modified = true;
        modified.curves[0].points = { { 0.0, 0.1 }, { 1.0, 0.7 } };
        group.cells.push_back(keytrackingCell("Modified", modified));

        // A read-only preset keeps the curves locked. The piano still plays and shows the gestures.
        auto playing = keytrackingModel();
        playing.readOnly = true;
        group.cells.push_back(keytrackingCell("Gestures from the piano and MIDI input, read-only curves", playing,
                                              gestureFeedback()));
        return group;
    }

    const juce::String title_ { "Source rows, expanded sources, filters, and macros" };
    std::vector<Group> groups_;
};
} // namespace

std::unique_ptr<GallerySection> makeSourceSection()
{
    return std::make_unique<SourceSection>();
}
} // namespace solstice::gallery
