#include "LiveAudio.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

namespace solstice::host
{
class LiveAudio::Impl : private juce::Timer
{
public:
    class EngineProcessor final : public juce::AudioProcessor
    {
    public:
        explicit EngineProcessor (Impl& ownerIn)
            : AudioProcessor (
                  BusesProperties().withOutput (
                      "Output", juce::AudioChannelSet::stereo(), true)),
              owner (ownerIn)
        {
        }

        const juce::String getName() const override
        {
            return "Solstice live engine";
        }

        void prepareToPlay (
            const double sampleRate, const int maximumBlockSize) override
        {
            owner.currentSampleRate.store (sampleRate);
            owner.currentMaximumBlockSize.store (maximumBlockSize);
            if (auto* engine = owner.handoff.active())
            {
                engine->prepare (sampleRate, maximumBlockSize);
                owner.updateDelayStatus (engine->delayStorageLimitedSlot());
            }
        }

        void releaseResources() override
        {
            if (auto* engine = owner.handoff.active())
                engine->release();
        }

        void processBlock (
            juce::AudioBuffer<float>& buffer,
            juce::MidiBuffer& midi) noexcept override
        {
            auto* engine = owner.handoff.blockEntry();
            if (const auto reset =
                    owner.resetRequested.exchange (
                        0, std::memory_order_acq_rel))
            {
                if (owner.handoff.recordReset (reset)
                    && engine != nullptr)
                    engine->reset();
            }
            if (engine != nullptr)
            {
                if (engine->nativeMidi())
                {
                    synth::TuningSettings blockTuning;
                    const auto haveTuning = owner.tuning.read (blockTuning);
                    const auto count = owner.readLocal (owner.localBlock.data(), owner.localBlock.size());
                    engine->processBlockWithLocal (
                        buffer, midi, owner.localBlock.data(), count,
                        haveTuning ? &blockTuning : nullptr);
                    synth::PerformanceActivity activity;
                    engine->performanceActivity (activity);
                    owner.activity.publish (activity);
                    if (buffer.getNumSamples() > 0)
                    {
                        synth::LiveDestinationValue destination;
                        engine->liveDestination (destination);
                        owner.destinations.publish (destination, {owner.handoff.generation(), 0});
                        if (engine->liveSources (owner.sources.writeSlot()))
                            owner.sources.commit();
                    }
                }
                else
                {
                    (void) owner.readLocal (owner.localBlock.data(), owner.localBlock.size());
                    engine->processBlock (buffer, midi);
                    owner.activity.publish ({});
                    owner.destinations.publish ({}, {owner.handoff.generation(), 0});
                }
            }
            else
            {
                (void) owner.readLocal (owner.localBlock.data(), owner.localBlock.size());
                buffer.clear();
                midi.clear();
            }
        }

        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}

    private:
        Impl& owner;
    };

    class PlayerCallback final : public juce::AudioIODeviceCallback
    {
    public:
        explicit PlayerCallback(Impl& ownerIn) : owner(ownerIn) {}

        void audioDeviceIOCallbackWithContext(
            const float* const* inputChannelData,
            const int numInputChannels,
            float* const* outputChannelData,
            const int numOutputChannels,
            const int numSamples,
            const juce::AudioIODeviceCallbackContext& context) override
        {
            owner.player.audioDeviceIOCallbackWithContext(
                inputChannelData,
                numInputChannels,
                outputChannelData,
                numOutputChannels,
                numSamples,
                context);
            // The engine processed this block first, so its held notes stay current while a preview replaces the output.
            (void) owner.preview.render (outputChannelData, numOutputChannels, numSamples,
                owner.currentSampleRate.load (std::memory_order_acquire));
            owner.audioBlocks.fetch_add(1, std::memory_order_release);
            auto peak = 0.0F;
            for (int channel = 0; channel < numOutputChannels; ++channel)
                if (outputChannelData[channel] != nullptr)
                    for (int sample = 0; sample < numSamples; ++sample)
                        peak = std::max (
                            peak,
                            std::abs (outputChannelData[channel][sample]));
            owner.outputPeak.store(peak, std::memory_order_release);
            owner.output.push(outputChannelData, numOutputChannels, numSamples);
        }

        void audioDeviceAboutToStart(juce::AudioIODevice* device) override
        {
            if (device != nullptr)
                owner.output.setSampleRate(device->getCurrentSampleRate());
            owner.player.audioDeviceAboutToStart(device);
        }

        void audioDeviceStopped() override
        {
            owner.player.audioDeviceStopped();
        }

        void audioDeviceError(const juce::String& errorMessage) override
        {
            owner.player.audioDeviceError(errorMessage);
        }

    private:
        Impl& owner;
    };

    juce::AudioDeviceManager deviceManager;
    juce::AudioProcessorPlayer player;
    EngineProcessor engineProcessor {*this};
    PlayerCallback playerCallback {*this};
    LiveAudioEngineHandoff handoff;
    LivePreviewPlayer preview;
    std::array<float, 5> performanceMacros {};
    float performanceMaster = nativeUnityMaster;
    synth::PerformanceConfig performanceConfig;
    std::atomic<double> standaloneTempo { 120.0 };
    std::atomic<std::uint64_t> resetRequested {0};
    std::atomic<double> currentSampleRate {HostSession::sampleRate};
    std::atomic<int> currentMaximumBlockSize {HostSession::blockSize};
    std::atomic<std::size_t> delaySlot {0};
    std::function<void(std::size_t)> delayCallback;
    class DelayStatusUpdater final : public juce::AsyncUpdater
    {
    public:
        explicit DelayStatusUpdater(Impl& owner) : owner(owner) {}
    private:
        void handleAsyncUpdate() override
        {
            if (owner.delayCallback)
                owner.delayCallback(owner.delaySlot.load(std::memory_order_acquire));
        }
        Impl& owner;
    } delayUpdater {*this};

    void updateDelayStatus(const std::size_t slot)
    {
        if (delaySlot.exchange(slot, std::memory_order_acq_rel) != slot)
            delayUpdater.triggerAsyncUpdate();
    }
    std::vector<juce::String> midiInputs;
    HostMidiRouter router;
    synth::MidiChannelLayout midiLayout {synth::MidiChannelMode::Lower, 15};
    synth::TuningSettings acceptedTuning;
    synth::TuningSettingsBuffer tuning;

    bool storeTuning (const synth::TuningSettings& settings) noexcept
    {
        if (! synth::validTuningSettings (settings))
            return false;
        auto accepted = settings;
        if (accepted.mode != acceptedTuning.mode)
            accepted.modeRevision = acceptedTuning.modeRevision + 1;
        else
            accepted.modeRevision = acceptedTuning.modeRevision;
        acceptedTuning = accepted;
        return tuning.publish (accepted);
    }
    juce::AbstractFifo localFifo {1024};
    std::array<synth::AdditionalMidiEvent, 1024> localEvents {};
    std::array<synth::AdditionalMidiEvent, 1024> localBlock {};
    std::mutex inputLock;
    bool acceptingMidi = false;
    bool midiSuspended = false;
    std::atomic<std::uint64_t> audioBlocks {0};
    std::atomic<std::uint64_t> midiReplays {0};
    std::atomic<float> outputPeak {0.0F};
    LiveOutputCapture output;
    synth::PerformanceActivityBuffer activity;
    synth::LiveDestinationExchange destinations;
    synth::LiveSourceExchange sources;
    std::uint64_t replayAfterBlock = 0;
    std::uint64_t replayGeneration = 0;
    bool configurationQueued = false;

    bool queueLocal (const juce::MidiBuffer& midi)
    {
        if (midi.isEmpty())
            return true;
        auto* engine = handoff.active();
        if (engine == nullptr || ! engine->nativeMidi())
        {
            queueMidiMessages (midi, player.getMidiMessageCollector());
            return true;
        }
        for (const auto event : midi)
        {
            if (event.numBytes <= 0 || event.numBytes > 3)
                continue;
            const auto scope = localFifo.write (1);
            if (scope.blockSize1 + scope.blockSize2 == 0)
                return false;
            auto& target = localEvents[static_cast<std::size_t> (
                scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
            target = {};
            target.size = static_cast<std::uint8_t> (event.numBytes);
            std::copy_n (event.data, event.numBytes, target.bytes.begin());
            // The router knows which local voice started on the +50 cent row, so a replay keeps its pitch too.
            const auto message = event.getMessage();
            target.quarterToneOffset = message.isNoteOn()
                && router.isLocalQuarterTone (message.getChannel());
        }
        return true;
    }

    std::size_t readLocal (synth::AdditionalMidiEvent* target, const std::size_t capacity) noexcept
    {
        const auto ready = static_cast<std::size_t> (localFifo.getNumReady());
        if (ready == 0)
            return 0;
        const auto count = std::min (ready, capacity);
        const auto scope = localFifo.read (static_cast<int> (ready));
        std::size_t written = 0;
        for (const auto& block : {std::pair<int, int> {scope.startIndex1, scope.blockSize1},
                                  std::pair<int, int> {scope.startIndex2, scope.blockSize2}})
            for (int i = block.first; i < block.first + block.second && written < count; ++i)
                target[written++] = localEvents[static_cast<std::size_t> (i)];
        return written;
    }

    void updateLayout (const MpeLayout& layout) noexcept
    {
        midiLayout = {layout.enabled ? (layout.upperZone ? synth::MidiChannelMode::Upper
            : synth::MidiChannelMode::Lower) : synth::MidiChannelMode::Standard, layout.members(), layout.notes};
        if (auto* engine = handoff.active())
            engine->setMidiLayout (midiLayout);
    }

    void queueConfiguration()
    {
        const std::lock_guard<std::mutex> guard (inputLock);
        const auto now =
            juce::Time::getMillisecondCounterHiRes() * 0.001;
        const auto active = router.feedbackSnapshot();
        for (std::size_t index = 0; index < active.noteCount; ++index)
        {
            const auto& note = active.notes[index];
            if (! note.active)
                continue;
            auto noteOff = juce::MidiMessage::noteOff (
                note.channel, note.note, 64.0F);
            noteOff.setTimeStamp (now);
            if (note.local && handoff.active() != nullptr && handoff.active()->nativeMidi())
            {
                juce::MidiBuffer midi;
                midi.addEvent (noteOff, 0);
                (void) queueLocal (midi);
            }
            else
                player.getMidiMessageCollector().addMessageToQueue (noteOff);
        }
        for (auto channel = 1; channel <= 16; ++channel)
        {
            for (auto reset : {
                     juce::MidiMessage::allNotesOff (channel),
                     juce::MidiMessage::allSoundOff (channel) })
            {
                reset.setTimeStamp (now);
                player.getMidiMessageCollector().addMessageToQueue (reset);
            }
        }
        for (const auto event : router.configurationMessages())
        {
            auto message = event.getMessage();
            message.setTimeStamp (now);
            player.getMidiMessageCollector().addMessageToQueue (message);
        }
    }

    void queueHeldNotes()
    {
        const std::lock_guard<std::mutex> guard (inputLock);
        const auto now =
            juce::Time::getMillisecondCounterHiRes() * 0.001;
        const auto active = router.feedbackSnapshot();
        for (std::size_t index = 0; index < active.noteCount; ++index)
        {
            const auto& note = active.notes[index];
            if (! note.local || ! note.active)
                continue;
            auto noteOff = juce::MidiMessage::noteOff (
                note.channel, note.note, 64.0F);
            noteOff.setTimeStamp (now);
            juce::MidiBuffer midi;
            midi.addEvent (noteOff, 0);
            (void) queueLocal (midi);
        }
        (void) queueLocal (router.resumeActiveNotes(true));
    }

    void scheduleCurrentMidi(const std::uint64_t stateGeneration = 0)
    {
        replayGeneration =
            stateGeneration == 0 ? handoff.generation() : stateGeneration;
        replayAfterBlock =
            audioBlocks.load(std::memory_order_acquire) + 1;
        configurationQueued = false;
        outputPeak.store(0.0F, std::memory_order_release);
        startTimer (10);
    }

    void stopCurrentMidiTimer()
    {
        stopTimer();
    }

    void enableMidiInput (const juce::String& identifier)
    {
        if (std::find (midiInputs.begin(), midiInputs.end(), identifier)
            != midiInputs.end())
            return;
        deviceManager.setMidiInputDeviceEnabled (identifier, true);
        if (! deviceManager.isMidiInputDeviceEnabled (identifier))
            return;
        deviceManager.addMidiInputDeviceCallback (identifier, &midiCallback);
        midiInputs.push_back (identifier);
    }

    void disableMidiInput (const juce::String& identifier)
    {
        deviceManager.removeMidiInputDeviceCallback (identifier, &midiCallback);
        deviceManager.setMidiInputDeviceEnabled (identifier, false);
        midiInputs.erase (
            std::remove (midiInputs.begin(), midiInputs.end(), identifier),
            midiInputs.end());

        // The callback is gone, so no new note from this input can follow
        // these releases.
        const std::lock_guard<std::mutex> guard (inputLock);
        const auto releases =
            router.releaseExternalNotes (identifier.toStdString());
        if (acceptingMidi && ! releases.isEmpty())
            queueMidiMessages (releases, player.getMidiMessageCollector());
    }

    void receiveExternal (const std::string& sourceId,
                          const juce::MidiMessage& message)
    {
        const std::lock_guard<std::mutex> guard (inputLock);
        const auto releasesNote = message.isNoteOff()
            || message.isAllNotesOff()
            || message.isAllSoundOff();
        if (midiSuspended && ! releasesNote)
            return;
        router.receiveExternal (sourceId, message);
        if (acceptingMidi)
            player.getMidiMessageCollector().addMessageToQueue (message);
    }

    class MidiCallback : public juce::MidiInputCallback
    {
    public:
        explicit MidiCallback (Impl& ownerIn)
            : owner (ownerIn)
        {
        }

        void handleIncomingMidiMessage (
            juce::MidiInput* source,
            const juce::MidiMessage& message) override
        {
            const auto sourceId =
                source != nullptr
                    ? source->getIdentifier().toStdString()
                    : std::string ();
            owner.receiveExternal (sourceId, message);
        }

        Impl& owner;
    } midiCallback {*this};

private:
    void timerCallback() override
    {
        if (handoff.generation() != replayGeneration
            && replayGeneration != 0)
        {
            startTimer (10);
            return;
        }
        if (audioBlocks.load(std::memory_order_acquire)
            < replayAfterBlock)
        {
            startTimer (10);
            return;
        }
        if (handoff.generation() != 0)
        {
            if (! configurationQueued)
            {
                queueConfiguration();
                configurationQueued = true;
                replayAfterBlock =
                    audioBlocks.load(std::memory_order_acquire) + 1;
                startTimer (10);
                return;
            }
            queueHeldNotes();
            midiReplays.fetch_add(1, std::memory_order_release);
        }
        stopTimer();
    }
};

LiveAudio::LiveAudio()
    : impl (std::make_unique<Impl>())
{
}

LiveAudio::~LiveAudio()
{
    try
    {
        close();
    }
    catch (...)
    {
    }
}

HostResult LiveAudio::open (HostSession& session, const LiveAudioSettings& settings)
{
    return openEngine (
        makeHostSessionEngine (session), &session, settings);
}

HostResult LiveAudio::open (
    std::unique_ptr<LiveAudioEngine> engine,
    const LiveAudioSettings& settings)
{
    return openEngine (std::move (engine), nullptr, settings);
}

HostResult LiveAudio::openEngine (
    std::unique_ptr<LiveAudioEngine> engine,
    HostSession* session,
    const LiveAudioSettings& settings)
{
    if (engine == nullptr)
        return {"Live audio engine is not ready."};
    close();
    try
    {
        auto deviceError = juce::String();
        const auto stored = settings.deviceState.isNotEmpty()
            ? juce::parseXML (settings.deviceState)
            : nullptr;
        if (stored != nullptr)
            deviceError = impl->deviceManager.initialise (0, 2, stored.get(), true);
        if (stored == nullptr || deviceError.isNotEmpty())
            deviceError = impl->deviceManager.initialiseWithDefaultDevices (0, 2);
        auto* audioDevice = impl->deviceManager.getCurrentAudioDevice();
        if (deviceError.isNotEmpty()
            || audioDevice == nullptr
            || audioDevice->getActiveOutputChannels().countNumberOfSetBits()
                   < 2)
        {
            impl->deviceManager.closeAudioDevice();
            return {"No audio output device is available."};
        }

        engine->setPerformance (
            impl->performanceMacros, impl->performanceMaster);
        engine->setPerformanceConfig (impl->performanceConfig);
        engine->setStandaloneTempo (impl->standaloneTempo.load(std::memory_order_acquire));
        engine->setMidiLayout (impl->midiLayout);
        auto restoredTuning = settings.tuning;
        if (restoredTuning.mode == synth::TuningMode::Standard
            && settings.quarterTones)
            restoredTuning = synth::makeTuningSettings (
                synth::TuningMode::QuarterToneKeys);
        (void) impl->storeTuning (restoredTuning);
        if (session != nullptr)
            session->setLive (true);
        impl->handoff.start (std::move (engine), 1);
        impl->player.setProcessor (&impl->engineProcessor);

        const auto midiDevices = juce::MidiInput::getAvailableDevices();
        impl->midiInputs.reserve (
            static_cast<std::size_t> (midiDevices.size()));
        for (const auto& device : midiDevices)
        {
            const auto disabled = std::find (
                settings.disabledMidiInputs.begin(),
                settings.disabledMidiInputs.end(),
                device.identifier) != settings.disabledMidiInputs.end();
            if (disabled)
            {
                impl->deviceManager.setMidiInputDeviceEnabled (
                    device.identifier, false);
                continue;
            }
            impl->enableMidiInput (device.identifier);
        }
        impl->deviceManager.addAudioCallback (&impl->playerCallback);
        impl->router.setLayout (settings.mpe);
        impl->updateLayout (settings.mpe);
        auto configuration = impl->router.configurationMessages();
        for (const auto event : configuration)
        {
            auto message = event.getMessage();
            message.setTimeStamp (
                juce::Time::getMillisecondCounterHiRes() * 0.001);
            impl->player.getMidiMessageCollector()
                .addMessageToQueue (message);
        }
        {
            const std::lock_guard<std::mutex> guard (impl->inputLock);
            impl->acceptingMidi = true;
        }
        return {};
    }
    catch (const std::exception& exception)
    {
        close();
        return {std::string ("Live audio open failed: ") + exception.what()};
    }
    catch (...)
    {
        close();
        return {"Live audio open failed."};
    }
}

HostResult LiveAudio::publish (
    std::unique_ptr<LiveAudioEngine> engine,
    const std::uint64_t stateGeneration,
    const bool keepNotes)
{
    if (impl->handoff.generation() == 0)
        return {"Live audio is not open."};
    if (engine == nullptr || stateGeneration == 0)
        return {"The live audio candidate is invalid."};
    try
    {
        try
        {
            engine->setPerformance (
                impl->performanceMacros, impl->performanceMaster);
            engine->setPerformanceConfig (impl->performanceConfig);
            engine->setStandaloneTempo (impl->standaloneTempo.load(std::memory_order_acquire));
            engine->setMidiLayout (impl->midiLayout);
            engine->prepare (
                impl->currentSampleRate.load (std::memory_order_acquire),
                impl->currentMaximumBlockSize.load (std::memory_order_acquire));
        }
        catch (...)
        {
            try
            {
                engine->release();
            }
            catch (...)
            {
            }
            throw;
        }
        const auto error = impl->handoff.publish (
            std::move (engine), stateGeneration);
        if (! error.empty())
            return {error};
        if (! keepNotes)
            impl->scheduleCurrentMidi(stateGeneration);
        return {};
    }
    catch (const std::exception& exception)
    {
        return {std::string ("Live audio candidate failed: ")
                + exception.what()};
    }
    catch (...)
    {
        return {"Live audio candidate failed."};
    }
}

void LiveAudio::setPerformance (
    const std::array<float, 5>& macros, const float master) noexcept
{
    for (std::size_t index = 0; index < macros.size(); ++index)
        impl->performanceMacros[index] = std::isfinite (macros[index])
            ? std::clamp (macros[index], 0.0F, 1.0F)
            : 0.0F;
    impl->performanceMaster = std::isfinite (master)
        ? std::clamp (master, 0.0F, 1.0F)
        : nativeUnityMaster;
    if (auto* active = impl->handoff.active())
        active->setPerformance (
            impl->performanceMacros, impl->performanceMaster);
}

bool LiveAudio::setPerformanceConfig (const synth::PerformanceConfig& config) noexcept
{
    if (! synth::validPerformanceConfig (config))
        return false;
    impl->performanceConfig = config;
    if (auto* active = impl->handoff.active())
        active->setPerformanceConfig (config);
    return true;
}

bool LiveAudio::setStandaloneTempo(const double value) noexcept
{
    if (!std::isfinite(value))
        return false;
    const auto tempo = std::clamp(value, 30.0, 240.0);
    impl->standaloneTempo.store(tempo, std::memory_order_release);
    if (auto* pending = impl->handoff.pending())
        pending->setStandaloneTempo(tempo);
    if (auto* active = impl->handoff.active())
        active->setStandaloneTempo(tempo);
    return true;
}

double LiveAudio::standaloneTempo() const noexcept
{
    return impl->standaloneTempo.load(std::memory_order_acquire);
}

HostResult LiveAudio::refresh()
{
    if (impl->handoff.generation() == 0)
        return {"Live audio is not open."};
    impl->scheduleCurrentMidi();
    return {};
}

bool LiveAudio::acceptPublishedState (
    const std::uint64_t stateGeneration)
{
    const auto accepted = impl->handoff.accept (stateGeneration);
    if (accepted)
        if (auto* engine = impl->handoff.active())
            impl->updateDelayStatus(engine->delayStorageLimitedSlot());
    return accepted;
}

bool LiveAudio::rejectPublishedState (
    const std::uint64_t stateGeneration)
{
    const auto rejected = impl->handoff.reject (stateGeneration);
    if (rejected)
        impl->stopCurrentMidiTimer();
    return rejected;
}

std::uint64_t LiveAudio::stateGeneration() const noexcept
{
    return impl->handoff.generation();
}

double LiveAudio::sampleRate() const noexcept
{
    return impl->currentSampleRate.load (std::memory_order_acquire);
}

void LiveAudio::setDelayStorageCallback(std::function<void(std::size_t)> callback)
{
    impl->delayCallback = std::move(callback);
}

HostResult LiveAudio::reset (const std::uint64_t stateGeneration)
{
    if (impl->handoff.generation() == 0)
        return {"Live audio is not open."};
    if (stateGeneration == 0
        || stateGeneration
               <= impl->handoff.generation())
        return {"The live audio state generation is invalid."};
    impl->resetRequested.store (
        stateGeneration, std::memory_order_release);
    return {};
}

HostResult LiveAudio::playPreview (
    std::unique_ptr<const LivePreviewClip> clip, const std::size_t startFrame, const bool loop)
{
    if (impl->handoff.generation() == 0)
        return {"Live audio is not open."};
    if (clip != nullptr && clip->sampleRate != sampleRate())
        return {"The preview sample rate is not the audio device rate."};
    return {impl->preview.play (std::move (clip), startFrame, loop)};
}

void LiveAudio::stopPreview() noexcept
{
    impl->preview.stop();
}

void LiveAudio::seekPreview (const std::size_t frame) noexcept
{
    impl->preview.seek (frame);
}

void LiveAudio::pausePreview (const bool paused) noexcept
{
    impl->preview.pause (paused);
}

LivePreviewStatus LiveAudio::previewStatus() noexcept
{
    return impl->preview.status();
}

void LiveAudio::setPreviewLevel (const float level) noexcept
{
    impl->preview.setGain (liveMasterGain (level));
}

void LiveAudio::close()
{
    impl->updateDelayStatus(0);
    {
        const std::lock_guard<std::mutex> guard (impl->inputLock);
        impl->acceptingMidi = false;
    }
    impl->stopCurrentMidiTimer();

    for (const auto& identifier : impl->midiInputs)
    {
        impl->deviceManager.removeMidiInputDeviceCallback (
            identifier, &impl->midiCallback);
        impl->deviceManager.setMidiInputDeviceEnabled (identifier, false);
    }
    impl->midiInputs.clear();

    auto releases = impl->router.releaseLocalNotes();
    impl->deviceManager.removeAudioCallback (&impl->playerCallback);
    impl->preview.clear();
    if (impl->handoff.generation() != 0 && ! releases.isEmpty())
    {
        juce::AudioBuffer<float> buffer (2, HostSession::blockSize);
        if (auto* engine = impl->handoff.active())
        {
            if (engine->nativeMidi())
            {
                std::array<synth::AdditionalMidiEvent, 1024> local {};
                std::size_t count = 0;
                for (const auto event : releases)
                    if (event.numBytes > 0 && event.numBytes <= 3 && count < local.size())
                    {
                        auto& target = local[count++];
                        target.size = static_cast<std::uint8_t> (event.numBytes);
                        std::copy_n (event.data, event.numBytes, target.bytes.begin());
                    }
                juce::MidiBuffer midi;
                engine->processBlockWithLocal (buffer, midi, local.data(), count);
            }
            else
                engine->processBlock (buffer, releases);
        }
    }
    impl->player.setProcessor (nullptr);
    impl->deviceManager.closeAudioDevice();

    impl->handoff.clear();
    impl->localFifo.reset();
    impl->resetRequested.store (0, std::memory_order_release);
    impl->router.clear();
}

HostMidiCommandResult LiveAudio::sendLocalMidi (
    const HostMidiCommand& command)
{
    if (impl->handoff.generation() == 0)
        return {{}, false, "Live audio is not open."};
    HostMidiCommandResult result;
    {
        const std::lock_guard<std::mutex> guard (impl->inputLock);
        if (impl->midiSuspended)
            return {{}, false, "MIDI is suspended while the preset loads."};
        if (auto* engine = impl->handoff.active())
            if (engine->nativeMidi()
                && impl->localFifo.getFreeSpace() < (command.kind == HostMidiCommand::Kind::NoteStart ? 4 : 1))
                return {{}, false, "The local MIDI queue is full."};
        result = impl->router.send (command);
    }
    if (! result.accepted)
        return result;
    if (! impl->queueLocal (result.messages))
        return {{}, false, "The local MIDI queue is full."};
    return result;
}

void LiveAudio::receiveExternalMidi (
    const std::string_view sourceId,
    const juce::MidiMessage& message)
{
    impl->receiveExternal (std::string (sourceId), message);
}

void LiveAudio::suspendMidi()
{
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    juce::MidiBuffer releases;
    const auto hasEngine = impl->handoff.generation() != 0;
    {
        const std::lock_guard<std::mutex> guard (impl->inputLock);
        if (impl->midiSuspended)
            return;
        impl->midiSuspended = true;
        releases = impl->router.releaseLocalNotes();
        impl->router.clear();
    }
    if (! hasEngine)
        return;
    if (releases.getNumEvents() > 0)
        (void) impl->queueLocal (releases);
    juce::MidiBuffer resets;
    for (auto channel = 1; channel <= 16; ++channel)
        for (auto message : {juce::MidiMessage::allNotesOff (channel), juce::MidiMessage::allSoundOff (channel)})
        {
            message.setTimeStamp (now);
            resets.addEvent (message, 0);
        }
    queueMidiMessages (resets, impl->player.getMidiMessageCollector());
}

void LiveAudio::resumeMidi()
{
    const std::lock_guard<std::mutex> guard (impl->inputLock);
    impl->midiSuspended = false;
}

HostMidiFeedbackSnapshot LiveAudio::feedback() const
{
    return impl->router.feedback();
}

float LiveAudio::lastOutputPeak() const noexcept
{
    return impl->outputPeak.load(std::memory_order_acquire);
}

synth::PerformanceActivity LiveAudio::performanceActivity() const
{
    return impl->activity.read();
}

std::optional<LiveOutputSnapshot> LiveAudio::outputSnapshot()
{
    LiveOutputSnapshot snapshot;
    if (! impl->output.read(snapshot))
        return std::nullopt;
    return snapshot;
}

std::optional<synth::LiveDestinationSnapshot> LiveAudio::destinationSnapshot()
{
    synth::LiveDestinationSnapshot snapshot;
    if (! impl->destinations.read(snapshot))
        return std::nullopt;
    return snapshot;
}

bool LiveAudio::readSources(synth::LiveSourceSnapshot& out)
{
    return impl->sources.read(out);
}

std::uint64_t LiveAudio::midiReplayCount() const noexcept
{
    return impl->midiReplays.load(std::memory_order_acquire);
}

void LiveAudio::releaseLocalNotes()
{
    if (impl->handoff.generation() == 0)
    {
        static_cast<void>(impl->router.releaseLocalNotes());
        return;
    }
    auto releases = impl->router.releaseLocalNotes();
    if (releases.isEmpty())
        return;
    (void) impl->queueLocal (releases);
}

juce::AudioDeviceManager& LiveAudio::devices() noexcept
{
    return impl->deviceManager;
}

void LiveAudio::setMidiInputEnabled (const juce::String& identifier,
                                     const bool enabled)
{
    if (impl->handoff.generation() == 0)
        return;
    if (enabled)
        impl->enableMidiInput (identifier);
    else
        impl->disableMidiInput (identifier);
}

void LiveAudio::setQuarterTones (const bool enabled) noexcept
{
    const auto settings = synth::makeTuningSettings (
        enabled ? synth::TuningMode::QuarterToneKeys
                : synth::TuningMode::Standard,
        impl->acceptedTuning.profile, impl->acceptedTuning.tonic);
    (void) impl->storeTuning (settings);
}

bool LiveAudio::setTuning (const synth::TuningSettings& settings) noexcept
{
    return impl->storeTuning (settings);
}

void LiveAudio::setMpeLayout (const MpeLayout& layout)
{
    releaseLocalNotes();
    impl->router.setLayout (layout);
    impl->updateLayout (layout);
    if (impl->handoff.generation() == 0)
        return;
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    for (const auto event : impl->router.configurationMessages())
    {
        auto message = event.getMessage();
        message.setTimeStamp (now);
        impl->player.getMidiMessageCollector().addMessageToQueue (message);
    }
}

void LiveAudio::resetMidi()
{
    releaseLocalNotes();
    if (impl->handoff.generation() == 0)
    {
        impl->router.clear();
        return;
    }
    // The collector places each message by its time stamp, so each reset message gets the current time.
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto& collector = impl->player.getMidiMessageCollector();
    for (auto channel = 1; channel <= 16; ++channel)
    {
        for (auto message : { juce::MidiMessage::allNotesOff (channel),
                              juce::MidiMessage::allSoundOff (channel) })
        {
            message.setTimeStamp (now);
            collector.addMessageToQueue (message);
        }
    }
    impl->router.clear();
}

int LiveAudio::pitchBendRange() const noexcept
{
    return HostMidiRouter::pitchBendRange();
}
} // namespace solstice::host
