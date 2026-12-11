#include "LiveAudio.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <atomic>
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
    PlayerCallback playerCallback {*this};
    HostSession* session = nullptr;
    std::vector<juce::String> midiInputs;
    HostMidiRouter router;
    std::mutex inputLock;
    bool acceptingMidi = false;
    std::atomic<std::uint64_t> audioBlocks {0};
    std::atomic<std::uint64_t> midiReplays {0};
    std::atomic<float> outputPeak {0.0F};
    LiveOutputCapture output;
    std::uint64_t replayAfterBlock = 0;
    bool configurationQueued = false;

    void queueConfiguration()
    {
        const std::lock_guard<std::mutex> guard (inputLock);
        const auto now =
            juce::Time::getMillisecondCounterHiRes() * 0.001;
        const auto active = router.feedback();
        for (std::size_t index = 0; index < active.noteCount; ++index)
        {
            const auto& note = active.notes[index];
            if (! note.active)
                continue;
            auto noteOff = juce::MidiMessage::noteOff (
                note.channel, note.note, 64.0F);
            noteOff.setTimeStamp (now);
            player.getMidiMessageCollector()
                .addMessageToQueue (noteOff);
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
        const auto active = router.feedback();
        for (std::size_t index = 0; index < active.noteCount; ++index)
        {
            const auto& note = active.notes[index];
            if (! note.local || ! note.active)
                continue;
            auto noteOff = juce::MidiMessage::noteOff (
                note.channel, note.note, 64.0F);
            noteOff.setTimeStamp (now);
            player.getMidiMessageCollector()
                .addMessageToQueue (noteOff);
        }
        queueMidiMessages (
            router.resumeActiveNotes(true),
            player.getMidiMessageCollector());
    }

    void scheduleCurrentMidi()
    {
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
        if (audioBlocks.load(std::memory_order_acquire)
            < replayAfterBlock)
        {
            startTimer (10);
            return;
        }
        if (session != nullptr)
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
    close();

    auto* processor = session.audioProcessor();
    if (processor == nullptr)
        return {"Host session is not loaded."};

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

        impl->session = &session;
        session.setLive (true);
        // Live preparation replaces the fixed offline preparation.
        processor->releaseResources();
        impl->player.setProcessor (processor);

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

HostResult LiveAudio::refresh()
{
    if (impl->session == nullptr)
        return {"Live audio is not open."};
    auto* processor = impl->session->audioProcessor();
    if (processor == nullptr)
        return {"Host session is not loaded."};

    try
    {
        // A full state update can replace the plugin graph. AudioProcessorPlayer
        // prepares the processor again when the same pointer is attached.
        impl->player.setProcessor (nullptr);
        impl->player.setProcessor (processor);
        impl->scheduleCurrentMidi();
        return {};
    }
    catch (const std::exception& exception)
    {
        return {std::string ("Live audio refresh failed: ")
                + exception.what()};
    }
    catch (...)
    {
        return {"Live audio refresh failed."};
    }
}

void LiveAudio::close()
{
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
    if (impl->session != nullptr && ! releases.isEmpty())
    {
        auto* processor = impl->session->audioProcessor();
        if (processor != nullptr)
        {
            juce::AudioBuffer<float> buffer (
                std::max (1,
                          std::max (
                              processor->getTotalNumInputChannels(),
                              processor->getTotalNumOutputChannels())),
                HostSession::blockSize);
            buffer.clear();
            try
            {
                const juce::ScopedLock callbackLock (
                    processor->getCallbackLock());
                processor->processBlock (buffer, releases);
            }
            catch (...)
            {
            }
        }
    }
    // The direct block sends note-off before the collector is cleared.
    impl->player.setProcessor (nullptr);
    impl->deviceManager.closeAudioDevice();

    if (impl->session != nullptr)
    {
        auto* processor = impl->session->audioProcessor();
        if (processor != nullptr)
        {
            try
            {
                processor->prepareToPlay (
                    HostSession::sampleRate, HostSession::blockSize);
            }
            catch (...)
            {
                // A primary refresh error still has to reach the status callback.
            }
        }
        impl->session->setLive (false);
        impl->session = nullptr;
    }
    impl->router.clear();
}

HostMidiCommandResult LiveAudio::sendLocalMidi (
    const HostMidiCommand& command)
{
    if (impl->session == nullptr)
        return {{}, false, "Live audio is not open."};
    auto result = impl->router.send (command);
    if (! result.accepted)
        return result;
    queueMidiMessages(
        result.messages,
        impl->player.getMidiMessageCollector());
    return result;
}

void LiveAudio::receiveExternalMidi (
    const std::string_view sourceId,
    const juce::MidiMessage& message)
{
    impl->receiveExternal (std::string (sourceId), message);
}

HostMidiFeedbackSnapshot LiveAudio::feedback() const
{
    return impl->router.feedback();
}

float LiveAudio::lastOutputPeak() const noexcept
{
    return impl->outputPeak.load(std::memory_order_acquire);
}

std::optional<LiveOutputSnapshot> LiveAudio::outputSnapshot()
{
    LiveOutputSnapshot snapshot;
    if (! impl->output.read(snapshot))
        return std::nullopt;
    return snapshot;
}

std::uint64_t LiveAudio::midiReplayCount() const noexcept
{
    return impl->midiReplays.load(std::memory_order_acquire);
}

void LiveAudio::releaseLocalNotes()
{
    if (impl->session == nullptr)
    {
        static_cast<void>(impl->router.releaseLocalNotes());
        return;
    }
    auto releases = impl->router.releaseLocalNotes();
    if (releases.isEmpty())
        return;
    queueMidiMessages(
        releases,
        impl->player.getMidiMessageCollector());
}

juce::AudioDeviceManager& LiveAudio::devices() noexcept
{
    return impl->deviceManager;
}

void LiveAudio::setMidiInputEnabled (const juce::String& identifier,
                                     const bool enabled)
{
    if (impl->session == nullptr)
        return;
    if (enabled)
        impl->enableMidiInput (identifier);
    else
        impl->disableMidiInput (identifier);
}

void LiveAudio::setMpeLayout (const MpeLayout& layout)
{
    releaseLocalNotes();
    impl->router.setLayout (layout);
    if (impl->session == nullptr)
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
    if (impl->session == nullptr)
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
