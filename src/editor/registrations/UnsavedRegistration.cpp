#include "registrations/EditorRegistration.h"

#include <memory>
#include <utility>

namespace solstice::editor
{
bool restoreCandidate(EditorParts& parts)
{
    if (parts.candidate == nullptr || !parts.candidate->restore(parts.session).ok)
        return false;
    parts.wiring.sync();
    if (parts.refresh)
        parts.refresh();
    parts.wiring.documentReplaced();
    return true;
}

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
                if (parts.log != nullptr)
                    parts.log->write("unsaved_preset", {{ "outcome", "save" }});
                // saveDocument calls the action only after a successful write.
                if (parts.saveDocument)
                    parts.saveDocument(std::move(action));
                break;
            case ui::UnsavedChoice::Discard:
                if (parts.log != nullptr)
                    parts.log->write("unsaved_preset", {{ "outcome", "discard" }});
                action();
                break;
            case ui::UnsavedChoice::Cancel:
                if (parts.log != nullptr)
                    parts.log->write("unsaved_preset", {{ "outcome", "cancel" }});
                break;
            }
        });

    parts.continueAfterUnsaved = [&parts, pending](std::function<void()> action)
    {
        if (! action)
            return;
        if (parts.candidate != nullptr && parts.candidate->owns(parts.session))
        {
            // The candidate is a draft and goes first. Save and Discard restore the earlier preset, which then gets
            // its own unsaved check before the action runs.
            if (parts.log != nullptr)
                parts.log->write("unsaved_preset", {{ "outcome", "prompt-candidate" }});
            *pending = [&parts, action = std::move(action)]
            {
                if (parts.candidate->owns(parts.session) && !restoreCandidate(parts))
                    return;
                parts.continueAfterUnsaved(action);
            };
            parts.shell.showModal(&parts.unsaved, nullptr);
            return;
        }
        if (! parts.session.unsaved())
        {
            if (parts.log != nullptr)
                parts.log->write("unsaved_preset", {{ "outcome", "proceed" }});
            action();
            return;
        }

        if (parts.log != nullptr)
            parts.log->write("unsaved_preset", {{ "outcome", "prompt" }});
        *pending = std::move(action);
        parts.shell.showModal(&parts.unsaved, nullptr);
    };
}
} // namespace solstice::editor
