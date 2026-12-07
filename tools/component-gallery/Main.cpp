#include "GallerySection.h"
#include "SolsticeVersion.h"

#include "shell/AppShell.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace
{
namespace gallery = solstice::gallery;
namespace ui = solstice::ui;

class GalleryPage final : public juce::Component
{
public:
    GalleryPage()
    {
        for (const auto& entry : gallery::gallerySections())
        {
            sections_.push_back(entry.create());
            content_.addAndMakeVisible(*sections_.back());
        }

        viewport_.setViewedComponent(&content_, false);
        // The sections fit their width, so only the vertical scroll bar shows.
        viewport_.setScrollBarsShown(true, false);
        addAndMakeVisible(viewport_);
    }

    void resized() override
    {
        viewport_.setBounds(getLocalBounds());
        // The sections use the visible width, so the scroll bar does not cover them.
        const auto width = viewport_.getMaximumVisibleWidth();
        auto top = 0;

        for (const auto& section : sections_)
        {
            const auto height = section->heightForWidth(width);
            section->setBounds(0, top, width, height);
            top += height;
        }

        content_.setSize(width, top);
    }

private:
    juce::Viewport viewport_;
    juce::Component content_;
    std::vector<std::unique_ptr<gallery::GallerySection>> sections_;
};

class GalleryWindow final : public juce::DocumentWindow
{
public:
    GalleryWindow()
        : juce::DocumentWindow("Solstice Component Gallery",
                               ui::colour(ui::tokens::colour::chrome),
                               juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        shell_.setPage(&page_, "COMPONENT GALLERY");
        // The window keeps its size. Make it narrow to check the narrow layout.
        setContentNonOwned(&shell_, false);
        setResizable(true, false);
        setResizeLimits(480, 480, 1920, 1600);
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    ui::AppShell shell_;
    GalleryPage page_;
    // The tooltip window is a child of the shell canvas, so it uses the Solstice look and feel and the canvas scale.
    juce::TooltipWindow tooltips_ { &shell_.canvas() };
};
} // namespace

class GalleryApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Solstice Component Gallery"; }
    const juce::String getApplicationVersion() override { return solstice::nativeVersion; }

    void initialise(const juce::String& commandLine) override
    {
        const auto arguments = juce::StringArray::fromTokens(commandLine, " \t", "\"");
        const auto versionIndex = arguments.indexOf("--version-file");
        if (versionIndex >= 0)
        {
            if (versionIndex + 1 >= arguments.size())
            {
                setApplicationReturnValue(1);
                systemRequestedQuit();
                return;
            }

            const auto result = juce::File(arguments[versionIndex + 1].unquoted())
                .replaceWithText(solstice::nativeVersion);
            setApplicationReturnValue(result ? 0 : 1);
            systemRequestedQuit();
            return;
        }

        window_ = std::make_unique<GalleryWindow>();
        window_->centreWithSize(1024, 768);
        window_->setVisible(true);
    }

    void shutdown() override
    {
        window_.reset();
    }

private:
    std::unique_ptr<GalleryWindow> window_;
};

START_JUCE_APPLICATION(GalleryApplication)
