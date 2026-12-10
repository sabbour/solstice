#pragma once

#include <cstddef>
#include <memory>

namespace solstice::synth
{

/**
 * One original source shape. This value owns no asset.
 * Any thread can copy it. It cannot fail.
 */
enum class SourceType
{
    Sine,
    Saw,
    Noise
};

/**
 * One copied source configuration. configure clamps level between 0 and 1.
 * It clamps pan between -1 and 1. It clamps times from zero to 60 seconds.
 * Any thread can copy this value. It cannot fail.
 */
struct SourceProcessorConfig
{
    SourceType source = SourceType::Sine;
    float level = 0.2F;
    float pan = 0.0F;
    float attackSeconds = 0.0F;
    float releaseSeconds = 0.1F;
};

/**
 * One MIDI event for one process block. The event owns no message storage.
 * Events enter processBlock in sample-offset order. Invalid types, notes, and
 * velocities are ignored. A NoteOn velocity of zero acts as a note-off.
 */
struct MidiEvent
{
    enum class Type
    {
        NoteOn,
        NoteOff
    };

    Type type = Type::NoteOn;
    std::size_t sampleOffset = 0;
    int note = 60;
    int velocity = 100;
};

/**
 * Realtime source processor contract. The processor owns all voice state.
 * The caller destroys it after audio callbacks stop. prepare, configure, and
 * reset run outside callbacks. processBlock runs only on the audio thread.
 * prepare and configure clamp invalid values. processBlock never throws and
 * allocates no memory.
 */
class Processor
{
public:
    // Destroys the processor. The owner must stop callbacks first.
    virtual ~Processor() = default;

    // Control thread. Prepares timing at one positive sample rate.
    virtual void prepare (double sampleRate) = 0;

    // Control thread. Stores a clamped copy of config.
    virtual void configure (const SourceProcessorConfig& config) = 0;

    // Control thread. Clears voice and deterministic noise state.
    virtual void reset() noexcept = 0;

    // Audio thread. Overwrites output. Invalid events are ignored.
    virtual void processBlock (
        float* left,
        float* right,
        std::size_t sampleCount,
        const MidiEvent* events,
        std::size_t eventCount) noexcept = 0;
};

/**
 * Fixed eight-voice processor for generated Sine, Saw, and Noise sources.
 * Construction owns fixed storage and can throw std::bad_alloc. The owner
 * destroys it after audio callbacks stop. Control calls run outside the audio
 * callback. Invalid control values clamp. Realtime calls never throw.
 */
class SourceProcessor final : public Processor
{
public:
    // Control thread. Allocates fixed processor state and wavetables.
    // Construction can throw std::bad_alloc.
    SourceProcessor();

    // Control thread. Releases state after callbacks stop. Does not throw.
    ~SourceProcessor() override;

    SourceProcessor (const SourceProcessor&) = delete;
    SourceProcessor& operator= (const SourceProcessor&) = delete;

    // Runs outside the callback. Uses 48 kHz when sampleRate is invalid.
    void prepare (double sampleRate) override;

    // Runs outside the callback. Clamps level, pan, and envelope times.
    void configure (const SourceProcessorConfig& config) override;

    // Runs outside the callback. Clears voices and the deterministic noise state.
    void reset() noexcept override;

    // Audio thread. Overwrites stereo output and never allocates.
    void processBlock (
        float* left,
        float* right,
        std::size_t sampleCount,
        const MidiEvent* events,
        std::size_t eventCount) noexcept override;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace solstice::synth
