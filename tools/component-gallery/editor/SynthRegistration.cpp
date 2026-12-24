#include "editor/GalleryRegistration.h"
#include "editor/SynthFixture.h"

#include <cmath>

namespace solstice::gallery::editor
{
const std::vector<SynthFixture>& synthFixtures()
{
    static const std::vector<SynthFixture> fixtures { { "page-synth", SynthState::ExpandedWavetable },
                                                      { "page-synth-noise", SynthState::ExpandedNoise },
                                                      { "page-synth-sampler", SynthState::ExpandedSampler },
                                                      { "page-synth-granular", SynthState::ExpandedGranular },
                                                      { "page-synth-analyzer", SynthState::Analyzer } };
    return fixtures;
}

ui::AnalyzerSnapshot analyzerFixture()
{
    constexpr int samples { 240 };
    ui::AnalyzerSnapshot snapshot;
    juce::Random random { 11 };
    for (int index = 0; index < samples; ++index)
    {
        const auto x = static_cast<double>(index) / (samples - 1);
        const auto angle = x * juce::MathConstants<double>::twoPi;
        const auto value = 0.45 * std::sin(angle * 9.0) + 0.25 * std::sin(angle * 23.0) + 0.2 * (random.nextDouble() * 2.0 - 1.0);
        snapshot.waveform.push_back({ x, 0.5 + 0.45 * juce::jlimit(-1.0, 1.0, value) });

        // A peak near 200 Hz that falls to the high end, with small ripples.
        const auto peak = std::exp(-std::pow((x - 0.33) / 0.12, 2.0));
        const auto slope = juce::jmax(0.0, 1.0 - x) * 0.55;
        const auto ripple = 0.04 * std::sin(x * 90.0);
        snapshot.spectrum.push_back({ x, juce::jlimit(0.0, 1.0, 0.1 + 0.3 * peak + slope * 0.6 + ripple) });
    }
    return snapshot;
}

void applySynthFixture(ui::SynthPage& page, SynthState state)
{
    ui::SynthPageModel model;
    model.structure = ui::synthStructureFixture();
    model.analyzer = analyzerFixture();

    std::optional<int> selected;
    switch (state)
    {
        case SynthState::ExpandedWavetable: selected = 0; break;
        case SynthState::ExpandedNoise: selected = 5; break;
        case SynthState::ExpandedSampler: selected = 3; break;
        case SynthState::ExpandedGranular: selected = 2; break;
        case SynthState::Analyzer: break;
    }

    // Source 1 plays. An expanded source is on too, as in mocks 13 and 59.
    for (int source = 1; source <= 6; ++source)
        model.values["Source " + juce::String(source) + " Enabled"] = source == 1 || selected == source - 1 ? 1.0 : 0.0;
    model.values["Filter 1 Enabled"] = 1.0;

    page.setModel(std::move(model));
    page.setSelectedSource(selected);
}

// The SYNTH states are full canvas pages. The editor snapshot test renders them with synthFixtures, so this slice adds
// no gallery section of its own. The source section shows the rows, the strips, and the expanded panels.
void addSynthSections(std::vector<SectionEntry>&)
{
}
} // namespace solstice::gallery::editor
