#include "GallerySection.h"

#include "panels/CoverCropPanel.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

// Decoded size of the fixture source. The display copy is smaller and has the same 3:2 aspect ratio.
constexpr int sourceWidth { 2400 };
constexpr int sourceHeight { 1600 };
constexpr int fixtureZoomPercent { 140 };

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

// The fixture source is drawn with token colors: a sun on the horizon over a sea with reflection lines.
juce::Image fixtureSource()
{
    const auto width = tokens::size::coverArt * 4;
    const auto height = width * sourceHeight / sourceWidth;
    juce::Image image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    juce::Graphics graphics(image);
    const auto area = image.getBounds().toFloat();
    const auto horizon = area.getHeight() * 0.6f;

    graphics.setGradientFill(juce::ColourGradient(ui::colour(tokens::colour::activeTrack), 0.0f, 0.0f,
                                                  ui::colour(tokens::colour::display), 0.0f, horizon, false));
    graphics.fillRect(area.withBottom(horizon));

    const auto radius = area.getWidth() * 0.09f;
    graphics.setColour(ui::colour(tokens::colour::secondaryInk));
    graphics.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre({ area.getCentreX(), horizon }));

    graphics.setGradientFill(juce::ColourGradient(ui::colour(tokens::colour::raisedControl), 0.0f, horizon,
                                                  ui::colour(tokens::colour::display), 0.0f, area.getBottom(), false));
    graphics.fillRect(area.withTop(horizon));

    graphics.setColour(ui::colour(tokens::colour::caption));
    for (int line = 0; line < 4; ++line)
    {
        const auto y = horizon + area.getHeight() * (0.05f + 0.08f * static_cast<float>(line));
        const auto halfWidth = radius * (1.6f - 0.3f * static_cast<float>(line));
        graphics.fillRect(juce::Rectangle<float>(area.getCentreX() - halfWidth, y, halfWidth * 2.0f, tokens::size::hairline));
    }

    return image;
}

ui::CoverCropModel fixtureModel()
{
    ui::CoverCropModel model;
    model.id = "install.coverCrop";
    model.packId = "starter";
    model.sourceRevision = "1";
    model.sourceName = "solstice-starter-cover.png";
    model.sourceWidth = sourceWidth;
    model.sourceHeight = sourceHeight;
    model.image = fixtureSource();
    model.crop = ui::zoomCrop(ui::largestCentredCrop(sourceWidth, sourceHeight), fixtureZoomPercent, sourceWidth, sourceHeight);
    model.packName = "Solstice Starter";
    model.author = "Solstice";
    return model;
}

// The modal covers a full shell with navigation and the INSTALL tab, as in mock 41. The shell shows no page.
class CoverCropSection final : public GallerySection
{
public:
    CoverCropSection()
    {
        setTitle("Cover art crop");
        shell_.setNavigationVisible(true);
        shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
        shell_.setSelectedTab(ui::EditorTab::Install);
        shell_.setUnsaved(true);

        // The gallery is the owner. Apply keeps the crop. Cancel sends the old model back.
        panel_.setModel(fixtureModel());
        panel_.setEventCallback([this](const ui::CoverCropEvent& event)
        {
            auto next = panel_.model();
            if (event.action == ui::CoverCropAction::Apply)
                next.crop = event.crop;
            panel_.setModel(next);
        });

        addAndMakeVisible(shell_);
        shell_.showModal(&panel_, nullptr);
    }

    ~CoverCropSection() override
    {
        shell_.closeModal();
    }

    int heightForWidth(int width) override
    {
        return tokens::space::xl + titleHeight() + panel_.naturalHeight(width);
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

    // The mock state shows the focus ring on the top right handle.
    void paintOverChildren(juce::Graphics& graphics) override
    {
        auto& handle = panel_.cropEditor().handle(ui::CropCorner::TopRight);
        if (handle.isVisible())
            ui::drawFocusRing(graphics, getLocalArea(&handle, handle.getLocalBounds()).toFloat(), false);
    }

    void resized() override
    {
        shell_.setBounds(getLocalBounds().withTrimmedTop(tokens::space::xl + titleHeight()));
    }

private:
    ui::AppShell shell_;
    ui::CoverCropPanel panel_;
};
} // namespace

std::unique_ptr<GallerySection> makeCoverCropSection()
{
    return std::make_unique<CoverCropSection>();
}
} // namespace solstice::gallery
