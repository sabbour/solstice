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
        impl->deviceManager.addAudioCallback (&impl->player);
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
        return;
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
}

int LiveAudio::pitchBendRange() const noexcept
{
    return HostMidiRouter::pitchBendRange();
}
} // namespace solstice::host
