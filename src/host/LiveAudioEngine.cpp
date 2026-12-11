#include "LiveAudioEngine.h"

#include "HostSession.h"
#include "LocalAssetResolver.h"
#include "RuntimePreset.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace solstice::host
{
namespace
{
void releaseEngine (
    std::unique_ptr<LiveAudioEngine>& engine) noexcept
{
    if (engine == nullptr)
        return;
    try
    {
        engine->release();
    }
    catch (...)
    {
    }
    engine.reset();
}
}

LiveAudioEngineHandoff::~LiveAudioEngineHandoff()
{
    clear();
}

void LiveAudioEngineHandoff::start(
    std::unique_ptr<LiveAudioEngine> engine,
    const std::uint64_t generation)
{
    clear();
    activeOwner_ = std::move(engine);
    active_.store(activeOwner_.get(), std::memory_order_release);
    generation_.store(generation, std::memory_order_release);
}

std::string LiveAudioEngineHandoff::publish(
    std::unique_ptr<LiveAudioEngine> engine,
    const std::uint64_t generation)
{
    if (engine == nullptr || generation == 0)
        return "The live audio candidate is invalid.";
    if (activeOwner_ == nullptr)
    {
        releaseEngine (engine);
        return "Live audio is not open.";
    }
    if (candidateOwner_ != nullptr)
    {
        releaseEngine (engine);
        return "A live audio candidate is already waiting.";
    }
    if (generation <= generation_.load(std::memory_order_acquire))
    {
        releaseEngine (engine);
        return "The live audio state generation is stale.";
    }
    candidateOwner_ = std::move(engine);
    candidateGeneration_.store(generation, std::memory_order_release);
    candidate_.store(candidateOwner_.get(), std::memory_order_release);
    return {};
}

LiveAudioEngine* LiveAudioEngineHandoff::blockEntry() noexcept
{
    if (auto* next =
            candidate_.exchange(nullptr, std::memory_order_acq_rel))
    {
        const auto generation =
            candidateGeneration_.load(std::memory_order_acquire);
        active_.store(next, std::memory_order_release);
        generation_.store(generation, std::memory_order_release);
    }
    return active_.load(std::memory_order_acquire);
}

bool LiveAudioEngineHandoff::accept(
    const std::uint64_t generation) noexcept
{
    if (candidateOwner_ == nullptr
        || candidateGeneration_.load(std::memory_order_acquire) != generation
        || candidate_.load(std::memory_order_acquire) != nullptr
        || active_.load(std::memory_order_acquire) != candidateOwner_.get())
        return false;
    auto retired = std::move (activeOwner_);
    activeOwner_ = std::move(candidateOwner_);
    releaseEngine (retired);
    candidateGeneration_.store(0, std::memory_order_release);
    return true;
}

bool LiveAudioEngineHandoff::reject(
    const std::uint64_t generation) noexcept
{
    if (candidateOwner_ == nullptr
        || candidateGeneration_.load(std::memory_order_acquire)
               != generation
        || candidate_.exchange (nullptr, std::memory_order_acq_rel)
               != candidateOwner_.get())
        return false;
    auto rejected = std::move (candidateOwner_);
    releaseEngine (rejected);
    candidateGeneration_.store (0, std::memory_order_release);
    return true;
}

std::uint64_t LiveAudioEngineHandoff::generation() const noexcept
{
    return generation_.load(std::memory_order_acquire);
}

bool LiveAudioEngineHandoff::recordReset(
    const std::uint64_t generation) noexcept
{
    auto current = generation_.load (std::memory_order_acquire);
    while (generation >= current)
    {
        if (generation_.compare_exchange_weak (
                current, generation,
                std::memory_order_acq_rel,
                std::memory_order_acquire))
            return true;
    }
    return false;
}

LiveAudioEngine* LiveAudioEngineHandoff::active() const noexcept
{
    return active_.load(std::memory_order_acquire);
}

void LiveAudioEngineHandoff::clear() noexcept
{
    candidate_.store(nullptr, std::memory_order_release);
    active_.store(nullptr, std::memory_order_release);
    releaseEngine (candidateOwner_);
    releaseEngine (activeOwner_);
    generation_.store(0, std::memory_order_release);
    candidateGeneration_.store(0, std::memory_order_release);
}

constexpr std::size_t maximumMidiEvents = 1024;

class HostSessionEngine final : public LiveAudioEngine
{
public:
    explicit HostSessionEngine (HostSession& sessionIn)
        : session (std::shared_ptr<HostSession>(
              &sessionIn, [](HostSession*) {}))
    {
    }

    explicit HostSessionEngine (
        std::shared_ptr<HostSession> sessionIn)
        : session (std::move (sessionIn))
    {
    }

    ~HostSessionEngine() override
    {
        try
        {
            release();
        }
        catch (...)
        {
        }
    }

    void prepare (const double sampleRate, const int maximumBlockSize) override
    {
        auto* processor = session != nullptr
            ? session->audioProcessor() : nullptr;
        if (processor == nullptr)
            throw std::runtime_error ("Host session is not loaded.");
        session->setLive (true);
        prepared = true;
        processor->prepareToPlay (sampleRate, maximumBlockSize);
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi) noexcept override
    {
        if (session == nullptr)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        auto* processor = session->audioProcessor();
        if (processor == nullptr)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        try
        {
            processor->processBlock (buffer, midi);
        }
        catch (...)
        {
            buffer.clear();
            midi.clear();
        }
    }

    void reset() noexcept override
    {
        if (session == nullptr)
            return;
        if (auto* processor = session->audioProcessor())
        {
            try
            {
                processor->reset();
            }
            catch (...)
            {
            }
        }
    }

    void release() override
    {
        if (session == nullptr)
            return;
        if (prepared)
        {
            auto* processor = session->audioProcessor();
            if (processor != nullptr)
                processor->releaseResources();
        }
        prepared = false;
        session->setLive (false);
    }

private:
    std::shared_ptr<HostSession> session;
    bool prepared = false;
};

namespace
{
std::string compileError (
    const synth::RuntimePresetResult& result)
{
    if (result.diagnostics.empty())
        return {};
    const auto& first = result.diagnostics.front();
    std::string message = "The Solstice preset cannot compile";
    if (first.source != 0)
        message += " for source " + std::to_string (first.source);
    else if (first.effectSlot != 0)
        message += " for effect " + std::to_string (first.effectSlot);
    else if (first.route != 0)
        message += " for route " + std::to_string (first.route);
    message += ".";
    if (first.error == synth::RuntimePresetError::MissingAsset)
        message += " The asset " + first.assetId + " is unavailable.";
    return message;
}

class PresetProcessorEngine final : public LiveAudioEngine
{
public:
    PresetProcessorEngine (
        std::unique_ptr<synth::LocalAssetResolver> resolverIn,
        std::unique_ptr<synth::PresetProcessor> processorIn)
        : resolver (std::move (resolverIn)),
          processor (std::move (processorIn))
    {
    }

    void prepare (const double, const int) override
    {
    }

    void processBlock (
        juce::AudioBuffer<float>& buffer,
        juce::MidiBuffer& midi) noexcept override
    {
        const auto frameCount = static_cast<std::size_t> (
            std::max (0, buffer.getNumSamples()));
        const auto channels = std::max (
            0, std::min (buffer.getNumChannels(), 2));
        for (int channel = 0; channel < channels; ++channel)
            buffer.clear (channel, 0, buffer.getNumSamples());

        std::size_t position = 0;
        std::size_t eventCount = 0;
        for (const auto event : midi)
        {
            if (eventCount == fixedEvents.size())
                break;
            const auto message = event.getMessage();
            const auto offset = static_cast<std::size_t> (
                std::clamp (event.samplePosition, 0,
                            std::numeric_limits<int>::max()));
            auto mapped = synth::MidiEvent {};
            mapped.sampleOffset = offset;
            mapped.channel = message.getChannel();
            if (message.isNoteOnOrOff())
            {
                mapped.type = message.isNoteOn()
                    ? synth::MidiEvent::Type::NoteOn
                    : synth::MidiEvent::Type::NoteOff;
                mapped.note = message.getNoteNumber();
                mapped.velocity = static_cast<int> (
                    std::round (message.getFloatVelocity() * 127.0F));
            }
            else if (message.isPitchWheel())
            {
                mapped.type = synth::MidiEvent::Type::PitchBend;
                mapped.value = message.getPitchWheelValue();
            }
            else if (message.isControllerOfType (74))
            {
                mapped.type = synth::MidiEvent::Type::ControlChange;
                mapped.controller = 74;
                mapped.value = message.getControllerValue();
            }
            else if (message.isChannelPressure())
            {
                mapped.type = synth::MidiEvent::Type::ChannelPressure;
                mapped.value = message.getChannelPressureValue();
            }
            else if (message.isControllerOfType (123))
            {
                mapped.type = synth::MidiEvent::Type::AllNotesOff;
                mapped.velocity = 64;
            }
            else if (message.isControllerOfType (120))
            {
                mapped.type = synth::MidiEvent::Type::Reset;
            }
            else if (message.getRawDataSize() == 1
                     && message.getRawData()[0] == 0xFFU)
            {
                mapped.type = synth::MidiEvent::Type::Reset;
                mapped.channel = 0;
            }
            else
                continue;
            fixedEvents[eventCount++] = mapped;
        }
        for (std::size_t index = 1; index < eventCount; ++index)
        {
            for (std::size_t next = index; next > 0
                 && fixedEvents[next].sampleOffset
                        < fixedEvents[next - 1].sampleOffset;
                 --next)
                std::swap (fixedEvents[next], fixedEvents[next - 1]);
        }

        while (position < frameCount)
        {
            const auto frames = std::min (
                synth::StereoBlock::frames, frameCount - position);
            std::size_t count = 0;
            for (std::size_t index = 0; index < eventCount; ++index)
            {
                const auto& event = fixedEvents[index];
                if (event.sampleOffset < position
                    || event.sampleOffset >= position + frames)
                    continue;
                chunkEvents[count++] = event;
                chunkEvents[count - 1].sampleOffset -= position;
            }
            processor->processBlock (
                block, chunkEvents.data(), count, frames);
            const auto copied = static_cast<int> (frames);
            if (channels > 0)
                buffer.copyFrom (
                    0, static_cast<int> (position),
                    block.left.data(), copied);
            if (channels > 1)
                buffer.copyFrom (
                    1, static_cast<int> (position),
                    block.right.data(), copied);
            position += frames;
        }
        midi.clear();
    }

    void reset() noexcept override
    {
        processor->reset();
    }

    void release() override
    {
    }

private:
    std::unique_ptr<synth::LocalAssetResolver> resolver;
    std::unique_ptr<synth::PresetProcessor> processor;
    synth::StereoBlock block;
    std::array<synth::MidiEvent, maximumMidiEvents> fixedEvents {};
    std::array<synth::MidiEvent, maximumMidiEvents> chunkEvents {};
};

LiveAudioEngineResult compileWithResolver (
    const preset::PresetDocument& document,
    const double sampleRate,
    std::unique_ptr<synth::LocalAssetResolver> resolver)
{
    try
    {
        const auto compiled = synth::compileRuntimePreset (document, *resolver);
        if (! compiled.preset)
            return {nullptr, compileError (compiled)};
        auto processor = std::make_unique<synth::PresetProcessor> (
            *compiled.preset, sampleRate);
        return {
            std::make_unique<PresetProcessorEngine> (
                std::move (resolver), std::move (processor)),
            {}};
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The Solstice preset cannot compile: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The Solstice preset cannot compile."};
    }
}
} // namespace

std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    HostSession& session)
{
    return std::make_unique<HostSessionEngine> (session);
}

std::unique_ptr<LiveAudioEngine> makeHostSessionEngine (
    std::shared_ptr<HostSession> session)
{
    return std::make_unique<HostSessionEngine> (std::move (session));
}

LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    const double sampleRate)
{
    try
    {
        return compileWithResolver (
            document, sampleRate,
            std::make_unique<synth::LocalAssetResolver>());
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The local asset catalog cannot open: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The local asset catalog cannot open."};
    }
}

LiveAudioEngineResult compilePresetEngine (
    const preset::PresetDocument& document,
    const double sampleRate,
    std::vector<std::filesystem::path> wavetableRoots,
    std::vector<std::filesystem::path> instrumentRoots)
{
    try
    {
        return compileWithResolver (
            document, sampleRate,
            std::make_unique<synth::LocalAssetResolver> (
                std::move (wavetableRoots), std::move (instrumentRoots)));
    }
    catch (const std::exception& exception)
    {
        return {
            nullptr,
            std::string ("The local asset catalog cannot open: ")
                + exception.what()};
    }
    catch (...)
    {
        return {nullptr, "The local asset catalog cannot open."};
    }
}
} // namespace solstice::host
