#include "GallerySection.h"

#include "panels/FilterCard.h"
#include "panels/MacroPad.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/WavetableSlots.h"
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
        groups_.push_back(filterGroup());
        groups_.push_back(macroGroup());
        groups_.push_back(slotGroup());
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

    Group sourceGroup()
    {
        Group group { oneColumn, {} };

        ui::SourceCardModel normal;
        normal.preview = wave(Wave::Sine, 2.5);
        group.cells.push_back(cardCell("Normal", std::make_unique<ui::SourceCard>(1), normal));

        ui::SourceCardModel selected;
        selected.preview = wave(Wave::Saw, 4.0);
        selected.selected = true;
        selected.advancedOpen = true;
        group.cells.push_back(cardCell("Selected, advanced open", std::make_unique<ui::SourceCard>(2), selected));

        ui::SourceCardModel disabled;
        disabled.preview = wave(Wave::Noise, 1.0);
        disabled.enabled = false;
        group.cells.push_back(cardCell("Disabled", std::make_unique<ui::SourceCard>(3), disabled));

        ui::SourceCardModel modified;
        modified.preview = wave(Wave::Digital, 2.0);
        modified.values = { { "Source 4 Level", 0.82 }, { "Source 4 Coarse", 7.0 }, { "Source 4 Mute", 1.0 } };
        group.cells.push_back(cardCell("Modified", std::make_unique<ui::SourceCard>(4), modified));
        return group;
    }

    Group filterGroup()
    {
        // Two filter cards fit side by side at the editor width, the same as the SYNTH mock.
        Group group { tokens::size::graphHeight * 4, {} };

        group.cells.push_back(cardCell("Normal", std::make_unique<ui::FilterCard>(1), ui::FilterCardModel {}));

        ui::FilterCardModel selected;
        selected.selected = true;
        selected.advancedOpen = true;
        group.cells.push_back(cardCell("Selected, advanced open", std::make_unique<ui::FilterCard>(2), selected));

        ui::FilterCardModel disabled;
        disabled.enabled = false;
        group.cells.push_back(cardCell("Disabled", std::make_unique<ui::FilterCard>(1), disabled));

        ui::FilterCardModel modified;
        modified.values = { { "Filter 2 Cutoff", 0.42 }, { "Filter 2 Resonance", 0.6 }, { "Filter 2 Enabled", 1.0 } };
        group.cells.push_back(cardCell("Modified", std::make_unique<ui::FilterCard>(2), modified));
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

    static ui::WavetableSlotsModel slotModel()
    {
        ui::WavetableSlotsModel model;
        model.id = "Source 1 Wavetable Slots";
        model.label = "Source 1 wavetable slots";
        model.slots = { { "Basic Saw", wave(Wave::Saw, 2.0) },   { "Digital", wave(Wave::Digital, 1.0) },
                        { "Harmonic", wave(Wave::Harmonic, 1.0) }, { "Noise", wave(Wave::Noise, 1.0) },
                        { "Formant", wave(Wave::Formant, 1.0) },   { "User", wave(Wave::Sine, 1.0) } };
        return model;
    }

    Cell slotCell(juce::String caption, ui::WavetableSlotsModel model)
    {
        auto slots = std::make_unique<ui::WavetableSlots>();
        auto* raw = slots.get();
        raw->setModel(std::move(model));
        raw->setActionCallback([raw](const ui::SlotEvent& event)
        {
            auto next = raw->model();
            next.selectedSlot = event.slot;
            next.modified = true;
            raw->setModel(next);
        });
        return { std::move(caption), std::move(slots), [raw](int width) { return raw->heightForWidth(width); } };
    }

    Group slotGroup()
    {
        Group group { tokens::size::graphHeight * 2, {} };
        group.cells.push_back(slotCell("Normal", slotModel()));

        auto selected = slotModel();
        selected.selectedSlot = 2;
        group.cells.push_back(slotCell("Selected", selected));

        auto disabled = slotModel();
        disabled.enabled = false;
        disabled.selectedSlot = 0;
        group.cells.push_back(slotCell("Disabled", disabled));

        auto modified = slotModel();
        modified.selectedSlot = 1;
        modified.modified = true;
        modified.slots[1].name = "Digital Fold";
        group.cells.push_back(slotCell("Modified", modified));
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

    const juce::String title_ { "Source, filter, and macros" };
    std::vector<Group> groups_;
};
} // namespace

std::unique_ptr<GallerySection> makeSourceSection()
{
    return std::make_unique<SourceSection>();
}
} // namespace solstice::gallery
