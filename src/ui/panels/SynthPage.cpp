#include "panels/SynthPage.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
enum class Wave
{
    Sine,
    Saw,
    Noise,
    Digital,
    Harmonic,
    Formant
};

// Fixture waves for the previews. They are drawn shapes, not audio. A fixed seed keeps the noise the same in each render.
std::vector<GraphPoint> wave(Wave shape, double cycles)
{
    constexpr int samples { 96 };
    juce::Random random { 7 };
    std::vector<GraphPoint> points;

    for (int index = 0; index < samples; ++index)
    {
        const auto x = static_cast<double>(index) / (samples - 1);
        const auto phase = x * cycles;
        const auto angle = phase * juce::MathConstants<double>::twoPi;
        auto value = 0.0;

        switch (shape)
        {
            case Wave::Sine:
                value = std::sin(angle);
                break;
            case Wave::Saw:
                value = 2.0 * (phase - std::floor(phase)) - 1.0;
                break;
            case Wave::Noise:
                value = random.nextDouble() * 2.0 - 1.0;
                break;
            case Wave::Digital:
                value = 0.6 * std::sin(angle) + 0.3 * std::sin(angle * 3.0) + 0.25 * std::sin(angle * 7.0);
                break;
            case Wave::Harmonic:
                value = 0.5 * std::sin(angle) + 0.35 * std::sin(angle * 2.0) + 0.2 * std::sin(angle * 5.0);
                break;
            case Wave::Formant:
                value = std::sin(angle) * std::sin(angle * 4.0);
                break;
        }

        points.push_back({ x, 0.5 + 0.42 * juce::jlimit(-1.0, 1.0, value) });
    }

    return points;
}
} // namespace

SynthStructure synthStructureFixture()
{
    SynthStructure structure;
    // Sources 1 to 3 and 4 to 6 show the same shapes, as the SYNTH mock does.
    for (const auto shape : { Wave::Digital, Wave::Saw, Wave::Noise, Wave::Digital, Wave::Saw, Wave::Noise })
        structure.sourcePreviews.push_back(wave(shape, shape == Wave::Saw ? 4.0 : 2.0));

    structure.wavetableSlots = { { "Basic Saw", wave(Wave::Saw, 2.0) },   { "Digital", wave(Wave::Digital, 1.0) },
                                 { "Harmonic", wave(Wave::Harmonic, 1.0) }, { "Noise", wave(Wave::Noise, 1.0) },
                                 { "Formant", wave(Wave::Formant, 1.0) },   { "User", wave(Wave::Sine, 1.0) } };
    structure.macroDescriptions = { { "Macro 1", "Filter Motion" },
                                    { "Macro 2", "Harmonic Brightness" },
                                    { "Macro 3", "Spatial Width" } };
    structure.macroPad.id = "Macros XY";
    structure.macroPad.label = "Macro X/Y pad";
    structure.macroPad.xLabel = "X";
    structure.macroPad.yLabel = "Y";
    structure.modulation = modulationFixture();
    structure.keytracking = { { "Keytracking Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } },
                              { "Keytracking Curve 2", "Curve 2", { { 0.0, 0.5 }, { 0.5, 0.5 }, { 1.0, 0.9 } } },
                              { "Keytracking Curve 3", "Curve 3", { { 0.0, 1.0 }, { 0.4, 0.6 }, { 1.0, 0.2 } } },
                              { "Keytracking Curve 4", "Curve 4", { { 0.0, 0.2 }, { 0.3, 0.3 }, { 0.7, 0.75 }, { 1.0, 0.8 } } } };
    return structure;
}

// The analyzer is a static display well in Phase 2. Issue #5 connects the VST3 host, which gives it audio.
class SynthPage::Analyzer final : public SectionTile
{
public:
    Analyzer() : SectionTile("Analyzer") {}

    void paint(juce::Graphics& graphics) override
    {
        SectionTile::paint(graphics);
        const auto well = contentBounds();
        drawPreviewWell(graphics, well.toFloat(), {}, true);
        drawText(graphics, "No audio", well.withTrimmedTop(well.getHeight() / 2 + tokens::space::sm), tokens::type::caption,
                 juce::Justification::centredTop);
    }
};

SynthPage::SynthPage()
    : EditorPage("Synth"),
      analyzer_(std::make_unique<Analyzer>())
{
    for (int index = 0; index < static_cast<int>(sources_.size()); ++index)
    {
        sources_[static_cast<std::size_t>(index)] = std::make_unique<SourceCard>(index + 1);
        sources_[static_cast<std::size_t>(index)]->setActionCallback([this, index](const SourceCardAction& action)
        {
            if (const auto* event = std::get_if<ControlEvent>(&action))
                send(*event);
            else if (const auto* advanced = std::get_if<AdvancedEvent>(&action))
            {
                sourceAdvanced_[static_cast<std::size_t>(index)] = advanced->open;
                updateComposites();
                relayout();
            }
            else
                selectSource(index);
        });
    }

    for (int index = 0; index < static_cast<int>(filters_.size()); ++index)
    {
        filters_[static_cast<std::size_t>(index)] = std::make_unique<FilterCard>(index + 1);
        filters_[static_cast<std::size_t>(index)]->setActionCallback([this, index](const FilterCardAction& action)
        {
            if (const auto* event = std::get_if<ControlEvent>(&action))
                send(*event);
            else if (const auto* advanced = std::get_if<AdvancedEvent>(&action))
            {
                filterAdvanced_[static_cast<std::size_t>(index)] = advanced->open;
                updateComposites();
                relayout();
            }
        });
    }

    // The wavetable slot selection is presentation state, so it does not mark the preset as changed.
    slots_.setActionCallback([this](const SlotEvent& event)
    {
        selectedSlots_[static_cast<std::size_t>(selectedSource_)] = event.slot;
        updateComposites();
    });

    macros_.setActionCallback([this](const MacroPadAction& action)
    {
        if (const auto* event = std::get_if<ControlEvent>(&action))
            send(*event);
        else if (const auto* live = std::get_if<MacroAction>(&action))
        {
            if (macroCallback_ && model_.enabled)
                macroCallback_(*live);
        }
        else if (const auto* advanced = std::get_if<AdvancedEvent>(&action))
        {
            macroAdvanced_ = advanced->open;
            updateComposites();
            relayout();
        }
    });

    // The instance editors keep their own advanced state. The page only measures them again.
    const auto editorCallback = [this](const EditorAction& action)
    {
        if (const auto* event = std::get_if<ControlEvent>(&action))
            send(*event);
        else if (const auto* node = std::get_if<NodeEvent>(&action))
            send(*node);
        else if (std::holds_alternative<AdvancedEvent>(action))
            relayout();
    };
    math_.setActionCallback(editorCallback);
    envelopes_.setActionCallback(editorCallback);
    lfos_.setActionCallback(editorCallback);
    modulation_.setActionCallback(editorCallback);

    // A piano gesture is performance input, not an edit, so it has its own callback.
    keytracking_.setActionCallback([this](const PianoKeytrackingAction& action)
    {
        if (const auto* node = std::get_if<NodeEvent>(&action))
            send(*node);
        else if (const auto* gesture = std::get_if<PianoGestureAction>(&action))
        {
            if (pianoCallback_)
                pianoCallback_(*gesture);
        }
    });

    for (auto& source : sources_)
        content().addAndMakeVisible(*source);
    content().addAndMakeVisible(*analyzer_);
    content().addAndMakeVisible(slots_);
    for (auto& filter : filters_)
        content().addAndMakeVisible(*filter);
    for (juce::Component* component : std::initializer_list<juce::Component*> {
             &macros_, &math_, &modulation_, &envelopes_, &lfos_, &keytracking_ })
        content().addAndMakeVisible(*component);

    model_.structure = synthStructureFixture();
    updateComposites();
}

SynthPage::~SynthPage() = default;

void SynthPage::setModel(SynthPageModel model)
{
    model_ = std::move(model);
    updateComposites();
    relayout();
}

void SynthPage::setActionCallback(SynthPageCallback callback)
{
    callback_ = std::move(callback);
}

void SynthPage::setPianoCallback(PianoGestureCallback callback)
{
    pianoCallback_ = std::move(callback);
}

void SynthPage::setMacroCallback(MacroActionCallback callback)
{
    macroCallback_ = std::move(callback);
}

void SynthPage::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    keytracking_.setFeedback(std::move(feedback));
}

void SynthPage::setLiveMacros(const LiveMacros& live)
{
    model_.liveMacros = live;
    macros_.setLive(live);
}

void SynthPage::parentHierarchyChanged()
{
    EditorPage::parentHierarchyChanged();

    // AppShell removes a page when the user leaves it. Notes that the user holds must not stay on.
    if (getParentComponent() == nullptr)
        keytracking_.keyboard().releaseGestures();
}

void SynthPage::send(const SynthPageAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void SynthPage::selectSource(int index)
{
    selectedSource_ = juce::jlimit(0, static_cast<int>(sources_.size()) - 1, index);
    updateComposites();
}

void SynthPage::updateComposites()
{
    const auto& structure = model_.structure;

    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        SourceCardModel card;
        card.values = model_.values;
        if (index < structure.sourcePreviews.size())
            card.preview = structure.sourcePreviews[index];
        card.selected = static_cast<int>(index) == selectedSource_;
        card.enabled = model_.enabled;
        card.advancedOpen = sourceAdvanced_[index];
        sources_[index]->setModel(std::move(card));
    }

    // One slot list shows the slots of the selected source, so a source selection changes the list ID.
    const auto source = juce::String(selectedSource_ + 1);
    WavetableSlotsModel slots;
    slots.id = "Source " + source + " Wavetable Slots";
    slots.label = "Source " + source + " wavetable slots";
    slots.slots = structure.wavetableSlots;
    slots.selectedSlot = selectedSlots_[static_cast<std::size_t>(selectedSource_)];
    slots.enabled = model_.enabled;
    slots_.setModel(std::move(slots));

    for (std::size_t index = 0; index < filters_.size(); ++index)
    {
        FilterCardModel card;
        card.values = model_.values;
        card.enabled = model_.enabled;
        card.advancedOpen = filterAdvanced_[index];
        filters_[index]->setModel(std::move(card));
    }

    MacroPadModel macros;
    macros.values = model_.values;
    macros.descriptions = structure.macroDescriptions;
    macros.pad = structure.macroPad;
    macros.live = model_.liveMacros;
    macros.enabled = model_.enabled;
    macros.advancedOpen = macroAdvanced_;
    macros_.setModel(std::move(macros));

    const PanelModel panel { model_.values, model_.enabled };
    math_.setModel(panel);
    envelopes_.setModel(panel);
    lfos_.setModel(panel);

    auto modulation = structure.modulation;
    modulation.enabled = model_.enabled;
    modulation.readOnly = modulation.readOnly || !structure.structureEditable;
    modulation_.setModel(std::move(modulation));

    PianoKeytrackingModel keytracking;
    keytracking.curves = structure.keytracking;
    keytracking.keyboard.id = "Keytracking Piano";
    keytracking.keyboard.label = "Keytracking piano";
    keytracking.enabled = model_.enabled;
    keytracking.readOnly = !structure.structureEditable;
    keytracking.modified = structure.keytrackingModified;
    keytracking_.setModel(std::move(keytracking));
}

int SynthPage::layoutContent(juce::Rectangle<int> area, bool apply)
{
    const auto gutter = tokens::space::gutter;
    const auto narrow = isNarrow(area.getWidth() + gutter * 2);
    auto y = area.getY();

    const auto place = [apply](juce::Component& component, int x, int top, int width, int height)
    {
        if (apply)
            component.setBounds(x, top, width, height);
    };

    if (narrow)
    {
        // One column: the analyzer and the slot list first, then each source card.
        place(*analyzer_, area.getX(), y, area.getWidth(), tokens::size::analyzerHeight);
        y += tokens::size::analyzerHeight + gutter;
        const auto slotsHeight = slots_.heightForWidth(area.getWidth());
        place(slots_, area.getX(), y, area.getWidth(), slotsHeight);
        y += slotsHeight + gutter;

        for (auto& source : sources_)
        {
            const auto height = source->heightForWidth(area.getWidth());
            place(*source, area.getX(), y, area.getWidth(), height);
            y += height + gutter;
        }
    }
    else
    {
        // A source card has 42 controls. A third of the page is too narrow for it, so the cards use two columns.
        // The analyzer and the slot list of the selected source take the row above the cards.
        const auto half = (area.getWidth() - gutter) / 2;
        const auto rightX = area.getRight() - half;
        const auto slotsWidth = (area.getWidth() - gutter) / 3;
        const auto analyzerWidth = area.getWidth() - gutter - slotsWidth;
        const auto slotsHeight = slots_.heightForWidth(slotsWidth);
        const auto topHeight = juce::jmax(tokens::size::analyzerHeight, slotsHeight);
        place(*analyzer_, area.getX(), y, analyzerWidth, topHeight);
        place(slots_, area.getRight() - slotsWidth, y, slotsWidth, topHeight);
        y += topHeight + gutter;

        // Sources 1 to 3 are at the left and 4 to 6 at the right, as in the SYNTH mock.
        // Each row takes the height of its taller card, so the left and right cards align.
        for (std::size_t row = 0; row < 3; ++row)
        {
            auto& left = *sources_[row];
            auto& right = *sources_[row + 3];
            const auto height = juce::jmax(left.heightForWidth(half), right.heightForWidth(half));
            place(left, area.getX(), y, half, height);
            place(right, rightX, y, half, height);
            y += height + gutter;
        }
    }

    const auto item = [](auto& component, float weight = 1.0f)
    {
        return PageItem { &component, weight, [&component](int width) { return component.heightForWidth(width); } };
    };

    const std::vector<std::vector<PageItem>> rows {
        { item(*filters_[0]), item(*filters_[1]) },
        { item(macros_), item(math_) },
        { item(modulation_) },
        { item(envelopes_), item(lfos_) },
        { item(keytracking_) },
    };

    for (const auto& row : rows)
        y += layoutPageRow(row, area.withY(y), narrow, apply) + gutter;

    return y - gutter - area.getY();
}
} // namespace solstice::ui
