#include "panels/GlobalSettings.h"

namespace solstice::ui
{
namespace
{
constexpr std::string_view sectionName { "Global" };
const juce::String engineGroup { "Engine" };
const juce::String advancedGroup { "Advanced" };

struct GroupRule
{
    juce::String title;
    juce::StringArray words;
};

// The first rule with a word in the label takes the control. Order matters: "Effect Routing Type" goes to Routing.
// Tempo and sync has no Global field in preset format 2.0.11. The group shows when #6 adds one.
const std::vector<GroupRule>& groupRules()
{
    static const std::vector<GroupRule> rules {
        { "Tuning", { "Octave", "Transpose", "Tune" } },
        { "Level", { "Level" } },
        { "Voice", { "Voice" } },
        { "Routing", { "Routing" } },
        { "Effects", { "Effect" } },
        { "Slide", { "Slide" } },
        { "Portamento", { "Portamento" } },
        { "Tempo and sync", { "Tempo", "Clock", "Sync" } },
    };
    return rules;
}

juce::String groupFor(const ControlSpec& spec)
{
    const auto label = specText(spec.label);

    for (const auto& rule : groupRules())
        for (const auto& word : rule.words)
            if (label.contains(word))
                return rule.title;

    return engineGroup;
}
} // namespace

GlobalSettings::GlobalSettings()
    : specs_(visibleControls(sectionName))
{
    setTitle(specText(sectionName));

    juce::StringArray titles;
    for (const auto& rule : groupRules())
        titles.add(rule.title);
    titles.add(engineGroup);

    std::vector<std::vector<const ControlSpec*>> groups(static_cast<std::size_t>(titles.size()));
    std::vector<const ControlSpec*> advancedSpecs;

    for (const auto* spec : specs_)
    {
        // Advanced specs skip the groups. They all go into the one advanced area under the tiles.
        if (spec->placement == ControlPlacement::Advanced)
            advancedSpecs.push_back(spec);
        else
            groups[static_cast<std::size_t>(titles.indexOf(groupFor(*spec)))].push_back(spec);
    }

    const auto forward = [this](const ControlEvent& event)
    {
        if (callback_)
            callback_({ SchemaPanelAction::Kind::Control, event, -1, false });
    };

    for (std::size_t index = 0; index < groups.size(); ++index)
    {
        // A group without controls gets no tile, so the panel shows no empty frame.
        if (groups[index].empty())
            continue;

        auto grid = std::make_unique<SchemaControlGrid>(groups[index], forward);
        auto* raw = grid.get();
        grids_.push_back(raw);
        groupTiles_.push_back(std::make_unique<PanelTile>(
            titles[static_cast<int>(index)], std::move(grid), [raw] { return raw->preferredWidth(); },
            [raw](int width) { return raw->heightForWidth(width); }));
        addAndMakeVisible(*groupTiles_.back());
    }

    advanced_ = std::make_unique<AdvancedArea>(advancedSpecs, forward,
                                               [this](bool open)
                                               {
                                                   resized();
                                                   if (callback_)
                                                       callback_({ SchemaPanelAction::Kind::ShowAdvanced, {}, -1, open });
                                               });
    addChildComponent(*advanced_);
    advanced_->setVisible(!advanced_->isEmpty());

    setModel({});
}

GlobalSettings::~GlobalSettings() = default;

void GlobalSettings::setModel(GlobalSettingsModel model)
{
    model_ = std::move(model);

    for (auto* grid : grids_)
        grid->setValues(model_.values, model_.enabled);
    advanced_->grid().setValues(model_.values, model_.enabled);
    advanced_->disclosure().setEnabled(model_.enabled);
}

void GlobalSettings::setActionCallback(SchemaPanelCallback callback)
{
    callback_ = std::move(callback);
}

juce::StringArray GlobalSettings::groupTitles() const
{
    juce::StringArray titles;
    for (const auto& tile : groupTiles_)
        titles.add(tile->getTitle());
    return titles;
}

juce::String GlobalSettings::groupOf(const juce::String& schemaId) const
{
    for (std::size_t index = 0; index < grids_.size(); ++index)
        if (grids_[index]->control(schemaId) != nullptr)
            return groupTiles_[index]->getTitle();

    return advanced_->grid().control(schemaId) != nullptr ? advancedGroup : juce::String();
}

juce::Component* GlobalSettings::control(const juce::String& schemaId) const
{
    for (auto* grid : grids_)
        if (auto* found = grid->control(schemaId))
            return found;

    return advanced_->grid().control(schemaId);
}

void GlobalSettings::setAdvancedOpen(bool open)
{
    advanced_->setOpen(open);
    resized();
}

std::vector<PanelTile*> GlobalSettings::tiles() const
{
    std::vector<PanelTile*> result;
    for (const auto& tile : groupTiles_)
        result.push_back(tile.get());
    return result;
}

int GlobalSettings::heightForWidth(int width) const
{
    const auto tilesHeight = layoutTileRows(tiles(), { 0, 0, width, 0 }, false);
    const auto advancedHeight = advanced_->heightForWidth(width);
    return tilesHeight + (advancedHeight > 0 ? tokens::space::gutter + advancedHeight : 0);
}

void GlobalSettings::resized()
{
    const auto tilesHeight = layoutTileRows(tiles(), getLocalBounds(), true);
    advanced_->setBounds(0, tilesHeight + tokens::space::gutter, getWidth(), advanced_->heightForWidth(getWidth()));
}
} // namespace solstice::ui
