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

#include "Preset.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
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
constexpr int lastEffectType { 16 };
constexpr int settingCount { geometry::settingCount };

// The prefix of the setting names of each effect type. The inspector label drops it.
const std::array<const char*, 16> settingPrefixes { "Bitcrusher ",  "Simple Distortion ", "EQ ",          "Simple Delay ",
                                                    "Model Delay ", "Grain Delay ",       "Room Reverb ", "Big Reverb ",
                                                    "Filter ",      "Compressor ",        "Model Distortion ",
                                                    "Flanger ",     "Phaser ",            "Noise Gate ",  "Utility ",
                                                    "Chorus " };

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

// The reason why the single-effect preset actions are off.
HelpNotice presetFileNotice(const juce::String& kind)
{
    return { HelpNoticeKind::Unsupported,
             "Solstice does not read or write " + kind + " preset files, because their file format is not known.",
             "Use Equator2 to load or save " + kind + " presets." };
}

HelpNotice emptySlotNotice()
{
    return { HelpNoticeKind::Unsupported,
             "This slot has no effect. Solstice cannot add an effect to a preset that it cannot edit.",
             "Open an editable preset to add an effect." };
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

HelpNotice chainFileNotice()
{
    return { HelpNoticeKind::Unsupported, "Chain file actions need an editor owner. The file format is known.",
             "Open the preset in the editor to load or save a chain." };
}

HelpNotice effectFileNotice(bool owner, bool loaded, bool editable = true)
{
    if (!owner)
        return { HelpNoticeKind::Unsupported, "Effect file actions need an editor owner.",
                 "Open the preset in the editor to load or save an effect." };
    if (!loaded)
        return { HelpNoticeKind::Unsupported, "The selected slot has no effect.",
                 "Select a loaded effect to use its preset file." };
    if (!editable)
        return { HelpNoticeKind::Unsupported, "This preset is read-only.",
                 "Open an editable preset to load an effect." };
    return {};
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
// selects the slot. A structural card also moves its effect.
std::optional<HelpModel> slotHelp(const ControlValues& values, int slot, bool loaded, bool structural)
{
    const auto& spec = catalogSpec(slotField(slot, "Type"));
    auto help = makeControlModel(spec, fieldValue(values, spec)).help;
    if (!help.has_value())
        return help;
    const auto number = juce::String(slot + 1);
    help->value = loaded ? effectName(values, slot) : juce::String("Empty");
    help->summary = "Selects slot " + number + " and shows its effect in the inspector.";
    if (structural)
    {
        help->notices.erase(std::remove_if(help->notices.begin(), help->notices.end(),
                                           [](const HelpNotice& notice)
                                           { return notice.kind == HelpNoticeKind::Unsupported; }),
                            help->notices.end());
        help->detail = "The card shows the effect type of slot " + number +
                       ". A click, Return, or Space selects the slot. To move the effect to a different slot, drag the "
                       "card onto that slot, or push Ctrl+Left or Ctrl+Right. An effect in the target slot moves to "
                       "this slot. To add or change an effect, choose the effect type in the inspector.";
        return help;
    }
    help->detail = "The card shows the effect type of slot " + number +
                   ". Solstice does not edit the effect type. A click, Return, or Space only selects the slot.";
    if (!loaded)
        help->notices.push_back(emptySlotNotice());
    return help;
}

// The setting name without the prefix of its effect type, for example "Depth" for "Chorus Depth".
juce::String settingLabel(const std::string& name)
{
    for (const auto* prefix : settingPrefixes)
        if (name.rfind(prefix, 0) == 0)
            return juce::String(name.substr(std::char_traits<char>::length(prefix)));
    return juce::String(name);
}

// The original Solstice icon of an effect type from 1 to 16.
std::optional<Icon> effectIcon(int type)
{
    if (type < bitcrusherType || type > lastEffectType)
        return std::nullopt;
    return static_cast<Icon>(static_cast<int>(Icon::EffectBitcrusher) + type - bitcrusherType);
}

// The effect types in the tile order of the SELECT EFFECT TYPE panel. Empty is the wide tile at the end.
constexpr std::array<int, lastEffectType + 1> typeTileOrder { 11, 15, 1, 2, 12, 3, 10, 4, 13, 14, 5, 6, 7, 8, 9, 16, 0 };

// The choices of the effect type selector. A loaded type has its icon over the label. Empty has no icon.
std::vector<SelectorChoice> typeChoices(const ControlSpec& spec)
{
    const auto labels = choiceLabels(spec);
    std::vector<SelectorChoice> result;
    for (const auto type : typeTileOrder)
    {
        SelectorChoice choice { labels[type], static_cast<double>(type) };
        if (const auto icon = effectIcon(type))
            choice.marker = RowMarker { *icon, {}, tokens::colour::primaryInk };
        result.push_back(std::move(choice));
    }
    return result;
}

HelpNotice storedOnlyNotice()
{
    return { HelpNoticeKind::Unsupported,
             "Preset format 2.0.11 has no display format for this setting. Solstice shows the stored value and does "
             "not edit it.",
             {} };
}

// The help of a Bitcrusher knob. Preset format 2.0.11 has no catalog entry or display format for these settings.
HelpModel bitcrusherHelp(const juce::String& id, int knob, const juce::String& stored, std::vector<HelpNotice> notices,
                         bool structural)
{
    auto help = pageHelp(id, bitcrusherLabels[static_cast<std::size_t>(knob)],
                         bitcrusherSummaries[static_cast<std::size_t>(knob)],
                         "The Bitcrusher lowers the sample rate and the bit depth of the signal for a harsh, lo-fi sound.");
    help.value = "stored value " + stored;
    help.notices = std::move(notices);
    if (!structural)
        help.notices.push_back(storedOnlyNotice());
    return help;
}

// The help of a generated setting knob. The setting has no catalog entry, so the page gives its text.
HelpModel settingHelp(const juce::String& id, const juce::String& label, const juce::String& effect,
                      const juce::String& stored, std::vector<HelpNotice> notices, bool structural)
{
    auto help = pageHelp(id, label, "Sets " + label + " of the " + effect + " effect.",
                         "Preset format 2.0.11 has no display format for this setting. The knob shows the stored "
                         "value.");
    help.value = "stored value " + stored;
    help.notices = std::move(notices);
    if (!structural)
        help.notices.push_back(storedOnlyNotice());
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

IconButtonModel saveModel(const juce::String& id, const juce::String& label, bool enabled = false)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = Icon::Save;
    model.framed = false;
    model.enabled = enabled;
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
 * The selectable card of one effect slot. Its header shows the effect name or
 * EMPTY in the middle and a down chevron at the right. The slot power toggle
 * sits at the left of the header. A loaded slot has the effect icon in the
 * middle. The slot number is in a badge at the bottom, and the badge lights
 * on the selected slot. A bypassed slot shows the name in the disabled ink. A click,
 * Return, or Space selects the slot. A click on the type name in the header,
 * or Alt+Down, also opens the effect type panel. A movable card sends a drop
 * at the pointer and Ctrl+Left or Ctrl+Right as a move to the next slot.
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

    void show(juce::String name, int type, bool on, bool selected, bool movable, std::optional<HelpModel> help)
    {
        name_ = std::move(name);
        type_ = type;
        loaded_ = type != 0;
        on_ = on;
        movable_ = movable && loaded_;
        help_ = std::move(help);
        setToggleState(selected, juce::dontSendNotification);
        const auto shown = loaded_ ? name_ : juce::String("Empty");
        setTitle("Slot " + juce::String(slot_ + 1) + ", " + shown);
        setDescription(help_.has_value() ? describe(*help_) : juce::String());
        repaint();
    }

    std::optional<HelpModel> helpModel() const override { return help_; }

    std::function<void(juce::Point<int>)> onDrop;
    std::function<void(int)> onMove;
    std::function<void()> onOpenType;

    void mouseDown(const juce::MouseEvent& event) override
    {
        headerPress_ = rect(geometry::loadedType).contains(event.getPosition());
        juce::Button::mouseDown(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        juce::Button::mouseDrag(event);
        if (movable_ && event.getDistanceFromDragStart() > tokens::space::xs)
        {
            dragging_ = true;
            headerPress_ = false;
        }
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        const auto dropped = std::exchange(dragging_, false);
        juce::Button::mouseUp(event);
        headerPress_ = false;
        if (dropped && movable_ && onDrop)
            onDrop(event.getScreenPosition());
    }

    /** Returns true if the current click started on the header type name. onClick reads it. */
    bool headerClick() const noexcept { return headerPress_; }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (onOpenType && key.getKeyCode() == juce::KeyPress::downKey && key.getModifiers().isAltDown())
        {
            onOpenType();
            return true;
        }
        if (movable_ && onMove && key.getModifiers().isCtrlDown())
        {
            if (key.getKeyCode() == juce::KeyPress::leftKey)
            {
                onMove(slot_ - 1);
                return true;
            }
            if (key.getKeyCode() == juce::KeyPress::rightKey)
            {
                onMove(slot_ + 1);
                return true;
            }
        }
        return juce::Button::keyPressed(key);
    }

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
        auto header = rect(geometry::loadedType).withWidth(getWidth() - geometry::loadedType.x);
        const auto chevron = header.removeFromRight(tokens::size::icon + tokens::space::xs)
                                 .withSizeKeepingCentre(tokens::size::icon, tokens::size::icon)
                                 .toFloat();
        const auto shownName = loaded_ ? name_.toUpperCase() : juce::String("EMPTY");
        drawText(graphics, shownName, header, tokens::type::compactButton, ink, juce::Justification::centred);
        {
            // The chevron icon points right. The card opens its type menu downward, so the chevron turns down.
            juce::Graphics::ScopedSaveState state(graphics);
            graphics.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi,
                                                                  chevron.getCentreX(), chevron.getCentreY()));
            drawIcon(graphics, Icon::Chevron, chevron, ink);
        }
        if (const auto icon = effectIcon(type_))
            drawIcon(graphics, *icon, rect(geometry::cardIcon).toFloat(), ink);

        const auto column = static_cast<std::size_t>(slot_ % 6);
        const juce::Rectangle<float> badge {
            static_cast<float>(geometry::slotBadgeX[column] - geometry::cardX[column]),
            static_cast<float>(geometry::slotBadgeY), static_cast<float>(geometry::slotBadgeWidth),
            static_cast<float>(geometry::slotBadgeHeight)
        };
        const auto selected = getToggleState();
        graphics.setColour(colour(selected ? tokens::colour::primaryInk : tokens::colour::controlWell));
        graphics.fillRoundedRectangle(badge, tokens::size::insetRadius);
        drawText(graphics, juce::String(slot_ + 1), badge.toNearestInt(), tokens::type::compactButton,
                 selected ? colour(tokens::colour::window) : ink, juce::Justification::centred);

        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, area, false);
    }

private:
    int slot_;
    juce::String name_;
    int type_ { 0 };
    bool loaded_ { false };
    bool on_ { false };
    bool movable_ { false };
    bool dragging_ { false };
    bool headerPress_ { false };
    std::optional<HelpModel> help_;
};

/**
 * The signal paths from the input rail through the lanes to the output, as Equator2 draws them. In Mixed, the FX 1
 * lane feeds the FX 2 lane. In Parallel, each lane goes to the output. DRY goes to the output past the lanes. The
 * lanes and the rail paint over the paths.
 */
class SignalFlow final : public juce::Component
{
public:
    SignalFlow() { setInterceptsMouseClicks(false, false); }

    void show(bool parallel)
    {
        if (std::exchange(parallel_, parallel) != parallel)
            repaint();
    }

    bool parallel() const noexcept { return parallel_; }

    void paint(juce::Graphics& graphics) override
    {
        const auto origin = rect(geometry::chainAndLanes).getPosition().toFloat();
        const auto point = [origin](int x, int y) { return juce::Point<float>(static_cast<float>(x), static_cast<float>(y)) - origin; };
        const auto dialY = [](std::size_t index)
        { return geometry::gainKnobs[index].y + geometry::gainKnobs[index].height / 2; };
        const auto laneY = [](std::size_t index) { return geometry::lanes[index].y + geometry::lanes[index].height / 2; };
        const auto railX = geometry::inputRail.x + geometry::inputRail.width;
        const auto laneLeft = geometry::lanes[0].x;
        const auto laneRight = geometry::lanes[0].x + geometry::lanes[0].width;
        const auto outputX = geometry::chainAndLanes.x + geometry::chainAndLanes.width - tokens::space::xs;
        const auto left = geometry::flowLeftX;
        const auto right = geometry::flowRightX;
        const auto bottom = geometry::flowBottomY;

        const auto path = [&](std::initializer_list<juce::Point<int>> corners, juce::Colour ink)
        {
            juce::Path line;
            auto first = true;
            for (const auto corner : corners)
            {
                const auto at = point(corner.x, corner.y);
                if (std::exchange(first, false))
                    line.startNewSubPath(at);
                else
                    line.lineTo(at);
            }
            graphics.setColour(ink);
            graphics.strokePath(line, juce::PathStrokeType(tokens::size::hairline));
        };
        const auto arrow = [&](juce::Point<int> tip, float angle, juce::Colour ink)
        {
            const auto size = static_cast<float>(tokens::space::xs);
            juce::Path head;
            head.addTriangle(0.0f, 0.0f, -size, -size * 0.75f, -size, size * 0.75f);
            const auto at = point(tip.x, tip.y);
            graphics.setColour(ink);
            graphics.fillPath(head, juce::AffineTransform::rotation(angle).translated(at.x, at.y));
        };

        const auto fx = colour(tokens::colour::secondaryInk);
        const auto dry = colour(tokens::colour::caption);
        constexpr auto rightward { 0.0f };
        constexpr auto leftward { juce::MathConstants<float>::pi };
        constexpr auto downward { juce::MathConstants<float>::halfPi };
        const auto middle = [](int from, int to) { return (from + to) / 2; };

        // FX 1 into the first lane.
        path({ { railX, dialY(0) }, { left, dialY(0) }, { left, laneY(0) }, { laneLeft, laneY(0) } }, fx);
        arrow({ middle(railX, left), dialY(0) }, rightward, fx);
        arrow({ middle(left, laneLeft), laneY(0) }, rightward, fx);
        // FX 2 into the second lane. In Mixed, the first lane joins it.
        path({ { railX, dialY(1) }, { left, dialY(1) }, { left, laneY(1) }, { laneLeft, laneY(1) } }, fx);
        arrow({ middle(railX, left), dialY(1) }, rightward, fx);
        arrow({ middle(left, laneLeft), laneY(1) }, rightward, fx);
        if (parallel_)
            path({ { laneRight, laneY(0) }, { right, laneY(0) }, { right, bottom } }, fx);
        else
        {
            path({ { laneRight, laneY(0) }, { right, laneY(0) }, { right, geometry::flowWrapY },
                   { left, geometry::flowWrapY }, { left, dialY(1) } }, fx);
            arrow({ middle(left, right), geometry::flowWrapY }, leftward, fx);
        }
        path({ { laneRight, laneY(1) }, { right, laneY(1) }, { right, bottom } }, fx);
        arrow({ right, middle(laneY(1), bottom) }, downward, fx);
        // DRY past the lanes, then the output.
        path({ { railX, dialY(2) }, { left, dialY(2) }, { left, bottom }, { outputX, bottom } }, dry);
        arrow({ middle(railX, left), dialY(2) }, rightward, dry);
        arrow({ middle(left, right), bottom }, rightward, dry);
        arrow({ outputX, bottom }, rightward, dry);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return createIgnoredAccessibilityHandler(*this);
    }

private:
    bool parallel_ { false };
};

/** The icon and the name of the effect in the selected slot, at the top of the inspector body. */
class EffectTitle final : public juce::Component
{
public:
    EffectTitle() { setInterceptsMouseClicks(false, false); }

    void show(int type, juce::String name, bool on)
    {
        type_ = type;
        name_ = std::move(name);
        on_ = on;
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto icon = effectIcon(type_);
        if (!icon.has_value())
            return;
        const auto ink = colour(on_ ? tokens::colour::primaryInk : tokens::colour::disabledInk);
        auto area = getLocalBounds();
        drawIcon(graphics, *icon,
                 area.removeFromLeft(geometry::inspectorTitleIcon)
                     .withSizeKeepingCentre(geometry::inspectorTitleIcon, geometry::inspectorTitleIcon)
                     .toFloat(),
                 ink);
        drawText(graphics, name_.toUpperCase(), area.withTrimmedLeft(tokens::space::sm), tokens::type::compactButton,
                 ink, juce::Justification::centredLeft);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return createIgnoredAccessibilityHandler(*this);
    }

private:
    int type_ { 0 };
    juce::String name_;
    bool on_ { false };
};
} // namespace

struct EffectsPage::Parts
{
    Area chain { Area::Fill::Tile };
    SignalFlow flow;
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
    bool openingFromCard {};
    SelectorFrame effectLoad;
    SaveHelpFrame effectSave;
    EffectTitle title;
    std::array<Knob, bitcrusherCount> bitcrusher;
    std::array<Knob, settingCount> settings;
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
    parts.chainLoad.control.setOpenCallback([this] {
        if (chainFileCallback_)
            chainFileCallback_(EffectChainFileAction::Load);
    });
    parts.chainSave.button.setEventCallback([this](const ItemEvent& event) {
        if (event.gesture == ItemGesture::Press && chainFileCallback_)
            chainFileCallback_(EffectChainFileAction::Save);
    });
    auto chainSaveHelpModel = chainSaveHelp();
    chainSaveHelpModel.notices.push_back(chainFileNotice());
    parts.chainSave.show(saveModel("effects.chain.save", "Save chain preset"), std::move(chainSaveHelpModel));
    parts.header.caption("CONFIGURATION", rect(geometry::configurationCaption), juce::Justification::centredRight);
    for (auto* child : std::initializer_list<juce::Component*> { &parts.bypass, &parts.configuration, &parts.chainLoad,
                                                                &parts.chainSave })
        parts.header.addAndMakeVisible(*child);

    parts.rail.setRegion("Lane inputs", "Left");
    for (int index = 0; index < gainCount; ++index)
    {
        auto& knob = parts.gains[static_cast<std::size_t>(index)];
        knob.setEventCallback(forward);
        // Equator2 puts the name above the dial and the value under it.
        parts.groups[static_cast<std::size_t>(index)].caption(gainLabels[static_cast<std::size_t>(index)],
                                                              rect(geometry::gainTitles[static_cast<std::size_t>(index)]),
                                                              juce::Justification::centred);
        parts.groups[static_cast<std::size_t>(index)].addAndMakeVisible(knob);
        parts.rail.addAndMakeVisible(parts.groups[static_cast<std::size_t>(index)]);
    }

    for (int slot = 0; slot < editorEffectSlotCount; ++slot)
    {
        const auto lane = slot / laneSize;
        auto& area = parts.slots[static_cast<std::size_t>(slot)];
        area.setRegion(lane == 0 ? "FX 1/Slot" : "FX 2 and dry/Slot", "Center", juce::String(slot + 1));
        parts.cards.push_back(std::make_unique<SlotCard>(slot));
        // The card header opens the type panel of the selected slot, so the panel and the inspector agree.
        const auto openType = [this, slot]
        {
            if (selectedSlot() == slot)
            {
                const juce::ScopedValueSetter<bool> fromCard(parts_->openingFromCard, true);
                parts_->inspectorType.control.showMenu();
            }
        };
        parts.cards.back()->onClick = [this, slot, openType]
        {
            select(slot);
            if (parts_->cards[static_cast<std::size_t>(slot)]->headerClick())
                openType();
        };
        parts.cards.back()->onOpenType = [this, slot, openType]
        {
            select(slot);
            openType();
        };
        parts.cards.back()->onMove = [this, slot](int target) { moveSlot(slot, target); };
        parts.cards.back()->onDrop = [this, slot](juce::Point<int> point)
        {
            for (int target = 0; target < editorEffectSlotCount; ++target)
                if (parts_->cards[static_cast<std::size_t>(target)]->getScreenBounds().contains(point))
                    moveSlot(slot, target);
        };
        area.addAndMakeVisible(*parts.cards.back());
        auto& power = parts.powers[static_cast<std::size_t>(slot)];
        power.control.setEventCallback(forward);
        area.addAndMakeVisible(power);
        parts.lanes[static_cast<std::size_t>(lane)].addAndMakeVisible(area);
    }

    parts.chain.addAndMakeVisible(parts.flow);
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
    auto& typeBox = parts.inspectorType.control;
    typeBox.setChoices(typeChoices(catalogSpec(slotField(0, "Type"))));
    typeBox.setMenuStyle(SelectorMenuStyle::EffectGrid);
    typeBox.setMenuHeading("SELECT EFFECT TYPE");
    typeBox.setMenuGridOrigin(rect(geometry::typeTile).getPosition() - rect(geometry::typePanel).getPosition());
    typeBox.setMenuArea([this, &typeBox]
    {
        auto panel = rect(geometry::typePanel) - rect(tokens::canvas::topPanel).getPosition();
        auto* canvas = OverlayPopup::parentFor(typeBox);
        if (canvas == nullptr)
            return juce::Rectangle<int> {};

        // The viewport scrolls a scaled holder. Place the panel in page coordinates before the canvas scales it.
        auto visible = getLocalArea(canvas, canvas->getLocalBounds());
        if (auto* view = canvas->findParentComponentOfClass<juce::Viewport>())
            visible = visible.getIntersection(getLocalArea(view->getViewedComponent(), view->getViewArea()));
        visible = visible.reduced(tokens::space::xs);

        if (parts_->openingFromCard)
        {
            auto& slot = card(selectedSlot());
            const auto anchor = getLocalArea(&slot, slot.getLocalBounds());
            const auto right = anchor.getRight() + tokens::space::xs;
            const auto left = anchor.getX() - tokens::space::xs - panel.getWidth();
            if (right + panel.getWidth() <= visible.getRight())
                panel.setPosition(right, anchor.getY());
            else if (left >= visible.getX())
                panel.setPosition(left, anchor.getY());
            else
                panel.setPosition(anchor.getX(), anchor.getY() + rect(geometry::loadedType).getBottom());
        }
        return typeBox.getLocalArea(this, panel.constrainedWithin(visible));
    });
    parts.inspectorType.control.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit || !structureCallback_ || !model_.enabled || !model_.structural)
            return;
        const auto type = juce::roundToInt(event.value);
        if (type != effectType(model_.values, selectedSlot()))
            structureCallback_(EffectTypeChange { selectedSlot(), type });
    });
    parts.effectLoad.control.setOptions({ "Load..." });
    parts.effectLoad.control.setComponentID("effects.inspector.load");
    parts.effectLoad.control.setOpenCallback([this] {
        if (effectPresetFileCallback_ && model_.enabled && model_.structural
            && effectType(model_.values, selectedSlot()) > 0 && effectType(model_.values, selectedSlot()) <= 16)
            effectPresetFileCallback_({ EffectPresetFileAction::Operation::Load, selectedSlot() });
    });
    parts.effectSave.button.setEventCallback([this](const ItemEvent& event) {
        if (event.gesture == ItemGesture::Press && effectPresetFileCallback_ && model_.enabled && model_.structural
            && effectType(model_.values, selectedSlot()) > 0 && effectType(model_.values, selectedSlot()) <= 16)
            effectPresetFileCallback_({ EffectPresetFileAction::Operation::Save, selectedSlot() });
    });
    for (auto* child : std::initializer_list<juce::Component*> { &parts.inspectorPower, &parts.inspectorType,
                                                                &parts.effectLoad, &parts.effectSave })
        parts.inspectorHeader.addAndMakeVisible(*child);
    for (auto& knob : parts.bitcrusher)
    {
        knob.setEventCallback(forward);
        parts.inspectorBody.addChildComponent(knob);
    }
    for (auto& knob : parts.settings)
    {
        knob.setEventCallback(forward);
        parts.inspectorBody.addChildComponent(knob);
    }
    parts.inspectorBody.addAndMakeVisible(parts.title);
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

void EffectsPage::setStructureCallback(EffectStructureCallback callback)
{
    structureCallback_ = std::move(callback);
}

void EffectsPage::setChainFileCallback(EffectChainFileCallback callback)
{
    chainFileCallback_ = std::move(callback);
    update();
}

void EffectsPage::setEffectPresetFileCallback(EffectPresetFileCallback callback)
{
    effectPresetFileCallback_ = std::move(callback);
    update();
}

void EffectsPage::moveSlot(int from, int to)
{
    if (!structureCallback_ || !model_.enabled || !model_.structural || from == to || from < 0 || to < 0
        || from >= editorEffectSlotCount || to >= editorEffectSlotCount || effectType(model_.values, from) == 0)
        return;
    structureCallback_(EffectSlotMove { from, to });
    select(to);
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

Knob& EffectsPage::settingKnob(int index) noexcept
{
    return parts_->settings[static_cast<std::size_t>(std::clamp(index, 0, settingCount - 1))];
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
    // Parallel and Parallel with Feedback send each lane to the output. The other choices chain FX 1 into FX 2.
    const auto routing = juce::roundToInt(configuration.value);
    parts.flow.show(routing == 1 || routing == 3);
    parts.configuration.control.setModel(std::move(configuration));

    auto chainLoad = unavailableModel("effects.chain.load", chainLoadHelp(), "chain");
    chainLoad.enabled = enabled && model_.structural && static_cast<bool>(chainFileCallback_);
    chainLoad.help->notices.clear();
    if (!chainLoad.enabled)
    {
        chainLoad.help->value = "not available";
        if (chainFileCallback_)
            chainLoad.help->notices.push_back({ HelpNoticeKind::Unsupported, "This preset is read-only.",
                                                "Open an editable preset to load a chain." });
        else
            chainLoad.help->notices.push_back(chainFileNotice());
    }
    else
        chainLoad.help->value = "Load...";
    parts.chainLoad.control.setModel(std::move(chainLoad));
    auto chainSave = saveModel("effects.chain.save", "Save chain preset",
        enabled && static_cast<bool>(chainFileCallback_));
    auto chainSaveHelpModel = chainSaveHelp();
    if (!chainSave.enabled)
        chainSaveHelpModel.notices.push_back(chainFileNotice());
    parts.chainSave.show(std::move(chainSave), std::move(chainSaveHelpModel));

    for (int index = 0; index < gainCount; ++index)
    {
        auto gain = fieldModel(values, gainFields[static_cast<std::size_t>(index)],
                               gainLabels[static_cast<std::size_t>(index)], enabled);
        gain.id = gainIds[static_cast<std::size_t>(index)];
        gain.compact = false;
        gain.valueLine = true;
        parts.gains[static_cast<std::size_t>(index)].setComponentID(gain.id);
        parts.gains[static_cast<std::size_t>(index)].setModel(std::move(gain));
    }

    const auto selected = selectedSlot();
    const auto structural = model_.structural;
    for (int slot = 0; slot < editorEffectSlotCount; ++slot)
    {
        const auto type = effectType(values, slot);
        auto power = powerModel(values, slot, "Slot power", enabled);
        const auto on = power.value >= (power.minimum + power.maximum) * 0.5;
        parts.cards[static_cast<std::size_t>(slot)]->show(effectName(values, slot), type, on, slot == selected,
                                                          structural && enabled,
                                                          slotHelp(values, slot, type != 0, structural));
        parts.powers[static_cast<std::size_t>(slot)].control.setComponentID(power.id);
        parts.powers[static_cast<std::size_t>(slot)].control.setModel(std::move(power));
    }

    auto power = powerModel(values, selected, "Power", enabled);
    const auto selectedOn = power.value >= (power.minimum + power.maximum) * 0.5;
    power.id = inspectorPowerId;
    parts.inspectorPower.control.setComponentID(inspectorPowerId);
    parts.inspectorPower.control.setModel(std::move(power));
    const auto selectedType = effectType(values, selected);
    auto type = fieldModel(values, slotField(selected, "Type"), "Effect type", enabled);
    type.id = inspectorTypeId;
    if (structural)
    {
        const auto& spec = catalogSpec(slotField(selected, "Type"));
        type.readOnly = !fieldValue(values, spec).present || fieldValue(values, spec).presetLocked;
        if (type.help.has_value())
            type.help->notices.erase(std::remove_if(type.help->notices.begin(), type.help->notices.end(),
                                                    [](const HelpNotice& notice)
                                                    { return notice.kind == HelpNoticeKind::Unsupported; }),
                                     type.help->notices.end());
    }
    else if (type.help.has_value() && selectedType == 0)
        type.help->notices.push_back(emptySlotNotice());
    parts.inspectorType.control.setComponentID(inspectorTypeId);
    parts.inspectorType.control.setModel(std::move(type));
    parts.title.show(selectedType, effectName(values, selected), selectedOn);

    const auto owner = static_cast<bool>(effectPresetFileCallback_);
    const auto loaded = selectedType > 0 && selectedType <= 16;
    auto effectLoad = unavailableModel("effects.inspector.load", effectLoadHelp(), "effect");
    effectLoad.help->notices.clear();
    effectLoad.enabled = enabled && structural && owner && loaded;
    if (effectLoad.enabled)
        effectLoad.help->value = "Load...";
    else
        effectLoad.help->notices.push_back(effectFileNotice(owner, loaded, structural));
    parts.effectLoad.control.setModel(std::move(effectLoad));
    auto effectSave = saveModel("effects.inspector.save", "Save effect preset", enabled && structural && owner && loaded);
    auto effectSaveHelpModel = effectSaveHelp();
    if (!effectSave.enabled)
        effectSaveHelpModel.notices.push_back(effectFileNotice(owner, loaded, structural));
    parts.effectSave.show(std::move(effectSave), std::move(effectSaveHelpModel));

    // Preset format 2.0.11 has no display facts for these settings. The knobs show the stored decimal.
    const auto bitcrusher = selectedType == bitcrusherType;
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
        model.readOnly = !structural || found == values.end() || found->second.presetLocked;
        model.enabled = enabled;
        model.modulation = found != values.end() ? found->second.modulation : std::nullopt;
        model.help = bitcrusherHelp(id, index, model.exactText,
                                    found != values.end() ? found->second.notices : std::vector<HelpNotice> {},
                                    structural);
        auto& knob = parts.bitcrusher[static_cast<std::size_t>(index)];
        knob.setComponentID(id);
        knob.setModel(std::move(model));
        knob.setVisible(bitcrusher);
    }

    const auto settings = bitcrusher || selectedType == 0
                              ? std::vector<preset::EffectSetting> {}
                              : preset::effectSettings(static_cast<preset::EffectType>(selectedType));
    for (int index = 0; index < settingCount; ++index)
    {
        auto& knob = parts.settings[static_cast<std::size_t>(index)];
        if (index >= static_cast<int>(settings.size()))
        {
            knob.setVisible(false);
            continue;
        }
        const auto& setting = settings[static_cast<std::size_t>(index)];
        const auto id = slotField(selected, juce::String(setting.name));
        const auto found = values.find(id);
        const auto defaultValue = juce::String(setting.defaultValue).getDoubleValue();
        const auto raw = found != values.end() ? found->second.raw : defaultValue;
        ControlModel model;
        model.id = id;
        model.label = settingLabel(setting.name);
        model.minimum = setting.minimum;
        model.maximum = setting.maximum;
        model.step = setting.step;
        model.value = std::clamp(raw, model.minimum, model.maximum);
        model.defaultValue = std::clamp(defaultValue, model.minimum, model.maximum);
        model.valueText = found != values.end() && found->second.token.isNotEmpty()
                              ? found->second.token
                              : juce::String(raw, rawValueDecimals).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        model.exactText = model.valueText;
        model.readOnly = !structural || found == values.end() || found->second.presetLocked;
        model.enabled = enabled;
        model.modulation = found != values.end() ? found->second.modulation : std::nullopt;
        model.help = settingHelp(id, model.label, effectName(values, selected), model.exactText,
                                 found != values.end() ? found->second.notices : std::vector<HelpNotice> {},
                                 structural);
        knob.setComponentID(id);
        knob.setModel(std::move(model));
        knob.setVisible(true);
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
    parts.chain.place(parts.flow, rect(geometry::chainAndLanes));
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

        area.place(parts.powers[static_cast<std::size_t>(slot)], rect(geometry::loadedPower) + card.getPosition());
    }

    parts.inspector.place(parts.inspectorHeader, rect(geometry::inspectorHeader));
    parts.inspectorHeader.place(parts.inspectorPower, rect(geometry::inspectorPower));
    parts.inspectorHeader.place(parts.inspectorType, rect(geometry::inspectorType));
    parts.inspectorHeader.place(parts.effectLoad, rect(geometry::effectLoad));
    parts.inspectorHeader.place(parts.effectSave, rect(geometry::effectSave));
    parts.inspector.place(parts.inspectorBody, rect(geometry::inspectorBody));
    parts.inspectorBody.place(parts.title, rect(geometry::inspectorTitle));
    for (int index = 0; index < bitcrusherCount; ++index)
        parts.inspectorBody.place(parts.bitcrusher[static_cast<std::size_t>(index)],
                                  rect(geometry::bitcrusherKnobs[static_cast<std::size_t>(index)]));
    for (int index = 0; index < settingCount; ++index)
    {
        const auto column = index % geometry::settingColumns;
        const auto row = index / geometry::settingColumns;
        auto cell = geometry::settingCell;
        cell.x += column * geometry::settingStepX;
        cell.y += row * geometry::settingStepY;
        parts.inspectorBody.place(parts.settings[static_cast<std::size_t>(index)], rect(cell));
    }
}
} // namespace solstice::ui
