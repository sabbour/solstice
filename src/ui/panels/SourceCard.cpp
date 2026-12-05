#include "panels/SourceCard.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
const juce::String mainCaption { "Main" };

// Label prefixes sort the source specs into groups. The group caption replaces the prefix in the shown label.
std::vector<ControlGroupRule> sourceRules()
{
    return { { "Wavetable", "Wavetable " },
             { "Filter", "Filter " },
             { "Sends", "to ", " Mixer Gain" },
             { "FM", "FM " },
             { "Ring mod", "Ring Mod " } };
}

// The preview has the height of a knob cell, so it lines up with the knobs in its row.
int previewHeight(bool compact)
{
    return compact ? tokens::size::compactKnobDiameter + tokens::space::xs + tokens::type::controlValue.lineHeight
                         + tokens::type::caption.lineHeight
                   : tokens::size::knobDiameter + tokens::space::xs + tokens::type::controlValue.lineHeight
                         + tokens::type::controlLabel.lineHeight;
}
} // namespace

// The preview is a flow cell, so it wraps with the knobs at a narrow width. It is fixture art and takes no input.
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
      controls_(*this,
                { section_ },
                sourceRules(),
                mainCaption,
                [this](const ControlEvent& event) { send(event); },
                [this](bool open) { send(AdvancedEvent { section_, open }); }),
      preview_(std::make_unique<Preview>(*this))
{
    setComponentID(section_);
    addAndMakeVisible(*preview_);

    header_ = { FlowGroup { {}, controls_.header() } };
    body_ = controls_.groups(ControlPlacement::Primary);
    advanced_ = controls_.groups(ControlPlacement::Advanced);

    // The preview opens the Main group. A section without Main knobs gets a Main group for the preview only.
    if (body_.empty() || body_.front().caption != mainCaption)
        body_.insert(body_.begin(), FlowGroup { mainCaption, {} });
    body_.front().controls.insert(body_.front().controls.begin(), preview_.get());

    setModel({});
}

SourceCard::~SourceCard() = default;

void SourceCard::setModel(SourceCardModel model)
{
    model_ = std::move(model);
    controls_.setState(model_.values, model_.enabled, model_.compact, model_.advancedOpen);
    preview_->setSize(tokens::size::graphHeight, previewHeight(model_.compact));
    resized();
    repaint();
}

void SourceCard::setActionCallback(SourceCardCallback callback)
{
    callback_ = std::move(callback);
}

int SourceCard::heightForWidth(int width)
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int SourceCard::layout(juce::Rectangle<int> content, bool apply)
{
    auto y = content.getY();
    const auto headerHeight = layoutFlow(header_, content.withY(y), apply);
    y += headerHeight > 0 ? headerHeight + tokens::space::md : 0;
    y += layoutFlow(body_, content.withY(y), apply);

    if (auto* button = controls_.advancedButton())
    {
        y += tokens::space::md;
        if (apply)
            button->setBounds(content.getX(), y, button->preferredWidth(tokens::space::md), button->preferredHeight());
        y += button->preferredHeight();
    }

    if (controls_.advancedOpen())
    {
        y += tokens::space::md;
        y += layoutFlow(advanced_, content.withY(y), apply);
    }

    return y - content.getY();
}

void SourceCard::send(SourceCardAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void SourceCard::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, header_, model_.enabled);
    paintFlow(graphics, body_, model_.enabled);

    if (controls_.advancedOpen())
        paintFlow(graphics, advanced_, model_.enabled);

    paintTileState(graphics, *this, model_.selected, controls_.modified(model_.values));
}

void SourceCard::resized()
{
    layout(contentBounds(), true);
}

void SourceCard::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the card background or the preview selects the card.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
