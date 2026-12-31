#include "PluginEditorEngine.h"

#include "EditorController.h"
#include "LiveOutput.h"
#include "Preset.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <optional>
#include <utility>

namespace solstice::plugin
{
namespace
{
constexpr std::uint8_t noteOff = 0x80;
constexpr int defaultReleaseVelocity = 64;
constexpr std::uint8_t noteOn = 0x90;
constexpr std::uint8_t controlChange = 0xB0;
constexpr std::uint8_t channelPressure = 0xD0;
constexpr std::uint8_t pitchBend = 0xE0;
constexpr int slideController = 74;

std::size_t performanceIndex (const editor::PerformanceControl control)
{
    return static_cast<std::size_t> (control);
}

PluginDocumentSource pluginSource (const editor::PresetSource source)
{
    switch (source)
    {
    case editor::PresetSource::UserFile:
        return PluginDocumentSource::UserFile;
    case editor::PresetSource::FactoryLibrary:
        return PluginDocumentSource::Factory;
    case editor::PresetSource::Draft:
        break;
    }
    return PluginDocumentSource::Draft;
}

editor::PresetSource editorSource (const PluginDocumentSource source)
{
    switch (source)
    {
    case PluginDocumentSource::UserFile:
        return editor::PresetSource::UserFile;
    case PluginDocumentSource::Factory:
        return editor::PresetSource::FactoryLibrary;
    case PluginDocumentSource::Draft:
        break;
    }
    return editor::PresetSource::Draft;
}

void setSource (editor::EngineFeedbackNote& note, const bool local)
{
    const char* const text = local ? "solstice.piano" : "host";
    note.sourceId = {};
    std::memcpy (note.sourceId.data(), text, std::strlen (text));
    note.local = local;
}
} // namespace

PluginEditorEngine::PluginEditorEngine (SolsticeAudioProcessor& processor)
    : processor_ (processor),
      restoreCount_ (processor.stateRestoreCount()),
      output_ (std::make_unique<synth::LiveOutputSnapshot>())
{
    updateStatus();
    startTimerHz (5);
}

PluginEditorEngine::~PluginEditorEngine()
{
    stopTimer();
    endGestures();
}

void PluginEditorEngine::endGestures() noexcept
{
    for (std::size_t index = 0; index < gestureActive_.size(); ++index)
    {
        if (! gestureActive_[index])
            continue;
        gestureActive_[index] = false;
        processor_.performanceParameter (index).endChangeGesture();
    }
}

editor::EngineStatus PluginEditorEngine::status() const
{
    return status_;
}

void PluginEditorEngine::setStatusCallback (
    std::function<void (const editor::EngineStatus&)> callback)
{
    statusCallback_ = std::move (callback);
    updateStatus();
    if (statusCallback_)
        statusCallback_ (status_);
}

editor::CommitResult PluginEditorEngine::applyPreset (
    editor::DocumentCommit commit,
    std::vector<std::string>,
    const bool keepLiveValues)
{
    if (commit.document == nullptr || commit.document->bytes() == nullptr)
        return {false, "The preset document is unavailable."};
    PluginDocument document;
    if (commit.path)
        document.path = commit.path->u8string();
    document.source = commit.path ? pluginSource (commit.source)
                                  : PluginDocumentSource::Draft;
    document.savedDigest = commit.savedDigest.value_or (std::string {});
    const auto revision = processor_.setDocument (
        *commit.document->bytes(), std::move (document),
        keepLiveValues, shownRevision_);
    // A host restore came first. The timer shows the restored state, so the restore wins.
    if (! revision)
        return {false, {}};
    if (*revision == shownRevision_)
        return {};
    shownRevision_ = *revision;
    updateStatus();
    if (statusCallback_)
        statusCallback_ (status_);
    return {};
}

void PluginEditorEngine::documentSaved (const editor::DocumentCommit& commit)
{
    // The bytes did not change, so the processor stores only the new file facts and compiles nothing.
    static_cast<void> (applyPreset (commit, {}, true));
}

void PluginEditorEngine::retry()
{
    static_cast<void> (processor_.retryPreset());
    updateStatus();
    if (statusCallback_)
        statusCallback_ (status_);
}

ui::LiveMacros PluginEditorEngine::liveMacros() const
{
    ui::LiveMacros result;
    for (std::size_t index = 0; index < result.values.size(); ++index)
        result.values[index] =
            processor_.performanceParameter (index).get();
    result.available = true;
    return result;
}

editor::CommitResult PluginEditorEngine::setPerformance (
    const editor::PerformanceControl control,
    const double value,
    const editor::GestureEdge edge)
{
    const auto index = performanceIndex (control);
    if (index >= gestureActive_.size() || ! std::isfinite (value))
        return {false, "The performance value is invalid."};
    auto& parameter = processor_.performanceParameter (index);
    if (edge == editor::GestureEdge::Begin && ! gestureActive_[index])
    {
        parameter.beginChangeGesture();
        gestureActive_[index] = true;
    }
    parameter.setValueNotifyingHost (
        static_cast<float> (std::clamp (value, 0.0, 1.0)));
    if (edge == editor::GestureEdge::End && gestureActive_[index])
    {
        parameter.endChangeGesture();
        gestureActive_[index] = false;
    }
    return {};
}

editor::CommitResult PluginEditorEngine::setPerformanceConfig (const synth::PerformanceConfig& config)
{
    if (! processor_.setPerformanceConfig (config))
        return {false, "The native performance settings are invalid."};
    return {};
}

synth::PerformanceConfig PluginEditorEngine::performanceConfig() const
{
    return processor_.performanceConfig();
}

std::optional<synth::ClockSettings> PluginEditorEngine::projectClock() const
{
    return processor_.clockSettings();
}

editor::CommitResult PluginEditorEngine::setProjectClock (const synth::ClockSettings settings)
{
    if (! processor_.setClockSettings (settings))
        return {false, "The user tempo is not valid."};
    return {};
}

int PluginEditorEngine::allocateChannel() const
{
    const auto layout = processor_.mpeLayout();
    const auto standard = layout.mode == PluginMpeMode::Standard;
    const auto members = standard ? 16 : std::clamp (layout.memberChannels, 1, 15);
    const auto lower = layout.mode == PluginMpeMode::Lower;
    const auto channelAt = [&] (const int index)
    {
        return standard ? 1 + index : lower ? 2 + index : 15 - index;
    };
    // The played DAW MIDI tells which channels a DAW note holds. A pitch bend on such a channel bends that note too.
    drainMidi();
    for (int index = 0; index < members; ++index)
    {
        const auto channel = channelAt (index);
        const auto used = std::any_of (
            pianoVoices_.begin(), pianoVoices_.end(),
            [channel] (const auto& voice)
            { return voice.second.first == channel; });
        const auto& daw = velocity_[0][static_cast<std::size_t> (channel - 1)];
        const auto dawHeld = std::any_of (
            daw.begin(), daw.end(), [] (const std::uint8_t velocity) { return velocity != 0; });
        if (! used && ! dawHeld)
            return channel;
    }
    // A busy channel would let the new contact bend a held note, so the start has no channel.
    return 0;
}

bool PluginEditorEngine::sendLocal (
    const std::uint8_t status, const int data1, const int data2,
    const bool quarterToneOffset)
{
    PluginMidiEvent event;
    event.bytes = {
        status,
        static_cast<std::uint8_t> (std::clamp (data1, 0, 127)),
        static_cast<std::uint8_t> (std::clamp (data2, 0, 127))};
    event.size = (status & 0xF0) == channelPressure ? 2 : 3;
    event.local = true;
    event.quarterToneOffset = quarterToneOffset;
    return processor_.queueLocalMidi (event);
}

editor::CommitResult PluginEditorEngine::pianoGesture (
    const ui::PianoGestureAction& action)
{
    if (action.note < 0 || action.note > 127)
        return {false, "The piano note is invalid."};
    const auto found = pianoVoices_.find (action.pointer);
    if (action.phase == ui::PianoGesturePhase::Start)
    {
        if (found != pianoVoices_.end() || ! pianoReady())
            return {};
    }
    else if (found == pianoVoices_.end())
        return {};

    const auto channel = found != pianoVoices_.end()
        ? found->second.first
        : allocateChannel();
    // Without a free channel, the contact stays silent until its release.
    if (channel == 0)
        return {};
    const auto status = [channel] (const std::uint8_t kind)
    {
        return static_cast<std::uint8_t> (kind | (channel - 1));
    };
    if (action.phase == ui::PianoGesturePhase::End)
    {
        const auto note = found->second.second;
        if (! sendLocal (status (noteOff), note, action.lift))
            processor_.stopLocalNote (channel, note, action.lift);
        pianoVoices_.erase (found);
        return {};
    }

    const auto range = pitchBendRange();
    const auto bend = range == 0 ? 8192 : static_cast<int> (std::lround (
        8192.0 + action.glide / range * 8192.0));
    const auto clampedBend = std::clamp (bend, 0, 16383);
    auto sent = sendLocal (
        status (pitchBend), clampedBend & 0x7F, clampedBend >> 7);
    sent = sendLocal (status (channelPressure), action.press, 0) && sent;
    sent = sendLocal (
        status (controlChange), slideController, action.slide) && sent;
    if (action.phase == ui::PianoGesturePhase::Start)
    {
        if (! sendLocal (status (noteOn), action.note,
                         std::clamp (action.strike, 1, 127),
                         action.quarterTone))
            return {false, "The piano note did not start."};
        pianoVoices_[action.pointer] = {channel, action.note};
    }
    return sent ? editor::CommitResult {}
                : editor::CommitResult {false, "The piano gesture did not play."};
}

void PluginEditorEngine::resetNotes()
{
    pianoVoices_.clear();
    processor_.stopNotes();
    drainMidi();
    for (auto& source : velocity_)
        for (auto& channel : source)
            channel.fill (0);
    released_.clear();
}

void PluginEditorEngine::releaseInput() noexcept
{
    endGestures();
    auto config = processor_.performanceConfig();
    for (auto& pad : config.pads)
        pad.contact = false;
    (void) processor_.setPerformanceConfig (config);
    for (const auto& [pointer, voice] : pianoVoices_)
        if (! sendLocal (
                static_cast<std::uint8_t> (noteOff | (voice.first - 1)),
                voice.second, defaultReleaseVelocity))
            processor_.stopLocalNote (
                voice.first, voice.second, defaultReleaseVelocity);
    pianoVoices_.clear();
}

void PluginEditorEngine::drainMidi() const
{
    std::array<PluginMidiEvent, 256> events;
    for (;;)
    {
        bool overflow = false;
        const auto count = processor_.readPlayedMidi (
            events.data(), events.size(), overflow);
        // A dropped Note Off would keep a key down, so an overflow clears the held notes.
        if (overflow)
            for (auto& source : velocity_)
                for (auto& channel : source)
                    channel.fill (0);
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto& event = events[index];
            const auto kind = event.bytes[0] & 0xF0;
            const auto channel =
                static_cast<std::size_t> (event.bytes[0] & 0x0F);
            const auto data1 = event.bytes[1];
            const auto data2 = event.bytes[2];
            auto& state = channels_[channel];
            const auto owner = event.local ? std::size_t {1}
                                           : std::size_t {0};
            if (kind == noteOn && data2 > 0 && event.size == 3)
            {
                velocity_[owner][channel][data1] = data2;
                // The played note-on carries its own offset, so a release that the audio thread played first keeps the old one.
                if (event.local)
                    raisedChannels_[channel] = event.quarterToneOffset;
            }
            else if ((kind == noteOff || kind == noteOn) && event.size == 3)
            {
                if (velocity_[owner][channel][data1] != 0
                    && released_.size() < editor::engineFeedbackCapacity)
                {
                    editor::EngineFeedbackNote note;
                    setSource (note, event.local);
                    note.voiceId =
                        channel * 128 + data1 + (event.local ? 2048 : 0);
                    note.channel = static_cast<int> (channel) + 1;
                    note.note = data1;
                    note.strikeVelocity = velocity_[owner][channel][data1];
                    note.pitchBend = state.pitchBend;
                    note.slide = state.slide;
                    note.liftVelocity = kind == noteOff ? data2 : 64;
                    note.active = false;
                    note.quarterTone = event.local && raisedChannels_[channel];
                    released_.push_back (note);
                }
                velocity_[owner][channel][data1] = 0;
            }
            else if (kind == channelPressure && event.size >= 2)
                state.pressure = data1;
            else if (kind == pitchBend && event.size == 3)
                state.pitchBend = data1 | (data2 << 7);
            else if (kind == controlChange && data1 == slideController)
                state.slide = data2;
        }
        if (count < events.size())
            return;
    }
}

editor::EngineFeedback PluginEditorEngine::feedback() const
{
    drainMidi();
    editor::EngineFeedback result;
    for (std::size_t owner = 0; owner < velocity_.size(); ++owner)
        for (std::size_t channel = 0;
             channel < velocity_[owner].size();
             ++channel)
            for (std::size_t key = 0;
                 key < velocity_[owner][channel].size();
                 ++key)
            {
                if (velocity_[owner][channel][key] == 0
                    || result.noteCount == result.notes.size())
                    continue;
                auto& note = result.notes[result.noteCount++];
                const auto local = owner == 1;
                setSource (note, local);
                note.voiceId =
                    channel * 128 + key + (local ? 2048 : 0);
                note.channel = static_cast<int> (channel) + 1;
                note.note = static_cast<int> (key);
                note.strikeVelocity = velocity_[owner][channel][key];
                note.pressure = channels_[channel].pressure;
                note.pitchBend = channels_[channel].pitchBend;
                note.slide = channels_[channel].slide;
                note.active = true;
                note.quarterTone = local && raisedChannels_[channel];
            }
    // Held notes come first, so a full array drops an old release and not a sounding note.
    for (const auto& note : released_)
    {
        if (result.noteCount == result.notes.size())
            break;
        result.notes[result.noteCount++] = note;
    }
    released_.clear();
    synth::LiveDestinationSnapshot destination;
    if (processor_.readLiveDestination (destination))
        result.destination.snapshot = destination;
    result.destination.current = processor_.liveDestinationStamp();
    return result;
}

synth::PerformanceActivity PluginEditorEngine::performanceActivity() const
{
    return processor_.performanceActivity();
}

synth::LiveOutputSnapshot PluginEditorEngine::output() const
{
    processor_.readOutput (*output_);
    return *output_;
}

editor::MpeLayout PluginEditorEngine::mpe() const
{
    const auto layout = processor_.mpeLayout();
    return {
        layout.mode != PluginMpeMode::Standard,
        layout.mode == PluginMpeMode::Upper || (layout.mode == PluginMpeMode::Standard && layout.standardUpperZone),
        layout.memberChannels, layout.notes};
}

editor::CommitResult PluginEditorEngine::setMpe (
    const editor::MpeLayout& layout)
{
    PluginMpeLayout value;
    value.mode = ! layout.enabled ? PluginMpeMode::Standard
        : layout.upperZone        ? PluginMpeMode::Upper
                                  : PluginMpeMode::Lower;
    value.memberChannels = std::clamp (layout.memberChannels, 1, 15);
    value.notes = layout.notes;
    value.standardUpperZone = ! layout.enabled && layout.upperZone;
    processor_.setMpeLayout (value);
    return {};
}

synth::TuningSettings PluginEditorEngine::tuning() const
{
    return processor_.tuning();
}

editor::CommitResult PluginEditorEngine::setTuning (const synth::TuningSettings& settings)
{
    if (! processor_.setStoredTuning (settings))
        return { false, "The tuning setting is not valid." };
    return {};
}

std::uint64_t PluginEditorEngine::generation() const noexcept
{
    return restoreCount_;
}

std::optional<std::uint64_t> PluginEditorEngine::documentRevision() const noexcept
{
    const auto revision = processor_.documentRevision();
    return revision == shownRevision_ ? std::optional<std::uint64_t>(revision) : std::nullopt;
}

std::optional<double> PluginEditorEngine::masterLevel() const
{
    return processor_.performanceParameter (
        performanceIndex (editor::PerformanceControl::Master)).get();
}

bool PluginEditorEngine::pianoReady() const
{
    return processor_.isPrepared();
}

void PluginEditorEngine::setRestoreCallback (std::function<void()> callback)
{
    restoreCallback_ = std::move (callback);
}

void PluginEditorEngine::showProcessorPreset (
    editor::EditorController& controller)
{
    auto snapshot = processor_.documentSnapshot();
    if (snapshot.revision == shownRevision_)
        return;
    auto parsed = preset::parse (std::move (snapshot.bytes));
    if (parsed.document == nullptr)
        return;
    auto& document = snapshot.document;
    std::optional<std::filesystem::path> path;
    if (! document.path.empty())
        path = std::filesystem::u8path (document.path);
    const auto source = path ? editorSource (document.source)
                             : editor::PresetSource::Draft;
    if (! controller.session()
              .restoreDocument (
                  std::move (parsed.document), std::move (path), source,
                  std::move (document.savedDigest))
              .ok)
        return;
    shownRevision_ = snapshot.revision;
    controller.documentReplaced();
}

void PluginEditorEngine::updateStatus()
{
    const auto state = processor_.editorState();
    editor::EngineStatus next;
    if (state.candidatePending)
        next = {editor::EngineState::Loading, "Loading preset", {}};
    else if (! state.error.empty())
        next = {editor::EngineState::Error, "Preset error", state.error, true};
    else
        next = {editor::EngineState::Ready, "Solstice", {}};
    status_ = std::move (next);
}

void PluginEditorEngine::timerCallback()
{
    const auto restores = processor_.stateRestoreCount();
    if (restores != restoreCount_)
    {
        restoreCount_ = restores;
        pianoVoices_.clear();
    }
    if (restoreCallback_ && processor_.documentRevision() != shownRevision_)
        restoreCallback_();
    if (! statusCallback_)
        return;
    const auto previous = status_;
    updateStatus();
    if (status_.state != previous.state
        || status_.text != previous.text
        || status_.detail != previous.detail)
        statusCallback_ (status_);
}
} // namespace solstice::plugin
