#include "panels/GlobalPanel.h"

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/Icons.h"
#include "components/Knob.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"
#include "schema/ControlValue.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace solstice::ui
{
namespace
{
using tokens::canvas::Bounds;
namespace geometry = tokens::canvas::global;

// The layout contract reads these component properties. A region names the card group of its controls.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
// The control type of a control whose class has more than one use.
const juce::Identifier controlKey { "solstice.control" };
// The schema IDs that a component shows in place of a value control, one ID on each line.
const juce::Identifier fieldsKey { "solstice.fields" };

constexpr int modeCount { 3 };
constexpr int adjustmentCount { 3 };
constexpr int polyVoiceMode { 0 };

const juce::String octaveField { "Octave Shift" };
const juce::String voiceModeField { "Voice Mode" };
const juce::String voiceCountField { "Voice Count" };
const juce::String portamentoTimeField { "Portamento Duration" };
const juce::String portamentoSyncField { "Portamento Sync" };
const std::array<const char*, adjustmentCount> adjustmentFields { "Fine Tune", "Transpose", "Preset Level" };
const std::array<const char*, adjustmentCount> adjustmentLabels { "Fine", "Coarse", "Level" };
const std::array<const char*, modeCount> modeFields { "Voice Mode", "Effect Modulation Mode",
                                                      "Slide Absolute To Relative Mode Enabled" };
const std::array<const char*, modeCount> modeLabels { "VOICE MODE", "FX MOD", "PRESET SLIDE MODE" };

juce::String dash()
{
    return juce::String::fromUTF8("\xe2\x80\x94");
}

juce::Rectangle<int> rect(Bounds bounds)
{
    return canvasRectangle(bounds);
}

const ControlSpec& catalogSpec(const juce::String& id)
{
    const auto* spec = findControl(id.toStdString());
    jassert(spec != nullptr);
    return *spec;
}

// The model of a schema field with a card label and the enabled state of the panel.
ControlModel fieldModel(const ControlValues& values, const juce::String& id, const juce::String& label, bool enabled)
{
    const auto& spec = catalogSpec(id);
    auto model = makeControlModel(spec, fieldValue(values, spec));
    model.label = label;
    model.compact = true;
    model.enabled = model.enabled && enabled;
    return model;
}

std::vector<SelectorChoice> fieldChoices(const ControlSpec& spec)
{
    std::vector<SelectorChoice> result;
    for (const auto& choice : spec.choices)
        result.push_back({ specText(choice.label), specText(choice.raw).getDoubleValue() });
    return result;
}

int voiceMode(const ControlValues& values)
{
    const auto& spec = catalogSpec(voiceModeField);
    const auto field = fieldValue(values, spec);
    return juce::roundToInt(field.raw);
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

    void setRegion(const juce::String& region, const juce::String& side)
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, dash());
        values.set(pageKey, "Global");
    }

    // Puts a child at a canvas rectangle. A child area keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* area = dynamic_cast<Area*>(&child))
            area->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCanvas(juce::Rectangle<int> canvas) { canvas_ = canvas; }

    void caption(juce::String text, juce::Rectangle<int> canvas, juce::Justification justification,
                 const tokens::TypeRole& role = tokens::type::status)
    {
        captions_.push_back({ std::move(text), canvas, justification, &role });
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        if (fill_ == Fill::Tile)
            drawTileFrame(graphics, area);
        else if (fill_ == Fill::Well)
            drawInsetFrame(graphics, area);

        for (const auto& item : captions_)
            drawText(graphics, item.text, item.canvas - canvas_.getPosition(), *item.role, item.justification);
    }

private:
    struct Caption
    {
        juce::String text;
        juce::Rectangle<int> canvas;
        juce::Justification justification;
        const tokens::TypeRole* role;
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

/**
 * Adds the unavailable state to a button. An unavailable button stays
 * enabled, because JUCE gives no keyboard focus to a disabled component. The
 * pointer, Tab, and F1 can then reach its help. It ignores clicks and keys and
 * gives an accessibility handler with no press action.
 */
template <typename Base>
class Guarded : public Base
{
public:
    using Base::Base;

    void setAvailable(bool available)
    {
        if (available_ == available)
            return;
        available_ = available;
        this->invalidateAccessibilityHandler();
        this->repaint();
    }

    bool available() const noexcept { return available_; }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (available_)
            Base::mouseDown(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (available_)
            Base::mouseDrag(event);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (available_)
            Base::mouseUp(event);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        return available_ && Base::keyPressed(key);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        if (available_)
            return Base::createAccessibilityHandler();
        // The handler keeps the title and the help description of the button.
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

private:
    bool available_ { true };
};

class HelpButton : public juce::Button, public SettableHelpTarget
{
public:
    using juce::Button::Button;
};

/** A left or right arrow that steps a value. The button text is the accessible name. */
class ArrowButton final : public Guarded<HelpButton>
{
public:
    ArrowButton(const juce::String& id, const juce::String& label, bool next) : Guarded<HelpButton>(label), next_(next)
    {
        setComponentID(id);
        setTitle(label);
        setWantsKeyboardFocus(true);
        getProperties().set(controlKey, "Icon button");
    }

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto ink = !available() ? tokens::colour::disabledInk
                                      : (over || down ? tokens::colour::primaryInk : tokens::colour::secondaryInk);
        juce::Path arrow;
        if (next_)
            arrow.addTriangle(area.getTopLeft(), area.getBottomLeft(), { area.getRight(), area.getCentreY() });
        else
            arrow.addTriangle(area.getTopRight(), area.getBottomRight(), { area.getX(), area.getCentreY() });
        graphics.setColour(colour(ink));
        graphics.fillPath(arrow);

        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, area, false);
    }

private:
    bool next_;
};

/** One button of a two-button segment, for example EXTERNAL and INTERNAL. */
class SegmentButton final : public Guarded<HelpButton>
{
public:
    SegmentButton(const juce::String& id, const juce::String& label) : Guarded<HelpButton>(label)
    {
        setComponentID(id);
        setTitle(label);
        setWantsKeyboardFocus(true);
        getProperties().set(controlKey, "Segment button");
    }

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        const auto enabled = available();
        const auto selected = getToggleState();
        const auto area = getLocalBounds().toFloat();
        const auto fill = selected ? tokens::colour::selected
                                   : (enabled && (over || down) ? tokens::colour::raisedControl
                                                                : tokens::colour::controlWell);
        graphics.setColour(colour(fill));
        graphics.fillRoundedRectangle(area.reduced(tokens::size::hairline), tokens::size::controlRadius);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::controlRadius,
                                      tokens::size::hairline);
        const auto ink = !enabled && !selected ? tokens::colour::disabledInk
                                               : (selected ? tokens::colour::primaryInk : tokens::colour::secondaryInk);
        drawText(graphics, getButtonText(), getLocalBounds(), tokens::type::compactButton, colour(ink),
                 juce::Justification::centred);

        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, area, false);
    }
};

/**
 * The value text between two arrows, for example 120 BPM or 0 Oct. The title
 * is the label. The description is the shown value and then the help text.
 * The text takes the pointer, so a hover shows its help. The tempo field can
 * also send a drag value.
 */
class ValueText final : public juce::Component, public SettableHelpTarget
{
public:
    ValueText(const juce::String& id, const juce::String& label, const juce::String& type)
    {
        setComponentID(id);
        setTitle(label);
        setInterceptsMouseClicks(true, false);
        getProperties().set(controlKey, type);
    }

    void show(juce::String value, bool enabled, const std::optional<HelpModel>& help)
    {
        setHelpModel(help);
        // A static text has no value property, so the description starts with the shown value.
        setDescription(help.has_value() ? (value + "\n" + descriptionText(*help)).trim() : value);
        if (value_ != value || enabled_ != enabled)
        {
            value_ = std::move(value);
            enabled_ = enabled;
            repaint();
        }
    }

    const juce::String& value() const noexcept { return value_; }

    void setDragValue(double value, std::function<void(double)> callback)
    {
        dragValue_ = value;
        dragCallback_ = std::move(callback);
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (dragCallback_)
            dragStart_ = dragValue_;
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragCallback_ && event.mods.isLeftButtonDown())
            dragCallback_(dragStart_ - event.getDistanceFromDragStartY() / static_cast<double>(tokens::space::xs));
    }

    void paint(juce::Graphics& graphics) override
    {
        drawText(graphics, value_, getLocalBounds(), tokens::type::controlValue,
                 colour(enabled_ ? tokens::colour::primaryInk : tokens::colour::disabledInk),
                 juce::Justification::centred);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::String value_;
    bool enabled_ { true };
    double dragValue_ { 0.0 };
    double dragStart_ { 0.0 };
    std::function<void(double)> dragCallback_;
};

/** Centres a toggle box with no label in its frame. The toggle keeps its label as the accessible name. */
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
        control.setBounds(getLocalBounds().withSizeKeepingCentre(tokens::size::checkboxSize, control.preferredHeight()));
    }

    Toggle control { Toggle::Style::Checkbox };
};

/** TAP. When it is unavailable, it draws the disabled colors of a secondary ActionButton. */
class TapButton final : public Guarded<ActionButton>
{
public:
    TapButton() : Guarded<ActionButton>("TAP", ActionButton::Variant::Secondary) {}

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        if (available())
        {
            ActionButton::paintButton(graphics, over, down);
            return;
        }
        getLookAndFeel().drawButtonBackground(graphics, *this, findColour(juce::TextButton::buttonColourId), false, false);
        drawText(graphics, getButtonText(), getLocalBounds(), buttonRole(*this), colour(tokens::colour::disabledInk),
                 juce::Justification::centred);
    }
};

// Standalone editing is unavailable when another engine owns the clock.
HelpNotice noClockNotice()
{
    return { HelpNoticeKind::Unsupported,
             "Standalone clock editing is unavailable for this engine.", "Select the Solstice engine in standalone." };
}

HelpNotice externalClockNotice()
{
    return { HelpNoticeKind::Unsupported, "EXTERNAL is unavailable in standalone.", "Use INTERNAL." };
}

HelpNotice polyNotice()
{
    return { HelpNoticeKind::DisabledDependency, "In Poly, each note has its own voice, so notes do not glide.",
             "Set VOICE MODE to Mono Retrigger or Mono Legato." };
}

HelpNotice octaveEndNotice(bool next)
{
    return next ? HelpNotice { HelpNoticeKind::DisabledDependency, "OCTAVE SWITCH is at its highest value.",
                               "Use Previous octave to move down." }
                : HelpNotice { HelpNoticeKind::DisabledDependency, "OCTAVE SWITCH is at its lowest value.",
                               "Use Next octave to move up." };
}

// The help of a field model from makeControlModel, with the shown value and the notices that the panel adds.
std::optional<HelpModel> fieldHelp(const ControlModel& model, const std::vector<HelpNotice>& notices = {})
{
    auto help = model.help;
    if (!help.has_value())
        return help;
    if (!help->value.has_value() && model.valueText.isNotEmpty())
        help->value = model.valueText;
    help->notices.insert(help->notices.end(), notices.begin(), notices.end());
    return help;
}
} // namespace

struct GlobalPanel::Parts
{
    Area card { Area::Fill::Tile };
    Area title;
    IconButton close;

    Area clock;
    SegmentButton external { "global.clock.external", "EXTERNAL" };
    SegmentButton internal { "global.clock.internal", "INTERNAL" };
    Area tempo;
    Area tempoField { Area::Fill::Well };
    ArrowButton tempoPrevious { "global.tempo.previous", "Previous tempo", false };
    ValueText tempoValue { "global.tempo", "TEMPO", "Draggable value" };
    ArrowButton tempoNext { "global.tempo.next", "Next tempo", true };
    TapButton tap;

    Area octave;
    Area octaveField { Area::Fill::Well };
    ArrowButton octavePrevious { "global.octave.previous", "Previous octave", false };
    ValueText octaveValue { "global.octave", "OCTAVE SWITCH", "Read-only value" };
    ArrowButton octaveNext { "global.octave.next", "Next octave", true };
    Area adjustments;
    std::array<Knob, adjustmentCount> knobs;

    Area modes;
    std::array<SelectorFrame, modeCount> selectors;
    SelectorFrame voiceCount;

    Area portamento;
    std::array<Area, 2> portamentoGroups { Area { Area::Fill::Well }, Area { Area::Fill::Well } };
    Knob time;
    ToggleFrame sync;
};

GlobalPanel::GlobalPanel() : parts_(std::make_unique<Parts>())
{
    setTitle("Global preset settings");
    // The panel is a focus container, so Tab and Shift+Tab stay in the modal card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    auto& parts = *parts_;
    const auto forward = [this](const ControlEvent& event) { send(event); };

    // A click on the card does not go through to the panel, so only a click outside the card closes it.
    parts.card.setInterceptsMouseClicks(true, true);
    parts.card.caption("GLOBAL PRESET SETTINGS", rect(geometry::title).withTrimmedLeft(tokens::space::sm),
                       juce::Justification::centredLeft, tokens::type::sectionTitle);

    IconButtonModel close;
    close.id = "global.close";
    close.label = "Close";
    close.icon = Icon::Close;
    close.framed = false;
    close.compact = true;
    parts.close.setModel(close);
    parts.close.setEventCallback([this](const ItemEvent&) { requestClose(); });
    attachHelp(parts.close, catalogHelp("global.close"));
    parts.title.setRegion("Title", "Right");
    parts.title.addAndMakeVisible(parts.close);

    parts.clock.setRegion("Clock", "Left");
    parts.clock.caption("CLOCK", rect(geometry::clockCaption), juce::Justification::centredLeft);
    for (auto* segment : { &parts.external, &parts.internal })
    {
        segment->setAvailable(false);
        parts.clock.addAndMakeVisible(*segment);
    }
    parts.internal.onClick = [this] { sendClock(GlobalClockAction::SelectInternal); };
    parts.external.onClick = [this] { sendClock(GlobalClockAction::SelectExternal); };

    parts.tempo.setRegion("Tempo", "Right");
    parts.tempo.caption("TEMPO", rect(geometry::tempoCaption), juce::Justification::centred);
    parts.tempoPrevious.onClick = [this] { sendClock(GlobalClockAction::PreviousTempo); };
    parts.tempoNext.onClick = [this] { sendClock(GlobalClockAction::NextTempo); };
    parts.tempoField.addAndMakeVisible(parts.tempoPrevious);
    parts.tempoField.addAndMakeVisible(parts.tempoValue);
    parts.tempoField.addAndMakeVisible(parts.tempoNext);
    parts.tap.setComponentID("global.tap");
    parts.tap.getProperties().set(controlKey, "Button");
    parts.tap.setCompact(true);
    parts.tap.onClick = [this] { sendClock(GlobalClockAction::Tap); };
    parts.tempo.addAndMakeVisible(parts.tempoField);
    parts.tempo.addAndMakeVisible(parts.tap);

    parts.octave.setRegion("Octave switch", "Left");
    parts.octave.caption("OCTAVE SWITCH", rect(geometry::octaveCaption), juce::Justification::centred);
    parts.octaveValue.getProperties().set(fieldsKey, octaveField);
    parts.octavePrevious.onClick = [this] { stepOctave(-1); };
    parts.octaveNext.onClick = [this] { stepOctave(1); };
    parts.octaveField.addAndMakeVisible(parts.octavePrevious);
    parts.octaveField.addAndMakeVisible(parts.octaveValue);
    parts.octaveField.addAndMakeVisible(parts.octaveNext);
    parts.octave.addAndMakeVisible(parts.octaveField);

    parts.adjustments.setRegion("Preset adjustments", "Right");
    parts.adjustments.caption("PRESET ADJUSTMENTS", rect(geometry::adjustmentsCaption), juce::Justification::centredLeft);
    for (auto& knob : parts.knobs)
    {
        knob.setEventCallback(forward);
        parts.adjustments.addAndMakeVisible(knob);
    }

    parts.modes.setRegion("Modes", "Full");
    for (int index = 0; index < modeCount; ++index)
    {
        auto& selector = parts.selectors[static_cast<std::size_t>(index)];
        const auto box = rect(geometry::modeSelectors[static_cast<std::size_t>(index)]);
        parts.modes.caption(modeLabels[static_cast<std::size_t>(index)],
                            box.withY(geometry::modeCaptionY).withHeight(tokens::type::status.lineHeight),
                            juce::Justification::centredLeft);
        selector.control.setChoices(fieldChoices(catalogSpec(modeFields[static_cast<std::size_t>(index)])));
        selector.control.setEventCallback(forward);
        parts.modes.addAndMakeVisible(selector);
    }
    parts.modes.addAndMakeVisible(parts.voiceCount);

    parts.portamento.setCanvas(rect(geometry::portamentoRow));
    for (std::size_t index = 0; index < parts.portamentoGroups.size(); ++index)
    {
        auto& group = parts.portamentoGroups[index];
        group.setRegion("Portamento", index == 0 ? "Left" : "Right");
        parts.portamento.addAndMakeVisible(group);
    }
    parts.portamentoGroups[0].caption("PORTAMENTO", rect(geometry::portamentoCaption), juce::Justification::centredLeft);
    parts.portamentoGroups[1].caption("TIME SYNC", rect(geometry::syncCaption), juce::Justification::centredLeft);
    parts.time.setEventCallback(forward);
    parts.sync.control.setEventCallback(forward);
    parts.portamentoGroups[0].addAndMakeVisible(parts.time);
    parts.portamentoGroups[1].addAndMakeVisible(parts.sync);

    // The Close button is the first child, so the focus goes to it when the panel opens.
    for (auto* row : std::initializer_list<juce::Component*> { &parts.title, &parts.clock, &parts.tempo, &parts.octave,
                                                              &parts.adjustments, &parts.modes, &parts.portamento })
        parts.card.addAndMakeVisible(*row);
    addAndMakeVisible(parts.card);
    update();
}

GlobalPanel::~GlobalPanel() = default;

void GlobalPanel::setModel(GlobalPanelModel model)
{
    model_ = std::move(model);
    update();
}

void GlobalPanel::setControlCallback(ControlEventCallback callback)
{
    controlCallback_ = std::move(callback);
}

void GlobalPanel::setClockCallback(std::function<void(const GlobalClockEvent&)> callback)
{
    clockCallback_ = std::move(callback);
}

void GlobalPanel::setCloseCallback(std::function<void()> callback)
{
    closeCallback_ = std::move(callback);
}

void GlobalPanel::requestClose()
{
    if (closeCallback_)
        closeCallback_();
}

IconButton& GlobalPanel::closeButton() noexcept
{
    return parts_->close;
}

juce::Component& GlobalPanel::card() noexcept
{
    return parts_->card;
}

juce::Rectangle<int> GlobalPanel::cardBounds() const
{
    return parts_->card.getBounds();
}

void GlobalPanel::send(const ControlEvent& event) const
{
    if (controlCallback_ && model_.enabled)
        controlCallback_(event);
}

void GlobalPanel::sendClock(GlobalClockAction action, double tempo) const
{
    const auto select = action == GlobalClockAction::SelectExternal || action == GlobalClockAction::SelectInternal;
    if (clockCallback_ && (select ? model_.sourceSelectable : model_.clockAvailable)
        && (action != GlobalClockAction::PreviousTempo || model_.tempoBpm > 30.0)
        && (action != GlobalClockAction::NextTempo || model_.tempoBpm < 240.0))
        clockCallback_({ action, tempo });
}

void GlobalPanel::stepOctave(int delta) const
{
    const auto& spec = catalogSpec(octaveField);
    const auto field = fieldValue(model_.values, spec);
    if (!fieldEditable(spec, field))
        return;
    const auto model = makeControlModel(spec, field);
    const auto next = std::clamp(juce::roundToInt(field.raw) + delta, juce::roundToInt(model.minimum),
                                 juce::roundToInt(model.maximum));
    if (next != juce::roundToInt(field.raw))
        send({ octaveField, ControlGesture::Commit, static_cast<double>(next) });
}

void GlobalPanel::update()
{
    auto& parts = *parts_;
    const auto& values = model_.values;
    const auto enabled = model_.enabled;
    const auto clock = model_.clockAvailable;
    const auto tempo = std::isfinite(model_.tempoBpm) ? std::clamp(model_.tempoBpm, 30.0, 240.0) : 120.0;
    const auto tempoText = model_.external ? juce::String("DAW") : juce::String(static_cast<int>(tempo)) + " BPM";
    std::vector<HelpNotice> clockNotices;
    if (!model_.sourceSelectable && !clock)
        clockNotices.push_back(noClockNotice());
    attachHelp(parts.internal, catalogHelp("global.clock", std::nullopt, clockNotices));
    attachHelp(parts.external, catalogHelp("global.clock", std::nullopt,
        !model_.sourceSelectable && clock ? std::vector { externalClockNotice() } : clockNotices));
    parts.internal.setAvailable(model_.sourceSelectable || clock);
    parts.external.setAvailable(model_.sourceSelectable);
    parts.internal.setToggleState(!model_.external, juce::dontSendNotification);
    parts.external.setToggleState(model_.external, juce::dontSendNotification);
    if (model_.external)
        clockNotices.push_back({ HelpNoticeKind::DisabledDependency, "The DAW sets the tempo.",
                                 "Select INTERNAL to set the tempo or use TAP." });
    const auto tempoHelp = catalogHelp("global.tempo", tempoText, clockNotices);
    parts.tempoValue.show(tempoText, clock, tempoHelp);
    parts.tempoValue.setDragValue(tempo, clock ? std::function<void(double)> {
        [this](double value) { sendClock(GlobalClockAction::SetTempo, value); } } : std::function<void(double)> {});
    parts.tempoPrevious.setAvailable(clock && tempo > 30.0);
    parts.tempoNext.setAvailable(clock && tempo < 240.0);
    attachHelp(parts.tempoPrevious, tempoHelp);
    attachHelp(parts.tempoNext, tempoHelp);
    parts.tap.setAvailable(clock);
    attachHelp(parts.tap, catalogHelp("global.tap", std::nullopt, clockNotices));

    const auto& octaveSpec = catalogSpec(octaveField);
    const auto octave = fieldValue(values, octaveSpec);
    const auto octaveModel = makeControlModel(octaveSpec, octave);
    const auto octaveEditable = enabled && fieldEditable(octaveSpec, octave);
    const auto shift = juce::roundToInt(octave.raw);
    const auto atLowest = shift <= juce::roundToInt(octaveModel.minimum);
    const auto atHighest = shift >= juce::roundToInt(octaveModel.maximum);
    parts.octaveValue.show(octaveModel.valueText, octaveEditable, fieldHelp(octaveModel));
    parts.octavePrevious.setAvailable(octaveEditable && !atLowest);
    parts.octaveNext.setAvailable(octaveEditable && !atHighest);
    // An arrow at the end of the range gives the end as its reason. A locked or disabled field gives only its own notices.
    attachHelp(parts.octavePrevious,
               fieldHelp(octaveModel, octaveEditable && atLowest ? std::vector { octaveEndNotice(false) }
                                                                 : std::vector<HelpNotice> {}));
    attachHelp(parts.octaveNext, fieldHelp(octaveModel, octaveEditable && atHighest ? std::vector { octaveEndNotice(true) }
                                                                                     : std::vector<HelpNotice> {}));

    for (int index = 0; index < adjustmentCount; ++index)
    {
        const auto id = juce::String(adjustmentFields[static_cast<std::size_t>(index)]);
        auto& knob = parts.knobs[static_cast<std::size_t>(index)];
        knob.setComponentID(id);
        knob.setModel(fieldModel(values, id, adjustmentLabels[static_cast<std::size_t>(index)], enabled));
    }

    for (int index = 0; index < modeCount; ++index)
    {
        const auto id = juce::String(modeFields[static_cast<std::size_t>(index)]);
        auto& selector = parts.selectors[static_cast<std::size_t>(index)].control;
        selector.setComponentID(id);
        selector.setModel(fieldModel(values, id, modeLabels[static_cast<std::size_t>(index)], enabled));
    }

    // The voice count is read-only. Its one choice shows the stored count.
    const auto& countSpec = catalogSpec(voiceCountField);
    auto count = fieldModel(values, voiceCountField, "Voice count", enabled);
    const auto countText = juce::String(formatDisplayValue(countSpec, count.value));
    count.valueText = countText;
    // The help gives the same count that the box shows.
    if (count.help.has_value())
        count.help->value = countText;
    parts.voiceCount.control.setChoices({ { countText, count.value } });
    parts.voiceCount.control.setComponentID(voiceCountField);
    parts.voiceCount.control.setModel(std::move(count));

    // Equator2 shows the voice count in Poly and dims the portamento controls. A mono mode hides the count.
    const auto poly = voiceMode(values) == polyVoiceMode;
    parts.voiceCount.setVisible(poly);

    auto time = fieldModel(values, portamentoTimeField, "Time", enabled && !poly);
    auto sync = fieldModel(values, portamentoSyncField, "TIME SYNC", enabled && !poly);
    // Poly is the reason only when the page and the field accept edits. Otherwise the owner notices give the reason.
    for (auto* model : { &time, &sync })
    {
        const auto& spec = catalogSpec(model->id);
        if (poly && enabled && fieldEditable(spec, fieldValue(values, spec)) && model->help.has_value())
            model->help->notices.push_back(polyNotice());
    }
    parts.time.setComponentID(portamentoTimeField);
    parts.time.setModel(std::move(time));
    parts.sync.control.setComponentID(portamentoSyncField);
    parts.sync.control.setModel(std::move(sync));

    resized();
}

std::optional<HelpModel> GlobalPanel::helpModel() const
{
    return catalogHelp("dialog.global");
}

void GlobalPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
}

void GlobalPanel::resized()
{
    auto& parts = *parts_;
    const auto card = rect(geometry::card);
    parts.card.setCanvas(card);
    parts.card.setBounds(card);

    parts.card.place(parts.title, rect(geometry::title));
    parts.title.place(parts.close, rect(geometry::close));

    const auto segments = geometry::clockSegments;
    parts.card.place(parts.clock, rect(geometry::clockCaption).getUnion(rect(segments[0])).getUnion(rect(segments[1])));
    parts.clock.place(parts.external, rect(segments[0]));
    parts.clock.place(parts.internal, rect(segments[1]));

    parts.card.place(parts.tempo,
                     rect(geometry::tempoCaption).getUnion(rect(geometry::tempoField)).getUnion(rect(geometry::tap)));
    parts.tempo.place(parts.tempoField, rect(geometry::tempoField));
    parts.tempoField.place(parts.tempoPrevious, rect(geometry::tempoPrevious));
    parts.tempoField.place(parts.tempoValue, { geometry::tempoPrevious.x + geometry::tempoPrevious.width,
                                               geometry::tempoField.y,
                                               geometry::tempoNext.x - geometry::tempoPrevious.x
                                                   - geometry::tempoPrevious.width,
                                               geometry::tempoField.height });
    parts.tempoField.place(parts.tempoNext, rect(geometry::tempoNext));
    parts.tempo.place(parts.tap, rect(geometry::tap));

    parts.card.place(parts.octave, rect(geometry::octaveCaption).getUnion(rect(geometry::octaveField)));
    parts.octave.place(parts.octaveField, rect(geometry::octaveField));
    parts.octaveField.place(parts.octavePrevious, rect(geometry::octavePrevious));
    parts.octaveField.place(parts.octaveValue, { geometry::octavePrevious.x + geometry::octavePrevious.width,
                                                 geometry::octaveField.y,
                                                 geometry::octaveNext.x - geometry::octavePrevious.x
                                                     - geometry::octavePrevious.width,
                                                 geometry::octaveField.height });
    parts.octaveField.place(parts.octaveNext, rect(geometry::octaveNext));

    // The knob text line is under the measured dial, so each knob is as high as its own layout.
    auto adjustments = rect(geometry::adjustmentsCaption);
    for (int index = 0; index < adjustmentCount; ++index)
    {
        auto& knob = parts.knobs[static_cast<std::size_t>(index)];
        adjustments = adjustments.getUnion(
            rect(geometry::adjustmentKnobs[static_cast<std::size_t>(index)]).withHeight(knob.preferredHeight()));
    }
    parts.card.place(parts.adjustments, adjustments);
    for (int index = 0; index < adjustmentCount; ++index)
    {
        auto& knob = parts.knobs[static_cast<std::size_t>(index)];
        parts.adjustments.place(knob, rect(geometry::adjustmentKnobs[static_cast<std::size_t>(index)])
                                          .withHeight(knob.preferredHeight()));
    }

    parts.card.place(parts.modes, rect(geometry::modesRow));
    for (int index = 0; index < modeCount; ++index)
        parts.modes.place(parts.selectors[static_cast<std::size_t>(index)],
                          rect(geometry::modeSelectors[static_cast<std::size_t>(index)]));
    parts.modes.place(parts.voiceCount, rect(geometry::voiceCount));

    parts.card.place(parts.portamento, rect(geometry::portamentoRow));
    for (std::size_t index = 0; index < parts.portamentoGroups.size(); ++index)
        parts.portamento.place(parts.portamentoGroups[index], rect(geometry::portamentoGroups[index]));
    parts.portamentoGroups[0].place(parts.time, rect(geometry::portamentoTime).withHeight(parts.time.preferredHeight()));
    parts.portamentoGroups[1].place(parts.sync, rect(geometry::sync));
}

void GlobalPanel::mouseDown(const juce::MouseEvent& event)
{
    if (event.eventComponent == this && !parts_->card.getBounds().contains(event.getPosition()))
        requestClose();
}

bool GlobalPanel::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control in the card comes here, because a control without a drag does not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        requestClose();
        return true;
    }

    return false;
}
} // namespace solstice::ui
