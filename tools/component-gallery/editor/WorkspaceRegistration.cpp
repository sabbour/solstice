#include "editor/GalleryRegistration.h"
#include "editor/WorkspaceFixture.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <type_traits>
#include <variant>

namespace solstice::gallery::editor
{
namespace tokens = ui::tokens;

// A plain top panel. The page slices own the production pages, so the workspace fixture shows only the page name.
class WorkspaceFixture::Page final : public juce::Component
{
public:
    explicit Page(juce::String name) : name_(std::move(name))
    {
        setTitle(name_);
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawTileFrame(graphics, getLocalBounds().toFloat().reduced(static_cast<float>(tokens::editor::panelGap)));
        ui::drawText(graphics, name_, getLocalBounds().reduced(tokens::space::lg), tokens::type::sectionTitle,
                     juce::Justification::topLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(tokens::space::xxl);
        for (auto& destination : destinations)
            destination->setBounds(area.removeFromLeft(tokens::size::controlColumn).withHeight(tokens::size::controlColumn));
    }

    std::vector<std::unique_ptr<DestinationFixture>> destinations;

private:
    juce::String name_;
};

WorkspaceFixture::WorkspaceFixture()
    : synth_(std::make_unique<Page>("SYNTH")),
      routing_(std::make_unique<Page>("ROUTING")),
      effects_(std::make_unique<Page>("EFFECTS")),
      browser_(std::make_unique<Page>("PRESET BROWSER"))
{
    setTitle("Lower workspace");
    const auto send = [this](const ui::EditorPanelAction& action) { this->send(action); };
    for (const auto* id : { "Source 1 Level", "Source 1 Pan" })
    {
        synth_->destinations.push_back(std::make_unique<DestinationFixture>(id, send));
        synth_->addAndMakeVisible(*synth_->destinations.back());
    }
    // LFO 2 has one known destination, so its selection highlights one knob.
    connections_.push_back({ { ui::ModulatorKind::Lfo, 1 }, "Source 1 Level", 40.0 });

    model_.structure = ui::synthStructureFixture();
    workspace_.setModel(model_);
    workspace_.setPanelCallback(send);
    workspace_.setActionCallback([this](const ui::SynthPageAction& action) { apply(action); });
    workspace_.setMacroCallback([this](const ui::MacroAction& action) { apply(action); });
    workspace_.setPianoCallback([this](const ui::PianoGestureAction& action) { apply(action); });
    seaboard_.setPianoCallback([this](const ui::PianoGestureAction& action) { apply(action); });

    shell_.setFixedCanvas(true);
    shell_.setNavigationVisible(true);
    shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
    shell_.setTabCallback([this](ui::EditorTab tab) { this->send(ui::SelectPage { tab }); });
    addAndMakeVisible(shell_);
    showPage();
    update();
}

WorkspaceFixture::~WorkspaceFixture()
{
    shell_.setPage(nullptr, {});
}

void WorkspaceFixture::send(const ui::EditorPanelAction& action)
{
    const auto page = state_.page;
    const auto result = ui::applyPanelAction(state_, action);
    apply(result.request);
    if (state_.page != page)
        showPage();
    update();
}

void WorkspaceFixture::setValues(ui::ControlValues values)
{
    model_.values = std::move(values);
    workspace_.setModel(model_);
}

void WorkspaceFixture::showBrowser()
{
    shell_.setPage(browser_.get(), "PRESET BROWSER");
}

DestinationFixture* WorkspaceFixture::destination(const juce::String& id) noexcept
{
    for (auto& destination : synth_->destinations)
        if (destination->id() == id)
            return destination.get();
    return nullptr;
}

void WorkspaceFixture::apply(const ui::EditorRequest& request)
{
    std::visit(
        [this](const auto& value)
        {
            using Request = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Request, ui::SynthPageAction>)
            {
                edits_.push_back(value);
                if (const auto* event = std::get_if<ui::ControlEvent>(&value);
                    event != nullptr && event->gesture == ui::ControlGesture::Commit)
                {
                    model_.values[event->id] = ui::FieldValue(event->value);
                    ++presetWrites_;
                    workspace_.setModel(model_);
                }
                else if (const auto* node = std::get_if<ui::NodeEvent>(&value);
                         node != nullptr && node->gesture == ui::ControlGesture::Commit)
                {
                    ++presetWrites_;
                }
            }
            else if constexpr (std::is_same_v<Request, ui::ConnectionEdit>)
            {
                if (ui::applyConnectionEdit(connections_, value))
                    ++presetWrites_;
            }
            else if constexpr (std::is_same_v<Request, ui::MacroAction>)
            {
                macros_.push_back(value);
            }
            else if constexpr (std::is_same_v<Request, ui::PianoGestureAction>)
            {
                notes_.push_back(value);
            }
        },
        request);
}

void WorkspaceFixture::showPage()
{
    shell_.setSelectedTab(state_.page);
    if (state_.page == ui::EditorTab::Seaboard)
    {
        shell_.setPage(&seaboard_, ui::editorTabName(state_.page), nullptr);
        return;
    }
    auto* page = state_.page == ui::EditorTab::Routing   ? routing_.get()
               : state_.page == ui::EditorTab::Effects ? effects_.get()
                                                       : synth_.get();
    shell_.setPage(page, ui::editorTabName(state_.page), &workspace_);
}

void WorkspaceFixture::update()
{
    workspace_.setPanelState(state_);
    const auto highlighted = ui::activeDestinations(state_, connections_);
    for (auto& destination : synth_->destinations)
    {
        auto ring = 0.0;
        for (const auto& link : connections_)
            if (link.destination == destination->id())
                ring += link.amount;
        destination->setShown(0.5, ring,
                              std::find(highlighted.begin(), highlighted.end(), destination->id()) != highlighted.end());
    }
}

int WorkspaceFixture::heightForWidth(int width)
{
    return juce::roundToInt(static_cast<double>(width) * tokens::canvas::height / tokens::canvas::width);
}

void WorkspaceFixture::resized()
{
    shell_.setBounds(getLocalBounds());
}

namespace
{
// A Seaboard Block note in the gallery: a held or released note with fixed gesture values.
ui::PianoNoteFeedback seaboardNote(int note, ui::PianoInput input, int voice, int strike, int press, double glide,
                                   int slide, bool attack = false)
{
    ui::PianoNoteFeedback feedback;
    feedback.note = note;
    feedback.input = input;
    feedback.voice = voice;
    feedback.strike = strike;
    feedback.press = press;
    feedback.glide = glide;
    feedback.slide = slide;
    feedback.attack = attack;
    return feedback;
}

ui::PianoNoteFeedback seaboardRelease(int note, int voice, int lift, int age, int slide)
{
    auto feedback = seaboardNote(note, ui::PianoInput::Local, voice, 100, 70, 0.0, slide);
    feedback.released = true;
    feedback.lift = lift;
    feedback.releaseAgeMs = age;
    return feedback;
}

// The chord of the mock: C3 from the screen bends up two keywaves, a MIDI C3 holds in its own lane, E3 holds with
// light pressure, and a MIDI G3 strikes on this frame.
std::vector<ui::PianoNoteFeedback> seaboardChord()
{
    return { seaboardNote(60, ui::PianoInput::Local, 2, 100, 90, 2.0, 100),
             seaboardNote(60, ui::PianoInput::External, 4, 70, 50, 0.0, 40),
             seaboardNote(64, ui::PianoInput::Local, 3, 90, 30, 0.0, 70),
             seaboardNote(67, ui::PianoInput::External, 2, 115, 20, 0.0, 64, true) };
}

void showSeaboard(WorkspaceFixture& fixture, bool reducedMotion = false)
{
    // A fixed clock holds each Strike bloom and Lift ripple at its first frame, so each snapshot is the same.
    fixture.seaboard().surface().setDisplayClock([] { return 0.0; });
    auto model = fixture.seaboard().model();
    model.reducedMotion = reducedMotion;
    fixture.seaboard().setModel(model);
    // The top bar shows init MPE, a new preset that is not in the list, so the selector shows its name.
    fixture.seaboard().setPresets({ { { "Factory/Glass Keys", "Glass Keys", ui::PresetKind::Mpe },
                                      { "Factory/Warm Pad", "Warm Pad", ui::PresetKind::Mpe },
                                      { "Factory/Bright Lead", "Bright Lead", ui::PresetKind::Standard } },
                                    {},
                                    "init MPE" });
    fixture.send(ui::SelectPage { ui::EditorTab::Seaboard });
}
} // namespace

const std::vector<WorkspaceState>& workspaceStates()
{
    static const std::vector<WorkspaceState> states {
        { "workspace", [](WorkspaceFixture&) {} },
        { "page-mod-matrix",
          [](WorkspaceFixture& fixture)
          {
              auto view = fixture.workspace().view();
              view.modulation = ui::ModulationView::Matrix;
              fixture.workspace().setView(view);
          } },
        { "macros-faders",
          [](WorkspaceFixture& fixture)
          {
              auto view = fixture.workspace().view();
              view.macros = ui::MacroLayout::Faders;
              fixture.workspace().setView(view);
          } },
        { "mod-panels-standard",
          [](WorkspaceFixture& fixture)
          {
              auto view = fixture.workspace().view();
              view.bank = ui::ExpressionBank::Standard;
              fixture.workspace().setView(view);
          } },
        { "mod-note-settings",
          [](WorkspaceFixture& fixture)
          {
              auto view = fixture.workspace().view();
              view.noteConfiguration = true;
              fixture.workspace().setView(view);
          } },
        { "mod-panels-expanded",
          [](WorkspaceFixture& fixture) { fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Expression }); } },
        { "mod-random",
          [](WorkspaceFixture& fixture)
          {
              fixture.send(ui::SelectMathTab { ui::MathTab::Random });
              fixture.send(ui::SelectModulator { { ui::ModulatorKind::Random, 0 } });
          } },
        { "mod-keytracking-source",
          [](WorkspaceFixture& fixture)
          {
              fixture.send(ui::SelectMathTab { ui::MathTab::Random });
              auto view = fixture.workspace().view();
              view.keytrackingCurve = 0;
              fixture.workspace().setView(view);
              fixture.send(ui::SelectModulator { { ui::ModulatorKind::Keytracking, 0 } });
          } },
        { "envelope-expanded",
          [](WorkspaceFixture& fixture) { fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Envelopes }); } },
        { "lfo-expanded",
          [](WorkspaceFixture& fixture) { fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos }); } },
        { "multi-mod",
          [](WorkspaceFixture& fixture) { fixture.send(ui::SelectModulator { { ui::ModulatorKind::Lfo, 5 } }); } },
        { "multi-mod-expanded",
          [](WorkspaceFixture& fixture)
          {
              fixture.send(ui::SelectModulator { { ui::ModulatorKind::Lfo, 5 } });
              fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos });
          } },
    };
    return states;
}

const std::vector<WorkspaceState>& seaboardStates()
{
    static const std::vector<WorkspaceState> states {
        { "seaboard-idle", [](WorkspaceFixture& fixture) { showSeaboard(fixture); } },
        { "seaboard-contrast",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture);
              fixture.seaboard().setAppearance(ui::SeaboardAppearance::Contrast);
          } },
        { "seaboard-contrast-feedback",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture);
              auto& page = fixture.seaboard();
              page.setAppearance(ui::SeaboardAppearance::Contrast);
              auto model = page.model();
              model.keyCents = { -50, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
              page.setModel(model);
              page.setPianoFeedback({ seaboardNote(60, ui::PianoInput::Local, 2, 100, 100, 2.0, 88),
                                      seaboardNote(61, ui::PianoInput::External, 3, 90, 65, 0.0, 40),
                                      seaboardRelease(67, 4, 90, 80, 85) });
          } },
        { "seaboard-disabled",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture);
              auto model = fixture.seaboard().model();
              model.pianoEnabled = false;
              model.pianoStatus = "Waiting for VST3...";
              fixture.seaboard().setModel(model);
          } },
        { "seaboard-mixed",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture);
              fixture.seaboard().setPianoFeedback(seaboardChord());
          } },
        { "seaboard-release",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture);
              auto notes = seaboardChord();
              notes.push_back(seaboardRelease(69, 5, 90, 80, 85));
              fixture.seaboard().setPianoFeedback(notes);
          } },
        { "seaboard-reduced-motion",
          [](WorkspaceFixture& fixture)
          {
              showSeaboard(fixture, true);
              auto notes = seaboardChord();
              notes.push_back(seaboardRelease(69, 5, 90, 150, 85));
              fixture.seaboard().setPianoFeedback(notes);
          } },
        { "seaboard-limit",
          [](WorkspaceFixture& fixture)
          {
              // The lowest range disables Octave down. A MIDI note above the range points to the right edge.
              showSeaboard(fixture);
              fixture.seaboard().stepOctave(-10);
              fixture.seaboard().setPianoFeedback({ seaboardNote(60, ui::PianoInput::External, 2, 90, 60, 0.0, 64) });
          } },
        { "seaboard-presets",
          [](WorkspaceFixture& fixture)
          {
              // Warm Pad is the open preset, so the open list marks its row under the box.
              showSeaboard(fixture);
              auto presets = fixture.seaboard().presets();
              presets.loadedId = "Factory/Warm Pad";
              presets.name = "Warm Pad";
              fixture.seaboard().setPresets(presets);
              fixture.shell().setDocument({ "Warm Pad" });
              fixture.seaboard().presetSelector().showMenu();
          } },
        { "seaboard-quarter-tones",
          [](WorkspaceFixture& fixture)
          {
              // Quarter tones is on. The ordinary C3 and its +50 cent neighbour sound together from two touches.
              showSeaboard(fixture);
              auto model = fixture.seaboard().model();
              model.quarterTones = true;
              fixture.seaboard().setModel(model);
              auto raised = seaboardNote(60, ui::PianoInput::Local, 5, 100, 80, 0.0, 64);
              raised.quarterTone = true;
              fixture.seaboard().setPianoFeedback({ seaboardNote(60, ui::PianoInput::Local, 2, 100, 90, 0.0, 100),
                                                     raised });
          } },
        { "seaboard-maqam",
          [](WorkspaceFixture& fixture)
          {
              // Maqam with Rast (Upper Rast) on C: each E and B keywave shows its label, and E3 sounds.
              showSeaboard(fixture);
              auto model = fixture.seaboard().model();
              model.keyCents = { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 };
              fixture.seaboard().setModel(model);
              fixture.seaboard().setPianoFeedback({ seaboardNote(64, ui::PianoInput::Local, 2, 100, 90, 0.0, 100) });
          } },
    };
    return states;
}

// The workspace states need the fixed canvas, so the snapshot test renders them from workspaceStates on the full
// canvas and at 75%. The gallery page keeps its flow sections.
void addWorkspaceSections(std::vector<SectionEntry>&)
{
}
} // namespace solstice::gallery::editor
