#include "HostSession.h"

#include "PerformanceParameters.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <thread>
#include <utility>

namespace solstice::host
{
namespace
{
constexpr std::string_view studioPlayerName = "ROLI Studio Player";

std::string instrumentIdentityError (std::string_view name, std::string_view expectedName)
{
    return name == expectedName
        ? std::string {}
        : "Unsupported VST3 plugin: " + std::string (name) + ".";
}
} // namespace

std::string pluginIdentityError (const std::string_view name)
{
    return instrumentIdentityError (name, studioPlayerName);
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

HostSession::HostSession (std::unique_ptr<Impl> implIn, int offlineFrames)
    : impl (std::move (implIn)), offlineBlockSize (offlineFrames)
{
}

HostSession::HostSession (HostSession&&) noexcept = default;
HostSession& HostSession::operator= (HostSession&&) noexcept = default;
HostSession::~HostSession() = default;

HostSession::LoadResult HostSession::load (
    const std::filesystem::path& pluginPath, const int offlineFrames)
{
    if (offlineFrames != 128 && offlineFrames != 256 && offlineFrames != blockSize)
        return {nullptr, "Offline block size must be 128, 256 or 512 frames."};
    return loadInstrument (pluginPath, studioPlayerName, offlineFrames);
}

HostSession::LoadResult HostSession::loadEquator2Reference (
    const std::filesystem::path& pluginPath)
{
    return loadInstrument (pluginPath, "Equator2", blockSize);
}

HostSession::LoadResult HostSession::loadInstrument (
    const std::filesystem::path& pluginPath,
    const std::string_view expectedName, const int offlineFrames)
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
        auto identityError = instrumentIdentityError (descriptions[0]->name.toStdString(), expectedName);
        if (! identityError.empty())
            return {nullptr, std::move (identityError)};

        juce::String error;
        // The package exposes one instrument description for the supported VST3 path.
        auto instance = format.createInstanceFromDescription (
            *descriptions[0], sampleRate, offlineFrames, error);
        if (instance == nullptr)
            return {nullptr, "VST3 load failed: " + error.toStdString()};

        if (instance->getTotalNumOutputChannels() < 1)
            return {nullptr, "VST3 plugin has no output channel."};

        // Prepare before state and offline processing. Later calls use these fixed format values.
        instance->prepareToPlay (sampleRate, offlineFrames);
        return {std::unique_ptr<HostSession> (
                    new HostSession (std::make_unique<Impl> (std::move (instance)), offlineFrames)),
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

HostResult HostSession::setParameterValue (
    const PerformanceParameter& parameter,
    const float value)
{
    if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
        return {"VST3 parameter value is not normalized."};
    if (impl == nullptr || impl->instance == nullptr)
        return {"Host session is not loaded."};
    try
    {
        if (parameter.index
            > static_cast<std::size_t> (
                std::numeric_limits<int>::max()))
            return {"VST3 parameter index is out of range."};
        const auto index = static_cast<int> (parameter.index);
        const auto& parameters = impl->instance->getParameters();
        if (index < 0 || index >= parameters.size())
            return {"VST3 parameter index is out of range."};

        parameters[index]->setValueNotifyingHost (value);
        return {};
    }
    catch (const std::exception& exception)
    {
        return {std::string ("Parameter set failed: ") + exception.what()};
    }
    catch (...)
    {
        return {exceptionMessage ("Parameter set")};
    }
}

ParameterValueResult HostSession::readParameterValue (
    const PerformanceParameter& parameter) const
{
    if (impl == nullptr || impl->instance == nullptr)
        return {{"Host session is not loaded."}, 0.0F};
    try
    {
        if (parameter.index
            > static_cast<std::size_t> (
                std::numeric_limits<int>::max()))
            return {{"VST3 parameter index is out of range."}, 0.0F};
        const auto index = static_cast<int> (parameter.index);
        const auto& parameters = impl->instance->getParameters();
        if (index < 0 || index >= parameters.size())
            return {{"VST3 parameter index is out of range."}, 0.0F};
        return {{}, parameters[index]->getValue()};
    }
    catch (const std::exception& exception)
    {
        return {{std::string ("Parameter read failed: ") + exception.what()},
                0.0F};
    }
    catch (...)
    {
        return {{exceptionMessage ("Parameter read")}, 0.0F};
    }
}

ParameterTextResult HostSession::parameterText (
    const PerformanceParameter& parameter,
    const float value) const
{
    if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
        return {{"VST3 parameter value is not normalized."}, {}};
    if (impl == nullptr || impl->instance == nullptr)
        return {{"Host session is not loaded."}, {}};
    try
    {
        if (parameter.index
            > static_cast<std::size_t> (
                std::numeric_limits<int>::max()))
            return {{"VST3 parameter index is out of range."}, {}};
        const auto index = static_cast<int> (parameter.index);
        const auto& parameters = impl->instance->getParameters();
        if (index < 0 || index >= parameters.size())
            return {{"VST3 parameter index is out of range."}, {}};

        // VST3 gives the value text and the unit label apart.
        auto text = parameters[index]->getText (value, 32).trim();
        const auto label = parameters[index]->getLabel().trim();
        if (text.isNotEmpty() && label.isNotEmpty() && ! text.endsWithIgnoreCase (label))
            text << " " << label;
        return {{}, text.toStdString()};
    }
    catch (const std::exception& exception)
    {
        return {{std::string ("Parameter text failed: ") + exception.what()}, {}};
    }
    catch (...)
    {
        return {{exceptionMessage ("Parameter text")}, {}};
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
    return renderMidi (
        {{0, juce::MidiMessage::noteOn (1, 60, 100.0F)},
         {48000U, juce::MidiMessage::noteOff (1, 60)}});
}

RenderResult HostSession::renderMidi (
    const std::vector<MidiRenderEvent>& events,
    const std::size_t frames, double tempoBpm)
{
    if (tempoBpm > 0.0)
        return renderTimeline (events, frames, tempoBpm);
    return renderBlocks (events, frames, true, nullptr);
}

namespace
{
class TimelinePlayHead final : public juce::AudioPlayHead
{
public:
    explicit TimelinePlayHead (double beatsPerMinuteIn) : beatsPerMinute (beatsPerMinuteIn) {}
    explicit TimelinePlayHead (const std::vector<TransportStep>& stepsIn) : steps (&stepsIn) {}

    void advance (std::size_t position)
    {
        frame = position;
        if (steps && step + 1 < steps->size() && (*steps)[step + 1].sampleOffset == frame)
            ++step;
    }

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setTimeInSamples (static_cast<juce::int64> (frame));
        info.setTimeInSeconds (static_cast<double> (frame) / HostSession::sampleRate);
        info.setTimeSignature (juce::AudioPlayHead::TimeSignature {4, 4});
        if (steps)
        {
            // Leave PPQ unset throughout so a missing tempo changes only kTempoValid.
            const auto& current = (*steps)[step];
            if (current.bpm)
                info.setBpm (*current.bpm);
            info.setIsPlaying (current.playing);
            return info;
        }
        info.setBpm (beatsPerMinute);
        const auto beats = static_cast<double> (frame) / HostSession::sampleRate
            * beatsPerMinute / 60.0;
        info.setPpqPosition (beats);
        info.setPpqPositionOfLastBarStart (4.0 * std::floor (beats / 4.0));
        info.setIsPlaying (false);
        info.setIsRecording (false);
        info.setIsLooping (false);
        return info;
    }

private:
    std::size_t frame = 0;
    double beatsPerMinute = 0;
    const std::vector<TransportStep>* steps = nullptr;
    std::size_t step = 0;
};
} // namespace

RenderResult HostSession::renderTimeline (
    const std::vector<MidiRenderEvent>& events,
    const std::size_t frames,
    const double beatsPerMinute,
    const bool realTime)
{
    if (! (beatsPerMinute > 0.0) || ! std::isfinite (beatsPerMinute))
        return {{"Render needs a positive tempo."}, 0, 0, 0, {}};
    TimelinePlayHead playHead (beatsPerMinute);
    return renderBlocks (events, frames, false, &playHead, realTime);
}

RenderResult HostSession::renderTransport (
    const std::vector<MidiRenderEvent>& events,
    const std::size_t frames,
    const std::vector<TransportStep>& steps)
{
    if (steps.empty() || steps.front().sampleOffset != 0)
        return {{"Transport must start at frame zero."}, 0, 0, 0, {}};
    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const auto& [offset, playing, bpm] = steps[i];
        if (offset >= frames || offset % offlineBlockSize != 0
            || (i && offset <= steps[i - 1].sampleOffset))
            return {{"Transport steps need increasing block offsets inside the render."}, 0, 0, 0, {}};
        if (bpm && (! std::isfinite (*bpm) || *bpm <= 0))
            return {{"Transport needs a positive tempo or no tempo."}, 0, 0, 0, {}};
    }
    TimelinePlayHead playHead (steps);
    return renderBlocks (events, frames, false, &playHead);
}

int HostSession::latencyFrames() const noexcept
{
    return impl == nullptr || impl->instance == nullptr
        ? 0 : impl->instance->getLatencySamples();
}

RenderResult HostSession::renderBlocks (
    const std::vector<MidiRenderEvent>& events,
    const std::size_t frames,
    const bool silentFirstBlock,
    juce::AudioPlayHead* playHead,
    const bool realTime)
{
    if (isLive())
        return {{"Render needs an offline host. Close live audio first."},
                0,
                0,
                0,
                {}};

    if (impl == nullptr || impl->instance == nullptr)
        return {{"Host session is not loaded."}, 0, 0, 0, {}};

    auto* timeline = dynamic_cast<TimelinePlayHead*> (playHead);
    impl->instance->setPlayHead (playHead);
    struct ClearPlayHead
    {
        juce::AudioPluginInstance& instance;
        ~ClearPlayHead() { instance.setPlayHead (nullptr); }
    } clearPlayHead {*impl->instance};
    try
    {
        if (frames == 0)
            return {{"Render needs at least one frame."}, 0, 0, 0, {}};
        for (const auto& event : events)
            if (event.sampleOffset >= frames)
                return {{"MIDI render event falls outside the render."},
                        0,
                        0,
                        0,
                        {}};
        // Render all plugin channels in interleaved sample order for host tests and WAV output.
        const auto channels = static_cast<std::size_t> (
            std::max (1, impl->instance->getTotalNumOutputChannels()));
        juce::AudioBuffer<float> buffer (
            static_cast<int> (channels), offlineBlockSize);
        RenderResult result;
        result.sampleRate = static_cast<std::uint32_t> (sampleRate);
        result.channels = channels;
        result.frames = frames;
        result.interleavedSamples.resize (frames * channels);

        // The plugin drops MIDI in the first block after prepare or a state change.
        if (silentFirstBlock)
        {
            juce::MidiBuffer noMidi;
            buffer.clear();
            impl->instance->processBlock (buffer, noMidi);
        }

        std::size_t position = 0;
        const auto started = std::chrono::steady_clock::now();
        while (position < frames)
        {
            if (realTime)
                std::this_thread::sleep_until (
                    started + std::chrono::duration_cast<std::chrono::steady_clock::duration> (
                        std::chrono::duration<double> (static_cast<double> (position) / sampleRate)));
            const auto blockFrames = std::min (
                static_cast<std::size_t> (offlineBlockSize), frames - position);
            buffer.clear();
            juce::MidiBuffer midi;

            for (const auto& event : events)
                event.addToBlock (midi, position, blockFrames);

            if (timeline != nullptr)
                timeline->advance (position);
            impl->instance->processBlock (buffer, midi);
            for (const auto metadata : midi)
                result.midiEvents.push_back ({
                    position + static_cast<std::size_t> (metadata.samplePosition),
                    metadata.getMessage()});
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
