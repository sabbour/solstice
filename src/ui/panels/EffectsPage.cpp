#include "panels/EffectsPage.h"

#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/Icons.h"
#include "components/Knob.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"
#include "schema/ControlValue.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace solstice::ui
{
namespace
{
using tokens::canvas::Bounds;
namespace geometry = tokens::canvas::effects;

constexpr int laneSize { 6 };
constexpr int laneCount { 2 };
constexpr int gainCount { 3 };
constexpr int bitcrusherType { 1 };
constexpr int bitcrusherCount { 6 };

// The layout contract reads these component properties. A region names the panel and the group of its controls.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
// The control type of a control whose class has more than one use.
const juce::Identifier controlKey { "solstice.control" };
// The schema IDs that a component shows in place of a value control, one ID on each line.
const juce::Identifier fieldsKey { "solstice.fields" };

const std::array<const char*, gainCount> gainLabels { "FX 1", "FX 2", "DRY" };
const std::array<const char*, gainCount> gainFields { "Output to FX 1 Mixer Gain", "Output to FX 2 Mixer Gain",
                                                      "Output to Dry Mixer Gain" };
const std::array<const char*, gainCount> gainIds { "effects.input.fx1", "effects.input.fx2", "effects.input.dry" };
const std::array<const char*, bitcrusherCount> bitcrusherLabels { "Drive", "Reduce", "Crush", "Tone", "Level",
                                                                   "Dry / Wet" };
const std::array<const char*, bitcrusherCount> bitcrusherSummaries {
    "Sets how hard the signal drives the Bitcrusher.",
    "Lowers the sample rate of the signal.",
    "Lowers the bit depth of the signal.",
    "Sets the brightness of the Bitcrusher sound.",
    "Sets the output level of the Bitcrusher.",
    "Sets the mix of the dry signal and the Bitcrusher signal."
};
// The Bitcrusher settings have no display facts in preset format 2.0.11. A missing field shows this stored value.
constexpr std::array<double, bitcrusherCount> bitcrusherFixture { 0.25, 0.5, 0.5, 0.75, 0.5, 1.0 };

const juce::String bypassField { "Effects Bypass" };
const juce::String configurationField { "Effect Routing Type" };
const juce::String bypassId { "effects.bypass" };
const juce::String configurationId { "effects.configuration" };
const juce::String inspectorPowerId { "effects.inspector.power" };
const juce::String inspectorTypeId { "effects.inspector.type" };

juce::String dash()
{
    return juce::String::fromUTF8("\xe2\x80\x94");
}

juce::Rectangle<int> rect(Bounds bounds)
{
    return canvasRectangle(bounds);
}

juce::String slotField(int slot, const juce::String& name)
{
    return "Effect " + juce::String(slot + 1) + " " + name;
}

juce::String bitcrusherField(int slot, int knob)
{
    return slotField(slot, "Bitcrusher " + juce::String(bitcrusherLabels[static_cast<std::size_t>(knob)]));
}

const ControlSpec& catalogSpec(const juce::String& id)
{
    const auto* spec = findControl(id.toStdString());
    jassert(spec != nullptr);
    return *spec;
}

juce::StringArray choiceLabels(const ControlSpec& spec)
{
    juce::StringArray result;
    for (const auto& choice : spec.choices)
        result.add(specText(choice.label));
    return result;
}

// The model of a schema field with a page label and the enabled state of the page.
ControlModel fieldModel(const ControlValues& values, const juce::String& id, const juce::String& label, bool enabled)
{
    const auto& spec = catalogSpec(id);
    auto model = makeControlModel(spec, fieldValue(values, spec));
    model.label = label;
    model.compact = true;
    model.enabled = model.enabled && enabled;
    return model;
}

// The one model of the power state of a slot. The slot toggle and the inspector power toggle both show it.
ControlModel powerModel(const ControlValues& values, int slot, const juce::String& label, bool enabled)
{
    return fieldModel(values, slotField(slot, "Enabled"), label, enabled);
}

int effectType(const ControlValues& values, int slot)
{
    const auto& spec = catalogSpec(slotField(slot, "Type"));
    const auto field = fieldValue(values, spec);
    return field.present ? juce::roundToInt(field.raw) : 0;
}

juce::String effectName(const ControlValues& values, int slot)
{
    const auto& spec = catalogSpec(slotField(slot, "Type"));
    const auto field = fieldValue(values, spec);
    if (const auto* choice = findChoice(spec, field.raw); choice != nullptr && field.present)
        return specText(choice->label);
    return field.token;
}

// The help of a structural control that has no catalog entry. The page owns the text.
HelpModel pageHelp(const juce::String& id, const juce::String& title, const juce::String& summary,
                   const juce::String& detail)
{
    HelpModel help;
    help.id = id;
    help.title = title;
    help.summary = summary;
    help.detail = detail;
    return help;
}

// The reason why the chain and effect preset actions are off. Equator2 has these files, and Solstice cannot read them.
HelpNotice presetFileNotice(const juce::String& kind)
{
    return { HelpNoticeKind::Unsupported,
             "Solstice does not read or write " + kind + " preset files, because their file format is not known.",
             "Use Equator2 to load or save " + kind + " presets." };
}

HelpNotice emptySlotNotice()
{
    return { HelpNoticeKind::Unsupported,
             "This slot has no effect. Solstice does not edit the effect type, so it cannot add an effect.",
             "Select a slot that has an effect to see its settings." };
}

// The accessible description of a help model, in the same order as the value primitives. The title is the name.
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

HelpModel chainLoadHelp()
{
    return pageHelp("effects.chain.load", "Load chain preset", "Loads a saved effect chain into the two lanes.",
                    "A chain preset holds the effects and the settings of all 12 slots.");
}

HelpModel chainSaveHelp()
{
    return pageHelp("effects.chain.save", "Save chain preset", "Saves the effects of the 12 slots as a chain preset.",
                    "Use a chain preset to put the same effect chain in other presets.");
}

HelpModel effectLoadHelp()
{
    return pageHelp("effects.inspector.load", "Load effect preset",
                    "Loads a saved preset for the effect in the selected slot.",
                    "An effect preset holds the type and the settings of one effect.");
}

HelpModel effectSaveHelp()
{
    return pageHelp("effects.inspector.save", "Save effect preset",
                    "Saves the effect in the selected slot as an effect preset.",
                    "Use an effect preset to put the same effect settings in other slots or presets.");
}

// The help of a slot card. It keeps the catalog topic of the slot type, with the effect name as the value. The card
// only selects the slot, so its summary and detail describe the selection and not an edit of the type.
std::optional<HelpModel> slotHelp(const ControlValues& values, int slot, bool loaded)
{
    const auto& spec = catalogSpec(slotField(slot, "Type"));
    auto help = makeControlModel(spec, fieldValue(values, spec)).help;
    if (!help.has_value())
        return help;
    const auto number = juce::String(slot + 1);
    help->value = loaded ? effectName(values, slot) : juce::String("Empty");
    help->summary = "Selects slot " + number + " and shows its effect in the inspector.";
    help->detail = "The card shows the effect type of slot " + number +
                   ". Solstice does not edit the effect type. A click, Return, or Space only selects the slot.";
    if (!loaded)
        help->notices.push_back(emptySlotNotice());
    return help;
}

// The help of a Bitcrusher knob. Preset format 2.0.11 has no catalog entry or display format for these settings.
HelpModel bitcrusherHelp(const juce::String& id, int knob, const juce::String& stored, std::vector<HelpNotice> notices)
{
    auto help = pageHelp(id, bitcrusherLabels[static_cast<std::size_t>(knob)],
                         bitcrusherSummaries[static_cast<std::size_t>(knob)],
                         "The Bitcrusher lowers the sample rate and the bit depth of the signal for a harsh, lo-fi sound.");
    help.value = "stored value " + stored;
    help.notices = std::move(notices);
    help.notices.push_back({ HelpNoticeKind::Unsupported,
                             "Preset format 2.0.11 has no display format for this setting. Solstice shows the stored "
                             "value and does not edit it.",
                             {} });
    return help;
}

// A disabled selector for an action that has no supported file format.
ControlModel unavailableModel(const juce::String& id, HelpModel help, const juce::String& kind)
{
    ControlModel model;
    model.id = id;
    model.label = "Load...";
    model.enabled = false;
    model.compact = true;
    help.value = "not available";
    help.notices.push_back(presetFileNotice(kind));
    model.help = std::move(help);
    return model;
}

IconButtonModel saveModel(const juce::String& id, const juce::String& label)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = Icon::Save;
    model.framed = false;
    model.enabled = false;
    model.compact = true;
    return model;
}

/**
 * A transparent container at a canvas rectangle. A region area carries the
 * region, side, and occurrence of the layout contract. A tile or well area
 * draws its frame.
 */
class Area : public juce::Component
{
public:
    enum class Fill
    {
        None,
        Tile,
        Well
    };

    explicit Area(Fill fill = Fill::None) : fill_(fill)
    {
        setInterceptsMouseClicks(false, true);
    }

    void setRegion(const juce::String& region, const juce::String& side, const juce::String& occurrence = dash())
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, occurrence);
        values.set(pageKey, "EFFECTS");
    }

    // Puts a child at a canvas rectangle. A child area keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* area = dynamic_cast<Area*>(&child))
            area->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCanvas(juce::Rectangle<int> canvas) { canvas_ = canvas; }

    void caption(juce::String text, juce::Rectangle<int> canvas, juce::Justification justification)
    {
        captions_.push_back({ std::move(text), canvas, justification });
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        if (fill_ == Fill::Tile)
            drawTileFrame(graphics, area);
        else if (fill_ == Fill::Well)
            drawInsetFrame(graphics, area);

        for (const auto& item : captions_)
            drawText(graphics, item.text, item.canvas - canvas_.getPosition(), tokens::type::status,
                     item.justification);
    }

private:
    struct Caption
    {
        juce::String text;
        juce::Rectangle<int> canvas;
        juce::Justification justification;
    };

    Fill fill_;
    juce::Rectangle<int> canvas_;
    std::vector<Caption> captions_;
};

/**
 * Shows only the box row of a selector. The frame clips the label line above
 * the box, so the box fits a 22 px editor row. The selector keeps its label
 * as the accessible name.
 */
class SelectorFrame final : public juce::Component
{
public:
    SelectorFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(control);
    }

    void resized() override
    {
        const auto top = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        control.setBounds(0, -top, getWidth(), getHeight() + top);
    }

    ComboBox control;
};

/** Centres the row of a checkbox toggle in a frame that is lower than the row. */
class ToggleFrame final : public juce::Component
{
public:
    ToggleFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(control);
    }

    void resized() override
    {
        const auto row = control.preferredHeight();
        control.setBounds(0, (getHeight() - row) / 2, getWidth(), row);
    }

    Toggle control { Toggle::Style::Checkbox };
};

/**
 * Holds a disabled icon button and keeps its help. The disabled button
 * cannot take the focus or the pointer, so the frame takes them. The frame is
 * a group with the title and the help description of the button, and it
 * accepts no action.
 */
class SaveHelpFrame final : public juce::Component, public SettableHelpTarget
{
public:
    SaveHelpFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(button);
    }

    void show(IconButtonModel model, HelpModel help)
    {
        const auto unavailable = !model.enabled;
        setTitle(model.label);
        setDescription(describe(help));
        button.setModel(std::move(model));
        setHelpModel(std::move(help));
        // JUCE sends no hover to a disabled button, so the pointer lands on the frame.
        setInterceptsMouseClicks(unavailable, true);
        button.setInterceptsMouseClicks(!unavailable, !unavailable);
        if (unavailable != getWantsKeyboardFocus())
        {
            setWantsKeyboardFocus(unavailable);
            invalidateAccessibilityHandler();
        }
    }

    void resized() override { button.setBounds(getLocalBounds()); }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, getLocalBounds().toFloat(), false);
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        if (!getWantsKeyboardFocus())
            return createIgnoredAccessibilityHandler(*this);
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

    IconButton button;
};

/**
 * The selectable card of one effect slot. It shows the effect name or EMPTY
 * and a chevron. A loaded slot has the name in its header. A bypassed slot
 * shows the name in the disabled ink. A click, Return, or Space selects the
 * slot.
 */
class SlotCard final : public juce::Button, public HelpTarget
{
public:
    explicit SlotCard(int slot) : juce::Button("Effect slot"), slot_(slot)
    {
        setComponentID("effects.slot." + juce::String(slot + 1));
        setClickingTogglesState(false);
        getProperties().set(controlKey, "Selectable card");
        getProperties().set(fieldsKey, slotField(slot, "Type"));
        setWantsKeyboardFocus(true);
    }

    void show(juce::String name, bool loaded, bool on, bool selected, std::optional<HelpModel> help)
    {
        name_ = std::move(name);
        loaded_ = loaded;
        on_ = on;
        help_ = std::move(help);
        setToggleState(selected, juce::dontSendNotification);
        const auto shown = loaded_ ? name_ : juce::String("Empty");
        setTitle("Slot " + juce::String(slot_ + 1) + ", " + shown);
        setDescription(help_.has_value() ? describe(*help_) : juce::String());
        repaint();
    }

    std::optional<HelpModel> helpModel() const override { return help_; }

    void paintButton(juce::Graphics& graphics, bool isMouseOver, bool) override
    {
        const auto area = getLocalBounds().toFloat();
        drawInsetFrame(graphics, area);
        // The selected card gets a stronger outline, so the selection does not rely on color alone.
        if (getToggleState() || isMouseOver)
        {
            graphics.setColour(colour(getToggleState() ? tokens::colour::secondaryInk : tokens::colour::caption));
            graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::insetRadius,
                                          tokens::size::hairline);
        }

        const auto ink = colour(loaded_ && on_ ? tokens::colour::primaryInk : tokens::colour::disabledInk);
        auto header = loaded_ ? rect(geometry::loadedType) : getLocalBounds().withSizeKeepingCentre(
                                                                 getWidth(), tokens::editor::controlHeight);
        const auto chevron = header.removeFromRight(tokens::size::icon + tokens::space::xs)
                                 .withSizeKeepingCentre(tokens::size::icon, tokens::size::icon);
        const auto shownName = loaded_ ? name_.toUpperCase() : juce::String("EMPTY");
        drawText(graphics, shownName, header.withTrimmedLeft(tokens::space::xs), tokens::type::compactButton, ink,
                 loaded_ ? juce::Justification::centredLeft : juce::Justification::centredRight);
        drawIcon(graphics, Icon::Chevron, chevron.toFloat(), ink);

        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, area, false);
    }

private:
    int slot_;
    juce::String name_;
    bool loaded_ { false };
    bool on_ { false };
    std::optional<HelpModel> help_;
};
} // namespace

struct EffectsPage::Parts
{
    Area chain { Area::Fill::Tile };
    Area header;
    Area rail;
    std::array<Area, gainCount> groups { Area { Area::Fill::Well }, Area { Area::Fill::Well }, Area { Area::Fill::Well } };
    std::array<Knob, gainCount> gains;
    ToggleFrame bypass;
    SelectorFrame configuration;
    SelectorFrame chainLoad;
    SaveHelpFrame chainSave;
    std::array<Area, laneCount> lanes { Area { Area::Fill::Well }, Area { Area::Fill::Well } };
    std::array<Area, editorEffectSlotCount> slots;
    std::vector<std::unique_ptr<SlotCard>> cards;
    std::array<ToggleFrame, editorEffectSlotCount> powers;
    Area inspector { Area::Fill::Tile };
    Area inspectorHeader;
    Area inspectorBody;
    ToggleFrame inspectorPower;
    SelectorFrame inspectorType;
    SelectorFrame effectLoad;
    SaveHelpFrame effectSave;
    std::array<Knob, bitcrusherCount> bitcrusher;
};

EffectsPage::EffectsPage() : parts_(std::make_unique<Parts>())
{
    setTitle("Effects");
    auto& parts = *parts_;
    const auto forward = [this](const ControlEvent& event) { send(event); };

    parts.header.setRegion("Chain header", "Full");
    // The header controls have page IDs. Their fields property names the schema field for the coverage checks.
    parts.bypass.control.getProperties().set(fieldsKey, bypassField);
    parts.configuration.control.getProperties().set(fieldsKey, configurationField);
    parts.bypass.control.setEventCallback(forward);
    parts.configuration.control.setOptions(choiceLabels(catalogSpec(configurationField)));
    parts.configuration.control.setEventCallback(forward);
    parts.chainLoad.control.setOptions({ "Load..." });
    parts.chainLoad.control.setComponentID("effects.chain.load");
    parts.chainLoad.control.setModel(unavailableModel("effects.chain.load", chainLoadHelp(), "chain"));
    auto chainSave = chainSaveHelp();
    chainSave.notices.push_back(presetFileNotice("chain"));
    parts.chainSave.show(saveModel("effects.chain.save", "Save chain preset"), std::move(chainSave));
    parts.header.caption("CONFIGURATION", rect(geometry::configurationCaption), juce::Justification::centredRight);
    for (auto* child : std::initializer_list<juce::Component*> { &parts.bypass, &parts.configuration, &parts.chainLoad,
                                                                &parts.chainSave })
        parts.header.addAndMakeVisible(*child);

    parts.rail.setRegion("Lane inputs", "Left");
    for (int index = 0; index < gainCount; ++index)
    {
        auto& knob = parts.gains[static_cast<std::size_t>(index)];
        knob.setEventCallback(forward);
        parts.groups[static_cast<std::size_t>(index)].addAndMakeVisible(knob);
        parts.rail.addAndMakeVisible(parts.groups[static_cast<std::size_t>(index)]);
    }

    for (int slot = 0; slot < editorEffectSlotCount; ++slot)
    {
        const auto lane = slot / laneSize;
        auto& area = parts.slots[static_cast<std::size_t>(slot)];
        area.setRegion(lane == 0 ? "FX 1/Slot" : "FX 2 and dry/Slot", "Center", juce::String(slot + 1));
        parts.cards.push_back(std::make_unique<SlotCard>(slot));
        parts.cards.back()->onClick = [this, slot] { select(slot); };
        area.addAndMakeVisible(*parts.cards.back());
        auto& power = parts.powers[static_cast<std::size_t>(slot)];
        power.control.setEventCallback(forward);
        area.addAndMakeVisible(power);
        parts.lanes[static_cast<std::size_t>(lane)].addAndMakeVisible(area);
    }

    parts.chain.addAndMakeVisible(parts.header);
    parts.chain.addAndMakeVisible(parts.rail);
    for (auto& lane : parts.lanes)
        parts.chain.addAndMakeVisible(lane);

    parts.inspector.setRegion("Inspector", "Right");
    // The inspector power toggle sends the field of the selected slot, so it has the same effect as the slot toggle.
    parts.inspectorPower.control.setEventCallback([this](const ControlEvent& event)
    {
        auto field = event;
        field.id = slotField(selectedSlot(), "Enabled");
        send(field);
    });
    parts.inspectorType.control.setOptions(choiceLabels(catalogSpec(slotField(0, "Type"))));
    parts.effectLoad.control.setOptions({ "Load..." });
    parts.effectLoad.control.setComponentID("effects.inspector.load");
    parts.effectLoad.control.setModel(unavailableModel("effects.inspector.load", effectLoadHelp(), "effect"));
    auto effectSave = effectSaveHelp();
    effectSave.notices.push_back(presetFileNotice("effect"));
    parts.effectSave.show(saveModel("effects.inspector.save", "Save effect preset"), std::move(effectSave));
    for (auto* child : std::initializer_list<juce::Component*> { &parts.inspectorPower, &parts.inspectorType,
                                                                &parts.effectLoad, &parts.effectSave })
        parts.inspectorHeader.addAndMakeVisible(*child);
    for (auto& knob : parts.bitcrusher)
        parts.inspectorBody.addChildComponent(knob);
    parts.inspector.addAndMakeVisible(parts.inspectorHeader);
    parts.inspector.addAndMakeVisible(parts.inspectorBody);

    addAndMakeVisible(parts.chain);
    addAndMakeVisible(parts.inspector);
    update();
}

EffectsPage::~EffectsPage() = default;

void EffectsPage::setModel(EffectChainModel model)
{
    model_ = std::move(model);
    update();
}

void EffectsPage::setControlCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

void EffectsPage::setPanelCallback(EditorPanelCallback callback)
{
    panelCallback_ = std::move(callback);
}

void EffectsPage::setPanelState(const EditorPanelState& state)
{
    state_ = state;
    update();
}

int EffectsPage::selectedSlot() const noexcept
{
    return std::clamp(state_.effectSlot, 0, editorEffectSlotCount - 1);
}

juce::Component& EffectsPage::chainHeader() noexcept
{
    return parts_->header;
}

juce::Component& EffectsPage::inputRail() noexcept
{
    return parts_->rail;
}

juce::Component& EffectsPage::gainGroup(int index) noexcept
{
    return parts_->groups[static_cast<std::size_t>(std::clamp(index, 0, gainCount - 1))];
}

Knob& EffectsPage::gainKnob(int index) noexcept
{
    return parts_->gains[static_cast<std::size_t>(std::clamp(index, 0, gainCount - 1))];
}

juce::Component& EffectsPage::lane(int index) noexcept
{
    return parts_->lanes[static_cast<std::size_t>(std::clamp(index, 0, laneCount - 1))];
}

juce::Component& EffectsPage::slot(int index) noexcept
{
    return parts_->slots[static_cast<std::size_t>(std::clamp(index, 0, editorEffectSlotCount - 1))];
}

juce::Button& EffectsPage::card(int index) noexcept
{
    return *parts_->cards[static_cast<std::size_t>(std::clamp(index, 0, editorEffectSlotCount - 1))];
}

Toggle& EffectsPage::slotPower(int index) noexcept
{
    return parts_->powers[static_cast<std::size_t>(std::clamp(index, 0, editorEffectSlotCount - 1))].control;
}

juce::Component& EffectsPage::inspector() noexcept
{
    return parts_->inspector;
}

juce::Component& EffectsPage::inspectorHeader() noexcept
{
    return parts_->inspectorHeader;
}

Toggle& EffectsPage::inspectorPower() noexcept
{
    return parts_->inspectorPower.control;
}

ComboBox& EffectsPage::inspectorType() noexcept
{
    return parts_->inspectorType.control;
}

Knob& EffectsPage::bitcrusherKnob(int index) noexcept
{
    return parts_->bitcrusher[static_cast<std::size_t>(std::clamp(index, 0, bitcrusherCount - 1))];
}

void EffectsPage::select(int slot)
{
    const EditorPanelAction action { SelectEffectSlot { slot } };
    if (panelCallback_)
    {
        panelCallback_(action);
        return;
    }
    if (applyPanelAction(state_, action).stateChanged)
        update();
}

void EffectsPage::send(const ControlEvent& event) const
{
    if (!callback_ || !model_.enabled)
        return;

    // The header and rail controls have page IDs. The owner gets the schema ID of the field.
    auto field = event;
    if (event.id == bypassId)
        field.id = bypassField;
    else if (event.id == configurationId)
        field.id = configurationField;
    for (int index = 0; index < gainCount; ++index)
        if (event.id == gainIds[static_cast<std::size_t>(index)])
            field.id = gainFields[static_cast<std::size_t>(index)];
    callback_(field);
}

void EffectsPage::update()
{
    auto& parts = *parts_;
    const auto& values = model_.values;
    const auto enabled = model_.enabled;

    auto bypass = fieldModel(values, bypassField, "EFFECTS BYPASS", enabled);
    bypass.id = bypassId;
    parts.bypass.control.setComponentID(bypassId);
    parts.bypass.control.setModel(std::move(bypass));
    auto configuration = fieldModel(values, configurationField, "CONFIGURATION", enabled);
    configuration.id = configurationId;
    parts.configuration.control.setComponentID(configurationId);
    parts.configuration.control.setModel(std::move(configuration));

    for (int index = 0; index < gainCount; ++index)
    {
        auto gain = fieldModel(values, gainFields[static_cast<std::size_t>(index)],
                               gainLabels[static_cast<std::size_t>(index)], enabled);
        gain.id = gainIds[static_cast<std::size_t>(index)];
        gain.compact = false;
        parts.gains[static_cast<std::size_t>(index)].setComponentID(gain.id);
        parts.gains[static_cast<std::size_t>(index)].setModel(std::move(gain));
    }

    const auto selected = selectedSlot();
    for (int slot = 0; slot < editorEffectSlotCount; ++slot)
    {
        const auto loaded = effectType(values, slot) != 0;
        auto power = powerModel(values, slot, "Slot power", enabled);
        const auto on = power.value >= (power.minimum + power.maximum) * 0.5;
        parts.cards[static_cast<std::size_t>(slot)]->show(effectName(values, slot), loaded, on, slot == selected,
                                                          slotHelp(values, slot, loaded));
        parts.powers[static_cast<std::size_t>(slot)].control.setComponentID(power.id);
        parts.powers[static_cast<std::size_t>(slot)].control.setModel(std::move(power));
    }

    auto power = powerModel(values, selected, "Power", enabled);
    power.id = inspectorPowerId;
    parts.inspectorPower.control.setComponentID(inspectorPowerId);
    parts.inspectorPower.control.setModel(std::move(power));
    auto type = fieldModel(values, slotField(selected, "Type"), "Effect type", enabled);
    type.id = inspectorTypeId;
    if (type.help.has_value() && effectType(values, selected) == 0)
        type.help->notices.push_back(emptySlotNotice());
    parts.inspectorType.control.setComponentID(inspectorTypeId);
    parts.inspectorType.control.setModel(std::move(type));

    // Preset format 2.0.11 has no display facts for these settings. The knobs show the stored decimal, read-only.
    const auto bitcrusher = effectType(values, selected) == bitcrusherType;
    for (int index = 0; index < bitcrusherCount; ++index)
    {
        const auto id = bitcrusherField(selected, index);
        const auto found = values.find(id);
        const auto raw = found != values.end() ? found->second.raw : bitcrusherFixture[static_cast<std::size_t>(index)];
        const auto token = found != values.end() ? found->second.token : juce::String();
        ControlModel model;
        model.id = id;
        model.label = bitcrusherLabels[static_cast<std::size_t>(index)];
        model.value = std::clamp(raw, model.minimum, model.maximum);
        model.defaultValue = bitcrusherFixture[static_cast<std::size_t>(index)];
        model.valueText = token.isNotEmpty() ? token : juce::String(raw, rawValueDecimals).trimCharactersAtEnd("0")
                                                                                         .trimCharactersAtEnd(".");
        model.exactText = token.isNotEmpty() ? token : juce::String(raw);
        model.readOnly = true;
        model.enabled = enabled;
        model.help = bitcrusherHelp(id, index, model.exactText, found != values.end() ? found->second.notices
                                                                                      : std::vector<HelpNotice> {});
        auto& knob = parts.bitcrusher[static_cast<std::size_t>(index)];
        knob.setComponentID(id);
        knob.setModel(std::move(model));
        knob.setVisible(bitcrusher);
    }

    resized();
}

void EffectsPage::resized()
{
    auto& parts = *parts_;
    const auto origin = rect(tokens::canvas::topPanel).getPosition();
    const auto place = [&origin](juce::Component& child, Area* area, Bounds bounds)
    {
        if (area != nullptr)
            area->setCanvas(rect(bounds));
        child.setBounds(rect(bounds) - origin);
    };
    place(parts.chain, &parts.chain, geometry::chainAndLanes);
    place(parts.inspector, &parts.inspector, geometry::inspector);

    parts.chain.place(parts.header, rect(geometry::chainHeader));
    parts.header.place(parts.bypass, rect(geometry::chainBypass));
    parts.header.place(parts.configuration, rect(geometry::configuration));
    parts.header.place(parts.chainLoad, rect(geometry::chainLoad));
    parts.header.place(parts.chainSave, rect(geometry::chainSave));

    parts.chain.place(parts.rail, rect(geometry::inputRail));
    for (int index = 0; index < gainCount; ++index)
    {
        auto& group = parts.groups[static_cast<std::size_t>(index)];
        auto& knob = parts.gains[static_cast<std::size_t>(index)];
        parts.rail.place(group, rect(geometry::gainGroups[static_cast<std::size_t>(index)]));
        group.place(knob, rect(geometry::gainKnobs[static_cast<std::size_t>(index)]).withHeight(knob.preferredHeight()));
    }

    for (int lane = 0; lane < laneCount; ++lane)
        parts.chain.place(parts.lanes[static_cast<std::size_t>(lane)], rect(geometry::lanes[static_cast<std::size_t>(lane)]));

    for (int slot = 0; slot < editorEffectSlotCount; ++slot)
    {
        const auto lane = slot / laneSize;
        const auto column = static_cast<std::size_t>(slot % laneSize);
        const juce::Rectangle<int> card { geometry::cardX[column], geometry::lanes[static_cast<std::size_t>(lane)].y,
                                          geometry::cardWidth[column], geometry::cardHeight };
        auto& area = parts.slots[static_cast<std::size_t>(slot)];
        parts.lanes[static_cast<std::size_t>(lane)].place(area, card);
        area.place(*parts.cards[static_cast<std::size_t>(slot)], card);

        // A loaded slot has its power toggle in the card header. An empty slot has it at the bottom of the card.
        const auto loaded = effectType(model_.values, slot) != 0;
        const auto power = loaded ? rect(geometry::loadedPower) + card.getPosition()
                                  : juce::Rectangle<int> { geometry::slotToggleX[column],
                                                           card.getY() + geometry::slotToggleY,
                                                           geometry::slotToggleWidth, geometry::slotToggleHeight };
        area.place(parts.powers[static_cast<std::size_t>(slot)], power);
    }

    parts.inspector.place(parts.inspectorHeader, rect(geometry::inspectorHeader));
    parts.inspectorHeader.place(parts.inspectorPower, rect(geometry::inspectorPower));
    parts.inspectorHeader.place(parts.inspectorType, rect(geometry::inspectorType));
    parts.inspectorHeader.place(parts.effectLoad, rect(geometry::effectLoad));
    parts.inspectorHeader.place(parts.effectSave, rect(geometry::effectSave));
    parts.inspector.place(parts.inspectorBody, rect(geometry::inspectorBody));
    for (int index = 0; index < bitcrusherCount; ++index)
        parts.inspectorBody.place(parts.bitcrusher[static_cast<std::size_t>(index)],
                                  rect(geometry::bitcrusherKnobs[static_cast<std::size_t>(index)]));
}
} // namespace solstice::ui
