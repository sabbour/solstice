#include "GallerySection.h"

#include "components/FileSelector.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/PathField.h"
#include "components/SearchField.h"
#include "components/TabButton.h"
#include "components/TagInput.h"
#include "components/TextField.h"
#include "components/ValidationMessage.h"
#include "theme/SolsticeTheme.h"

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

template <typename Primitive, typename Caption>
std::unique_ptr<StateCell> wrap(Caption caption, std::unique_ptr<Primitive> control)
{
    auto* raw = control.get();
    return std::make_unique<StateCell>(caption, std::move(control), [raw] { return raw->preferredHeight(); });
}

// Text and tag models share the state flags. The Empty state is a cell with no text.
template <typename Model>
Model withState(Model model, CellState state, const juce::String& errorText)
{
    model.id << "." << cellStateName(state).toLowerCase();
    model.enabled = state != CellState::Disabled;
    model.readOnly = state == CellState::ReadOnly;
    model.invalid = state == CellState::Invalid;
    model.errorText = model.invalid ? errorText : juce::String();
    model.busy = state == CellState::Busy;
    model.compact = state == CellState::Compact;
    return model;
}

constexpr CellState textStates[] { CellState::Normal,   CellState::Hover,   CellState::Focus, CellState::Disabled,
                                   CellState::ReadOnly, CellState::Invalid, CellState::Busy,  CellState::Compact };

// The gallery is the owner. It stores each committed text and sends the new model back.
template <typename Field>
std::unique_ptr<Field> textControl(const ui::TextModel& model)
{
    auto field = std::make_unique<Field>();
    auto* raw = field.get();
    field->setModel(model);
    field->setEventCallback([raw](const ui::TextEvent& event)
    {
        if (event.gesture == ui::TextGesture::Preview)
            return;

        auto next = raw->model();
        next.text = event.text;
        raw->setModel(next);
    });
    return field;
}

template <typename Field>
std::unique_ptr<StateTile> textTile(juce::String title, const ui::TextModel& base, const juce::String& errorText)
{
    auto tile = std::make_unique<StateTile>(std::move(title), workflowCellWidth);

    for (const auto state : textStates)
        tile->addCell(wrap(state, textControl<Field>(withState(base, state, errorText))));

    auto empty = base;
    empty.id << ".empty";
    empty.text.clear();
    tile->addCell(wrap(juce::String("Empty"), textControl<Field>(empty)));
    return tile;
}

std::unique_ptr<ui::TagInput> tagControl(const ui::TagInputModel& model)
{
    auto input = std::make_unique<ui::TagInput>();
    auto* raw = input.get();
    input->setModel(model);
    input->setEventCallback([raw](const ui::TagEvent& event)
    {
        auto next = raw->model();
        if (event.gesture == ui::TagGesture::Add)
            next.tags.add(event.tag);
        else
            next.tags.removeString(event.tag);
        raw->setModel(next);
    });
    return input;
}

std::unique_ptr<StateTile> tagTile()
{
    ui::TagInputModel base;
    base.id = "workflow.tags";
    base.label = "Tags";
    base.tags = { "lead", "ambient" };
    base.placeholder = "Add tag";

    auto tile = std::make_unique<StateTile>("Tag input", workflowCellWidth);

    for (const auto state : textStates)
        tile->addCell(wrap(state, tagControl(withState(base, state, "Use a maximum of 8 tags."))));

    auto empty = base;
    empty.id << ".empty";
    empty.tags.clear();
    tile->addCell(wrap(juce::String("Empty"), tagControl(empty)));
    return tile;
}

std::unique_ptr<StateTile> fileTile()
{
    ui::TextModel base;
    base.id = "workflow.file";
    base.label = "Sample folder";
    base.text = "C:\\Users\\Public\\Solstice\\Samples";
    base.placeholder = "No folder selected";
    base.detail = "Audio files (*.wav, *.aif)";

    auto tile = std::make_unique<StateTile>("File selector", workflowCellWidth);

    // The gallery opens no dialog. A browse request has no effect here.
    for (const auto state : textStates)
    {
        auto selector = std::make_unique<ui::FileSelector>();
        selector->setModel(withState(base, state, "The folder does not exist."));
        tile->addCell(wrap(state, std::move(selector)));
    }

    auto empty = base;
    empty.id << ".empty";
    empty.text.clear();
    auto selector = std::make_unique<ui::FileSelector>();
    selector->setModel(empty);
    tile->addCell(wrap(juce::String("Empty"), std::move(selector)));
    return tile;
}

std::unique_ptr<StateTile> pathTile()
{
    ui::TextModel base;
    base.id = "workflow.path";
    base.label = "Package folder";
    base.text = "C:\\Users\\Public\\Solstice\\Packages";
    base.placeholder = "Enter a folder";
    base.detail = "Output folder for the package.";
    return textTile<ui::PathField>("Path field", base, "The folder does not exist.");
}

// Centres a fixed-size control in its cell, so a button keeps its square size in a wide column.
class Centred final : public juce::Component
{
public:
    Centred(std::unique_ptr<juce::Component> control, std::function<juce::Point<int>()> size)
        : control_(std::move(control)), size_(std::move(size))
    {
        addAndMakeVisible(*control_);
    }

    int preferredHeight() const { return size_().y; }

    void resized() override
    {
        const auto size = size_();
        control_->setBounds(getLocalBounds().withSizeKeepingCentre(size.x, size.y));
    }

private:
    std::unique_ptr<juce::Component> control_;
    std::function<juce::Point<int>()> size_;
};

template <typename Caption>
std::unique_ptr<StateCell> iconCell(Caption caption, const ui::IconButtonModel& model)
{
    auto button = std::make_unique<ui::IconButton>();
    auto* raw = button.get();
    button->setModel(model);
    auto holder = std::make_unique<Centred>(std::move(button), [raw]
    {
        const auto size = raw->preferredSize();
        return juce::Point<int>(size, size);
    });
    return wrap(caption, std::move(holder));
}

std::unique_ptr<StateTile> iconButtonTile()
{
    ui::IconButtonModel base;
    base.id = "workflow.icon";
    base.label = "Duplicate pack";
    base.icon = ui::Icon::Duplicate;

    auto tile = std::make_unique<StateTile>("Icon button");

    for (const auto state : { CellState::Normal, CellState::Hover, CellState::Focus })
        tile->addCell(iconCell(state, base));

    auto selected = base;
    selected.selected = true;
    tile->addCell(iconCell(juce::String("Selected"), selected));

    auto disabled = base;
    disabled.enabled = false;
    tile->addCell(iconCell(CellState::Disabled, disabled));

    auto busy = base;
    busy.busy = true;
    tile->addCell(iconCell(CellState::Busy, busy));

    auto compact = base;
    compact.compact = true;
    tile->addCell(iconCell(CellState::Compact, compact));

    auto field = base;
    field.framed = false;
    field.icon = ui::Icon::Clear;
    tile->addCell(iconCell(juce::String("In a field"), field));
    return tile;
}

juce::String iconName(ui::Icon icon)
{
    switch (icon)
    {
        case ui::Icon::Add: return "Add";
        case ui::Icon::Remove: return "Remove";
        case ui::Icon::Duplicate: return "Duplicate";
        case ui::Icon::Import: return "Import";
        case ui::Icon::Folder: return "Folder";
        case ui::Icon::Search: return "Search";
        case ui::Icon::Clear: return "Clear";
        case ui::Icon::Close: return "Close";
        case ui::Icon::Menu: return "Menu";
        case ui::Icon::Check: return "Check";
        case ui::Icon::Warning: return "Warning";
        case ui::Icon::Error: return "Error";
        case ui::Icon::Information: return "Information";
        case ui::Icon::Chevron: return "Chevron";
        case ui::Icon::Reset: return "Reset";
        case ui::Icon::Expand: return "Expand";
        case ui::Icon::Collapse: return "Collapse";
        case ui::Icon::Settings: return "Settings";
        case ui::Icon::Save: return "Save";
        case ui::Icon::Faders: return "Faders";
        case ui::Icon::ChevronLeft: return "Chevron left";
        case ui::Icon::Synth: return "Synth";
        case ui::Icon::Routing: return "Routing";
        case ui::Icon::Effects: return "Effects";
        case ui::Icon::Undo: return "Undo";
        case ui::Icon::Redo: return "Redo";
        case ui::Icon::Analyzer: return "Analyzer";
        case ui::Icon::MidiReset: return "MIDI reset";
        case ui::Icon::Keys: return "Keys";
        case ui::Icon::StandardKeys: return "Standard keys";
        case ui::Icon::Book: return "Book";
        case ui::Icon::External: return "External";
        case ui::Icon::File: return "File";
        case ui::Icon::EffectBitcrusher: return "Effect bitcrusher";
        case ui::Icon::EffectDistortion: return "Effect distortion";
        case ui::Icon::EffectEq: return "Effect eq";
        case ui::Icon::EffectChorus: return "Effect chorus";
        case ui::Icon::EffectDelay: return "Effect delay";
        case ui::Icon::EffectModelDelay: return "Effect model delay";
        case ui::Icon::EffectGrainDelay: return "Effect grain delay";
        case ui::Icon::EffectRoomReverb: return "Effect room reverb";
        case ui::Icon::EffectBigReverb: return "Effect big reverb";
        case ui::Icon::EffectFilter: return "Effect filter";
        case ui::Icon::EffectCompressor: return "Effect compressor";
        case ui::Icon::EffectModelDistortion: return "Effect model distortion";
        case ui::Icon::EffectFlanger: return "Effect flanger";
        case ui::Icon::EffectPhaser: return "Effect phaser";
        case ui::Icon::EffectNoiseGate: return "Effect noise gate";
        case ui::Icon::EffectUtility: return "Effect utility";
        case ui::Icon::Seaboard: return "Seaboard";
    }

    return {};
}

std::unique_ptr<StateTile> iconsTile()
{
    auto tile = std::make_unique<StateTile>("Icons");

    for (const auto icon : ui::allIcons())
    {
        ui::IconButtonModel model;
        model.id = "workflow.icons." + iconName(icon).toLowerCase().removeCharacters(" ");
        model.label = iconName(icon);
        model.icon = icon;
        tile->addCell(iconCell(iconName(icon), model));
    }

    return tile;
}

std::unique_ptr<StateTile> validationTile()
{
    struct Fixture
    {
        const char* caption;
        ui::StatusTone tone;
        const char* text;
        const char* detail;
        const char* status;
        bool compact;
    };

    const Fixture fixtures[] {
        { "Success", ui::StatusTone::Success, "Package structure valid", "All required folders exist.", "OK", false },
        { "Warning", ui::StatusTone::Warning, "Cover art is small", "Use an image of 1024 x 1024 px.", "Warning", false },
        { "Error", ui::StatusTone::Error, "Missing samples", "2 presets use missing files.", "Error", false },
        { "Information", ui::StatusTone::Information, "Checking presets", "12 presets found.", "", false },
        { "Compact", ui::StatusTone::Error, "Cover art is not a PNG or JPEG file.", "", "", true },
    };

    auto tile = std::make_unique<StateTile>("Validation message", workflowCellWidth);

    for (const auto& fixture : fixtures)
    {
        ui::ValidationModel model;
        model.id = juce::String("workflow.validation.") + juce::String(fixture.caption).toLowerCase();
        model.tone = fixture.tone;
        model.text = fixture.text;
        model.detail = fixture.detail;
        model.statusText = fixture.status;
        model.compact = fixture.compact;
        auto message = std::make_unique<ui::ValidationMessage>();
        message->setModel(model);
        tile->addCell(wrap(juce::String(fixture.caption), std::move(message)));
    }

    return tile;
}

std::unique_ptr<ui::ListRow> rowControl(const ui::ListRowModel& model)
{
    auto row = std::make_unique<ui::ListRow>();
    auto* raw = row.get();
    row->setModel(model);
    row->setEventCallback([raw](const ui::ItemEvent& event)
    {
        auto next = raw->model();
        if (event.gesture == ui::ItemGesture::Check)
            next.checked = event.checked;
        else
            next.selected = true;
        raw->setModel(next);
    });
    return row;
}

std::unique_ptr<StateTile> rowTile()
{
    ui::ListRowModel base;
    base.id = "workflow.row";
    base.title = "Deep Horizons";
    base.detail = "Version 1.1.0";
    base.statusText = "Installed";
    base.statusTone = ui::StatusTone::Success;
    base.checkable = true;

    auto tile = std::make_unique<StateTile>("List row", workflowCellWidth);

    for (const auto state : { CellState::Normal, CellState::Hover, CellState::Focus })
    {
        auto model = base;
        model.id << "." << cellStateName(state).toLowerCase();
        tile->addCell(wrap(state, rowControl(model)));
    }

    auto selected = base;
    selected.id << ".selected";
    selected.selected = true;
    tile->addCell(wrap(juce::String("Selected"), rowControl(selected)));

    auto checked = base;
    checked.id << ".checked";
    checked.checked = true;
    tile->addCell(wrap(juce::String("Checked"), rowControl(checked)));

    auto disabled = base;
    disabled.id << ".disabled";
    disabled.enabled = false;
    tile->addCell(wrap(CellState::Disabled, rowControl(disabled)));

    auto invalid = base;
    invalid.id << ".invalid";
    invalid.invalid = true;
    invalid.statusText = "Invalid";
    invalid.statusTone = ui::StatusTone::Error;
    tile->addCell(wrap(CellState::Invalid, rowControl(invalid)));

    auto busy = base;
    busy.id << ".busy";
    busy.busy = true;
    busy.statusText = "Installing";
    busy.statusTone = ui::StatusTone::Information;
    tile->addCell(wrap(CellState::Busy, rowControl(busy)));

    auto compact = base;
    compact.id << ".compact";
    compact.compact = true;
    tile->addCell(wrap(CellState::Compact, rowControl(compact)));
    return tile;
}

// One tab group. The strip is the owner. It moves the selection to the tab that sends Select.
class TabStrip final : public juce::Component
{
public:
    TabStrip(const juce::String& id, bool compact, int disabledTab, int hoverTab)
    {
        const juce::StringArray labels { "General", "Modulation", "Effects" };

        for (int index = 0; index < labels.size(); ++index)
        {
            auto tab = std::make_unique<ui::TabButton>();
            ui::TabModel model;
            model.id = id + "." + labels[index].toLowerCase();
            model.label = labels[index];
            model.selected = index == 0;
            model.enabled = index != disabledTab;
            model.compact = compact;
            tab->setModel(model);
            tab->setEventCallback([this](const ui::ItemEvent& event) { select(event.id); });

            if (index == hoverTab)
                tab->getProperties().set(ui::property::visualState, "hover");

            addAndMakeVisible(*tab);
            tabs_.push_back(std::move(tab));
        }
    }

    int preferredHeight() const { return tabs_.front()->preferredHeight(); }

    void resized() override
    {
        auto area = getLocalBounds();
        for (const auto& tab : tabs_)
            tab->setBounds(area.removeFromLeft(tab->preferredWidth()));
    }

private:
    void select(const juce::String& id)
    {
        for (const auto& tab : tabs_)
        {
            auto model = tab->model();
            model.selected = model.id == id;
            tab->setModel(model);
        }
    }

    std::vector<std::unique_ptr<ui::TabButton>> tabs_;
};

std::unique_ptr<StateTile> tabTile()
{
    auto tile = std::make_unique<StateTile>("Tab button", workflowCellWidth);
    tile->addCell(wrap(CellState::Normal, std::make_unique<TabStrip>("workflow.tabs.normal", false, -1, -1)));
    tile->addCell(wrap(juce::String("Hover"), std::make_unique<TabStrip>("workflow.tabs.hover", false, -1, 1)));
    tile->addCell(wrap(CellState::Focus, std::make_unique<TabStrip>("workflow.tabs.focus", false, -1, -1)));
    tile->addCell(wrap(CellState::Disabled, std::make_unique<TabStrip>("workflow.tabs.disabled", false, 2, -1)));
    tile->addCell(wrap(CellState::Compact, std::make_unique<TabStrip>("workflow.tabs.compact", true, -1, -1)));
    return tile;
}
} // namespace

std::unique_ptr<GallerySection> makeWorkflowSection()
{
    auto section = std::make_unique<TileSection>("Workflow controls");

    ui::TextModel text;
    text.id = "workflow.text";
    text.label = "Preset name";
    text.text = "Synth Pad";
    text.placeholder = "Enter a name";
    text.detail = "Shows in the preset list.";
    section->addTile(textTile<ui::TextField>("Text field", text, "Enter a different name."));

    ui::TextModel search;
    search.id = "workflow.search";
    search.label = "Search presets";
    search.text = "pad";
    search.placeholder = "Search presets";
    search.detail = "4 presets found.";
    section->addTile(textTile<ui::SearchField>("Search field", search, "Enter a maximum of 64 characters."));

    section->addTile(tagTile());
    section->addTile(pathTile());
    section->addTile(fileTile());
    section->addTile(iconButtonTile());
    section->addTile(iconsTile());
    section->addTile(validationTile());
    section->addTile(rowTile());
    section->addTile(tabTile());
    return section;
}
} // namespace solstice::gallery
