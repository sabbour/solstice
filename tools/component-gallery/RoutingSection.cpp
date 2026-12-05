#include "GallerySection.h"

#include "panels/EffectChain.h"
#include "panels/GlobalSettings.h"
#include "panels/RoutingMatrix.h"
#include "theme/SolsticeTheme.h"

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

/** One composite with a state caption above it. The cell owns the composite. */
class CompositeCell final : public juce::Component
{
public:
    CompositeCell(juce::String caption, std::unique_ptr<juce::Component> composite, std::function<int(int)> height)
        : caption_(std::move(caption)), composite_(std::move(composite)), height_(std::move(height))
    {
        addAndMakeVisible(*composite_);
    }

    int heightForWidth(int width) const { return captionHeight() + height_(width); }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics, caption_, getLocalBounds().withHeight(tokens::type::caption.lineHeight), tokens::type::caption);
    }

    void resized() override
    {
        composite_->setBounds(getLocalBounds().withTrimmedTop(captionHeight()));
    }

private:
    static int captionHeight() { return tokens::type::caption.lineHeight + tokens::space::sm; }

    juce::String caption_;
    std::unique_ptr<juce::Component> composite_;
    std::function<int(int)> height_;
};

/** One composite family: a heading and its state cells. */
struct CompositeGroup
{
    juce::String heading;
    std::vector<std::unique_ptr<CompositeCell>> cells;
};

class RoutingSection final : public GallerySection
{
public:
    RoutingSection()
    {
        setTitle(title_);
        addGroup(routingGroup());
        addGroup(effectsGroup());
        addGroup(globalGroup());
    }

    int heightForWidth(int width) override { return layout(width, false); }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl);
        ui::drawText(graphics, title_, area.withHeight(tokens::type::pageTitle.lineHeight), tokens::type::pageTitle);

        for (const auto& group : groups_)
            if (!group.cells.empty())
                ui::drawText(graphics, group.heading,
                             area.withY(group.cells.front()->getY() - headingHeight())
                                 .withHeight(tokens::type::itemTitle.lineHeight),
                             tokens::type::itemTitle);
    }

    void resized() override { layout(getWidth(), true); }

private:
    static int titleHeight() { return tokens::type::pageTitle.lineHeight + tokens::space::md; }
    static int headingHeight() { return tokens::type::itemTitle.lineHeight + tokens::space::md; }

    // The same walk measures and places the cells, so the snapshot height always matches the layout.
    int layout(int width, bool apply)
    {
        const auto contentWidth = width - tokens::space::pageMinMargin * 2;
        auto top = tokens::space::xl + titleHeight();

        for (const auto& group : groups_)
        {
            top += tokens::space::md + headingHeight();

            for (const auto& cell : group.cells)
            {
                const auto height = cell->heightForWidth(contentWidth);
                if (apply)
                    cell->setBounds(tokens::space::pageMinMargin, top, contentWidth, height);
                top += height + tokens::space::xl;
            }
        }

        return top;
    }

    void addGroup(CompositeGroup group)
    {
        for (const auto& cell : group.cells)
            addAndMakeVisible(*cell);
        groups_.push_back(std::move(group));
    }

    // The gallery is the owner. It stores each committed value and sends the new model back.
    template <typename Composite, typename Model>
    static void own(Composite& composite, Model model, std::function<void()> relayout)
    {
        composite.setModel(model);
        composite.setActionCallback([&composite, relayout](const ui::SchemaPanelAction& action)
        {
            if (action.kind == ui::SchemaPanelAction::Kind::ShowAdvanced)
            {
                relayout();
                return;
            }

            if (action.kind != ui::SchemaPanelAction::Kind::Control
                || (action.control.gesture != ui::ControlGesture::Commit && action.control.gesture != ui::ControlGesture::Reset))
                return;

            auto next = composite.model();
            next.values[action.control.id] = action.control.value;
            composite.setModel(next);
        });
    }

    std::function<void()> relayout()
    {
        return [this] { resized(); };
    }

    template <typename Composite, typename Model>
    std::unique_ptr<CompositeCell> cell(juce::String caption, Model model, std::function<void(Composite&)> fixture = {})
    {
        auto composite = std::make_unique<Composite>();
        auto* raw = composite.get();
        own(*raw, std::move(model), relayout());
        if (fixture)
            fixture(*raw);

        return std::make_unique<CompositeCell>(std::move(caption), std::move(composite),
                                               [raw](int width) { return raw->heightForWidth(width); });
    }

    CompositeGroup routingGroup()
    {
        CompositeGroup group { "Routing matrix", {} };
        group.cells.push_back(cell<ui::RoutingMatrix>("Normal", ui::RoutingMatrixModel {}));
        group.cells.push_back(cell<ui::RoutingMatrix>("Selected cell", ui::RoutingMatrixModel {},
                                                      [](ui::RoutingMatrix& matrix)
                                                      { matrix.graph().setSelectedCell({ 3, 3 }); }));

        ui::RoutingMatrixModel disabled;
        disabled.enabled = false;
        group.cells.push_back(cell<ui::RoutingMatrix>("Disabled", disabled));

        ui::RoutingMatrixModel modified;
        modified.values = { { "Input 1 to FX 1 Mixer Gain", 0.0 },
                            { "Input 1 to FX 2 Mixer Gain", 0.5 },
                            { "Output to Dry Mixer Gain", 0.75 },
                            { "Ring Mod to FX 1 Mixer Gain", 0.35 },
                            { "Ring Mod Enabled", 1.0 } };
        group.cells.push_back(cell<ui::RoutingMatrix>("Modified", modified));
        return group;
    }

    CompositeGroup effectsGroup()
    {
        CompositeGroup group { "Effect chain", {} };
        group.cells.push_back(cell<ui::EffectChain>("Normal", ui::EffectChainModel {}));
        group.cells.push_back(cell<ui::EffectChain>("Selected slot", ui::EffectChainModel {},
                                                    [](ui::EffectChain& chain) { chain.setSelectedSlot(6); }));

        ui::EffectChainModel disabled;
        disabled.enabled = false;
        group.cells.push_back(cell<ui::EffectChain>("Disabled", disabled));

        // Slot 1 is on, slot 2 is bypassed with a type, slot 4 is on with type 0, and the other slots are empty.
        ui::EffectChainModel modified;
        modified.values = { { "Effect 1 Type", 3.0 },
                            { "Effect 1 Enabled", 1.0 },
                            { "Effect 2 Type", 5.0 },
                            { "Effect 4 Enabled", 1.0 } };
        group.cells.push_back(cell<ui::EffectChain>("Modified", modified,
                                                    [](ui::EffectChain& chain) { chain.setSelectedSlot(1); }));
        return group;
    }

    CompositeGroup globalGroup()
    {
        CompositeGroup group { "Global settings", {} };
        group.cells.push_back(cell<ui::GlobalSettings>("Normal", ui::GlobalSettingsModel {}));
        group.cells.push_back(cell<ui::GlobalSettings>("Advanced open", ui::GlobalSettingsModel {},
                                                       [](ui::GlobalSettings& settings) { settings.setAdvancedOpen(true); }));

        ui::GlobalSettingsModel disabled;
        disabled.enabled = false;
        group.cells.push_back(cell<ui::GlobalSettings>("Disabled", disabled));

        ui::GlobalSettingsModel modified;
        modified.values = { { "Octave Shift", 1.0 },
                            { "Voice Count", 8.0 },
                            { "Preset Level", 0.8 },
                            { "Portamento Duration", 0.25 },
                            { "Voice Mode", 1.0 } };
        group.cells.push_back(cell<ui::GlobalSettings>("Modified", modified));
        return group;
    }

    const juce::String title_ { "Routing, effects, and global" };
    std::vector<CompositeGroup> groups_;
};
} // namespace

std::unique_ptr<GallerySection> makeRoutingSection()
{
    return std::make_unique<RoutingSection>();
}
} // namespace solstice::gallery
