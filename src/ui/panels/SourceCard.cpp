#include "panels/SourceCard.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
// Label prefixes sort the source specs into groups. The group caption replaces the prefix in the shown label.
const std::vector<LabelGroupRule>& sourceRules()
{
    static const std::vector<LabelGroupRule> rules { { "Wavetable", "Wavetable " },
                                                     { "Filter", "Filter " },
                                                     { "Sends", "to ", " Mixer Gain" } };
    return rules;
}

// The preview has the height of a knob with its value and label, so it lines up with the knobs next to it.
constexpr int previewHeight()
{
    return tokens::size::knobDiameter + tokens::space::xs + tokens::type::controlValue.lineHeight
         + tokens::type::controlLabel.lineHeight;
}
} // namespace

// The preview is fixture art. It takes no input, so a click on it selects the card.
class SourceCard::Preview final : public juce::Component
{
public:
    explicit Preview(const SourceCard& owner) : owner_(owner)
    {
        setInterceptsMouseClicks(false, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        drawPreviewWell(graphics, getLocalBounds().toFloat(), owner_.model_.preview, owner_.model_.enabled);
    }

private:
    const SourceCard& owner_;
};

SourceCard::SourceCard(int source)
    : SectionTile("Source " + juce::String(source)),
      section_("Source " + juce::String(source)),
      preview_(std::make_unique<Preview>(*this))
{
    setComponentID(section_);
    const auto split = splitSpecs(visibleControls(section_.toStdString()), sourceRules(), "Main");
    const auto forward = [this](const ControlEvent& event) { send(event); };
    const auto label = ruleLabel(sourceRules());

    header_ = std::make_unique<SchemaControlGrid>(split.header, forward, label);
    addAndMakeVisible(*header_);
    addAndMakeVisible(*preview_);
    body_.push_back({ "Preview", preview_.get(), [] { return tokens::size::graphHeight; }, [](int) { return previewHeight(); } });

    for (const auto& group : split.groups)
    {
        grids_.push_back(std::make_unique<SchemaControlGrid>(group.specs, forward, label));
        auto* grid = grids_.back().get();
        addAndMakeVisible(*grid);
        body_.push_back({ group.caption, grid, [grid] { return grid->preferredWidth(); },
                          [grid](int width) { return grid->heightForWidth(width); } });
    }

    // Advanced controls keep their full labels. The area has no group captions to name a prefix.
    advanced_ = std::make_unique<AdvancedArea>(split.advanced, forward,
                                               [this](bool open)
                                               {
                                                   resized();
                                                   send(AdvancedEvent { section_, open });
                                               });
    addAndMakeVisible(*advanced_);
    setModel({});
}

SourceCard::~SourceCard() = default;

void SourceCard::setModel(SourceCardModel model)
{
    model_ = std::move(model);
    auto modified = false;

    for (auto* grid : { header_.get(), &advanced_->grid() })
    {
        grid->setValues(model_.values, model_.enabled);
        modified = modified || grid->isModified();
    }

    for (const auto& grid : grids_)
    {
        grid->setValues(model_.values, model_.enabled);
        modified = modified || grid->isModified();
    }

    advanced_->disclosure().setEnabled(model_.enabled);
    advanced_->setOpen(model_.advancedOpen);
    setSelected(model_.selected);
    setModified(modified);
    resized();
    repaint();
}

void SourceCard::setActionCallback(SourceCardCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* SourceCard::control(const juce::String& schemaId) const
{
    if (auto* found = header_->control(schemaId))
        return found;

    for (const auto& grid : grids_)
        if (auto* found = grid->control(schemaId))
            return found;

    return advanced_->grid().control(schemaId);
}

int SourceCard::heightForWidth(int width) const
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int SourceCard::layout(juce::Rectangle<int> content, bool apply) const
{
    return layoutComposite(*header_, body_, *advanced_, content, apply);
}

void SourceCard::send(SourceCardAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void SourceCard::resized()
{
    layout(contentBounds(), true);
}

void SourceCard::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, body_, model_.enabled);
}

void SourceCard::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the card background or the preview selects the card.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
