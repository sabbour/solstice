#include "panels/LowerWorkspace.h"

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/HelpModel.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/LfoGraph.h"
#include "components/PianoKeyboard.h"
#include "components/SearchField.h"
#include "components/SegmentedSelector.h"
#include "components/TextLine.h"
#include "components/Toggle.h"
#include "components/VerticalSlider.h"
#include "components/XyPad.h"
#include "panels/ControlFactory.h"
#include "panels/PerformancePanel.h"
#include "panels/SourceParts.h"
#include "schema/ControlValue.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace solstice::ui
{
namespace
{
using tokens::canvas::Bounds;
namespace geometry = tokens::canvas::lower;

constexpr int macroX { 3 };
constexpr int macroY { 4 };
constexpr int envelopeCount { editorEnvelopeCount };
constexpr int lfoCount { 5 };
constexpr int multiModCount { 2 };
constexpr int mathCount { 4 };
constexpr int randomCount { 5 };
constexpr int squareCount { 4 };

// The layout contract reads these component properties. A region names the panel and the group of its controls.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
// The control type of a control whose class has more than one use, for example a source tab.
const juce::Identifier controlKey { "solstice.control" };
// A graph with named handles, for example the LOOP START handle of a Multi-mod.
const juce::Identifier handlesKey { "solstice.handles" };
// The schema IDs that a graph or a group shows in place of a value control, one ID on each line.
const juce::Identifier fieldsKey { "solstice.fields" };
// True on the tab or dot of the active modulation source.
const juce::Identifier activeKey { "solstice.active" };

juce::String dash()
{
    return juce::String::fromUTF8("\xe2\x80\x94");
}

juce::Rectangle<int> rect(Bounds bounds)
{
    return canvasRectangle(bounds);
}

// A rectangle with offsets from the left and top edges of its panel or row moved to that panel or row.
juce::Rectangle<int> offset(Bounds bounds, int x, int y = 0)
{
    return rect(bounds).translated(x, y);
}

// One of a row of repeated items.
juce::Rectangle<int> repeat(Bounds first, int index, int stepX, int stepY = 0)
{
    return rect(first).translated(stepX * index, stepY * index);
}

const ControlSpec* catalogSpec(const juce::String& id)
{
    return findControl(id.toStdString());
}

juce::String percentText(double value)
{
    return juce::String(juce::roundToInt(value * 100.0)) + "%";
}

juce::String signedPercent(double value)
{
    return juce::String(juce::roundToInt(value * 100.0) > 0 ? "+" : "") + percentText(value);
}

juce::String envelopeSection(int index)
{
    return index == 0 ? juce::String("Amp Envelope") : "Envelope " + juce::String(index + 1);
}

juce::String envelopeName(int index)
{
    return index == 0 ? juce::String("AMP ENV") : "ENV " + juce::String(index + 1);
}

juce::String lfoName(int index)
{
    return index < lfoCount ? "LFO " + juce::String(index + 1) : "MULTI-MOD " + juce::String(index - lfoCount + 1);
}

// The label of a choice in a spec, or the raw token if the value matches no choice.
juce::String choiceText(const ControlValues& values, const juce::String& id)
{
    const auto* spec = catalogSpec(id);
    if (spec == nullptr)
        return {};
    const auto field = fieldValue(values, *spec);
    if (!field.present)
        return {};
    if (const auto* choice = findChoice(*spec, field.raw))
        return specText(choice->label);
    return field.token.isNotEmpty() ? field.token : juce::String(formatRawToken(*spec, field.raw));
}

/**
 * A transparent container at a canvas rectangle. A region box carries the
 * region, side, occurrence, and page of the layout contract. A panel box draws
 * the tile frame and its captions.
 */
class Box : public juce::Component, public SettableHelpTarget
{
public:
    enum class Fill
    {
        None,
        Tile,
        Well
    };

    explicit Box(Fill fill = Fill::None) : fill_(fill)
    {
        setInterceptsMouseClicks(false, true);
    }

    void setRegion(const juce::String& region, const juce::String& side, const juce::String& occurrence = dash(),
                   const juce::String& page = "Lower workspace")
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, occurrence);
        values.set(pageKey, page);
    }

    // Puts a child at a canvas rectangle. A child box keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* box = dynamic_cast<Box*>(&child))
            box->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCanvasOrigin(juce::Rectangle<int> canvas) { canvas_ = canvas; }
    juce::Rectangle<int> canvas() const noexcept { return canvas_; }

    void clearCaptions() { captions_.clear(); }

    void caption(juce::String text, juce::Rectangle<int> canvas, const tokens::TypeRole& role,
                 juce::Justification justification = juce::Justification::centredLeft)
    {
        captions_.push_back({ std::move(text), canvas, role, justification });
        repaint();
    }

    void setSelected(bool selected)
    {
        if (selected_ != selected)
        {
            selected_ = selected;
            repaint();
        }
    }

    // A click on the box background runs the function. A child control keeps its own clicks.
    void setPressAction(std::function<void()> action)
    {
        press_ = std::move(action);
        setInterceptsMouseClicks(press_ != nullptr || context_ != nullptr, true);
    }

    // A right-click on the box background runs the function instead of the press action.
    void setContextAction(std::function<void()> action)
    {
        context_ = std::move(action);
        setInterceptsMouseClicks(press_ != nullptr || context_ != nullptr, true);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.eventComponent != this)
            return;
        if (event.mods.isPopupMenu() && context_)
            context_();
        else if (press_)
            press_();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        if (fill_ == Fill::Tile)
            drawTileFrame(graphics, area);
        else if (fill_ == Fill::Well)
            drawInsetFrame(graphics, area);

        // The selected expression curve gets a stronger outline, so the selection does not rely on color alone.
        if (selected_)
        {
            graphics.setColour(colour(tokens::colour::caption));
            graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::insetRadius,
                                          tokens::size::hairline);
        }

        for (const auto& item : captions_)
            drawText(graphics, item.text, item.canvas - canvas_.getPosition(), item.role, item.justification);
    }

private:
    struct Caption
    {
        juce::String text;
        juce::Rectangle<int> canvas;
        tokens::TypeRole role;
        juce::Justification justification;
    };

    Fill fill_;
    juce::Rectangle<int> canvas_;
    std::vector<Caption> captions_;
    std::function<void()> press_;
    std::function<void()> context_;
    bool selected_ { false };
};

/**
 * Shows only the field row of a primitive that draws a label line above its
 * field. The frame clips the label line, so the field fits a dense editor row.
 * The primitive keeps its label as the accessible name. Slice J replaces the
 * selector primitive. Then this frame can go.
 */
template <typename Control>
class Bare final : public juce::Component
{
public:
    Bare()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(control);
    }

    void resized() override
    {
        const auto top = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        control.setBounds(0, -top, getWidth(), getHeight() + top);
    }

    Control control;
};

/**
 * Gives help to a graph, the X/Y pad, or another primitive that has no help
 * model. The frame is transparent and the control fills it, so the pointer
 * and the keyboard focus reach the control and AppShell finds the help of
 * the frame above it.
 */
template <typename Control>
class GraphFrame final : public juce::Component, public SettableHelpTarget
{
public:
    GraphFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(control);
    }

    void resized() override { control.setBounds(getLocalBounds()); }

    Control control;
};

// The help of a workspace surface in the catalog. A missing ID is a build error in the catalog data.
std::optional<HelpModel> workspaceHelp(std::string_view id, std::vector<HelpNotice> notices = {},
                                       std::optional<juce::String> value = std::nullopt)
{
    auto help = catalogHelp(id, std::move(value), std::move(notices));
    jassert(help.has_value());
    return help;
}

/**
 * Gives a graph, the X/Y pad, or the piano its help. These primitives have no
 * help model. The target is the frame or the box above the control. The
 * control gets the accessible description.
 */
void attachGraphHelp(SettableHelpTarget& target, juce::Component& control, std::optional<HelpModel> help)
{
    control.setDescription(help.has_value() ? descriptionText(*help) : juce::String());
    target.setHelpModel(std::move(help));
}

HelpNotice unsupported(juce::String reason, juce::String nextAction)
{
    return { HelpNoticeKind::Unsupported, std::move(reason), std::move(nextAction) };
}

// The stored Keytracking curve that square shows, or null. Square N shows the stored curve N, so a preset with
// curves 1 and 3 only shows curve 3 on square 3, not on square 2.
const KeytrackingCurve* keytrackingAt(const std::vector<KeytrackingCurve>& curves, int square)
{
    for (const auto& curve : curves)
        if (curve.instance == square)
            return &curve;
    return nullptr;
}

// The square that shows a stored curve for the selected square, or -1 with no stored curve. An absent square gives
// the nearest stored curve below it, or else the first stored curve.
int shownKeytrackingSquare(const std::vector<KeytrackingCurve>& curves, int selected)
{
    auto shown = -1;
    for (int square = 0; square < 4; ++square)
        if (keytrackingAt(curves, square) != nullptr && (shown < 0 || square <= selected))
            shown = square;
    return shown;
}

HelpNotice connectionNotice(juce::String reason)
{
    return unsupported(std::move(reason), "Open the preset in Equator2 to change its connections.");
}

HelpNotice storedCurveNotice()
{
    return unsupported("This preset is read-only, so its curve points cannot change.",
                       "Use SAVE AS to make an editable copy, then edit the curve points.");
}

HelpNotice liveMacroNotice()
{
    return { HelpNoticeKind::LivePerformance, "The VST3 audition engine is not ready, so the macros send no value.",
             "Wait for VST3 Ready, or use Select VST3 to choose the Equator2 plug-in." };
}

/**
 * A workspace button with one of the Equator2 shapes: a page tab, a source
 * tab with its dot, a source dot, a curve square, a segment, or a curve
 * preview. The owner sets onClick and the state. Equator2 has no shared
 * primitive for these shapes.
 */
class WorkspaceButton final : public juce::Button, public SettableHelpTarget
{
public:
    enum class Style
    {
        Tab,
        SourceTab,
        SourceDot,
        Square,
        Segment,
        CurvePreview,
        Disclosure
    };

    WorkspaceButton(Style style, const juce::String& id, const juce::String& label, bool showText = true)
        : juce::Button(label), style_(style), showText_(showText)
    {
        setComponentID(id);
        setTitle(label);
        setTooltip(label);
        getProperties().set(controlKey, typeName(style));
    }

    static juce::String typeName(Style style)
    {
        switch (style)
        {
            case Style::Tab:
                return "Tab";
            case Style::SourceTab:
                return "Source tab";
            case Style::SourceDot:
                return "Source dot";
            case Style::Square:
                return "Square selector button";
            case Style::Segment:
                return "Segment button";
            case Style::CurvePreview:
                return "Curve selector";
            case Style::Disclosure:
                return "Disclosure button";
        }
        return {};
    }

    void setState(bool selected, bool active = false)
    {
        if (selected_ != selected || active_ != active)
        {
            selected_ = selected;
            active_ = active;
            // The toggle state gives assistive tools the selection. The property marks the active modulation source.
            setToggleState(selected, juce::dontSendNotification);
            getProperties().set(activeKey, active);
            repaint();
        }
    }

    bool isSelected() const noexcept { return selected_; }
    bool isActiveSource() const noexcept { return active_; }

    // A right click or Shift+F10 on a source tab opens the connections of its source.
    std::function<void()> onContext;

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && onContext)
        {
            onContext();
            return;
        }
        juce::Button::mouseDown(event);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (onContext && key == juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
        {
            onContext();
            return true;
        }
        return juce::Button::keyPressed(key);
    }

    void setHue(juce::Colour hue)
    {
        hue_ = hue;
        repaint();
    }

    void setPreview(std::vector<GraphPoint> points)
    {
        preview_ = std::move(points);
        repaint();
    }

    void paintButton(juce::Graphics& graphics, bool over, bool down) override
    {
        const auto enabled = isEnabled();
        const auto ink = colour(!enabled ? tokens::colour::disabledInk
                                         : (selected_ || active_ ? tokens::colour::primaryInk : tokens::colour::secondaryInk));
        auto area = getLocalBounds().toFloat();

        if (style_ == Style::CurvePreview)
        {
            drawPreviewWell(graphics, area, preview_, enabled);
            return;
        }

        if (style_ == Style::Tab || style_ == Style::SourceTab || style_ == Style::Segment)
        {
            const auto fill = selected_ ? tokens::colour::selected
                                        : (enabled && (over || down) ? tokens::colour::raisedControl : tokens::colour::controlWell);
            graphics.setColour(colour(fill));
            graphics.fillRoundedRectangle(area.reduced(tokens::size::hairline), tokens::size::controlRadius);
            graphics.setColour(colour(active_ ? tokens::colour::primaryInk : tokens::colour::hairline));
            graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::controlRadius,
                                          tokens::size::hairline);
            // A bar under the selected page tab, so the selection does not rely on the fill alone.
            if (style_ == Style::Tab && selected_)
            {
                graphics.setColour(colour(tokens::colour::primaryInk));
                graphics.fillRect(area.removeFromBottom(tokens::size::indicatorWidth).reduced(tokens::space::sm, 0.0f));
            }
        }

        auto content = getLocalBounds().reduced(tokens::space::xs, 0);
        if (style_ == Style::Disclosure)
        {
            const auto icon = content.removeFromLeft(iconSize(true));
            drawIcon(graphics, Icon::Chevron, icon.toFloat(), ink);
        }
        if (style_ == Style::SourceTab || style_ == Style::SourceDot)
        {
            const auto dot = tokens::size::statusDot;
            // A dot without text sits in the centre of its bounds. A dot with text sits before the text.
            const auto centre = showText_ ? juce::Point<float>(static_cast<float>(content.getX()) + dot * 0.5f
                                                                   + tokens::size::hairline,
                                                               static_cast<float>(content.getCentreY()))
                                          : getLocalBounds().toFloat().getCentre();
            const auto circle = juce::Rectangle<float>(dot, dot).withCentre(centre);
            // A filled dot marks the active modulation source. An outline marks a source that is not active.
            graphics.setColour(enabled ? (hue_.isTransparent() ? ink : hue_) : colour(tokens::colour::disabledInk));
            if (active_)
                graphics.fillEllipse(circle);
            else
                graphics.drawEllipse(circle.reduced(tokens::size::hairline * 0.5f), tokens::size::hairline);
            content.removeFromLeft(static_cast<int>(dot) + tokens::space::xs * 2);
        }
        else if (style_ == Style::Square)
        {
            const auto square = getLocalBounds().toFloat().reduced(tokens::size::hairline);
            graphics.setColour(ink);
            if (selected_)
                graphics.fillRect(square);
            else
                graphics.drawRect(square, tokens::size::hairline);
            return;
        }

        if (showText_)
        {
            const auto justification = style_ == Style::SourceDot || style_ == Style::SourceTab
                                           ? juce::Justification::centredLeft
                                           : juce::Justification::centred;
            drawText(graphics, style_ == Style::Disclosure ? getTitle() : getButtonText(),
                     content, tokens::type::compactButton, ink, justification);
        }
    }

private:
    Style style_;
    bool showText_;
    bool selected_ { false };
    bool active_ { false };
    juce::Colour hue_ { juce::Colours::transparentBlack };
    std::vector<GraphPoint> preview_;
};

/** A caption and a read-only value, for example VOICE MODE and Poly. */
class Readout final : public juce::Component
{
public:
    explicit Readout(juce::String caption) : caption_(std::move(caption))
    {
        setTitle(caption_);
        getProperties().set(controlKey, "Read-only value");
    }

    const juce::String& caption() const noexcept { return caption_; }
    const juce::String& value() const noexcept { return value_; }

    void setValue(juce::String value)
    {
        if (value_ != value)
        {
            value_ = std::move(value);
            setDescription(value_);
            repaint();
        }
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        drawText(graphics, caption_, area.removeFromTop(tokens::type::status.lineHeight), tokens::type::status);
        area.removeFromTop(tokens::space::xs);
        drawText(graphics, value_, area.removeFromTop(tokens::type::itemTitle.lineHeight), tokens::type::itemTitle);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::String caption_;
    juce::String value_;
};

/** One schema control of the workspace and the way it shows its field. */
struct Binding
{
    const ControlSpec* spec { nullptr };
    juce::String label;
    bool compact { false };
    juce::Component* control { nullptr }; // a Knob, Toggle, ComboBox, or SegmentedSelector
    juce::String id;                      // a component ID in place of the schema ID, or empty
    bool shortLabels { false };           // the choices show UNI and BI
};

// Equator2 shows the polarity choices as UNI and BI.
juce::String shortChoiceLabel(const juce::String& label)
{
    return label == "Unipolar" ? juce::String("UNI") : label == "Bipolar" ? juce::String("BI") : label;
}

juce::StringArray choiceLabels(const ControlSpec& spec, bool shortLabels)
{
    juce::StringArray result;
    for (const auto& choice : spec.choices)
        result.add(shortLabels ? shortChoiceLabel(specText(choice.label)) : specText(choice.label));
    return result;
}

bool envelopeTimeField(juce::String id, juce::String& syncId)
{
    for (const auto* suffix : {" Attack", " Decay"})
    {
        if (! id.endsWith(suffix))
            continue;
        syncId = id.dropLastCharacters(
            static_cast<int>(std::char_traits<char>::length(suffix)))
            + " BPM Sync Enabled";
        return true;
    }
    return false;
}

juce::String envelopeDivision(double raw)
{
    static constexpr std::array labels {
        "0", "1/32", "1/24", "3/64", "1/16", "1/12", "3/32", "1/8",
        "1/6", "3/16", "1/4", "1/3", "3/8", "1/2", "2/3", "3/4",
        "1", "4/3", "3/2", "2", "8/3", "3", "4", "16/3", "6", "8",
        "32/3", "12", "16"};
    const auto unit = std::isfinite(raw) ? juce::jlimit(0.0, 1.0, raw) : 0.0;
    const auto index = static_cast<std::size_t>(
        std::round(unit * static_cast<double>(labels.size() - 1)));
    return juce::String(labels[index]) + " beats";
}

bool lfoFrequencyField(juce::String id, juce::String& syncId)
{
    if (!id.startsWith("LFO ") || !id.endsWith(" Frequency"))
        return false;
    syncId = id.dropLastCharacters(
        static_cast<int>(std::char_traits<char>::length(" Frequency")))
        + " BPM Sync Enabled";
    return true;
}

juce::String lfoDivision(double raw)
{
    const auto unit = std::isfinite(raw) ? juce::jlimit(0.0, 1.0, raw) : 0.0;
    const auto index = juce::roundToInt(unit * static_cast<double>(performanceDivisionCount - 1));
    return performanceDivisionText(index);
}

/**
 * Makes the schema controls of the workspace and owns them. Each control has
 * its schema ID as the component ID and sends its events to the callback.
 * refresh sends the field values to each control.
 */
class SchemaControls
{
public:
    explicit SchemaControls(ControlEventCallback send) : send_(std::move(send)) {}

    // A Knob or a Toggle from ControlFactory.
    juce::Component& value(const juce::String& id, const juce::String& label, bool compact = false)
    {
        const auto* spec = catalogSpec(id);
        jassert(spec != nullptr);
        auto control = spec != nullptr ? makeControl(*spec, makeControlModel(*spec, FieldValue {}), send_)
                                       : std::unique_ptr<juce::Component>(std::make_unique<Knob>());
        auto& result = *control;
        bindings_.push_back({ spec, label, compact, &result, {} });
        owned_.push_back(std::move(control));
        return result;
    }

    // A drop-down list of the choices. A component ID in place of the schema ID shows a field that another panel owns.
    Bare<ComboBox>& selector(const juce::String& id, const juce::String& label, bool shortLabels = false,
                             const juce::String& componentId = {})
    {
        return frame<ComboBox>(id, label, shortLabels, componentId);
    }

    // A segmented choice, for example UNI and BI.
    Bare<SegmentedSelector>& segments(const juce::String& id, const juce::String& label)
    {
        return frame<SegmentedSelector>(id, label, true, {});
    }

    // Sets the density of a control. The next refresh sends it to the control.
    void setCompact(const juce::Component& control, bool compact)
    {
        for (auto& binding : bindings_)
            if (binding.control == &control)
                binding.compact = compact;
    }

    void refresh(const ControlValues& values, bool enabled)
    {
        for (const auto& binding : bindings_)
        {
            if (binding.spec == nullptr)
                continue;
            auto model = makeControlModel(*binding.spec, fieldValue(values, *binding.spec));
            juce::String syncId;
            if (envelopeTimeField(specText(binding.spec->schemaId), syncId))
            {
                if (const auto* sync = catalogSpec(syncId))
                {
                    const auto value = fieldValue(values, *sync);
                    if (value.present && value.raw >= 0.5 && fieldEditable(
                            *binding.spec, fieldValue(values, *binding.spec)))
                    {
                        model.valueText = envelopeDivision(model.value);
                        model.exactText = model.valueText;
                        model.unit.clear();
                        model.format = envelopeDivision;
                    }
                }
            }
            else if (lfoFrequencyField(specText(binding.spec->schemaId), syncId))
            {
                if (const auto* sync = catalogSpec(syncId))
                {
                    const auto value = fieldValue(values, *sync);
                    if (value.present && value.raw >= 0.5 && fieldEditable(
                            *binding.spec, fieldValue(values, *binding.spec)))
                    {
                        model.valueText = lfoDivision(model.value);
                        model.exactText = model.valueText;
                        model.unit.clear();
                        model.format = lfoDivision;
                        model.step = 1.0 / static_cast<double>(performanceDivisionCount - 1);
                    }
                }
            }
            model.label = binding.label;
            model.compact = binding.compact;
            model.enabled = model.enabled && enabled;
            // The box selects a choice only if the value text is the label of that choice.
            if (binding.shortLabels)
                model.valueText = shortChoiceLabel(model.valueText);
            if (binding.id.isNotEmpty())
            {
                model.id = binding.id;
                static_cast<ComboBox*>(binding.control)->setModel(std::move(model));
            }
            else
            {
                setControlModel(*binding.control, std::move(model));
            }
        }
    }

private:
    template <typename Control>
    Bare<Control>& frame(const juce::String& id, const juce::String& label, bool shortLabels, const juce::String& componentId)
    {
        auto frame = std::make_unique<Bare<Control>>();
        auto& result = *frame;
        const auto* spec = catalogSpec(id);
        jassert(spec != nullptr);
        if (spec != nullptr)
        {
            result.control.setOptions(choiceLabels(*spec, shortLabels));
            auto model = makeControlModel(*spec, FieldValue {});
            if (componentId.isNotEmpty())
                model.id = componentId;
            result.control.setModel(std::move(model));
        }
        result.control.setEventCallback(send_);
        bindings_.push_back({ spec, label, true, &result.control, componentId, shortLabels });
        owned_.push_back(std::move(frame));
        return result;
    }

    ControlEventCallback send_;
    std::vector<Binding> bindings_;
    std::vector<std::unique_ptr<juce::Component>> owned_;
};

// Adds the children in the order of the layout contract. The order is also the Tab order.
void setChildren(juce::Component& parent, std::initializer_list<juce::Component*> children)
{
    parent.removeAllChildren();
    for (auto* child : children)
        if (child != nullptr)
            parent.addAndMakeVisible(*child);
}

// CurveGraph uses its model ID as its component ID. The workspace keeps its own stable component ID on each graph.
void showCurve(CurveGraph& graph, CurveModel model, const juce::String& title)
{
    const auto id = graph.getComponentID();
    graph.setModel(std::move(model));
    graph.setComponentID(id);
    graph.setTitle(title);
}

// Joins the schema IDs that a graph or a group shows in place of a value control.
juce::String fieldList(std::initializer_list<juce::String> ids)
{
    juce::StringArray list;
    for (const auto& id : ids)
        list.add(id);
    return list.joinIntoString("\n");
}

// The notices of the schema fields that a graph shows. Each notice shows one time.
std::vector<HelpNotice> fieldNotices(const ControlValues& values, const juce::StringArray& ids)
{
    std::vector<HelpNotice> result;
    for (const auto& id : ids)
    {
        const auto* spec = catalogSpec(id);
        const auto help = spec != nullptr ? makeControlModel(*spec, fieldValue(values, *spec)).help : std::nullopt;
        if (!help.has_value())
            continue;
        for (const auto& notice : help->notices)
            if (std::none_of(result.begin(), result.end(), [&notice](const HelpNotice& item)
                             { return item.kind == notice.kind && item.reason == notice.reason; }))
                result.push_back(notice);
    }
    return result;
}

/**
 * The controls of one envelope: the source dot, mode, SYNC, the graph, and A,
 * D, S, R, Level. The ADS-PR mode adds PO (the pluck level) and Width. The
 * graph shows the stages of the mode.
 */
class EnvelopeView
{
public:
    EnvelopeView(int index, SchemaControls& controls, EditorPanelCallback panel, ControlEventCallback send)
        : index_(index),
          section_(envelopeSection(index)),
          send_(std::move(send)),
          dot_(WorkspaceButton::Style::SourceDot, "workspace.envelope.dot." + juce::String(index), envelopeName(index)),
          mode_(controls.selector(section_ + " Repeat Type", "Envelope mode")),
          sync_(controls.value(section_ + " BPM Sync Enabled", "SYNC", true)),
          knobs_ { &controls.value(section_ + " Attack", "A"), &controls.value(section_ + " Decay", "D"),
                   &controls.value(section_ + " Sustain", "S"), &controls.value(section_ + " Release", "R"),
                   &controls.value(section_ + " Level", "Level"), &controls.value(section_ + " Pluck Off Level", "PO"),
                   &controls.value(section_ + " Pluck Off Width", "Width") },
          controls_(controls)
    {
        dot_.onClick = [panel = std::move(panel), index]
        { panel(SelectModulator { { ModulatorKind::Envelope, index } }); };
        attachHelp(dot_, workspaceHelp("workspace.envelope.dot"));
        graph_.setComponentID("workspace.envelope.graph." + juce::String(index));
        graph_.getProperties().set(controlKey, "Editable graph");
        // The graph draws the three slopes and edits them with its bend handles. Equator2 shows no knob for them.
        graph_.getProperties().set(fieldsKey, fieldList({ section_ + " Attack Slope", section_ + " Decay Slope",
                                                          section_ + " Release Slope" }));
        graph_.setEventCallback([this](const NodeEvent& event) { moveNode(event); });
    }

    Box& region() noexcept { return region_; }

    void layout(Box& panel, bool expanded, int slot)
    {
        expanded_ = expanded;
        slot_ = slot;
        for (auto* knob : knobs_)
            controls_.setCompact(*knob, expanded);

        if (!expanded)
        {
            region_.setRegion("Envelopes/Instance", "Left");
            panel.place(region_, rect(geometry::envelopeInstance));
            setChildren(region_, { &mode_, &sync_, knobs_[0], knobs_[1], knobs_[2], knobs_[3], knobs_[4], knobs_[5],
                                   knobs_[6], &graphFrame_ });
            region_.place(mode_, rect(geometry::envelopeMode));
            region_.place(sync_, rect(geometry::envelopeSync));
            region_.place(graphFrame_, rect(geometry::envelopeGraph));
        }
        else
        {
            const auto& area = geometry::expandedPanels[static_cast<std::size_t>(slot)];
            region_.setRegion("Envelopes/Instance", "Full", juce::String(slot + 1));
            panel.place(region_, rect(area));
            setChildren(region_, { &dot_, &mode_, &sync_, &graphFrame_, knobs_[0], knobs_[1], knobs_[2], knobs_[3], knobs_[4],
                                   knobs_[5], knobs_[6] });
            region_.place(dot_, offset(geometry::expandedDot, area.x));
            region_.place(mode_, offset(geometry::expandedEnvelopeMode, area.x));
            region_.place(sync_, offset(geometry::expandedEnvelopeSync, area.x));
            region_.place(graphFrame_, offset(geometry::expandedEnvelopeGraph, area.x));
        }
        placeKnobs();
    }

    void update(const ControlValues& values, bool enabled, const EditorPanelState& state)
    {
        values_ = &values;
        const auto source = ModulationSourceId { ModulatorKind::Envelope, index_ };
        dot_.setState(state.envelope == index_, state.activeSource && *state.activeSource == source);
        dot_.setEnabled(enabled);
        const auto* modeSpec = catalogSpec(section_ + " Repeat Type");
        const auto modeValue = modeSpec != nullptr ? fieldValue(values, *modeSpec) : FieldValue {};
        const auto mode = envelopeMode(modeValue.present ? modeValue.raw : 0.0);
        const auto pluck = mode == EnvelopeMode::AdsPr;
        if (pluck != pluck_)
        {
            pluck_ = pluck;
            placeKnobs();
        }

        EnvelopeModel envelope;
        envelope.id = section_;
        envelope.label = "Envelope graph";
        envelope.enabled = enabled;
        envelope.mode = mode;
        for (const auto& field : fields())
        {
            const auto* spec = catalogSpec(section_ + " " + field.label);
            const auto value = spec != nullptr ? fieldValue(values, *spec) : FieldValue {};
            // A missing field gives no value, so the graph draws no shape from a substitute. Only ADS-PR draws the
            // pluck fields.
            if (spec == nullptr || !value.present)
                envelope.complete = envelope.complete && field.pluck && !pluck;
            else
                envelope.*field.member = value.raw;
        }
        envelope.attackAccess = access("Attack");
        envelope.decayAccess = access("Decay");
        envelope.sustainAccess = access("Sustain");
        envelope.releaseAccess = access("Release");
        envelope.pluckLevelAccess = access("Pluck Off Level");
        envelope.pluckWidthAccess = access("Pluck Off Width");
        envelope.attackSlopeAccess = access("Attack Slope");
        envelope.decaySlopeAccess = access("Decay Slope");
        envelope.releaseSlopeAccess = access("Release Slope");
        graph_.setModel(std::move(envelope));
        graph_.setTitle("Envelope graph");
        juce::StringArray ids;
        for (const auto& field : fields())
            ids.add(section_ + " " + field.label);
        attachGraphHelp(graphFrame_, graph_, workspaceHelp("workspace.envelope.graph", fieldNotices(values, ids)));
    }

private:
    struct Field
    {
        const char* label;
        double EnvelopeModel::*member;
        bool pluck;
    };

    static const std::array<Field, 9>& fields()
    {
        static const std::array<Field, 9> result { { { "Attack", &EnvelopeModel::attack, false },
                                                     { "Decay", &EnvelopeModel::decay, false },
                                                     { "Sustain", &EnvelopeModel::sustain, false },
                                                     { "Release", &EnvelopeModel::release, false },
                                                     { "Pluck Off Level", &EnvelopeModel::pluckLevel, true },
                                                     { "Pluck Off Width", &EnvelopeModel::pluckWidth, true },
                                                     { "Attack Slope", &EnvelopeModel::attackSlope, false },
                                                     { "Decay Slope", &EnvelopeModel::decaySlope, false },
                                                     { "Release Slope", &EnvelopeModel::releaseSlope, false } } };
        return result;
    }

    // As in Equator2, ADS-PR moves A, D, S, and R up and puts PO and Width under D and S. Level keeps its place.
    // The other modes hide PO and Width.
    void placeKnobs()
    {
        const auto shown = pluck_ ? 7 : 5;
        for (int knob = 0; knob < static_cast<int>(knobs_.size()); ++knob)
        {
            auto& control = *knobs_[static_cast<std::size_t>(knob)];
            control.setVisible(knob < shown);
            if (!expanded_)
            {
                constexpr auto columns = 5;
                constexpr auto level = 4;
                const auto plucked = pluck_ && knob != level;
                const auto row = rect(plucked ? geometry::envelopePluckKnobs : geometry::envelopeKnobs);
                const auto width = row.getWidth() / columns;
                // PO and Width are knobs 5 and 6. They go in the second row under D and S.
                const auto column = knob > level ? knob - level : knob;
                const auto y = knob > level ? geometry::envelopePluckRowStep : 0;
                region_.place(control, row.withX(row.getX() + width * column).withWidth(width - geometry::knobGap)
                                           .translated(0, y));
                continue;
            }
            const auto area = offset(geometry::expandedEnvelopeKnobs, geometry::expandedPanels[static_cast<std::size_t>(slot_)].x);
            const auto columns = pluck_ ? 4 : 3;
            const auto width = area.getWidth() / columns;
            region_.place(control, area.withWidth(width).translated(width * (knob % columns),
                                                                    geometry::expandedKnobRowStep * (knob / columns)));
        }
    }

    bool editable(const juce::String& label) const
    {
        const auto* spec = catalogSpec(section_ + " " + label);
        return spec != nullptr && values_ != nullptr && fieldEditable(*spec, fieldValue(*values_, *spec));
    }

    EnvelopeAccess access(const juce::String& label) const
    {
        return editable(label) ? EnvelopeAccess::Editable : EnvelopeAccess::ReadOnly;
    }

    // A node has no schema field. The view sends the new value of each field that the node changes.
    void moveNode(const NodeEvent& event)
    {
        static const std::array<std::vector<const char*>, 7> nodeFields { {
            {},
            { "Attack" },
            { "Decay", "Sustain" },
            { "Sustain" },
            { "Pluck Off Width", "Pluck Off Level" },
            {},
            { "Release" },
        } };
        if (event.node < 0 || event.node >= static_cast<int>(nodeFields.size()))
            return;

        if (event.change == NodeChange::Bend)
        {
            // A bend changes only the slope field of its stage.
            const auto label = juce::String(std::string(envelopeSlopeField(event.node, graph_.model().mode)));
            if (label.isEmpty() || !editable(label))
                return;
            const auto next = envelopeWithBend(graph_.model(), event.node, event.bend);
            const auto found = std::find_if(fields().begin(), fields().end(),
                                            [&label](const Field& field) { return juce::String(field.label) == label; });
            send_(ControlEvent { section_ + " " + label, event.gesture, next.*(found->member) });
            return;
        }

        const auto next = envelopeWithNode(graph_.model(), event.node, event.position);
        // A node can change a read-only field, for example the Decay node and Sustain. Only editable fields get an event.
        for (const auto* label : nodeFields[static_cast<std::size_t>(event.node)])
        {
            if (!editable(label))
                continue;
            const auto found = std::find_if(fields().begin(), fields().end(),
                                            [label](const Field& field) { return juce::String(field.label) == label; });
            send_(ControlEvent { section_ + " " + label, event.gesture, next.*(found->member) });
        }
    }

    int index_;
    juce::String section_;
    ControlEventCallback send_;
    Box region_;
    WorkspaceButton dot_;
    Bare<ComboBox>& mode_;
    juce::Component& sync_;
    std::array<juce::Component*, 7> knobs_;
    GraphFrame<EnvelopeGraph> graphFrame_;
    EnvelopeGraph& graph_ { graphFrame_.control };
    SchemaControls& controls_;
    const ControlValues* values_ { nullptr };
    bool expanded_ { false };
    bool pluck_ { false };
    int slot_ { 0 };
};

LfoShape lfoShape(const juce::String& choice)
{
    if (choice == "Square")
        return LfoShape::Square;
    if (choice == "Rising Sawtooth")
        return LfoShape::RampUp;
    if (choice == "Falling Sawtooth")
        return LfoShape::RampDown;
    if (choice == "Sine")
        return LfoShape::Sine;
    if (choice == "Triangle")
        return LfoShape::Triangle;
    return LfoShape::None;
}

/** The controls of one LFO: the source dot, wave, SYNC, TRIGGER, UNI, BI, Fade, Freq, Level, and the waveform. */
class LfoView
{
public:
    LfoView(int index, SchemaControls& controls, EditorPanelCallback panel)
        : index_(index),
          section_("LFO " + juce::String(index + 1)),
          dot_(WorkspaceButton::Style::SourceDot, "workspace.lfo.dot." + juce::String(index), lfoName(index)),
          wave_(controls.selector(section_ + " Wave Shape", "Wave shape")),
          sync_(controls.value(section_ + " BPM Sync Enabled", "SYNC", true)),
          trigger_(controls.value(section_ + " Trigger", "TRIGGER", true)),
          polarity_(controls.segments(section_ + " Polarity", "Polarity")),
          knobs_ { &controls.value(section_ + " Fade", "Fade"), &controls.value(section_ + " Frequency", "Freq"),
                   &controls.value(section_ + " Level", "Level") },
          controls_(controls)
    {
        dot_.onClick = [panel = std::move(panel), index] { panel(SelectModulator { { ModulatorKind::Lfo, index } }); };
        attachHelp(dot_, workspaceHelp("workspace.lfo.dot"));
        attachGraphHelp(waveformFrame_, waveform_, workspaceHelp("workspace.lfo.waveform"));
        waveform_.setComponentID("workspace.lfo.waveform." + juce::String(index));
        waveform_.getProperties().set(controlKey, "Read-only graph");
        // The waveform has no nodes, so a keyboard focus stop on it has no action.
        waveform_.setWantsKeyboardFocus(false);
    }

    Box& region() noexcept { return region_; }

    void layout(Box& panel, bool expanded, int slot)
    {
        for (auto* knob : knobs_)
            controls_.setCompact(*knob, expanded);

        if (!expanded)
        {
            region_.setRegion("LFO and Multi-mod/LFO", "Right");
            panel.place(region_, rect(geometry::lfoInstance));
            setChildren(region_, { &wave_, &sync_, &trigger_, &polarity_, knobs_[0], knobs_[1], knobs_[2], &waveformFrame_ });
            region_.place(wave_, rect(geometry::lfoWave));
            region_.place(sync_, rect(geometry::lfoSync));
            region_.place(trigger_, rect(geometry::lfoTrigger));
            region_.place(polarity_, rect(geometry::lfoPolarity));
            for (std::size_t knob = 0; knob < knobs_.size(); ++knob)
                region_.place(*knobs_[knob], repeat(geometry::lfoKnob, static_cast<int>(knob), geometry::lfoKnobStep));
            region_.place(waveformFrame_, rect(geometry::lfoWaveform));
            return;
        }

        const auto& area = geometry::expandedPanels[static_cast<std::size_t>(slot)];
        const auto x = area.x;
        region_.setRegion("LFO and Multi-mod/LFO", "Full", juce::String(slot + 1));
        panel.place(region_, rect(area));
        setChildren(region_, { &dot_, &wave_, &sync_, &trigger_, &polarity_, knobs_[0], knobs_[1], knobs_[2] });
        region_.place(dot_, offset(geometry::expandedDot, x));
        region_.place(wave_, offset(geometry::expandedLfoWave, x));
        region_.place(sync_, offset(geometry::expandedLfoSync, x));
        region_.place(trigger_, offset(geometry::expandedLfoTrigger, x));
        region_.place(polarity_, offset(geometry::expandedLfoPolarity, x));
        const auto row = offset(geometry::expandedLfoKnobs, x);
        const auto column = row.getWidth() / static_cast<int>(knobs_.size());
        for (std::size_t knob = 0; knob < knobs_.size(); ++knob)
            region_.place(*knobs_[knob], row.withWidth(column).translated(column * static_cast<int>(knob), 0));
    }

    void update(const ControlValues& values, bool enabled, const EditorPanelState& state)
    {
        const auto source = ModulationSourceId { ModulatorKind::Lfo, index_ };
        dot_.setState(state.lfo == index_, state.activeSource && *state.activeSource == source);
        dot_.setEnabled(enabled);

        // A missing Wave Shape field gives no shape, so the graph shows no substitute value.
        LfoModel lfo;
        lfo.id = section_;
        lfo.label = "Waveform";
        lfo.enabled = enabled;
        lfo.shape = lfoShape(choiceText(values, section_ + " Wave Shape"));
        // No schema field stores the phase, so the waveform has no node.
        auto curve = lfoCurve(lfo);
        curve.nodes.clear();
        curve.readOnly = true;
        showCurve(waveform_, std::move(curve), "Waveform");
    }

private:
    int index_;
    juce::String section_;
    Box region_;
    WorkspaceButton dot_;
    Bare<ComboBox>& wave_;
    juce::Component& sync_;
    juce::Component& trigger_;
    Bare<SegmentedSelector>& polarity_;
    std::array<juce::Component*, 3> knobs_;
    GraphFrame<CurveGraph> waveformFrame_;
    CurveGraph& waveform_ { waveformFrame_.control };
    SchemaControls& controls_;
};

IconButtonModel iconModel(const juce::String& id, const juce::String& label, Icon icon, bool enabled = true,
                          bool selected = false)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = icon;
    model.framed = false;
    model.enabled = enabled;
    model.selected = selected;
    model.compact = true;
    return model;
}

/** The controls of one Multi-mod and its graph with the LOOP START, SUSTAIN, and LOOP END handles. */
class MultiModView
{
public:
    MultiModView(int index, SchemaControls& controls, EditorPanelCallback panel, ControlEventCallback send,
                 NodeEventCallback sendNode)
        : section_("Multi-mod " + juce::String(index + 1)),
          send_(std::move(send)),
          mode_(controls.selector(section_ + " Mode", "Multi-mod mode")),
          sync_(controls.value(section_ + " BPM Sync Enabled", "SYNC", true)),
          trigger_(controls.value(section_ + " Trigger Enabled", "TRIGGER", true)),
          release_(controls.value(section_ + " Release Enabled", "RELEASE", true)),
          polarity_(controls.segments(section_ + " Polarity", "Polarity")),
          freq_(controls.value(section_ + " Frequency", "Freq")),
          level_(controls.value(section_ + " Level", "Level"))
    {
        load_.setModel(iconModel("workspace.multimod.load." + juce::String(index), "Load Multi-mod", Icon::Import, false));
        save_.setModel(iconModel("workspace.multimod.save." + juce::String(index), "Save Multi-mod as", Icon::Save, false));
        load_.setEventCallback([panel, index](const ItemEvent&) {
            panel(MultiModFileAction { MultiModFileAction::Operation::Load, index });
        });
        save_.setEventCallback([panel, index](const ItemEvent&) {
            panel(MultiModFileAction { MultiModFileAction::Operation::Save, index });
        });
        graph_.setComponentID("workspace.multimod.graph." + juce::String(index));
        graph_.getProperties().set(controlKey, "Editable graph");
        graph_.getProperties().set(handlesKey, true);
        // The three handles of the graph set the loop and sustain positions.
        graph_.getProperties().set(fieldsKey, fieldList({ section_ + " Loop Start Position", section_ + " Sustain Position",
                                                          section_ + " Loop End Position" }));
        graph_.setEventCallback([this, sendNode = std::move(sendNode)](const NodeEvent& event)
        {
            const auto offset = static_cast<int>(handles().size());
            if (event.node >= offset)
            {
                auto move = event;
                move.node -= offset;
                sendNode(move);
            }
            else if (event.node >= 0)
                send_(ControlEvent { section_ + " " + handles()[static_cast<std::size_t>(event.node)].field, event.gesture,
                                     event.position.x });
        });
    }

    Box& region() noexcept { return region_; }
    Box& graphRegion() noexcept { return graphRegion_; }

    void layout(Box& panel, bool expanded)
    {
        const auto side = expanded ? "Full" : "Right";
        region_.setRegion("LFO and Multi-mod/Multi-mod", side);
        graphRegion_.setRegion("LFO and Multi-mod/Multi-mod graph", side);
        setChildren(region_, { &mode_, &sync_, &trigger_, &release_, &polarity_, &load_, &save_, &freq_, &level_ });
        setChildren(graphRegion_, { &graph_ });

        if (!expanded)
        {
            panel.place(region_, rect(geometry::multiModControls));
            panel.place(graphRegion_, rect(geometry::multiModGraphArea));
            region_.place(load_, rect(geometry::multiModLoad));
            region_.place(save_, rect(geometry::multiModSave));
            region_.place(mode_, rect(geometry::multiModMode));
            region_.place(sync_, rect(geometry::multiModSync));
            region_.place(trigger_, rect(geometry::multiModTrigger));
            region_.place(release_, rect(geometry::multiModRelease));
            region_.place(polarity_, rect(geometry::multiModPolarity));
            region_.place(freq_, rect(geometry::multiModFreq));
            region_.place(level_, rect(geometry::multiModLevel));
            graphRegion_.place(graph_, rect(geometry::multiModGraph));
            return;
        }

        panel.place(region_, rect(geometry::expandedMultiModControls));
        panel.place(graphRegion_, rect(geometry::expandedMultiModGraphArea));
        region_.place(load_, rect(geometry::expandedMultiModLoad));
        region_.place(save_, rect(geometry::expandedMultiModSave));
        region_.place(mode_, rect(geometry::expandedMultiModMode));
        region_.place(sync_, rect(geometry::expandedMultiModSync));
        region_.place(trigger_, rect(geometry::expandedMultiModTrigger));
        region_.place(release_, rect(geometry::expandedMultiModRelease));
        region_.place(polarity_, rect(geometry::expandedMultiModPolarity));
        region_.place(freq_, rect(geometry::expandedMultiModFreq));
        region_.place(level_, rect(geometry::expandedMultiModLevel));
        graphRegion_.place(graph_, rect(geometry::expandedMultiModGraph));
    }

    void update(const ControlValues& values, const std::vector<GraphPoint>& shape,
                const std::vector<GraphPoint>& nodes, bool enabled, bool editable)
    {
        auto load = load_.model();
        load.enabled = enabled && editable;
        load_.setModel(std::move(load));
        auto save = save_.model();
        save.enabled = enabled && !nodes.empty();
        save_.setModel(std::move(save));
        std::vector<HelpNotice> loadNotices;
        if (!editable)
            loadNotices.push_back(storedCurveNotice());
        attachHelp(load_, workspaceHelp("workspace.multimod.load", std::move(loadNotices)));
        std::vector<HelpNotice> saveNotices;
        if (nodes.empty())
            saveNotices.push_back(unsupported("This lane has no supported shape.", "Select a lane with a stored shape."));
        attachHelp(save_, workspaceHelp("workspace.multimod.save", std::move(saveNotices)));
        CurveModel model;
        model.id = section_;
        model.label = "Multi-mod curve";
        model.enabled = enabled;
        model.trace = shape;
        for (const auto& handle : handles())
        {
            const auto* spec = catalogSpec(section_ + " " + handle.field);
            const auto field = spec != nullptr ? fieldValue(values, *spec) : FieldValue {};
            CurveNode node;
            node.label = handle.label;
            node.position = { field.present ? field.raw : 0.0, 0.5 };
            node.movesY = false;
            node.readOnly = spec == nullptr || !fieldEditable(*spec, field);
            // A missing field has no position, so its handle does not show.
            node.hidden = spec == nullptr || !field.present;
            model.nodes.push_back(std::move(node));
        }
        for (std::size_t index = 0; index < nodes.size(); ++index)
        {
            CurveNode node;
            node.label = "Point " + juce::String(static_cast<int>(index + 1));
            node.position = nodes[index];
            node.readOnly = !editable;
            if (index > 0)
                node.minimum.x = nodes[index - 1].x;
            if (index + 1 < nodes.size())
                node.maximum.x = nodes[index + 1].x;
            model.nodes.push_back(std::move(node));
        }
        showCurve(graph_, std::move(model), "Multi-mod curve");
        juce::StringArray ids;
        for (const auto& handle : handles())
            ids.add(section_ + " " + handle.field);
        attachGraphHelp(graphRegion_, graph_, workspaceHelp("workspace.multimod.graph", fieldNotices(values, ids)));
    }

    CurveGraph& graph() noexcept { return graph_; }

private:
    struct Handle
    {
        const char* label;
        const char* field;
    };

    static const std::array<Handle, 3>& handles()
    {
        static const std::array<Handle, 3> result { { { "LOOP START", "Loop Start Position" },
                                                      { "SUSTAIN", "Sustain Position" },
                                                      { "LOOP END", "Loop End Position" } } };
        return result;
    }

    juce::String section_;
    ControlEventCallback send_;
    Box region_;
    Box graphRegion_;
    Bare<ComboBox>& mode_;
    juce::Component& sync_;
    juce::Component& trigger_;
    juce::Component& release_;
    Bare<SegmentedSelector>& polarity_;
    IconButton load_;
    IconButton save_;
    juce::Component& freq_;
    juce::Component& level_;
    CurveGraph graph_;
};

MpeDimension dimensionAt(int index)
{
    static constexpr std::array<MpeDimension, 5> dimensions { MpeDimension::Strike, MpeDimension::Glide, MpeDimension::Slide,
                                                              MpeDimension::Press, MpeDimension::Lift };
    return dimensions[static_cast<std::size_t>(juce::jlimit(0, 4, index))];
}

const std::array<const char*, 5>& mpeNames()
{
    static const std::array<const char*, 5> names { "STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT" };
    return names;
}

const std::array<const char*, 5>& standardNames()
{
    static const std::array<const char*, 5> names { "VELOCITY", "PITCHBEND", "MOD WHEEL", "PRESSURE", "NOTE OFF" };
    return names;
}

tokens::TypeRole withColour(const tokens::TypeRole& role, std::uint32_t argb)
{
    return { role.size, role.weight, argb, role.tracking, role.lineHeight };
}

// The first and last points stay at the ends of the input axis. Each other point moves only between its neighbours. An
// editable curve also adds and removes points. A structural edit keeps the two end points of the stored curve.
CurveModel expressionCurve(const DimensionCurveModel* curve, MpeDimension dimension, bool enabled, bool readOnly,
                           bool lockEnds)
{
    CurveModel model;
    model.id = curve != nullptr ? curve->id : juce::String();
    model.label = "Expression curve";
    model.dimension = dimension;
    model.enabled = enabled;
    model.readOnly = readOnly;
    model.editsNodes = !readOnly && curve != nullptr;
    model.bends = curve != nullptr;
    model.expression = true;
    if (curve == nullptr)
        return model;

    model.trace = curve->trace;
    const auto& points = curve->points;
    for (std::size_t index = 0; index < points.size(); ++index)
    {
        const auto inner = index > 0 && index + 1 < points.size();
        model.nodes.push_back({ "Point " + juce::String(static_cast<int>(index) + 1),
                                points[index],
                                { index > 0 ? points[index - 1].x : 0.0, 0.0 },
                                { index + 1 < points.size() ? points[index + 1].x : 1.0, 1.0 },
                                inner,
                                true,
                                lockEnds && !inner,
                                false,
                                index < curve->bends.size() ? curve->bends[index] : 0.0 });
    }
    return model;
}

/** One expression curve: the title, the source dot, load, save, the four curve squares, and the graph. */
class CurveView
{
public:
    CurveView(int index, EditorPanelCallback panel, std::function<void(int)> selectInstance,
              std::function<void(const NodeEvent&)> sendNode)
        : index_(index),
          mpeTitle_(withColour(tokens::type::compactButton, dimensionColour(dimensionAt(index)))),
          standardTitle_(withColour(tokens::type::compactButton, tokens::colour::secondaryInk)),
          dot_(WorkspaceButton::Style::SourceDot, "workspace.expression.dot." + juce::String(index),
               "Select modulation source", false)
    {
        mpeTitle_.setText(mpeNames()[static_cast<std::size_t>(index)]);
        standardTitle_.setText(standardNames()[static_cast<std::size_t>(index)]);
        dot_.onClick = [panel, index] { panel(SelectModulator { { ModulatorKind::Expression, index } }); };
        load_.setModel(iconModel("workspace.expression.load." + juce::String(index), "Load curve", Icon::Import, false));
        save_.setModel(iconModel("workspace.expression.save." + juce::String(index), "Save curve", Icon::Save, false));
        load_.setEventCallback([this, panel](const ItemEvent&) { file(panel, ExpressionCurveFileOperation::Load); });
        save_.setEventCallback([this, panel](const ItemEvent&) { file(panel, ExpressionCurveFileOperation::Save); });
        attachHelp(dot_, workspaceHelp("workspace.expression.dot"));
        for (int square = 0; square < squareCount; ++square)
        {
            squares_[static_cast<std::size_t>(square)] = std::make_unique<WorkspaceButton>(
                WorkspaceButton::Style::Square,
                "workspace.expression." + juce::String(index) + ".curve." + juce::String(square + 1),
                "Curve " + juce::String(square + 1));
            // A square shows one stored instance of the gesture curve and selects the curve panel.
            squares_[static_cast<std::size_t>(square)]->onClick = [panel, index, selectInstance, square]
            {
                selectInstance(square);
                panel(SelectCurve { index });
            };
        }
        graph_.setComponentID("workspace.expression.graph." + juce::String(index));
        graph_.getProperties().set(controlKey, "Editable graph");
        graph_.setEventCallback(std::move(sendNode));
        region_.setPressAction([panel, index] { panel(SelectCurve { index }); });
        // The MPE gesture opens its connections. The lane is the shown curve instance.
        openConnections_ = [this, panel, index]
        {
            panel(OpenModulation { { FocusArea::Workspace, dot_.getComponentID() },
                                   ModulationSourceId { ModulatorKind::Expression, index, shown_ } });
        };
    }

    Box& region() noexcept { return region_; }
    CurveGraph& graph() noexcept { return graph_; }

    void layout(Box& panel, bool expanded, ExpressionBank bank)
    {
        auto area = expanded ? offset(geometry::expandedCurvePanel, geometry::expandedCurveX[static_cast<std::size_t>(index_)])
                             : repeat(geometry::curvePanel, index_, geometry::curveStep);
        if (!expanded && index_ == editorCurveCount - 1)
            area.setWidth(geometry::lastCurveWidth);
        const auto x = area.getX();
        const auto top = area.getY();
        region_.setRegion("Modulation/Expression curves", "Center", juce::String(index_ + 1));
        panel.place(region_, area);

        auto* title = bank == ExpressionBank::Mpe ? &mpeTitle_ : &standardTitle_;
        setChildren(region_, { title, &dot_, &load_, &save_, squares_[0].get(), squares_[1].get(), squares_[2].get(),
                               squares_[3].get(), &graph_ });
        region_.place(dot_, offset(geometry::curveDot, x, top));
        region_.place(*title, offset(geometry::curveTitle, x, top));
        for (int square = 0; square < squareCount; ++square)
            region_.place(*squares_[static_cast<std::size_t>(square)],
                          offset(geometry::curveSquare, x + geometry::curveSquareStep * square, top));
        region_.place(load_, rect(geometry::curveLoad).withX(area.getRight() - geometry::curveLoad.x).translated(0, top));
        region_.place(save_, rect(geometry::curveSave).withX(area.getRight() - geometry::curveSave.x).translated(0, top));
        if (expanded)
            region_.place(graph_, offset(geometry::expandedCurveGraph, x));
        else
            region_.place(graph_, offset(geometry::curveGraph, x).withWidth(area.getWidth() - 2 * geometry::curveGraph.x));
    }

    void update(const ModulationModel& modulation, ExpressionBank bank, bool enabled, bool readOnly, bool lockEnds,
                int instance, const EditorPanelState& state)
    {
        const auto dimension = dimensionAt(index_);
        // The preset has data for the MPE curves. The Standard curves show their empty state.
        std::array<const DimensionCurveModel*, squareCount> instances {};
        if (bank == ExpressionBank::Mpe)
            for (const auto& item : modulation.curves)
                if (item.dimension == dimension && item.instance >= 0 && item.instance < squareCount)
                    instances[static_cast<std::size_t>(item.instance)] = &item;
        // A square with no curve cannot show. The first stored instance then shows, or Curve 1 with the empty state.
        auto shown = juce::jlimit(0, squareCount - 1, instance);
        if (instances[static_cast<std::size_t>(shown)] == nullptr)
        {
            shown = 0;
            for (int square = 0; square < squareCount; ++square)
                if (instances[static_cast<std::size_t>(square)] != nullptr)
                {
                    shown = square;
                    break;
                }
        }
        const auto* curve = instances[static_cast<std::size_t>(shown)];
        fileSelection_.reset();
        const auto stored = curve != nullptr && curve->id.startsWith("expression.");
        if (stored)
            fileSelection_ = ExpressionCurveFileAction { ExpressionCurveFileOperation::Load,
                curve->id.fromFirstOccurrenceOf("expression.", false, false).toStdString(),
                curve->revision, curve->generation };
        const auto available = enabled && bank == ExpressionBank::Mpe && stored;
        auto load = load_.model();
        load.enabled = available && !readOnly;
        load_.setModel(std::move(load));
        auto save = save_.model();
        save.enabled = available && curve->fileSave;
        save_.setModel(std::move(save));
        std::vector<HelpNotice> fileNotices;
        if (enabled && bank == ExpressionBank::Standard)
            fileNotices.push_back(unsupported("The preset stores no curve for the Standard MIDI inputs.",
                                              "Select MPE to see the curves of the preset."));
        else if (enabled && !stored)
            fileNotices.push_back(unsupported("This curve has no preset file.", "Select a stored MPE curve."));
        else if (enabled && !curve->fileSave)
            fileNotices.push_back(unsupported("This preset format cannot save a curve file.", "Open a supported preset."));
        attachHelp(save_, workspaceHelp("workspace.expression.save", fileNotices));
        if (enabled && stored && readOnly)
            fileNotices.push_back(storedCurveNotice());
        attachHelp(load_, workspaceHelp("workspace.expression.load", std::move(fileNotices)));

        showCurve(graph_,
                  expressionCurve(curve, bank == ExpressionBank::Mpe ? dimension : MpeDimension::None, enabled,
                                  readOnly || curve == nullptr, lockEnds),
                  "Expression curve");
        std::vector<HelpNotice> notices;
        if (enabled && bank == ExpressionBank::Standard)
            notices.push_back(unsupported("The preset stores no curve for the Standard MIDI inputs.",
                                          "Select MPE to see the curves of the preset."));
        else if (enabled && curve == nullptr)
            notices.push_back(unsupported("The preset stores no curve for this gesture.", "Select a gesture curve that has points."));
        else if (enabled && readOnly)
            notices.push_back(storedCurveNotice());
        // The region help also covers the title and the background of the curve panel.
        attachGraphHelp(region_, graph_, workspaceHelp("workspace.expression.graph", std::move(notices)));
        dot_.setHue(bank == ExpressionBank::Mpe ? colour(dimensionColour(dimension)) : colour(tokens::colour::secondaryInk));
        dot_.setEnabled(enabled);
        shown_ = shown;
        // Only an MPE gesture has connections. A right-click on a Standard input keeps the normal click.
        const auto connections = enabled && bank == ExpressionBank::Mpe;
        dot_.onContext = connections ? openConnections_ : nullptr;
        region_.setContextAction(connections ? openConnections_ : nullptr);
        region_.setSelected(state.curve == index_);
        // Each square shows one stored instance of the gesture curve. A square with no stored curve takes no input.
        // When no instance is stored, Curve 1 still selects the curve panel with the empty state.
        for (int square = 0; square < squareCount; ++square)
        {
            auto& button = *squares_[static_cast<std::size_t>(square)];
            const auto stored =
                instances[static_cast<std::size_t>(square)] != nullptr || (curve == nullptr && square == 0);
            button.setState(square == shown);
            button.setEnabled(enabled && stored);
            std::vector<HelpNotice> squareNotices;
            if (enabled && !stored && bank == ExpressionBank::Mpe)
                squareNotices.push_back(unsupported("The preset stores no Curve " + juce::String(square + 1)
                                                        + " for this gesture.",
                                                    "Select a curve square that has a curve."));
            else if (enabled && !stored)
                squareNotices.push_back(unsupported("The preset stores no curve for the Standard MIDI inputs.",
                                                    "Select MPE to see the curves of the preset."));
            attachHelp(button, workspaceHelp("workspace.expression.square", std::move(squareNotices)));
        }
    }

private:
    void file(const EditorPanelCallback& panel, ExpressionCurveFileOperation operation)
    {
        if (panel && fileSelection_)
        {
            auto action = *fileSelection_;
            action.operation = operation;
            panel(std::move(action));
        }
    }

    int index_;
    int shown_ { 0 };
    std::function<void()> openConnections_;
    std::optional<ExpressionCurveFileAction> fileSelection_;
    Box region_;
    TextLine mpeTitle_;
    TextLine standardTitle_;
    WorkspaceButton dot_;
    IconButton load_;
    IconButton save_;
    std::array<std::unique_ptr<WorkspaceButton>, squareCount> squares_;
    CurveGraph graph_;
};

/**
 * The controls of one Math instance: the operation and the Source 1, Source 2,
 * and Scale Factor knobs. The Lag operation adds its amount. The Quantise
 * operation adds its resolution.
 */
class MathView
{
public:
    MathView(int index, SchemaControls& controls)
        : section_("Math " + juce::String(index + 1)),
          operation_(controls.selector(section_ + " Mode", "Operation")),
          knobs_ { &controls.value(section_ + " Source 1 Amount", "Source 1"),
                   &controls.value(section_ + " Source 2 Amount", "Source 2"),
                   &controls.value(section_ + " Scale Factor", "Scale Factor") },
          lag_(controls.value(section_ + " Lag Amount", "Lag")),
          quantise_(controls.value(section_ + " Quantise Resolution", "Steps"))
    {
        region_.setRegion("Math and Random/Math", "Right");
        setChildren(region_, { &operation_, &lag_, &quantise_, knobs_[0], knobs_[1], knobs_[2] });
    }

    Box& region() noexcept { return region_; }

    void layout(Box& panel)
    {
        panel.place(region_, rect(geometry::mathBody));
        region_.place(operation_, rect(geometry::mathOperation));
        region_.place(lag_, rect(geometry::mathExtra));
        region_.place(quantise_, rect(geometry::mathExtra));
        for (std::size_t knob = 0; knob < knobs_.size(); ++knob)
            region_.place(*knobs_[knob], repeat(geometry::mathKnob, static_cast<int>(knob), geometry::mathKnobStep));
    }

    void update(const ControlValues& values)
    {
        const auto operation = choiceText(values, section_ + " Mode");
        lag_.setVisible(operation == "Lag");
        quantise_.setVisible(operation == "Quantise");
    }

private:
    juce::String section_;
    Box region_;
    Bare<ComboBox>& operation_;
    std::array<juce::Component*, 3> knobs_;
    juce::Component& lag_;
    juce::Component& quantise_;
};

/** One Random row: the source dot with its name and the output polarity. */
class RandomRow
{
public:
    RandomRow(int index, SchemaControls& controls, EditorPanelCallback panel)
        : index_(index),
          dot_(WorkspaceButton::Style::SourceDot, "workspace.random.dot." + juce::String(index),
               index < 4 ? "RANDOM " + juce::String(index + 1) : juce::String("FLIP FLOP")),
          // The Flip Flop row has its own component ID. Its fields property names the Flip Flop field.
          polarity_(index < 4 ? controls.selector("Randomise " + juce::String(index + 1), "Output polarity", true)
                              : controls.selector("Flip Flop 1", "Output polarity", true, "workspace.random.flipflop"))
    {
        if (index >= 4)
            polarity_.getProperties().set(fieldsKey, "Flip Flop 1");
        region_.setRegion("Math and Random/Random", "Right", juce::String(index + 1));
        setChildren(region_, { &dot_, &polarity_ });
        const auto source = index < 4 ? ModulationSourceId { ModulatorKind::Random, index }
                                      : ModulationSourceId { ModulatorKind::FlipFlop, 0 };
        dot_.onClick = [panel, source] { panel(SelectModulator { source }); };
        attachHelp(dot_, workspaceHelp("workspace.random.dot"));
    }

    Box& region() noexcept { return region_; }

    void layout(Box& panel)
    {
        const auto row = repeat(geometry::randomRow, index_, 0, geometry::randomStep);
        panel.place(region_, row);
        region_.place(dot_, offset(geometry::randomDot, 0, row.getY()));
        region_.place(polarity_, offset(geometry::randomPolarity, 0, row.getY()));
    }

    void update(bool enabled, const EditorPanelState& state)
    {
        const auto source = index_ < 4 ? ModulationSourceId { ModulatorKind::Random, index_ }
                                       : ModulationSourceId { ModulatorKind::FlipFlop, 0 };
        dot_.setEnabled(enabled);
        dot_.setState(false, state.activeSource && *state.activeSource == source);
    }

private:
    int index_;
    Box region_;
    WorkspaceButton dot_;
    Bare<ComboBox>& polarity_;
};

/** One Mod Matrix row: source group, transfer function, destination, amount, and delete. */
class MatrixRow final : public Box
{
public:
    MatrixRow(
        ControlEventCallback send,
        std::function<void(int)> edit,
        std::function<void(int)> toggleGroup)
        : source_(WorkspaceButton::Style::Disclosure, "workspace.matrix.group", "SOURCE"),
          curve_(WorkspaceButton::Style::CurvePreview, {}, "TRANSFER FUNCTION"),
          edit_("Edit", ActionButton::Variant::Secondary),
          delete_("DELETE", ActionButton::Variant::Secondary)
    {
        source_.setWantsKeyboardFocus(true);
        destination_.control.setEventCallback(send);
        amount_.control.setEventCallback(send);
        curve_.getProperties().set(controlKey, "Read-only graph");
        edit_.setCompact(true);
        delete_.setCompact(true);
        edit_.onClick = [this, edit = std::move(edit)] { edit(number_ - 1); };
        delete_.onClick = [this, send] { send({ delete_.getComponentID(), ControlGesture::Commit, 0.0 }); };
        source_.onClick = [this, toggleGroup = std::move(toggleGroup)]
            { toggleGroup(sourceIndex_); };
        setChildren(sourceRegion_, { &source_ });
        setChildren(*this, { &sourceRegion_, &curve_, &edit_, &destination_, &amount_, &delete_ });
    }

    void setModel(const ModulationConnectionModel& connection, int number, int group,
                  const ModulationModel& owner, bool enabled)
    {
        number_ = number;
        sourceIndex_ = connection.source;
        group_ = group;
        setRegion("Modulation/Matrix", "Center", juce::String(number));
        sourceRegion_.setRegion(
            "Modulation/Matrix", "Center",
            group > 0 ? juce::String(group) : juce::String());
        sourceRegion_.setVisible(group > 0);
        source_.setComponentID(connection.id + ".group");
        source_.setTitle(owner.sources[static_cast<std::size_t>(connection.source)]);
        source_.setTooltip(owner.sources[static_cast<std::size_t>(connection.source)]);
        source_.setState(true);
        const auto help = [&](std::string_view id)
        {
            std::vector<HelpNotice> notices;
            if (enabled && owner.enabled && owner.readOnly)
                notices.push_back(connectionNotice("Solstice keeps the stored modulation connections of this preset."));
            return workspaceHelp(id, std::move(notices));
        };
        const auto choice = [&](const juce::String& suffix, const juce::String& label, int value, int count)
        {
            ControlModel model;
            model.id = connection.id + suffix;
            model.label = label;
            model.value = value;
            model.maximum = juce::jmax(0, count - 1);
            model.compact = true;
            model.enabled = enabled && owner.enabled;
            model.readOnly = owner.readOnly;
            model.help = help(suffix == ".source" ? "workspace.matrix.source" : "workspace.matrix.destination");
            return model;
        };
        destination_.control.setOptions(owner.destinations);
        destination_.control.setModel(choice(".destination", "DESTINATION", connection.destination,
                                             owner.destinations.size()));

        ControlModel amount;
        amount.id = connection.id + ".weight";
        amount.label = "AMOUNT";
        amount.value = connection.weight;
        amount.minimum = -1.0;
        amount.maximum = 1.0;
        amount.compact = true;
        amount.valueLine = true;
        amount.format = signedPercent;
        amount.enabled = enabled && owner.enabled;
        amount.readOnly = owner.readOnly;
        amount.help = help("workspace.matrix.amount");
        amount_.control.setModel(std::move(amount));
        curve_.setComponentID(connection.id + ".curve");
        curve_.setPreview(connection.curve);
        curve_.setEnabled(enabled && owner.enabled);
        attachHelp(curve_, help("workspace.matrix.curve"));
        edit_.setComponentID(connection.id + ".edit");
        edit_.setEnabled(enabled && owner.enabled);
        attachHelp(edit_, help("workspace.matrix.curve"));
        source_.setEnabled(enabled && owner.enabled);
        attachHelp(source_, help("workspace.matrix.source"));
        delete_.setComponentID(connection.id + ".delete");
        const auto removable = enabled && owner.enabled && !owner.readOnly;
        delete_.setEnabled(removable);
        attachHelp(delete_, workspaceHelp(
            "workspace.matrix.delete",
            removable ? std::vector<HelpNotice> {}
                      : std::vector<HelpNotice> {
                          connectionNotice(
                              "Solstice keeps the stored modulation connections of this preset.")
                      }));
    }

    void setRowState(bool visible, bool collapsed)
    {
        setVisible(visible);
        sourceRegion_.setVisible(group_ > 0);
        curve_.setVisible(!collapsed);
        edit_.setVisible(!collapsed);
        destination_.setVisible(!collapsed);
        amount_.setVisible(!collapsed);
        delete_.setVisible(!collapsed);
        source_.setState(!collapsed);
    }

    void layout(int top)
    {
        place(sourceRegion_, offset(geometry::matrixSource, 0, top));
        clearCaptions();
        if (group_ == 0)
            caption(source_.getTitle(), offset(geometry::matrixSource, 0, top),
                    tokens::type::compactButton, juce::Justification::centred);
        source_.setBounds(sourceRegion_.getLocalBounds());
        place(destination_, offset(geometry::matrixDestination, 0, top));
        place(amount_, offset(geometry::matrixAmount, 0, top));
        const auto curve = offset(geometry::matrixCurve, 0, top);
        const auto editWidth =
            juce::jmin(tokens::size::compactControlHeight, curve.getWidth());
        place(curve_, curve.withTrimmedRight(editWidth));
        place(edit_, curve.withTrimmedLeft(curve.getWidth() - editWidth));
        place(delete_, offset(geometry::matrixDelete, 0, top));
    }

    void focusAmount()
    {
        if (amount_.control.isShowing())
            amount_.control.grabKeyboardFocus();
    }

private:
    int number_ { 0 };
    int sourceIndex_ { 0 };
    int group_ { 0 };
    Box sourceRegion_;
    WorkspaceButton source_;
    WorkspaceButton curve_;
    ActionButton edit_;
    Bare<ComboBox> destination_;
    Bare<HorizontalSlider> amount_;
    ActionButton delete_;
};

/**
 * Runs a function after each pointer release in a macro control and its
 * children. A dial or a fader sends no Commit when a drag ends at its start
 * value, so the workspace closes the live gesture here.
 */
class GestureEnd final : public juce::MouseListener
{
public:
    explicit GestureEnd(std::function<void()> end) : end_(std::move(end)) {}

    void mouseUp(const juce::MouseEvent&) override { end_(); }

private:
    std::function<void()> end_;
};

// The start value of a macro from Macro 1 to Macro 5. A missing field gives 0.
double savedMacro(const ControlValues& values, int macro)
{
    const auto* spec = catalogSpec("Macro " + juce::String(macro + 1));
    const auto field = spec != nullptr ? fieldValue(values, *spec) : FieldValue {};
    return spec != nullptr && field.present ? juce::jlimit(0.0, 1.0, field.raw) : 0.0;
}

// The piano and the curve share one note axis. The graph X of a note is the key centre between the centres of C-2 and C8.
float keyCentre(const PianoKeyboard& piano, int note)
{
    return piano.keyBounds(note).getCentreX() + static_cast<float>(piano.getX());
}

double noteToAxis(const PianoKeyboard& piano, double note)
{
    const auto low = keyCentre(piano, pianoLowestNote);
    const auto high = keyCentre(piano, pianoHighestNote);
    const auto lower = juce::jlimit(pianoLowestNote, pianoHighestNote, static_cast<int>(std::floor(note)));
    const auto upper = juce::jmin(pianoHighestNote, lower + 1);
    const auto fraction = static_cast<float>(note - lower);
    const auto x = keyCentre(piano, lower) + (keyCentre(piano, upper) - keyCentre(piano, lower)) * fraction;
    return high > low ? static_cast<double>((x - low) / (high - low)) : 0.0;
}

double axisToNote(const PianoKeyboard& piano, double axis)
{
    const auto low = keyCentre(piano, pianoLowestNote);
    const auto high = keyCentre(piano, pianoHighestNote);
    const auto x = low + static_cast<float>(juce::jlimit(0.0, 1.0, axis)) * (high - low);
    for (int note = pianoLowestNote; note < pianoHighestNote; ++note)
    {
        const auto left = keyCentre(piano, note);
        const auto right = keyCentre(piano, note + 1);
        if (x <= right)
            return note + (right > left ? static_cast<double>((x - left) / (right - left)) : 0.0);
    }
    return pianoHighestNote;
}
} // namespace

bool operator==(const WorkspaceView& left, const WorkspaceView& right) noexcept
{
    return left.macros == right.macros && left.modulation == right.modulation && left.bank == right.bank
        && left.math == right.math && left.noteConfiguration == right.noteConfiguration
        && left.keytrackingCurve == right.keytrackingCurve
        && left.expressionCurve == right.expressionCurve
        && left.matrixCurve == right.matrixCurve;
}

struct LowerWorkspace::Parts
{
    explicit Parts(LowerWorkspace& owner);

    void layoutPanels(const EditorPanelState& state, const WorkspaceView& view);
    void update(const LowerWorkspaceModel& model, const EditorPanelState& state, const WorkspaceView& view,
                const std::array<double, liveMacroCount>& macros);
    void showMacros(const LowerWorkspaceModel& model, const std::array<double, liveMacroCount>& macros);
    void updateMatrix(const LowerWorkspaceModel& model);
    const ModulationConnectionModel* workspaceTransferRoute() const;
    void updateKeytracking(const LowerWorkspaceModel& model, const EditorPanelState& state, const WorkspaceView& view);
    std::optional<int> shownKeytrackingInstance() const;

    LowerWorkspace& owner;
    SchemaControls controls;
    Box root;

    Box macros { Box::Fill::Tile };
    Box macroRegion;
    IconButton reset;
    // Declared before the macro controls, so the listeners outlive the controls that hold them.
    std::vector<std::unique_ptr<GestureEnd>> gestureEnds;
    std::array<Knob, liveMacroCount> dials;
    std::array<VerticalSlider, liveMacroCount> faders;
    GraphFrame<XyPad> padFrame;
    XyPad& pad { padFrame.control };
    IconButton macroLayout;
    ActionButton rename { "Rename", ActionButton::Variant::Secondary };
    std::array<TextField, liveMacroCount> names;
    std::optional<std::uint64_t> namingGeneration;

    Box modulationTabs;
    WorkspaceButton panelsTab { WorkspaceButton::Style::Tab, "workspace.modulation.panels", "MOD PANELS" };
    WorkspaceButton matrixTab { WorkspaceButton::Style::Tab, "workspace.modulation.matrix", "MOD MATRIX" };
    Box modulationBody { Box::Fill::Tile };
    Box expressionHeader;
    WorkspaceButton mpe { WorkspaceButton::Style::Segment, "workspace.expression.mpe", "MPE" };
    WorkspaceButton standard { WorkspaceButton::Style::Segment, "workspace.expression.standard", "STANDARD" };
    IconButton noteSettings;
    IconButton expandExpression;
    IconButton collapseExpression;
    std::vector<std::unique_ptr<CurveView>> curves;
    Box matrix;
    Box matrixSearchRegion;
    SearchField matrixSearch;
    juce::Viewport matrixViewport;
    Box matrixContent;
    std::vector<std::unique_ptr<MatrixRow>> matrixRows;
    Box addRegion;
    Bare<ComboBox> addSource;
    Bare<ComboBox> addDestination;
    ActionButton addConnection { "ADD NEW CONNECTION", ActionButton::Variant::Secondary };
    int matrixDraftSource { -1 };
    int matrixDraftDestination { -1 };
    juce::String matrixFilter;
    std::set<int> matrixCollapsed;
    std::optional<std::pair<std::string, std::string>> matrixRoute;
    Box transferRegion { Box::Fill::Tile };
    CurveGraph transferGraph;
    IconButton transferReset;
    IconButton transferCopy;
    IconButton transferExport;
    IconButton transferImport;
    IconButton transferCollapse;
    IconButton transferClose;

    Box math { Box::Fill::Tile };
    Box mathTabs;
    std::array<std::unique_ptr<WorkspaceButton>, mathCount + 1> mathTabButtons;
    std::vector<std::unique_ptr<MathView>> maths;
    std::vector<std::unique_ptr<RandomRow>> randoms;

    Box envelopes { Box::Fill::Tile };
    Box envelopeTabs;
    std::array<std::unique_ptr<WorkspaceButton>, envelopeCount> envelopeTabButtons;
    IconButton expandEnvelopes;
    Box envelopeHeader;
    IconButton collapseEnvelopes;
    std::vector<std::unique_ptr<EnvelopeView>> envelopeViews;

    Box lfos { Box::Fill::Tile };
    Box lfoTabs;
    std::array<std::unique_ptr<WorkspaceButton>, editorLfoTabCount> lfoTabButtons;
    IconButton expandLfos;
    Box lfoExpandedTabs;
    WorkspaceButton lfosTab { WorkspaceButton::Style::Tab, "workspace.lfos.all", "LFOS 1-5" };
    WorkspaceButton multiModTab1 { WorkspaceButton::Style::Tab, "workspace.lfos.multimod.0", "MULTI-MOD 1" };
    WorkspaceButton multiModTab2 { WorkspaceButton::Style::Tab, "workspace.lfos.multimod.1", "MULTI-MOD 2" };
    IconButton collapseLfos;
    std::vector<std::unique_ptr<LfoView>> lfoViews;
    std::vector<std::unique_ptr<MultiModView>> multiMods;

    Box info { Box::Fill::Tile };
    Box infoRegion;
    Readout voiceMode { "VOICE MODE" };
    Readout slideMode { "PRESET SLIDE MODE" };

    Box keytracking { Box::Fill::Tile };
    Box keytrackingRegion;
    WorkspaceButton keytrackingDot { WorkspaceButton::Style::SourceDot, "workspace.keytracking.dot",
                                     "Select Keytracking source", false };
    std::array<std::unique_ptr<WorkspaceButton>, squareCount> keytrackingSquares;
    Bare<ComboBox> keytrackingMode;
    Box strip;
    GraphFrame<CurveGraph> keytrackingFrame;
    CurveGraph& keytrackingCurve { keytrackingFrame.control };
    PianoKeyboard piano;

    Box noteCard { Box::Fill::Tile };
    Box noteModeRegion;
    WorkspaceButton noteMpe { WorkspaceButton::Style::Tab, "workspace.notes.mpe", "MPE" };
    WorkspaceButton noteStandard { WorkspaceButton::Style::Tab, "workspace.notes.standard", "STANDARD" };
    Box noteChannels;
    Box noteBends;
    std::array<Bare<ComboBox>, 4> noteSelectors;
    Box noteActions;
    IconButton noteClose;

    // The arrangement that the panels show now. A new arrangement adds the children again, so it runs only on a change.
    struct Arrangement
    {
        WorkspaceExpansion expansion { WorkspaceExpansion::None };
        int envelope { -1 };
        int lfo { -1 };
        MacroLayout macros { MacroLayout::Dials };
        ExpressionBank bank { ExpressionBank::Mpe };
        bool operator==(const Arrangement& other) const noexcept
        {
            return expansion == other.expansion && envelope == other.envelope && lfo == other.lfo
                && macros == other.macros && bank == other.bank;
        }
    };
    std::optional<Arrangement> arranged;
    std::vector<std::vector<GraphPoint>> keytrackingPoints;
    int shownKeytrackingSource { -1 };
};

LowerWorkspace::Parts::Parts(LowerWorkspace& workspace)
    : owner(workspace), controls([&workspace](const ControlEvent& event) { workspace.send(event); })
{
    const auto panel = [&workspace](const EditorPanelAction& action) { workspace.sendPanel(action); };
    const ControlEventCallback send = [&workspace](const ControlEvent& event) { workspace.send(event); };
    root.setCanvasOrigin(rect(tokens::canvas::workspace));

    // MACROS: reset, the five macros as dials or faders, the X/Y pad between Macro X and Macro Y, and the layout icon.
    root.addAndMakeVisible(macros);
    root.place(macros, rect(tokens::canvas::macros));
    macros.caption("MACROS", rect(geometry::macrosTitle), tokens::type::sectionTitle, juce::Justification::centred);
    macroRegion.setRegion("Macros", "Left");
    // A preset stores a start value for each macro in Macro 1 to Macro 5. The dials, faders, and pad reset to it.
    macroRegion.getProperties().set(fieldsKey, fieldList({ "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Macro 5" }));
    macros.addAndMakeVisible(macroRegion);
    macros.place(macroRegion, rect(tokens::canvas::macros));
    reset.setModel(iconModel("workspace.macros.reset", "Reset macros", Icon::Reset));
    reset.setEventCallback([&workspace](const ItemEvent&)
    {
        for (int macro = 0; macro < liveMacroCount; ++macro)
            workspace.sendLive(macro, ControlGesture::Commit, savedMacro(workspace.model_.values, macro));
    });
    for (int macro = 0; macro < liveMacroCount; ++macro)
    {
        const auto live = [&workspace, macro](const ControlEvent& event) { workspace.sendLive(macro, event.gesture, event.value); };
        dials[static_cast<std::size_t>(macro)].setEventCallback(live);
        faders[static_cast<std::size_t>(macro)].setEventCallback(live);
        gestureEnds.push_back(std::make_unique<GestureEnd>([&workspace, macro] { workspace.endLive(macro); }));
        dials[static_cast<std::size_t>(macro)].addMouseListener(gestureEnds.back().get(), true);
        faders[static_cast<std::size_t>(macro)].addMouseListener(gestureEnds.back().get(), true);
    }
    pad.setEventCallback([&workspace](const XyEvent& event)
    {
        workspace.sendLive(macroX, event.gesture, event.x);
        workspace.sendLive(macroY, event.gesture, event.y);
    });
    gestureEnds.push_back(std::make_unique<GestureEnd>([&workspace]
    {
        workspace.endLive(macroX);
        workspace.endLive(macroY);
    }));
    pad.addMouseListener(gestureEnds.back().get(), true);
    macroLayout.setEventCallback([&workspace](const ItemEvent&)
    {
        auto view = workspace.view_;
        view.macros = view.macros == MacroLayout::Dials ? MacroLayout::Faders : MacroLayout::Dials;
        workspace.changeView(view);
    });
    setChildren(macroRegion, { &reset, &dials[0], &faders[0], &dials[1], &faders[1], &dials[2], &faders[2], &dials[3],
                               &faders[3], &padFrame, &dials[4], &faders[4], &macroLayout });
    macroRegion.place(reset, rect(geometry::macroReset));
    macroRegion.place(macroLayout, rect(geometry::macroLayout));
    macroRegion.addAndMakeVisible(rename);
    macroRegion.place(rename, rect(geometry::macroRename));
    rename.setComponentID("workspace.macros.rename");
    rename.setCompact(true);
    rename.onClick = [this, &workspace]
    {
        if (namingGeneration)
        {
            for (auto& name : names)
                name.commitEdit();
            namingGeneration.reset();
        }
        else
            namingGeneration = workspace.model_.structure.documentGeneration;
        arranged.reset();
        workspace.update();
    };
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        macroRegion.addChildComponent(names[i]);
        macroRegion.place(names[i], rect(geometry::macroDials[i]));
        names[i].setEventCallback([this, &workspace, i](const TextEvent& event)
        {
            if (event.gesture == TextGesture::Commit && namingGeneration)
                workspace.send(RenameMacro { static_cast<int>(i), event.text.trim(), *namingGeneration });
        });
    }

    // The modulation tabs over the MOD PANELS curves or the MOD MATRIX connections.
    modulationTabs.setRegion("Modulation/Tabs", "Center");
    root.addAndMakeVisible(modulationTabs);
    root.caption("Right-click a knob for modulation", rect(geometry::modulationHint), tokens::type::caption);
    root.place(modulationTabs, rect(geometry::modulationTabs));
    setChildren(modulationTabs, { &panelsTab, &matrixTab });
    modulationTabs.place(panelsTab, rect(geometry::panelsTab));
    modulationTabs.place(matrixTab, rect(geometry::matrixTab));
    panelsTab.onClick = [&workspace]
    {
        auto view = workspace.view_;
        view.modulation = ModulationView::Panels;
        workspace.changeView(view);
    };
    matrixTab.onClick = [&workspace]
    {
        // The matrix uses the normal row, so an expanded expression view closes first.
        if (workspace.state_.expansion == WorkspaceExpansion::Expression)
            workspace.sendPanel(ToggleExpansion { WorkspaceExpansion::Expression });
        auto view = workspace.view_;
        view.modulation = ModulationView::Matrix;
        workspace.changeView(view);
    };

    root.addAndMakeVisible(modulationBody);
    expressionHeader.setRegion("Modulation/Expression header", "Center");
    modulationBody.addAndMakeVisible(expressionHeader);
    noteSettings.setModel(iconModel("workspace.expression.notes", "Note configuration", Icon::Settings));
    expandExpression.setModel(iconModel("workspace.expression.expand", "Expand expression curves", Icon::Expand));
    collapseExpression.setModel(iconModel("workspace.expression.collapse", "Collapse expression curves", Icon::Collapse));
    mpe.onClick = [&workspace]
    {
        auto view = workspace.view_;
        view.bank = ExpressionBank::Mpe;
        workspace.changeView(view);
    };
    standard.onClick = [&workspace]
    {
        auto view = workspace.view_;
        view.bank = ExpressionBank::Standard;
        workspace.changeView(view);
    };
    noteSettings.setEventCallback([&workspace](const ItemEvent&)
    {
        auto view = workspace.view_;
        view.noteConfiguration = !view.noteConfiguration;
        workspace.changeView(view);
    });
    const auto toggleExpression = [panel](const ItemEvent&) { panel(ToggleExpansion { WorkspaceExpansion::Expression }); };
    expandExpression.setEventCallback(toggleExpression);
    collapseExpression.setEventCallback(toggleExpression);
    setChildren(expressionHeader, { &mpe, &standard, &noteSettings, &expandExpression, &collapseExpression });
    for (int index = 0; index < editorCurveCount; ++index)
    {
        const auto selectInstance = [&workspace, index](int instance)
        {
            auto view = workspace.view_;
            view.expressionCurve[static_cast<std::size_t>(index)] = instance;
            workspace.changeView(view);
        };
        curves.push_back(std::make_unique<CurveView>(index, panel, selectInstance,
                                                     [&workspace](const NodeEvent& event) { workspace.send(event); }));
        modulationBody.addAndMakeVisible(curves.back()->region());
    }

    modulationBody.addAndMakeVisible(matrix);
    matrixSearchRegion.setRegion("Modulation/Matrix", "Center");
    matrix.addAndMakeVisible(matrixSearchRegion);
    matrixSearchRegion.addAndMakeVisible(matrixSearch);
    matrixSearch.getProperties().set(controlKey, "Search field");
    matrixSearch.setEventCallback([this](const TextEvent& event)
    {
        matrixFilter = event.text.trim();
        updateMatrix(owner.model());
    });
    matrix.addAndMakeVisible(matrixViewport);
    matrixViewport.setViewedComponent(&matrixContent, false);
    matrixViewport.setScrollBarsShown(true, false);
    matrix.addAndMakeVisible(addRegion);
    addRegion.setRegion("Modulation/Add connection", "Center");
    addConnection.setCompact(true);
    addConnection.setEnabled(false);
    addConnection.setComponentID("route.add");
    addSource.control.setEventCallback([this](const ControlEvent& event)
    {
        matrixDraftSource = juce::roundToInt(event.value);
        updateMatrix(owner.model());
    });
    addDestination.control.setEventCallback([this](const ControlEvent& event)
    {
        matrixDraftDestination = juce::roundToInt(event.value);
        updateMatrix(owner.model());
    });
    addConnection.onClick = [this]
    {
        if (matrixDraftSource >= 0 && matrixDraftDestination >= 0)
        {
            const auto source = matrixDraftSource;
            const auto destination = matrixDraftDestination;
            matrixDraftSource = -1;
            matrixDraftDestination = -1;
            matrixFilter.clear();
            matrixCollapsed.erase(source);
            owner.send(ControlEvent {
                "route.add." + juce::String(source) + "."
                    + juce::String(destination),
                ControlGesture::Commit, 0.0 });
            updateMatrix(owner.model());
            const auto& rows = owner.model().structure.modulation.connections;
            for (std::size_t index = 0; index < rows.size(); ++index)
                if (rows[index].source == source && rows[index].destination == destination)
                {
                    matrixViewport.setViewPosition(0, matrixRows[index]->getY());
                    matrixRows[index]->focusAmount();
                    break;
                }
        }
    };
    setChildren(addRegion, { &addSource, &addDestination, &addConnection });

    transferRegion.setRegion("Modulation/Transfer function", "Center", "Open route");
    matrix.addChildComponent(transferRegion);
    transferReset.setModel(iconModel("workspace.matrix.curve.reset", "Reset curve", Icon::Reset));
    transferCopy.setModel(iconModel("workspace.matrix.curve.copy", "Copy curve", Icon::Duplicate));
    transferExport.setModel(iconModel("workspace.matrix.curve.export", "Export curve", Icon::File));
    transferImport.setModel(iconModel("workspace.matrix.curve.import", "Import curve", Icon::Import));
    transferCollapse.setModel(iconModel("workspace.matrix.curve.collapse", "Collapse", Icon::Collapse));
    transferClose.setModel(iconModel("workspace.matrix.curve.close", "Close", Icon::Close));
    const auto closeTransfer = [&workspace](const ItemEvent&)
    {
        auto view = workspace.view();
        view.matrixCurve.reset();
        workspace.changeView(view);
    };
    transferCollapse.setEventCallback(closeTransfer);
    transferClose.setEventCallback(closeTransfer);
    transferReset.setEventCallback([&workspace, this](const ItemEvent&)
    {
        if (workspace.view().matrixCurve)
            workspace.send(ControlEvent {
                "route." + juce::String(*workspace.view().matrixCurve) + ".reset",
                ControlGesture::Commit, 0.0 });
    });
    transferCopy.setEventCallback([this](const ItemEvent&)
    {
        const auto* route = workspaceTransferRoute();
        if (route == nullptr)
            return;
        juce::StringArray points;
        for (std::size_t index = 0; index < route->curve.size(); ++index)
            points.add(
                juce::String(route->curve[index].x, 6) + " "
                + juce::String(route->curve[index].y, 6) + " "
                + juce::String(
                    index < route->bends.size() ? route->bends[index] : 0.0,
                    6));
        juce::SystemClipboard::copyTextToClipboard(points.joinIntoString("\n"));
    });
    const auto fileAction = [this, &workspace](ui::RouteCurveFileOperation operation)
    {
        const auto index = workspace.view().matrixCurve;
        const auto* route = workspaceTransferRoute();
        if (index && route)
            workspace.sendPanel(ui::RouteCurveFileAction { operation, static_cast<std::size_t>(*index),
                route->revision, route->generation, route->storedSource, route->storedDestination });
    };
    transferExport.setEventCallback([fileAction](const ItemEvent&) { fileAction(ui::RouteCurveFileOperation::Export); });
    transferImport.setEventCallback([fileAction](const ItemEvent&) { fileAction(ui::RouteCurveFileOperation::Import); });
    transferGraph.setEventCallback([&workspace](const NodeEvent& event) { workspace.send(event); });
    setChildren(transferRegion, { &transferGraph, &transferReset, &transferCopy, &transferExport,
                                  &transferImport, &transferCollapse, &transferClose });

    // MATH 1 to MATH 4 and RANDOM. Each Math tab shows one instance. RANDOM shows the five random sources.
    root.addAndMakeVisible(math);
    root.place(math, rect(tokens::canvas::math));
    mathTabs.setRegion("Math and Random/Tabs", "Right");
    math.addAndMakeVisible(mathTabs);
    math.place(mathTabs, rect(geometry::mathTabs));
    for (int index = 0; index <= mathCount; ++index)
    {
        const auto isRandom = index == mathCount;
        auto button = std::make_unique<WorkspaceButton>(
            WorkspaceButton::Style::SourceTab, isRandom ? juce::String("workspace.random") : "workspace.math." + juce::String(index),
            isRandom ? juce::String("RANDOM") : "MATH " + juce::String(index + 1));
        button->onClick = [&workspace, index, isRandom]
        {
            if (!isRandom)
            {
                auto view = workspace.view_;
                view.math = index;
                workspace.changeView(view);
            }
            workspace.sendPanel(SelectMathTab { isRandom ? MathTab::Random : MathTab::Math });
        };
        if (!isRandom)
            button->onContext = [&workspace, index, id = button->getComponentID()]
            { workspace.sendPanel(OpenModulation { { FocusArea::Workspace, id }, ModulationSourceId { ModulatorKind::Math, index } }); };
        mathTabs.addAndMakeVisible(*button);
        mathTabs.place(*button, repeat(geometry::mathTab, index, geometry::mathTabStep));
        mathTabButtons[static_cast<std::size_t>(index)] = std::move(button);
    }
    for (int index = 0; index < mathCount; ++index)
    {
        maths.push_back(std::make_unique<MathView>(index, controls));
        math.addAndMakeVisible(maths.back()->region());
        maths.back()->layout(math);
    }
    for (int index = 0; index < randomCount; ++index)
    {
        randoms.push_back(std::make_unique<RandomRow>(index, controls, panel));
        math.addAndMakeVisible(randoms.back()->region());
        randoms.back()->layout(math);
    }

    // The envelope group: AMP ENV and ENV 2 to ENV 5.
    root.addAndMakeVisible(envelopes);
    envelopeTabs.setRegion("Envelopes/Tabs", "Left");
    envelopes.addAndMakeVisible(envelopeTabs);
    for (int index = 0; index < envelopeCount; ++index)
    {
        auto button = std::make_unique<WorkspaceButton>(WorkspaceButton::Style::SourceTab,
                                                        "workspace.envelope." + juce::String(index), envelopeName(index));
        button->onClick = [panel, index] { panel(SelectModulator { { ModulatorKind::Envelope, index } }); };
        button->onContext = [panel, index, id = button->getComponentID()]
        { panel(OpenModulation { { FocusArea::Workspace, id }, ModulationSourceId { ModulatorKind::Envelope, index } }); };
        envelopeTabs.addAndMakeVisible(*button);
        envelopeTabButtons[static_cast<std::size_t>(index)] = std::move(button);
    }
    expandEnvelopes.setModel(iconModel("workspace.envelopes.expand", "Expand envelopes", Icon::Expand));
    expandEnvelopes.setEventCallback([panel](const ItemEvent&) { panel(ToggleExpansion { WorkspaceExpansion::Envelopes }); });
    envelopeTabs.addAndMakeVisible(expandEnvelopes);
    envelopeHeader.setRegion("Envelopes/Header", "Full");
    envelopes.addAndMakeVisible(envelopeHeader);
    collapseEnvelopes.setModel(iconModel("workspace.envelopes.collapse", "Collapse envelopes", Icon::Collapse));
    collapseEnvelopes.setEventCallback([panel](const ItemEvent&) { panel(ToggleExpansion { WorkspaceExpansion::Envelopes }); });
    envelopeHeader.addAndMakeVisible(collapseEnvelopes);
    envelopeHeader.caption("ENVELOPES 1-5", rect(geometry::envelopesTitle), tokens::type::sectionTitle);
    for (int index = 0; index < envelopeCount; ++index)
    {
        envelopeViews.push_back(std::make_unique<EnvelopeView>(index, controls, panel, send));
        envelopes.addAndMakeVisible(envelopeViews.back()->region());
    }

    // The LFO and Multi-mod group: LFO 1 to LFO 5, MULTI-MOD 1, and MULTI-MOD 2.
    root.addAndMakeVisible(lfos);
    lfoTabs.setRegion("LFO and Multi-mod/Tabs", "Right");
    lfos.addAndMakeVisible(lfoTabs);
    for (int index = 0; index < editorLfoTabCount; ++index)
    {
        auto button = std::make_unique<WorkspaceButton>(WorkspaceButton::Style::SourceTab,
                                                        "workspace.lfo." + juce::String(index), lfoName(index));
        button->onClick = [panel, index] { panel(SelectModulator { { ModulatorKind::Lfo, index } }); };
        button->onContext = [panel, index, id = button->getComponentID()]
        { panel(OpenModulation { { FocusArea::Workspace, id }, ModulationSourceId { ModulatorKind::Lfo, index } }); };
        lfoTabs.addAndMakeVisible(*button);
        lfoTabButtons[static_cast<std::size_t>(index)] = std::move(button);
    }
    expandLfos.setModel(iconModel("workspace.lfos.expand", "Expand LFO and Multi-mod", Icon::Expand));
    expandLfos.setEventCallback([panel](const ItemEvent&) { panel(ToggleExpansion { WorkspaceExpansion::Lfos }); });
    lfoTabs.addAndMakeVisible(expandLfos);
    lfoExpandedTabs.setRegion("LFO and Multi-mod/Tabs", "Full");
    lfos.addAndMakeVisible(lfoExpandedTabs);
    collapseLfos.setModel(iconModel("workspace.lfos.collapse", "Collapse LFO and Multi-mod", Icon::Collapse));
    collapseLfos.setEventCallback([panel](const ItemEvent&) { panel(ToggleExpansion { WorkspaceExpansion::Lfos }); });
    // In the expanded view a tab shows the LFO overview or one Multi-mod. A click on the shown tab does nothing.
    lfosTab.onClick = [&workspace, panel]
    {
        if (workspace.state_.lfo >= lfoCount)
            panel(SelectModulator { { ModulatorKind::Lfo, 0 } });
    };
    for (int index = 0; index < multiModCount; ++index)
    {
        auto& tab = index == 0 ? multiModTab1 : multiModTab2;
        tab.onClick = [&workspace, panel, index]
        {
            if (workspace.state_.lfo != lfoCount + index)
                panel(SelectModulator { { ModulatorKind::Lfo, lfoCount + index } });
        };
        tab.onContext = [panel, index, id = tab.getComponentID()]
        {
            panel(OpenModulation { { FocusArea::Workspace, id },
                                   ModulationSourceId { ModulatorKind::Lfo, lfoCount + index } });
        };
    }
    setChildren(lfoExpandedTabs, { &lfosTab, &multiModTab1, &multiModTab2, &collapseLfos });
    for (int index = 0; index < lfoCount; ++index)
    {
        lfoViews.push_back(std::make_unique<LfoView>(index, controls, panel));
        lfos.addAndMakeVisible(lfoViews.back()->region());
    }
    for (int index = 0; index < multiModCount; ++index)
    {
        multiMods.push_back(std::make_unique<MultiModView>(index, controls, panel, send,
            [&workspace](const NodeEvent& event) { workspace.send(event); }));
        lfos.addAndMakeVisible(multiMods.back()->region());
        lfos.addAndMakeVisible(multiMods.back()->graphRegion());
    }

    // The Info panel: the voice and slide readout. The shell draws control help over this panel.
    root.addAndMakeVisible(info);
    root.place(info, rect(tokens::canvas::info));
    infoRegion.setRegion("Footer/Info", "Left");
    info.addAndMakeVisible(infoRegion);
    info.place(infoRegion, rect(tokens::canvas::info));
    setChildren(infoRegion, { &voiceMode, &slideMode });
    infoRegion.place(voiceMode, rect(geometry::voiceMode));
    infoRegion.place(slideMode, rect(geometry::slideMode));

    // KEYTRACKING: the source dot, the four curve squares, the mode, and the curve on the piano note axis.
    root.addAndMakeVisible(keytracking);
    root.place(keytracking, rect(tokens::canvas::keytracking));
    keytracking.caption("KEYTRACKING", rect(geometry::keytrackingTitle), tokens::type::status);
    keytrackingRegion.setRegion("Footer/Keytracking", "Right");
    keytracking.addAndMakeVisible(keytrackingRegion);
    keytracking.place(keytrackingRegion, rect(tokens::canvas::keytracking));
    for (int index = 0; index < squareCount; ++index)
    {
        auto button = std::make_unique<WorkspaceButton>(WorkspaceButton::Style::Square,
                                                        "workspace.keytracking.curve." + juce::String(index + 1),
                                                        "Curve " + juce::String(index + 1));
        button->onClick = [&workspace, index]
        {
            auto view = workspace.view_;
            view.keytrackingCurve = index;
            workspace.changeView(view);
        };
        keytrackingSquares[static_cast<std::size_t>(index)] = std::move(button);
    }
    keytrackingDot.onClick = [this]
    {
        if (shownKeytrackingSource >= 0)
            owner.sendPanel(SelectModulator { { ModulatorKind::Keytracking, shownKeytrackingSource } });
    };
    keytrackingMode.control.setOptions({ "Add", "Scale", "Limit MAX", "Limit MIN" });
    keytrackingMode.control.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit && shownKeytrackingSource >= 0)
            owner.send(SetKeytrackingMode { shownKeytrackingSource + 1, static_cast<KeytrackingMode>(juce::roundToInt(event.value)),
                                            owner.model().structure.documentGeneration });
    });
    keytrackingCurve.setComponentID("workspace.keytracking.graph");
    keytrackingCurve.getProperties().set(controlKey, "Editable graph");
    keytrackingCurve.setEventCallback([this](const NodeEvent& event)
    {
        // The graph X follows the piano keys. The preset stores the note position from C-2 to C8.
        auto converted = event;
        converted.position.x = axisToNote(piano, event.position.x) / pianoHighestNote;
        owner.send(converted);
    });
    piano.setGestureCallback([&workspace](const PianoGestureAction& action)
    {
        if (workspace.pianoCallback_)
            workspace.pianoCallback_(action);
    });
    setChildren(strip, { &keytrackingFrame, &piano });
    setChildren(keytrackingRegion, { &keytrackingDot, keytrackingSquares[0].get(), keytrackingSquares[1].get(),
                                     keytrackingSquares[2].get(), keytrackingSquares[3].get(), &keytrackingMode, &strip });
    keytrackingRegion.place(keytrackingDot, rect(geometry::keytrackingDot));
    for (int index = 0; index < squareCount; ++index)
        keytrackingRegion.place(*keytrackingSquares[static_cast<std::size_t>(index)],
                                repeat(geometry::keytrackingSquare, index, geometry::keytrackingSquareStep));
    keytrackingRegion.place(keytrackingMode, rect(geometry::keytrackingMode));
    keytrackingRegion.place(strip, rect(geometry::keytrackingStrip));
    strip.place(piano, rect(geometry::keytrackingPiano));
    {
        // The curve plot starts at the centre of C-2 and ends at the centre of C8. The graph insets its plot by half a
        // node and the outline.
        const auto inset = juce::roundToInt(tokens::size::thumbDiameter * 0.5f + tokens::size::hairline);
        const auto keys = geometry::keytrackingPiano.x;
        const auto left = juce::roundToInt(piano.keyBounds(pianoLowestNote).getCentreX()) + keys - inset;
        const auto right = juce::roundToInt(piano.keyBounds(pianoHighestNote).getCentreX()) + keys + inset;
        strip.place(keytrackingFrame, rect(geometry::keytrackingCurve).withX(left).withWidth(right - left));
    }

    // NOTE CONFIGURATION opens over the first workspace row.
    root.addChildComponent(noteCard);
    root.place(noteCard, rect(geometry::noteCard));
    const auto page = juce::String("Note configuration");
    noteModeRegion.setRegion("Mode", "Center", dash(), page);
    noteChannels.setRegion("Channel settings", "Center", dash(), page);
    noteBends.setRegion("Pitch bend settings", "Center", dash(), page);
    noteActions.setRegion("Actions", "Center", dash(), page);
    for (auto* region : { &noteModeRegion, &noteChannels, &noteBends, &noteActions })
        noteCard.addAndMakeVisible(*region);
    noteCard.place(noteModeRegion, rect(geometry::noteModes));
    noteCard.place(noteChannels, rect(geometry::noteChannels));
    noteCard.place(noteBends, rect(geometry::noteBends));
    noteCard.place(noteActions, rect(geometry::noteActions));
    setChildren(noteModeRegion, { &noteMpe, &noteStandard });
    noteModeRegion.place(noteMpe, rect(geometry::noteMpe));
    noteModeRegion.place(noteStandard, rect(geometry::noteStandard));
    const auto mode = [&workspace](bool enabled)
    {
        auto input = workspace.model_.input;
        if (workspace.noteCallback_ && workspace.model_.nativeInput && input.enabled != enabled)
        {
            input.enabled = enabled;
            workspace.noteCallback_(input);
        }
    };
    noteMpe.onClick = [mode] { mode(true); };
    noteStandard.onClick = [mode] { mode(false); };
    for (std::size_t row = 0; row < noteSelectors.size(); ++row)
    {
        noteSelectors[row].control.setEventCallback([&workspace, row](const ControlEvent& event)
        {
            if (!workspace.noteCallback_ || !workspace.model_.nativeInput)
                return;
            auto input = workspace.model_.input;
            const auto index = juce::roundToInt(event.value);
            if (row == 0 && input.enabled)
                input.upperZone = index == 1;
            else if (row == 0)
                input.notes.standardChannel = index;
            else if (row == 1 && input.enabled)
                input.memberChannels = index + 1;
            else if (index >= 0 && index < static_cast<int>(midi::bendRanges.size()))
            {
                auto& range = !input.enabled ? input.notes.standardBend
                    : row == 2 ? input.notes.memberBend : input.notes.globalBend;
                range = midi::bendRanges[static_cast<std::size_t>(index)];
            }
            workspace.noteCallback_(input);
        });
    }
    setChildren(noteChannels, { &noteSelectors[0], &noteSelectors[1] });
    setChildren(noteBends, { &noteSelectors[2], &noteSelectors[3] });
    noteChannels.place(noteSelectors[0], repeat(geometry::noteSelector, 0, 0, geometry::noteSettingStep));
    noteChannels.place(noteSelectors[1], repeat(geometry::noteSelector, 1, 0, geometry::noteSettingStep));
    noteBends.place(noteSelectors[2], repeat(geometry::noteSelector, 2, 0, geometry::noteSettingStep));
    noteBends.place(noteSelectors[3], repeat(geometry::noteSelector, 3, 0, geometry::noteSettingStep));
    noteClose.setModel(iconModel("workspace.notes.close", "Close", Icon::Close));
    noteClose.setEventCallback([&workspace](const ItemEvent&)
    {
        auto view = workspace.view_;
        view.noteConfiguration = false;
        workspace.changeView(view);
    });
    setChildren(noteActions, { &noteClose });
    noteActions.place(noteClose, rect(geometry::noteClose));

    // The help of the controls that do not change with the model. The update functions set the other help.
    attachHelp(macroLayout, workspaceHelp("workspace.macros.layout"));
    attachHelp(panelsTab, workspaceHelp("workspace.modulation.panels"));
    attachHelp(matrixTab, workspaceHelp("workspace.modulation.matrix"));
    attachHelp(mpe, workspaceHelp("workspace.expression.mpe"));
    attachHelp(standard, workspaceHelp("workspace.expression.standard"));
    attachHelp(noteSettings, workspaceHelp("workspace.expression.notes"));
    attachHelp(expandExpression, workspaceHelp("workspace.expression.expand"));
    attachHelp(collapseExpression, workspaceHelp("workspace.expression.collapse"));
    attachHelp(addConnection, workspaceHelp("workspace.matrix.add"));
    for (int index = 0; index <= mathCount; ++index)
        attachHelp(*mathTabButtons[static_cast<std::size_t>(index)],
                   workspaceHelp(index == mathCount ? "workspace.random" : "workspace.math.tab"));
    for (auto& button : envelopeTabButtons)
        attachHelp(*button, workspaceHelp("workspace.envelope.tab"));
    attachHelp(expandEnvelopes, workspaceHelp("workspace.envelopes.expand"));
    attachHelp(collapseEnvelopes, workspaceHelp("workspace.envelopes.collapse"));
    for (int index = 0; index < editorLfoTabCount; ++index)
        attachHelp(*lfoTabButtons[static_cast<std::size_t>(index)],
                   workspaceHelp(index < lfoCount ? "workspace.lfo.tab" : "workspace.multimod.tab"));
    attachHelp(lfosTab, workspaceHelp("workspace.lfos.all"));
    attachHelp(multiModTab1, workspaceHelp("workspace.multimod.tab"));
    attachHelp(multiModTab2, workspaceHelp("workspace.multimod.tab"));
    attachHelp(expandLfos, workspaceHelp("workspace.lfos.expand"));
    attachHelp(collapseLfos, workspaceHelp("workspace.lfos.collapse"));
    attachHelp(keytrackingDot, workspaceHelp("workspace.keytracking.dot"));
    attachHelp(noteMpe, workspaceHelp("workspace.notes.mpe"));
    attachHelp(noteStandard, workspaceHelp("workspace.notes.standard"));
    attachHelp(noteClose, workspaceHelp("workspace.notes.close"));
}

void LowerWorkspace::Parts::layoutPanels(const EditorPanelState& state, const WorkspaceView& view)
{
    const Arrangement next { state.expansion, state.envelope, state.lfo, view.macros, view.bank };
    if (arranged && *arranged == next)
        return;
    arranged = next;

    const auto expression = state.expansion == WorkspaceExpansion::Expression;
    const auto envelopesOpen = state.expansion == WorkspaceExpansion::Envelopes;
    const auto lfosOpen = state.expansion == WorkspaceExpansion::Lfos;

    // An expanded view replaces its rows. The footer stays in place.
    macros.setVisible(!expression);
    math.setVisible(!expression);
    envelopes.setVisible(!expression && !lfosOpen);
    lfos.setVisible(!expression && !envelopesOpen);

    const auto faderLayout = view.macros == MacroLayout::Faders;
    for (std::size_t macro = 0; macro < dials.size(); ++macro)
    {
        dials[macro].setVisible(!faderLayout && !namingGeneration);
        faders[macro].setVisible(faderLayout && !namingGeneration);
        names[macro].setVisible(namingGeneration.has_value());
        macroRegion.place(dials[macro], rect(geometry::macroDials[macro]));
        macroRegion.place(faders[macro], rect(geometry::macroFaders[macro]));
    }
    macroRegion.place(padFrame, rect(faderLayout ? geometry::faderPad : geometry::dialPad));
    padFrame.setVisible(!namingGeneration);
    macroLayout.setVisible(!namingGeneration);
    reset.setVisible(!namingGeneration);

    root.place(modulationBody, rect(expression ? geometry::expandedModulation : tokens::canvas::modulationBody));
    modulationBody.place(expressionHeader, rect(expression ? geometry::expandedExpressionHeader : geometry::expressionHeader));
    expressionHeader.place(mpe, rect(expression ? geometry::expandedBankMpe : geometry::bankMpe));
    expressionHeader.place(standard, rect(expression ? geometry::expandedBankStandard : geometry::bankStandard));
    expressionHeader.place(noteSettings, rect(expression ? geometry::expandedNoteSettings : geometry::noteSettings));
    expressionHeader.place(expandExpression, rect(geometry::expandExpression));
    expressionHeader.place(collapseExpression, rect(geometry::collapseExpression));
    expandExpression.setVisible(!expression);
    collapseExpression.setVisible(expression);
    for (auto& curve : curves)
        curve->layout(modulationBody, expression, view.bank);
    modulationBody.place(matrix, rect(tokens::canvas::modulationBody));
    const auto matrixSearchBounds =
        rect(geometry::matrixViewport).withY(geometry::matrixCaptionY)
            .withHeight(geometry::matrixCaptionHeight + tokens::space::xs);
    matrix.place(matrixSearchRegion, matrixSearchBounds);
    matrixSearchRegion.place(matrixSearch, rect(geometry::matrixSearch));
    const auto draft = rect(geometry::matrixDraft);
    matrix.place(addRegion, draft);
    addRegion.place(addSource, offset(geometry::matrixSource, 0, draft.getY()));
    addRegion.place(addDestination, offset(geometry::matrixDestination, 0, draft.getY()));
    addRegion.place(addConnection, offset(geometry::matrixAmount, 0, draft.getY()));
    matrix.place(matrixViewport, rect(geometry::matrixViewport).withTrimmedTop(geometry::matrixRowStep));
    matrix.place(transferRegion, rect(geometry::matrixViewport));
    auto transferArea = transferRegion.getLocalBounds();
    auto toolbar = transferArea.removeFromTop(tokens::size::controlHeight);
    transferRegion.place(transferClose, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferCollapse, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferImport, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferExport, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferCopy, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferReset, toolbar.removeFromRight(tokens::size::compactControlHeight));
    transferRegion.place(transferGraph, transferArea);

    root.place(envelopes, rect(envelopesOpen ? geometry::expandedRow : tokens::canvas::envelopes));
    envelopes.place(envelopeTabs, rect(geometry::envelopeTabs));
    for (int index = 0; index < envelopeCount; ++index)
        envelopeTabs.place(*envelopeTabButtons[static_cast<std::size_t>(index)],
                           repeat(geometry::envelopeTab, index, geometry::envelopeTabStep));
    envelopeTabs.place(expandEnvelopes, rect(geometry::expandEnvelopes));
    envelopes.place(envelopeHeader, rect(geometry::expandedHeader));
    envelopeHeader.place(collapseEnvelopes, rect(geometry::collapseEnvelopes));
    envelopeTabs.setVisible(!envelopesOpen);
    envelopeHeader.setVisible(envelopesOpen);
    for (int index = 0; index < envelopeCount; ++index)
    {
        auto& envelope = *envelopeViews[static_cast<std::size_t>(index)];
        envelope.layout(envelopes, envelopesOpen, index);
        envelope.region().setVisible(envelopesOpen || index == state.envelope);
    }

    root.place(lfos, rect(lfosOpen ? geometry::expandedRow : tokens::canvas::lfos));
    lfos.place(lfoTabs, rect(geometry::lfoTabs));
    for (int index = 0; index < editorLfoTabCount; ++index)
        lfoTabs.place(*lfoTabButtons[static_cast<std::size_t>(index)], repeat(geometry::lfoTab, index, geometry::lfoTabStep));
    lfoTabs.place(expandLfos, rect(geometry::expandLfos));
    lfos.place(lfoExpandedTabs, rect(geometry::expandedHeader));
    lfoExpandedTabs.place(lfosTab, rect(geometry::lfosAllTab));
    lfoExpandedTabs.place(multiModTab1, rect(geometry::multiModTab1));
    lfoExpandedTabs.place(multiModTab2, rect(geometry::multiModTab2));
    lfoExpandedTabs.place(collapseLfos, rect(geometry::collapseLfos));
    lfoTabs.setVisible(!lfosOpen);
    lfoExpandedTabs.setVisible(lfosOpen);
    const auto multiModShown = state.lfo >= lfoCount;
    for (int index = 0; index < lfoCount; ++index)
    {
        auto& lfo = *lfoViews[static_cast<std::size_t>(index)];
        lfo.layout(lfos, lfosOpen, index);
        lfo.region().setVisible(!multiModShown && (lfosOpen || index == state.lfo));
    }
    for (int index = 0; index < multiModCount; ++index)
    {
        auto& multiMod = *multiMods[static_cast<std::size_t>(index)];
        multiMod.layout(lfos, lfosOpen);
        multiMod.region().setVisible(state.lfo == lfoCount + index);
        multiMod.graphRegion().setVisible(state.lfo == lfoCount + index);
    }
}

void LowerWorkspace::Parts::showMacros(const LowerWorkspaceModel& model, const std::array<double, liveMacroCount>& values)
{
    const auto available = model.enabled && model.liveMacros.available;
    std::vector<HelpNotice> notices;
    if (model.enabled && !model.liveMacros.available)
        notices.push_back(liveMacroNotice());
    static const std::array<const char*, liveMacroCount> helpIds { "workspace.macro.1", "workspace.macro.2",
                                                                   "workspace.macro.3", "workspace.macro.x",
                                                                   "workspace.macro.y" };
    for (int macro = 0; macro < liveMacroCount; ++macro)
    {
        ControlModel control;
        control.id = liveMacroId(macro);
        control.label = liveMacroLabel(macro, model.structure.macroDescriptions);
        control.value = values[static_cast<std::size_t>(macro)];
        control.valueText = percentText(control.value);
        control.format = percentText;
        control.defaultValue = savedMacro(model.values, macro);
        control.enabled = available;
        // Equator2 shows the macro number or axis in the middle of each macro dial.
        static const std::array<const char*, liveMacroCount> caps { "1", "2", "3", "X", "Y" };
        control.capText = caps[static_cast<std::size_t>(macro)];
        control.help = workspaceHelp(helpIds[static_cast<std::size_t>(macro)], notices);
        dials[static_cast<std::size_t>(macro)].setModel(control);
        faders[static_cast<std::size_t>(macro)].setModel(std::move(control));
    }

    auto xy = model.structure.macroPad;
    xy.label = "X/Y pad";
    xy.x = values[macroX];
    xy.y = values[macroY];
    xy.compact = true;
    xy.enabled = xy.enabled && available;
    pad.setModel(std::move(xy));
    attachGraphHelp(padFrame, pad,
                    workspaceHelp("workspace.macros.pad", notices,
                                  "Macro X " + percentText(values[macroX]) + ", Macro Y " + percentText(values[macroY])));
}

const ModulationConnectionModel* LowerWorkspace::Parts::workspaceTransferRoute() const
{
    const auto route = owner.view().matrixCurve;
    const auto& connections = owner.model().structure.modulation.connections;
    if (!route || *route < 0 || static_cast<std::size_t>(*route) >= connections.size())
        return nullptr;
    const auto& selected = connections[static_cast<std::size_t>(*route)];
    if (matrixRoute && (!selected.storedSource.empty() || !selected.storedDestination.empty())
        && (selected.storedSource != matrixRoute->first || selected.storedDestination != matrixRoute->second))
        return nullptr;
    return &selected;
}

void LowerWorkspace::Parts::updateMatrix(const LowerWorkspaceModel& model)
{
    const auto& modulation = model.structure.modulation;
    const auto count = modulation.connections.size();
    if (matrixRows.size() != count)
    {
        matrixRows.clear();
        for (std::size_t index = 0; index < count; ++index)
            matrixRows.push_back(std::make_unique<MatrixRow>(
                [this](const ControlEvent& event) { owner.send(event); },
                [this](int route)
                {
                    auto view = owner.view();
                    if (route >= 0 && static_cast<std::size_t>(route) < owner.model().structure.modulation.connections.size())
                    {
                        const auto& selected = owner.model().structure.modulation.connections[static_cast<std::size_t>(route)];
                        matrixRoute = std::pair { selected.storedSource, selected.storedDestination };
                    }
                    view.matrixCurve = route;
                    owner.changeView(view);
                },
                [this](int source)
                {
                    if (!matrixCollapsed.insert(source).second)
                        matrixCollapsed.erase(source);
                    updateMatrix(owner.model());
                }));
        matrixContent.removeAllChildren();
        for (auto& row : matrixRows)
            matrixContent.addAndMakeVisible(*row);
    }

    const auto structural =
        modulation.readOnly || !(model.structure.structureEditable || model.structure.structuralEdits);
    auto shown = modulation;
    shown.readOnly = structural;
    std::map<int, std::size_t> groupRows;
    std::map<int, bool> groupMatches;
    const auto matches = [&](const ModulationConnectionModel& connection)
    {
        if (matrixFilter.isEmpty())
            return true;
        if (connection.source < 0
            || connection.source >= modulation.sources.size()
            || connection.destination < 0
            || connection.destination >= modulation.destinations.size())
            return false;
        return modulation.sources[connection.source].containsIgnoreCase(matrixFilter)
            || modulation.destinations[connection.destination]
                .containsIgnoreCase(matrixFilter);
    };
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& connection = modulation.connections[index];
        groupRows.try_emplace(connection.source, index);
        groupMatches[connection.source] |= matches(connection);
    }

    std::map<int, int> groupNumbers;
    auto group = 0;
    int visibleRows = 0;
    const auto content = rect(geometry::matrixViewport).withTop(geometry::matrixContentTop);
    matrixContent.setCanvasOrigin(content);
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& connection = modulation.connections[index];
        const auto first = groupRows.at(connection.source);
        const auto groupNumber = first == index
            ? groupNumbers[connection.source] = ++group : 0;
        matrixRows[index]->setModel(
            connection, static_cast<int>(index) + 1,
            groupNumber, shown, model.enabled);
        const auto collapsed = matrixFilter.isEmpty()
            && matrixCollapsed.count(connection.source) != 0;
        const auto matching = matches(connection);
        const auto visible = matrixFilter.isEmpty()
            ? (!collapsed || first == index)
            : groupMatches[connection.source] && (matching || first == index);
        matrixRows[index]->setRowState(
            visible,
            collapsed || (!matching && first == index));
        if (visible)
        {
            const auto row = repeat(geometry::matrixRow, visibleRows++, 0, geometry::matrixRowStep);
            matrixContent.place(*matrixRows[index], row);
            matrixRows[index]->layout(row.getY());
        }
    }
    matrixContent.setSize(content.getWidth() - matrixViewport.getScrollBarThickness(),
                          geometry::matrixRow.y - content.getY() + visibleRows * geometry::matrixRowStep);

    const auto adds = model.enabled && modulation.enabled && !structural
        && !modulation.sources.isEmpty() && !modulation.destinations.isEmpty();
    matrixDraftSource = juce::jlimit(
        -1, static_cast<int>(modulation.sources.size()) - 1, matrixDraftSource);
    matrixDraftDestination = juce::jlimit(
        -1, static_cast<int>(modulation.destinations.size()) - 1,
        matrixDraftDestination);

    TextModel search;
    search.id = "workspace.matrix.search";
    search.label = "Search connections";
    search.labelVisible = false;
    search.placeholder = "Search connections";
    search.text = matrixFilter;
    search.enabled = model.enabled;
    search.compact = true;
    search.help = workspaceHelp("workspace.matrix.search");
    matrixSearch.setModel(std::move(search));

    // Keep the stored endpoint index when common choices move to the top of a long menu.
    const auto draftChoices = [](const juce::StringArray& labels, const juce::String& prefix)
    {
        std::vector<SelectorChoice> choices;
        for (int index = 0; index < labels.size(); ++index)
            choices.push_back({ labels[index], static_cast<double>(index) });
        std::stable_partition(choices.begin(), choices.end(),
                              [&](const auto& choice) { return choice.label.startsWith(prefix); });
        return choices;
    };
    ControlModel source;
    source.id = "route.add.source";
    source.label = "Choose source";
    if (matrixDraftSource < 0)
        source.valueText = source.label;
    source.value = matrixDraftSource;
    source.minimum = -1.0;
    source.maximum = static_cast<double>(modulation.sources.size()) - 1.0;
    source.compact = true;
    source.enabled = adds;
    source.readOnly = !adds;
    source.help = workspaceHelp("workspace.matrix.source");
    addSource.control.setChoices(draftChoices(modulation.sources, "Macro "));
    addSource.control.setModel(std::move(source));

    ControlModel destination;
    destination.id = "route.add.destination";
    destination.label = "Choose destination";
    if (matrixDraftDestination < 0)
        destination.valueText = destination.label;
    destination.value = matrixDraftDestination;
    destination.minimum = -1.0;
    destination.maximum = static_cast<double>(modulation.destinations.size()) - 1.0;
    destination.compact = true;
    destination.enabled = adds;
    destination.readOnly = !adds;
    destination.help = workspaceHelp("workspace.matrix.destination");
    addDestination.control.setChoices(draftChoices(modulation.destinations, "Filter "));
    addDestination.control.setModel(std::move(destination));

    const auto addReady =
        adds && matrixDraftSource >= 0 && matrixDraftDestination >= 0;
    addConnection.setEnabled(addReady);
    const auto existing = std::find_if(modulation.connections.begin(), modulation.connections.end(),
        [&](const auto& row) { return row.source == matrixDraftSource && row.destination == matrixDraftDestination; });
    const auto duplicate = addReady && existing != modulation.connections.end();
    addConnection.setButtonText(duplicate ? "SHOW CONNECTION" : "ADD NEW CONNECTION");
    addConnection.setTitle(addConnection.getButtonText());
    const juce::String hint = !adds ? "Open an editable preset to add a connection."
        : duplicate ? "Already connected. Show the connection to edit its amount."
        : addReady ? "Add the connection, then drag the amount."
        : matrixDraftSource >= 0 ? "Choose the destination that this source controls."
        : matrixDraftDestination >= 0 ? "Choose a source for this destination."
        : "Choose a source and a destination. Then add the connection.";
    matrixSearchRegion.clearCaptions();
    matrixSearchRegion.caption(hint, matrixSearchRegion.canvas().withLeft(geometry::matrixSource.x)
        .withRight(geometry::matrixSearch.x - tokens::space::xs), tokens::type::caption);
    addRegion.clearCaptions();
    if (adds)
        addRegion.caption(duplicate ? "Amount: " + signedPercent(existing->weight) : juce::String("Amount: +50%"),
                          rect(geometry::matrixDraft).withLeft(geometry::matrixCurve.x),
                          tokens::type::caption);
    std::vector<HelpNotice> addNotices;
    if (!adds)
        addNotices.push_back({
            HelpNoticeKind::Unsupported,
            "This preset keeps its stored modulation connections.",
            "Open an editable preset to add a connection."
        });
    else if (!addReady)
        addNotices.push_back({
            HelpNoticeKind::DisabledDependency,
            "Choose both controls first.",
            "Select a source and a destination to add the connection."
        });
    auto addHelp = workspaceHelp("workspace.matrix.add", std::move(addNotices));
    if (duplicate && addHelp)
    {
        addHelp->title = addConnection.getButtonText();
        addHelp->summary = hint;
        addHelp->detail = "The connection keeps its current amount.";
    }
    attachHelp(addConnection, addHelp);

    auto* route = workspaceTransferRoute();
    transferRegion.setVisible(route != nullptr);
    if (route == nullptr)
        return;
    const auto locked = structural || route->curveLocked.isNotEmpty();

    CurveModel curve;
    curve.id = route->id + ".curve";
    curve.label = "Transfer function";
    curve.enabled = model.enabled;
    curve.readOnly = locked;
    curve.editsNodes = !locked;
    curve.bends = !route->bends.empty();
    for (std::size_t index = 0; index < route->curve.size(); ++index)
    {
        const auto end = index == 0 || index + 1 == route->curve.size();
        curve.nodes.push_back({
            "Point " + juce::String(static_cast<int>(index) + 1),
            route->curve[index],
            { end ? route->curve[index].x : route->curve[index - 1].x, 0.0 },
            { end ? route->curve[index].x : route->curve[index + 1].x, 1.0 },
            !end,
            true,
            false,
            false,
            index < route->bends.size() ? route->bends[index] : 0.0
        });
    }
    transferGraph.setModel(std::move(curve));
    transferGraph.getProperties().set(controlKey, "Editable graph");

    transferReset.setEnabled(model.enabled && !locked && route->curve.size() >= 2);
    transferCopy.setEnabled(model.enabled);
    auto exportModel = transferExport.model();
    exportModel.enabled = model.enabled && route->curve.size() >= 2;
    transferExport.setModel(std::move(exportModel));
    auto importModel = transferImport.model();
    importModel.enabled = model.enabled && !locked;
    transferImport.setModel(std::move(importModel));
    transferCollapse.setEnabled(true);
    transferClose.setEnabled(true);
    attachGraphHelp(
        transferRegion, transferGraph,
        workspaceHelp("workspace.matrix.curve"));
    attachHelp(
        transferReset, workspaceHelp(
            "workspace.matrix.curve",
            locked ? std::vector<HelpNotice> {
                connectionNotice(
                    route->curveLocked.isNotEmpty() ? route->curveLocked : "This preset keeps the stored transfer curve.")
            } : std::vector<HelpNotice> {}));
    attachHelp(transferCopy, workspaceHelp("workspace.matrix.curve"));
    attachHelp(
        transferExport,
        workspaceHelp("workspace.matrix.curve"));
    attachHelp(
        transferImport,
        workspaceHelp("workspace.matrix.curve", structural || route->curveLocked.isNotEmpty()
            ? std::vector<HelpNotice> { connectionNotice(route->curveLocked.isNotEmpty()
                ? route->curveLocked : "This preset keeps the stored transfer curve.") } : std::vector<HelpNotice> {}));
    attachHelp(
        transferCollapse,
        workspaceHelp("workspace.matrix.curve"));
    attachHelp(transferClose, workspaceHelp("workspace.matrix.curve"));
}

std::optional<int> LowerWorkspace::Parts::shownKeytrackingInstance() const
{
    const auto shown = shownKeytrackingSquare(owner.model().structure.keytracking, owner.view().keytrackingCurve);
    return shown >= 0 ? std::optional<int> { shown } : std::nullopt;
}

void LowerWorkspace::Parts::updateKeytracking(const LowerWorkspaceModel& model, const EditorPanelState& state,
                                              const WorkspaceView& view)
{
    const auto& curvesData = model.structure.keytracking;
    const auto count = static_cast<int>(curvesData.size());
    const auto shown = shownKeytrackingSquare(curvesData, view.keytrackingCurve);
    const auto* data = keytrackingAt(curvesData, shown);
    shownKeytrackingSource = shown;
    keytrackingDot.setEnabled(model.enabled && shownKeytrackingSource >= 0);
    keytrackingDot.setState(false,
                            state.activeSource
                                && *state.activeSource
                                       == ModulationSourceId { ModulatorKind::Keytracking, shownKeytrackingSource });
    std::vector<HelpNotice> dotNotices;
    if (model.enabled && shownKeytrackingSource < 0)
        dotNotices.push_back({ HelpNoticeKind::DisabledDependency,
                               "The preset stores no available Keytracking curve.",
                               "Open a preset that stores a Keytracking curve." });
    attachHelp(keytrackingDot, workspaceHelp("workspace.keytracking.dot", std::move(dotNotices)));
    for (int index = 0; index < squareCount; ++index)
    {
        auto& square = *keytrackingSquares[static_cast<std::size_t>(index)];
        const auto present = keytrackingAt(curvesData, index) != nullptr;
        square.setState(index == shown);
        square.setEnabled(model.enabled && present);
        std::vector<HelpNotice> notices;
        if (model.enabled && !present)
            notices.push_back({ HelpNoticeKind::DisabledDependency,
                                count == 0 ? juce::String("The preset stores no keytracking curve.")
                                           : "The preset stores no Curve " + juce::String(index + 1) + ".",
                                count == 0 ? juce::String("Open a preset that stores a keytracking curve.")
                                           : juce::String("Use the square of a stored curve.") });
        attachHelp(square, workspaceHelp("workspace.keytracking.square", std::move(notices)));
    }

    {
        ControlModel mode;
        mode.id = "workspace.keytracking.mode";
        mode.label = "Keytracking mode";
        mode.maximum = 3.0;
        mode.compact = true;
        mode.readOnly = true;
        mode.enabled = model.enabled && data != nullptr;
        std::vector<HelpNotice> notices;
        if (data != nullptr)
        {
            if (data->mode == KeytrackingMode::Unknown)
            {
                // A value that matches no choice shows the stored token, so an unknown mode never shows as Add.
                mode.value = -1.0;
                mode.valueText = "Mode " + data->modeToken;
                notices.push_back(unsupported("The preset stores the unknown keytracking mode " + data->modeToken
                                                  + ". Solstice keeps this value in the preset.",
                                              "Open the preset in Equator2 to change the mode."));
            }
            else
            {
                mode.value = static_cast<double>(static_cast<int>(data->mode));
                mode.readOnly = !model.structure.structuralEdits;
                if (mode.readOnly)
                    notices.push_back(unsupported("This preset is read-only.", "Open an editable preset."));
            }
        }
        else
        {
            mode.value = -1.0;
            mode.valueText = "None";
            notices.push_back(unsupported("The preset stores no keytracking curve.",
                                          "Open a preset that stores a keytracking curve."));
        }
        mode.help = workspaceHelp("workspace.keytracking.mode", std::move(notices));
        keytrackingMode.control.setModel(std::move(mode));
    }

    CurveModel curve;
    curve.label = "Keytracking curve";
    curve.enabled = model.enabled;
    const auto editsPoints = model.structure.structureEditable || model.structure.structuralEdits;
    curve.readOnly = !editsPoints;
    curve.editsNodes = editsPoints;
    if (data != nullptr)
    {
        curve.id = data->id;
        std::vector<GraphPoint> axis;
        for (const auto& point : data->points)
            axis.push_back({ noteToAxis(piano, point.x * pianoHighestNote), point.y });
        for (std::size_t index = 0; index < axis.size(); ++index)
        {
            curve.nodes.push_back({ data->name + " point " + juce::String(static_cast<int>(index) + 1),
                                    axis[index],
                                    { index > 0 ? axis[index - 1].x : 0.0, 0.0 },
                                    { index + 1 < axis.size() ? axis[index + 1].x : 1.0, 1.0 } });
            // The preset keeps the two boundary points of a curve. A structural edit moves only the points between them.
            curve.nodes.back().readOnly =
                model.structure.structuralEdits && (index == 0 || index + 1 == axis.size());
        }
    }
    showCurve(keytrackingCurve, std::move(curve), "Keytracking curve");
    attachGraphHelp(keytrackingFrame, keytrackingCurve,
                    workspaceHelp("workspace.keytracking.graph",
                                  model.enabled && !editsPoints
                                      ? std::vector<HelpNotice> { storedCurveNotice() }
                                      : std::vector<HelpNotice> {}));

    PianoKeyboardModel keyboard;
    keyboard.id = "Keytracking Piano";
    keyboard.label = "Keytracking piano";
    keyboard.compact = true;
    // The piano edits no curve, so a read-only preset still plays.
    keyboard.enabled = model.enabled && model.pianoEnabled;
    keyboard.statusCaption = keyboard.enabled ? juce::String() : model.pianoStatus;
    if (piano.model().enabled != keyboard.enabled || piano.model().id != keyboard.id
        || piano.model().statusCaption != keyboard.statusCaption)
        piano.setModel(std::move(keyboard));
    // The strip help also covers the strip background around the curve.
    std::vector<HelpNotice> pianoNotices;
    if (model.enabled && !model.pianoEnabled)
        pianoNotices.push_back({ HelpNoticeKind::DisabledDependency,
                                 model.pianoStatus.isNotEmpty() ? model.pianoStatus
                                                                : juce::String("The VST3 host is not ready."),
                                 "Wait for VST3 Ready, or use Select VST3." });
    attachGraphHelp(strip, piano, workspaceHelp("workspace.keytracking.piano", std::move(pianoNotices)));
}

void LowerWorkspace::Parts::update(const LowerWorkspaceModel& model, const EditorPanelState& state,
                                   const WorkspaceView& view, const std::array<double, liveMacroCount>& values)
{
    const bool editable = model.enabled && model.structure.structuralEdits;
    if (namingGeneration && (!editable || *namingGeneration != model.structure.documentGeneration))
    {
        for (auto& name : names)
            name.cancelEdit();
        if (editable)
            namingGeneration = model.structure.documentGeneration;
        else
        {
            namingGeneration.reset();
            arranged.reset();
        }
    }
    rename.setEnabled(editable);
    rename.setButtonText(namingGeneration ? "Done" : "Rename");
    rename.setTitle(namingGeneration ? "Finish renaming macros" : "Rename macros");
    std::vector<HelpNotice> nameNotices;
    if (!editable)
        nameNotices.push_back(unsupported("Macro names cannot change in this preset.", "Open an editable preset to rename its macros."));
    attachHelp(rename, workspaceHelp("workspace.macros.rename", std::move(nameNotices)));
    if (namingGeneration)
        for (int macro = 0; macro < liveMacroCount; ++macro)
        {
            TextModel field;
            field.id = "workspace.macros.name." + juce::String(macro + 1);
            field.label = liveMacroLabel(macro);
            field.placeholder = field.label;
            for (const auto& item : model.structure.macroDescriptions)
                if (item.schemaId == "Macro " + juce::String(macro + 1))
                    field.text = item.text;
            field.compact = true;
            names[static_cast<std::size_t>(macro)].setModel(std::move(field));
        }
    layoutPanels(state, view);
    const auto enabled = model.enabled;
    controls.refresh(model.values, enabled);

    showMacros(model, values);
    reset.setModel(iconModel("workspace.macros.reset", "Reset macros", Icon::Reset,
                             enabled && model.liveMacros.available));
    attachHelp(reset, workspaceHelp("workspace.macros.reset",
                                    enabled && !model.liveMacros.available ? std::vector<HelpNotice> { liveMacroNotice() }
                                                                           : std::vector<HelpNotice> {}));
    macroLayout.setModel(iconModel("workspace.macros.layout", "Fader or dial layout", Icon::Faders, true,
                                   view.macros == MacroLayout::Faders));
    macroLayout.getProperties().set(controlKey, "Icon toggle");

    const auto panels = view.modulation == ModulationView::Panels;
    panelsTab.setState(panels);
    matrixTab.setState(!panels);
    expressionHeader.setVisible(panels);
    mpe.setState(view.bank == ExpressionBank::Mpe);
    standard.setState(view.bank == ExpressionBank::Standard);
    noteSettings.setModel(iconModel("workspace.expression.notes", "Note configuration", Icon::Settings, true,
                                    view.noteConfiguration));
    const auto structural =
        model.structure.modulation.readOnly || !(model.structure.structureEditable || model.structure.structuralEdits);
    for (std::size_t index = 0; index < curves.size(); ++index)
    {
        auto& curve = *curves[index];
        curve.region().setVisible(panels);
        curve.update(model.structure.modulation, view.bank, enabled, structural, model.structure.structuralEdits,
                     view.expressionCurve[index], state);
    }
    matrix.setVisible(!panels && state.expansion != WorkspaceExpansion::Expression);
    if (!panels)
        updateMatrix(model);

    const auto random = state.math == MathTab::Random;
    for (int index = 0; index <= mathCount; ++index)
        mathTabButtons[static_cast<std::size_t>(index)]->setState(index == mathCount ? random : !random && view.math == index);
    for (int index = 0; index < mathCount; ++index)
    {
        maths[static_cast<std::size_t>(index)]->region().setVisible(!random && view.math == index);
        maths[static_cast<std::size_t>(index)]->update(model.values);
    }
    for (auto& row : randoms)
    {
        row->region().setVisible(random);
        row->update(enabled, state);
    }

    const auto active = [&state](ModulatorKind kind, int index)
    { return state.activeSource && *state.activeSource == ModulationSourceId { kind, index }; };
    for (int index = 0; index < envelopeCount; ++index)
    {
        auto& tab = *envelopeTabButtons[static_cast<std::size_t>(index)];
        tab.setState(state.envelope == index, active(ModulatorKind::Envelope, index));
        tab.setEnabled(enabled);
        envelopeViews[static_cast<std::size_t>(index)]->update(model.values, enabled, state);
    }
    for (int index = 0; index < editorLfoTabCount; ++index)
    {
        auto& tab = *lfoTabButtons[static_cast<std::size_t>(index)];
        tab.setState(state.lfo == index, active(ModulatorKind::Lfo, index));
        tab.setEnabled(enabled);
    }
    lfosTab.setState(state.lfo < lfoCount);
    multiModTab1.setState(state.lfo == lfoCount);
    multiModTab2.setState(state.lfo == lfoCount + 1);
    for (auto& lfo : lfoViews)
        lfo->update(model.values, enabled, state);
    for (std::size_t index = 0; index < multiMods.size(); ++index)
        multiMods[index]->update(model.values, model.structure.multiModShapes[index],
                                 model.structure.multiModNodes[index], enabled, model.structure.structuralEdits);

    voiceMode.setValue(choiceText(model.values, "Voice Mode"));
    slideMode.setValue(choiceText(model.values, "Slide Absolute To Relative Mode Enabled"));
    updateKeytracking(model, state, view);

    noteCard.setVisible(view.noteConfiguration);
    const auto& input = model.input;
    noteMpe.setState(input.enabled);
    noteStandard.setState(!input.enabled);
    noteMpe.setEnabled(model.nativeInput);
    noteStandard.setEnabled(model.nativeInput);
    noteBends.setVisible(input.enabled);
    noteCard.clearCaptions();
    noteCard.caption("NOTE CONFIGURATION", rect(geometry::noteTitle), tokens::type::sectionTitle);
    const auto setting = [&](int row, const char* label, const char* help, const juce::StringArray& options, int value)
    {
        noteCard.caption(label, repeat(geometry::noteLabel, row, 0, geometry::noteSettingStep), tokens::type::status);
        auto& selector = noteSelectors[static_cast<std::size_t>(row)].control;
        ControlModel choice;
        choice.id = "workspace.notes." + juce::String(row);
        choice.label = label;
        choice.value = value;
        choice.maximum = options.size() - 1;
        choice.compact = true;
        choice.readOnly = !model.nativeInput;
        choice.help = model.nativeInput ? workspaceHelp(help)
            : workspaceHelp(help, { unsupported("Studio Player uses its own MIDI settings.",
                                               "Select the Solstice engine to edit these settings.") });
        if (selector.model().label != label)
            selector.setOptions(options);
        selector.setModel(std::move(choice));
    };
    juce::StringArray bends, channels;
    for (int range : midi::bendRanges)
        bends.add(juce::String(range));
    if (!input.enabled)
        channels.add("All");
    for (int channel = 1; channel <= (input.enabled ? 15 : 16); ++channel)
        channels.add(juce::String(channel));
    if (input.enabled)
    {
        setting(0, "GLOBAL CHANNEL", "workspace.notes.global-channel", { "1", "16" }, input.upperZone ? 1 : 0);
        setting(1, "NUMBER OF CHANNELS", "workspace.notes.channel-count", channels, input.memberChannels - 1);
        setting(2, "PER NOTE PITCHBEND RANGE", "workspace.notes.note-bend", bends,
                bends.indexOf(juce::String(input.notes.memberBend)));
        setting(3, "GLOBAL PITCHBEND RANGE", "workspace.notes.global-bend", bends,
                bends.indexOf(juce::String(input.notes.globalBend)));
    }
    else
    {
        setting(0, "MIDI CHANNEL", "workspace.notes.standard-channel", channels, input.notes.standardChannel);
        setting(1, "PITCHBEND RANGE", "workspace.notes.standard-bend", bends,
                bends.indexOf(juce::String(input.notes.standardBend)));
    }
}

LowerWorkspace::LowerWorkspace() : parts_(std::make_unique<Parts>(*this))
{
    setTitle("Workspace");
    addAndMakeVisible(parts_->root);
    model_.structure = synthStructureFixture();
    shownMacros_ = model_.liveMacros.values;
    update();
}

LowerWorkspace::~LowerWorkspace() = default;

void LowerWorkspace::setModel(LowerWorkspaceModel model)
{
    for (std::size_t lane = 0; lane < parts_->multiMods.size(); ++lane)
        if (model.structure.documentGeneration != model_.structure.documentGeneration
            || model.structure.multiModNodes[lane] != model_.structure.multiModNodes[lane])
            parts_->multiMods[lane]->graph().cancelDrag();
    model_ = std::move(model);
    shownMacros_ = model_.liveMacros.values;
    update();
    if (state_.activeSource && state_.activeSource->kind == ModulatorKind::Keytracking)
    {
        if (const auto instance = parts_->shownKeytrackingInstance())
            sendPanel(SelectKeytrackingCurve { *instance });
        else
            sendPanel(SelectModulator { *state_.activeSource });
    }
}

void LowerWorkspace::setPanelState(const EditorPanelState& state)
{
    state_ = state;
    update();
}

void LowerWorkspace::setView(WorkspaceView view)
{
    changeView(view);
}

void LowerWorkspace::setActionCallback(SynthPageCallback callback)
{
    callback_ = std::move(callback);
}

void LowerWorkspace::setPanelCallback(EditorPanelCallback callback)
{
    panelCallback_ = std::move(callback);
}

void LowerWorkspace::setPianoCallback(PianoGestureCallback callback)
{
    pianoCallback_ = std::move(callback);
}

void LowerWorkspace::setMacroCallback(MacroActionCallback callback)
{
    macroCallback_ = std::move(callback);
}

void LowerWorkspace::setNoteCallback(std::function<void(midi::NoteConfiguration)> callback)
{
    noteCallback_ = std::move(callback);
}

void LowerWorkspace::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    parts_->piano.setFeedback(std::move(feedback));
}

void LowerWorkspace::setLiveMacros(const LiveMacros& live)
{
    // A local gesture can show a value that the host did not take. The host value then replaces it.
    if (live == model_.liveMacros && shownMacros_ == live.values)
        return;
    model_.liveMacros = live;
    shownMacros_ = live.values;
    parts_->showMacros(model_, shownMacros_);
}

void LowerWorkspace::releaseNotes()
{
    parts_->piano.releaseGestures();
}

void LowerWorkspace::setExpressionMarkers(const std::array<std::optional<double>, 5>& inputs)
{
    for (std::size_t index = 0; index < inputs.size() && index < parts_->curves.size(); ++index)
        parts_->curves[index]->graph().setMarker(inputs[index]);
}

juce::String LowerWorkspace::voiceModeText() const
{
    return parts_->voiceMode.value();
}

juce::String LowerWorkspace::slideModeText() const
{
    return parts_->slideMode.value();
}

juce::Component& LowerWorkspace::panel(WorkspacePanel panel) noexcept
{
    switch (panel)
    {
        case WorkspacePanel::Macros:
            return parts_->macros;
        case WorkspacePanel::ModulationTabs:
            return parts_->modulationTabs;
        case WorkspacePanel::ModulationBody:
            return parts_->modulationBody;
        case WorkspacePanel::Math:
            return parts_->math;
        case WorkspacePanel::Envelopes:
            return parts_->envelopes;
        case WorkspacePanel::Lfos:
            return parts_->lfos;
        case WorkspacePanel::Info:
            return parts_->info;
        case WorkspacePanel::Keytracking:
            return parts_->keytracking;
        case WorkspacePanel::KeytrackingStrip:
            return parts_->strip;
        case WorkspacePanel::NoteConfiguration:
            return parts_->noteCard;
    }
    return parts_->root;
}

juce::Component* LowerWorkspace::findControl(const juce::String& id) const
{
    std::function<juce::Component*(juce::Component&)> search = [&](juce::Component& parent) -> juce::Component*
    {
        for (auto* child : parent.getChildren())
        {
            if (child->getComponentID() == id)
                return child;
            if (auto* found = search(*child))
                return found;
        }
        return nullptr;
    };
    return search(parts_->root);
}

PianoKeyboard& LowerWorkspace::piano() noexcept
{
    return parts_->piano;
}

XyPad& LowerWorkspace::macroPad() noexcept
{
    return parts_->pad;
}

void LowerWorkspace::resized()
{
    parts_->root.setBounds(getLocalBounds());
}

void LowerWorkspace::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();

    // AppShell removes the workspace when the user leaves the editor pages, for example for the browser. Notes that
    // the user holds must not stay on.
    if (getParentComponent() == nullptr)
        releaseNotes();
}

void LowerWorkspace::send(const SynthPageAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void LowerWorkspace::sendPanel(const EditorPanelAction& action)
{
    if (panelCallback_)
    {
        panelCallback_(action);
        return;
    }
    if (applyPanelAction(state_, action).stateChanged)
        update();
}

void LowerWorkspace::sendLive(int macro, ControlGesture gesture, double value)
{
    if (!model_.enabled || !model_.liveMacros.available)
        return;

    // The dial, the fader, and the pad axis of a macro follow each live value at once. The owner can replace it.
    const auto index = static_cast<std::size_t>(macro);
    shownMacros_[index] = juce::jlimit(0.0, 1.0, value);
    parts_->showMacros(model_, shownMacros_);
    auto gestureId = macroGestures_[index];
    if (gesture == ControlGesture::Preview && gestureId == 0)
    {
        gestureId = nextMacroGesture_++;
        if (nextMacroGesture_ == 0)
            nextMacroGesture_ = 1;
        macroGestures_[index] = gestureId;
    }
    if (gesture != ControlGesture::Preview)
        macroGestures_[index] = 0;
    if (macroCallback_)
        macroCallback_(MacroAction { macro, gesture, shownMacros_[index], gestureId });
}

void LowerWorkspace::endLive(int macro)
{
    // A gesture that is still open sent Previews and no terminal event. Cancel at the shown value closes it.
    const auto index = static_cast<std::size_t>(macro);
    if (macroGestures_[index] == 0)
        return;
    sendLive(macro, ControlGesture::Cancel, shownMacros_[index]);
    // Without live macros, sendLive sends nothing and keeps the ID. The next drag must get a new ID.
    macroGestures_[index] = 0;
}

void LowerWorkspace::changeView(WorkspaceView view)
{
    view.math = juce::jlimit(0, mathCount - 1, view.math);
    view.keytrackingCurve = juce::jlimit(0, squareCount - 1, view.keytrackingCurve);
    for (auto& instance : view.expressionCurve)
        instance = juce::jlimit(0, squareCount - 1, instance);
    if (view.matrixCurve
        && (*view.matrixCurve < 0
            || static_cast<std::size_t>(*view.matrixCurve)
                >= model_.structure.modulation.connections.size()))
        view.matrixCurve.reset();
    if (view == view_)
        return;
    view_ = view;
    update();
    if (const auto instance = parts_->shownKeytrackingInstance())
        sendPanel(SelectKeytrackingCurve { *instance });
}

void LowerWorkspace::update()
{
    parts_->update(model_, state_, view_, shownMacros_);
}
} // namespace solstice::ui
