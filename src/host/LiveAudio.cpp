#include "LiveAudio.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

namespace solstice::host
{
class LiveAudio::Impl
{
public:
    juce::AudioDeviceManager deviceManager;
    juce::AudioProcessorPlayer player;
    HostSession* session = nullptr;
    std::vector<juce::String> midiInputs;
    HostMidiRouter router;
    std::mutex inputLock;
    bool acceptingMidi = false;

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

HostResult LiveAudio::open (HostSession& session)
{
    close();

    auto* processor = session.audioProcessor();
    if (processor == nullptr)
        return {"Host session is not loaded."};

    try
    {
        const auto deviceError =
            impl->deviceManager.initialiseWithDefaultDevices (0, 2);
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
            impl->deviceManager.setMidiInputDeviceEnabled (
                device.identifier, true);
            if (! impl->deviceManager.isMidiInputDeviceEnabled (
                    device.identifier))
                continue;
            impl->deviceManager.addMidiInputDeviceCallback (
                device.identifier, &impl->midiCallback);
            impl->midiInputs.push_back (device.identifier);
        }
        impl->deviceManager.addAudioCallback (&impl->player);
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

void LiveAudio::close()
{
    {
        const std::lock_guard<std::mutex> guard (impl->inputLock);
        impl->acceptingMidi = false;
    }

    for (const auto& identifier : impl->midiInputs)
    {
        impl->deviceManager.removeMidiInputDeviceCallback (
            identifier, &impl->midiCallback);
        impl->deviceManager.setMidiInputDeviceEnabled (identifier, false);
    }
    impl->midiInputs.clear();

    auto releases = impl->router.releaseLocalNotes();
    impl->deviceManager.removeAudioCallback (&impl->player);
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
            processor->prepareToPlay (
                HostSession::sampleRate, HostSession::blockSize);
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
    for (const auto event : result.messages)
        impl->player.getMidiMessageCollector().addMessageToQueue (
            event.getMessage());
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

    try
    {
        auto* processor = impl->session->audioProcessor();
        if (processor == nullptr)
            return;
        juce::AudioBuffer<float> buffer (
            std::max (
                1,
                std::max (
                    processor->getTotalNumInputChannels(),
                    processor->getTotalNumOutputChannels())),
            HostSession::blockSize);
        buffer.clear();
        const juce::ScopedLock callbackLock (
            processor->getCallbackLock());
        processor->processBlock (buffer, releases);
    }
    catch (...)
    {
    }
}

int LiveAudio::pitchBendRange() const noexcept
{
    return HostMidiRouter::pitchBendRange();
}
} // namespace solstice::host
