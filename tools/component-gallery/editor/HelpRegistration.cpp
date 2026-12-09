#include "editor/GalleryRegistration.h"
#include "editor/HelpFixture.h"

#include "schema/ControlCatalog.h"
#include "theme/SolsticeTheme.h"

namespace solstice::gallery::editor
{
namespace
{
namespace tokens = ui::tokens;

std::optional<ui::HelpModel> catalogTopic(std::string_view id)
{
    if (const auto* spec = ui::findHelp(id))
        return ui::helpModel(*spec);
    return std::nullopt;
}

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

// The INSTALL page with the Help strip at the bottom. The page shows no content, so the strip and the page end show
// clearly. The section owns the shell and the page.
class HelpWorkflowSection final : public GallerySection
{
public:
    HelpWorkflowSection()
    {
        setTitle("Help strip");
        shell_.setNavigationVisible(true);
        shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
        shell_.setSelectedTab(ui::EditorTab::Install);
        shell_.setPageHelp([](const juce::String&, const juce::Component*) { return catalogTopic("page.install"); });
        shell_.setPage(&page_, ui::editorTabName(ui::EditorTab::Install));
        addAndMakeVisible(shell_);
    }

    ~HelpWorkflowSection() override
    {
        shell_.setPage(nullptr, {});
    }

    int heightForWidth(int width) override
    {
        return tokens::space::xl + titleHeight() + shell_.topBarHeight(width) + tokens::canvas::info.height * 3;
    }

    void paint(juce::Graphics& graphics) override
    {
        ui::drawText(graphics, getTitle(),
                     getLocalBounds()
                         .reduced(tokens::space::pageMinMargin, 0)
                         .withTrimmedTop(tokens::space::xl)
                         .withHeight(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle);
    }

    void resized() override
    {
        shell_.setBounds(getLocalBounds().withTrimmedTop(tokens::space::xl + titleHeight()));
    }

private:
    ui::AppShell shell_;
    juce::Component page_;
};
} // namespace

const std::vector<HelpViewEntry>& helpViews()
{
    static const std::vector<HelpViewEntry> views { { "help-control", HelpFixtureView::Control },
                                                    { "help-page-topic", HelpFixtureView::PageTopic } };
    return views;
}

ui::HelpModel helpFixtureModel()
{
    ui::HelpModel model;
    model.id = "fixture.filter2.cutoff";
    model.title = "Cut";
    model.value = "2.40 kHz";
    model.summary = "Sets the cutoff frequency of Filter 2.";
    model.detail = "Frequencies above the cutoff become quieter in a low-pass mode. Modulation adds to this value.";
    model.domain = ui::HelpEndpoints { "20 Hz", "20.0 kHz", "Darker sound", "Brighter sound" };
    return model;
}

HelpProbe::HelpProbe()
{
    ui::ControlModel control;
    control.id = "fixture.filter2.cutoff";
    control.label = "Cut";
    control.value = 0.6;
    control.defaultValue = 1.0;
    control.valueText = "2.40 kHz";
    knob_.setModel(control);
    setHelpModel(helpFixtureModel());
    addAndMakeVisible(knob_);
}

void HelpProbe::resized()
{
    knob_.setBounds(getLocalBounds());
}

HelpFixture::HelpFixture(HelpFixtureView view, double scale)
{
    shell_.setFixedCanvas(true);
    shell_.setNavigationVisible(true);
    shell_.setSelectedTab(ui::EditorTab::Synth);
    shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
    shell_.setPageHelp([](const juce::String& pageName, const juce::Component* modal) -> std::optional<ui::HelpModel> {
        if (modal == nullptr && pageName == ui::editorTabName(ui::EditorTab::Synth))
            return catalogTopic("page.synth");
        return std::nullopt;
    });

    const auto top = ui::canvasRectangle(tokens::canvas::topPanel);
    page_.addAndMakeVisible(probe_);
    probe_.setBounds(ui::canvasRectangle(tokens::canvas::filterKnob) - top.getPosition());
    shell_.setPage(&page_, ui::editorTabName(ui::EditorTab::Synth), &workspace_);
    shell_.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));

    switch (view)
    {
        case HelpFixtureView::Control:
            shell_.setPointerTarget(&probe_.knob());
            shell_.showPendingTooltip();
            break;
        case HelpFixtureView::PageTopic:
            shell_.keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
            break;
    }
}

HelpFixture::~HelpFixture()
{
    shell_.setPage(nullptr, {});
}

void addHelpSections(std::vector<SectionEntry>& sections)
{
    sections.push_back({ "help-workflow", [] { return std::unique_ptr<GallerySection>(std::make_unique<HelpWorkflowSection>()); } });
}
} // namespace solstice::gallery::editor
