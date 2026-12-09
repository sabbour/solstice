#include "panels/NewPresetPanel.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
const juce::String titleText { "NEW PRESET" };
const juce::String subtitleText { "Start from a blank preset or a template." };
const juce::String templatesTitle { "TEMPLATES" };
const juce::String unsavedText { "The current preset has unsaved edits. Create asks before it replaces them." };

constexpr int padding { tokens::space::tilePaddingX };
} // namespace

NewPresetPanel::NewPresetPanel()
{
    setTitle("New preset");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    blank_.setEventCallback([this](const ItemEvent&) { send({ NewPresetAction::Kind::Select, -1 }); });
    note_.setAccessibleName("Unsaved changes note");
    note_.setText(unsavedText);
    cancel_.onClick = [this] { send({ NewPresetAction::Kind::Cancel, model_.selected }); };
    create_.onClick = [this] { send({ NewPresetAction::Kind::Create, model_.selected }); };
    for (auto* button : { &cancel_, &create_ })
        button->setCompact(true);
    attachHelp(blank_, catalogHelp("new.blank"));
    attachHelp(cancel_, catalogHelp("new.cancel"));
    attachHelp(create_, catalogHelp("new.create"));

    addAndMakeVisible(blank_);
    addChildComponent(note_);
    addAndMakeVisible(cancel_);
    addAndMakeVisible(create_);
    setModel({});
}

NewPresetPanel::~NewPresetPanel() = default;

std::optional<HelpModel> NewPresetPanel::helpModel() const
{
    return catalogHelp("dialog.new-preset");
}

void NewPresetPanel::setModel(NewPresetModel model)
{
    model_ = std::move(model);

    ListRowModel blank;
    blank.id = "new.blank";
    blank.title = "Blank preset";
    blank.detail = model_.blankDetail;
    blank.selected = model_.selected < 0;
    blank_.setModel(blank);

    while (templates_.size() > model_.templates.size())
        templates_.pop_back();
    while (templates_.size() < model_.templates.size())
    {
        const auto index = static_cast<int>(templates_.size());
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this, index](const ItemEvent&) { send({ NewPresetAction::Kind::Select, index }); });
        addAndMakeVisible(*row);
        templates_.push_back(std::move(row));
    }

    for (std::size_t index = 0; index < templates_.size(); ++index)
    {
        const auto& item = model_.templates[index];
        ListRowModel row;
        row.id = "new.template." + item.id;
        row.title = item.name;
        row.statusText = item.type;
        row.selected = model_.selected == static_cast<int>(index);
        templates_[index]->setModel(row);
        // The rows share one topic. The title names the template, and the value gives its type.
        auto help = catalogHelp("new.template", item.type);
        if (help.has_value())
            help->title = item.name;
        attachHelp(*templates_[index], help);
    }

    note_.setVisible(model_.unsaved);

    // The Tab order follows the reading order of the card.
    auto order = 1;
    for (auto* control : controls())
        control->setExplicitFocusOrder(order++);

    resized();
    repaint();
}

void NewPresetPanel::setActionCallback(std::function<void(const NewPresetAction&)> callback)
{
    callback_ = std::move(callback);
}

void NewPresetPanel::send(NewPresetAction action)
{
    if (callback_)
        callback_(action);
}

std::vector<juce::Component*> NewPresetPanel::controls()
{
    std::vector<juce::Component*> result { &blank_ };
    for (auto& row : templates_)
        result.push_back(row.get());
    if (note_.isVisible())
        result.push_back(&note_);
    result.push_back(&cancel_);
    result.push_back(&create_);
    return result;
}

ListRow& NewPresetPanel::row(int index) noexcept
{
    if (index < 0 || index >= static_cast<int>(templates_.size()))
        return blank_;
    return *templates_[static_cast<std::size_t>(index)];
}

int NewPresetPanel::cardHeight() const
{
    const auto title = tokens::type::sectionTitle.lineHeight;
    auto rows = 0;
    for (const auto& row : templates_)
        rows += row->preferredHeight();
    return padding + title + tokens::space::xs + tokens::type::detail.lineHeight + tokens::space::md + blank_.preferredHeight()
         + tokens::space::md + title + tokens::space::xs + rows + tokens::space::md
         + (model_.unsaved ? tokens::type::caption.lineHeight + tokens::space::sm : 0) + tokens::size::compactControlHeight
         + padding;
}

juce::Rectangle<int> NewPresetPanel::cardBounds() const
{
    return getLocalBounds().withSizeKeepingCentre(tokens::canvas::dialogWidth, cardHeight());
}

void NewPresetPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
    const auto card = cardBounds();
    drawTileFrame(graphics, card.toFloat());

    auto area = card.reduced(padding);
    drawText(graphics, titleText, area.removeFromTop(tokens::type::sectionTitle.lineHeight), tokens::type::sectionTitle);
    area.removeFromTop(tokens::space::xs);
    drawText(graphics, subtitleText, area.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);

    const auto templatesTop = blank_.getBottom() + tokens::space::md;
    drawText(graphics, templatesTitle, area.withY(templatesTop).withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);
}

void NewPresetPanel::resized()
{
    auto area = cardBounds().reduced(padding);
    area.removeFromTop(tokens::type::sectionTitle.lineHeight + tokens::space::xs + tokens::type::detail.lineHeight
                       + tokens::space::md);
    blank_.setBounds(area.removeFromTop(blank_.preferredHeight()));
    area.removeFromTop(tokens::space::md + tokens::type::sectionTitle.lineHeight + tokens::space::xs);
    for (auto& row : templates_)
        row->setBounds(area.removeFromTop(row->preferredHeight()));
    area.removeFromTop(tokens::space::md);

    if (model_.unsaved)
    {
        note_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight));
        area.removeFromTop(tokens::space::sm);
    }

    auto buttons = area.removeFromTop(tokens::size::compactControlHeight);
    const auto width = tokens::size::controlColumn;
    create_.setBounds(buttons.removeFromRight(width));
    buttons.removeFromRight(tokens::space::sm);
    cancel_.setBounds(buttons.removeFromRight(width));
}

bool NewPresetPanel::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send({ NewPresetAction::Kind::Cancel, model_.selected });
        return true;
    }

    return false;
}
} // namespace solstice::ui
