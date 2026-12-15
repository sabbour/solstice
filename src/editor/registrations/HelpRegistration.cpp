#include "registrations/EditorRegistration.h"

#include "PresetDocumentModel.h"
#include "components/HelpModel.h"
#include "panels/CoverCropPanel.h"
#include "panels/InstallPage.h"
#include "panels/OnboardingView.h"
#include "schema/ControlCatalog.h"

#include <optional>
#include <string_view>

namespace solstice::editor
{
namespace
{
std::optional<ui::HelpModel> topic(std::string_view id, std::vector<ui::HelpNotice> notices = {})
{
    if (const auto* spec = ui::findHelp(id))
    {
        auto model = ui::helpModel(*spec);
        model.notices = std::move(notices);
        return model;
    }
    return std::nullopt;
}

bool editorPage(const juce::String& pageName)
{
    return pageName == ui::editorTabName(ui::EditorTab::Synth) || pageName == ui::editorTabName(ui::EditorTab::Routing)
        || pageName == ui::editorTabName(ui::EditorTab::Effects);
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

std::vector<ui::HelpNotice> auditionNotices(const EditorEngine& engine, const ShellProfile profile)
{
    if (engine.pianoReady())
        return {};
    const auto status = engine.status();
    const auto reason = !status.detail.empty()
        ? status.detail
        : profile == ShellProfile::Plugin
            ? "The Equator2 engine is not ready, so the macros and the piano send no sound."
            : "The audition engine is not ready, so the macros and the piano send no sound.";
    if (profile == ShellProfile::Plugin)
        return { { ui::HelpNoticeKind::LivePerformance,
                   reason,
                   "Wait for Equator2 Ready, or click Retry in the top bar." } };
    return { { ui::HelpNoticeKind::LivePerformance,
               reason,
               "Wait for VST3 Ready, or use Select VST3 to choose the Equator2 plug-in." } };
}

void registerHelp(EditorParts& parts)
{
    const auto* global = &parts.global;
    const auto* saveAs = parts.saveAs;
    const auto* shell = &parts.shell;
    const auto* session = &parts.session;
    const auto* engine = &parts.engine;
    const auto profile = parts.profile;
    parts.shell.setPageHelp([global, saveAs, shell, session, engine, profile](const juce::String& pageName,
                                                                   const juce::Component* modal)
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
        if (id.empty())
            return std::nullopt;
        // The editor pages and PRESETS tell why the current preset accepts no edits. PRESETS also tells why the
        // audition sends no sound.
        std::vector<ui::HelpNotice> notices;
        if (editorPage(pageName) || pageName == "PRESETS")
            if (const auto notice = presetNotice(*session))
                notices.push_back(*notice);
        if (pageName == "PRESETS")
            for (auto& notice : auditionNotices(*engine, profile))
                notices.push_back(std::move(notice));
        return topic(id, std::move(notices));
    });
}
} // namespace solstice::editor
