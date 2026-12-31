#include "panels/SynthPage.h"

#include "components/TabButton.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

namespace solstice::ui
{
namespace
{
// The instrument list of a Sampler or Granular row. Only a structural owner can store an instrument choice, so without
// structural edits the list stays empty and the row shows the stored instrument name.
struct InstrumentList
{
    juce::StringArray names;
    std::vector<bool> available;
    std::vector<ContentItem> items;
};

// The browser rows of the instruments or the wavetables, in list order. A row with no name takes the slot name.
ContentItem browserItem(ContentItem item, const juce::String& name)
{
    if (item.name.isEmpty())
        item.name = name;
    return item;
}

std::vector<ContentItem> wavetableItems(const SynthStructure& structure)
{
    std::vector<ContentItem> items;
    for (const auto& slot : structure.wavetableSlots)
        items.push_back(browserItem(slot.item, slot.name));
    return items;
}

InstrumentList instrumentContents(const SynthStructure& structure)
{
    InstrumentList list;
    if (!structure.structuralEdits)
        return list;
    for (const auto& slot : structure.instrumentSlots)
    {
        list.names.add(slot.name);
        list.available.push_back(slot.available);
        list.items.push_back(browserItem(slot.item, slot.name));
    }
    return list;
}

// A read-only page lists no instruments, so the row gets the state of the stored instrument on its own.
bool storedInstrumentAvailable(const SynthStructure& structure, std::size_t source)
{
    const auto stored = source < structure.sourceInstrument.size() ? structure.sourceInstrument[source] : -1;
    return stored < 0 || stored >= static_cast<int>(structure.instrumentSlots.size())
        || structure.instrumentSlots[static_cast<std::size_t>(stored)].available;
}

enum class Wave
{
    Sine,
    Saw,
    Noise,
    Digital,
    Harmonic,
    Formant,
    Pluck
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
            case Wave::Pluck:
                value = std::exp(-4.0 * x) * std::sin(angle);
                break;
        }

        points.push_back({ x, 0.5 + 0.42 * juce::jlimit(-1.0, 1.0, value) });
    }

    return points;
}

// The axes of the spectrum graph: -72 dB to 0 dB and 20 Hz to 20 kHz on a log axis.
constexpr double spectrumFloorDecibels { -72.0 };
constexpr double spectrumLowHertz { 20.0 };
constexpr double spectrumHighHertz { 20000.0 };

double spectrumX(double hertz)
{
    return std::log10(hertz / spectrumLowHertz) / std::log10(spectrumHighHertz / spectrumLowHertz);
}
} // namespace

SynthStructure synthStructureFixture()
{
    SynthStructure structure;
    // The SYNTH mock: two Wavetable sources, a Granular source, two Sampler sources, and a Noise source.
    for (const auto& [shape, cycles] : std::initializer_list<std::pair<Wave, double>> {
             { Wave::Digital, 2.0 }, { Wave::Harmonic, 4.0 }, { Wave::Noise, 1.0 },
             { Wave::Pluck, 12.0 }, { Wave::Saw, 6.0 }, { Wave::Noise, 1.0 } })
        structure.sourcePreviews.push_back(wave(shape, cycles));

    structure.wavetableSlots = { { "Basic Saw", wave(Wave::Saw, 2.0) },
                                 { "Digital", wave(Wave::Digital, 2.0) },
                                 { "Formant", wave(Wave::Formant, 2.0) },
                                 { "Harmonic Back and Forth", wave(Wave::Harmonic, 4.0) },
                                 { "Noise", wave(Wave::Noise, 1.0) },
                                 { "User", wave(Wave::Sine, 2.0) } };
    structure.sourceContent = { "Digital", "Harmonic Back and Forth", "Granular - Textures", "Nylon Guitar",
                                "OBXa - Big Unison Stack", "" };
    // The names that the Equator2 Init MPE preset stores.
    structure.macroDescriptions = { { "Macro 1", "Macro 1" },
                                    { "Macro 2", "Macro 2" },
                                    { "Macro 3", "Macro 3" },
                                    { "Macro 4", "Macro X" },
                                    { "Macro 5", "Macro Y" } };
    structure.macroPad.id = "Macros XY";
    structure.macroPad.label = "Macro X/Y pad";
    structure.macroPad.xLabel = "X";
    structure.macroPad.yLabel = "Y";
    structure.modulation = modulationFixture();
    structure.keytracking = { { "Keytracking Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } }, 0 },
                              { "Keytracking Curve 2", "Curve 2", { { 0.0, 0.5 }, { 0.5, 0.5 }, { 1.0, 0.9 } }, 1 },
                              { "Keytracking Curve 3", "Curve 3", { { 0.0, 1.0 }, { 0.4, 0.6 }, { 1.0, 0.2 } }, 2 },
                              { "Keytracking Curve 4", "Curve 4",
                                { { 0.0, 0.2 }, { 0.3, 0.3 }, { 0.7, 0.75 }, { 1.0, 0.8 } }, 3 } };
    // The triangle that a new Equator2 preset stores for each Multi-mod.
    structure.multiModShapes = { std::vector<GraphPoint> { { 0.0, 0.0 }, { 0.5, 1.0 }, { 1.0, 0.0 } },
                                 std::vector<GraphPoint> { { 0.0, 0.0 }, { 0.5, 1.0 }, { 1.0, 0.0 } } };
    return structure;
}

// The analyzer: the WAVEFORM and SPECTRUM ANALYZER tabs over one graph well, as in Equator2. The tab choice is view
// state of the page.
class SynthPage::Analyzer final : public juce::Component
{
public:
    Analyzer()
    {
        setTitle("Analyzer");
        setInterceptsMouseClicks(false, true);
        for (auto* graph : { &waveform_, &spectrum_ })
        {
            graph->setWantsKeyboardFocus(false);
            graph->setInterceptsMouseClicks(false, false);
            addChildComponent(*graph);
        }
        // The analyzer shows when no source is selected, so its graphs and tabs give the SYNTH page topic.
        for (auto* help : { &waveformHelp_, &spectrumHelp_ })
        {
            addAndMakeVisible(*help);
            help->setHelp(catalogHelp(juce::String("page.synth")));
        }
        for (std::size_t index = 0; index < tabs_.size(); ++index)
        {
            auto& tab = tabs_[index];
            addAndMakeVisible(tab);
            attachHelp(tab, catalogHelp(juce::String("page.synth")));
            tab.setEventCallback([this, index](const ItemEvent&) { setView(static_cast<int>(index)); });
        }
        setSnapshot({}, true);
        setView(0);
    }

    CurveGraph& graph(int index) noexcept { return index == 0 ? waveform_ : spectrum_; }
    HelpZone& help(int index) noexcept { return index == 0 ? waveformHelp_ : spectrumHelp_; }
    TabButton& tab(int index) noexcept { return tabs_[static_cast<std::size_t>(index)]; }
    int view() const noexcept { return view_; }

    // 0 shows the WAVEFORM graph and 1 the SPECTRUM ANALYZER graph. Both graphs keep their traces.
    void setView(int view)
    {
        view_ = juce::jlimit(0, 1, view);
        waveform_.setVisible(view_ == 0);
        spectrum_.setVisible(view_ == 1);
        updateTabs();
        repaint();
    }

    void setSnapshot(const AnalyzerSnapshot& snapshot, bool enabled)
    {
        const auto model = [enabled](const char* id, const char* label, const std::vector<GraphPoint>& trace, bool fill)
        {
            CurveModel shown;
            shown.id = id;
            shown.label = label;
            shown.trace = trace;
            shown.traceColour = tokens::colour::signalTrace;
            shown.fillUnderTrace = fill;
            shown.readOnly = true;
            shown.enabled = enabled;
            return shown;
        };
        if (waveform_.model().id.isEmpty() || waveform_.model().enabled != enabled)
        {
            enabled_ = enabled;
            updateTabs();
            waveform_.setModel(model("Analyzer Waveform", "Waveform", snapshot.waveform, false));
            auto spectrum = model("Analyzer Spectrum", "Spectrum", snapshot.spectrum, true);
            for (const auto decibels : { 0, -24, -48, -72 })
                spectrum.yLabels.push_back({ 1.0 - decibels / spectrumFloorDecibels, juce::String(decibels) });
            for (const auto& [hertz, text] : { std::pair { 100.0, "100 Hz" }, { 1000.0, "1 kHz" }, { 10000.0, "10 kHz" } })
                spectrum.xLabels.push_back({ spectrumX(hertz), text });
            spectrum_.setModel(std::move(spectrum));
        }
        else
        {
            waveform_.setTrace(snapshot.waveform);
            spectrum_.setTrace(snapshot.spectrum);
        }
        repaint();
    }

    void resized() override
    {
        const auto origin = canvasRectangle(tokens::canvas::synthCenter).getPosition();
        auto strip = canvasRectangle(tokens::canvas::analyzerTabs) - origin;
        const auto half = strip.getWidth() / 2;
        tabs_[0].setBounds(strip.removeFromLeft(half));
        tabs_[1].setBounds(strip);
        for (auto* graph : { &waveform_, &spectrum_ })
            graph->setBounds(canvasRectangle(tokens::canvas::analyzerGraph) - origin);
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(colour(tokens::colour::window));
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        const auto& shown = view_ == 0 ? waveform_ : spectrum_;
        if (shown.model().trace.empty())
            drawText(graphics, "No output", shown.getBounds(), tokens::type::caption, colour(tokens::colour::secondaryInk),
                     juce::Justification::centred);
    }

private:
    void updateTabs()
    {
        const std::array<const char*, 2> ids { "Analyzer Waveform Tab", "Analyzer Spectrum Tab" };
        const std::array<const char*, 2> labels { "WAVEFORM", "SPECTRUM ANALYZER" };
        for (std::size_t index = 0; index < tabs_.size(); ++index)
        {
            TabModel model;
            model.id = ids[index];
            model.label = labels[index];
            model.selected = static_cast<int>(index) == view_;
            model.enabled = enabled_;
            model.compact = true;
            tabs_[index].setModel(std::move(model));
        }
    }

    CurveGraph waveform_;
    CurveGraph spectrum_;
    HelpZone waveformHelp_ { waveform_ };
    HelpZone spectrumHelp_ { spectrum_ };
    std::array<TabButton, 2> tabs_;
    int view_ { 0 };
    bool enabled_ { true };
};

SynthPage::SynthPage()
    : analyzer_(std::make_unique<Analyzer>())
{
    setTitle("Synth");

    for (int index = 0; index < static_cast<int>(sources_.size()); ++index)
    {
        auto& row = sources_[static_cast<std::size_t>(index)];
        row = std::make_unique<SourceCard>(index + 1);
        row->setActionCallback([this, index](const SourceCardAction& action)
        {
            if (const auto* event = std::get_if<ControlEvent>(&action))
                send(*event);
            else if (const auto* select = std::get_if<SelectSource>(&action))
                sendPanel(*select);
            else if (const auto* content = std::get_if<ContentEvent>(&action))
                chooseContent(index, content->content);
            else if (browserCallback_ && model_.enabled)
                std::visit([this](const auto& request)
                           {
                               using Request = std::decay_t<decltype(request)>;
                               if constexpr (std::is_same_v<Request, ContentRefresh> || std::is_same_v<Request, ContentImport>
                                             || std::is_same_v<Request, ContentReveal>)
                                   browserCallback_(request);
                           },
                           action);
        });

        auto& panel = panels_[static_cast<std::size_t>(index)];
        panel = std::make_unique<SourcePanel>(index + 1);
        panel->setActionCallback([this](const ControlEvent& event) { send(event); });
    }

    for (int index = 0; index < static_cast<int>(filters_.size()); ++index)
    {
        auto& strip = filters_[static_cast<std::size_t>(index)];
        strip = std::make_unique<FilterCard>(FilterCard::Style::Shared, index + 1);
        strip->setActionCallback([this](const ControlEvent& event) { send(event); });
    }

    // Sources 1 to 3 are in the left stack and 4 to 6 in the right stack, as in the SYNTH mock.
    stacks_[0].setTitle("Sources 1-3");
    stacks_[1].setTitle("Sources 4-6");
    for (std::size_t index = 0; index < sources_.size(); ++index)
        stacks_[index < 3 ? 0 : 1].addAndMakeVisible(*sources_[index]);
    for (auto& stack : stacks_)
        addAndMakeVisible(stack);

    center_.setTitle("Center");
    center_.addChildComponent(*analyzer_);
    for (auto& panel : panels_)
        center_.addChildComponent(*panel);
    addAndMakeVisible(center_);

    for (auto& strip : filters_)
        addAndMakeVisible(*strip);

    model_.structure = synthStructureFixture();
    updateComposites();
}

SynthPage::~SynthPage() = default;

juce::Component& SynthPage::analyzer() noexcept
{
    return *analyzer_;
}

CurveGraph& SynthPage::analyzerGraph(int index) noexcept
{
    return analyzer_->graph(index);
}

HelpZone& SynthPage::analyzerHelp(int index) noexcept
{
    return analyzer_->help(index);
}

TabButton& SynthPage::analyzerTab(int index) noexcept
{
    return analyzer_->tab(index);
}

int SynthPage::analyzerView() const noexcept
{
    return analyzer_->view();
}

void SynthPage::setModel(SynthPageModel model)
{
    model_ = std::move(model);
    updateComposites();
}

void SynthPage::setActionCallback(SynthPageCallback callback)
{
    callback_ = std::move(callback);
}

void SynthPage::setPanelCallback(EditorPanelCallback callback)
{
    panelCallback_ = std::move(callback);
}

void SynthPage::setContentCallback(std::function<void(const ContentEvent&)> callback)
{
    contentCallback_ = std::move(callback);
}

void SynthPage::setContentBrowserCallback(std::function<void(const ContentBrowserAction&)> callback)
{
    browserCallback_ = std::move(callback);
}

void SynthPage::setSelectedSource(std::optional<int> source)
{
    if (source && (*source < 0 || *source >= static_cast<int>(sources_.size())))
        source.reset();
    if (source)
        lastSource_ = *source;
    if (source == selected_)
        return;

    selected_ = source;
    updateComposites();
}

void SynthPage::setLiveOutput(AnalyzerSnapshot live)
{
    if (live == live_)
        return;

    live_ = std::move(live);
    if (!selected_)
        analyzer_->setSnapshot(shownAnalyzer(), model_.enabled);
}

void SynthPage::setLiveSources(std::array<std::vector<GraphPoint>, 6> traces)
{
    if (traces == sourceTraces_)
        return;

    sourceTraces_ = std::move(traces);
    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        sources_[index]->setLiveTrace(liveTrace(index));
        panels_[index]->setLiveTrace(liveTrace(index));
    }
}

bool SynthPage::playing() const noexcept
{
    return model_.enabled && !live_.waveform.empty();
}

const AnalyzerSnapshot& SynthPage::shownAnalyzer() const noexcept
{
    return playing() ? live_ : model_.analyzer;
}

const std::vector<GraphPoint>& SynthPage::liveTrace(std::size_t source) const noexcept
{
    static const std::vector<GraphPoint> idle;
    return model_.enabled ? sourceTraces_[source] : idle;
}

int SynthPage::contentIndex(int source) const
{
    if (source < 0 || source >= static_cast<int>(sources_.size()))
        return -1;
    const auto kind = sourceKind(model_.values, source + 1);
    if (playsInstrument(kind))
    {
        // A Sampler or Granular source shows its stored instrument. The page keeps no local instrument choice.
        const auto& stored = model_.structure.sourceInstrument;
        const auto index = static_cast<std::size_t>(source) < stored.size() ? stored[static_cast<std::size_t>(source)] : -1;
        return index >= 0 && index < static_cast<int>(model_.structure.instrumentSlots.size()) ? index : -1;
    }
    if (kind != SourceKind::Wavetable)
        return -1;

    const auto& slots = model_.structure.wavetableSlots;
    if (slots.empty())
        return -1;
    if (const auto chosen = chosenContent_[static_cast<std::size_t>(source)])
        return juce::jlimit(0, static_cast<int>(slots.size()) - 1, *chosen);

    // The structure can name the stored wavetable by its index. Else a Wavetable source starts at the wavetable with
    // its stored name. An unknown or empty name shows the first one.
    const auto& stored = model_.structure.sourceWavetable;
    if (static_cast<std::size_t>(source) < stored.size())
        if (const auto index = stored[static_cast<std::size_t>(source)]; index >= 0 && index < static_cast<int>(slots.size()))
            return index;
    const auto& names = model_.structure.sourceContent;
    if (static_cast<std::size_t>(source) < names.size())
        for (std::size_t index = 0; index < slots.size(); ++index)
            if (slots[index].name == names[static_cast<std::size_t>(source)])
                return static_cast<int>(index);
    return 0;
}

void SynthPage::send(const SynthPageAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void SynthPage::sendPanel(const EditorPanelAction& action)
{
    if (!model_.enabled)
        return;

    if (panelCallback_)
    {
        panelCallback_(action);
        return;
    }

    // Without an owner of the shared state, the page applies the same rules to its own selection.
    EditorPanelState state;
    state.source = selected_;
    state.lastSource = lastSource_;
    const auto result = applyPanelAction(state, action);
    if (result.stateChanged)
    {
        lastSource_ = state.lastSource;
        setSelectedSource(state.source);
    }
    if (const auto* edit = std::get_if<SynthPageAction>(&result.request))
        send(*edit);
}

void SynthPage::chooseContent(int source, int content)
{
    if (source < 0 || source >= static_cast<int>(sources_.size()))
        return;

    // A structural owner stores the choice in the preset and sends a new model. The page keeps no local choice.
    const auto instrument = playsInstrument(sourceKind(model_.values, source + 1));
    if (model_.structure.structuralEdits && contentCallback_)
    {
        if (model_.enabled)
            contentCallback_(ContentEvent { source, content, instrument ? ContentKind::Instrument : ContentKind::Wavetable });
        return;
    }
    // Only the preset can change an instrument, so the page keeps no local instrument choice.
    if (instrument)
        return;
    chosenContent_[static_cast<std::size_t>(source)] = content;
    updateComposites();
}

void SynthPage::updateComposites()
{
    const auto& structure = model_.structure;
    juce::StringArray contents;
    for (const auto& slot : structure.wavetableSlots)
        contents.add(slot.name);
    const auto instruments = instrumentContents(structure);
    const auto wavetables = wavetableItems(structure);

    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        const auto source = static_cast<int>(index);
        const auto instrument = playsInstrument(sourceKind(model_.values, source + 1));
        SourceCardModel card;
        card.values = model_.values;
        card.enabled = model_.enabled;
        card.selected = selected_ == source;
        card.typeEditable = structure.structuralEdits;
        card.glide = index < structure.sourceGlide.size() && structure.sourceGlide[index];
        card.glideEditable = structure.structuralEdits;
        card.contents = instrument ? instruments.names : contents;
        card.contentItems = instrument ? instruments.items : wavetables;
        card.userFolder = instrument ? structure.userInstrumentFolder : structure.userWavetableFolder;
        if (instrument)
        {
            card.contentAvailable = instruments.available;
            card.storedContentAvailable = storedInstrumentAvailable(structure, index);
        }
        if (index < structure.sourceContent.size())
            card.contentName = structure.sourceContent[index];
        if (index < structure.sourcePreviews.size())
            card.preview = structure.sourcePreviews[index];
        card.content = contentIndex(source);
        if (!instrument && card.content >= 0
            && !structure.wavetableSlots[static_cast<std::size_t>(card.content)].preview.empty())
            card.preview = structure.wavetableSlots[static_cast<std::size_t>(card.content)].preview;
        sources_[index]->setLiveTrace(liveTrace(index));
        sources_[index]->setModel(card);

        SourcePanelModel panel;
        panel.values = model_.values;
        panel.enabled = model_.enabled;
        panel.display = card.preview;
        panel.contentName = card.contentName;
        panels_[index]->setLiveTrace(liveTrace(index));
        panels_[index]->setModel(std::move(panel));
        panels_[index]->setVisible(card.selected);
    }

    analyzer_->setSnapshot(shownAnalyzer(), model_.enabled);
    analyzer_->setVisible(!selected_.has_value());

    for (auto& strip : filters_)
    {
        FilterCardModel card;
        card.values = model_.values;
        card.enabled = model_.enabled;
        strip->setModel(std::move(card));
    }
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
    for (std::size_t index = 0; index < sources_.size(); ++index)
    {
        const auto row = static_cast<int>(index % 3);
        sources_[index]->setBounds(0, row * (tokens::canvas::sourceRowHeight + tokens::editor::sourceRowGap),
                                   tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);
    }

    place(center_, tokens::canvas::synthCenter);
    analyzer_->setBounds(center_.getLocalBounds());
    for (auto& panel : panels_)
        panel->setBounds(center_.getLocalBounds());

    place(*filters_[0], tokens::canvas::filter1);
    place(*filters_[1], tokens::canvas::filter2);
}
} // namespace solstice::ui
