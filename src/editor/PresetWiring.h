#pragma once

#include "EditorEngine.h"
#include "EditorViewState.h"
#include "EffectChainFile.h"
#include "EffectPreset.h"
#include "PresetSession.h"

#include "InstrumentCatalog.h"
#include "StructureProjection.h"
#include "WavetableCatalog.h"
#include "panels/SynthPage.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace solstice::editor
{
/**
 * Result of one edit request. The value owns its error text and warnings.
 * The caller receives it on the JUCE message thread.
 */
struct PresetWiringResult
{
    bool changed = false;
    std::string error;
    std::vector<preset::PlanResult::Warning> warnings;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

/**
 * Returns the text that tells the user about plan warnings, one warning on
 * each line. A missing-destination warning names its routes. No warning gives
 * an empty string. Any thread can call it. Allocation can throw an exception.
 */
std::string presetWarningText(const std::vector<preset::PlanResult::Warning>& warnings);

/**
 * Maps editor actions to PresetSession and the product engine.
 * EditorController owns this object, the session, and the state. The product
 * keeps the engine alive for this object's lifetime. Calls run on the JUCE
 * message thread. Invalid actions return an error and change no bytes.
 */
class PresetWiring
{
public:
    PresetWiring(PresetSession& session,
                 EditorViewState& editorState,
                 EditorEngine& engine);
    PresetWiring(PresetSession& session,
                 EditorViewState& editorState,
                 std::unique_ptr<EditorEngine> engine);
    ~PresetWiring() = default;

    /**
     * Projects the current document into the editor state. If the preset
     * accepts no edits, each field is locked and gets the play-only notice.
     * If the engine plays the native Solstice synth, each field that the
     * synth does not read is locked and gets the unsupported notice.
     * Allocation can throw an exception.
     */
    void sync();
    /**
     * Sets the function that adds PRISM marks to the projected fields at the
     * end of each sync. EditorController gives the open candidate. An empty
     * function adds no mark. Call it on the message thread.
     */
    void setFieldMarks(std::function<void(ui::ControlValues&)> marks) { marks_ = std::move(marks); }
    /**
     * Calls sync when the engine changed between the native synth and a
     * hosted engine since the last sync. Returns true if it called sync.
     * Allocation can throw an exception.
     */
    bool syncAudioEngine();
    /**
     * Handles one document control. Cancel makes no edit. Preview makes no
     * edit. If the engine has live preview, Preview sends the edited document
     * to the engine without a store.
     */
    [[nodiscard]] PresetWiringResult control(const ui::ControlEvent& event);
    /**
     * Handles one SYNTH or lower workspace edit. A schema ID goes to control.
     * "Source N Type" sends each of the four source types to the source type
     * planner, which blocks each Sampler and Granular transition. A "route.N"
     * ID changes or removes a Mod Matrix connection: ".weight", ".source",
     * ".destination", or ".delete". A "keytracking.N" NodeEvent adds, moves,
     * or removes a Keytracking point. An "expression.<block>" NodeEvent adds,
     * moves, or removes an MPE Expression point, with graph space mapped to
     * the stored range of the curve. A move keeps the stored token of an axis
     * that it does not change. Preview and Cancel make no edit. A change
     * of a source or a destination adds the new connection, removes the old
     * one, and sets the old weight. Each of these steps is one undo step.
     */
    [[nodiscard]] PresetWiringResult synth(const ui::SynthPageAction& action);
    /**
     * Sets the wavetables that the content selector lists, and projects the
     * document again. Call it on the message thread. Allocation can throw an
     * exception.
     */
    void setWavetables(std::vector<WavetableEntry> wavetables);
    /**
     * Sets the local sample instruments that the content selector lists for a
     * Sampler or Granular source, and projects the document again. Call it on
     * the message thread. Allocation can throw an exception.
     */
    void setInstruments(std::vector<InstrumentEntry> instruments);
    /**
     * Sets the user content folders that the content browser shows, and
     * projects the document again. Call it on the message thread. Allocation
     * can throw an exception.
     */
    void setUserContentFolders(std::filesystem::path wavetables, std::filesystem::path instruments);
    /** Returns the wavetables of the last setWavetables call. */
    [[nodiscard]] const std::vector<WavetableEntry>& wavetables() const noexcept { return wavetables_; }
    /** Returns the instruments of the last setInstruments call. */
    [[nodiscard]] const std::vector<InstrumentEntry>& instruments() const noexcept { return instruments_; }
    /** Returns the document text behind the structural choices of the last projection. */
    [[nodiscard]] const StructureChoices& structureChoices() const noexcept { return choices_; }
    /**
     * Loads the wavetable at a content index into a source. source is 0 for
     * Source 1. A content index outside the list returns an error. Call it on
     * the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult contentChoice(int source, int content);
    /**
     * Loads the sample instrument at an instrument index into a source.
     * source is 0 for Source 1. An index outside the list returns an error.
     * The stored instrument of the source returns changed false. Another
     * instrument with no local file returns an error. Call it on the message
     * thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult instrumentChoice(int source, int instrument);
    /**
     * Returns the warnings of a source type change without a change to the
     * document. Source numbers are one-based. A plan that is not valid
     * returns its error. Call it on the message thread.
     */
    [[nodiscard]] PresetWiringResult previewSourceType(std::size_t source, preset::SourceType type) const;
    /**
     * Replaces the source and destination of one connection. index is the
     * connection index in the current document. It adds the new connection,
     * removes the old one, and sets the old weight on the new one. The same
     * pair returns changed false. A pair that the preset has returns an
     * error. Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult replaceConnection(std::size_t index, std::string source,
                                                       std::string destination);
    /**
     * Adds a connection or changes the weight of the connection with the same
     * source and destination. weight is the stored value, -2 to 2. No weight
     * keeps the native weight of a new connection and leaves an existing one.
     * An existing pair without a weight returns changed false. Call it on the
     * message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult setConnection(std::string source, std::string destination,
                                                   std::optional<double> weight);
    /** Returns the index of the connection with a source and destination in the current document, or no value. */
    [[nodiscard]] std::optional<std::size_t> findConnection(const std::string& source,
                                                            const std::string& destination) const;
    /**
     * Sends one live macro action without a document edit. An action from an
     * old session or host generation returns an error and is not sent.
     */
    [[nodiscard]] PresetWiringResult macro(const ui::MacroAction& action);
    /**
     * Sets the weight of one modulation matrix connection through
     * planModMatrixWeight and reloads the host with the new readback field.
     * index is the connection index in the document. revision is the session
     * revision that the caller read the index from. weight is the stored value,
     * -2 to 2. A value outside that range is clamped. The caller converts the
     * shown amount with preset::routeDestinationField. A different revision returns an error, because the index can
     * name a different connection. A read-only session or a failed plan
     * returns an error and keeps the document. Call it on the message thread.
     * Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult connectionWeight(
        std::size_t index, std::uint64_t revision, double weight);
    /**
     * Moves one node of the transfer function of connection index. x and y
     * are the stored node values. An end node keeps its stored x, so only y
     * changes. A Preview plays the move when live preview is on and keeps the
     * document. A Cancel plays the stored bytes again. A Commit writes the
     * move as one undo step. The revision, read-only, and plan rules are the
     * same as connectionWeight. Call it on the message thread. Allocation can
     * throw an exception.
     */
    [[nodiscard]] PresetWiringResult connectionNode(
        std::size_t index, std::uint64_t revision, std::size_t node, double x, double y,
        ui::ControlGesture gesture = ui::ControlGesture::Commit);
    /**
     * Sets the bend of the transfer function segment that starts at node,
     * from -1 to 1, through planModMatrixNodeCoef. A Preview plays the bend
     * when live preview is on and keeps the document. A Cancel plays the
     * stored bytes again. A Commit writes the bend as one undo step. A bend
     * on the last node returns an error. The revision, read-only, and plan
     * rules are the same as connectionWeight. Call it on the message thread.
     * Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult connectionBend(
        std::size_t index, std::uint64_t revision, std::size_t node, double bend, ui::ControlGesture gesture);
    /**
     * Adds one inner node with the stored values x and y to the transfer
     * function of connection index through planModMatrixNodeAdd. The rules
     * are the same as connectionWeight. Call it on the message thread.
     * Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult connectionNodeAdd(
        std::size_t index, std::uint64_t revision, double x, double y);
    /**
     * Removes one inner node of the transfer function of connection index
     * through planModMatrixNodeRemove. An end node stays and returns an error.
     * The rules are the same as connectionWeight. Call it on the message
     * thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult connectionNodeRemove(
        std::size_t index, std::uint64_t revision, std::size_t node);
    /**
     * Sets the transfer function of connection index back to the straight
     * line from (0,0) to (1,1) through planModMatrixCurveReset, as one undo
     * step. Only the curve spans change. A straight curve writes nothing.
     * Unknown curve bytes or a stale revision return an error and write
     * nothing. Call it on the message thread. Allocation can throw an
     * exception.
     */
    [[nodiscard]] PresetWiringResult connectionCurveReset(std::size_t index, std::uint64_t revision);
    /**
     * Returns the NODE tags of the transfer function of connection index,
     * one tag on each line in curve order, with their stored values. The text
     * has no source, destination, or weight. A read-only preset gives the
     * text too. A stale revision or a missing connection gives no value.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] std::optional<std::string> connectionCurveText(std::size_t index, std::uint64_t revision) const;
    /** Rechecks the selected route, revision and generation. False means stale or missing. Call on the message thread. */
    [[nodiscard]] bool selectedRouteCurve(const ui::RouteCurveFileAction& action) const;
    /** Exports the selected route as a standalone curve. A stale route or invalid curve gives no value. */
    [[nodiscard]] std::optional<std::string> exportRouteCurve(const ui::RouteCurveFileAction& action) const;
    /** Imports one standalone curve to the selected route in one undo step. Invalid or stale input writes nothing. */
    [[nodiscard]] PresetWiringResult importRouteCurve(const ui::RouteCurveFileAction& action, const std::string& bytes);
    /** Rechecks a stored Expression slot, revision and generation. Call on the message thread. */
    [[nodiscard]] bool selectedExpressionCurve(const ui::ExpressionCurveFileAction& action) const;
    /** Saves the selected Expression slot, including in a read-only preset. Stale or invalid data gives no value. */
    [[nodiscard]] std::optional<std::string> exportExpressionCurve(const ui::ExpressionCurveFileAction& action) const;
    /** Loads a standalone curve in one undo step. Stale, locked or invalid input writes nothing. */
    [[nodiscard]] PresetWiringResult importExpressionCurve(const ui::ExpressionCurveFileAction& action,
        const std::string& bytes);
    /** Loads one lane (1 or 2) on the message thread in one undo step. No input is retained.
     * Invalid, stale or read-only targets return an error without an edit. Allocation errors propagate. */
    [[nodiscard]] PresetWiringResult loadMultiMod(std::size_t instance, std::uint64_t generation,
        std::string bytes);
    /**
     * Returns the current document generation of the session.
     * Structural edit calls pass this value so stale actions after undo,
     * redo, or document replacement do nothing. Call it on the message thread.
     */
    [[nodiscard]] std::uint64_t documentGeneration() const noexcept;
    /**
     * Changes one effect slot type and reloads the host.
     * Slot numbers are one-based. A stale documentGeneration returns an error.
     * Warnings include missing-destination when routes point to removed fields.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult effectType(
        std::size_t slot, preset::EffectType type, std::uint64_t documentGeneration);
    /**
     * Applies one parsed standalone chain through the atomic owned-slot plan. A stale generation,
     * read-only preset, incompatible routing, or invalid field leaves the document unchanged.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult effectChainLoad(
        const preset::EffectChainFile& chain, std::uint64_t documentGeneration);
    /**
     * Loads one standalone effect into the same type of one-based slot. Stale, read-only, invalid or cross-type
     * requests write nothing. Target power stays unchanged. Call it on the message thread. Allocation can throw.
     */
    [[nodiscard]] PresetWiringResult effectPresetLoad(std::size_t slot, const preset::EffectPreset& effect,
        std::uint64_t documentGeneration);
    /**
     * Moves an effect to an empty slot or swaps it with an occupied slot.
     * Slot numbers are one-based. A stale documentGeneration returns an error.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult effectMove(
        std::size_t fromSlot, std::size_t toSlot, std::uint64_t documentGeneration);
    /**
     * Adds one modulation connection in native destination order and reloads the host.
     * A weight writes the stored value, -2 to 2, in the same edit, so the add is one undo
     * step and one reload. No weight writes the native weight 1.0.
     * A duplicate pair returns changed false without reload. A stale documentGeneration
     * returns an error. Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult addConnection(std::string source, std::string destination,
        std::uint64_t documentGeneration, std::optional<double> weight = std::nullopt);
    /**
     * Removes one modulation connection by index and reloads the host.
     * A stale documentGeneration returns an error. Call it on the message thread.
     * Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult removeConnection(
        std::size_t connectionIndex, std::uint64_t documentGeneration);
    /**
     * Changes the type of one source through the source type planner and
     * reloads the host. The planner changes only between Wavetable and Noise
     * and returns an error for each Sampler and Granular transition.
     * Source numbers are one-based. A stale documentGeneration returns an error.
     * Warnings include settings-reset and missing-destination.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult sourceType(
        std::size_t source, preset::SourceType type, std::uint64_t documentGeneration);
    /**
     * Sets the wavetable ID and optional name for one source and reloads the host.
     * Source numbers are one-based. A stale documentGeneration returns an error.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult wavetableChoice(
        std::size_t source, std::string id, std::optional<std::string> name,
        std::uint64_t documentGeneration);
    /**
     * Adds one Keytracking point in pitch order and reloads the host.
     * Curve numbers are one-based. A stale documentGeneration returns an error.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult addKeytrackingPoint(
        std::size_t curve, std::string pitch, std::string amount,
        std::uint64_t documentGeneration);
    /**
     * Moves one interior Keytracking point and reloads the host.
     * Curve numbers are one-based and point indexes are zero-based.
     * A stale documentGeneration returns an error.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult moveKeytrackingPoint(
        std::size_t curve, std::size_t point, std::string pitch, std::string amount,
        std::uint64_t documentGeneration);
    /**
     * Removes one interior Keytracking point and reloads the host.
     * Curve numbers are one-based and point indexes are zero-based.
     * A stale documentGeneration returns an error.
     * Call it on the message thread. Allocation can throw an exception.
     */
    [[nodiscard]] PresetWiringResult removeKeytrackingPoint(
        std::size_t curve, std::size_t point, std::uint64_t documentGeneration);
    /**
     * Publishes a new or opened document. It cancels live gestures and reloads
     * the host without restoring the old live values.
     */
    void documentReplaced(bool preserveLiveValues = false);
    /** Sends the path, source, and saved digest to the engine after Save wrote the open bytes. */
    void documentSaved();

private:
    struct MacroGesture
    {
        std::uint64_t sessionRevision = 0;
        std::uint64_t engineGeneration = 0;
    };

    bool macroTagsCurrent(const MacroGesture& tags) const;
    void clearMacroGestures();
    DocumentCommit currentCommit() const;
    std::string publish(
        const preset::PlanResult& plan,
        bool keepLiveValues);
    PresetWiringResult preview(const preset::PlanResult& plan);
    PresetWiringResult cancelPreview(const std::string& field);
    PresetWiringResult connectionPlan(std::uint64_t revision, const preset::PlanResult& plan);
    bool previews(ui::ControlGesture gesture) const;
    PresetWiringResult applyStructuralPlan(
        std::uint64_t documentGeneration,
        const preset::PlanResult& plan);
    PresetWiringResult effectSetting(const ui::ControlEvent& event);
    PresetWiringResult route(const ui::ControlEvent& event);
    PresetWiringResult keytracking(const ui::NodeEvent& event);
    PresetWiringResult expression(const ui::NodeEvent& event);
    PresetSession& session_;
    EditorViewState& editorState_;
    std::unique_ptr<EditorEngine> ownedEngine_;
    EditorEngine& engine_;
    std::vector<WavetableEntry> wavetables_;
    std::vector<InstrumentEntry> instruments_;
    std::filesystem::path userWavetables_;
    std::filesystem::path userInstruments_;
    StructureChoices choices_;
    std::array<std::uint64_t, ui::liveMacroCount> macroActive_ {};
    std::array<std::uint64_t, ui::liveMacroCount> macroBlocked_ {};
    std::array<MacroGesture, ui::liveMacroCount> macroTags_ {};
    // True after a Preview sent a document that the session does not store.
    bool previewPublished_ { false };
    bool nativeAudioShown_ { false };
    std::vector<std::string> heardKeys_;
    std::vector<std::string> heard_;
    std::function<void(ui::ControlValues&)> marks_;
};

/**
 * Converts a host MIDI snapshot into one per-note piano view model.
 * The owner calls it on the message thread and keeps it after UI creation.
 * It owns no host resource. The mapping keeps Lift marks for 200 ms.
 * A note that the last frame did not show as held has attack set for one
 * frame.
 * Allocation can throw an exception.
 */
class PianoFeedbackMapper
{
public:
    /** Uses a caller clock in milliseconds for deterministic tests. */
    explicit PianoFeedbackMapper(std::function<double()> clock = {});
    /** Maps one host snapshot. The returned list is owned by the caller. */
    [[nodiscard]] std::vector<ui::PianoNoteFeedback> map(
        const EngineFeedback& snapshot,
        int bendRange);
    /** Clears retained Lift marks. */
    void clear();
    /**
     * Starts the feedback again after the piano was hidden. It calls read
     * once and discards the snapshot, so the source drops the notes that
     * ended while the piano was hidden. It also clears the retained Lift
     * marks. The next map call shows only the notes that are still held.
     * Call it on the message thread. An exception from read passes to the
     * caller.
     */
    void resume(const std::function<EngineFeedback()>& read);

private:
    struct ReleasedNote
    {
        ui::PianoNoteFeedback note;
        double releasedAt = 0.0;
    };

    double now() const;

    std::function<double()> clock_;
    std::map<std::string, ReleasedNote> released_;
    std::set<std::string> active_; // the held notes of the last frame
};
} // namespace solstice::editor
