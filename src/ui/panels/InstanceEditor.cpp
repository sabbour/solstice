#include "panels/InstanceEditor.h"

namespace solstice::ui
{
InstanceEditor::InstanceEditor(juce::String title, std::vector<std::string_view> sections)
    : SectionTile(std::move(title)), sections_(std::move(sections))
{
    // The editor forwards each control event unchanged. The owner stores the value and sends a new model.
    const auto forward = [this](const ControlEvent& event) { send(event); };

    for (const auto section : sections_)
    {
        Instance instance;
        instance.specs = visibleControls(section);
        // No label rules: toggles and steppers go into the header, and all primary knobs share one body grid.
        const auto split = splitSpecs(instance.specs, {}, {});
        instance.header = std::make_unique<SchemaControlGrid>(split.header, forward);
        instance.body = std::make_unique<SchemaControlGrid>(split.groups.empty() ? std::vector<const ControlSpec*> {}
                                                                                 : split.groups.front().specs,
                                                            forward);
        // One disclosure opens the advanced controls of every instance, so the instances keep the same height.
        instance.advanced = std::make_unique<AdvancedArea>(split.advanced, forward, [this](bool open)
        {
            setAdvancedOpen(open);
            send(AdvancedEvent { getTitle(), open });
        });
        addChildComponent(*instance.header);
        addChildComponent(*instance.body);
        addChildComponent(*instance.advanced);
        instances_.push_back(std::move(instance));
    }

    juce::StringArray options;
    for (const auto section : sections_)
        options.add(specText(section));
    selector_.setOptions(options);
    // The selector changes view state. The editor selects the instance and reports its section as a SelectEvent.
    selector_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;

        const auto previous = selected_;
        selectInstance(juce::roundToInt(event.value));
        if (selected_ != previous)
            send(SelectEvent { specText(sections_[static_cast<std::size_t>(selected_)]) });
    });
    addAndMakeVisible(selector_);

    syncVisibility();
    setModel({});
}

InstanceEditor::~InstanceEditor() = default;

void InstanceEditor::setModel(PanelModel model)
{
    model_ = std::move(model);

    for (auto& instance : instances_)
    {
        instance.header->setValues(model_.values, model_.enabled);
        instance.body->setValues(model_.values, model_.enabled);
        instance.advanced->grid().setValues(model_.values, model_.enabled);
        instance.advanced->disclosure().setEnabled(model_.enabled);
    }

    syncSelector();
    setModified(hasModifiedValue());
}

void InstanceEditor::setActionCallback(EditorActionCallback callback)
{
    callback_ = std::move(callback);
}

void InstanceEditor::setSelectionCallback(std::function<void()> callback)
{
    selectionCallback_ = std::move(callback);
}

void InstanceEditor::selectInstance(int index)
{
    if (index < 0 || index >= static_cast<int>(instances_.size()) || index == selected_)
        return;

    selected_ = index;
    syncSelector();
    syncVisibility();
    resized();
    repaint();

    if (selectionCallback_)
        selectionCallback_();
}

const ControlSpec* InstanceEditor::findSpec(int instance, std::string_view label) const
{
    if (instance < 0 || instance >= static_cast<int>(instances_.size()))
        return nullptr;

    for (const auto* spec : instances_[static_cast<std::size_t>(instance)].specs)
        if (spec->label == label)
            return spec;

    return nullptr;
}

juce::Component* InstanceEditor::control(const juce::String& schemaId) const
{
    for (const auto& instance : instances_)
        for (auto* grid : { instance.header.get(), instance.body.get(), &instance.advanced->grid() })
            if (auto* found = grid->control(schemaId))
                return found;

    return nullptr;
}

void InstanceEditor::setAdvancedOpen(bool open)
{
    advancedOpen_ = open;
    for (auto& instance : instances_)
        instance.advanced->setOpen(open);
    resized();
}

void InstanceEditor::setGraph(std::unique_ptr<juce::Component> graph, std::function<int()> height)
{
    if (graph_ != nullptr)
        removeChildComponent(graph_.get());

    graph_ = std::move(graph);
    graphHeight_ = std::move(height);

    if (graph_ != nullptr)
        addAndMakeVisible(*graph_);

    resized();
}

bool InstanceEditor::hasModifiedValue() const
{
    for (const auto& instance : instances_)
        if (instance.header->isModified() || instance.body->isModified() || instance.advanced->grid().isModified())
            return true;

    return false;
}

std::vector<FlowItem> InstanceEditor::bodyItems(int index, int contentWidth) const
{
    auto* grid = instances_[static_cast<std::size_t>(index)].body.get();
    const auto wide = graph_ != nullptr && contentWidth >= tokens::size::splitPanelMinWidth;

    // A wide tile puts the graph at the right of the knobs, and the knobs get at most 3/5 of the width.
    // layoutFlow puts tokens::space::xl between two items, so the two widths fill one line.
    const auto gap = tokens::space::xl;
    const auto gridWidth = wide ? juce::jmin(grid->preferredWidth(), (contentWidth - gap) * 3 / 5) : grid->preferredWidth();
    const auto graphWidth = wide ? contentWidth - gap - gridWidth : contentWidth;

    std::vector<FlowItem> items;
    items.push_back({ {}, grid, [gridWidth] { return gridWidth; }, [grid](int width) { return grid->heightForWidth(width); } });

    if (graph_ != nullptr)
        items.push_back({ {}, graph_.get(), [graphWidth] { return graphWidth; },
                          [this](int) { return graphHeight_ ? graphHeight_() : 0; } });

    return items;
}

// The selector is the first row. layoutComposite places the header grid, the body flow, and the advanced area under it.
int InstanceEditor::layoutInstance(int index, int width, bool apply)
{
    const auto contentWidth = juce::jmax(0, width - tokens::space::tilePaddingX * 2);
    const auto content = juce::Rectangle<int>(tokens::space::tilePaddingX, contentBounds().getY(), contentWidth, 0);
    const auto selectorHeight = selector_.preferredHeight();

    // Each instance tab has a maximum width, so a few tabs do not stretch across a wide tile.
    if (apply)
        selector_.setBounds(content.getX(), content.getY(),
                            juce::jmin(contentWidth, static_cast<int>(sections_.size()) * tokens::size::instanceTabWidth),
                            selectorHeight);

    auto& instance = instances_[static_cast<std::size_t>(index)];
    auto items = bodyItems(index, contentWidth);
    const auto top = selectorHeight + tokens::space::md;
    const auto height = layoutComposite(*instance.header, items, *instance.advanced, content.withTrimmedTop(top), apply);

    if (apply)
        shownItems_ = std::move(items);

    return top + height;
}

int InstanceEditor::measureInstance(int index, int width) const
{
    // Measurement does not move a component, so the const editor can share the layout code.
    return const_cast<InstanceEditor*>(this)->layoutInstance(index, width, false);
}

int InstanceEditor::heightForWidth(int width) const
{
    // The tallest instance sets the height, so the tile keeps its size when the selection changes.
    auto height = 0;
    for (int index = 0; index < static_cast<int>(instances_.size()); ++index)
        height = juce::jmax(height, measureInstance(index, width));

    return heightForContent(height);
}

void InstanceEditor::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, shownItems_, model_.enabled);
}

void InstanceEditor::resized()
{
    if (instances_.empty())
        return;

    layoutInstance(selected_, getWidth(), true);
    syncVisibility();
}

void InstanceEditor::send(EditorAction action)
{
    if (callback_)
        callback_(action);
}

void InstanceEditor::syncSelector()
{
    ControlModel model;
    model.id = getTitle() + " Instance";
    model.label = "Instance";
    model.value = selected_;
    model.minimum = 0.0;
    model.maximum = juce::jmax(0, static_cast<int>(sections_.size()) - 1);
    model.defaultValue = 0.0;
    model.compact = true;
    model.enabled = model_.enabled;
    selector_.setModel(std::move(model));
}

void InstanceEditor::syncVisibility()
{
    // The other instances keep their grids, so each visible spec has exactly one control in the tree.
    for (std::size_t index = 0; index < instances_.size(); ++index)
    {
        const auto shown = static_cast<int>(index) == selected_;
        instances_[index].header->setVisible(shown);
        instances_[index].body->setVisible(shown);
        instances_[index].advanced->setVisible(shown && !instances_[index].advanced->isEmpty());
    }
}
} // namespace solstice::ui
