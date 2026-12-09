#include "editor/EditorRegistration.h"

#include "components/HelpModel.h"
#include "panels/CoverCropPanel.h"
#include "panels/InstallPage.h"
#include "panels/OnboardingView.h"
#include "schema/ControlCatalog.h"

#include <optional>
#include <string_view>

namespace solstice::app::editor
{
namespace
{
std::optional<ui::HelpModel> topic(std::string_view id)
{
    if (const auto* spec = ui::findHelp(id))
        return ui::helpModel(*spec);
    return std::nullopt;
}

std::string_view pageTopicId(const juce::String& pageName)
{
    if (pageName == ui::editorTabName(ui::EditorTab::Synth))
        return "page.synth";
    if (pageName == ui::editorTabName(ui::EditorTab::Routing))
        return "page.routing";
    if (pageName == ui::editorTabName(ui::EditorTab::Effects))
        return "page.effects";
    if (pageName == ui::editorTabName(ui::EditorTab::Install))
        return "page.install";
    if (pageName == "PRESETS")
        return "workflow.open";
    if (pageName == ui::OnboardingView::pageName)
        return "workflow.onboarding";
    return {};
}
} // namespace

void registerHelp(EditorParts& parts)
{
    const auto* global = &parts.global;
    const auto* saveAs = parts.saveAs;
    const auto* shell = &parts.shell;
    parts.shell.setPageHelp([global, saveAs, shell](const juce::String& pageName, const juce::Component* modal)
                                -> std::optional<ui::HelpModel> {
        if (modal != nullptr && modal == global)
            return topic("dialog.global");
        if (modal != nullptr && modal == saveAs)
            return topic("workflow.save-as");
        if (dynamic_cast<const ui::CoverCropPanel*>(modal) != nullptr)
            return topic("dialog.cover-crop");
        if (modal != nullptr)
            return std::nullopt;
        // INSTALL and onboarding add the reason that their main action is disabled.
        if (const auto* install = dynamic_cast<const ui::InstallPage*>(shell->page()))
            return install->pageHelp();
        if (const auto* onboarding = dynamic_cast<const ui::OnboardingView*>(shell->page()))
            return onboarding->pageHelp();
        const auto id = pageTopicId(pageName);
        return id.empty() ? std::nullopt : topic(id);
    });
}
} // namespace solstice::app::editor
