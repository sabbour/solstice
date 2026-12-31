#pragma once

#include "../midi/NoteConfiguration.h"

#include "EditorState.h"
#include "LiveOutput.h"
#include "PerformanceConfig.h"
#include "panels/MacroPad.h"
#include "components/PianoKeyboard.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace solstice::editor
{
/** The sound state that the editor shell presents. */
enum class EngineState
{
    Loading,
    Ready,
    Error
};

/**
 * One copyable sound status. Only the message thread writes and reads it.
 * presetBlocked is true when the engine rejected the current preset, so the
 * previous sound continues. detail then gives the reason.
 */
struct EngineStatus
{
    EngineState state { EngineState::Loading };
    std::string text;
    std::string detail;
    bool presetBlocked { false };
};

/** Performance values that do not edit preset bytes. */
enum class PerformanceControl
{
    Macro1,
    Macro2,
    Macro3,
    X,
    Y,
    Master
};

/** Edge of one host automation gesture. */
enum class GestureEdge
{
    Begin,
    Change,
    End
};

/** One processor-independent MPE layout. */
using MpeLayout = midi::NoteConfiguration;

inline constexpr std::size_t engineFeedbackCapacity { 80 };

/** One sound engine that the desktop editor can choose. */
enum class EngineChoice
{
    Solstice,
    Vst3
};

/** One fixed-size, processor-independent note feedback value. */
struct EngineFeedbackNote
{
    std::array<char, 64> sourceId {};
    std::uint64_t voiceId { 0 };
    int channel { 0 };
    int note { 0 };
    int strikeVelocity { 0 };
    int pressure { 0 };
    int pitchBend { 8192 };
    int slide { 64 };
    int liftVelocity { 0 };
    bool active { false };
    bool local { false };
    bool quarterTone { false }; // an editor note that started on the +50 cent row
};

/**
 * The live destination feedback of one editor tick. snapshot is the latest
 * audio publication, with sequence 0 before the first one. current is the
 * stamp of the engine that plays the document on screen, or no value while
 * no such engine plays, for example with a hosted engine or a waiting or
 * rejected compile. A fixed-size value type. It cannot fail.
 */
struct LiveDestinationFeedback
{
    synth::LiveDestinationSnapshot snapshot;
    std::optional<synth::LiveDestinationStamp> current;
};

/** One processor-independent feedback snapshot. */
struct EngineFeedback
{
    std::array<EngineFeedbackNote, engineFeedbackCapacity> notes {};
    std::size_t noteCount { 0 };
    LiveDestinationFeedback destination;
};

/**
 * The message-thread sound boundary for the shared editor.
 *
 * The product that owns the engine keeps it alive for the life of the editor.
 * Every method runs on the JUCE message thread. Implementations report normal
 * failures in CommitResult or EngineStatus. C++ exceptions may propagate for
 * allocation errors.
 */
class EditorEngine
{
public:
    virtual ~EditorEngine() = default;

    /** Copies the last status. It cannot fail. */
    virtual EngineStatus status() const = 0;
    /** Replaces the status callback. The callback must not destroy the engine. */
    virtual void setStatusCallback(
        std::function<void(const EngineStatus&)> callback) = 0;
    /** Sends one complete document commit. A rejected commit returns its reason. */
    virtual CommitResult applyPreset(
        DocumentCommit commit,
        std::vector<std::string> changedFields,
        bool keepLiveValues) = 0;
    /**
     * Sends the file facts of the open document after Save wrote the same
     * bytes to a file. The default does nothing, because the desktop
     * product keeps no document state outside the session.
     */
    virtual void documentSaved(const DocumentCommit&) {}
    /** Repeats the latest blocked commit or engine load. It reports failure in status. */
    virtual void retry() = 0;
    /** Copies current live macro values. It cannot fail. */
    virtual ui::LiveMacros liveMacros() const = 0;
    /** Sets one live control and its automation edge. */
    virtual CommitResult setPerformance(
        PerformanceControl control, double value, GestureEdge edge) = 0;
    /** Stores native note and pad settings without a preset reload. Invalid input returns a reason. */
    virtual CommitResult setPerformanceConfig(const synth::PerformanceConfig&)
    {
        return {false, "Native performance settings are unavailable."};
    }
    /** Copies what the native note tools play now. The default reports no activity. */
    virtual synth::PerformanceActivity performanceActivity() const { return {}; }
    /** Copies the current native settings. The default returns the native defaults. */
    virtual synth::PerformanceConfig performanceConfig() const { return {}; }
    /** Returns true when this product owns a standalone native clock. The default is false. */
    virtual bool standaloneClockAvailable() const { return false; }
    /** Sets standalone BPM without editing the preset. The default reports that the clock is unavailable. */
    virtual CommitResult setStandaloneTempo(double) { return { false, "The standalone clock is unavailable." }; }
    /** Returns a copy of the project clock. An empty value means the engine has no clock selector. */
    virtual std::optional<synth::ClockSettings> projectClock() const { return std::nullopt; }
    /** Changes the project clock without a preset edit. Invalid or unavailable settings return a reason. */
    virtual CommitResult setProjectClock(synth::ClockSettings) { return { false, "The project clock is unavailable." }; }
    /** Sends one piano gesture. An invalid gesture returns a reason. */
    virtual CommitResult pianoGesture(
        const ui::PianoGestureAction& action) = 0;
    /** Stops editor and engine notes. It cannot fail. */
    virtual void resetNotes() = 0;
    /**
     * Ends each open performance gesture and releases the piano notes that
     * the editor holds. Other notes and effect tails continue. A window calls
     * it before it closes. The default does nothing, because the desktop
     * window closes only when the application stops. It cannot fail.
     */
    virtual void releaseInput() noexcept {}
    /** Copies bounded MIDI feedback. It cannot fail. */
    virtual EngineFeedback feedback() const = 0;
    /** Copies the latest output snapshot, or an empty snapshot. */
    virtual synth::LiveOutputSnapshot output() const = 0;
    /**
     * Copies the latest source traces of the native engine into out. Returns
     * false and leaves out unchanged when the engine has no traces, for
     * example a hosted engine. The default returns false.
     */
    virtual bool sourceOutput(synth::LiveSourceSnapshot&) const { return false; }
    /** Copies the active MPE layout. It cannot fail. */
    virtual MpeLayout mpe() const = 0;
    /** Stores one MPE layout and returns an engine failure. */
    virtual CommitResult setMpe(const MpeLayout& layout) = 0;
    /** Returns the stored native tuning with its resolved cents. An engine without tuning returns Standard. It cannot fail. */
    virtual synth::TuningSettings tuning() const { return {}; }
    /**
     * Stores the native tuning for new strikes and returns an engine failure.
     * Invalid values fail and keep the stored tuning. An engine without tuning ignores it.
     */
    virtual CommitResult setTuning(const synth::TuningSettings&) { return {}; }
    /** Returns the current engine generation. It cannot fail. */
    virtual std::uint64_t generation() const noexcept = 0;
    /**
     * Returns the live revision of the document shown by the editor. Zero means no external document.
     * No value means an external restore has not reached the editor yet. It cannot fail.
     */
    virtual std::optional<std::uint64_t> documentRevision() const noexcept { return 0; }
    /** Returns the master level from 0 to 1, or no value while the engine has no master control. */
    virtual std::optional<double> masterLevel() const { return std::nullopt; }
    /** Returns the engine text of one master level. Empty text: the editor shows a percent. */
    virtual std::string masterText(double) const { return {}; }
    /** Returns true when new piano notes can start. */
    virtual bool pianoReady() const { return liveMacros().available; }
    /** Returns the active note pitch bend range in semitones. Zero disables bend. */
    virtual int pitchBendRange() const
    {
        const auto input = mpe();
        return input.enabled ? input.notes.memberBend : input.notes.standardBend;
    }
    /**
     * Returns true when the native Solstice synth plays the document. The
     * editor then disables each field that the synth does not read. The
     * default is false, because a hosted engine reads every field.
     */
    virtual bool nativeAudio() const { return false; }
    /**
     * Returns true when the engine applies each Preview edit to the running
     * sound before the edit is stored. The default is false: the engine gets
     * only stored edits.
     */
    virtual bool livePreview() const { return false; }
    /**
     * Returns the engine that plays the document, or the engine that loads
     * while a change runs. The default is Solstice, because a product with one
     * engine plays only Solstice. It cannot fail.
     */
    virtual EngineChoice engineChoice() const { return EngineChoice::Solstice; }
    /**
     * Starts a change to an engine. The open document stays open, and the
     * engine stops the held notes first. Vst3 loads the configured VST3, or
     * opens the VST3 picker when no VST3 is configured. A change to the active
     * ready engine does nothing. Load failures go to the status. The default
     * rejects the change, because a product with one engine cannot switch.
     */
    virtual CommitResult selectEngine(EngineChoice)
    {
        return { false, "This product has one engine." };
    }
    /** Opens the VST3 picker. A selected bundle loads as the VST3 engine. The default does nothing. */
    virtual void chooseVst3() {}
};
} // namespace solstice::editor
