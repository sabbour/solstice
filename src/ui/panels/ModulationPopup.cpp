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

const juce::String noModulation { "No Modulation" };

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
    return a.kind == b.kind && a.index == b.index;
}

bool sameRows(const std::vector<ModulationPopupRow>& a, const std::vector<ModulationPopupRow>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& left, const auto& right)
    {
        return left.source == right.source && left.amount == right.amount && left.id.has_value() == right.id.has_value()
            && (!left.id || same(*left.id, *right.id));
    });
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

// The read-only destination text. It gives the catalog topic of the target.
class Destination final : public TextLine, public SettableHelpTarget
{
public:
    // The line takes the pointer, so a hover on it shows its help.
    Destination() : TextLine(tokens::type::controlValue) { setInterceptsMouseClicks(true, false); }
};

ControlModel sourceModel(const juce::String& id, const juce::String& text, bool enabled, HelpModel help)
{
    ControlModel model;
    model.id = id;
    model.label = "Modulation source";
    // No category has the value -1, so the box shows the instance name in valueText.
    model.minimum = -1.0;
    model.maximum = static_cast<double>(modulationSourceCategories().size()) - 1.0;
    model.defaultValue = -1.0;
    model.value = -1.0;
    model.step = 1.0;
    model.valueText = text;
    model.enabled = enabled;
    model.compact = true;
    model.help = std::move(help);
    return model;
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
            return source.index >= 0 && source.index < 5 ? "Macro " + number : juce::String();
        case ModulatorKind::Expression:
        {
            static const juce::StringArray names { "Strike", "Glide", "Slide", "Press", "Lift" };
            return names[source.index];
        }
        case ModulatorKind::Math:
            return source.index >= 0 && source.index < 4 ? "Math " + number : juce::String();
        case ModulatorKind::Random:
            return source.index >= 0 && source.index < 4 ? "Random " + number : juce::String();
        case ModulatorKind::Keytracking:
            return source.index == 0 ? "Keytracking" : juce::String();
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
        for (auto* child : std::initializer_list<juce::Component*> { &source, &destination, &amount, &remove })
            addAndMakeVisible(child);
    }

    void resized() override
    {
        source.setBounds(rect(layout::source));
        destination.setBounds(rect(layout::destination));
        amount.setBounds(rect(layout::amount));
        remove.setBounds(rect(layout::remove));
    }

    Bare<ComboBox> source;
    Destination destination;
    Bare<HorizontalSlider> amount;
    ButtonFrame remove { "DELETE" };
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
        addAndMakeVisible(add);
    }

    void resized() override
    {
        source.setBounds(rect(layout::addSource));
        add.setBounds(rect(layout::add));
    }

    Bare<ComboBox> source;
    ButtonFrame add { "ADD NEW CONNECTION" };
};

ModulationPopup::ModulationPopup() : addRow_(std::make_unique<AddRow>())
{
    setTitle("Modulation");
    // The pop-up is a focus container, so Tab and Shift+Tab stay in the card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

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
    addRow_->add.button.onClick = [this]
    {
        if (!pending_)
            return;
        auto action = ModulationPopupAction { ModulationPopupRequest::Add, -1, pending_, newConnectionAmount };
        pending_.reset();
        sync();
        send(std::move(action));
    };
    addAndMakeVisible(*addRow_);
    sync();
}

ModulationPopup::~ModulationPopup()
{
    instances_.reset();
}

void ModulationPopup::setModel(ModulationPopupModel model)
{
    if (model.target != model_.target || !sameRows(model.rows, model_.rows))
        pending_.reset();
    model_ = std::move(model);
    sync();
    resized();
    repaint();

    if (const auto row = std::exchange(focusAfterDelete_, std::nullopt))
    {
        auto& next = *row < static_cast<int>(model_.rows.size()) ? sourceSelector(*row) : addSourceSelector();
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
    return modulationPopupTitle(model_.target);
}

int ModulationPopup::cardHeight() const
{
    return layout::rowsTop + static_cast<int>(model_.rows.size()) * layout::rowHeight + layout::addRowHeight;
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

    instances_.reset();
    auto menu = std::make_unique<ChoiceMenu>(SelectorMenuStyle::List, labels, 0);
    // The submenu choices give the help of the selector that opened them.
    const auto help = opener.helpModel();
    menu->setHelpModel(help);
    for (auto index = 0; help.has_value() && index < menu->choiceCount(); ++index)
        menu->choice(index).setDescription(descriptionText(*help));
    // The callback closes the submenu but keeps it, because a menu callback must not delete the menu.
    menu->setChooseCallback([this, choices, chosen = std::move(chosen)](int index)
    {
        if (instances_ != nullptr)
            instances_->close();
        if (index >= 0 && index < static_cast<int>(choices.size()))
            chosen(choices[static_cast<std::size_t>(index)]);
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
        row->remove.button.onClick = [this, index]
        {
            focusAfterDelete_ = index;
            send({ ModulationPopupRequest::Delete, index });
            focusAfterDelete_.reset();
        };
        // The connection rows come before the add row in the child order, so the tree order is the reading order.
        addChildComponent(*row, getIndexOfChildComponent(addRow_.get()));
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
        amount.format = [](double value) { return juce::String(juce::roundToInt(value)); };
        amount.enabled = model_.enabled;
        amount.readOnly = model_.readOnly;
        amount.compact = true;
        amount.help = amountHelp(number, destination, model_.notices);
        row.amount.control.setModel(std::move(amount));
        row.remove.show(structural, deleteHelp(number, blocked));
    }

    addRow_->source.control.setModel(sourceModel("modulation.source.new",
                                                 pending_ ? modulationSourceName(*pending_) : noModulation, structural,
                                                 newSourceHelp(blocked)));
    // Without a source, ADD NEW CONNECTION waits for the choice in the add row.
    const auto waiting = structural && !pending_.has_value();
    addRow_->add.show(structural && pending_.has_value(),
                      addHelp(waiting ? std::vector<HelpNotice> { { HelpNoticeKind::DisabledDependency,
                                                                    "No source is selected for the new connection.",
                                                                    "Select a source in the selector to the left." } }
                                      : blocked));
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
    drawText(graphics, titleText(), title, tokens::type::sectionTitle);

    const auto header = card.withTrimmedTop(layout::headerTop).withHeight(layout::headerHeight);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(header.withHeight(static_cast<int>(tokens::size::hairline)));
    const auto column = [&header](tokens::canvas::Bounds bounds) { return header.withX(header.getX() + bounds.x).withWidth(bounds.width); };
    drawText(graphics, "SOURCE", column(layout::source), tokens::type::caption);
    drawText(graphics, "DESTINATION", column(layout::destination), tokens::type::caption);
    drawText(graphics, "AMOUNT", column(layout::amount), tokens::type::caption);
}

void ModulationPopup::resized()
{
    const auto card = cardBounds();
    close_.setBounds(rect(layout::close) + card.getPosition());
    for (std::size_t index = 0; index < rows_.size(); ++index)
        rows_[index]->setBounds(card.getX(), card.getY() + layout::rowsTop + static_cast<int>(index) * layout::rowHeight,
                                layout::cardWidth, layout::rowHeight);
    addRow_->setBounds(card.getX(),
                       card.getY() + layout::rowsTop + static_cast<int>(model_.rows.size()) * layout::rowHeight,
                       layout::cardWidth, layout::addRowHeight);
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
