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
    : analyzer_(std::make_unique<Analyzer>())
{
    setTitle("Synth");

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

    const auto panel = [](auto& composite)
    {
        return std::make_unique<ScrollPanel>(composite, [&composite](int width) { return composite.heightForWidth(width); });
    };

    // Sources 1 to 3 are in the left stack and 4 to 6 in the right stack, as in the SYNTH mock.
    stacks_[0].setTitle("Sources 1-3");
    stacks_[1].setTitle("Sources 4-6");
    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        sourcePanels_[index] = panel(*sources_[index]);
        stacks_[index < 3 ? 0 : 1].addAndMakeVisible(*sourcePanels_[index]);
    }
    for (auto& stack : stacks_)
        addAndMakeVisible(stack);

    center_.setTitle("Center");
    slotsPanel_ = panel(slots_);
    center_.addAndMakeVisible(*analyzer_);
    center_.addAndMakeVisible(*slotsPanel_);
    addAndMakeVisible(center_);

    for (std::size_t index = 0; index < filters_.size(); ++index)
    {
        filterPanels_[index] = panel(*filters_[index]);
        addAndMakeVisible(*filterPanels_[index]);
    }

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
}

void SynthPage::relayout()
{
    resized();
}

void SynthPage::resized()
{
    // The page is the top panel. Its origin is the top-left corner of the top panel on the canvas.
    const auto origin = canvasRectangle(tokens::canvas::topPanel).getPosition();
    const auto place = [origin](juce::Component& component, tokens::canvas::Bounds bounds)
    {
        component.setBounds(canvasRectangle(bounds) - origin);
    };

    place(stacks_[0], tokens::canvas::leftSources);
    place(stacks_[1], tokens::canvas::rightSources);
    for (std::size_t index = 0; index < sourcePanels_.size(); ++index)
    {
        const auto row = static_cast<int>(index % 3);
        sourcePanels_[index]->setBounds(0, row * (tokens::canvas::sourceRowHeight + tokens::editor::sourceRowGap),
                                        tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);
        sourcePanels_[index]->relayout();
    }

    // The analyzer takes the upper half of the center. The slot list of the selected source takes the lower half.
    place(center_, tokens::canvas::synthCenter);
    auto center = center_.getLocalBounds();
    analyzer_->setBounds(center.removeFromTop(center.getHeight() / 2));
    slotsPanel_->setBounds(center);
    slotsPanel_->relayout();

    place(*filterPanels_[0], tokens::canvas::filter1);
    place(*filterPanels_[1], tokens::canvas::filter2);
    for (auto& filter : filterPanels_)
        filter->relayout();
}
} // namespace solstice::ui