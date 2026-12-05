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
                device.identifier, &impl->player);
            impl->midiInputs.push_back (device.identifier);
        }
        impl->deviceManager.addAudioCallback (&impl->player);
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
            identifier, &impl->player);
        impl->deviceManager.setMidiInputDeviceEnabled (identifier, false);
    }
    impl->midiInputs.clear();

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
}
} // namespace solstice::host
