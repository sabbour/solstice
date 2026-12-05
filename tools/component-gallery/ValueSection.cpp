#include "GallerySection.h"

#include "components/Checkbox.h"
#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/Knob.h"
#include "components/NumberEditor.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "components/Tooltip.h"
#include "components/VerticalSlider.h"

#include <array>

namespace solstice::gallery
{
namespace
{
using ui::ControlModel;

// The state order is the order in the design: normal first, compact last.
constexpr std::array allStates {
    CellState::Normal,   CellState::Hover,   CellState::Focus, CellState::Disabled,
    CellState::ReadOnly, CellState::Invalid, CellState::Busy,  CellState::Compact,
};

const juce::String errorText { "Value is out of range." };

ControlModel model(juce::String id, juce::String label, double value, double minimum, double maximum, double defaultValue,
                   juce::String unit = {})
{
    ControlModel result;
    result.id = std::move(id);
    result.label = std::move(label);
    result.value = value;
    result.minimum = minimum;
    result.maximum = maximum;
    result.defaultValue = defaultValue;
    result.unit = std::move(unit);
    return result;
}

ControlModel withState(ControlModel result, CellState state)
{
    // Each cell gets its own ID, so a test or a screen reader can find one state.
    result.id << "." << cellStateName(state).toLowerCase();
    result.enabled = state != CellState::Disabled;
    result.readOnly = state == CellState::ReadOnly;
    result.invalid = state == CellState::Invalid;
    result.errorText = result.invalid ? errorText : juce::String();
    result.busy = state == CellState::Busy;
    result.compact = state == CellState::Compact;
    return result;
}

template <typename Primitive>
std::unique_ptr<StateCell> makeCell(CellState state, const ControlModel& base, const std::function<void(Primitive&)>& configure)
{
    auto control = std::make_unique<Primitive>();
    auto* primitive = control.get();

    if (configure)
        configure(*primitive);

    primitive->setModel(withState(base, state));
    // The gallery is the owner. It stores each committed value and sends the new model back.
    primitive->setEventCallback([primitive](const ui::ControlEvent& event)
    {
        if (event.gesture == ui::ControlGesture::Preview)
            return;

        auto next = primitive->model();
        next.value = event.value;
        primitive->setModel(next);
    });
    return std::make_unique<StateCell>(state, std::move(control), [primitive] { return primitive->preferredHeight(); });
}

template <typename Primitive>
std::unique_ptr<StateTile> makeTile(juce::String title, const ControlModel& base,
                                    std::function<void(Primitive&)> configure = {})
{
    auto tile = std::make_unique<StateTile>(std::move(title));

    for (const auto state : allStates)
        tile->addCell(makeCell<Primitive>(state, base, configure));

    return tile;
}

// A tooltip bubble keeps its own size. The holder stops the cell from stretching it.
class TooltipHolder final : public juce::Component
{
public:
    explicit TooltipHolder(juce::String text)
    {
        tooltip_.setText(std::move(text));
        addAndMakeVisible(tooltip_);
    }

    int preferredHeight() { return tooltip_.preferredBounds().getHeight(); }

    void resized() override
    {
        const auto bounds = tooltip_.preferredBounds();
        tooltip_.setBounds(0, 0, juce::jmin(getWidth(), bounds.getWidth()), bounds.getHeight());
    }

private:
    ui::Tooltip tooltip_;
};

std::unique_ptr<StateCell> tooltipCell(juce::String caption, const ControlModel& source, const juce::String& valueText)
{
    auto holder = std::make_unique<TooltipHolder>(ui::tooltipText(source, valueText));
    auto* raw = holder.get();
    return std::make_unique<StateCell>(std::move(caption), std::move(holder), [raw] { return raw->preferredHeight(); });
}
} // namespace

std::unique_ptr<GallerySection> makeValueSection()
{
    auto section = std::make_unique<TileSection>("Value controls");

    const auto cutoff = model("values.knob", "Cutoff", 0.62, 0.0, 1.0, 0.5);
    section->addTile(makeTile<ui::Knob>("Knob", cutoff));
    section->addTile(makeTile<ui::HorizontalSlider>("Horizontal slider", model("values.hslider", "Pan", -0.35, -1.0, 1.0, 0.0)));
    section->addTile(makeTile<ui::VerticalSlider>("Vertical slider", model("values.vslider", "Level", 0.7, 0.0, 1.0, 0.8)));
    section->addTile(makeTile<ui::Toggle>("Toggle", model("values.toggle", "Enabled", 1.0, 0.0, 1.0, 0.0)));
    section->addTile(makeTile<ui::Checkbox>("Checkbox", model("values.checkbox", "Mute", 1.0, 0.0, 1.0, 0.0)));
    section->addTile(makeTile<ui::SegmentedSelector>("Segmented selector",
                                                     model("values.segmented", "Mode", 1.0, 0.0, 3.0, 0.0),
                                                     [](ui::SegmentedSelector& selector)
                                                     { selector.setOptions({ "A", "B", "C", "D" }); }));
    section->addTile(makeTile<ui::ComboBox>("Combo box",
                                            model("values.combo", "Quality", 2.0, 0.0, 2.0, 1.0),
                                            [](ui::ComboBox& box) { box.setOptions({ "Low", "Medium", "High" }); }));
    section->addTile(makeTile<ui::NumberEditor>("Number editor",
                                                model("values.number", "Tempo", 120.0, 20.0, 300.0, 120.0, "BPM")));
    section->addTile(makeTile<ui::Stepper>("Stepper", model("values.stepper", "Transpose", 7.0, -24.0, 24.0, 0.0, "st")));

    auto tooltips = std::make_unique<StateTile>("Tooltip");
    tooltips->addCell(tooltipCell("Value", cutoff, "0.62"));
    auto invalid = withState(cutoff, CellState::Invalid);
    tooltips->addCell(tooltipCell("Invalid", invalid, "0.62"));
    section->addTile(std::move(tooltips));
    return section;
}
} // namespace solstice::gallery
