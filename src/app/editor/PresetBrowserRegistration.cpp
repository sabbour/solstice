#include "editor/EditorRegistration.h"

#include <memory>
#include <type_traits>
#include <utility>

namespace solstice::app::editor
{
namespace
{
// The page that the browser covers. Close shows it again with its workspace and tab.
struct BrowserReturn
{
    juce::Component::SafePointer<juce::Component> page;
    juce::Component::SafePointer<juce::Component> workspace;
    ui::EditorTab tab { ui::EditorTab::Synth };
};

juce::File toFile(const std::string& path)
{
    return juce::File(juce::String::fromUTF8(path.c_str()));
}

// The preset library uses the normal UTF-8 form of the path as the row ID.
std::string pathId(const std::filesystem::path& path)
{
    return path.lexically_normal().u8string();
}
} // namespace

// #57 supplies the library model, the query, favorites, playlists, audition, and macro playback. Until then, the
// browser loads files, shows them in the file manager, and closes. The other actions have no effect.
void registerPresetBrowser(EditorParts& parts)
{
    if (parts.browser == nullptr)
        return;

    auto back = std::make_shared<BrowserReturn>();

    parts.openPresetBrowser = [&parts, back]
    {
        if (parts.shell.page() == parts.browser)
            return;
        back->page = parts.shell.page();
        back->workspace = parts.shell.workspace();
        back->tab = parts.shell.selectedTab();
        parts.shell.setPage(parts.browser, "PRESETS", nullptr);
        parts.browser->grabKeyboardFocus();
    };

    const auto close = [&parts, back]
    {
        if (parts.shell.page() != parts.browser)
            return;
        parts.shell.setPage(back->page.getComponent(), ui::editorTabName(back->tab), back->workspace.getComponent());
    };

    const auto load = [&parts](const std::string& id)
    {
        // Each load goes through the unsaved check. Cancel keeps the open preset, its edits, and the highlight.
        parts.continueAfterUnsaved(
            [&parts, id]
            {
                const auto result = parts.session.open(std::filesystem::u8path(id));
                if (!result.ok)
                {
                    if (!result.error.empty())
                        parts.showMessage(result.error);
                    else if (!result.diagnostics.empty())
                        parts.showMessage(result.diagnostics.front().message);
                    return;
                }
                parts.wiring.sync();
                if (parts.refresh)
                    parts.refresh();
                parts.wiring.documentReplaced();
            });
    };

    parts.browser->setActionCallback(
        [&parts, close, load](const ui::PresetBrowserPageAction& action)
        {
            std::visit(
                [&parts, &close, &load](const auto& value)
                {
                    using Action = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Action, ui::ClosePresetBrowser>)
                        close();
                    else if constexpr (std::is_same_v<Action, ui::RevealLibrary>)
                    {
                        for (const auto& root : parts.browser->model().library.status.roots)
                            if (root.location == ui::PresetLocation::User && root.state == ui::LibraryRootState::Ready)
                                toFile(root.path).revealToUser();
                    }
                    else if constexpr (std::is_same_v<Action, ui::PresetBrowserAction>)
                        std::visit(
                            [&load](const auto& library)
                            {
                                using LibraryAction = std::decay_t<decltype(library)>;
                                if constexpr (std::is_same_v<LibraryAction, ui::LoadPreset>)
                                    load(library.id);
                                else if constexpr (std::is_same_v<LibraryAction, ui::RevealPreset>)
                                    toFile(library.id).revealToUser();
                            },
                            value);
                },
                action);
        });

    // The highlight follows the open file. A failed or cancelled load leaves it on the open preset.
    parts.modelUpdates.push_back(
        [&parts]
        {
            auto model = parts.browser->model();
            const auto& path = parts.session.path();
            model.library.loadedId = path ? std::optional<std::string>(pathId(*path)) : std::nullopt;
            parts.browser->setModel(std::move(model));
        });
}
} // namespace solstice::app::editor
