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

// The preset format has no clock or tempo field. The disabled controls give this reason.
const juce::String noClockField { "The preset file has no clock or tempo setting." };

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

/** A left or right arrow that steps a value. The button text is the accessible name. */
class ArrowButton final : public juce::Button
{
public:
    ArrowButton(const juce::String& id, const juce::String& label, bool next) : juce::Button(label), next_(next)
    {
        setComponentID(id);
        setTitle(label);
        setTooltip(label);
        setWantsKeyboardFocus(true);
        getProperties().set(controlKey, "Icon button");
    }

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto ink = !isEnabled() ? tokens::colour::disabledInk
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
class SegmentButton final : public juce::Button
{
public:
    SegmentButton(const juce::String& id, const juce::String& label) : juce::Button(label)
    {
        setComponentID(id);
        setTitle(label);
        setWantsKeyboardFocus(true);
        getProperties().set(controlKey, "Segment button");
    }

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        const auto enabled = isEnabled();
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
 * is the label, and the description is the shown value.
 */
class ValueText final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ValueText(const juce::String& id, const juce::String& label, const juce::String& type)
    {
        setComponentID(id);
        setTitle(label);
        setInterceptsMouseClicks(false, false);
        getProperties().set(controlKey, type);
    }

    void show(juce::String value, bool enabled)
    {
        if (value_ != value || enabled_ != enabled)
        {
            value_ = std::move(value);
            enabled_ = enabled;
            setDescription(value_);
            repaint();
        }
    }

    const juce::String& value() const noexcept { return value_; }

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
    ActionButton tap { "TAP", ActionButton::Variant::Secondary };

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
    parts.title.setRegion("Title", "Right");
    parts.title.addAndMakeVisible(parts.close);

    parts.clock.setRegion("Clock", "Left");
    parts.clock.caption("CLOCK", rect(geometry::clockCaption), juce::Justification::centredLeft);
    for (auto* segment : { &parts.external, &parts.internal })
    {
        segment->setEnabled(false);
        segment->setTooltip(noClockField);
        parts.clock.addAndMakeVisible(*segment);
    }
    parts.internal.setToggleState(true, juce::dontSendNotification);

    parts.tempo.setRegion("Tempo", "Right");
    parts.tempo.caption("TEMPO", rect(geometry::tempoCaption), juce::Justification::centred);
    parts.tempoValue.show("120 BPM", false);
    parts.tempoValue.setTooltip(noClockField);
    for (auto* arrow : { &parts.tempoPrevious, &parts.tempoNext })
    {
        arrow->setEnabled(false);
        arrow->setTooltip(noClockField);
    }
    parts.tempoField.addAndMakeVisible(parts.tempoPrevious);
    parts.tempoField.addAndMakeVisible(parts.tempoValue);
    parts.tempoField.addAndMakeVisible(parts.tempoNext);
    parts.tap.setComponentID("global.tap");
    parts.tap.getProperties().set(controlKey, "Button");
    parts.tap.setCompact(true);
    parts.tap.setEnabled(false);
    parts.tap.setTooltip(noClockField);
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

    const auto& octaveSpec = catalogSpec(octaveField);
    const auto octave = fieldValue(values, octaveSpec);
    const auto octaveModel = makeControlModel(octaveSpec, octave);
    const auto octaveEditable = enabled && fieldEditable(octaveSpec, octave);
    const auto shift = juce::roundToInt(octave.raw);
    parts.octaveValue.show(octaveModel.valueText, octaveEditable);
    parts.octavePrevious.setEnabled(octaveEditable && shift > juce::roundToInt(octaveModel.minimum));
    parts.octaveNext.setEnabled(octaveEditable && shift < juce::roundToInt(octaveModel.maximum));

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
    parts.voiceCount.control.setChoices({ { countText, count.value } });
    parts.voiceCount.control.setComponentID(voiceCountField);
    parts.voiceCount.control.setModel(std::move(count));

    // Equator2 shows the voice count in Poly and dims the portamento controls. A mono mode hides the count.
    const auto poly = voiceMode(values) == polyVoiceMode;
    parts.voiceCount.setVisible(poly);

    auto time = fieldModel(values, portamentoTimeField, "Time", enabled && !poly);
    parts.time.setComponentID(portamentoTimeField);
    parts.time.setModel(std::move(time));
    auto sync = fieldModel(values, portamentoSyncField, "TIME SYNC", enabled && !poly);
    parts.sync.control.setComponentID(portamentoSyncField);
    parts.sync.control.setModel(std::move(sync));

    resized();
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
