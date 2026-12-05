#include "panels/WavetableSlots.h"

#include "components/Announcement.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
// A row is one dense row plus a small space, so the preview well has room for one wave cycle.
constexpr int rowHeight { tokens::size::denseRowHeight + tokens::space::sm };
constexpr int rowGap { tokens::space::xs };
constexpr int numberWidth { tokens::space::xl };
constexpr int previewWidth { tokens::space::xxl * 2 };
} // namespace

class WavetableSlots::List final : public juce::Component
{
public:
    explicit List(WavetableSlots& owner) : owner_(owner)
    {
        setWantsKeyboardFocus(true);
    }

    int preferredHeight() const
    {
        // An empty list keeps one row for its message, so the tile does not collapse.
        const auto count = juce::jmax(1, static_cast<int>(owner_.model_.slots.size()));
        return count * rowHeight + (count - 1) * rowGap;
    }

    juce::Rectangle<int> rowBounds(int slot) const
    {
        if (slot < 0 || slot >= static_cast<int>(owner_.model_.slots.size()))
            return {};

        return { 0, slot * (rowHeight + rowGap), getWidth(), rowHeight };
    }

    juce::String announcement() const
    {
        // Screen readers and the empty row read the same text.
        const auto& model = owner_.model_;
        if (model.slots.empty())
            return "No wavetable slots";

        if (model.selectedSlot < 0 || model.selectedSlot >= static_cast<int>(model.slots.size()))
            return "No slot selected";

        return "Slot " + juce::String(model.selectedSlot + 1) + ", "
             + model.slots[static_cast<std::size_t>(model.selectedSlot)].name;
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto& model = owner_.model_;
        const auto enabled = model.enabled;

        if (model.slots.empty())
        {
            const auto row = getLocalBounds().withHeight(rowHeight);
            drawInsetFrame(graphics, row.toFloat());
            drawText(graphics, announcement(), row, tokens::type::caption, juce::Justification::centred);
            return;
        }

        for (std::size_t index = 0; index < model.slots.size(); ++index)
        {
            const auto slot = static_cast<int>(index);
            auto row = rowBounds(slot);
            drawInsetFrame(graphics, row.toFloat());

            // The selected row gets the selected surface and a brighter outline, so selection does not rely on hue.
            if (slot == model.selectedSlot)
            {
                const auto frame = row.toFloat().reduced(tokens::size::hairline * 0.5f);
                graphics.setColour(colour(tokens::colour::selected));
                graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
                graphics.setColour(colour(enabled ? tokens::colour::secondaryInk : tokens::colour::caption));
                graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);
            }

            const auto ink = colour(enabled ? tokens::colour::primaryInk : tokens::colour::disabledInk);
            drawText(graphics, juce::String(slot + 1), row.removeFromLeft(numberWidth), tokens::type::controlValue, ink,
                     juce::Justification::centred);
            drawPreviewWell(graphics, row.removeFromLeft(previewWidth).reduced(0, tokens::space::xs).toFloat(),
                            model.slots[index].preview, enabled);
            row.removeFromLeft(tokens::space::md);
            drawText(graphics, model.slots[index].name, row.withTrimmedRight(tokens::space::md), tokens::type::itemTitle, ink);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        // The callback can send a new model, so the loop stops at the first hit.
        for (int slot = 0; slot < static_cast<int>(owner_.model_.slots.size()); ++slot)
            if (rowBounds(slot).contains(event.getPosition()))
            {
                owner_.select(slot);
                return;
            }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto count = static_cast<int>(owner_.model_.slots.size());
        const auto current = owner_.model_.selectedSlot;
        const auto code = key.getKeyCode();

        // With no selection, Down selects the first row and Up selects the last row.
        if (code == juce::KeyPress::downKey)
            owner_.select(current < 0 ? 0 : juce::jmin(count - 1, current + 1));
        else if (code == juce::KeyPress::upKey)
            owner_.select(current < 0 ? count - 1 : juce::jmax(0, current - 1));
        else if (code == juce::KeyPress::homeKey)
            owner_.select(0);
        else if (code == juce::KeyPress::endKey)
            owner_.select(count - 1);
        else
            return false;

        return true;
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return makeAnnouncedHandler(*this, juce::AccessibilityRole::list, [this] { return announcement(); });
    }

private:
    WavetableSlots& owner_;
};

WavetableSlots::WavetableSlots()
    : SectionTile("Wavetable slots"), list_(std::make_unique<List>(*this))
{
    addAndMakeVisible(*list_);
    setModel({});
}

WavetableSlots::~WavetableSlots() = default;

void WavetableSlots::setModel(WavetableSlotsModel model)
{
    model_ = std::move(model);
    list_->setComponentID(model_.id);
    list_->setTitle(model_.label);
    list_->setEnabled(model_.enabled);
    resized();
    repaint();
    list_->repaint();
    announceStateChange(*list_);
}

void WavetableSlots::setActionCallback(WavetableSlotsCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component& WavetableSlots::list() noexcept
{
    return *list_;
}

juce::Rectangle<int> WavetableSlots::rowBounds(int slot) const
{
    return list_->rowBounds(slot);
}

int WavetableSlots::heightForWidth(int) const
{
    return heightForContent(list_->preferredHeight());
}

void WavetableSlots::select(int slot)
{
    // The owner keeps the selection. A key at the end of the list or a click on the selected row sends no event.
    const auto valid = slot >= 0 && slot < static_cast<int>(model_.slots.size());
    if (!valid || slot == model_.selectedSlot || !model_.enabled || model_.readOnly)
        return;

    if (callback_)
        callback_({ model_.id, slot });
}

void WavetableSlots::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintTileState(graphics, *this, false, model_.modified);
}

void WavetableSlots::resized()
{
    list_->setBounds(contentBounds().withHeight(list_->preferredHeight()));
}
} // namespace solstice::ui
