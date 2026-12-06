#include "GallerySection.h"

#include "panels/ControlFactory.h"
#include "panels/SchemaControls.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <array>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

const ui::ControlSpec& spec(const char* schemaId)
{
    const auto* found = ui::findControl(schemaId);
    jassert(found != nullptr);
    return found != nullptr ? *found : ui::controlCatalog().front();
}

// A generated control in a cell, with the state that makeControlModel gives for one field.
std::unique_ptr<StateCell> fieldCell(juce::String caption, const ui::ControlSpec& control, const ui::FieldValue& field,
                                     bool hover)
{
    auto primitive = ui::makeControl(control, ui::makeControlModel(control, field), {});
    auto* raw = primitive.get();
    auto cell = std::make_unique<StateCell>(std::move(caption), std::move(primitive),
                                            [raw] { return ui::controlPreferredHeight(*raw); });

    // A knob shows its value in place of its label on hover. The fixture hover shows that text in a static snapshot.
    if (hover)
        cell->getProperties().set(ui::property::visualState, "hover");

    return cell;
}

// The grid offers no control for a field that the preset does not have. The cell shows that empty place.
std::unique_ptr<StateCell> absentCell(const ui::ControlSpec& control)
{
    auto grid = std::make_unique<ui::SchemaControlGrid>(std::vector<const ui::ControlSpec*> { &control }, ui::ControlEventCallback {});
    ui::FieldValue field;
    field.present = false;
    grid->setValues({ { ui::specText(control.schemaId), field } }, true);
    auto* raw = grid.get();
    return std::make_unique<StateCell>("Absent", std::move(grid), [raw] { return raw->heightForWidth(raw->getWidth()); });
}

std::unique_ptr<StateTile> valueStates()
{
    auto tile = std::make_unique<StateTile>("Generated control states");
    const auto& cutoff = spec("Filter 1 Cutoff");
    const auto& level = spec("Preset Level");
    const auto& frequency = spec("LFO 1 Frequency");

    ui::FieldValue editable { 0.62 };
    editable.token = "0.62";
    tile->addCell(fieldCell("Editable", cutoff, editable, false));
    tile->addCell(fieldCell("Editable, hover", cutoff, editable, true));

    ui::FieldValue raw { 0.6615158319473267 };
    raw.token = "0.6615158319473267";
    tile->addCell(fieldCell("Read-only, hover", level, raw, true));

    tile->addCell(absentCell(spec("Amp Envelope Attack")));

    // LFO 1 Frequency depends on Sync off. With Sync on, the field shows its raw token in the disabled state.
    ui::FieldValue synced { frequency.fixtureValue };
    synced.dependenciesHold = false;
    tile->addCell(fieldCell("Disabled, hover", frequency, synced, true));

    auto rejected = editable;
    rejected.error = "Value is out of range.";
    tile->addCell(fieldCell("Invalid", cutoff, rejected, false));
    return tile;
}

struct DocumentRow
{
    const char* caption;
    ui::DocumentModel model;
};

// A full-width shell for each document state, so the top bar uses the real window width.
class EditingSection final : public GallerySection
{
public:
    EditingSection() : tile_(valueStates())
    {
        setTitle("Editing");
        addAndMakeVisible(*tile_);

        for (std::size_t index = 0; index < shells_.size(); ++index)
        {
            auto& shell = shells_[index];
            shell.setNavigationVisible(true);
            shell.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
            shell.setDocument(rows()[index].model);
            addAndMakeVisible(shell);
        }
    }

    static const std::array<DocumentRow, 3>& rows()
    {
        static const std::array<DocumentRow, 3> documentRows {
            DocumentRow { "Saved", { "Glass Pad", false, true } },
            DocumentRow { "Unsaved", { "Glass Pad", true, true } },
            DocumentRow { "Unsaved factory preset", { "Factory Bells", true, false } },
        };
        return documentRows;
    }

    int rowHeight(const ui::AppShell& shell, int width) const
    {
        return tokens::type::caption.lineHeight + tokens::space::sm + shell.topBarHeight(width) + tokens::space::gutter;
    }

    // This sum must match resized. The snapshot test sets the shell height from it.
    int heightForWidth(int width) override
    {
        auto total = tokens::space::xl + titleHeight();
        total += tile_->heightForWidth(width - tokens::space::pageMinMargin * 2) + tokens::space::xl;

        for (const auto& shell : shells_)
            total += rowHeight(shell, width);

        return total;
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl);
        ui::drawText(graphics, getTitle(), area.removeFromTop(tokens::type::pageTitle.lineHeight), tokens::type::pageTitle);

        for (std::size_t index = 0; index < shells_.size(); ++index)
        {
            const auto top = shells_[index].getY() - tokens::space::sm - tokens::type::caption.lineHeight;
            ui::drawText(graphics, rows()[index].caption, area.withY(top).withHeight(tokens::type::caption.lineHeight),
                         tokens::type::caption);
        }
    }

    void resized() override
    {
        auto top = tokens::space::xl + titleHeight();
        const auto tileWidth = getWidth() - tokens::space::pageMinMargin * 2;
        tile_->setBounds(tokens::space::pageMinMargin, top, tileWidth, tile_->heightForWidth(tileWidth));
        top = tile_->getBottom() + tokens::space::xl;

        for (auto& shell : shells_)
        {
            shell.setBounds(0, top + tokens::type::caption.lineHeight + tokens::space::sm, getWidth(),
                            shell.topBarHeight(getWidth()));
            top += rowHeight(shell, getWidth());
        }
    }

private:
    std::unique_ptr<StateTile> tile_;
    std::array<ui::AppShell, 3> shells_;
};
} // namespace

std::unique_ptr<GallerySection> makeEditingSection()
{
    return std::make_unique<EditingSection>();
}
} // namespace solstice::gallery
