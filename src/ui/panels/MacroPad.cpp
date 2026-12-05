#include "panels/MacroPad.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
// Macro specs keep their full label, so the Randomise group still shows its numbers.
const std::vector<LabelGroupRule>& macroRules()
{
    static const std::vector<LabelGroupRule> rules { { "Randomise", "Randomise ", {}, false } };
    return rules;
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

MacroPad::MacroPad()
    : SectionTile("Macros"), descriptions_(std::make_unique<Descriptions>())
{
    setComponentID(section_);
    const auto split = splitSpecs(visibleControls(section_.toStdString()), macroRules(), "Macro knobs");
    const auto forward = [this](const ControlEvent& event) { send(event); };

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

    pad_.setEventCallback([this](const XyEvent& event) { send(event); });
    addAndMakeVisible(pad_);
    body_.push_back({ "X/Y", &pad_, [this] { return pad_.preferredWidth(); }, [this](int) { return pad_.preferredHeight(); } });

    advanced_ = std::make_unique<AdvancedArea>(split.advanced, forward,
                                               [this](bool open)
                                               {
                                                   resized();
                                                   send(AdvancedEvent { section_, open });
                                               });
    addAndMakeVisible(*advanced_);
    setModel({});
}

MacroPad::~MacroPad() = default;

void MacroPad::setModel(MacroPadModel model)
{
    model_ = std::move(model);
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

    auto pad = model_.pad;
    pad.enabled = pad.enabled && model_.enabled;
    pad_.setModel(std::move(pad));

    advanced_->disclosure().setEnabled(model_.enabled);
    advanced_->setOpen(model_.advancedOpen);
    setSelected(model_.selected);
    setModified(modified);
    resized();
    repaint();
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
