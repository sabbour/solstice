#include "panels/SchemaControls.h"

#include "panels/ControlFactory.h"
#include "schema/ControlValue.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace solstice::ui
{
namespace
{
const juce::String showAdvancedText { "Show advanced controls" };
const juce::String hideAdvancedText { "Hide advanced controls" };

int textSpan(const juce::String& text, const tokens::TypeRole& role)
{
    return static_cast<int>(std::ceil(textWidth(text, role))) + tokens::space::sm;
}

// Rows of one kind keep the same height and column width, so a group reads as one aligned strip.
constexpr ControlKind kindOrder[] { ControlKind::Toggle, ControlKind::Stepper, ControlKind::Knob };
} // namespace

double controlValue(const ControlValues& values, const ControlSpec& spec)
{
    const auto found = values.find(specText(spec.schemaId));
    return found != values.end() ? found->second.raw : spec.fixtureValue;
}

FieldValue fieldValue(const ControlValues& values, const ControlSpec& spec)
{
    const auto found = values.find(specText(spec.schemaId));
    return found != values.end() ? found->second : FieldValue { spec.fixtureValue };
}

ControlValues documentControlValues(const solstice::preset::PresetDocument& document)
{
    std::map<std::string_view, const solstice::preset::ParameterRecord*> parameters;
    for (const auto& parameter : document.parameters())
        parameters.emplace(parameter.id, &parameter);

    // Equator 1 has six fixed sources with other field names. The engine translation gives each source its fixed
    // type and reads its power from "<prefix>Enabled" with off as the default. The editor shows the same values.
    const auto legacy = solstice::preset::isEquator1Version(document.version().value);
    const auto legacyToken = [&](std::string_view id) -> std::optional<std::string>
    {
        for (int source = 1; legacy && source <= 6; ++source)
        {
            const auto name = "Source " + std::to_string(source) + " ";
            if (id == name + "Type")
                return std::to_string(static_cast<int>(*solstice::preset::equator1SourceType(source)));
            if (id == name + "Enabled")
            {
                const auto power = std::string(*solstice::preset::equator1SourcePrefix(source)) + "Enabled";
                const auto stored = parameters.find(power);
                return stored != parameters.end() ? std::string(stored->second->value.value) : std::string("0");
            }
        }
        return std::nullopt;
    };

    ControlValues values;
    const auto add = [&](const ControlSpec& spec)
    {
        FieldValue field;
        const auto found = parameters.find(spec.schemaId);

        if (const auto token = legacyToken(spec.schemaId))
        {
            field.token = specText(*token);
            field.raw = field.token.getDoubleValue();
        }
        else if (found == parameters.end())
        {
            field.present = false;
            // A control drag of a missing field starts at the default.
            field.raw = spec.fixtureValue;
        }
        else
        {
            field.token = specText(found->second->value.value);
            // juce::String reads the decimal without the C locale, so the token "0.5" always gives 0.5.
            field.raw = field.token.getDoubleValue();
        }
        field.dependenciesHold = dependenciesHold(document, spec);

        values.emplace(specText(spec.schemaId), std::move(field));
    };
    for (const auto& spec : controlCatalog())
        add(spec);

    // Each source also gets the per-source fields of its stored type, which the catalog lists for one source only.
    constexpr std::string_view typeNames[] { "", "Sampler", "Noise", "Granular" };
    for (int source = 1; source <= 6; ++source)
    {
        const auto id = "Source " + std::to_string(source) + " Type";
        const auto type = parameters.find(id);
        const auto fixed = legacyToken(id);
        const auto index = fixed ? specText(*fixed).getIntValue()
            : type != parameters.end() ? specText(type->second->value.value).getIntValue() : 0;
        if (index >= 1 && index <= 3)
            for (const auto* spec : sourceTypeControls(source, typeNames[index]))
                add(*spec);
        for (const auto* suffix : {"Wavetable Position", "Wavetable Symmetry"})
            if (const auto* spec = findSourceControl(
                    "Source " + std::to_string(source) + " " + suffix))
                add(*spec);
    }

    return values;
}

juce::String specText(std::string_view text)
{
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

std::vector<const ControlSpec*> visibleControls(std::string_view section)
{
    auto specs = controlsInSection(section);
    specs.erase(std::remove_if(specs.begin(), specs.end(),
                               [](const ControlSpec* spec)
                               {
                                   return spec->placement == ControlPlacement::Hidden
                                       || spec->editability == Editability::OutOfScope;
                               }),
                specs.end());
    return specs;
}

std::vector<std::string_view> numberedSections(std::string_view prefix)
{
    std::vector<std::string_view> sections;

    for (const auto& spec : controlCatalog())
    {
        const auto section = spec.section;

        if (section.size() <= prefix.size() || section.substr(0, prefix.size()) != prefix)
            continue;

        // Only a number after the prefix marks a numbered section. A named section with the same prefix stays out.
        const auto suffix = section.substr(prefix.size());
        if (!std::all_of(suffix.begin(), suffix.end(), [](char c) { return c >= '0' && c <= '9'; }))
            continue;

        if (std::find(sections.begin(), sections.end(), section) == sections.end())
            sections.push_back(section);
    }

    return sections;
}

SchemaControlGrid::SchemaControlGrid(std::vector<const ControlSpec*> specs, ControlEventCallback callback,
                                     ControlLabel label)
    : specs_(std::move(specs))
{
    for (const auto* spec : specs_)
    {
        Entry entry { spec, label ? label(*spec) : specText(spec->label), nullptr, spec->fixtureValue };
        auto model = makeControlModel(*spec, spec->fixtureValue);
        model.label = entry.label;
        entry.control = makeControl(*spec, std::move(model), callback);
        addAndMakeVisible(*entry.control);
        byId_[specText(spec->schemaId)] = entry.control.get();
        entries_.push_back(std::move(entry));
    }
}

SchemaControlGrid::~SchemaControlGrid() = default;

void SchemaControlGrid::setValues(const ControlValues& values, bool enabled)
{
    for (auto& entry : entries_)
    {
        const auto field = fieldValue(values, *entry.spec);
        entry.value = field.raw;
        auto model = makeControlModel(*entry.spec, field);
        model.label = entry.label;
        model.enabled = model.enabled && enabled;
        setControlModel(*entry.control, std::move(model));
        // The editor offers no control for a field that the preset does not have and that an edit cannot add.
        entry.control->setVisible(field.present || field.settable);
    }

    resized();
    repaint();
}

juce::Component* SchemaControlGrid::control(const juce::String& schemaId) const
{
    const auto found = byId_.find(schemaId);
    return found != byId_.end() ? found->second : nullptr;
}

bool SchemaControlGrid::isModified() const
{
    return std::any_of(entries_.begin(), entries_.end(),
                       [](const Entry& entry)
                       { return entry.control->isVisible() && entry.value != entry.spec->fixtureValue; });
}

int SchemaControlGrid::cellWidth(const Entry& entry) const
{
    switch (entry.spec->kind)
    {
        case ControlKind::Toggle:
            return tokens::size::switchWidth + tokens::space::sm + textSpan(entry.label, tokens::type::controlLabel);
        case ControlKind::Stepper:
        {
            // The extra control height widens the value well between the two buttons, so three digits fit.
            auto width = juce::jmax(tokens::size::controlColumn + tokens::size::controlHeight,
                                    textSpan(entry.label, tokens::type::controlLabel));
            // A selector fits its longest choice and the arrow of the box.
            for (const auto& choice : entry.spec->choices)
                width = juce::jmax(width, textSpan(specText(choice.label), tokens::type::controlValue)
                                              + tokens::size::controlHeight + tokens::space::sm);
            return width;
        }
        case ControlKind::Knob:
            break;
    }

    // A knob line shows the label or the value, so the column fits the label and the raw fixture text.
    return juce::jmax(tokens::size::knobDiameter + tokens::space::lg,
                      textSpan(entry.label, tokens::type::controlLabel),
                      textSpan(specText(entry.spec->fixtureText), tokens::type::controlValue));
}

int SchemaControlGrid::preferredWidth() const
{
    auto widest = 0;

    for (const auto kind : kindOrder)
    {
        auto count = 0;
        auto column = 0;
        for (const auto& entry : entries_)
            if (entry.spec->kind == kind && entry.control->isVisible())
            {
                ++count;
                column = juce::jmax(column, cellWidth(entry));
            }

        if (count > 0)
            widest = juce::jmax(widest, count * column + (count - 1) * tokens::space::gutter);
    }

    return widest;
}

int SchemaControlGrid::heightForWidth(int width) const
{
    return layout(width, false);
}

void SchemaControlGrid::resized()
{
    layout(getWidth(), true);
}

int SchemaControlGrid::layout(int width, bool apply) const
{
    auto top = 0;

    for (const auto kind : kindOrder)
    {
        std::vector<const Entry*> run;
        auto column = 0;
        for (const auto& entry : entries_)
            if (entry.spec->kind == kind && entry.control->isVisible())
            {
                run.push_back(&entry);
                column = juce::jmax(column, cellWidth(entry));
            }

        if (run.empty())
            continue;

        // Each kind starts a new row. A narrow width gives fewer columns, never a clipped control.
        column = juce::jmin(column, juce::jmax(1, width));
        const auto columns = juce::jlimit(1, static_cast<int>(run.size()),
                                          (width + tokens::space::gutter) / (column + tokens::space::gutter));

        for (std::size_t first = 0; first < run.size(); first += static_cast<std::size_t>(columns))
        {
            const auto last = juce::jmin(run.size(), first + static_cast<std::size_t>(columns));
            auto rowHeight = 0;
            for (auto index = first; index < last; ++index)
                rowHeight = juce::jmax(rowHeight, controlPreferredHeight(*run[index]->control));

            if (top > 0)
                top += tokens::space::md;

            if (apply)
                for (auto index = first; index < last; ++index)
                {
                    const auto x = static_cast<int>(index - first) * (column + tokens::space::gutter);
                    run[index]->control->setBounds(x, top, column, controlPreferredHeight(*run[index]->control));
                }

            top += rowHeight;
        }
    }

    return top;
}

void SchemaControlGrid::paintOverChildren(juce::Graphics& graphics)
{
    const auto radius = tokens::size::statusDot * 0.5f;

    // The dot marks an unsaved change. The value text alone does not show that a value left its fixture.
    for (const auto& entry : entries_)
        if (entry.control->isVisible() && entry.value != entry.spec->fixtureValue)
        {
            const auto bounds = entry.control->getBounds().toFloat();
            drawStatusDot(graphics, { bounds.getRight() - radius, bounds.getY() + radius }, StatusTone::Warning);
        }
}

AdvancedArea::AdvancedArea(std::vector<const ControlSpec*> specs,
                           ControlEventCallback callback,
                           std::function<void(bool open)> toggled,
                           ControlLabel label)
    : grid_(std::move(specs), std::move(callback), std::move(label)),
      button_(showAdvancedText, ActionButton::Variant::Secondary),
      toggled_(std::move(toggled))
{
    button_.setCompact(true);
    button_.onClick = [this]
    {
        setOpen(!open_);
        if (toggled_)
            toggled_(open_);
    };

    addChildComponent(grid_);
    addAndMakeVisible(button_);
    button_.setVisible(!isEmpty());
    updateButton();
}

void AdvancedArea::setOpen(bool open)
{
    open_ = open && !isEmpty();
    grid_.setVisible(open_);
    updateButton();
    resized();
}

void AdvancedArea::updateButton()
{
    button_.setButtonText(open_ ? hideAdvancedText : showAdvancedText);
    button_.setTitle(button_.getButtonText());
}

int AdvancedArea::heightForWidth(int width) const
{
    if (isEmpty())
        return 0;

    const auto gridHeight = open_ ? tokens::space::md + grid_.heightForWidth(width) : 0;
    return button_.preferredHeight() + gridHeight;
}

void AdvancedArea::resized()
{
    auto area = getLocalBounds();
    button_.setBounds(area.removeFromTop(button_.preferredHeight()).withWidth(button_.preferredWidth(tokens::space::md)));
    area.removeFromTop(tokens::space::md);
    grid_.setBounds(area.withHeight(grid_.heightForWidth(area.getWidth())));
}

PanelTile::PanelTile(juce::String title,
                     std::unique_ptr<juce::Component> body,
                     std::function<int()> preferredWidth,
                     std::function<int(int)> heightForWidth)
    : SectionTile(std::move(title)),
      body_(std::move(body)),
      preferredWidth_(std::move(preferredWidth)),
      heightForWidth_(std::move(heightForWidth))
{
    addAndMakeVisible(*body_);
}

int PanelTile::preferredWidth() const
{
    return preferredWidth_() + tokens::space::tilePaddingX * 2;
}

int PanelTile::heightForWidth(int width) const
{
    return heightForContent(heightForWidth_(width - tokens::space::tilePaddingX * 2));
}

void PanelTile::resized()
{
    body_->setBounds(contentBounds());
}

int layoutTileRows(const std::vector<PanelTile*>& tiles, juce::Rectangle<int> area, bool apply)
{
    std::vector<PanelTile*> visible;
    std::copy_if(tiles.begin(), tiles.end(), std::back_inserter(visible),
                 [](const PanelTile* tile) { return tile->isVisible(); });

    auto top = area.getY();
    std::size_t first = 0;

    while (first < visible.size())
    {
        // Greedy rows keep the tile order, so the reading order stays the catalog order.
        auto last = first + 1;
        auto used = juce::jmin(area.getWidth(), visible[first]->preferredWidth());
        while (last < visible.size() && used + tokens::space::gutter + visible[last]->preferredWidth() <= area.getWidth())
            used += tokens::space::gutter + visible[last++]->preferredWidth();

        // The extra width goes to each tile in proportion to its preferred width.
        const auto gaps = static_cast<int>(last - first - 1) * tokens::space::gutter;
        auto preferred = 0;
        for (auto index = first; index < last; ++index)
            preferred += visible[index]->preferredWidth();

        std::vector<int> widths;
        auto assigned = 0;
        for (auto index = first; index < last; ++index)
        {
            const auto share = index + 1 == last
                                 ? area.getWidth() - gaps - assigned
                                 : (area.getWidth() - gaps) * visible[index]->preferredWidth() / juce::jmax(1, preferred);
            widths.push_back(share);
            assigned += share;
        }

        auto rowHeight = 0;
        for (auto index = first; index < last; ++index)
            rowHeight = juce::jmax(rowHeight, visible[index]->heightForWidth(widths[index - first]));

        if (apply)
        {
            auto x = area.getX();
            for (auto index = first; index < last; ++index)
            {
                visible[index]->setBounds(x, top, widths[index - first], rowHeight);
                x += widths[index - first] + tokens::space::gutter;
            }
        }

        top += rowHeight + tokens::space::gutter;
        first = last;
    }

    return visible.empty() ? 0 : top - tokens::space::gutter - area.getY();
}
} // namespace solstice::ui
