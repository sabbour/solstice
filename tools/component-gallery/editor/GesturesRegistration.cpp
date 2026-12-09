#include "editor/GalleryRegistration.h"

#include "components/ComboBox.h"
#include "components/SelectorMenu.h"
#include "components/SectionTile.h"
#include "panels/ControlFactory.h"
#include "schema/ControlCatalog.h"
#include "theme/SolsticeTheme.h"

#include <string_view>

namespace solstice::gallery::editor
{
namespace
{
namespace tokens = ui::tokens;

const ui::ControlSpec& catalogSpec(std::string_view id)
{
    const auto* spec = ui::findControl(id);
    // The gallery names catalog fields. A missing field is a broken fixture.
    jassert(spec != nullptr);
    return spec != nullptr ? *spec : ui::controlCatalog().front();
}

// Returns the stored value of the choice with a label. The fixtures name choices by label, as mock 12 does.
double choiceValue(const ui::ControlSpec& spec, std::string_view label)
{
    for (const auto& choice : spec.choices)
        if (choice.label == label)
            return juce::String::fromUTF8(choice.raw.data(), static_cast<int>(choice.raw.size())).getDoubleValue();
    jassertfalse;
    return 0.0;
}

int selectorWidth()
{
    return tokens::size::controlColumn * 2;
}

// One panel of mock 12: the title, a caption, the closed selector, and its open choices under it. The panel owns
// the selector and the open menu. It stores each committed value and sends the new model back, as an app owner does.
class SelectorPanel final : public ui::SectionTile
{
public:
    SelectorPanel(juce::String title, juce::String caption, const ui::ControlSpec& spec, double value, int gridColumns = 3)
        : ui::SectionTile(std::move(title)), caption_(std::move(caption)), spec_(spec), gridColumns_(gridColumns)
    {
        selector_ = ui::makeControl(spec_, ui::makeControlModel(spec_, value),
                                    [this](const ui::ControlEvent& event)
                                    {
                                        if (event.gesture != ui::ControlGesture::Preview)
                                            setValue(event.value);
                                    });
        addAndMakeVisible(*selector_);

        auto& box = selector();
        juce::StringArray labels;
        for (const auto& choice : box.choices())
            labels.add(choice.label);
        menu_ = std::make_unique<ui::ChoiceMenu>(box.menuStyle(), labels, box.selectedIndex());
        menu_->setChooseCallback([this](int index) { setValue(selector().choices()[static_cast<std::size_t>(index)].value); });
        // The open choices show the help of the selector, as the popup of the selector does.
        menu_->setHelpModel(box.helpModel());
        addAndMakeVisible(*menu_);
    }

    int preferredWidth() const
    {
        return tokens::space::tilePaddingX * 2 + juce::jmax(selectorWidth(), menuWidth());
    }

    int heightForWidth(int width) const
    {
        const auto content = width - tokens::space::tilePaddingX * 2;
        return heightForContent(tokens::type::caption.lineHeight + tokens::space::xs
                                + ui::controlPreferredHeight(*selector_) + tokens::space::xs
                                + menu_->preferredHeight(juce::jmin(content, menuWidth())));
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::SectionTile::paint(graphics);
        ui::drawText(graphics, caption_, contentBounds().removeFromTop(tokens::type::caption.lineHeight), tokens::type::caption);
    }

    void resized() override
    {
        auto area = contentBounds();
        area.removeFromTop(tokens::type::caption.lineHeight + tokens::space::xs);
        selector_->setBounds(area.removeFromTop(ui::controlPreferredHeight(*selector_))
                                 .withWidth(juce::jmin(area.getWidth(), selectorWidth())));
        area.removeFromTop(tokens::space::xs);
        const auto width = juce::jmin(area.getWidth(), menuWidth());
        menu_->setBounds(area.withWidth(width).withHeight(menu_->preferredHeight(width)));
    }

private:
    ui::ComboBox& selector() const
    {
        return static_cast<ui::ComboBox&>(*selector_);
    }

    int menuWidth() const
    {
        const auto natural = menu_->preferredWidth(gridColumns_);
        return menu_->style() == ui::SelectorMenuStyle::List ? juce::jmax(selectorWidth(), natural) : natural;
    }

    void setValue(double value)
    {
        ui::setControlModel(*selector_, ui::makeControlModel(spec_, value));
        menu_->setSelectedIndex(selector().selectedIndex());
        menu_->setHelpModel(selector().helpModel());
    }

    juce::String caption_;
    const ui::ControlSpec& spec_;
    int gridColumns_;
    std::unique_ptr<juce::Component> selector_;
    std::unique_ptr<ui::ChoiceMenu> menu_;
};

std::unique_ptr<StateCell> choiceCell(juce::String caption, const ui::ControlSpec& spec, const ui::FieldValue& field)
{
    auto control = ui::makeControl(spec, ui::makeControlModel(spec, field), {});
    auto* raw = control.get();
    return std::make_unique<StateCell>(std::move(caption), std::move(control),
                                       [raw] { return ui::controlPreferredHeight(*raw); });
}

// The choice text rules of docs/design/equator2-replica.md: a label for a known choice in each edit state, and the
// stored token for an unknown choice.
std::unique_ptr<StateTile> choiceTextTile()
{
    auto tile = std::make_unique<StateTile>("Choice text", tokens::size::controlColumn * 2);
    const auto& filter = catalogSpec("Filter 1 Type");
    const auto& source = catalogSpec("Source 4 Type");

    tile->addCell(choiceCell("Editable", filter, choiceValue(filter, "LP24")));
    tile->addCell(choiceCell("Read-only", source, choiceValue(source, "Sampler")));
    ui::FieldValue blocked { choiceValue(filter, "BP") };
    blocked.dependenciesHold = false;
    tile->addCell(choiceCell("Blocked dependency", filter, blocked));
    ui::FieldValue unknown { 7.0 };
    unknown.token = "7.0";
    tile->addCell(choiceCell("Unknown choice", source, unknown));
    return tile;
}

// The selector menus of mock 12 and the choice text states, in rows that wrap at the section width.
class SelectorSection final : public GallerySection
{
public:
    SelectorSection()
    {
        setTitle("Selector menus");
        const auto add = [this](juce::String title, juce::String caption, std::string_view id, std::string_view choice,
                                int gridColumns = 3)
        {
            const auto& spec = catalogSpec(id);
            auto panel = std::make_unique<SelectorPanel>(std::move(title), std::move(caption), spec,
                                                         choiceValue(spec, choice), gridColumns);
            addAndMakeVisible(*panel);
            panels_.push_back(std::move(panel));
        };

        add("Source type", "Source 1 header. Upper case when closed.", "Source 1 Type", "Wavetable");
        add("Noise type", "Source 6 content for NOISE.", "Source 6 Noise Type", "White");
        add("Voice mode", "GLOBAL PRESET SETTINGS, row 3.", "Voice Mode", "Poly");
        add("Preset slide mode", "GLOBAL PRESET SETTINGS, row 3.", "Slide Absolute To Relative Mode Enabled", "Relative");
        add("Filter type", "FILTER 1, FILTER 2, and each source filter.", "Filter 1 Type", "LP12", 5);
        add("LFO wave shape", "LFO 1 to LFO 5.", "LFO 1 Wave Shape", "Sine");
        add("Effect type", "The selected slot on EFFECTS.", "Effect 1 Type", "Bitcrusher");
        add("Chain configuration", "EFFECTS chain header.", "Effect Routing Type", "Mixed");
        add("FX mod", "GLOBAL PRESET SETTINGS, row 3.", "Effect Modulation Mode", "Most Recent Note");
        add("Envelope mode", "AMP ENV and ENV 2 to ENV 5.", "Amp Envelope Repeat Type", "ADS-R");
        add("Math operation", "MATH 1 to MATH 4.", "Math 1 Mode", "Add");
        add("FM modulator", "Expanded source, FM.", "Source 1 FM Modulator 1", "None");

        choiceText_ = choiceTextTile();
        addAndMakeVisible(*choiceText_);
    }

    int heightForWidth(int width) override
    {
        return layout(width, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics,
                     getTitle(),
                     getLocalBounds()
                         .reduced(tokens::space::pageMinMargin, 0)
                         .withTrimmedTop(tokens::space::xl)
                         .withHeight(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle);
    }

    void resized() override
    {
        layout(getWidth(), true);
    }

private:
    // Puts the panels from left to right and starts a new row at the right edge. Returns the section height.
    int layout(int width, bool apply)
    {
        const auto left = tokens::space::pageMinMargin;
        const auto right = width - tokens::space::pageMinMargin;
        auto x = left;
        auto y = tokens::space::xl + tokens::type::pageTitle.lineHeight + tokens::space::md + tokens::space::xl;
        auto rowHeight = 0;

        for (const auto& panel : panels_)
        {
            const auto panelWidth = juce::jmin(right - left, panel->preferredWidth());
            if (x > left && x + panelWidth > right)
            {
                x = left;
                y += rowHeight + tokens::space::gutter;
                rowHeight = 0;
            }

            const auto height = panel->heightForWidth(panelWidth);
            if (apply)
                panel->setBounds(x, y, panelWidth, height);
            x += panelWidth + tokens::space::gutter;
            rowHeight = juce::jmax(rowHeight, height);
        }

        y += rowHeight + tokens::space::gutter;
        const auto tileHeight = choiceText_->heightForWidth(right - left);
        if (apply)
            choiceText_->setBounds(left, y, right - left, tileHeight);
        return y + tileHeight + tokens::space::xl;
    }

    std::vector<std::unique_ptr<SelectorPanel>> panels_;
    std::unique_ptr<StateTile> choiceText_;
};
} // namespace

void addGesturesSections(std::vector<SectionEntry>& sections)
{
    sections.push_back({ "selector-menus", [] { return std::unique_ptr<GallerySection>(std::make_unique<SelectorSection>()); } });
}
} // namespace solstice::gallery::editor
