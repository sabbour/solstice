#include "editor/EditorRegistration.h"

#include "components/HelpModel.h"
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
    parts.shell.setPageHelp([global, saveAs](const juce::String& pageName, const juce::Component* modal)
                                -> std::optional<ui::HelpModel> {
        if (modal != nullptr && modal == global)
            return topic("dialog.global");
        if (modal != nullptr && modal == saveAs)
            return topic("workflow.save-as");
        if (modal != nullptr)
            return std::nullopt;
        const auto id = pageTopicId(pageName);
        return id.empty() ? std::nullopt : topic(id);
    });
}
} // namespace solstice::app::editor
