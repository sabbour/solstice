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
    auto* page = state_.page == ui::EditorTab::Routing   ? routing_.get()
               : state_.page == ui::EditorTab::Effects ? effects_.get()
                                                       : synth_.get();
    shell_.setSelectedTab(state_.page);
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
        { "mod-random", [](WorkspaceFixture& fixture) { fixture.send(ui::SelectMathTab { ui::MathTab::Random }); } },
        { "envelope-expanded",
          [](WorkspaceFixture& fixture) { fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Envelopes }); } },
        { "lfo-expanded",
          [](WorkspaceFixture& fixture) { fixture.send(ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos }); } },
        { "multi-mod",
          [](WorkspaceFixture& fixture) { fixture.send(ui::SelectModulator { { ui::ModulatorKind::Lfo, 5 } }); } },
    };
    return states;
}

// The workspace states need the fixed canvas, so the snapshot test renders them from workspaceStates on the full
// canvas and at 75%. The gallery page keeps its flow sections.
void addWorkspaceSections(std::vector<SectionEntry>&)
{
}
} // namespace solstice::gallery::editor
