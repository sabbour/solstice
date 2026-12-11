#include "PresetHistory.h"

#include <algorithm>

namespace solstice::editor
{
PresetHistory::PresetHistory(std::size_t depth) : depth_(std::max<std::size_t>(depth, 1))
{
}

void PresetHistory::observe(const PresetSession& session)
{
    const auto document = session.document();
    if (!started_ || session.revision() != revision_)
    {
        started_ = true;
        revision_ = session.revision();
        current_ = document;
        undo_.clear();
        redo_.clear();
        return;
    }

    if (document == current_)
        return;

    undo_.push_back(current_);
    if (undo_.size() > depth_)
        undo_.erase(undo_.begin());
    redo_.clear();
    current_ = document;
}

bool PresetHistory::canUndo() const noexcept
{
    return !undo_.empty();
}

bool PresetHistory::canRedo() const noexcept
{
    return !redo_.empty();
}

PresetSessionResult PresetHistory::undo(PresetSession& session)
{
    observe(session);
    return move(session, undo_, redo_);
}

PresetSessionResult PresetHistory::redo(PresetSession& session)
{
    observe(session);
    return move(session, redo_, undo_);
}

PresetSessionResult PresetHistory::move(PresetSession& session, std::vector<Document>& from, std::vector<Document>& to)
{
    if (from.empty())
        return { false, "There is no edit to restore.", {} };

    auto result = session.restore(revision_, from.back());
    if (!result.ok)
        return result;

    to.push_back(current_);
    current_ = from.back();
    from.pop_back();
    return result;
}
} // namespace solstice::editor
