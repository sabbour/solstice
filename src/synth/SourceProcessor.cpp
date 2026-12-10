#include "SourceProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace solstice::synth
{
namespace
{
inline constexpr std::size_t voiceCount = 8;
inline constexpr std::size_t wavetableSize = 1024;
inline constexpr double defaultSampleRate = 48000.0;
inline constexpr double pi = 3.14159265358979323846;
inline constexpr double maxEnvelopeSeconds = 60.0;

float noiseSample (std::uint32_t& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float> (state >> 8)
             * (2.0F / 16777216.0F)
         - 1.0F;
}
} // namespace

class SourceProcessor::Impl
{
public:
    struct Voice
    {
        bool active = false;
        bool releasing = false;
        int note = 0;
        float velocity = 0.0F;
        double phase = 0.0;
        double phaseStep = 0.0;
        double envelope = 0.0;
        double attackSamples = 0.0;
        double attackPosition = 0.0;
        double releaseSamples = 0.0;
        double releasePosition = 0.0;
        double releaseStartEnvelope = 0.0;
        std::uint32_t noiseState = 1;
        std::uint64_t serial = 0;
    };

    Impl()
    {
        for (std::size_t index = 0; index < wavetableSize; ++index)
        {
            const auto phase =
                static_cast<double> (index)
                / static_cast<double> (wavetableSize);
            sineTable[index] =
                static_cast<float> (std::sin (2.0 * pi * phase));
            sawTable[index] =
                static_cast<float> (2.0 * phase - 1.0);
        }
        updatePreparedState();
    }

    void prepare (const double requestedSampleRate)
    {
        sampleRate = std::isfinite (requestedSampleRate)
                         && requestedSampleRate > 0.0
                     ? requestedSampleRate
                     : defaultSampleRate;
        updatePreparedState (true);
    }

    void configure (const SourceProcessorConfig& requested)
    {
        config = requested;
        if (std::isfinite (config.level))
            config.level = std::clamp (config.level, 0.0F, 1.0F);
        else
            config.level = 0.0F;
        if (! std::isfinite (config.pan))
            config.pan = 0.0F;
        config.pan = std::clamp (config.pan, -1.0F, 1.0F);
        if (! std::isfinite (config.attackSeconds))
            config.attackSeconds = 0.0F;
        if (! std::isfinite (config.releaseSeconds))
            config.releaseSeconds = 0.0F;
        config.attackSeconds = static_cast<float> (
            std::clamp (static_cast<double> (config.attackSeconds),
                        0.0,
                        maxEnvelopeSeconds));
        config.releaseSeconds = static_cast<float> (
            std::clamp (static_cast<double> (config.releaseSeconds),
                        0.0,
                        maxEnvelopeSeconds));
        updatePreparedState (true);
    }

    void reset() noexcept
    {
        voices = {};
        nextVoiceSerial = 0;
    }

    void processBlock (
        float* left,
        float* right,
        const std::size_t sampleCount,
        const MidiEvent* events,
        const std::size_t eventCount) noexcept
    {
        if (left == nullptr || right == nullptr)
            return;

        std::size_t eventIndex = 0;
        for (std::size_t sample = 0;
             sample < sampleCount;
             ++sample)
        {
            while (events != nullptr
                   && eventIndex < eventCount
                   && events[eventIndex].sampleOffset <= sample)
            {
                processEvent (events[eventIndex]);
                ++eventIndex;
            }

            double output = 0.0;
            for (auto& voice : voices)
            {
                if (! voice.active)
                    continue;

                const double envelope = advanceEnvelope (voice);
                if (envelope <= 0.0)
                {
                    advancePhase (voice);
                    continue;
                }

                output += sourceSample (voice)
                          * voice.velocity
                          * envelope;
                advancePhase (voice);
            }

            left[sample] =
                static_cast<float> (
                    output * static_cast<double> (leftGain));
            right[sample] =
                static_cast<float> (
                    output * static_cast<double> (rightGain));
        }
    }

private:
    void updatePreparedState (const bool updateVoices = false)
    {
        for (int note = 0; note < 128; ++note)
        {
            const double frequency =
                440.0
                * std::pow (
                    2.0,
                    static_cast<double> (note - 69) / 12.0);
            phaseSteps[static_cast<std::size_t> (note)] =
                frequency / sampleRate;
        }

        const double panAngle =
            (static_cast<double> (config.pan) + 1.0)
            * pi
            * 0.25;
        leftGain =
            config.level * static_cast<float> (std::cos (panAngle));
        rightGain =
            config.level * static_cast<float> (std::sin (panAngle));

        if (updateVoices)
        {
            for (auto& voice : voices)
                updateVoiceTiming (voice);
        }
    }

    void updateVoiceTiming (Voice& voice) const noexcept
    {
        if (! voice.active)
            return;

        voice.phaseStep =
            phaseSteps[static_cast<std::size_t> (voice.note)];
        if (voice.releasing)
        {
            const double progress =
                voice.releaseSamples > 0.0
                    ? voice.releasePosition / voice.releaseSamples
                    : 1.0;
            voice.releaseSamples =
                static_cast<double> (config.releaseSeconds)
                * sampleRate;
            if (voice.releaseSamples <= 0.0)
            {
                voice.active = false;
                return;
            }
            voice.releasePosition =
                std::clamp (progress, 0.0, 1.0)
                * voice.releaseSamples;
            voice.envelope =
                voice.releaseStartEnvelope
                * (1.0 - voice.releasePosition
                   / voice.releaseSamples);
            return;
        }

        const double progress =
            voice.attackSamples > 0.0
                ? voice.attackPosition / voice.attackSamples
                : 1.0;
        voice.attackSamples =
            static_cast<double> (config.attackSeconds)
            * sampleRate;
        if (voice.attackSamples <= 0.0)
        {
            voice.attackPosition = 0.0;
            voice.envelope = 1.0;
            return;
        }
        voice.attackPosition =
            std::clamp (progress, 0.0, 1.0)
            * voice.attackSamples;
        voice.envelope =
            std::min (
                1.0,
                voice.attackPosition / voice.attackSamples);
    }

    void processEvent (const MidiEvent& event) noexcept
    {
        if (event.note < 0
            || event.note > 127
            || event.velocity < 0
            || event.velocity > 127)
            return;

        switch (event.type)
        {
        case MidiEvent::Type::NoteOff:
            noteOff (event.note);
            return;
        case MidiEvent::Type::NoteOn:
            if (event.velocity == 0)
            {
                noteOff (event.note);
                return;
            }
            noteOn (
                event.note,
                static_cast<float> (event.velocity) / 127.0F);
            return;
        }
    }

    void noteOn (const int note, const float velocity) noexcept
    {
        Voice* selected = nullptr;
        for (auto& voice : voices)
        {
            if (voice.active
                && ! voice.releasing
                && voice.note == note)
            {
                selected = &voice;
                break;
            }
        }
        if (selected == nullptr)
        {
            for (auto& voice : voices)
            {
                if (! voice.active)
                {
                    selected = &voice;
                    break;
                }
            }
        }
        if (selected == nullptr)
        {
            selected = &voices[0];
            for (auto& voice : voices)
                if (voice.serial < selected->serial)
                    selected = &voice;
        }

        const auto serial = ++nextVoiceSerial;
        *selected = {};
        selected->active = true;
        selected->note = note;
        selected->velocity = velocity;
        selected->phaseStep =
            phaseSteps[static_cast<std::size_t> (note)];
        selected->attackSamples =
            static_cast<double> (config.attackSeconds)
            * sampleRate;
        selected->envelope =
            selected->attackSamples > 0.0 ? 0.0 : 1.0;
        selected->noiseState =
            0x9E3779B9U
            ^ static_cast<std::uint32_t> (note) * 0x85EBCA6BU
            ^ static_cast<std::uint32_t> (serial);
        if (selected->noiseState == 0)
            selected->noiseState = 1;
        selected->serial = serial;
    }

    void noteOff (const int note) noexcept
    {
        for (auto& voice : voices)
        {
            if (! voice.active || voice.releasing || voice.note != note)
                continue;

            voice.releaseSamples =
                static_cast<double> (config.releaseSeconds)
                * sampleRate;
            if (voice.releaseSamples <= 0.0
                || voice.envelope <= 0.0)
            {
                voice.active = false;
                continue;
            }
            voice.releasing = true;
            voice.releasePosition = 0.0;
            voice.releaseStartEnvelope = voice.envelope;
        }
    }

    [[nodiscard]] static double advanceEnvelope (Voice& voice) noexcept
    {
        const double output = voice.envelope;
        if (voice.releasing)
        {
            voice.releasePosition += 1.0;
            if (voice.releasePosition >= voice.releaseSamples)
            {
                voice.active = false;
                voice.envelope = 0.0;
            }
            else
            {
                voice.envelope =
                    voice.releaseStartEnvelope
                    * (1.0
                       - voice.releasePosition
                             / voice.releaseSamples);
            }
        }
        else
        {
            if (voice.attackSamples <= 0.0)
            {
                voice.envelope = 1.0;
            }
            else
            {
                voice.attackPosition += 1.0;
                voice.envelope = std::min (
                    1.0,
                    voice.attackPosition / voice.attackSamples);
            }
        }
        return output;
    }

    [[nodiscard]] float sourceSample (Voice& voice) noexcept
    {
        if (config.source == SourceType::Noise)
            return noiseSample (voice.noiseState);

        const auto tablePosition =
            voice.phase * static_cast<double> (wavetableSize);
        const auto first =
            static_cast<std::size_t> (tablePosition)
            % wavetableSize;
        const auto second = (first + 1) % wavetableSize;
        const float fraction =
            static_cast<float> (tablePosition)
            - static_cast<float> (first);
        const auto& table =
            config.source == SourceType::Saw
                ? sawTable
                : sineTable;
        return table[first]
               + (table[second] - table[first]) * fraction;
    }

    static void advancePhase (Voice& voice) noexcept
    {
        voice.phase =
            std::fmod (voice.phase + voice.phaseStep, 1.0);
    }

    SourceProcessorConfig config {};
    double sampleRate = defaultSampleRate;
    std::array<double, 128> phaseSteps {};
    std::array<float, wavetableSize> sineTable {};
    std::array<float, wavetableSize> sawTable {};
    std::array<Voice, voiceCount> voices {};
    float leftGain = 0.0F;
    float rightGain = 0.0F;
    std::uint64_t nextVoiceSerial = 0;
};

SourceProcessor::SourceProcessor()
    : impl (std::make_unique<Impl>())
{
}

SourceProcessor::~SourceProcessor() = default;

void SourceProcessor::prepare (const double sampleRate)
{
    impl->prepare (sampleRate);
}

void SourceProcessor::configure (
    const SourceProcessorConfig& config)
{
    impl->configure (config);
}

void SourceProcessor::reset() noexcept
{
    impl->reset();
}

void SourceProcessor::processBlock (
    float* left,
    float* right,
    const std::size_t sampleCount,
    const MidiEvent* events,
    const std::size_t eventCount) noexcept
{
    impl->processBlock (
        left,
        right,
        sampleCount,
        events,
        eventCount);
}

} // namespace solstice::synth
