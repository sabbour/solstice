#include "LiveAudio.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <exception>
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
            owner.router.receiveExternal (sourceId, message);
            owner.player.handleIncomingMidiMessage (source, message);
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
                juce::Time::getMillisecondCounterHiRes());
            impl->player.getMidiMessageCollector()
                .addMessageToQueue (message);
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
    for (const auto& identifier : impl->midiInputs)
    {
        impl->deviceManager.removeMidiInputDeviceCallback (
            identifier, &impl->midiCallback);
        impl->deviceManager.setMidiInputDeviceEnabled (identifier, false);
    }
    impl->midiInputs.clear();

    auto releases = impl->router.releaseLocalNotes();
    for (const auto event : releases)
        impl->player.getMidiMessageCollector().addMessageToQueue (
            event.getMessage());

    // Queue note-off before the player loses its audio callback.
    impl->deviceManager.removeAudioCallback (&impl->player);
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
    impl->router.receiveExternal (sourceId, message);
    if (impl->session != nullptr)
        impl->player.getMidiMessageCollector().addMessageToQueue (message);
}

HostMidiFeedbackSnapshot LiveAudio::feedback() const
{
    return impl->router.feedback();
}

int LiveAudio::pitchBendRange() const noexcept
{
    return HostMidiRouter::pitchBendRange();
}
} // namespace solstice::host
