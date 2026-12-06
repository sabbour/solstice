#include "GallerySection.h"

#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <array>

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}

juce::String stateName(ui::HostState state)
{
    switch (state)
    {
        case ui::HostState::Loading:
            return "Loading";
        case ui::HostState::Ready:
            return "Ready";
        case ui::HostState::Error:
            return "Error";
    }

    return {};
}

int rowHeight(const ui::AppShell& shell, int width)
{
    return tokens::type::caption.lineHeight + tokens::space::sm + shell.topBarHeight(width) + tokens::space::gutter;
}

// Each row is a full-width shell with navigation and no page, so the top bar uses the real window width.
class ShellSection final : public GallerySection
{
public:
    ShellSection()
    {
        setTitle("Shell status");

        const std::array<ui::HostStatusModel, 3> states {
            ui::HostStatusModel { ui::HostState::Loading, "VST3 Loading", "Solstice loads the VST3 plugin." },
            ui::HostStatusModel { ui::HostState::Ready, "VST3 Ready", "The VST3 plugin is ready." },
            ui::HostStatusModel { ui::HostState::Error, "VST3 Error", "The VST3 bundle is not patched." },
        };

        for (std::size_t index = 0; index < shells_.size(); ++index)
        {
            auto& shell = shells_[index];
            shell.setNavigationVisible(true);
            shell.setHostStatus(states[index]);
            // The Ready row is the mock state. The other rows show the unsaved marker and SAVE to fill the top bar.
            shell.setUnsaved(states[index].state != ui::HostState::Ready);
            addAndMakeVisible(shell);
        }
    }

    int heightForWidth(int width) override
    {
        auto total = tokens::space::xl + titleHeight() + tokens::space::xl;
        for (const auto& shell : shells_)
            total += rowHeight(shell, width);
        return total;
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl);
        ui::drawText(graphics, getTitle(), area.removeFromTop(tokens::type::pageTitle.lineHeight), tokens::type::pageTitle);
        area.removeFromTop(tokens::space::md + tokens::space::xl);

        for (const auto& shell : shells_)
        {
            ui::drawText(graphics, stateName(shell.hostStatus().state), area.removeFromTop(tokens::type::caption.lineHeight), tokens::type::caption);
            area.removeFromTop(rowHeight(shell, getWidth()) - tokens::type::caption.lineHeight);
        }
    }

    void resized() override
    {
        auto top = tokens::space::xl + titleHeight() + tokens::space::xl;

        for (auto& shell : shells_)
        {
            shell.setBounds(0, top + tokens::type::caption.lineHeight + tokens::space::sm, getWidth(), shell.topBarHeight(getWidth()));
            top += rowHeight(shell, getWidth());
        }
    }

private:
    std::array<ui::AppShell, 3> shells_;
};
} // namespace

std::unique_ptr<GallerySection> makeShellSection()
{
    return std::make_unique<ShellSection>();
}
} // namespace solstice::gallery
