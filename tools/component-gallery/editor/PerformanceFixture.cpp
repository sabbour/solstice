#include "editor/PerformanceFixture.h"

#include "components/ActionButton.h"
#include "components/Toggle.h"
#include "theme/SolsticeTheme.h"

#include <array>

namespace solstice::gallery::editor
{
namespace
{
namespace tokens = ui::tokens;

ui::PerformancePanelModel fixtureModel(PerformanceView view)
{
    ui::PerformancePanelModel model;
    model.patternLayers = ui::PerformanceSettings {}.layers;
    model.playableScales[0] = true;
    model.playableScales[1] = true;
    model.live.values = { 0.0, 0.0, 0.0, 0.5, 0.5 };
    // Multi shows the stored names of a preset that names Macro 1 and Macro X. The other views keep the defaults.
    if (view == PerformanceView::Multi)
        model.macroDescriptions = { { "Macro 1", "Swell" }, { "Macro 4", "Tilt" } };

    model.quarterTones = view == PerformanceView::QuarterTones;
    if (view == PerformanceView::Maqam || view == PerformanceView::PerformTuning)
        model.keyCents = { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 };
    auto& settings = model.settings;
    const auto collapsed = view == PerformanceView::Collapsed;
    settings.chords = !collapsed;
    settings.arpeggiator = true;
    settings.effects = !collapsed;
    if (view == PerformanceView::Routes)
    {
        settings.layers[0] = { 16, 0, 16, -1, 0, 1, 0, 50 };
        settings.routes[0] = {{ { 10, 1 }, { 10, 25 }, { 12, -4, true }, { 1, 2 } }};
    }
    settings.pads[0].x = 0.62f;
    settings.pads[0].y = 0.35f;
    settings.pads[1] = { true, 0.7f, 0.55f, true, false };
    settings.pads[2].x = settings.pads[2].y = 0.5f;
    settings.pads[3].x = settings.pads[3].y = 0.5f;
    if (view == PerformanceView::Multi)
    {
        settings.chordPress = true;
        settings.chordGlide = true;
        settings.chordLift = true;
        // Degrees that no key holds show the added shapes: C Sus4, E 7th, F 11th and G 9th.
        settings.shapes[2] = 3;
        settings.shapes[4] = 5;
        settings.shapes[5] = 7;
        settings.shapes[6] = 6;
    }
    if (view == PerformanceView::Single)
    {
        // The Layer 2 edit from the spec. A plays a Triad, so key 57 gives 45, 57, 60, and 64.
        settings.layers[1].hits = 12;
        settings.layers[1].offset = 1;
        settings.shapes[0] = 2;
        settings.pads[0].contact = true;
    }
    return model;
}

ui::PianoNoteFeedback heldNote(int note)
{
    ui::PianoNoteFeedback feedback;
    feedback.note = note;
    feedback.strike = 96;
    feedback.press = 54;
    return feedback;
}
} // namespace

/**
 * Preview only: a compact performance strip under the SEABOARD body. It shows each module power switch with a short
 * state line and a button that opens PERFORM. The surface stays free of controls.
 */
class PerformanceFixture::CompactStrip final : public juce::Component
{
public:
    CompactStrip()
    {
        const std::array<const char*, 3> names { "Smart Chords", "Arpeggiator", "Audio Effects" };
        for (std::size_t index = 0; index < powers_.size(); ++index)
        {
            ui::ControlModel model;
            model.id = "seaboard.strip." + juce::String(index);
            model.label = names[index];
            model.maximum = 1.0;
            model.value = 1.0;
            model.step = 1.0;
            powers_[index].setModel(model);
            addAndMakeVisible(powers_[index]);
        }
        addAndMakeVisible(open_);
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawTileFrame(graphics, getLocalBounds().toFloat());
        for (std::size_t index = 0; index < lines_.size(); ++index)
            ui::drawText(graphics, lines_[index], lineAreas_[index], tokens::type::detail);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(tokens::space::tilePaddingX, tokens::space::tilePaddingY);
        open_.setBounds(area.removeFromRight(open_.preferredWidth(tokens::space::lg)).withSizeKeepingCentre(open_.preferredWidth(tokens::space::lg), open_.preferredHeight()));
        area.removeFromRight(tokens::space::xl);
        const auto column = area.getWidth() / static_cast<int>(powers_.size());
        for (std::size_t index = 0; index < powers_.size(); ++index)
        {
            auto cell = area.removeFromLeft(column);
            powers_[index].setBounds(cell.removeFromTop(powers_[index].preferredHeight()));
            lineAreas_[index] = cell.withTrimmedLeft(tokens::size::switchWidth + tokens::space::sm).removeFromTop(tokens::type::detail.lineHeight);
        }
    }

private:
    std::array<ui::Toggle, 3> powers_;
    ui::ActionButton open_ { "Open PERFORM", ui::ActionButton::Variant::Secondary };
    std::array<juce::String, 3> lines_ { "A Minor, Add Bass", "Basic Triplets, playing Layer 1", "Multi, Reverb held" };
    std::array<juce::Rectangle<int>, 3> lineAreas_ {};
};

const std::vector<PerformanceViewEntry>& performanceViews()
{
    static const std::vector<PerformanceViewEntry> views { { "perform-seaboard", PerformanceView::Seaboard },
                                                           { "perform-multi", PerformanceView::Multi },
                                                           { "perform-routes", PerformanceView::Routes },
                                                           { "perform-single", PerformanceView::Single },
                                                           { "perform-collapsed", PerformanceView::Collapsed },
                                                           { "perform-compact", PerformanceView::Compact },
                                                           { "perform-quarter-tones", PerformanceView::QuarterTones },
                                                           { "perform-maqam", PerformanceView::Maqam },
                                                           { "seaboard-tuning-button", PerformanceView::SeaboardTuning },
                                                           { "perform-tuning-button", PerformanceView::PerformTuning } };
    return views;
}

PerformanceFixture::PerformanceFixture(PerformanceView view) : strip_(std::make_unique<CompactStrip>())
{
    setTitle("PERFORM");
    shell_.setFixedCanvas(true);
    shell_.setNavigationVisible(true);
    shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
    shell_.setSelectedTab(ui::EditorTab::Seaboard);
    addAndMakeVisible(shell_);

    seaboard_.surface().setDisplayClock([] { return 0.0; });
    seaboard_.setPresets({ { { "Factory/Glass Keys", "Glass Keys" } }, {}, "init MPE" });

    // Both playing views show the same open panel in C Rast.
    const auto tuning = view == PerformanceView::SeaboardTuning || view == PerformanceView::PerformTuning;
    if (tuning)
    {
        ui::TuningModel maqam;
        maqam.mode = ui::TuningModeChoice::Maqam;
        auto& button = view == PerformanceView::SeaboardTuning ? seaboard_.tuningButton() : perform_.tuningButton();
        button.setVisible(true);
        button.setTuning(maqam);
        button.togglePanel();
    }

    const auto instrument = view == PerformanceView::Seaboard || view == PerformanceView::Compact
                         || view == PerformanceView::SeaboardTuning;
    if (instrument)
    {
        // The paired view shows the switch. The compact preview replaces it with the strip under the body.
        if (view == PerformanceView::SeaboardTuning)
        {
            auto model = seaboard_.model();
            model.keyCents = { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 };
            seaboard_.setModel(model);
        }
        if (view != PerformanceView::Compact)
            seaboard_.setPerformCallback([] {});
        else
            seaboard_.addAndMakeVisible(*strip_);
        seaboard_.setPianoFeedback({ heldNote(45), heldNote(57), heldNote(64) });
        shell_.setPage(&seaboard_, ui::editorTabName(ui::EditorTab::Seaboard), nullptr);
        return;
    }

    perform_.setModel(fixtureModel(view));
    perform_.setActionCallback([this](const ui::PerformancePanelAction& action)
    {
        auto model = perform_.model();
        if (const auto* change = std::get_if<ui::PerformanceSettingsChange>(&action))
            model.settings = change->settings;
        else if (const auto* tempo = std::get_if<ui::PerformanceTempoChange>(&action))
            model.tempoBpm = tempo->bpm;
        else
            return;
        perform_.setModel(model);
    });
    if (view == PerformanceView::Single)
    {
        perform_.selectLayer(1);
        perform_.setEffectsSingle(true);
        perform_.selectEffect(0);
        perform_.setPianoFeedback({ heldNote(45), heldNote(57), heldNote(60), heldNote(64) });
    }
    else if (view == PerformanceView::Collapsed)
    {
        perform_.setArpeggiatorCollapsed(true);
        perform_.setPianoFeedback({ heldNote(57) });
    }
    else if (view == PerformanceView::QuarterTones)
    {
        auto raised = heldNote(57);
        raised.voice = 5;
        raised.quarterTone = true;
        perform_.setPianoFeedback({ heldNote(45), heldNote(57), raised, heldNote(64) });
    }
    else
    {
        perform_.setPianoFeedback({ heldNote(45), heldNote(57), heldNote(64) });
    }
    // A fixed engine report: the key A3 is held, Layer 1 is on step 6, and the step sounds E4. Single adds Layer 2.
    ui::PerformancePlayback playback;
    playback.steps = { 6, view == PerformanceView::Single ? 9 : -1, -1 };
    playback.effective = perform_.model().settings.layers;
    if (view == PerformanceView::Routes)
    {
        playback.availableSources = (1U << 10) | (1U << 12);
        playback.effective[0].rate = 8;
        playback.effective[0].gate = 75;
        perform_.routesView().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    }
    playback.generated.set(64);
    playback.held = { 57 };
    perform_.setPlayback(playback);
    shell_.setPage(&perform_, "PERFORM", nullptr);
}

PerformanceFixture::~PerformanceFixture()
{
    perform_.setActionCallback({});
    shell_.setPage(nullptr, {});
}

int PerformanceFixture::heightForWidth(int width)
{
    return juce::roundToInt(static_cast<double>(width) * tokens::canvas::height / tokens::canvas::width);
}

void PerformanceFixture::resized()
{
    shell_.setBounds(getLocalBounds());
    const auto& body = tokens::canvas::seaboard::body;
    const auto& stage = tokens::canvas::seaboard::stage;
    const auto top = body.y + body.height + tokens::space::xxl + tokens::space::lg - stage.y;
    strip_->setBounds(body.x - stage.x, top, body.width, tokens::size::controlHeight * 2 + tokens::space::tilePaddingY);
}
} // namespace solstice::gallery::editor
