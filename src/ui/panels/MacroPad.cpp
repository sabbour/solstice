#include "panels/MacroPad.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
// Macro specs keep their full label, so the Randomise group still shows its numbers.
std::vector<ControlGroupRule> macroRules()
{
    return { { "Randomise", "Randomise ", {}, false } };
}
} // namespace

MacroPad::MacroPad()
    : SectionTile("Macros"),
      controls_(*this,
                { section_ },
                macroRules(),
                "Macro knobs",
                [this](const ControlEvent& event) { send(event); },
                [this](bool open) { send(AdvancedEvent { section_, open }); })
{
    setComponentID(section_);
    pad_.setEventCallback([this](const XyEvent& event) { send(event); });
    addAndMakeVisible(pad_);

    // The section has no header row. A discrete default control joins the flow as the first group.
    body_ = { FlowGroup { {}, controls_.header() } };
    for (auto& group : controls_.groups(ControlPlacement::Primary))
        body_.push_back(std::move(group));
    advanced_ = controls_.groups(ControlPlacement::Advanced);
    setModel({});
}

void MacroPad::setModel(MacroPadModel model)
{
    model_ = std::move(model);
    controls_.setState(model_.values, model_.enabled, model_.compact, model_.advancedOpen);

    // Each description becomes the note under the control with its schema ID.
    for (auto& group : body_)
    {
        group.notes.assign(group.controls.size(), {});
        for (std::size_t index = 0; index < group.controls.size(); ++index)
            for (const auto& description : model_.descriptions)
                if (group.controls[index]->getComponentID() == description.schemaId)
                    group.notes[index] = description.text;
    }

    auto pad = model_.pad;
    pad.enabled = pad.enabled && model_.enabled;
    pad.compact = pad.compact || model_.compact;
    pad_.setModel(std::move(pad));

    resized();
    repaint();
}

void MacroPad::setActionCallback(MacroPadCallback callback)
{
    callback_ = std::move(callback);
}

int MacroPad::heightForWidth(int width)
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int MacroPad::layout(juce::Rectangle<int> content, bool apply)
{
    auto y = content.getY();
    const auto padWidth = pad_.preferredWidth();
    const auto padHeight = pad_.preferredHeight();

    // The pad stays at the right while the controls keep at least the pad width. A narrower tile puts the pad under them.
    const auto beside = content.withY(y).withTrimmedRight(padWidth + tokens::space::gutter);
    if (beside.getWidth() >= padWidth)
    {
        if (apply)
            pad_.setBounds(content.getRight() - padWidth, y, padWidth, padHeight);
        y += juce::jmax(padHeight, layoutFlow(body_, beside, apply));
    }
    else
    {
        y += layoutFlow(body_, content.withY(y), apply) + tokens::space::md;
        if (apply)
            pad_.setBounds(content.getX(), y, padWidth, padHeight);
        y += padHeight;
    }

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

void MacroPad::send(MacroPadAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void MacroPad::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, body_, model_.enabled);

    if (controls_.advancedOpen())
        paintFlow(graphics, advanced_, model_.enabled);

    paintTileState(graphics, *this, model_.selected, controls_.modified(model_.values));
}

void MacroPad::resized()
{
    layout(contentBounds(), true);
}

void MacroPad::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the tile background selects the tile.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
