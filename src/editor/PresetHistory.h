#pragma once

#include "PresetSession.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace solstice::editor
{
/**
 * Reversible preset history of one PresetSession. Each document of one
 * session revision is a step. Undo and Redo give an earlier or later step
 * back to the session through PresetSession::restore with the revision of the
 * steps. A New, Open, or Save As gives a new session revision, so it clears
 * the history. Live macros, MASTER, and playback change no document, so they
 * add no step.
 *
 * EditorController owns the history and the session. Every call runs on the JUCE
 * message thread. The history keeps shared document snapshots. It keeps at
 * most depth steps for undo and drops the oldest. A failed restore leaves the
 * session and the history unchanged. Allocation can throw an exception.
 */
class PresetHistory
{
public:
    /** Starts with no steps. A depth of zero keeps one step. */
    explicit PresetHistory(std::size_t depth = 100);

    /**
     * Records the current session state. Call it after each change that the
     * app shows. A new session revision clears the history. A new document of
     * the same revision becomes one undo step and clears the redo steps. The
     * document of the last undo or redo records nothing.
     */
    void observe(const PresetSession& session);
    /** Returns true if an undo step exists for the current revision. */
    [[nodiscard]] bool canUndo() const noexcept;
    /** Returns true if a redo step exists for the current revision. */
    [[nodiscard]] bool canRedo() const noexcept;
    /** Returns the session revision of the steps. */
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    /**
     * Observes the session, then gives the document before the last edit back
     * to it. Without an undo step it returns an error.
     */
    PresetSessionResult undo(PresetSession& session);
    /**
     * Observes the session, then gives the document of the last undo back to
     * it. Without a redo step it returns an error.
     */
    PresetSessionResult redo(PresetSession& session);

private:
    using Document = std::shared_ptr<const preset::PresetDocument>;

    PresetSessionResult move(PresetSession& session, std::vector<Document>& from, std::vector<Document>& to);

    std::size_t depth_;
    bool started_ { false };
    std::uint64_t revision_ { 0 };
    Document current_;
    std::vector<Document> undo_;
    std::vector<Document> redo_;
};
} // namespace solstice::editor
