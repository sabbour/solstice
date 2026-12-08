#include "editor/EditorRegistration.h"

#include <memory>
#include <utility>

namespace solstice::app::editor
{
// The dialog holds one pending action. A new request replaces it, and each choice uses it at most one time.
void registerUnsaved(EditorParts& parts)
{
    auto pending = std::make_shared<std::function<void()>>();

    parts.unsaved.setChoiceCallback(
        [&parts, pending](ui::UnsavedChoice choice)
        {
            auto action = std::exchange(*pending, {});
            parts.shell.closeModal();
            if (! action)
                return;

            switch (choice)
            {
            case ui::UnsavedChoice::Save:
                // saveDocument calls the action only after a successful write.
                if (parts.saveDocument)
                    parts.saveDocument(std::move(action));
                break;
            case ui::UnsavedChoice::Discard:
                action();
                break;
            case ui::UnsavedChoice::Cancel:
                break;
            }
        });

    parts.continueAfterUnsaved = [&parts, pending](std::function<void()> action)
    {
        if (! action)
            return;
        if (! parts.session.unsaved())
        {
            action();
            return;
        }

        *pending = std::move(action);
        parts.shell.showModal(&parts.unsaved, nullptr);
    };
}
} // namespace solstice::app::editor
