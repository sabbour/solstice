#include "panels/ModulationPopup.h"

#include "theme/SolsticeTheme.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <utility>

namespace solstice::ui
{
namespace
{
namespace layout = tokens::canvas::modulation;

// The layout contract reads these component properties.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
const juce::Identifier controlKey { "solstice.control" };

const juce::String noModulation { "Choose source" };
const juce::String noDestination { "No Destination" };

juce::String dash()
{
    return juce::String::fromUTF8("\xe2\x80\x94");
}

void setRegion(juce::Component& component, const juce::String& region, const juce::String& side,
               const juce::String& occurrence)
{
    auto& values = component.getProperties();
    values.set(regionKey, region);
    values.set(sideKey, side);
    values.set(occurrenceKey, occurrence);
    values.set(pageKey, "Modulation pop-up");
}

juce::Rectangle<int> rect(tokens::canvas::Bounds bounds)
{
    return { bounds.x, bounds.y, bounds.width, bounds.height };
}

bool same(const ModulationSourceId& a, const ModulationSourceId& b)
{
    return a.kind == b.kind && a.index == b.index && a.lane == b.lane;
}

bool sameRows(const std::vector<ModulationPopupRow>& a, const std::vector<ModulationPopupRow>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& left, const auto& right)
    {
        return left.source == right.source && left.amount == right.amount && left.id.has_value() == right.id.has_value()
            && (!left.id || same(*left.id, *right.id)) && left.destination == right.destination
            && left.destinationText == right.destinationText && left.curve == right.curve
            && left.bends == right.bends && left.curveLocked == right.curveLocked
            && left.storedSource == right.storedSource && left.storedDestination == right.storedDestination;
    });
}

std::optional<std::pair<juce::String, juce::String>> routeIdentity(const ModulationPopupModel& model,
                                                                    const ModulationPopupRow& row)
{
    const auto source = row.storedSource.isNotEmpty() ? row.storedSource
        : row.source.isNotEmpty() ? row.source : model.source ? modulationSourceName(*model.source) : juce::String();
    const auto destination = row.storedDestination.isNotEmpty() ? row.storedDestination
        : row.destination.isNotEmpty() ? row.destination : model.target;
    if (source.isEmpty() || destination.isEmpty())
        return std::nullopt;
    return std::pair { source, destination };
}

std::optional<int> uniqueRouteIndex(const ModulationPopupModel& model,
                                     const std::optional<std::pair<juce::String, juce::String>>& identity)
{
    if (!identity)
        return std::nullopt;
    std::optional<int> match;
    for (int index = 0; index < static_cast<int>(model.rows.size()); ++index)
        if (routeIdentity(model, model.rows[static_cast<std::size_t>(index)]) == identity)
        {
            if (match)
                return std::nullopt;
            match = index;
        }
    return match;
}

std::vector<ModulationSourceId> instances(ModulatorKind kind, int first, int count)
{
    std::vector<ModulationSourceId> result;
    for (int index = first; index < first + count; ++index)
        result.push_back({ kind, index });
    return result;
}

std::vector<ModulationSourceCategory> makeCategories()
{
    return {
        { "Envelope", instances(ModulatorKind::Envelope, 0, 5) },
        { "Glide", instances(ModulatorKind::Expression, 1, 1) },
        { "Keytracking", instances(ModulatorKind::Keytracking, 0, 1) },
        { "LFO", instances(ModulatorKind::Lfo, 0, 5) },
        { "Lift", instances(ModulatorKind::Expression, 4, 1) },
        { "Macro", instances(ModulatorKind::Macro, 0, 5) },
        { "Math", instances(ModulatorKind::Math, 0, 4) },
        { "Multi-mod", instances(ModulatorKind::Lfo, 5, 2) },
        { "Press", instances(ModulatorKind::Expression, 3, 1) },
        { "Random", instances(ModulatorKind::Random, 0, 4) },
        { "Slide", instances(ModulatorKind::Expression, 2, 1) },
        { "Strike", instances(ModulatorKind::Expression, 0, 1) },
    };
}

/**
 * Shows only the field row of a primitive that draws a label line above its
 * field, as in the lower workspace. The primitive keeps its label as the
 * accessible name.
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

HelpModel popupHelp(const juce::String& id, const juce::String& title, const juce::String& summary,
                    const juce::String& detail, std::vector<HelpNotice> notices = {})
{
    HelpModel help;
    help.id = id;
    help.title = title;
    help.summary = summary;
    help.detail = detail;
    help.notices = std::move(notices);
    return help;
}

HelpChoices categoryLabels()
{
    HelpChoices choices;
    for (const auto& category : modulationSourceCategories())
        choices.labels.add(category.name);
    return choices;
}

HelpModel sourceHelp(int row, std::vector<HelpNotice> notices)
{
    auto help = popupHelp("modulation.source." + juce::String(row + 1), "Source",
                          "Selects the modulation source of this connection.",
                          "Select a category, then select an instance in the submenu. The new source replaces the old "
                          "source, and the connection keeps its amount.",
                          std::move(notices));
    help.domain = categoryLabels();
    return help;
}

HelpModel newSourceHelp(std::vector<HelpNotice> notices)
{
    auto help = popupHelp("modulation.source.new", "New source",
                          "Selects the source of a new connection to this control.",
                          "Select a category, then select an instance in the submenu. Then select ADD NEW CONNECTION "
                          "to add the connection.",
                          std::move(notices));
    help.domain = categoryLabels();
    return help;
}

HelpModel amountHelp(int row, const juce::String& destination, std::vector<HelpNotice> notices)
{
    auto help = popupHelp("modulation.amount." + juce::String(row + 1), "Amount",
                          "Sets how much the source moves " + destination + ".",
                          "A positive amount moves the destination up when the source rises. A negative amount moves "
                          "it down. 0 gives no modulation.",
                          std::move(notices));
    help.domain = HelpEndpoints { "-100", "100", "The source moves the destination down by the full range.",
                                  "The source moves the destination up by the full range." };
    return help;
}

HelpModel deleteHelp(int row, std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.delete." + juce::String(row + 1), "DELETE", "Removes this connection.",
                     "The source then does not move this control. The focus goes to the SOURCE selector of the next "
                     "row, or to the new source selector.",
                     std::move(notices));
}

HelpModel addHelp(std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.add", "ADD NEW CONNECTION",
                     "Adds a connection from the new source to this control.",
                     "The new connection starts at amount " + juce::String(juce::roundToInt(newConnectionAmount))
                         + ". Select the source in the selector to the left first.",
                     std::move(notices));
}

HelpModel addFromSourceHelp(std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.add", "ADD NEW CONNECTION",
                     "Adds a connection from this source to the new destination.",
                     "The new connection starts at amount " + juce::String(juce::roundToInt(newConnectionAmount))
                         + ". Select the destination in the selector to the left first.",
                     std::move(notices));
}

HelpModel destinationSelectorHelp(int row, std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.destination." + juce::String(row + 1), "Destination",
                     "Selects the control that this connection moves.",
                     "Select a group, then select a control in the submenu. The new destination replaces the old "
                     "destination, and the connection keeps its amount.",
                     std::move(notices));
}

HelpModel newDestinationHelp(std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.destination.new", "New destination",
                     "Selects the control of a new connection from this source.",
                     "Select a group, then select a control in the submenu. Then select ADD NEW CONNECTION to add "
                     "the connection.",
                     std::move(notices));
}

HelpModel editHelp(int row, std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.transfer." + juce::String(row + 1), "Transfer function",
                     "Opens the transfer function of this connection.",
                     "The transfer function changes how the source value moves the destination. The editor opens "
                     "under the connections. Select Edit again to close it.",
                     std::move(notices));
}

HelpModel curveHelp(std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.curve", "Transfer function",
                     "Changes how the source value moves the destination.",
                     "Drag a node to move it. The first and the last node move only up and down. An inner node "
                     "stays between its neighbors.",
                     std::move(notices));
}

HelpModel resetCurveHelp(std::vector<HelpNotice> notices)
{
    return popupHelp("modulation.curve.reset", "Reset curve",
                     "Sets the transfer function back to a straight line.",
                     "The line goes from 0 to 1 with no bend. The source, the destination, and the amount stay. "
                     "Undo restores the previous curve.",
                     std::move(notices));
}

HelpModel copyCurveHelp()
{
    return popupHelp("modulation.curve.copy", "Copy curve",
                     "Copies the points and bends of the transfer function.",
                     "The clipboard gets the curve points in order with their bends. It does not get the source, "
                     "the destination, or the amount.");
}

HelpModel curveFileHelp(const juce::String& id, const juce::String& title, const juce::String& detail,
                        std::vector<HelpNotice> notices = {})
{
    return popupHelp(id, title, detail, "The file keeps the points and bends, not the route or its amount.",
                     std::move(notices));
}

HelpModel closeHelp()
{
    return popupHelp("modulation.close", "Close", "Closes the modulation pop-up.",
                     "Escape or a click outside the card also closes it. The focus goes back to the control that "
                     "opened the pop-up.");
}

/**
 * Holds a button and keeps its help while it is disabled. JUCE gives no
 * focus to a disabled button, so the frame takes the focus and the pointer.
 * The frame is a group with the title and the help description of the
 * button, and it accepts no action.
 */
class ButtonFrame final : public juce::Component, public SettableHelpTarget
{
public:
    explicit ButtonFrame(const juce::String& text) : button(text, ActionButton::Variant::Secondary)
    {
        setInterceptsMouseClicks(false, true);
        button.setCompact(true);
        addAndMakeVisible(button);
    }

    void show(bool available, HelpModel help)
    {
        const auto hadFocus = hasKeyboardFocus(true);
        button.setEnabled(available);
        attachHelp(button, help);
        button.setTooltip(tooltipText(help));
        setTitle(button.getTitle());
        setDescription(descriptionText(help));
        setHelpModel(std::move(help));
        setInterceptsMouseClicks(!available, available);
        button.setInterceptsMouseClicks(available, false);
        if (available == getWantsKeyboardFocus())
        {
            setWantsKeyboardFocus(!available);
            invalidateAccessibilityHandler();
        }
        if (hadFocus && isShowing())
            (available ? static_cast<juce::Component&>(button) : *this).grabKeyboardFocus();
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

    ActionButton button;
};

/**
 * A frame around an icon button. It takes the focus and the pointer when the button cannot be used.
 */
class CurveIconFrame final : public juce::Component, public SettableHelpTarget, public juce::SettableTooltipClient
{
public:
    CurveIconFrame(const juce::String& id, const juce::String& label, Icon icon, HelpModel help)
    {
        IconButtonModel model;
        model.id = id;
        model.label = label;
        model.icon = icon;
        model.compact = true;
        button.setModel(model);
        addAndMakeVisible(button);
        setTitle(label);
        show(true, std::move(help));
    }

    void show(bool available, HelpModel help)
    {
        auto model = button.model();
        model.enabled = available;
        button.setModel(std::move(model));
        attachHelp(button, help);
        setDescription(descriptionText(help));
        setTooltip(tooltipText(help));
        setHelpModel(std::move(help));
        setInterceptsMouseClicks(!available, available);
        button.setInterceptsMouseClicks(available, false);
        if (available == getWantsKeyboardFocus())
        {
            setWantsKeyboardFocus(!available);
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

// The read-only destination text. It gives the catalog topic of the target.
class Destination final : public TextLine, public SettableHelpTarget
{
public:
    // The line takes the pointer, so a hover on it shows its help.
    Destination() : TextLine(tokens::type::controlValue) { setInterceptsMouseClicks(true, false); }
};

ControlModel menuModel(const juce::String& id, const juce::String& label, const juce::String& text, int choices,
                       bool enabled, HelpModel help)
{
    ControlModel model;
    model.id = id;
    model.label = label;
    // No choice has the value -1, so the box shows the chosen entry in valueText.
    model.minimum = -1.0;
    model.maximum = juce::jmax(0.0, static_cast<double>(choices) - 1.0);
    model.defaultValue = -1.0;
    model.value = -1.0;
    model.step = 1.0;
    model.valueText = text;
    model.enabled = enabled;
    model.compact = true;
    model.help = std::move(help);
    return model;
}

ControlModel sourceModel(const juce::String& id, const juce::String& text, bool enabled, HelpModel help)
{
    return menuModel(id, "Modulation source", text, static_cast<int>(modulationSourceCategories().size()), enabled,
                     std::move(help));
}

std::vector<SelectorChoice> choicesOf(const juce::StringArray& labels)
{
    std::vector<SelectorChoice> result;
    for (int index = 0; index < labels.size(); ++index)
        result.push_back({ labels[index], static_cast<double>(index) });
    return result;
}

std::vector<SelectorChoice> categoryChoices()
{
    std::vector<SelectorChoice> result;
    const auto& categories = modulationSourceCategories();
    for (std::size_t index = 0; index < categories.size(); ++index)
        result.push_back({ categories[index].name, static_cast<double>(index) });
    return result;
}
} // namespace

const std::vector<ModulationSourceCategory>& modulationSourceCategories()
{
    static const auto categories = makeCategories();
    return categories;
}

juce::String modulationSourceName(const ModulationSourceId& source)
{
    const auto number = juce::String(source.index + 1);
    switch (source.kind)
    {
        case ModulatorKind::Envelope:
            if (source.index == 0)
                return "Amp Envelope";
            return source.index < 5 ? "Envelope " + number : juce::String();
        case ModulatorKind::Lfo:
            if (source.index >= 0 && source.index < 5)
                return "LFO " + number;
            return source.index < 7 ? "Multi-mod " + juce::String(source.index - 4) : juce::String();
        case ModulatorKind::Macro:
            if (source.index == 3 || source.index == 4)
                return source.index == 3 ? "Macro X" : "Macro Y";
            return source.index >= 0 && source.index < 5 ? "Macro " + number : juce::String();
        case ModulatorKind::Expression:
        {
            static const juce::StringArray names { "Strike", "Glide", "Slide", "Press", "Lift" };
            if (source.lane && (*source.lane < 0 || *source.lane > 3))
                return {};
            return source.lane ? names[source.index] + " " + juce::String(*source.lane + 1) : names[source.index];
        }
        case ModulatorKind::Math:
            return source.index >= 0 && source.index < 4 ? "Math " + number : juce::String();
        case ModulatorKind::Random:
            return source.index >= 0 && source.index < 4 ? "Random " + number : juce::String();
        case ModulatorKind::FlipFlop:
            return source.index == 0 ? "Flip Flop" : juce::String();
        case ModulatorKind::Keytracking:
            if (source.index == 0)
                return "Keytracking";
            return source.index > 0 && source.index < 4 ? "Keytracking " + number : juce::String();
    }
    return {};
}

juce::String modulationPopupTitle(const juce::String& target)
{
    const auto words = juce::StringArray::fromTokens(target, " ", "");
    if (words.size() < 3 || !words[1].containsOnly("0123456789"))
        return target;
    return words[0] + " " + words[1] + " - " + target.fromFirstOccurrenceOf(words[1] + " ", false, false);
}

class ModulationPopup::Row final : public juce::Component
{
public:
    Row()
    {
        setInterceptsMouseClicks(false, true);
        setRegion(*this, "Connections", "Center", "Each connection");
        source.control.setChoices(categoryChoices());
        destination.setTitle("Destination");
        destination.getProperties().set(controlKey, "Read-only value");
        // The tree order is the reading order of both modes.
        for (auto* child : std::initializer_list<juce::Component*> { &source, &edit, &destination, &target, &amount, &remove })
            addAndMakeVisible(child);
    }

    // Shows the source column and the destination text, or the transfer function and the DESTINATION selector.
    void setTransfer(bool shown)
    {
        transfer = shown;
        source.setVisible(!shown);
        destination.setVisible(!shown);
        edit.setVisible(shown);
        target.setVisible(shown);
        repaint();
    }

    void setPreview(std::vector<GraphPoint> points)
    {
        if (preview != points)
        {
            preview = std::move(points);
            repaint();
        }
    }

    void resized() override
    {
        source.setBounds(rect(layout::source));
        destination.setBounds(transfer || !curveEdit ? rect(layout::destination)
            : rect(layout::destination).withWidth(layout::destination.width - layout::transferPreview.width));
        edit.setBounds(transfer ? rect(layout::transferEdit) : rect(layout::destination).withLeft(
            layout::destination.x + layout::destination.width - layout::transferPreview.width));
        target.setBounds(rect(layout::destination));
        amount.setBounds(rect(layout::amount));
        remove.setBounds(rect(layout::remove));
    }

    void paint(juce::Graphics& graphics) override
    {
        if (!transfer)
            return;
        // The small transfer function preview left of Edit.
        const auto area = rect(layout::transferPreview).toFloat();
        graphics.setColour(colour(tokens::colour::controlWell));
        graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
        if (preview.size() < 2)
            return;
        const auto plot = area.reduced(tokens::space::xs);
        juce::Path path;
        for (std::size_t index = 0; index < preview.size(); ++index)
        {
            const juce::Point<float> point { plot.getX() + static_cast<float>(preview[index].x) * plot.getWidth(),
                                             plot.getBottom() - static_cast<float>(preview[index].y) * plot.getHeight() };
            if (index == 0)
                path.startNewSubPath(point);
            else
                path.lineTo(point);
        }
        graphics.setColour(colour(isEnabled() ? tokens::colour::primaryInk : tokens::colour::disabledInk));
        graphics.strokePath(path, juce::PathStrokeType(tokens::size::hairline));
    }

    Bare<ComboBox> source;
    ButtonFrame edit { "Edit" };
    Destination destination;
    Bare<ComboBox> target;
    Bare<HorizontalSlider> amount;
    ButtonFrame remove { "DELETE" };
    bool transfer { false };
    bool curveEdit { false };
    std::vector<GraphPoint> preview;
};

class ModulationPopup::AddRow final : public juce::Component
{
public:
    AddRow()
    {
        setInterceptsMouseClicks(false, true);
        setRegion(*this, "Add connection", "Center", dash());
        source.control.setChoices(categoryChoices());
        addAndMakeVisible(source);
        addChildComponent(destination);
        addAndMakeVisible(add);
    }

    void setTransfer(bool shown)
    {
        transfer = shown;
        source.setVisible(!shown);
        destination.setVisible(shown);
        resized();
    }

    void resized() override
    {
        source.setBounds(rect(layout::addSource));
        destination.setBounds(rect(layout::addDestination));
        add.setBounds(rect(transfer ? layout::addInAmount : layout::add));
    }

    void paint(juce::Graphics& graphics) override
    {
        if (!transfer && add.button.isEnabled())
            drawText(graphics, "Initial amount: +50%", rect(layout::addInAmount), tokens::type::caption);
        else if (!transfer && source.control.model().enabled && !source.control.model().readOnly)
            drawText(graphics, "Choose a source, then add the connection.",
                     getLocalBounds().withLeft(layout::amount.x), tokens::type::caption);
    }

    Bare<ComboBox> source;
    Bare<ComboBox> destination;
    ButtonFrame add { "ADD NEW CONNECTION" };
    bool transfer { false };
};

// The curve buttons right of the transfer function caption. They follow the graph in the Tab order.
class ModulationPopup::CurveTools
{
public:
    CurveIconFrame exportCurve { "modulation.curve.export", "Export curve", Icon::Save,
                                    curveFileHelp("modulation.curve.export", "Export curve",
                                                  "Saves the transfer function to a separate curve file.") };
    CurveIconFrame importCurve { "modulation.curve.import", "Import curve", Icon::Import,
                                    curveFileHelp("modulation.curve.import", "Import curve",
                                                  "Loads a transfer function from a separate curve file.") };
    ButtonFrame reset { "Reset curve" };
    ButtonFrame copy { "Copy curve" };
};

ModulationPopup::ModulationPopup()
    : rowsScroll_(rowsContent_, [this](int) { return static_cast<int>(model_.rows.size()) * layout::rowHeight; }),
      addRow_(std::make_unique<AddRow>()),
      curveTools_(std::make_unique<CurveTools>())
{
    setTitle("Modulation");
    // The pop-up is a focus container, so Tab and Shift+Tab stay in the card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);
    rowsContent_.setInterceptsMouseClicks(false, true);
    rowsScroll_.setTitle("Connections");
    rowsScroll_.setScrollBarThickness(static_cast<int>(tokens::size::trackWidth));

    IconButtonModel close;
    close.id = "modulation.close";
    close.label = "Close";
    close.icon = Icon::Close;
    close.framed = false;
    close.compact = true;
    close_.setModel(close);
    attachHelp(close_, closeHelp());
    close_.setEventCallback([this](const ItemEvent&) { requestClose(); });
    setRegion(close_, "Title", "Right", dash());
    addAndMakeVisible(close_);
    addAndMakeVisible(rowsScroll_);

    addRow_->source.control.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit)
            return;
        auto& box = addRow_->source.control;
        openInstances(box, juce::roundToInt(event.value), [this](const ModulationSourceId& source)
        {
            pending_ = source;
            sync();
        });
        sync();
    });
    addRow_->destination.control.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit)
            return;
        openDestinations(addRow_->destination.control, juce::roundToInt(event.value), [this](const juce::String& id)
        {
            pendingDestination_ = id;
            sync();
        });
        sync();
    });
    addRow_->add.button.onClick = [this]
    {
        if (sourceMode())
        {
            if (pendingDestination_.isEmpty())
                return;
            ModulationPopupAction action { ModulationPopupRequest::Add, -1, std::nullopt, newConnectionAmount };
            action.destination = std::exchange(pendingDestination_, {});
            sync();
            send(std::move(action));
            return;
        }
        if (!pending_)
            return;
        auto action = ModulationPopupAction { ModulationPopupRequest::Add, -1, pending_, newConnectionAmount };
        pending_.reset();
        sync();
        send(std::move(action));
    };
    addAndMakeVisible(*addRow_);

    curve_.setComponentID("modulation.curve");
    setRegion(curve_, "Transfer function", "Center", dash());
    curve_.setEventCallback([this](const NodeEvent& event)
    {
        if (!editing_)
            return;
        const auto last = static_cast<int>(model_.rows[static_cast<std::size_t>(*editing_)].curve.size()) - 1;
        // The end nodes keep the input range, so they cannot go.
        if (event.change == NodeChange::Remove && (event.node <= 0 || event.node >= last))
            return;
        ModulationPopupAction action { ModulationPopupRequest::Curve, *editing_ };
        action.node = event.node;
        action.position = event.position;
        action.gesture = event.gesture;
        action.change = event.change;
        action.bend = event.bend;
        send(std::move(action));
    });
    addChildComponent(curve_);
    curveTools_->reset.button.onClick = [this]
    {
        if (editing_)
            send({ ModulationPopupRequest::ResetCurve, *editing_ });
    };
    curveTools_->copy.button.onClick = [this]
    {
        if (editing_)
            send({ ModulationPopupRequest::CopyCurve, *editing_ });
    };
    curveTools_->exportCurve.button.setEventCallback([this](const ItemEvent&)
    {
        if (editing_)
            send({ ModulationPopupRequest::ExportCurve, *editing_ });
    });
    curveTools_->importCurve.button.setEventCallback([this](const ItemEvent&)
    {
        if (editing_)
            send({ ModulationPopupRequest::ImportCurve, *editing_ });
    });
    setRegion(curveTools_->exportCurve, "Transfer function", "Right", dash());
    setRegion(curveTools_->importCurve, "Transfer function", "Right", dash());
    setRegion(curveTools_->reset, "Transfer function", "Right", dash());
    setRegion(curveTools_->copy, "Transfer function", "Right", dash());
    addChildComponent(curveTools_->exportCurve);
    addChildComponent(curveTools_->importCurve);
    addChildComponent(curveTools_->reset);
    addChildComponent(curveTools_->copy);
    sync();
}

ModulationPopup::~ModulationPopup()
{
    instances_.reset();
}

void ModulationPopup::setModel(ModulationPopupModel model)
{
    const auto sameOwner = model.target == model_.target && model.source.has_value() == model_.source.has_value()
                        && (!model.source || same(*model.source, *model_.source));
    if (!sameOwner || !sameRows(model.rows, model_.rows))
    {
        pending_.reset();
        pendingDestination_.clear();
    }
    if (!sameOwner)
    {
        editing_.reset();
        editingIdentity_.reset();
    }
    else if (editing_)
    {
        editing_ = uniqueRouteIndex(model, editingIdentity_);
        if (!editing_)
            editingIdentity_.reset();
    }
    model_ = std::move(model);
    sync();
    resized();
    repaint();

    if (const auto row = std::exchange(focusAfterDelete_, std::nullopt))
    {
        const auto inRows = *row < static_cast<int>(model_.rows.size());
        auto& next = sourceMode() ? (inRows ? destinationSelector(*row) : addDestinationSelector())
                                  : (inRows ? sourceSelector(*row) : addSourceSelector());
        if (next.isShowing())
            next.grabKeyboardFocus();
    }
}

void ModulationPopup::setActionCallback(ModulationPopupCallback callback)
{
    callback_ = std::move(callback);
}

void ModulationPopup::requestClose()
{
    if (instances_ != nullptr)
        instances_->close();
    send({ ModulationPopupRequest::Close });
}

void ModulationPopup::send(ModulationPopupAction action)
{
    if (callback_)
        callback_(action);
}

juce::String ModulationPopup::titleText() const
{
    return sourceMode() ? modulationSourceName(*model_.source) : modulationPopupTitle(model_.target);
}

int ModulationPopup::rowsHeight() const
{
    const auto rows = static_cast<int>(model_.rows.size());
    if (rows == 0)
        return 0;
    // The rows get the height that the card keeps after its fixed parts, in whole rows, and at least one row.
    const auto fixed = layout::rowsTop + layout::addRowHeight + (editing_ ? layout::curveEditorHeight : 0);
    const auto room = juce::jmin(layout::maxCardHeight, getHeight()) - fixed;
    return juce::jmax(1, juce::jmin(rows, room / layout::rowHeight)) * layout::rowHeight;
}

int ModulationPopup::cardHeight() const
{
    return layout::rowsTop + rowsHeight() + layout::addRowHeight + (editing_ ? layout::curveEditorHeight : 0);
}

void ModulationPopup::revealRow(int row)
{
    const auto top = row * layout::rowHeight;
    const auto view = rowsScroll_.getViewArea();
    if (top < view.getY())
        rowsScroll_.setViewPosition(0, top);
    else if (top + layout::rowHeight > view.getBottom())
        rowsScroll_.setViewPosition(0, top + layout::rowHeight - view.getHeight());
}

juce::Rectangle<int> ModulationPopup::cardBounds() const
{
    // The card keeps the left offset of the capture at the canvas width and moves with the free width.
    const auto free = juce::jmax(0, getWidth() - layout::cardWidth);
    const auto x = free * layout::cardX / (tokens::canvas::width - layout::cardWidth);
    const auto height = cardHeight();
    return { x, juce::jmax(0, (getHeight() - height) / 2), layout::cardWidth, height };
}

ComboBox& ModulationPopup::sourceSelector(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->source.control;
}

TextLine& ModulationPopup::destinationText(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->destination;
}

HorizontalSlider& ModulationPopup::amountSlider(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->amount.control;
}

ActionButton& ModulationPopup::deleteButton(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->remove.button;
}

ComboBox& ModulationPopup::addSourceSelector()
{
    return addRow_->source.control;
}

ComboBox& ModulationPopup::destinationSelector(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->target.control;
}

ActionButton& ModulationPopup::editButton(int row)
{
    return rows_.at(static_cast<std::size_t>(row))->edit.button;
}

ComboBox& ModulationPopup::addDestinationSelector()
{
    return addRow_->destination.control;
}

ActionButton& ModulationPopup::resetCurveButton()
{
    return curveTools_->reset.button;
}

ActionButton& ModulationPopup::copyCurveButton()
{
    return curveTools_->copy.button;
}

IconButton& ModulationPopup::exportCurveButton()
{
    return curveTools_->exportCurve.button;
}

IconButton& ModulationPopup::importCurveButton()
{
    return curveTools_->importCurve.button;
}

ActionButton& ModulationPopup::addButton()
{
    return addRow_->add.button;
}

ChoiceMenu* ModulationPopup::instanceMenu() const noexcept
{
    return instances_ != nullptr && instances_->isOpen() ? &instances_->menu() : nullptr;
}

void ModulationPopup::openInstances(ComboBox& opener, int category,
                                    std::function<void(const ModulationSourceId&)> chosen)
{
    const auto& categories = modulationSourceCategories();
    if (category < 0 || category >= static_cast<int>(categories.size()))
        return;

    const auto& choices = categories[static_cast<std::size_t>(category)].instances;
    juce::StringArray labels;
    for (const auto& source : choices)
        labels.add(modulationSourceName(source));
    openMenu(opener, labels, [choices, chosen = std::move(chosen)](int index)
    {
        if (index >= 0 && index < static_cast<int>(choices.size()))
            chosen(choices[static_cast<std::size_t>(index)]);
    });
}

juce::StringArray ModulationPopup::destinationGroups() const
{
    juce::StringArray groups;
    for (const auto& choice : model_.destinations)
        groups.addIfNotAlreadyThere(choice.group);
    return groups;
}

void ModulationPopup::openDestinations(ComboBox& opener, int group, std::function<void(const juce::String&)> chosen)
{
    const auto groups = destinationGroups();
    if (group < 0 || group >= groups.size())
        return;
    juce::StringArray labels;
    juce::StringArray ids;
    juce::StringArray reasons;
    for (const auto& choice : model_.destinations)
        if (choice.group == groups[group])
        {
            labels.add(choice.name);
            ids.add(choice.id);
            // A disabled choice needs a non-empty reason, because the reason disables the menu entry.
            reasons.add(choice.enabled ? juce::String() : choice.reason.isNotEmpty() ? choice.reason : "Not available");
        }
    openMenu(opener, labels, [ids, chosen = std::move(chosen)](int index)
    {
        if (index >= 0 && index < ids.size())
            chosen(ids[index]);
    }, reasons);
}

void ModulationPopup::openMenu(ComboBox& opener, const juce::StringArray& labels, std::function<void(int)> chosen,
                               const juce::StringArray& reasons)
{
    instances_.reset();
    auto menu = std::make_unique<ChoiceMenu>(SelectorMenuStyle::List, labels, 0);
    // The submenu choices give the help of the selector that opened them.
    const auto help = opener.helpModel();
    menu->setHelpModel(help);
    const auto description = help.has_value() ? descriptionText(*help) : juce::String();
    for (auto index = 0; index < menu->choiceCount(); ++index)
    {
        const auto& reason = reasons[index];
        auto& choice = menu->choice(index);
        if (reason.isEmpty())
        {
            choice.setDescription(description);
            continue;
        }
        // A disabled choice shows its reason, and a screen reader reads the reason first.
        choice.setEnabled(false);
        choice.setTooltip(reason);
        choice.setDescription(description.isEmpty() ? reason : reason + ". " + description);
        menu->setDetail(index, reason);
    }
    // The callback closes the submenu but keeps it, because a menu callback must not delete the menu.
    // A disabled choice does nothing and keeps the submenu open.
    menu->setChooseCallback([this, reasons, chosen = std::move(chosen)](int index)
    {
        if (reasons[index].isNotEmpty())
            return;
        if (instances_ != nullptr)
            instances_->close();
        chosen(index);
    });
    instances_ = std::make_unique<SelectorPopup>(opener, std::move(menu));
    if (instances_->isOpen())
        instances_->menu().focusSelected();
}

void ModulationPopup::sync()
{
    const auto structural = model_.structural && model_.enabled && !model_.readOnly;
    const auto blocked = structuralNotices();
    const auto destination = titleText();
    const auto groups = destinationGroups();

    while (rows_.size() < model_.rows.size())
    {
        const auto index = static_cast<int>(rows_.size());
        auto row = std::make_unique<Row>();
        row->source.control.setEventCallback([this, index](const ControlEvent& event)
        {
            if (event.gesture != ControlGesture::Commit)
                return;
            openInstances(sourceSelector(index), juce::roundToInt(event.value), [this, index](const ModulationSourceId& source)
            {
                send({ ModulationPopupRequest::Source, index, source });
            });
            sync();
        });
        row->amount.control.setEventCallback([this, index](const ControlEvent& event)
        {
            // A reset is a commit of the default amount.
            const auto gesture = event.gesture == ControlGesture::Reset ? ControlGesture::Commit : event.gesture;
            send({ ModulationPopupRequest::Amount, index, std::nullopt, event.value, gesture });
        });
        row->target.control.setEventCallback([this, index](const ControlEvent& event)
        {
            if (event.gesture != ControlGesture::Commit)
                return;
            openDestinations(destinationSelector(index), juce::roundToInt(event.value), [this, index](const juce::String& id)
            {
                ModulationPopupAction action { ModulationPopupRequest::Destination, index };
                action.destination = id;
                send(std::move(action));
            });
            sync();
        });
        row->edit.button.onClick = [this, index]
        {
            if (editing_ == index)
            {
                editing_.reset();
                editingIdentity_.reset();
            }
            else
            {
                const auto identity = routeIdentity(model_, model_.rows[static_cast<std::size_t>(index)]);
                editing_ = uniqueRouteIndex(model_, identity);
                editingIdentity_ = editing_ ? identity : std::nullopt;
            }
            sync();
            resized();
            repaint();
            if (editing_)
                revealRow(index);
        };
        row->remove.button.onClick = [this, index]
        {
            focusAfterDelete_ = index;
            send({ ModulationPopupRequest::Delete, index });
            focusAfterDelete_.reset();
        };
        rowsContent_.addChildComponent(*row);
        rows_.push_back(std::move(row));
    }

    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        auto& row = *rows_[index];
        const auto shown = index < model_.rows.size();
        row.setVisible(shown);
        if (!shown)
            continue;

        const auto& data = model_.rows[index];
        const auto number = static_cast<int>(index);
        row.setTransfer(sourceMode());
        row.setPreview(data.trace.empty() ? data.curve : data.trace);
        const auto shownDestination = sourceMode() ? data.destinationText : destination;
        if (sourceMode())
        {
            row.target.control.setChoices(choicesOf(groups));
            row.target.control.setModel(menuModel("modulation.destination." + juce::String(number + 1), "Destination",
                                                  data.destinationText, groups.size(), structural,
                                                  destinationSelectorHelp(number, blocked)));
        }
        // The destination pop-up uses the existing destination cell for its route editor.
        const auto hasCurve = data.curve.size() >= 2;
        const auto canEdit = hasCurve || (data.destination.isNotEmpty() && data.curveLocked.isEmpty());
        row.curveEdit = canEdit;
        row.edit.setVisible(sourceMode() || canEdit);
        row.edit.show(canEdit, editHelp(number, model_.notices));
        row.resized();
        const auto id = "modulation.source." + juce::String(number + 1);
        row.source.control.setModel(sourceModel(id, data.source, structural, sourceHelp(number, blocked)));
        row.destination.setText(destination);
        row.destination.setTitle("Destination");
        auto destinationHelp = catalogHelp(model_.target, destination);
        if (!destinationHelp.has_value())
            destinationHelp = popupHelp("modulation.destination", "Destination",
                                        "Shows the control that the connections of this pop-up move.",
                                        "Each connection in the pop-up moves this control.");
        attachHelp(row.destination, destinationHelp);

        ControlModel amount;
        amount.id = "modulation.amount." + juce::String(number + 1);
        amount.label = "Amount";
        amount.minimum = -100.0;
        amount.maximum = 100.0;
        amount.defaultValue = 0.0;
        amount.value = data.amount;
        amount.valueLine = true;
        amount.format = [](double value)
        {
            const auto percent = juce::roundToInt(value);
            return juce::String(percent > 0 ? "+" : "") + juce::String(percent) + "%";
        };
        amount.enabled = model_.enabled;
        amount.readOnly = model_.readOnly;
        amount.compact = true;
        amount.help = amountHelp(number, shownDestination, model_.notices);
        row.amount.control.setModel(std::move(amount));
        row.remove.show(structural, deleteHelp(number, blocked));
    }

    addRow_->setTransfer(sourceMode());
    if (sourceMode())
    {
        juce::String pendingText = noDestination;
        for (const auto& choice : model_.destinations)
            if (choice.id == pendingDestination_)
                pendingText = choice.group + " - " + choice.name;
        addRow_->destination.control.setChoices(choicesOf(groups));
        addRow_->destination.control.setModel(menuModel("modulation.destination.new", "New destination", pendingText,
                                                        groups.size(), structural, newDestinationHelp(blocked)));
        // Without a destination, ADD NEW CONNECTION waits for the choice in the add row.
        const auto waiting = structural && pendingDestination_.isEmpty();
        addRow_->add.show(structural && !pendingDestination_.isEmpty(),
                          addFromSourceHelp(waiting ? std::vector<HelpNotice> {
                                                          { HelpNoticeKind::DisabledDependency,
                                                            "No destination is selected for the new connection.",
                                                            "Select a destination in the selector to the left." } }
                                                    : blocked));
    }
    else
    {
        addRow_->source.control.setModel(sourceModel("modulation.source.new",
                                                     pending_ ? modulationSourceName(*pending_) : noModulation,
                                                     structural, newSourceHelp(blocked)));
        // Without a source, ADD NEW CONNECTION waits for the choice in the add row.
        const auto waiting = structural && !pending_.has_value();
        addRow_->add.show(structural && pending_.has_value(),
                          addHelp(waiting ? std::vector<HelpNotice> { { HelpNoticeKind::DisabledDependency,
                                                                        "No source is selected for the new connection.",
                                                                        "Select a source in the selector to the left." } }
                                          : blocked));
    }

    addRow_->repaint();
    // The transfer function editor of the edited row.
    curve_.setVisible(editing_.has_value());
    curveTools_->exportCurve.setVisible(editing_.has_value());
    curveTools_->importCurve.setVisible(editing_.has_value());
    curveTools_->reset.setVisible(editing_.has_value());
    curveTools_->copy.setVisible(editing_.has_value());
    if (editing_)
    {
        const auto& data = model_.rows[static_cast<std::size_t>(*editing_)];
        auto locked = model_.notices;
        if (data.curveLocked.isNotEmpty())
            locked.push_back({ HelpNoticeKind::Unsupported, data.curveLocked, {} });
        const auto changes = model_.enabled && !model_.readOnly && data.curveLocked.isEmpty();
        curveTools_->reset.show(changes && data.curve.size() >= 2,
            resetCurveHelp(changes ? std::vector<HelpNotice> {} : locked));
        curveTools_->copy.show(data.curve.size() >= 2, copyCurveHelp());
        curveTools_->exportCurve.show(model_.enabled && data.curve.size() >= 2,
            curveFileHelp("modulation.curve.export", "Export curve", "Saves the transfer function to a separate curve file."));
        curveTools_->importCurve.show(changes, curveFileHelp("modulation.curve.import", "Import curve",
            "Loads a transfer function from a separate curve file.", changes ? std::vector<HelpNotice> {} : locked));
        CurveModel curve;
        curve.id = "modulation.curve";
        curve.label = "Transfer function, " + data.destinationText;
        // Without a trace from the owner, the graph draws the bent segments.
        curve.trace = data.trace;
        curve.enabled = model_.enabled;
        curve.readOnly = !changes;
        curve.bends = true;
        curve.editsNodes = true;
        const auto last = static_cast<int>(data.curve.size()) - 1;
        for (int node = 0; node <= last; ++node)
        {
            CurveNode item;
            item.label = "Node " + juce::String(node + 1);
            item.position = data.curve[static_cast<std::size_t>(node)];
            if (static_cast<std::size_t>(node) < data.bends.size())
                item.bend = data.bends[static_cast<std::size_t>(node)];
            // The end nodes keep the input range. An inner node stays between its neighbors.
            item.movesX = node > 0 && node < last;
            if (item.movesX)
            {
                item.minimum.x = data.curve[static_cast<std::size_t>(node - 1)].x;
                item.maximum.x = data.curve[static_cast<std::size_t>(node + 1)].x;
            }
            else
            {
                item.minimum.x = item.maximum.x = item.position.x;
            }
            curve.nodes.push_back(std::move(item));
        }
        curve_.setModel(std::move(curve));
        attachHelp(curve_, curveHelp(model_.notices));
    }
}

std::vector<HelpNotice> ModulationPopup::structuralNotices() const
{
    auto notices = model_.notices;
    if (!model_.structural && model_.structuralReason.isNotEmpty())
        notices.push_back({ HelpNoticeKind::Unsupported, model_.structuralReason, model_.structuralAction });
    return notices;
}

std::optional<HelpModel> ModulationPopup::helpModel() const
{
    auto help = popupHelp("dialog.modulation", "Modulation",
                          "Shows the modulation connections of one control.",
                          "Each row connects a source to this control. Set the amount of a connection, change its "
                          "source, or delete it. To add a connection, select a source in the last row and then "
                          "select ADD NEW CONNECTION.",
                          structuralNotices());
    help.value = titleText();
    return help;
}

void ModulationPopup::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));

    const auto card = cardBounds();
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRect(card);
    drawTileFrame(graphics, card.toFloat());

    const auto title = rect(layout::title) + card.getPosition();
    // A source pop-up centers its title on the card.
    if (sourceMode())
        drawText(graphics, titleText(), title.withX(card.getX()).withWidth(card.getWidth()), tokens::type::sectionTitle,
                 juce::Justification::centred);
    else
        drawText(graphics, titleText(), title, tokens::type::sectionTitle);

    const auto header = card.withTrimmedTop(layout::headerTop).withHeight(layout::headerHeight);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(header.withHeight(static_cast<int>(tokens::size::hairline)));
    const auto column = [&header](tokens::canvas::Bounds bounds) { return header.withX(header.getX() + bounds.x).withWidth(bounds.width); };
    drawText(graphics, sourceMode() ? "TRANSFER FUNCTION" : "SOURCE", column(layout::source), tokens::type::caption);
    drawText(graphics, "DESTINATION", column(layout::destination), tokens::type::caption);
    drawText(graphics, "AMOUNT", column(layout::amount), tokens::type::caption);

    if (editing_ && *editing_ < static_cast<int>(model_.rows.size()))
    {
        const auto editor = juce::Rectangle<int> { card.getX(), card.getBottom() - layout::curveEditorHeight,
                                                   layout::cardWidth, layout::curveEditorHeight };
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(editor.withHeight(static_cast<int>(tokens::size::hairline)));
        const auto& row = model_.rows[static_cast<std::size_t>(*editing_)];
        drawText(graphics, "TRANSFER FUNCTION - " + (sourceMode() ? row.destinationText : titleText()),
                 rect(layout::curveCaption) + editor.getPosition(), tokens::type::caption);
    }
}

void ModulationPopup::resized()
{
    const auto card = cardBounds();
    close_.setBounds(rect(layout::close) + card.getPosition());
    const auto rowsHigh = rowsHeight();
    rowsScroll_.setBounds(card.getX(), card.getY() + layout::rowsTop, layout::cardWidth, rowsHigh);
    rowsScroll_.relayout();
    for (std::size_t index = 0; index < rows_.size(); ++index)
        rows_[index]->setBounds(0, static_cast<int>(index) * layout::rowHeight, rowsContent_.getWidth(), layout::rowHeight);
    addRow_->setBounds(card.getX(), card.getY() + layout::rowsTop + rowsHigh, layout::cardWidth, layout::addRowHeight);
    curve_.setBounds(rect(layout::curveGraph) + juce::Point<int> { card.getX(), card.getBottom() - layout::curveEditorHeight });
    const juce::Point<int> editor { card.getX(), card.getBottom() - layout::curveEditorHeight };
    curveTools_->exportCurve.setBounds(rect(layout::curveExport) + editor);
    curveTools_->importCurve.setBounds(rect(layout::curveImport) + editor);
    curveTools_->reset.setBounds(rect(layout::curveReset) + editor);
    curveTools_->copy.setBounds(rect(layout::curveCopy) + editor);
}

bool ModulationPopup::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control in the card comes here, because a control without a drag does not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        requestClose();
        return true;
    }
    return false;
}

void ModulationPopup::mouseDown(const juce::MouseEvent& event)
{
    if (!cardBounds().contains(event.getPosition()))
        requestClose();
}
} // namespace solstice::ui
