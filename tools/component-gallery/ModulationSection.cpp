#include "GallerySection.h"

#include "panels/EnvelopeEditor.h"
#include "panels/LfoEditor.h"
#include "panels/MathEditor.h"
#include "panels/ModulationEditor.h"
#include "theme/SolsticeTheme.h"

#include <array>
#include <variant>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

enum class EditorState
{
    Normal,
    Selected,
    Disabled,
    Modified
};

juce::String stateName(EditorState state)
{
    switch (state)
    {
        case EditorState::Normal:
            return "Normal";
        case EditorState::Selected:
            return "Selected";
        case EditorState::Disabled:
            return "Disabled";
        case EditorState::Modified:
            return "Modified";
    }

    return {};
}

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

int captionHeight()
{
    return tokens::type::detail.lineHeight + tokens::space::sm;
}

ui::PanelModel panelModel(EditorState state, ui::ControlValues modified)
{
    ui::PanelModel model;
    model.enabled = state != EditorState::Disabled;
    if (state == EditorState::Modified)
        model.values = std::move(modified);
    return model;
}

// The advanced area changes the editor height. The gallery page then measures and lays out all sections again.
// Without a page, for example in the snapshot test, the section lays out its own rows.
void relayout(juce::Component& editor)
{
    if (auto* viewport = editor.findParentComponentOfClass<juce::Viewport>())
        if (auto* page = viewport->getParentComponent())
        {
            page->resized();
            return;
        }

    if (auto* section = editor.getParentComponent())
        section->resized();
}

// The gallery is the owner of each editor. It stores each committed value and sends the new model back.
template <typename Editor>
void storeCommits(Editor& editor)
{
    editor.setActionCallback([&editor](const ui::EditorAction& action)
    {
        if (std::holds_alternative<ui::AdvancedEvent>(action))
        {
            relayout(editor);
            return;
        }

        const auto* event = std::get_if<ui::ControlEvent>(&action);
        if (event == nullptr || event->gesture == ui::ControlGesture::Preview || event->gesture == ui::ControlGesture::Cancel)
            return;

        auto next = editor.model();
        next.values[event->id] = event->value;
        editor.setModel(std::move(next));
    });
}

// The modulation owner applies a committed node or row value to the structural model.
void storeModulationCommits(ui::ModulationEditor& editor)
{
    editor.setActionCallback([&editor](const ui::EditorAction& action)
    {
        auto next = editor.model();

        if (const auto* node = std::get_if<ui::NodeEvent>(&action))
        {
            if (node->gesture != ui::ControlGesture::Commit)
                return;
            for (auto& curve : next.curves)
                if (curve.id == node->id && node->node >= 0 && node->node < static_cast<int>(curve.points.size()))
                    curve.points[static_cast<std::size_t>(node->node)] = node->position;
        }
        else if (const auto* event = std::get_if<ui::ControlEvent>(&action))
        {
            if (event->gesture == ui::ControlGesture::Preview || event->gesture == ui::ControlGesture::Cancel)
                return;
            for (auto& connection : next.connections)
            {
                if (event->id == connection.id + ".source")
                    connection.source = juce::roundToInt(event->value);
                else if (event->id == connection.id + ".destination")
                    connection.destination = juce::roundToInt(event->value);
                else if (event->id == connection.id + ".weight")
                    connection.weight = event->value;
            }
        }

        next.modified = true;
        editor.setModel(std::move(next));
    });
}

std::unique_ptr<juce::Component> envelopeEditor(EditorState state)
{
    auto editor = std::make_unique<ui::EnvelopeEditor>();
    editor->setModel(panelModel(state, { { "Amp Envelope Attack", 0.35 },
                                         { "Amp Envelope Decay", 0.5 },
                                         { "Amp Envelope Sustain", 0.6 },
                                         { "Amp Envelope Release", 0.45 },
                                         { "Amp Envelope Release Slope", 0.4 } }));
    storeCommits(*editor);

    // The modified cell opens the advanced area, because it changes an advanced value.
    if (state == EditorState::Modified)
        editor->editor().setAdvancedOpen(true);

    // The selected cell shows another envelope and a selected graph node.
    if (state == EditorState::Selected)
    {
        editor->selectInstance(1);
        editor->graph().graph().selectNode(static_cast<int>(ui::EnvelopeNode::Decay));
    }

    return editor;
}

std::unique_ptr<juce::Component> lfoEditor(EditorState state)
{
    auto editor = std::make_unique<ui::LfoEditor>();
    editor->setModel(panelModel(state, { { "LFO 1 Wave Shape", 0.0 }, { "LFO 1 Frequency", 0.4 }, { "LFO 1 Level", 0.75 } }));
    storeCommits(*editor);

    // A Multi-mod instance has other controls and no wave shape, so the selected cell also shows the empty graph.
    if (state == EditorState::Selected)
        editor->selectInstance(5);

    return editor;
}

std::unique_ptr<juce::Component> mathEditor(EditorState state)
{
    auto editor = std::make_unique<ui::MathEditor>();
    editor->setModel(panelModel(state, { { "Math 1 Mode", 2.0 }, { "Math 1 Source 1 Amount", 0.5 }, { "Math 1 Scale Factor", 0.8 } }));
    storeCommits(*editor);

    if (state == EditorState::Selected)
        editor->selectInstance(2);

    return editor;
}

std::unique_ptr<juce::Component> modulationEditor(EditorState state)
{
    auto model = ui::modulationFixture();
    model.enabled = state != EditorState::Disabled;

    if (state == EditorState::Modified)
    {
        model.modified = true;
        model.curves[0].points[1] = { 0.5, 0.6 };
        model.connections[0].weight = 0.6;
        model.connections[1].destination = 5;
    }

    auto editor = std::make_unique<ui::ModulationEditor>();
    editor->setModel(std::move(model));
    storeModulationCommits(*editor);

    if (state == EditorState::Selected)
        if (auto* graph = editor->curveGraph(ui::MpeDimension::Press))
            graph->selectNode(1);

    return editor;
}

int editorHeight(juce::Component& component, int width)
{
    if (auto* envelope = dynamic_cast<ui::EnvelopeEditor*>(&component))
        return envelope->heightForWidth(width);
    if (auto* lfo = dynamic_cast<ui::LfoEditor*>(&component))
        return lfo->heightForWidth(width);
    if (auto* math = dynamic_cast<ui::MathEditor*>(&component))
        return math->heightForWidth(width);
    if (auto* modulation = dynamic_cast<ui::ModulationEditor*>(&component))
        return modulation->heightForWidth(width);
    return 0;
}

// Composites are wider than a state cell, so each state gets its own full-width row with a caption above it.
class ModulationSection final : public GallerySection
{
public:
    ModulationSection()
    {
        setTitle("Modulation editors");

        const std::array<std::pair<const char*, std::unique_ptr<juce::Component> (*)(EditorState)>, 4> editors { {
            { "Envelope editor", &envelopeEditor },
            { "LFO editor", &lfoEditor },
            { "Math editor", &mathEditor },
            { "Modulation editor", &modulationEditor },
        } };

        for (const auto& [name, make] : editors)
        {
            for (const auto state : { EditorState::Normal, EditorState::Selected, EditorState::Disabled, EditorState::Modified })
            {
                auto& row = rows_.emplace_back();
                row.caption = juce::String(name) + ": " + stateName(state);
                row.editor = make(state);
                addAndMakeVisible(*row.editor);
            }
        }
    }

    // This sum must match resized. The snapshot test sets the shell height from it.
    int heightForWidth(int width) override
    {
        const auto editorWidth = width - tokens::space::pageMinMargin * 2;
        auto total = tokens::space::xl + titleHeight() + tokens::space::xl;

        for (const auto& row : rows_)
            total += captionHeight() + editorHeight(*row.editor, editorWidth) + tokens::space::xl;

        return total;
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics,
                     getTitle(),
                     getLocalBounds()
                         .reduced(tokens::space::pageMinMargin, 0)
                         .withTrimmedTop(tokens::space::xl)
                         .withHeight(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle);

        for (const auto& row : rows_)
            ui::drawText(graphics, row.caption,
                         row.editor->getBounds().withY(row.editor->getY() - captionHeight()).withHeight(tokens::type::detail.lineHeight),
                         tokens::type::detail);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl + titleHeight());

        for (auto& row : rows_)
        {
            area.removeFromTop(captionHeight());
            row.editor->setBounds(area.removeFromTop(editorHeight(*row.editor, area.getWidth())));
            area.removeFromTop(tokens::space::xl);
        }
    }

private:
    struct Row
    {
        juce::String caption;
        std::unique_ptr<juce::Component> editor;
    };

    std::vector<Row> rows_;
};
} // namespace

std::unique_ptr<GallerySection> makeModulationSection()
{
    return std::make_unique<ModulationSection>();
}
} // namespace solstice::gallery
