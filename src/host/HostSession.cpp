#include "HostSession.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <atomic>
#include <limits>
#include <utility>

namespace solstice::host
{
std::string pluginIdentityError (const std::string_view name)
{
    return name == "ROLI Studio Player"
        ? std::string {}
        : "Unsupported VST3 plugin: " + std::string (name) + ".";
}

class HostSession::Impl
{
public:
    explicit Impl (std::unique_ptr<juce::AudioPluginInstance> instanceIn)
        : instance (std::move (instanceIn))
    {
    }

    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::atomic<bool> live {false};
};

namespace
{
PluginStateBlob errorBlob (std::string error)
{
    return {{}, std::move (error)};
}

std::string pathText (const std::filesystem::path& path)
{
    return path.u8string();
}

std::string exceptionMessage (const std::string& operation)
{
    return operation + " failed in the VST3 host.";
}
} // namespace

HostSession::HostSession (std::unique_ptr<Impl> implIn)
    : impl (std::move (implIn))
{
}

HostSession::HostSession (HostSession&&) noexcept = default;
HostSession& HostSession::operator= (HostSession&&) noexcept = default;
HostSession::~HostSession() = default;

HostSession::LoadResult HostSession::load (
    const std::filesystem::path& pluginPath)
{
    try
    {
        const juce::File file (juce::String (pluginPath.wstring().c_str()));
        if (! file.exists())
            return {nullptr, "VST3 plugin was not found: " + pathText (pluginPath)};

        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> descriptions;
        format.findAllTypesForFile (descriptions, file.getFullPathName());
        if (descriptions.isEmpty())
            return {nullptr, "No VST3 instrument was found in: "
                                 + pathText (pluginPath)};
        const auto identityError =
            pluginIdentityError (descriptions[0]->name.toStdString());
        if (! identityError.empty())
            return {nullptr, identityError};

        juce::String error;
        // The package exposes one instrument description for the supported VST3 path.
        auto instance = format.createInstanceFromDescription (
            *descriptions[0], sampleRate, blockSize, error);
        if (instance == nullptr)
            return {nullptr, "VST3 load failed: " + error.toStdString()};

        if (instance->getTotalNumOutputChannels() < 1)
            return {nullptr, "VST3 plugin has no output channel."};

        // Prepare before state and offline processing. Later calls use these fixed format values.
        instance->prepareToPlay (sampleRate, blockSize);
        return {std::unique_ptr<HostSession> (
                    new HostSession (std::make_unique<Impl> (std::move (instance)))),
                {}};
    }
    catch (const std::exception& exception)
    {
        return {nullptr, std::string ("VST3 load failed: ") + exception.what()};
    }
    catch (...)
    {
        return {nullptr, exceptionMessage ("VST3 load")};
    }
}

ParameterResult HostSession::listParameters() const
{
    try
    {
        if (impl == nullptr || impl->instance == nullptr)
            return {{"Host session is not loaded."}, {}};

        ParameterResult result;
        const auto& parameters = impl->instance->getParameters();
        result.parameters.reserve (static_cast<std::size_t> (parameters.size()));
        for (int index = 0; index < parameters.size(); ++index)
        {
            const auto* parameter = parameters[index];
            // Hosted parameters expose the VST3 ID. JUCE-only parameters do not.
            const auto* hostedParameter =
                dynamic_cast<const juce::HostedAudioProcessorParameter*> (
                    parameter);
            result.parameters.push_back (
                {static_cast<std::size_t> (index),
                 hostedParameter != nullptr
                     ? hostedParameter->getParameterID().getLargeIntValue()
                     : -1,
                 parameter->getName (128).toStdString(),
                 parameter->getValue()});
        }
        return result;
    }
    catch (const std::exception& exception)
    {
        return {{std::string ("Parameter list failed: ") + exception.what()}, {}};
    }
    catch (...)
    {
        return {{exceptionMessage ("Parameter list")}, {}};
    }
}

PluginStateBlob HostSession::getState() const
{
    try
    {
        if (impl == nullptr || impl->instance == nullptr)
            return errorBlob ("Host session is not loaded.");

        juce::MemoryBlock memory;
        impl->instance->getStateInformation (memory);
        if (memory.getSize() == 0)
            return errorBlob ("VST3 plugin returned an empty state.");

        // getStateInformation returns a JUCE XML wrapper.
        // Copy the bytes before JUCE can release or reuse the memory.
        PluginStateBlob result;
        const auto* data = static_cast<const std::byte*> (memory.getData());
        result.bytes.assign (data, data + memory.getSize());
        return result;
    }
    catch (const std::exception& exception)
    {
        return errorBlob (
            std::string ("VST3 state read failed: ") + exception.what());
    }
    catch (...)
    {
        return errorBlob (exceptionMessage ("VST3 state read"));
    }
}

HostResult HostSession::setState (const PluginStateBlob& state)
{
    if (! state.ok())
        return {state.error.empty() ? "VST3 state blob is invalid." : state.error};
    if (impl == nullptr || impl->instance == nullptr)
        return {"Host session is not loaded."};

    try
    {
        impl->instance->suspendProcessing (true);
        {
            // The lock waits for a live audio block to finish before state changes.
            const juce::ScopedLock callbackLock (
                impl->instance->getCallbackLock());
            impl->instance->setStateInformation (
                state.bytes.data(),
                static_cast<int> (std::min<std::size_t> (
                    state.bytes.size(),
                    static_cast<std::size_t> (
                        std::numeric_limits<int>::max()))));
        }
        impl->instance->suspendProcessing (false);
        return {};
    }
    catch (const std::exception& exception)
    {
        // Every exception path resumes processing before it returns the state error.
        impl->instance->suspendProcessing (false);
        return {std::string ("VST3 state load failed: ") + exception.what()};
    }
    catch (...)
    {
        // Resume here for unknown plugin exceptions as well as standard exceptions.
        impl->instance->suspendProcessing (false);
        return {exceptionMessage ("VST3 state load")};
    }
}

RenderResult HostSession::renderFixedMidi()
{
    if (isLive())
        return {{"Render needs an offline host. Close live audio first."},
                0,
                0,
                0,
                {}};

    if (impl == nullptr || impl->instance == nullptr)
        return {{"Host session is not loaded."}, 0, 0, 0, {}};

    try
    {
        constexpr std::size_t frames = 48000U * 2U;
        // Render all plugin channels in interleaved sample order for host tests and WAV output.
        const auto channels = static_cast<std::size_t> (
            std::max (1, impl->instance->getTotalNumOutputChannels()));
        juce::AudioBuffer<float> buffer (
            static_cast<int> (channels), blockSize);
        RenderResult result;
        result.sampleRate = static_cast<std::uint32_t> (sampleRate);
        result.channels = channels;
        result.frames = frames;
        result.interleavedSamples.resize (frames * channels);

        // The plugin drops MIDI in the first block after prepare or a state change.
        juce::MidiBuffer noMidi;
        impl->instance->processBlock (buffer, noMidi);

        std::size_t position = 0;
        while (position < frames)
        {
            const auto blockFrames = std::min (
                static_cast<std::size_t> (blockSize), frames - position);
            buffer.clear();
            juce::MidiBuffer midi;

            // JUCE needs event offsets relative to each 512-sample process block.
            if (position <= 0 && position + blockFrames > 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
            constexpr std::size_t noteOff = 48000U;
            // Add note-off at sample 48000, then render the remaining release tail.
            if (position < noteOff && position + blockFrames > noteOff)
                midi.addEvent (juce::MidiMessage::noteOff (1, 60),
                               static_cast<int> (noteOff - position));

            impl->instance->processBlock (buffer, midi);
            for (std::size_t frame = 0; frame < blockFrames; ++frame)
                for (std::size_t channel = 0; channel < channels; ++channel)
                    result.interleavedSamples[(position + frame) * channels
                                              + channel] =
                        buffer.getReadPointer (static_cast<int> (channel))[frame];
            position += blockFrames;
        }

        return result;
    }
    catch (const std::exception& exception)
    {
        return {{std::string ("VST3 render failed: ") + exception.what()},
                0,
                0,
                0,
                {}};
    }
    catch (...)
    {
        return {{exceptionMessage ("VST3 render")}, 0, 0, 0, {}};
    }
}

bool HostSession::isLive() const noexcept
{
    return impl != nullptr && impl->live.load();
}

juce::AudioProcessor* HostSession::audioProcessor() const noexcept
{
    return impl != nullptr ? impl->instance.get() : nullptr;
}

void HostSession::setLive (const bool live) noexcept
{
    if (impl != nullptr)
        impl->live.store (live);
}
} // namespace solstice::host
