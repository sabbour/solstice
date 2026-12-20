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
    // For a candidate prompt, true while the candidate of the prompt still owns the editor. Empty for other prompts.
    auto current = std::make_shared<std::function<bool()>>();

    parts.unsaved.setChoiceCallback(
        [&parts, pending, current](ui::UnsavedChoice choice)
        {
            auto action = std::exchange(*pending, {});
            const auto stillCurrent = std::exchange(*current, {});
            parts.shell.closeModal();
            if (! action)
                return;
            // A prompt for an older candidate must not save or restore a newer document.
            if (stillCurrent && choice != ui::UnsavedChoice::Cancel && !stillCurrent())
            {
                if (parts.log != nullptr)
                    parts.log->write("unsaved_preset", {{ "outcome", "stale-candidate" }});
                return;
            }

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

    parts.continueAfterUnsaved = [&parts, pending, current](std::function<void()> action)
    {
        if (! action)
            return;
        *current = {};
        if (parts.candidate != nullptr && parts.candidate->owns(parts.session))
        {
            // The candidate is a draft and goes first. Save and Discard restore the earlier preset, which then gets
            // its own unsaved check before the action runs.
            if (parts.log != nullptr)
                parts.log->write("unsaved_preset", {{ "outcome", "prompt-candidate" }});
            const auto attachment = parts.candidate->attachment();
            *current = [&parts, attachment] { return parts.candidate->owns(parts.session, attachment); };
            // After a successful Save As, the earlier preset is already back, so only the unsaved check runs.
            *pending = [&parts, attachment, action = std::move(action)]
            {
                if (parts.candidate->owns(parts.session, attachment) && !restoreCandidate(parts))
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
