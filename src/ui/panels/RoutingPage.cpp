#include "panels/RoutingPage.h"

#include "panels/ControlFactory.h"
#include "theme/SolsticeTheme.h"

#include <cmath>
#include <type_traits>
#include <variant>

namespace solstice::ui
{
namespace
{
namespace canvas = tokens::canvas;

// The instrument list of a Sampler or Granular header. Only a structural owner can store an instrument choice, so
// without structural edits the list stays empty and the header shows the stored instrument name.
struct InstrumentList
{
    juce::StringArray names;
    std::vector<bool> available;
    std::vector<ContentItem> items;
};

// The browser rows of the instruments or the wavetables, in list order. A row with no name takes the slot name.
ContentItem browserItem(ContentItem item, const juce::String& name)
{
    if (item.name.isEmpty())
        item.name = name;
    return item;
}

std::vector<ContentItem> wavetableItems(const SynthStructure& structure)
{
    std::vector<ContentItem> items;
    for (const auto& slot : structure.wavetableSlots)
        items.push_back(browserItem(slot.item, slot.name));
    return items;
}

InstrumentList instrumentContents(const SynthStructure& structure)
{
    InstrumentList list;
    if (!structure.structuralEdits)
        return list;
    for (const auto& slot : structure.instrumentSlots)
    {
        list.names.add(slot.name);
        list.available.push_back(slot.available);
        list.items.push_back(browserItem(slot.item, slot.name));
    }
    return list;
}

// A read-only page lists no instruments, so the row gets the state of the stored instrument on its own.
bool storedInstrumentAvailable(const SynthStructure& structure, std::size_t source)
{
    const auto stored = source < structure.sourceInstrument.size() ? structure.sourceInstrument[source] : -1;
    return stored < 0 || stored >= static_cast<int>(structure.instrumentSlots.size())
        || structure.instrumentSlots[static_cast<std::size_t>(stored)].available;
}

const juce::StringArray& sendLabels()
{
    static const juce::StringArray labels { "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" };
    return labels;
}

const juce::StringArray& outputLabels()
{
    static const juce::StringArray labels { "FX 1", "FX 2", "Dry" };
    return labels;
}

// The fields of a bottom group in cell order. "Input N" is the output of Filter N.
juce::String outputField(int group, int index)
{
    const auto prefix = group == 1 ? juce::String("Output") : "Input " + juce::String(group == 0 ? 1 : 2);
    return prefix + " to " + outputLabels()[index] + " Mixer Gain";
}

juce::String filterPower(int filter)
{
    return "Filter " + juce::String(filter) + " Enabled";
}

constexpr auto filterRouting { "Filter Routing Type" };

// The Equator2 manual: in Serial, Filter 1 feeds Filter 2, and all sends to Filter 2 are disabled. Equator2 also
// dims the FILTER 2 outputs in Serial.
juce::StringArray serialUnavailable(const ControlValues& values)
{
    const auto* spec = findControl(filterRouting);
    if (spec == nullptr || !fieldValue(values, *spec).present)
        return {};
    for (const auto& choice : spec->choices)
        if (specText(choice.label) == "Serial"
            && std::abs(controlValue(values, *spec) - specText(choice.raw).getDoubleValue()) < 0.5)
        {
            juce::StringArray ids;
            for (int source = 1; source <= 6; ++source)
                ids.add("Source " + juce::String(source) + " to Filter 2 Mixer Gain");
            ids.add("Ring Mod to Filter 2 Mixer Gain");
            for (int index = 0; index < 3; ++index)
                ids.add(outputField(2, index));
            return ids;
        }
    return {};
}

bool fieldOn(const ControlValues& values, const juce::String& id)
{
    const auto* spec = findControl(id.toStdString());
    return spec == nullptr || controlValue(values, *spec) >= (spec->minimum + spec->maximum) * 0.5;
}

// The same check as SourceCard: a present power field below its midpoint.
bool sourceOff(const ControlValues& values, int source)
{
    const auto* spec = findControl(("Source " + juce::String(source) + " Enabled").toStdString());
    return spec != nullptr && fieldValue(values, *spec).present
        && controlValue(values, *spec) < (spec->minimum + spec->maximum) * 0.5;
}

HelpNotice serialNotice()
{
    return { HelpNoticeKind::DisabledDependency,
             "In the Serial configuration, Filter 1 feeds Filter 2, so the sends to Filter 2 are off.",
             "Use the send to Filter 1. Filter 1 then feeds Filter 2." };
}

HelpNotice serialOutputNotice()
{
    return { HelpNoticeKind::DisabledDependency, "In the Serial configuration, the FILTER 2 outputs are off.",
             "Use the FILTER 1 outputs, or select another filter configuration." };
}

HelpNotice sourceOffNotice(int source)
{
    const auto name = "Source " + juce::String(source);
    return { HelpNoticeKind::DisabledDependency, name + " is off, so its sends pass no signal.",
             "Turn on the Power switch in the " + name + " row." };
}

HelpNotice filterOffNotice(int filter)
{
    const auto name = "Filter " + juce::String(filter);
    return { HelpNoticeKind::DisabledDependency, name + " is off, so its outputs pass no signal.",
             "Turn on " + name + " power." };
}

bool locked(const ControlValues& values, const juce::String& id)
{
    const auto* spec = findControl(id.toStdString());
    return spec != nullptr && fieldValue(values, *spec).presetLocked;
}

// Adds a reason that the page owns to the help of a generated control. The control keeps the notices of its field.
void addNotice(juce::Component* control, const HelpNotice& notice)
{
    const auto* current = control != nullptr ? controlModel(*control) : nullptr;
    if (current == nullptr || !current->help.has_value())
        return;
    auto model = *current;
    model.help->notices.push_back(notice);
    setControlModel(*control, std::move(model));
}

// The accessible description of a help model, in the same order as the value primitives.
juce::String describe(const HelpModel& help)
{
    juce::StringArray lines;
    for (const auto& notice : help.notices)
        lines.add((noticeName(notice.kind) + ". " + notice.reason + " " + notice.nextAction).trim());
    lines.add(help.summary);
    lines.add(help.detail);
    lines.add(domainText(help));
    lines.removeEmptyStrings();
    return lines.joinIntoString("\n");
}

juce::Rectangle<int> relative(tokens::canvas::Bounds bounds, tokens::canvas::Bounds origin)
{
    return canvasRectangle(bounds) - canvasRectangle(origin).getPosition();
}

// Equal columns over an area. The rounding gives the extra px to the later columns.
juce::Rectangle<int> column(juce::Rectangle<int> area, int index, int count)
{
    const auto left = area.getWidth() * index / count;
    const auto right = area.getWidth() * (index + 1) / count;
    return { area.getX() + left, area.getY(), right - left, area.getHeight() };
}

void paintPanel(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRoundedRectangle(area, tokens::size::tileRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::tileRadius,
                                  tokens::size::hairline);
}
} // namespace

// One panel of the bottom row. It draws its surface and its title. A filter group puts its power switch before the
// title. A dimmed group draws the title in the secondary ink.
class RoutingPage::Group final : public juce::Component
{
public:
    Group(juce::String title, int headerHeight) : title_(std::move(title)), headerHeight_(headerHeight)
    {
        setTitle(title_);
        setInterceptsMouseClicks(false, true);
    }

    void setPower(juce::Component* power) { power_ = power; }

    void setDimmed(bool dimmed)
    {
        if (dimmed_ == dimmed)
            return;
        dimmed_ = dimmed;
        repaint();
    }

    juce::Rectangle<int> header() const
    {
        return getLocalBounds().removeFromTop(headerHeight_).withTrimmedLeft(tokens::space::sm);
    }

    void resized() override
    {
        if (power_ != nullptr)
            power_->setBounds(header().removeFromLeft(tokens::size::switchWidth)
                                  .withSizeKeepingCentre(tokens::size::switchWidth, tokens::size::switchHeight));
    }

    void paint(juce::Graphics& graphics) override
    {
        paintPanel(graphics, getLocalBounds().toFloat());
        auto title = header();
        if (power_ != nullptr)
            title.removeFromLeft(tokens::size::switchWidth + tokens::space::sm);
        drawText(graphics, title_, title, tokens::type::sectionTitle,
                 colour(dimmed_ ? tokens::colour::secondaryInk : tokens::colour::primaryInk));
    }

private:
    juce::String title_;
    int headerHeight_;
    juce::Component* power_ { nullptr };
    bool dimmed_ { false };
};

// The center: the FILTER CONFIGURATION panel above the RING MOD panel.
class RoutingPage::Center final : public juce::Component
{
public:
    Center()
    {
        setTitle("Center");
        setInterceptsMouseClicks(false, true);
    }

    juce::Rectangle<int> configurationPanel() const
    {
        const auto bottom = relative(canvas::filterConfiguration, canvas::routingCenter).getBottom();
        return getLocalBounds().withBottom(bottom - tokens::editor::panelGap / 2);
    }

    juce::Rectangle<int> ringPanel() const
    {
        const auto top = relative(canvas::filterConfiguration, canvas::routingCenter).getBottom();
        return getLocalBounds().withTop(top + tokens::editor::panelGap / 2);
    }

    juce::Rectangle<int> ringTitle() const
    {
        const auto sends = relative(canvas::ringModSends, canvas::routingCenter);
        return ringPanel().withBottom(sends.getY()).withTrimmedLeft(tokens::space::sm);
    }

    void paint(juce::Graphics& graphics) override
    {
        paintPanel(graphics, configurationPanel().toFloat());
        paintPanel(graphics, ringPanel().toFloat());

        const auto configuration = relative(canvas::filterConfiguration, canvas::routingCenter);
        const auto title = configurationPanel().withBottom(configuration.getY()).withTrimmedLeft(tokens::space::sm);
        drawText(graphics, "FILTER CONFIGURATION", title, tokens::type::sectionTitle);
        drawText(graphics, "RING MOD", ringTitle(), tokens::type::sectionTitle);
    }
};

ConfigurationTile::ConfigurationTile(Diagram diagram, juce::String name, double raw)
    : juce::Button(name), diagram_(diagram), name_(std::move(name)), raw_(raw)
{
    setComponentID(juce::String(filterRouting) + " " + name_);
    setTitle(name_);
    setWantsKeyboardFocus(true);
    setClickingTogglesState(false);
}

void ConfigurationTile::setModel(ControlModel model)
{
    // JUCE sends no pointer events and no focus to a disabled component, so the tile stays enabled to give its help.
    model_ = std::move(model);
    setToggleState(selected(), juce::dontSendNotification);
    setControlFlags(*this, model_.readOnly, model_.invalid, model_.busy, model_.compact);
    const auto help = helpModel();
    setDescription(help.has_value() ? describe(*help) : juce::String());
    repaint();
}

bool ConfigurationTile::selected() const noexcept
{
    return std::abs(model_.value - raw_) < 0.5;
}

std::optional<HelpModel> ConfigurationTile::helpModel() const
{
    auto help = model_.help;
    if (!help.has_value())
        return help;
    if (!help->value.has_value() && model_.valueText.isNotEmpty())
        help->value = model_.valueText;
    auto line = "This tile shows the " + name_ + " configuration.";
    if (selected())
        line << " It is the stored configuration.";
    else if (model_.valueText.isNotEmpty())
        line << " The stored configuration is " << model_.valueText << ".";
    help->detail = help->detail.isEmpty() ? line : help->detail + "\n" + line;
    return help;
}

void ConfigurationTile::paintButton(juce::Graphics& graphics, bool, bool)
{
    const auto on = selected();
    const auto enabled = model_.enabled;
    const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(on ? tokens::colour::activeTrack : tokens::colour::controlWell));
    graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    graphics.setColour(colour(on ? tokens::colour::primaryInk : tokens::colour::hairline));
    graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

    const auto ink = colour(!enabled ? tokens::colour::disabledInk : on ? tokens::colour::primaryInk : tokens::colour::secondaryInk);
    auto content = getLocalBounds().reduced(tokens::space::sm);
    const auto& role = tokens::type::controlLabel;
    drawText(graphics, name_, content.removeFromBottom(role.lineHeight), role, ink, juce::Justification::centred);

    // The diagram uses fractions of its area, so it keeps its shape at each tile size.
    const auto box = content.toFloat();
    const auto at = [box](float x, float y) { return juce::Point<float>(box.getX() + x * box.getWidth(), box.getY() + y * box.getHeight()); };
    const auto& pillRole = tokens::type::caption;
    const auto boxWidth = std::ceil(textWidth("FILTER 1", pillRole)) + static_cast<float>(tokens::space::sm * 2);
    const auto boxHeight = static_cast<float>(pillRole.lineHeight + tokens::space::xs);
    const auto arrow = static_cast<float>(tokens::space::xs);
    graphics.setColour(ink);

    const auto line = [&](juce::Point<float> from, juce::Point<float> to, bool head)
    {
        graphics.drawLine({ from, to }, tokens::size::hairline);
        if (!head)
            return;
        const auto angle = std::atan2(to.y - from.y, to.x - from.x);
        juce::Path tip;
        tip.addTriangle(to, to - juce::Point<float>(std::cos(angle - 0.5f), std::sin(angle - 0.5f)) * arrow,
                        to - juce::Point<float>(std::cos(angle + 0.5f), std::sin(angle + 0.5f)) * arrow);
        graphics.fillPath(tip);
    };
    // Draws a FILTER pill at a centre point and returns its left and right edge points. As in Equator2, the stored
    // configuration fills its pills and the other tiles show outlines.
    const auto filter = [&](juce::Point<float> centre, const juce::String& label)
    {
        const auto frame = juce::Rectangle<float>(boxWidth, boxHeight).withCentre(centre);
        const auto radius = boxHeight * 0.5f;
        if (on)
        {
            graphics.setColour(colour(enabled ? tokens::colour::primaryInk : tokens::colour::disabledInk));
            graphics.fillRoundedRectangle(frame, radius);
        }
        else
        {
            graphics.setColour(ink);
            graphics.drawRoundedRectangle(frame, radius, tokens::size::hairline);
        }
        drawText(graphics, label, frame.toNearestInt(), pillRole, on ? colour(tokens::colour::window) : ink,
                 juce::Justification::centred);
        graphics.setColour(ink);
        return std::pair { frame.getCentre().withX(frame.getX()), frame.getCentre().withX(frame.getRight()) };
    };

    // Each diagram puts FILTER 1 above FILTER 2, as in Equator2.
    switch (diagram_)
    {
        case Diagram::Serial:
        {
            const auto [in1, out1] = filter(at(0.5f, 0.3f), "FILTER 1");
            const auto [in2, out2] = filter(at(0.5f, 0.7f), "FILTER 2");
            line(at(0.0f, 0.3f), in1, true);
            line(out1, at(0.9f, 0.3f), false);
            line(at(0.9f, 0.3f), at(0.9f, 0.5f), false);
            line(at(0.9f, 0.5f), at(0.1f, 0.5f), false);
            line(at(0.1f, 0.5f), at(0.1f, 0.7f), false);
            line(at(0.1f, 0.7f), in2, true);
            line(out2, at(1.0f, 0.7f), true);
            break;
        }
        case Diagram::Parallel:
        {
            const auto [in1, out1] = filter(at(0.5f, 0.3f), "FILTER 1");
            const auto [in2, out2] = filter(at(0.5f, 0.7f), "FILTER 2");
            line(at(0.0f, 0.5f), at(0.15f, 0.5f), false);
            line(at(0.15f, 0.3f), at(0.15f, 0.7f), false);
            line(at(0.15f, 0.3f), in1, true);
            line(at(0.15f, 0.7f), in2, true);
            line(out1, at(0.85f, 0.3f), false);
            line(out2, at(0.85f, 0.7f), false);
            line(at(0.85f, 0.3f), at(0.85f, 0.7f), false);
            line(at(0.85f, 0.5f), at(1.0f, 0.5f), true);
            break;
        }
        case Diagram::Summed:
        {
            const auto [in1, out1] = filter(at(0.38f, 0.3f), "FILTER 1");
            const auto [in2, out2] = filter(at(0.38f, 0.7f), "FILTER 2");
            line(at(0.0f, 0.3f), in1, true);
            line(at(0.0f, 0.7f), in2, true);
            const auto sum = at(0.78f, 0.5f);
            const auto radius = boxHeight * 0.4f;
            graphics.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(sum), tokens::size::hairline);
            line(sum.translated(-radius * 0.6f, 0.0f), sum.translated(radius * 0.6f, 0.0f), false);
            line(sum.translated(0.0f, -radius * 0.6f), sum.translated(0.0f, radius * 0.6f), false);
            line(out1, sum.translated(-radius * 0.7f, -radius * 0.7f), true);
            line(out2, sum.translated(-radius * 0.7f, radius * 0.7f), true);
            line(sum.translated(radius, 0.0f), at(1.0f, 0.5f), true);
            break;
        }
        case Diagram::Mixed:
        {
            const auto [in1, out1] = filter(at(0.38f, 0.3f), "FILTER 1");
            const auto [in2, out2] = filter(at(0.38f, 0.7f), "FILTER 2");
            line(at(0.0f, 0.3f), in1, true);
            line(at(0.0f, 0.7f), in2, true);
            line(out1, at(1.0f, 0.7f), true);
            line(out2, at(1.0f, 0.3f), true);
            break;
        }
    }
}

RoutingPage::RoutingPage()
    : center_(std::make_unique<Center>()),
      powerFields_([this](const ControlEvent& event) { send(event); }),
      ringFields_([this](const ControlEvent& event) { send(event); })
{
    setTitle("Routing");

    // Sources 1 to 3 are in the left stack and 4 to 6 in the right stack, as on SYNTH.
    stacks_[0].setTitle("Sources 1-3");
    stacks_[1].setTitle("Sources 4-6");
    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        auto& row = sources_[index];
        row = std::make_unique<SourceCard>(static_cast<int>(index) + 1, SourceCard::Style::Routing);
        row->setActionCallback([this](const SourceCardAction& action)
        {
            if (const auto* event = std::get_if<ControlEvent>(&action))
                send(*event);
            else if (const auto* content = std::get_if<ContentEvent>(&action); content != nullptr && model_.enabled)
            {
                if (contentCallback_)
                    contentCallback_(*content);
                updateSources();
            }
            else if (browserCallback_ && model_.enabled)
                std::visit([this](const auto& request)
                           {
                               using Request = std::decay_t<decltype(request)>;
                               if constexpr (std::is_same_v<Request, ContentRefresh> || std::is_same_v<Request, ContentImport>
                                             || std::is_same_v<Request, ContentReveal>)
                                   browserCallback_(request);
                           },
                           action);
        });
        stacks_[index < 3 ? 0 : 1].addAndMakeVisible(*row);
    }
    for (auto& stack : stacks_)
        addAndMakeVisible(stack);

    // FILTER CONFIGURATION: one tile for each stored choice, in field order.
    configuration_.setTitle("Filter configuration");
    configuration_.setInterceptsMouseClicks(false, true);
    if (const auto* spec = findControl(filterRouting))
    {
        constexpr std::array diagrams { ConfigurationTile::Diagram::Serial, ConfigurationTile::Diagram::Parallel,
                                        ConfigurationTile::Diagram::Summed, ConfigurationTile::Diagram::Mixed };
        for (std::size_t index = 0; index < tiles_.size() && index < spec->choices.size(); ++index)
        {
            const auto& choice = spec->choices[index];
            auto& tile = tiles_[index];
            tile = std::make_unique<ConfigurationTile>(diagrams[index], specText(choice.label).toUpperCase(),
                                                       specText(choice.raw).getDoubleValue());
            tile->onClick = [this, index]
            {
                const auto& selected = *tiles_[index];
                const auto& model = selected.model();
                if (model.enabled && !model.readOnly && !model.invalid && !model.busy)
                    send({ model.id, ControlGesture::Commit, selected.raw() });
            };
            configuration_.addAndMakeVisible(*tile);
        }
    }
    center_->addAndMakeVisible(configuration_);

    // RING MOD: five sends in equal columns. Equator2 shows no Ring Mod power switch.
    ringMod_.setTitle("Ring mod");
    ringMod_.setInterceptsMouseClicks(false, true);
    for (int index = 0; index < static_cast<int>(ringCells_.size()); ++index)
    {
        auto& cell = ringCells_[static_cast<std::size_t>(index)];
        cell.setRole(index < 2 ? SendCell::Role::FilterSend : SendCell::Role::OutputSend);
        ringMod_.addAndMakeVisible(cell);
        ringFields_.knob(cell, "Ring Mod to " + sendLabels()[index] + " Mixer Gain", sendLabels()[index]);
    }
    center_->addAndMakeVisible(ringMod_);
    addAndMakeVisible(*center_);

    // The bottom row: the FILTER 1 output, OUTPUTS (VCAS), and the FILTER 2 output.
    const std::array<juce::String, 3> titles { "FILTER 1", "OUTPUTS (VCAS)", "FILTER 2" };
    const std::array<int, 3> headers { canvas::filterOutputCell.y - canvas::filter1Output.y,
                                       canvas::vcaOutputCell.y - canvas::vcaOutputs.y,
                                       canvas::filterOutputCell.y - canvas::filter1Output.y };
    for (int group = 0; group < 3; ++group)
    {
        auto& panel = outputs_[static_cast<std::size_t>(group)];
        panel = std::make_unique<Group>(titles[static_cast<std::size_t>(group)], headers[static_cast<std::size_t>(group)]);
        // The power switch is the first control of a filter group, so it comes first in the reading order.
        if (group != 1)
            panel->setPower(powerFields_.toggle(*panel, filterPower(group == 0 ? 1 : 2),
                                                "Filter " + juce::String(group == 0 ? 1 : 2) + " power"));

        auto& fields = outputFields_[static_cast<std::size_t>(group)];
        fields = std::make_unique<FieldControls>([this](const ControlEvent& event) { send(event); });
        for (int index = 0; index < 3; ++index)
        {
            auto& cell = outputCell(group, index);
            panel->addAndMakeVisible(cell);
            fields->knob(cell, outputField(group, index), outputLabels()[index]);
        }
        addAndMakeVisible(*panel);
    }

    model_.structure = synthStructureFixture();
    updatePanels();
    updateSources();
}

RoutingPage::~RoutingPage() = default;

juce::Component& RoutingPage::center() noexcept
{
    return *center_;
}

juce::Component& RoutingPage::output(int group) noexcept
{
    return *outputs_[static_cast<std::size_t>(group)];
}

SendCell& RoutingPage::outputCell(int group, int index) noexcept
{
    return outputCells_[static_cast<std::size_t>(group * 3 + index)];
}

juce::Component* RoutingPage::control(const juce::String& schemaId) const
{
    if (auto* found = powerFields_.placed(schemaId))
        return found;
    if (auto* found = ringFields_.placed(schemaId))
        return found;
    for (const auto& fields : outputFields_)
        if (auto* found = fields->placed(schemaId))
            return found;
    return nullptr;
}

void RoutingPage::setModel(RoutingPageModel model)
{
    model_ = std::move(model);
    updatePanels();
    updateSources();
}

void RoutingPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

void RoutingPage::setContentCallback(ContentCallback callback)
{
    contentCallback_ = std::move(callback);
}

void RoutingPage::setContentBrowserCallback(std::function<void(const ContentBrowserAction&)> callback)
{
    browserCallback_ = std::move(callback);
}

void RoutingPage::setContentLookup(ContentLookup lookup)
{
    contentLookup_ = std::move(lookup);
    updateSources();
}

void RoutingPage::setSelectedSource(std::optional<int> source)
{
    if (source && (*source < 0 || *source >= static_cast<int>(sources_.size())))
        source.reset();
    if (source == selected_)
        return;

    selected_ = source;
    updateSources();
}

void RoutingPage::send(const ControlEvent& event)
{
    if (callback_ && model_.enabled && !serialUnavailable(model_.values).contains(event.id))
        callback_(event);
}

int RoutingPage::contentIndex(int source) const
{
    if (contentLookup_)
        return contentLookup_(source);

    // Without SYNTH, a Sampler or Granular header shows its stored instrument.
    if (playsInstrument(sourceKind(model_.values, source + 1)))
    {
        const auto& stored = model_.structure.sourceInstrument;
        const auto index = static_cast<std::size_t>(source) < stored.size() ? stored[static_cast<std::size_t>(source)] : -1;
        return index >= 0 && index < static_cast<int>(model_.structure.instrumentSlots.size()) ? index : -1;
    }

    // Without SYNTH, a Wavetable header shows the stored wavetable by its index, or by its stored name, or the first one.
    const auto& slots = model_.structure.wavetableSlots;
    if (sourceKind(model_.values, source + 1) != SourceKind::Wavetable || slots.empty())
        return -1;
    const auto& stored = model_.structure.sourceWavetable;
    if (static_cast<std::size_t>(source) < stored.size())
        if (const auto index = stored[static_cast<std::size_t>(source)]; index >= 0 && index < static_cast<int>(slots.size()))
            return index;
    const auto& names = model_.structure.sourceContent;
    if (static_cast<std::size_t>(source) < names.size())
        for (std::size_t index = 0; index < slots.size(); ++index)
            if (slots[index].name == names[static_cast<std::size_t>(source)])
                return static_cast<int>(index);
    return 0;
}

void RoutingPage::updateSources()
{
    const auto& structure = model_.structure;
    juce::StringArray contents;
    for (const auto& slot : structure.wavetableSlots)
        contents.add(slot.name);
    const auto instruments = instrumentContents(structure);
    const auto wavetables = wavetableItems(structure);

    // A send shows the modulation ring when a connection names its schema ID as the destination.
    juce::StringArray modulated;
    const auto& modulation = structure.modulation;
    for (const auto& connection : modulation.connections)
        if (connection.destination >= 0 && connection.destination < modulation.destinations.size())
            modulated.addIfNotAlreadyThere(modulation.destinations[connection.destination]);

    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        SourceCardModel card;
        card.values = model_.values;
        card.enabled = model_.enabled;
        card.selected = selected_ == static_cast<int>(index);
        const auto instrument = playsInstrument(sourceKind(model_.values, static_cast<int>(index) + 1));
        card.contents = instrument ? instruments.names : contents;
        card.contentItems = instrument ? instruments.items : wavetables;
        card.userFolder = instrument ? structure.userInstrumentFolder : structure.userWavetableFolder;
        if (instrument)
        {
            card.contentAvailable = instruments.available;
            card.storedContentAvailable = storedInstrumentAvailable(structure, index);
        }
        card.content = contentIndex(static_cast<int>(index));
        if (index < structure.sourceContent.size())
            card.contentName = structure.sourceContent[index];
        card.modulated = modulated;
        card.unavailable = serialUnavailable(model_.values);
        sources_[index]->setModel(std::move(card));

        const auto source = static_cast<int>(index) + 1;
        const auto off = sourceOff(model_.values, source);
        const auto serial = serialUnavailable(model_.values);
        for (const auto& id : sourceSendFields(source))
        {
            // A page or a preset that accepts no edits gets only the owner notices.
            if (!model_.enabled || locked(model_.values, id))
                continue;
            if (off)
                addNotice(sources_[index]->control(id), sourceOffNotice(source));
            if (serial.contains(id))
                addNotice(sources_[index]->control(id), serialNotice());
        }
    }

    const auto mark = [&modulated](SendCell& cell)
    {
        if (const auto* knob = cell.knob())
            cell.setModulated(modulated.contains(knob->model().id));
    };
    for (auto& cell : ringCells_)
        mark(cell);
    for (auto& cell : outputCells_)
        mark(cell);
}

void RoutingPage::updatePanels()
{
    const auto& values = model_.values;
    const auto enabled = model_.enabled;

    if (const auto* spec = findControl(filterRouting))
    {
        auto model = makeControlModel(*spec, fieldValue(values, *spec));
        model.label = "Filter configuration";
        model.enabled = model.enabled && enabled;
        for (auto& tile : tiles_)
            if (tile != nullptr)
                tile->setModel(model);
    }

    powerFields_.setValues(values, enabled);
    const auto serial = serialUnavailable(values);
    ringFields_.setValues(values, enabled, serial);
    // A page or a preset that accepts no edits gets only the owner notices.
    const auto pageNotice = [&values, enabled](const juce::String& id) { return enabled && !locked(values, id); };
    for (const auto& id : serial)
        if (pageNotice(id))
            addNotice(ringFields_.placed(id), serialNotice());
    for (int group = 0; group < 3; ++group)
    {
        // A filter that is off passes no signal, so its outputs show the disabled state.
        const auto filter = group == 0 ? 1 : 2;
        const auto on = group == 1 || fieldOn(values, filterPower(filter));
        const auto unused = serial.contains(outputField(group, 0));
        auto& fields = *outputFields_[static_cast<std::size_t>(group)];
        fields.setValues(values, enabled && on, serial);
        outputs_[static_cast<std::size_t>(group)]->setDimmed(!enabled || !on || unused);
        for (int index = 0; index < 3; ++index)
        {
            const auto id = outputField(group, index);
            if (!pageNotice(id))
                continue;
            if (!on)
                addNotice(fields.placed(id), filterOffNotice(filter));
            if (unused)
                addNotice(fields.placed(id), serialOutputNotice());
        }
    }
}

void RoutingPage::parentHierarchyChanged()
{
    // SYNTH can choose another wavetable while this page is hidden.
    if (getParentComponent() != nullptr)
        updateSources();
}

void RoutingPage::resized()
{
    // The page is the top panel. Its origin is the top-left corner of the top panel on the canvas.
    const auto place = [](juce::Component& component, tokens::canvas::Bounds bounds)
    {
        component.setBounds(relative(bounds, canvas::topPanel));
    };

    place(stacks_[0], canvas::leftSources);
    place(stacks_[1], canvas::rightSources);
    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        const auto row = static_cast<int>(index % 3);
        sources_[index]->setBounds(0, row * (canvas::sourceRowHeight + tokens::editor::sourceRowGap),
                                   canvas::sourceRowWidth, canvas::sourceRowHeight);
    }

    place(*center_, canvas::routingCenter);
    configuration_.setBounds(relative(canvas::filterConfiguration, canvas::routingCenter));
    for (std::size_t index = 0; index < tiles_.size(); ++index)
        if (tiles_[index] != nullptr)
            tiles_[index]->setBounds(relative(canvas::configurationTiles[index], canvas::filterConfiguration));
    ringMod_.setBounds(relative(canvas::ringModSends, canvas::routingCenter));
    for (int index = 0; index < static_cast<int>(ringCells_.size()); ++index)
        ringCells_[static_cast<std::size_t>(index)].setBounds(
            column(ringMod_.getLocalBounds(), index, static_cast<int>(ringCells_.size())));

    place(*outputs_[0], canvas::filter1Output);
    place(*outputs_[1], canvas::vcaOutputs);
    place(*outputs_[2], canvas::filter2Output);

    // A filter output spreads its cells with the same inset at each end.
    const auto filterCell = relative(canvas::filterOutputCell, canvas::filter1Output);
    for (const auto group : { 0, 2 })
    {
        const auto width = output(group).getWidth();
        const auto inset = filterCell.getX();
        const auto step = (width - inset * 2 - filterCell.getWidth()) / 2;
        for (int index = 0; index < 3; ++index)
            outputCell(group, index).setBounds(filterCell.withX(inset + step * index));
    }

    // OUTPUTS (VCAS) shares its width in three cells. The inset of the first cell is also the gap between cells.
    const auto vcaCell = relative(canvas::vcaOutputCell, canvas::vcaOutputs);
    const auto gap = vcaCell.getX();
    const auto span = output(1).getWidth() - gap;
    for (int index = 0; index < 3; ++index)
    {
        const auto left = gap + span * index / 3;
        const auto right = gap + span * (index + 1) / 3 - gap;
        outputCell(1, index).setBounds(left, vcaCell.getY(), right - left, vcaCell.getHeight());
    }
}
} // namespace solstice::ui
