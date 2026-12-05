#include "panels/EffectChain.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr std::string_view slotPrefix { "Effect " };
const juce::String typeLabel { "Type" };
const juce::String enabledLabel { "Enabled" };

juce::String stateText(EffectSlotState state)
{
    switch (state)
    {
        case EffectSlotState::On:
            return "On";
        case EffectSlotState::Bypassed:
            return "Bypassed";
        case EffectSlotState::Empty:
            break;
    }

    return "Empty";
}

StatusTone stateTone(EffectSlotState state)
{
    return state == EffectSlotState::On ? StatusTone::Success : StatusTone::Caption;
}

// The status line draws a dot and its text as one unit, the same as StatusBadge.
void drawStatus(juce::Graphics& graphics, juce::Rectangle<int> area, const juce::String& text, StatusTone tone,
                juce::Justification justification, bool enabled)
{
    const auto dot = static_cast<int>(tokens::size::statusDot);
    const auto width = juce::jmin(area.getWidth(),
                                  dot + tokens::space::sm + static_cast<int>(std::ceil(textWidth(text, tokens::type::detail))));
    auto line = justification.testFlags(juce::Justification::right) ? area.removeFromRight(width) : area.removeFromLeft(width);
    drawStatusDot(graphics, line.removeFromLeft(dot).toFloat().getCentre(), enabled ? tone : StatusTone::Caption);
    line.removeFromLeft(tokens::space::sm);
    drawText(graphics, text, line, tokens::type::detail,
             colour(enabled ? tokens::type::detail.colour : tokens::colour::disabledInk), juce::Justification::centredLeft);
}
} // namespace

/** One selectable slot. The toggle state marks the selected slot. */
class EffectChain::SlotButton final : public juce::Button
{
public:
    explicit SlotButton(juce::String number) : juce::Button(number), number_(std::move(number))
    {
        setClickingTogglesState(false);
        setWantsKeyboardFocus(true);
    }

    void show(const juce::String& name, const juce::String& typeText, EffectSlotState state, bool modified, bool selected)
    {
        typeText_ = typeText;
        state_ = state;
        modified_ = modified;
        setToggleState(selected, juce::dontSendNotification);
        setTitle(name + ", " + (state == EffectSlotState::Empty ? stateText(state) : typeText + ", " + stateText(state))
                 + (modified ? ", modified" : ""));
        repaint();
    }

    static int preferredHeight()
    {
        return tokens::space::tilePaddingY * 2 + tokens::type::itemTitle.lineHeight + tokens::type::controlValue.lineHeight
             + tokens::type::detail.lineHeight + tokens::space::xs * 2;
    }

    void paintButton(juce::Graphics& graphics, bool highlighted, bool down) override
    {
        const auto enabled = isEnabled();
        const auto selected = getToggleState();
        const auto frame = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);

        graphics.setColour(colour(!enabled               ? tokens::colour::window
                                  : selected             ? tokens::colour::selected
                                  : highlighted || down ? tokens::colour::raisedControl
                                                         : tokens::colour::controlWell));
        graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
        graphics.setColour(colour(selected && enabled ? tokens::colour::primaryInk : tokens::colour::hairline));
        graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);

        const auto ink = [enabled](std::uint32_t token) { return colour(enabled ? token : tokens::colour::disabledInk); };
        auto area = getLocalBounds().reduced(tokens::space::md, tokens::space::tilePaddingY);
        auto top = area.removeFromTop(tokens::type::itemTitle.lineHeight);
        drawText(graphics, number_, top, tokens::type::itemTitle, ink(tokens::type::itemTitle.colour));

        if (modified_)
            drawStatusDot(graphics, { static_cast<float>(top.getRight()) - tokens::size::statusDot * 0.5f,
                                      static_cast<float>(top.getCentreY()) },
                          enabled ? StatusTone::Warning : StatusTone::Caption);

        area.removeFromTop(tokens::space::xs);
        const auto empty = state_ == EffectSlotState::Empty;
        drawText(graphics, empty ? stateText(state_) : typeText_, area.removeFromTop(tokens::type::controlValue.lineHeight),
                 tokens::type::controlValue, ink(empty ? tokens::colour::caption : tokens::type::controlValue.colour));

        // An empty slot has no status line. "Empty" is already its main text.
        area.removeFromTop(tokens::space::xs);
        if (!empty)
            drawStatus(graphics, area.removeFromTop(tokens::type::detail.lineHeight), stateText(state_), stateTone(state_),
                       juce::Justification::left, enabled);
    }

private:
    juce::String number_;
    juce::String typeText_;
    EffectSlotState state_ { EffectSlotState::Empty };
    bool modified_ { false };
};

struct EffectChain::Slot
{
    std::string_view section;
    const ControlSpec* type { nullptr };
    const ControlSpec* enabled { nullptr };
    std::unique_ptr<SlotButton> button;
    std::unique_ptr<SchemaControlGrid> grid;
    std::unique_ptr<AdvancedArea> advanced;
};

/** Grid of slot buttons. The arrow keys move the selection. */
class EffectChain::SlotGrid final : public juce::Component
{
public:
    explicit SlotGrid(EffectChain& owner) : owner_(owner) {}

    // A square grid is the preferred shape. The 12 slots then make 3 rows of 4, as in the mock.
    int preferredWidth() const
    {
        const auto columns = juce::jmax(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(owner_.slotCount())))));
        return columns * tokens::size::controlColumn + (columns - 1) * tokens::space::gutter;
    }

    int heightForWidth(int width) const
    {
        const auto count = owner_.slotCount();
        if (count == 0)
            return 0;

        const auto rows = (count + columns(width) - 1) / columns(width);
        return rows * SlotButton::preferredHeight() + (rows - 1) * tokens::space::gutter;
    }

    void resized() override
    {
        const auto columnCount = columns(getWidth());
        const auto width = (getWidth() - (columnCount - 1) * tokens::space::gutter) / columnCount;

        for (int index = 0; index < owner_.slotCount(); ++index)
            owner_.slots_[static_cast<std::size_t>(index)]->button->setBounds(
                (index % columnCount) * (width + tokens::space::gutter),
                (index / columnCount) * (SlotButton::preferredHeight() + tokens::space::gutter), width,
                SlotButton::preferredHeight());
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        const auto columnCount = columns(getWidth());
        auto next = owner_.selected_;

        if (code == juce::KeyPress::leftKey)
            --next;
        else if (code == juce::KeyPress::rightKey)
            ++next;
        else if (code == juce::KeyPress::upKey)
            next -= columnCount;
        else if (code == juce::KeyPress::downKey)
            next += columnCount;
        else
            return false;

        // The selection stops at the grid edge. The key is still used, so focus does not move to another component.
        if (next < 0 || next >= owner_.slotCount())
            return true;

        owner_.select(next, true);
        owner_.slots_[static_cast<std::size_t>(next)]->button->grabKeyboardFocus();
        return true;
    }

private:
    // The slots spread over the fewest rows, with the same count in each row.
    int columns(int width) const
    {
        const auto count = juce::jmax(1, owner_.slotCount());
        const auto fit = juce::jlimit(1, count, (width + tokens::space::gutter) / (tokens::size::controlColumn + tokens::space::gutter));
        const auto rows = (count + fit - 1) / fit;
        return (count + rows - 1) / rows;
    }

    EffectChain& owner_;
};

/** Header and generated controls of the selected slot. Each slot keeps its controls here. Only one slot shows. */
class EffectChain::Inspector final : public juce::Component
{
public:
    explicit Inspector(EffectChain& owner) : owner_(owner) {}

    int preferredWidth() const
    {
        // Two control columns keep the inspector readable when the selected slot has few controls.
        auto widest = tokens::size::controlColumn * 2 + tokens::space::gutter;
        for (const auto& slot : owner_.slots_)
            widest = juce::jmax(widest, slot->grid->preferredWidth());
        return widest;
    }

    // The tallest slot sets the height, so the page layout stays fixed when the selection moves.
    int heightForWidth(int width) const
    {
        auto body = 0;
        for (const auto& slot : owner_.slots_)
            body = juce::jmax(body, slotHeight(*slot, width));
        return tokens::type::itemTitle.lineHeight + tokens::space::md + body;
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto slot = owner_.selected_;
        if (slot >= owner_.slotCount())
            return;

        const auto enabled = owner_.model_.enabled;
        const auto header = getLocalBounds().removeFromTop(tokens::type::itemTitle.lineHeight);
        drawText(graphics, owner_.slotName(slot), header, tokens::type::itemTitle,
                 colour(enabled ? tokens::type::itemTitle.colour : tokens::colour::disabledInk));
        const auto state = owner_.slotState(slot);
        drawStatus(graphics, header, stateText(state) + (owner_.isSlotModified(slot) ? ", modified" : ""), stateTone(state),
                   juce::Justification::right, enabled);
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedTop(tokens::type::itemTitle.lineHeight + tokens::space::md);

        for (const auto& slot : owner_.slots_)
        {
            auto slotArea = area;
            slot->grid->setBounds(slotArea.removeFromTop(slot->grid->heightForWidth(area.getWidth())));
            slotArea.removeFromTop(tokens::space::md);
            slot->advanced->setBounds(slotArea.withHeight(slot->advanced->heightForWidth(area.getWidth())));
        }
    }

private:
    static int slotHeight(const Slot& slot, int width)
    {
        const auto advanced = slot.advanced->heightForWidth(width);
        return slot.grid->heightForWidth(width) + (advanced > 0 ? tokens::space::md + advanced : 0);
    }

    EffectChain& owner_;
};

EffectChain::EffectChain()
{
    setTitle("Effect chain");

    auto slotGrid = std::make_unique<SlotGrid>(*this);
    auto inspector = std::make_unique<Inspector>(*this);
    slotGrid_ = slotGrid.get();
    inspector_ = inspector.get();

    const auto forward = [this](const ControlEvent& event) { send({ SchemaPanelAction::Kind::Control, event, -1, false }); };
    const auto toggled = [this](bool open)
    {
        setAdvancedOpen(open);
        send({ SchemaPanelAction::Kind::ShowAdvanced, {}, -1, open });
    };

    // Each numbered "Effect N" section is one slot. Its number is the text after the prefix.
    for (const auto section : numberedSections(slotPrefix))
    {
        auto slot = std::make_unique<Slot>();
        slot->section = section;

        std::vector<const ControlSpec*> primary;
        std::vector<const ControlSpec*> advancedSpecs;
        for (const auto* spec : visibleControls(section))
        {
            specs_.push_back(spec);
            (spec->placement == ControlPlacement::Advanced ? advancedSpecs : primary).push_back(spec);

            // The slot summary reads the type and the switch by their labels. Both stay generated controls.
            const auto label = specText(spec->label);
            if (spec->kind == ControlKind::Stepper && label == typeLabel)
                slot->type = spec;
            if (spec->kind == ControlKind::Toggle && label == enabledLabel)
                slot->enabled = spec;
        }

        const auto index = static_cast<int>(slots_.size());
        slot->button = std::make_unique<SlotButton>(specText(section.substr(slotPrefix.size())));
        slot->button->onClick = [this, index] { select(index, true); };
        slotGrid_->addAndMakeVisible(*slot->button);

        slot->grid = std::make_unique<SchemaControlGrid>(primary, forward);
        slot->advanced = std::make_unique<AdvancedArea>(advancedSpecs, forward, toggled);
        inspector_->addChildComponent(*slot->grid);
        inspector_->addChildComponent(*slot->advanced);
        slots_.push_back(std::move(slot));
    }

    chainTile_ = std::make_unique<PanelTile>(
        "Effect chain", std::move(slotGrid), [this] { return slotGrid_->preferredWidth(); },
        [this](int width) { return slotGrid_->heightForWidth(width); });
    inspectorTile_ = std::make_unique<PanelTile>(
        "Inspector", std::move(inspector), [this] { return inspector_->preferredWidth(); },
        [this](int width) { return inspector_->heightForWidth(width); });
    addAndMakeVisible(*chainTile_);
    addAndMakeVisible(*inspectorTile_);

    setModel({});
    select(0, false);
}

EffectChain::~EffectChain() = default;

void EffectChain::setModel(EffectChainModel model)
{
    model_ = std::move(model);

    for (const auto& slot : slots_)
    {
        slot->grid->setValues(model_.values, model_.enabled);
        slot->advanced->grid().setValues(model_.values, model_.enabled);
        slot->advanced->disclosure().setEnabled(model_.enabled);
        slot->button->setEnabled(model_.enabled);
    }

    refreshSlots();
}

void EffectChain::setActionCallback(SchemaPanelCallback callback)
{
    callback_ = std::move(callback);
}

int EffectChain::slotCount() const noexcept
{
    return static_cast<int>(slots_.size());
}

juce::String EffectChain::slotName(int slot) const
{
    return slot >= 0 && slot < slotCount() ? specText(slots_[static_cast<std::size_t>(slot)]->section) : juce::String();
}

void EffectChain::setSelectedSlot(int slot)
{
    select(slot, false);
}

EffectSlotState EffectChain::slotState(int slot) const
{
    if (slot < 0 || slot >= slotCount())
        return EffectSlotState::Empty;

    const auto& entry = *slots_[static_cast<std::size_t>(slot)];

    // The switch is on at or above the middle of its range, the same rule as Toggle.
    if (entry.enabled != nullptr
        && controlValue(model_.values, *entry.enabled) >= (entry.enabled->minimum + entry.enabled->maximum) * 0.5)
        return EffectSlotState::On;

    // Phase 2 has no effect names. A type above the rule minimum counts as a loaded effect.
    if (entry.type != nullptr && controlValue(model_.values, *entry.type) > entry.type->minimum)
        return EffectSlotState::Bypassed;

    return EffectSlotState::Empty;
}

bool EffectChain::isSlotModified(int slot) const
{
    if (slot < 0 || slot >= slotCount())
        return false;

    const auto& entry = *slots_[static_cast<std::size_t>(slot)];
    return entry.grid->isModified() || entry.advanced->grid().isModified();
}

juce::Button* EffectChain::slotButton(int slot) const
{
    return slot >= 0 && slot < slotCount() ? slots_[static_cast<std::size_t>(slot)]->button.get() : nullptr;
}

juce::Component* EffectChain::control(const juce::String& schemaId) const
{
    for (const auto& slot : slots_)
    {
        if (auto* found = slot->grid->control(schemaId))
            return found;
        if (auto* found = slot->advanced->grid().control(schemaId))
            return found;
    }

    return nullptr;
}

void EffectChain::setAdvancedOpen(bool open)
{
    // One open state serves all slots, so a new selection keeps the advanced area the user chose.
    for (const auto& slot : slots_)
        slot->advanced->setOpen(open);

    resized();
}

void EffectChain::select(int slot, bool notify)
{
    if (slots_.empty())
        return;

    selected_ = juce::jlimit(0, slotCount() - 1, slot);

    // All controls exist at all times. The selection only changes which slot is visible in the inspector.
    for (int index = 0; index < slotCount(); ++index)
    {
        const auto& entry = *slots_[static_cast<std::size_t>(index)];
        entry.grid->setVisible(index == selected_);
        entry.advanced->setVisible(index == selected_ && !entry.advanced->isEmpty());
    }

    refreshSlots();

    if (notify)
        send({ SchemaPanelAction::Kind::SelectSlot, {}, selected_, false });
}

void EffectChain::send(const SchemaPanelAction& action) const
{
    if (callback_)
        callback_(action);
}

void EffectChain::refreshSlots()
{
    for (int index = 0; index < slotCount(); ++index)
    {
        const auto& entry = *slots_[static_cast<std::size_t>(index)];
        const auto type = entry.type != nullptr ? controlValue(model_.values, *entry.type) : 0.0;
        entry.button->show(slotName(index), "Type " + juce::String(juce::roundToInt(type)), slotState(index),
                           isSlotModified(index), index == selected_);
    }

    inspector_->repaint();
}

std::vector<PanelTile*> EffectChain::tiles() const
{
    return { chainTile_.get(), inspectorTile_.get() };
}

int EffectChain::heightForWidth(int width) const
{
    return layoutTileRows(tiles(), { 0, 0, width, 0 }, false);
}

void EffectChain::resized()
{
    layoutTileRows(tiles(), getLocalBounds(), true);
}
} // namespace solstice::ui
