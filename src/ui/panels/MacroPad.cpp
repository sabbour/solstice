#include "panels/MacroPad.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int macroX { 3 };
constexpr int macroY { 4 };

// Macro specs keep their full label, so the Randomise group still shows its numbers.
const std::vector<LabelGroupRule>& macroRules()
{
    static const std::vector<LabelGroupRule> rules { { "Randomise", "Randomise ", {}, false } };
    return rules;
}

// "Macro 1" to "Macro 5" store the saved macro values. The live knobs play the macros, so the saved
// fields are read-only document values in the advanced area.
int savedMacroIndex(const ControlSpec& spec)
{
    for (int macro = 0; macro < liveMacroCount; ++macro)
        if (spec.schemaId == "Macro " + std::to_string(macro + 1))
            return macro;
    return -1;
}

juce::String percentText(double value)
{
    return juce::String(juce::roundToInt(value * 100.0)) + "%";
}

int lineHeight()
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs;
}

int span(const juce::String& text, const tokens::TypeRole& role)
{
    return static_cast<int>(std::ceil(textWidth(text, role)));
}
} // namespace

juce::String liveMacroId(int macro)
{
    return "Synth Macro " + juce::String(macro + 1);
}

juce::String liveMacroLabel(int macro)
{
    switch (macro)
    {
        case macroX:
            return "Macro X";
        case macroY:
            return "Macro Y";
        default:
            break;
    }

    return "Macro " + juce::String(macro + 1);
}

juce::String liveMacroLabel(int macro, const std::vector<MacroDescription>& descriptions)
{
    const auto schemaId = "Macro " + juce::String(macro + 1);
    for (const auto& description : descriptions)
        if (description.schemaId == schemaId && description.text.isNotEmpty())
            return description.text;
    return liveMacroLabel(macro);
}

// The descriptions are one list, not notes under the knobs, so a long description does not widen a knob column.
class MacroPad::Descriptions final : public juce::Component
{
public:
    Descriptions()
    {
        setInterceptsMouseClicks(false, false);
    }

    void setLines(std::vector<std::pair<juce::String, juce::String>> lines, bool enabled)
    {
        lines_ = std::move(lines);
        enabled_ = enabled;
        repaint();
    }

    int labelWidth() const
    {
        auto width = 0;
        for (const auto& line : lines_)
            width = juce::jmax(width, span(line.first, tokens::type::controlLabel));
        return width;
    }

    int preferredWidth() const
    {
        auto text = 0;
        for (const auto& line : lines_)
            text = juce::jmax(text, span(line.second, tokens::type::controlValue));
        return labelWidth() + tokens::space::md + text;
    }

    int preferredHeight() const
    {
        return static_cast<int>(lines_.size()) * lineHeight();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto labels = labelWidth();
        auto area = getLocalBounds();

        for (const auto& line : lines_)
        {
            auto row = area.removeFromTop(lineHeight()).withHeight(tokens::type::controlLabel.lineHeight);
            drawText(graphics, line.first, row.removeFromLeft(labels), tokens::type::controlLabel,
                     colour(enabled_ ? tokens::colour::secondaryInk : tokens::colour::disabledInk));
            row.removeFromLeft(tokens::space::md);
            drawText(graphics, line.second, row, tokens::type::controlValue,
                     colour(enabled_ ? tokens::colour::primaryInk : tokens::colour::disabledInk));
        }
    }

    const std::vector<std::pair<juce::String, juce::String>>& lines() const noexcept { return lines_; }

private:
    std::vector<std::pair<juce::String, juce::String>> lines_;
    bool enabled_ { true };
};

// One row of five live knobs. A narrow tile wraps the row.
class MacroPad::LiveKnobs final : public juce::Component
{
public:
    LiveKnobs()
    {
        for (auto& knob : knobs_)
            addAndMakeVisible(knob);
    }

    Knob& knob(int macro) noexcept { return knobs_[static_cast<std::size_t>(macro)]; }

    static int column()
    {
        return juce::jmax(tokens::size::knobDiameter + tokens::space::lg, span(liveMacroLabel(0), tokens::type::controlLabel));
    }

    int preferredWidth() const
    {
        return liveMacroCount * column() + (liveMacroCount - 1) * tokens::space::gutter;
    }

    int heightForWidth(int width) const
    {
        const auto columns = columnsFor(width);
        const auto rows = (liveMacroCount + columns - 1) / columns;
        return rows * knobs_[0].preferredHeight() + (rows - 1) * tokens::space::md;
    }

    void resized() override
    {
        const auto columns = columnsFor(getWidth());
        const auto height = knobs_[0].preferredHeight();

        for (int index = 0; index < liveMacroCount; ++index)
            knobs_[static_cast<std::size_t>(index)].setBounds((index % columns) * (column() + tokens::space::gutter),
                                                              (index / columns) * (height + tokens::space::md),
                                                              column(),
                                                              height);
    }

private:
    static int columnsFor(int width)
    {
        return juce::jlimit(1, liveMacroCount, (width + tokens::space::gutter) / (column() + tokens::space::gutter));
    }

    std::array<Knob, liveMacroCount> knobs_;
};

MacroPad::MacroPad()
    : SectionTile("Macros"), live_(std::make_unique<LiveKnobs>()), descriptions_(std::make_unique<Descriptions>())
{
    setComponentID(section_);

    std::vector<const ControlSpec*> documentSpecs;
    std::vector<const ControlSpec*> savedSpecs;
    for (const auto* spec : visibleControls(section_.toStdString()))
        (savedMacroIndex(*spec) >= 0 ? savedSpecs : documentSpecs).push_back(spec);

    const auto split = splitSpecs(documentSpecs, macroRules(), "Macro knobs");
    const auto forward = [this](const ControlEvent& event) { send(event); };

    for (int macro = 0; macro < liveMacroCount; ++macro)
        live_->knob(macro).setEventCallback([this, macro](const ControlEvent& event)
                                            { sendLive(macro, event.gesture, event.value); });
    addAndMakeVisible(*live_);
    body_.push_back({ "Live macros", live_.get(), [this] { return live_->preferredWidth(); },
                      [this](int width) { return live_->heightForWidth(width); } });

    pad_.setEventCallback([this](const XyEvent& event)
    {
        sendLive(macroX, event.gesture, event.x);
        sendLive(macroY, event.gesture, event.y);
    });
    addAndMakeVisible(pad_);
    body_.push_back({ "X/Y", &pad_, [this] { return pad_.preferredWidth(); }, [this](int) { return pad_.preferredHeight(); } });

    // The section has no header specs today. A future discrete spec still gets a control in the header grid.
    header_ = std::make_unique<SchemaControlGrid>(split.header, forward);
    addAndMakeVisible(*header_);

    for (const auto& group : split.groups)
    {
        grids_.push_back(std::make_unique<SchemaControlGrid>(group.specs, forward));
        auto* grid = grids_.back().get();
        addAndMakeVisible(*grid);
        body_.push_back({ group.caption, grid, [grid] { return grid->preferredWidth(); },
                          [grid](int width) { return grid->heightForWidth(width); } });
    }

    addAndMakeVisible(*descriptions_);
    body_.push_back({ "Descriptions", descriptions_.get(), [this] { return descriptions_->preferredWidth(); },
                      [this](int) { return descriptions_->preferredHeight(); } });

    auto advancedSpecs = savedSpecs;
    advancedSpecs.insert(advancedSpecs.end(), split.advanced.begin(), split.advanced.end());
    const ControlLabel advancedLabel = [](const ControlSpec& spec)
    {
        const auto macro = savedMacroIndex(spec);
        return macro >= 0 ? "Saved " + liveMacroLabel(macro) : specText(spec.label);
    };
    advanced_ = std::make_unique<AdvancedArea>(advancedSpecs, forward,
                                               [this](bool open)
                                               {
                                                   resized();
                                                   send(AdvancedEvent { section_, open });
                                               },
                                               advancedLabel);
    addAndMakeVisible(*advanced_);
    setModel({});
}

MacroPad::~MacroPad() = default;

void MacroPad::setModel(MacroPadModel model)
{
    model_ = std::move(model);
    shown_ = model_.live.values;
    auto modified = false;
    std::vector<std::pair<juce::String, juce::String>> lines;

    std::vector<SchemaControlGrid*> grids { header_.get() };
    for (const auto& grid : grids_)
        grids.push_back(grid.get());
    grids.push_back(&advanced_->grid());

    for (auto* grid : grids)
    {
        grid->setValues(model_.values, model_.enabled);
        modified = modified || grid->isModified();

        // A description shows only for a control of this tile, in control order.
        for (const auto* spec : grid->specs())
            for (const auto& description : model_.descriptions)
                if (description.schemaId == specText(spec->schemaId))
                    lines.emplace_back(specText(spec->label), description.text);
    }

    descriptions_->setLines(std::move(lines), model_.enabled);
    showLive();

    advanced_->disclosure().setEnabled(model_.enabled);
    advanced_->setOpen(model_.advancedOpen);
    setSelected(model_.selected);
    setModified(modified);
    resized();
    repaint();
}

void MacroPad::setLive(const LiveMacros& live)
{
    // A local gesture can show a value that the host did not take. The host value then replaces it.
    if (live == model_.live && shown_ == live.values)
        return;

    model_.live = live;
    shown_ = live.values;
    showLive();
}

void MacroPad::showLive()
{
    const auto available = model_.enabled && model_.live.available;

    for (int macro = 0; macro < liveMacroCount; ++macro)
    {
        ControlModel knob;
        knob.id = liveMacroId(macro);
        knob.label = liveMacroLabel(macro);
        knob.value = shown_[static_cast<std::size_t>(macro)];
        knob.valueText = percentText(knob.value);
        knob.format = percentText;
        knob.enabled = available;
        live_->knob(macro).setModel(std::move(knob));
    }

    auto pad = model_.pad;
    pad.x = shown_[macroX];
    pad.y = shown_[macroY];
    pad.enabled = pad.enabled && available;
    pad_.setModel(std::move(pad));
}

void MacroPad::setActionCallback(MacroPadCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* MacroPad::control(const juce::String& schemaId) const
{
    if (auto* found = header_->control(schemaId))
        return found;

    for (const auto& grid : grids_)
        if (auto* found = grid->control(schemaId))
            return found;

    return advanced_->grid().control(schemaId);
}

Knob& MacroPad::liveKnob(int macro) noexcept
{
    return live_->knob(juce::jlimit(0, liveMacroCount - 1, macro));
}

juce::StringArray MacroPad::shownDescriptions() const
{
    juce::StringArray result;
    for (const auto& line : descriptions_->lines())
        result.add(line.first + ": " + line.second);
    return result;
}

int MacroPad::heightForWidth(int width) const
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int MacroPad::layout(juce::Rectangle<int> content, bool apply) const
{
    return layoutComposite(*header_, body_, *advanced_, content, apply);
}

void MacroPad::send(MacroPadAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void MacroPad::sendLive(int macro, ControlGesture gesture, double value)
{
    if (!model_.enabled || !model_.live.available)
        return;

    // The knob and the pad axis of a macro follow each live value at once. The owner can replace it with a new model.
    const auto index = static_cast<std::size_t>(macro);
    shown_[index] = juce::jlimit(0.0, 1.0, value);
    showLive();
    auto gestureId = liveGestureIds_[index];
    if (gesture == ControlGesture::Preview && gestureId == 0)
    {
        gestureId = nextLiveGestureId_++;
        if (nextLiveGestureId_ == 0)
            nextLiveGestureId_ = 1;
        liveGestureIds_[index] = gestureId;
    }
    if (gesture != ControlGesture::Preview)
        liveGestureIds_[index] = 0;
    send(MacroAction { macro, gesture, shown_[index], gestureId });
}

void MacroPad::resized()
{
    layout(contentBounds(), true);
}

void MacroPad::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, body_, model_.enabled);
}

void MacroPad::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the tile background selects the tile.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
