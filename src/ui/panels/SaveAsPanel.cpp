#include "panels/SaveAsPanel.h"

#include "panels/PresetTags.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace solstice::ui
{
namespace
{
namespace geometry = tokens::canvas::saveAs;
namespace chipGeometry = tokens::canvas::browser;

// The layout contract reads these component properties.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
const juce::Identifier controlKey { "solstice.control" };
const juce::Identifier labelKey { "solstice.label" };

constexpr tokens::TypeRole warningRole { tokens::type::detail.size, tokens::type::detail.weight,
                                         tokens::colour::warning, tokens::type::detail.tracking,
                                         tokens::type::detail.lineHeight };
constexpr tokens::TypeRole errorRole { tokens::type::detail.size, tokens::type::detail.weight, tokens::colour::error,
                                       tokens::type::detail.tracking, tokens::type::detail.lineHeight };

constexpr const char* tagSide { "Filter or tag side" };
// The help topics of the SOURCE, INSTRUMENT, ARTICULATION, and TIMBRE chips, in preset_tags group order.
constexpr std::array<const char*, 4> tagHelp { "saveas.tag.source", "saveas.tag.instrument", "saveas.tag.articulation",
                                               "saveas.tag.timbre" };

juce::Rectangle<int> rect(tokens::canvas::Bounds bounds)
{
    return canvasRectangle(bounds);
}

juce::String toString(std::string_view text)
{
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

void setControl(juce::Component& component, const juce::String& type, const juce::String& label = {})
{
    component.getProperties().set(controlKey, type);
    if (label.isNotEmpty())
        component.getProperties().set(labelKey, label);
}

/** A transparent container at a canvas rectangle. A region area carries the region and side of the layout contract. */
class Area : public juce::Component
{
public:
    explicit Area(bool tile = false) : tile_(tile)
    {
        setInterceptsMouseClicks(tile, true);
    }

    void setRegion(const juce::String& region, const juce::String& side)
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, juce::String::fromUTF8("\xe2\x80\x94"));
        values.set(pageKey, "SAVE AS");
    }

    void setCanvas(juce::Rectangle<int> canvas) { canvas_ = canvas; }

    // Puts a child at a canvas rectangle. A child area keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* area = dynamic_cast<Area*>(&child))
            area->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCaption(juce::String text) { caption_ = std::move(text); }

    void paint(juce::Graphics& graphics) override
    {
        if (tile_)
            drawTileFrame(graphics, getLocalBounds().toFloat());
        if (caption_.isNotEmpty())
            drawText(graphics, caption_,
                     getLocalBounds().withHeight(chipGeometry::groupCaptionHeight).withTrimmedLeft(tokens::space::sm),
                     tokens::type::sectionTitle);
    }

private:
    bool tile_;
    juce::Rectangle<int> canvas_;
    juce::String caption_;
};

/** Starts the focus on the name field. */
class Traverser final : public juce::KeyboardFocusTraverser
{
public:
    explicit Traverser(juce::Component& first) : first_(first) {}

    juce::Component* getDefaultComponent(juce::Component*) override { return &first_; }

private:
    juce::Component& first_;
};

/** One tag group of the column. */
struct TagGroup
{
    Area area;
    std::vector<std::unique_ptr<Chip>> chips;
};

bool hasTag(const SaveAsRequest& request, const juce::String& label)
{
    const auto text = label.toStdString();
    return std::find(request.tags.begin(), request.tags.end(), text) != request.tags.end();
}

// Puts the chips from left to right under the caption and wraps them at the right edge. Returns the end of the last row.
int flow(Area& area, const std::vector<Chip*>& items)
{
    const auto inner = area.getLocalBounds().withTrimmedTop(chipGeometry::groupCaptionHeight).reduced(tokens::space::sm, 0);
    auto x = inner.getX();
    auto y = inner.getY();
    for (auto* chip : items)
    {
        const auto width = chip->preferredWidth();
        if (x > inner.getX() && x + width > inner.getRight())
        {
            x = inner.getX();
            y += chipGeometry::chipHeight + chipGeometry::chipGap;
        }
        chip->setBounds(x, y, width, chipGeometry::chipHeight);
        x += width + chipGeometry::chipGap;
    }
    return x;
}
} // namespace

struct SaveAsPanel::Parts
{
    Area header;
    Area column { true };
    Area typeGroup;
    Chip mpe { "MPE" };
    Chip standard { "Standard" };
    Toggle autoDetect;
    std::array<TagGroup, preset_tags::groups.size()> groups;

    Area form;
    TextLine nameCaption { tokens::type::sectionTitle };
    TextField name;
    TextLine target { tokens::type::caption };
    TextLine warning { warningRole };
    TextLine error { errorRole };
    TextLine descriptionCaption { tokens::type::sectionTitle };
    TextField description { TextField::Style::Multiline };

    Area actions;
    ActionButton cancel { "Cancel", ActionButton::Variant::Secondary };
    ActionButton save { "Save As", ActionButton::Variant::Primary };
};

SaveAsPanel::SaveAsPanel() : parts_(std::make_unique<Parts>())
{
    setTitle(titleText);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);
    auto& parts = *parts_;

    parts.header.setCaption(titleText);
    addAndMakeVisible(parts.header);

    // TYPE
    parts.typeGroup.setRegion("TYPE", tagSide);
    parts.typeGroup.setCaption("TYPE");
    parts.typeGroup.setComponentID("saveAs.group.TYPE");
    for (auto* chip : { &parts.mpe, &parts.standard })
    {
        setControl(*chip, "Chip");
        chip->setComponentID("saveAs.chip.TYPE." + chip->getButtonText());
        attachHelp(*chip, catalogHelp("saveas.type", chip->getButtonText()));
        const auto type = chip == &parts.mpe ? SaveAsPresetType::Mpe : SaveAsPresetType::Standard;
        // A type chip selects its type. The type chips act as one choice, so a click on the selected chip keeps it.
        chip->setSelectCallback(
            [this, type](bool)
            {
                auto request = currentRequest();
                request.type = type;
                edit(std::move(request));
            });
        parts.typeGroup.addAndMakeVisible(*chip);
    }
    setControl(parts.autoDetect, "Toggle", "AUTO DETECT");
    parts.autoDetect.setComponentID("saveAs.autoDetect");
    ControlModel autoDetect;
    autoDetect.id = "saveAs.autoDetect";
    autoDetect.label = "AUTO DETECT";
    autoDetect.enabled = false;
    autoDetect.compact = true;
    autoDetect.help = catalogHelp("saveas.auto-detect", std::nullopt,
                                  { { HelpNoticeKind::DisabledDependency, "SAVE AS has no type detection.",
                                      "Choose MPE or Standard." } });
    parts.autoDetect.setModel(autoDetect);
    parts.typeGroup.addAndMakeVisible(parts.autoDetect);
    parts.column.addAndMakeVisible(parts.typeGroup);

    // SOURCE, INSTRUMENT, ARTICULATION, and TIMBRE
    for (std::size_t index = 0; index < parts.groups.size(); ++index)
    {
        const auto& tags = preset_tags::groups[index];
        auto& group = parts.groups[index];
        const auto name = toString(tags.name);
        group.area.setRegion(name, tagSide);
        group.area.setCaption(name);
        group.area.setComponentID("saveAs.group." + name);
        for (std::size_t tag = 0; tag < tags.count; ++tag)
        {
            const auto label = toString(tags.labels[tag]);
            auto& chip = *group.chips.emplace_back(std::make_unique<Chip>(label));
            setControl(chip, "Chip");
            chip.setComponentID("saveAs.chip." + name + "." + label);
            attachHelp(chip, catalogHelp(tagHelp[index], label));
            // The file keeps one flat tag list, so a label in two groups changes in both groups.
            chip.setSelectCallback(
                [this, label](bool on)
                {
                    auto request = currentRequest();
                    auto& values = request.tags;
                    const auto text = label.toStdString();
                    values.erase(std::remove(values.begin(), values.end(), text), values.end());
                    if (on)
                        values.push_back(text);
                    edit(std::move(request));
                });
            group.area.addAndMakeVisible(chip);
        }
        parts.column.addAndMakeVisible(group.area);
    }
    addAndMakeVisible(parts.column);

    // Form
    parts.form.setRegion("Form", "Right");
    parts.nameCaption.setText("NAME");
    parts.descriptionCaption.setText("DESCRIPTION");
    setControl(parts.name, "Text field", "Name");
    setControl(parts.description, "Multiline text field", "Description");
    setControl(parts.target, "Read-only value", "Target path");
    setControl(parts.warning, "Read-only text", "Replacement warning");
    parts.target.setComponentID("saveAs.target");
    parts.warning.setComponentID("saveAs.warning");
    parts.error.setComponentID("saveAs.error");
    parts.warning.setText(warningText);
    parts.name.setEventCallback(
        [this](const TextEvent& event)
        {
            if (event.gesture != TextGesture::Commit)
                return;
            auto request = currentRequest();
            request.name = event.text.toStdString();
            edit(std::move(request));
        });
    parts.description.setEventCallback(
        [this](const TextEvent& event)
        {
            if (event.gesture != TextGesture::Commit)
                return;
            auto request = currentRequest();
            request.description = event.text.toStdString();
            edit(std::move(request));
        });
    for (auto* child : std::initializer_list<juce::Component*> { &parts.nameCaption, &parts.name, &parts.descriptionCaption,
                                                                 &parts.description, &parts.target, &parts.warning,
                                                                 &parts.error })
        parts.form.addAndMakeVisible(*child);
    addAndMakeVisible(parts.form);

    // Actions
    parts.actions.setRegion("Actions", "Right");
    for (auto* button : { &parts.cancel, &parts.save })
    {
        setControl(*button, "Button");
        button->setCompact(true);
        parts.actions.addAndMakeVisible(*button);
    }
    parts.cancel.setComponentID("saveAs.cancel");
    parts.save.setComponentID("saveAs.save");
    parts.cancel.onClick = [this] { send(CancelSaveAs {}); };
    attachHelp(parts.cancel, catalogHelp("saveas.cancel"));
    parts.save.onClick = [this] { send(SubmitSaveAs { currentRequest(), model_.mode }); };
    addAndMakeVisible(parts.actions);

    update();
}

SaveAsPanel::~SaveAsPanel() = default;

void SaveAsPanel::setModel(SaveAsModel model)
{
    model_ = std::move(model);
    update();
}

void SaveAsPanel::setActionCallback(SaveAsActionCallback callback)
{
    callback_ = std::move(callback);
}

SaveAsRequest SaveAsPanel::currentRequest() const
{
    auto request = model_.request;
    request.name = parts_->name.text().toStdString();
    request.description = parts_->description.text().toStdString();
    return request;
}

void SaveAsPanel::send(const SaveAsAction& action)
{
    // The callback can replace itself, so it runs from a copy.
    if (auto callback = callback_)
        callback(action);
}

void SaveAsPanel::edit(SaveAsRequest request)
{
    send(EditSaveAs { std::move(request) });
}

void SaveAsPanel::update()
{
    auto& parts = *parts_;
    const auto& request = model_.request;
    const auto existing = model_.mode == SaveAsMode::Update && !model_.upgrade;

    parts.mpe.setSelected(request.type == SaveAsPresetType::Mpe);
    parts.standard.setSelected(request.type == SaveAsPresetType::Standard);
    for (auto& group : parts.groups)
        for (auto& chip : group.chips)
            chip->setSelected(hasTag(request, chip->getButtonText()));

    // A model that cannot save gives its reason to the name field and the save button.
    std::vector<HelpNotice> notices;
    if (!model_.available || !model_.error.empty())
        notices.push_back({ HelpNoticeKind::InvalidInput,
                            model_.error.empty() ? juce::String("Solstice cannot save to this target.")
                                                 : juce::String::fromUTF8(model_.error.c_str()),
                            "Change the name, or choose the My presets folder in onboarding." });

    TextModel name;
    name.id = "saveAs.name";
    name.label = "Name";
    name.text = juce::String::fromUTF8(request.name.c_str());
    name.placeholder = "Preset name";
    name.labelVisible = false;
    name.compact = true;
    name.help = catalogHelp("saveas.name", std::nullopt, notices);
    parts.name.setModel(name);

    TextModel description;
    description.id = "saveAs.description";
    description.label = "Description";
    description.text = juce::String::fromUTF8(request.description.c_str());
    description.placeholder = "Description";
    description.labelVisible = false;
    description.compact = true;
    description.help = catalogHelp("saveas.description");
    parts.description.setModel(description);

    const auto target = model_.target.u8string();
    parts.target.setText(juce::String::fromUTF8(target.c_str()));
    parts.warning.setText(model_.upgrade ? upgradeText : warningText);
    parts.warning.setVisible(existing || model_.upgrade);
    parts.error.setText(juce::String::fromUTF8(model_.error.c_str()));
    parts.error.setVisible(!model_.error.empty());
    parts.save.setButtonText(existing ? "Update" : "Save As");
    parts.save.setTitle(parts.save.getButtonText());
    attachHelp(parts.save, catalogHelp(existing ? "saveas.update" : "saveas.save", std::nullopt, std::move(notices)));
    resized();
}

TextField& SaveAsPanel::nameField() noexcept
{
    return parts_->name;
}

TextField& SaveAsPanel::descriptionField() noexcept
{
    return parts_->description;
}

TextLine& SaveAsPanel::targetLine() noexcept
{
    return parts_->target;
}

TextLine& SaveAsPanel::warningLine() noexcept
{
    return parts_->warning;
}

TextLine& SaveAsPanel::errorLine() noexcept
{
    return parts_->error;
}

ActionButton& SaveAsPanel::cancelButton() noexcept
{
    return parts_->cancel;
}

ActionButton& SaveAsPanel::saveButton() noexcept
{
    return parts_->save;
}

Toggle& SaveAsPanel::autoDetect() noexcept
{
    return parts_->autoDetect;
}

Chip& SaveAsPanel::typeChip(SaveAsPresetType type) noexcept
{
    return type == SaveAsPresetType::Mpe ? parts_->mpe : parts_->standard;
}

Chip* SaveAsPanel::tagChip(std::size_t group, const juce::String& label) noexcept
{
    if (group >= parts_->groups.size())
        return nullptr;
    for (auto& chip : parts_->groups[group].chips)
        if (chip->getButtonText() == label)
            return chip.get();
    return nullptr;
}

juce::Component& SaveAsPanel::group(std::size_t index) noexcept
{
    if (index == 0 || index > parts_->groups.size())
        return parts_->typeGroup;
    return parts_->groups[index - 1].area;
}

juce::Component& SaveAsPanel::tagColumn() noexcept
{
    return parts_->column;
}

juce::Component& SaveAsPanel::header() noexcept
{
    return parts_->header;
}

void SaveAsPanel::paint(juce::Graphics& graphics)
{
    const auto page = rect(geometry::page);
    graphics.setColour(colour(tokens::colour::scrim));
    graphics.fillRect(getLocalBounds().withBottom(page.getY()));
    graphics.setColour(colour(tokens::colour::window));
    graphics.fillRect(page);
}

void SaveAsPanel::resized()
{
    auto& parts = *parts_;
    const auto put = [](Area& area, juce::Rectangle<int> canvas)
    {
        area.setCanvas(canvas);
        area.setBounds(canvas);
    };

    put(parts.header, rect(geometry::header));

    // Tag column
    put(parts.column, rect(geometry::tagColumn));
    parts.column.place(parts.typeGroup, rect(geometry::groups[0]));
    const auto typeEnd = flow(parts.typeGroup, { &parts.mpe, &parts.standard });
    const auto typeInner = parts.typeGroup.getLocalBounds()
                               .withTrimmedTop(chipGeometry::groupCaptionHeight)
                               .reduced(tokens::space::sm, 0);
    parts.autoDetect.setBounds(
        typeInner.withLeft(typeEnd + tokens::space::sm).withHeight(parts.autoDetect.preferredHeight()));
    for (std::size_t index = 0; index < parts.groups.size(); ++index)
    {
        auto& group = parts.groups[index];
        parts.column.place(group.area, rect(geometry::groups[index + 1]));
        std::vector<Chip*> items;
        for (auto& chip : group.chips)
            items.push_back(chip.get());
        flow(group.area, items);
    }

    // Form
    put(parts.form, rect(geometry::nameCaption).getUnion(rect(geometry::description)));
    parts.form.place(parts.nameCaption, rect(geometry::nameCaption));
    parts.form.place(parts.name, rect(geometry::name));
    parts.form.place(parts.target, rect(geometry::target));
    parts.form.place(parts.warning, rect(geometry::warning));
    parts.form.place(parts.error, rect(geometry::error));
    parts.form.place(parts.descriptionCaption, rect(geometry::descriptionCaption));
    parts.form.place(parts.description, rect(geometry::description));

    // Actions
    put(parts.actions, rect(geometry::actions.front()).getUnion(rect(geometry::actions.back())));
    parts.actions.place(parts.cancel, rect(geometry::actions[0]));
    parts.actions.place(parts.save, rect(geometry::actions[1]));
}

bool SaveAsPanel::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control comes here when the control does not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send(CancelSaveAs {});
        return true;
    }

    return false;
}

std::unique_ptr<juce::ComponentTraverser> SaveAsPanel::createKeyboardFocusTraverser()
{
    return std::make_unique<Traverser>(parts_->name);
}
} // namespace solstice::ui
