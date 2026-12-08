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

ControlModel sourceModel(const juce::String& id, const juce::String& text, bool enabled, const juce::String& reason)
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
    if (!enabled)
        model.note = reason;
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

void setReason(ActionButton& button, bool enabled, const juce::String& reason)
{
    button.setEnabled(enabled);
    button.setTooltip(enabled ? juce::String() : reason);
    button.setDescription(enabled ? juce::String() : reason);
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
    Row() : destination(tokens::type::controlValue)
    {
        setInterceptsMouseClicks(false, true);
        setRegion(*this, "Connections", "Center", "Each connection");
        source.control.setChoices(categoryChoices());
        destination.setTitle("Destination");
        destination.getProperties().set(controlKey, "Read-only value");
        remove.setCompact(true);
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
    TextLine destination;
    Bare<HorizontalSlider> amount;
    ActionButton remove { "DELETE", ActionButton::Variant::Secondary };
};

class ModulationPopup::AddRow final : public juce::Component
{
public:
    AddRow()
    {
        setInterceptsMouseClicks(false, true);
        setRegion(*this, "Add connection", "Center", dash());
        source.control.setChoices(categoryChoices());
        add.setCompact(true);
        addAndMakeVisible(source);
        addAndMakeVisible(add);
    }

    void resized() override
    {
        source.setBounds(rect(layout::addSource));
        add.setBounds(rect(layout::add));
    }

    Bare<ComboBox> source;
    ActionButton add { "ADD NEW CONNECTION", ActionButton::Variant::Secondary };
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
    addRow_->add.onClick = [this]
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
    return rows_.at(static_cast<std::size_t>(row))->remove;
}

ComboBox& ModulationPopup::addSourceSelector()
{
    return addRow_->source.control;
}

ActionButton& ModulationPopup::addButton()
{
    return addRow_->add;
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
        row->remove.onClick = [this, index]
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
        const auto id = "modulation.source." + juce::String(static_cast<int>(index) + 1);
        row.source.control.setModel(sourceModel(id, data.source, structural, model_.structuralReason));
        row.destination.setText(destination);
        row.destination.setTitle("Destination");
        row.destination.setDescription(destination);

        ControlModel amount;
        amount.id = "modulation.amount." + juce::String(static_cast<int>(index) + 1);
        amount.label = "Amount";
        amount.minimum = -100.0;
        amount.maximum = 100.0;
        amount.defaultValue = 0.0;
        amount.value = data.amount;
        amount.format = [](double value) { return juce::String(juce::roundToInt(value)); };
        amount.enabled = model_.enabled;
        amount.readOnly = model_.readOnly;
        amount.compact = true;
        row.amount.control.setModel(std::move(amount));
        setReason(row.remove, structural, model_.structuralReason);
    }

    addRow_->source.control.setModel(sourceModel("modulation.source.new",
                                                 pending_ ? modulationSourceName(*pending_) : noModulation, structural,
                                                 model_.structuralReason));
    setReason(addRow_->add, structural && pending_.has_value(),
              structural ? juce::String("Choose a source first.") : model_.structuralReason);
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
