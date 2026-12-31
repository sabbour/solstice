#include "MidiTransformer.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace solstice::synth
{
namespace
{
constexpr std::array<int, 7> major {{0, 2, 4, 5, 7, 9, 11}};
constexpr std::array<int, 7> minor {{0, 2, 3, 5, 7, 8, 10}};
constexpr std::array<std::array<std::int16_t, 12>, 6> maqamOffsets {{
    {{0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50}},
    {{0, 0, -50, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {{0, 0, 0, 0, 0, 0, 0, 0, 0, -50, 0, 0}},
    {{0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, 0}},
    {{0, 0, -50, 0, 0, 0, 0, 0, 0, -50, 0, 0}},
    {{0, 0, 0, 0, -50, 0, 0, 0, 0, -50, 0, 0}},
}};

// Scale steps above the held degree, in ChordShape order. A 9th or 11th adds one tone to the triad.
struct ShapeSteps
{
    std::size_t count;
    std::array<int, 3> steps;
};
constexpr std::array<ShapeSteps, 9> shapeSteps {{
    {0, {}}, {1, {{4}}}, {2, {{2, 4}}}, {2, {{3, 4}}},
    {3, {{2, 4, 5}}}, {3, {{2, 4, 6}}}, {3, {{2, 4, 8}}}, {3, {{2, 4, 10}}},
    {2, {{4, 11}}}
}};

int scalePitch (int index, const SmartChordConfig& config)
{
    const auto& intervals = config.scale == PerformanceScale::Major ? major : minor;
    return config.root + intervals[static_cast<std::size_t> (index % 7)] + 12 * (index / 7);
}

int wrap (int value)
{
    return (value % 12 + 12) % 12;
}

std::uint32_t randomNext (std::uint32_t& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

std::uint8_t streamIndex (std::uint8_t stream)
{
    return static_cast<std::uint8_t> (std::min<std::size_t> (stream, 31));
}

int tunedPitch (const int pitch, const int tuningCents) noexcept
{
    return 100 * pitch + tuningCents;
}
}

TuningSettings makeTuningSettings (
    const TuningMode mode, const int tonic, const std::uint64_t modeRevision) noexcept
{
    return makeTuningSettings (
        mode, MaqamProfile::RastUpperRast, tonic, modeRevision);
}

TuningSettings makeTuningSettings (
    const TuningMode mode, const MaqamProfile profile, const int tonic,
    const std::uint64_t modeRevision) noexcept
{
    TuningSettings settings;
    settings.mode = mode;
    settings.profile = profile;
    settings.tonic = tonic;
    settings.modeRevision = modeRevision;
    const auto profileId = static_cast<int> (profile);
    if (mode != TuningMode::Maqam || !validMaqamProfile (profileId)
        || tonic < 0 || tonic >= 12)
        return settings;
    for (std::size_t pitchClass = 0; pitchClass < settings.cents.size(); ++pitchClass)
        settings.cents[(static_cast<std::size_t> (tonic) + pitchClass) % settings.cents.size()]
            = maqamOffsets[static_cast<std::size_t> (profileId)][pitchClass];
    return settings;
}

bool validTuningSettings (const TuningSettings& settings) noexcept
{
    if (settings.mode != TuningMode::Standard
        && settings.mode != TuningMode::QuarterToneKeys
        && settings.mode != TuningMode::Maqam)
        return false;
    if (!validMaqamProfile (static_cast<int> (settings.profile))
        || settings.tonic < 0 || settings.tonic >= 12)
        return false;
    return settings.cents == makeTuningSettings (
        settings.mode, settings.profile, settings.tonic,
        settings.modeRevision).cents;
}

bool sameTuningSettings (
    const TuningSettings& a, const TuningSettings& b) noexcept
{
    return a.mode == b.mode && a.profile == b.profile
        && a.tonic == b.tonic && a.modeRevision == b.modeRevision
        && a.cents == b.cents;
}

bool validPerformanceConfig (const PerformanceConfig& config) noexcept
{
    const auto& chords = config.chords;
    if (chords.root < 0 || chords.root > 11 || (chords.scale != PerformanceScale::Major
        && chords.scale != PerformanceScale::Minor) || chords.strum < -100 || chords.strum > 100
        || chords.subdivision < 0 || chords.subdivision >= static_cast<int> (performanceDivisions.size())
        || config.patternId < 0 || config.patternId > 255
        || config.swing < 0 || config.swing > 100 || config.freeBeatMs < 50 || config.freeBeatMs > 2000
        || (config.arpStart != ArpStart::KeyPress && config.arpStart != ArpStart::DawGrid))
        return false;
    for (const auto shape : chords.shapes)
        if (shape < ChordShape::Off || shape > ChordShape::DoubleFifth)
            return false;
    for (const auto& layer : config.layers)
    {
        if (layer.hits < 0 || layer.hits > 32 || layer.offset < 0 || layer.offset > 32
            || layer.octaves < 1 || layer.octaves > 4 || layer.gate < 1 || layer.gate > 100
            || layer.feel < ArpFeel::Straight || layer.feel > ArpFeel::Triplet
            || layer.order < ArpOrder::AsPlayed || layer.order > ArpOrder::ChordRepeat)
            return false;
        if (layer.fineSubdivision >= 0)
        {
            if (layer.fineSubdivision >= static_cast<int> (performanceDivisions.size()))
                return false;
        }
        else if (layer.fineSubdivision != -1 || (layer.rate != 1 && layer.rate != 2 && layer.rate != 4
            && layer.rate != 8 && layer.rate != 16 && layer.rate != 32 && layer.rate != 64 && layer.rate != 128))
            return false;
    }
    for (const auto& layer : config.routes)
        for (std::size_t index = 0; index < layer.size(); ++index)
        {
            const auto& route = layer[index];
            if (route.source < ArpSource::None || route.source > ArpSource::Press4
                || route.amount < -arpRouteLimits[index] || route.amount > arpRouteLimits[index]
                || (route.source == ArpSource::None && (route.amount != 0 || route.bypassed)))
                return false;
        }
    for (std::size_t row = 0; row < config.pads.size(); ++row)
        if (! validPerformancePad (config.pads[row], row))
            return false;
    return true;
}

BeatDivision performanceDivision (const ArpLayer& layer) noexcept
{
    if (layer.fineSubdivision >= 0 && layer.fineSubdivision < static_cast<int> (performanceDivisions.size()))
        return performanceDivisions[static_cast<std::size_t> (layer.fineSubdivision)];
    if (layer.rate != 1 && layer.rate != 2 && layer.rate != 4 && layer.rate != 8 && layer.rate != 16
        && layer.rate != 32 && layer.rate != 64 && layer.rate != 128)
        return {1, 2};
    const int numerator = layer.feel == ArpFeel::Dotted ? 3 : layer.feel == ArpFeel::Triplet ? 2 : 1;
    const int denominator = layer.feel == ArpFeel::Dotted ? 2 : layer.feel == ArpFeel::Triplet ? 3 : 1;
    const int n = 4 * numerator, d = layer.rate * denominator;
    const int gcd = std::gcd (n, d);
    return {n / gcd, d / gcd};
}

int performanceRingLength (const ArpLayer& layer) noexcept
{
    return performanceDivision (layer).denominator % 3 == 0 ? 24 : 16;
}

bool samePerformanceConfig (const PerformanceConfig& a, const PerformanceConfig& b) noexcept
{
    const auto& x = a.chords;
    const auto& y = b.chords;
    if (x.enabled != y.enabled || x.root != y.root || x.scale != y.scale || x.shapes != y.shapes
        || x.bass != y.bass || x.invert != y.invert || x.strum != y.strum || x.gestures != y.gestures
        || x.subdivision != y.subdivision || a.arpeggiator != b.arpeggiator || a.patternId != b.patternId || a.swing != b.swing
        || a.hold != b.hold || a.sync != b.sync || a.freeBeatMs != b.freeBeatMs || a.arpStart != b.arpStart
        || a.routes != b.routes || a.audioEffects != b.audioEffects)
        return false;
    for (std::size_t i = 0; i < a.pads.size(); ++i)
    {
        const auto& l = a.pads[i];
        const auto& r = b.pads[i];
        if (l.effect != r.effect || l.x != r.x || l.y != r.y || l.hold != r.hold || l.contact != r.contact)
            return false;
    }
    for (std::size_t i = 0; i < a.layers.size(); ++i)
    {
        const auto& l = a.layers[i];
        const auto& r = b.layers[i];
        if (l.hits != r.hits || l.offset != r.offset || l.rate != r.rate || l.feel != r.feel
            || l.fineSubdivision != r.fineSubdivision || l.octaves != r.octaves
            || l.order != r.order || l.gate != r.gate)
            return false;
    }
    return true;
}

bool MidiTransformer::gesture (const MidiEvent& event) noexcept
{
    return (event.type == MidiEvent::Type::PitchBend && event.value >= 0 && event.value <= 16383)
        || (event.type == MidiEvent::Type::ControlChange && event.controller == 74
            && event.value >= 0 && event.value <= 127)
        || (event.type == MidiEvent::Type::ChannelPressure && event.value >= 0 && event.value <= 127);
}

void MidiTransformer::rememberGesture (const MidiEvent& event) noexcept
{
    auto& state = gestures[event.local ? 1 : 0][static_cast<std::size_t> (event.channel - 1)];
    const auto set = [&] (Gesture& target)
    {
        if (event.type == MidiEvent::Type::PitchBend) { target.bend = event.value; target.hasBend = true; }
        if (event.type == MidiEvent::Type::ControlChange) { target.slide = event.value; target.hasSlide = true; }
        if (event.type == MidiEvent::Type::ChannelPressure) { target.pressure = event.value; target.hasPressure = true; }
    };
    set (state);
    for (auto& key : keys)
        if (key.active && key.held && key.channel == event.channel && key.local == event.local)
            set (key.gesture);
}

void MidiTransformer::reset() noexcept
{
    keys = {};
    tones = {};
    layerTones = {};
    clocks = {};
    values = {};
    gestures = {};
    nextKey = 0;
    nextStrike = 0;
    limit = false;
}

void MidiTransformer::adoptFrom (const MidiTransformer& previous) noexcept
{
    if (rate == previous.rate)
    {
        *this = previous;
    }
}

void MidiTransformer::beginBlock (double sampleRate, double newTempo, const PerformanceConfig& value,
                                  std::uint64_t frameNumber) noexcept
{
    beginBlockImpl (sampleRate, newTempo, value, {}, frameNumber, {+[] (void*, const MidiEvent&) {}, nullptr});
}

bool MidiTransformer::gridStart() const noexcept
{
    return config.arpStart == ArpStart::DawGrid && config.sync && transport.playing && std::isfinite (transport.ppq);
}

void MidiTransformer::alignToGrid (Clock& clock) noexcept
{
    if (! gridStart())
        return;
    const auto division = performanceDivision (clock.settings);
    const auto interval = static_cast<long double> (division.numerator) / division.denominator;
    const auto perBeat = static_cast<long double> (rate) * 60.0L / transport.gridBpm (tempo);
    const auto beat = static_cast<long double> (transport.ppq)
        + static_cast<long double> (now - blockStart) / perBeat;
    clock.grid = true;
    clock.gridBeat = std::ceil (beat / interval - 1.0e-9L) * interval;
    placeOnGrid (clock);
}

void MidiTransformer::placeOnGrid (Clock& clock) noexcept
{
    // The host PPQ carries rounding, so a key on a line keeps that line.
    const auto perBeat = static_cast<long double> (rate) * 60.0L / transport.gridBpm (tempo);
    clock.phaseStep = clock.step;
    clock.phaseBeat = std::fmod (clock.gridBeat, 0.5L);
    clock.anchorShift = swingShift (clock, clock.step, clock.swing, perBeat);
    const auto offset = std::ceil ((clock.gridBeat - static_cast<long double> (transport.ppq)) * perBeat
                                   + clock.anchorShift - 1.0e-6L);
    const auto planned = static_cast<std::int64_t> (blockStart) + static_cast<std::int64_t> (std::max (0.0L, offset));
    clock.start = std::max (planned, static_cast<std::int64_t> (now));
    clock.anchor = clock.start;
}

void MidiTransformer::beginBlockImpl (double sampleRate, double newTempo, const PerformanceConfig& value,
                                      const PerformanceTransport& hostTransport, std::uint64_t frameNumber,
                                      Emit emit) noexcept
{
    const bool stopGestures = transport.playing && ! hostTransport.playing
        && config.chords.enabled && config.chords.gestures != ChordGestures {};
    transport = hostTransport;
    const bool initialized = nextKey != 0 || now != 0 || blockStart != 0 || frameNumber != 0
        || active() || std::any_of (keys.begin(), keys.end(), [] (const Key& key) { return key.active; });
    if (sampleRate > 0.0 && sampleRate <= 384000.0 && std::isfinite (sampleRate))
        rate = sampleRate;
    const double targetTempo = std::isfinite (newTempo) && newTempo > 0.0 ? newTempo : 120.0;
    const auto old = config;
    if (validPerformanceConfig (value))
        config = value;
    const bool change = ! samePerformanceConfig (old, config);
    const bool chordChange = old.chords.enabled != config.chords.enabled || (config.chords.enabled
        && (old.chords.root != config.chords.root || old.chords.scale != config.chords.scale
            || old.chords.shapes != config.chords.shapes || old.chords.bass != config.chords.bass
            || old.chords.invert != config.chords.invert || old.chords.gestures != config.chords.gestures));
    now = frameNumber;
    blockStart = frameNumber;
    const bool switchTool = old.arpeggiator != config.arpeggiator || chordChange;
    if ((change && switchTool) || stopGestures)
    {
        if (! old.chords.enabled && ! old.arpeggiator)
            for (const auto& key : keys)
                if (key.active)
                {
                    MidiEvent off;
                    off.type = MidiEvent::Type::NoteOff;
                    off.note = key.note;
                    off.velocity = 0;
                    off.channel = key.channel;
                    off.local = key.local;
                    off.stream = key.stream;
                    off.tuningCents = key.outputTuningCents (key.note);
                    emit (off);
                }
        for (auto& tone : tones)
            if (tone.active)
                release (tone, 0, emit);
        for (auto& stream : clocks)
            for (auto& clock : stream)
                releaseClock (clock, 0, emit);
        tones = {};
        clocks = {};
        if (stopGestures)
        {
            keys = {};
            gestures = {};
        }
        for (auto& key : keys)
            if (key.active)
            {
                key.frame = now;
                if (old.arpeggiator && ! config.arpeggiator && ! key.held)
                    key = {};
            }
        if (initialized)
            rebuild (emit);
    }
    if (change && ! config.arpeggiator && config.chords.enabled
        && (old.chords.subdivision != config.chords.subdivision || old.chords.strum != config.chords.strum))
        for (auto& tone : tones)
            if (tone.active && tone.pending)
                if (const auto* key = owner (tone))
                    schedule (tone, *key);
    if (change && old.hold && ! config.hold)
    {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i].active && ! keys[i].held)
            {
                releaseKey (i, 0, emit);
                keys[i] = {};
            }
        for (std::size_t stream = 0; stream < clocks.size(); ++stream)
            stopEmpty (stream, emit);
    }
    if (change && config.arpeggiator)
    {
        bool added = false;
        for (auto& stream : clocks)
            for (std::size_t layer = 0; layer < stream.size(); ++layer)
            {
                const auto& hits = config.routes[layer][2];
                if (config.layers[layer].hits == 0 && old.layers[layer].hits != 0
                    && (hits.bypassed || hits.amount == 0 || !(availableSources & (1U << static_cast<int> (hits.source)))))
                    releaseClock (stream[layer], 0, emit);
                else if (old.layers[layer].hits == 0 && config.layers[layer].hits != 0)
                    added = true;
            }
        if (added)
            rebuild (emit);
    }
    if ((config.sync && targetTempo != tempo) || old.sync != config.sync
        || (! config.sync && old.freeBeatMs != config.freeBeatMs))
    {
        for (auto& stream : clocks)
            for (auto& clock : stream)
                if (clock.running)
                {
                    const auto planned = clock.start;
                    const auto elapsed = std::max (0.0L, static_cast<long double> (static_cast<std::int64_t> (frameNumber) - clock.start));
                    const auto fraction = elapsed / clock.duration;
                    const auto oldTempo = tempo;
                    tempo = targetTempo;
                    clock.duration = duration (clock, clock.step, clock.swing);
                    const auto shift = swingShift (clock, clock.step, clock.swing, beatSamples());
                    tempo = oldTempo;
                    if (static_cast<std::int64_t> (frameNumber) >= stepDeadline (clock) && clock.started)
                    {
                        clock.boundary = true;
                        clock.start = static_cast<std::int64_t> (frameNumber);
                        clock.anchorShift = 0.0L;
                    }
                    else
                    {
                        clock.start = static_cast<std::int64_t> (frameNumber) - static_cast<std::int64_t> (fraction * clock.duration);
                        if (clock.started)
                            clock.anchorShift = shift;
                    }
                    clock.anchor = clock.start;
                    clock.anchorFraction = 0.0L;
                    clock.anchorStep = clock.step;
                    const auto division = performanceDivision (clock.settings);
                    const auto beat = config.sync ? 60.0L / targetTempo : static_cast<long double> (config.freeBeatMs) / 1000.0L;
                    clock.base = static_cast<long double> (rate) * beat * division.numerator / division.denominator;
                    // A clock before its first strike keeps its planned start. The grid pass below moves it.
                    if (! clock.started)
                        clock.start = clock.anchor = planned;
                }
    }
    tempo = targetTempo;
    for (auto& stream : clocks)
        for (auto& clock : stream)
        {
            if (! clock.running || clock.started || ! clock.grid)
                continue;
            if (! gridStart())
            {
                clock.grid = false;
                clock.start = clock.anchor = static_cast<std::int64_t> (now);
                clock.phaseBeat = clock.anchorShift = 0.0L;
                continue;
            }
            const auto division = performanceDivision (clock.settings);
            const auto interval = static_cast<long double> (division.numerator) / division.denominator;
            const auto ppq = static_cast<long double> (transport.ppq);
            const auto sample = transport.gridBpm (tempo) / (static_cast<long double> (rate) * 60.0L);
            // Place the start again from the current beat, also when the old start is this sample.
            // A jump of the DAW position takes the next line after the new position.
            if (ppq > clock.gridBeat + (clock.anchorShift + 1.0L) * sample || clock.gridBeat - ppq > interval + 1.0e-9L)
                clock.gridBeat = std::ceil (ppq / interval - 1.0e-9L) * interval;
            placeOnGrid (clock);
        }
}

void MidiTransformer::inputImpl (const MidiEvent& event, Emit emit) noexcept
{
    if (event.type == MidiEvent::Type::Reset) { reset(); emit (event); return; }
    if (event.type == MidiEvent::Type::MidiOverflow)
    {
        clearOrigin (event.local, emit);
        limit = true;
        emit (event);
        return;
    }
    if (event.channel < 1 || event.channel > 16)
        return;
    now = blockStart + event.sampleOffset;
    if (event.type == MidiEvent::Type::NoteOn && event.velocity == 0)
    {
        auto off = event;
        off.type = MidiEvent::Type::NoteOff;
        if (active())
            inputImpl (off, emit);
        else
        {
            mirror (off);
            emit (event);
        }
        return;
    }
    if (event.type == MidiEvent::Type::NoteOn || event.type == MidiEvent::Type::NoteOff)
    {
        if (event.note < 0 || event.note > 127 || event.velocity < 0 || event.velocity > 127)
            return;
        if (active())
            keyEvent (event, emit);
        else
        {
            mirror (event);
            emit (event);
        }
        return;
    }
    if (event.type == MidiEvent::Type::AllNotesOff || event.type == MidiEvent::Type::AllSoundOff)
    {
        if (active())
            clearChannel (event, emit);
        else
        {
            for (auto& key : keys)
                if (key.active && key.channel == event.channel && key.local == event.local)
                    key = {};
            emit (event);
        }
        return;
    }
    if (gesture (event))
    {
        auto output = event;
        if (! event.globalBend)
        {
            rememberGesture (event);
            if (config.chords.enabled && config.chords.gestures != ChordGestures {})
                for (auto& key : keys)
                    if (key.active && key.held && key.channel == event.channel && key.local == event.local
                        && key.degree >= 0)
                    {
                        if (voiceChord (key) && ! config.arpeggiator)
                            updateChord (key, emit);
                        if (event.type == MidiEvent::Type::PitchBend && key.direction != 0)
                            output.value = 8192;
                    }
        }
        emit (output);
    }
}

std::size_t MidiTransformer::keyIndex (const MidiEvent& event) const noexcept
{
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i].active && keys[i].local == event.local && keys[i].stream == streamIndex (event.stream)
            && keys[i].channel == event.channel && keys[i].note == event.note)
            return i;
    return keys.size();
}

void MidiTransformer::mirror (const MidiEvent& event) noexcept
{
    auto index = keyIndex (event);
    if (event.type == MidiEvent::Type::NoteOff)
    {
        if (index < keys.size())
            keys[index] = {};
        return;
    }
    if (index == keys.size())
    {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (! keys[i].active) { index = i; break; }
        if (index == keys.size())
        {
            index = 0;
            for (std::size_t i = 1; i < keys.size(); ++i)
                if (keys[i].serial < keys[index].serial)
                    index = i;
        }
    }
    auto& key = keys[index];
    key = {};
    key.active = key.held = true;
    key.local = event.local;
    key.channel = event.channel;
    key.note = event.note;
    key.stream = streamIndex (event.stream);
    key.velocity = event.velocity;
    key.tuningCents = event.tuningCents;
    key.hasTuningTable = event.hasTuningTable;
    key.tuningCentsTable = event.tuningCentsTable;
    key.frame = now;
    key.serial = ++nextKey;
    key.gesture = gestures[event.local ? 1 : 0][static_cast<std::size_t> (event.channel - 1)];
}

bool MidiTransformer::hasKeys (std::size_t stream) const noexcept
{
    return std::any_of (keys.begin(), keys.end(), [stream] (const Key& key)
        { return key.active && key.stream == stream; });
}

void MidiTransformer::releaseKey (std::size_t index, int velocity, Emit emit, bool silence) noexcept
{
    const auto remove = [&] (Tone& tone, int layer)
    {
        if (! tone.active || (tone.owners & (1U << index)) == 0)
            return;
        tone.owners &= static_cast<std::uint16_t> (~(1U << index));
        if (tone.owners == 0)
        {
            if (silence && tone.serial != 0)
            {
                MidiEvent off;
                off.type = MidiEvent::Type::AllSoundOff;
                off.channel = tone.channel;
                off.local = tone.local;
                off.stream = tone.stream;
                off.performanceSerial = tone.serial;
                off.tuningCents = tone.tuningCents;
                off.sampleOffset = now - blockStart;
                emit (off);
            }
            else
                release (tone, velocity, emit, layer);
            tone = {};
        }
        else if (tone.pending)
            if (const auto* remaining = owner (tone))
                schedule (tone, *remaining);
    };
    if (config.arpeggiator)
    {
        for (std::size_t layer = 0; layer < layerTones.size(); ++layer)
            for (auto& tone : layerTones[layer])
                remove (tone, static_cast<int> (layer));
    }
    else
        for (auto& tone : tones)
            remove (tone, -1);
}

void MidiTransformer::pitches (Key& key) noexcept
{
    key.count = 0;
    key.degree = key.melody = -1;
    key.direction = 0;
    key.open = key.seventh = false;
    const auto add = [&] (int pitch)
    {
        if (pitch >= 0 && pitch <= 127 && key.count < key.pitches.size())
            key.pitches[key.count++] = pitch;
    };
    if (! config.chords.enabled)
    {
        add (key.note);
        return;
    }
    const int degree = (key.note - config.chords.root) % 12;
    const auto& intervals = config.chords.scale == PerformanceScale::Major ? major : minor;
    int index = -1;
    for (std::size_t i = 0; i < intervals.size(); ++i)
        if (wrap (degree) == intervals[i]) { index = static_cast<int> (i); break; }
    if (index < 0 || config.chords.shapes[static_cast<std::size_t> (index)] == ChordShape::Off)
    {
        add (key.note);
        return;
    }
    const auto shape = config.chords.shapes[static_cast<std::size_t> (index)];
    const auto& steps = shapeSteps[static_cast<std::size_t> (shape)];
    if (config.chords.bass)
        add (key.note - 12);
    add (key.note);
    for (std::size_t step = 0; step < steps.count; ++step)
        add (key.note + scalePitch (index + steps.steps[step], config.chords) - scalePitch (index, config.chords));
    // Auto Invert keeps its Triad scope. The live evidence covers only root-position voicings of the other shapes.
    if (config.chords.invert && shape == ChordShape::Triad)
    {
        int best = 0, distance = 10000;
        const auto start = config.chords.bass && key.note >= 12 ? 1U : 0U;
        const auto base = key.pitches;
        const auto count = key.count;
        const Key* preceding = nullptr;
        for (std::size_t i = 0; i < keys.size(); ++i)
        {
            const auto& previous = keys[i];
            if (! previous.active || previous.stream != key.stream || previous.channel != key.channel
                || previous.local != key.local || previous.serial >= key.serial)
                continue;
            if (preceding == nullptr || previous.serial > preceding->serial)
                preceding = &previous;
        }
        if (preceding != nullptr)
        {
            auto previous = preceding->pitches;
            for (std::size_t i = 1; i < preceding->count; ++i)
                for (auto j = i; j > 0 && previous[j] < previous[j - 1]; --j)
                    std::swap (previous[j], previous[j - 1]);
            for (int inversion = 0; inversion < 3; ++inversion)
            {
                int sum = 0;
                std::array<int, 4> candidate {};
                std::size_t available = 0;
                for (std::size_t tone = start; tone < count; ++tone)
                {
                    const auto position = start + (tone - start + inversion) % (count - start);
                    int pitch = base[position];
                    if (position < tone)
                        pitch += 12;
                    if (pitch <= 127)
                        candidate[available++] = pitch;
                }
                for (std::size_t i = 1; i < available; ++i)
                    for (auto j = i; j > 0 && candidate[j] < candidate[j - 1]; --j)
                        std::swap (candidate[j], candidate[j - 1]);
                const auto matches = std::min (available, preceding->count - (preceding->count > 3 ? 1U : 0U));
                for (std::size_t tone = 0; tone < matches; ++tone)
                    sum += std::abs (candidate[tone] - previous[tone + (preceding->count > 3 ? 1U : 0U)]);
                if (sum < distance) { distance = sum; best = inversion; }
            }
        }
        if (best > 0)
        {
            for (std::size_t tone = start; tone < count; ++tone)
            {
                const auto position = start + (tone - start + best) % (count - start);
                key.pitches[tone] = base[position] + (position < tone ? 12 : 0);
            }
        }
    }
    std::size_t valid = 0;
    for (std::size_t i = 0; i < key.count; ++i)
        if (key.pitches[i] >= 0 && key.pitches[i] <= 127)
            key.pitches[valid++] = key.pitches[i];
    key.count = valid;
    if (valid > 0 && config.chords.gestures != ChordGestures {})
    {
        key.degree = index;
        key.original = key.pitches;
        key.originalCount = valid;
        key.melody = key.pitches[valid - 1];
        voiceChord (key);
    }
}

bool MidiTransformer::voiceChord (Key& key) noexcept
{
    const auto& switches = config.chords.gestures;
    const auto seventh = switches.press && key.gesture.pressure > (key.seventh ? 80 : 95);
    const auto open = switches.slide && key.gesture.slide > (key.open ? 80 : 95);
    const double distance = (key.gesture.bend - 8192) * static_cast<double> (bendRange) / 8192.0;
    const int direction = ! switches.glide ? 0
        : distance >= 1.0 || (key.direction > 0 && distance >= 0.5) ? 1
        : distance <= -1.0 || (key.direction < 0 && distance <= -0.5) ? -1 : 0;
    if (key.seventh == seventh && key.open == open && key.direction == direction)
        return false;
    key.seventh = seventh;
    key.open = open;
    key.direction = direction;
    key.count = 0;
    const auto add = [&] (int pitch)
    {
        const auto end = key.pitches.begin() + key.count;
        if (pitch >= 0 && pitch <= 127 && std::find (key.pitches.begin(), end, pitch) == end)
            key.pitches[key.count++] = pitch;
    };
    const auto& intervals = config.chords.scale == PerformanceScale::Major ? major : minor;
    const auto inner = config.chords.bass && key.note >= 12 ? 2U : 1U;
    for (std::size_t i = 0; i < key.originalCount; ++i)
    {
        auto pitch = key.original[i];
        if (i + 1 == key.originalCount)
        {
            if (direction != 0)
            {
                pitch += direction;
                if (std::find (intervals.begin(), intervals.end(), wrap (pitch - config.chords.root)) == intervals.end())
                    pitch += direction;
            }
            key.melody = pitch;
        }
        else if (open && i == inner)
            pitch += 12;
        add (pitch);
    }
    if (seventh)
        add (key.note + scalePitch (key.degree + 6, config.chords) - scalePitch (key.degree, config.chords));
    return true;
}

void MidiTransformer::updateChord (Key& key, Emit emit) noexcept
{
    const auto mask = static_cast<std::uint16_t> (1U << (&key - keys.data()));
    const auto end = key.pitches.begin() + key.count;
    for (auto& tone : tones)
        if ((tone.owners & mask) != 0 && std::find (key.pitches.begin(), end, tone.pitch) == end)
        {
            tone.owners &= static_cast<std::uint16_t> (~mask);
            if (tone.owners == 0)
            {
                release (tone, 0, emit);
                tone = {};
            }
            else if (tone.pending)
                if (const auto* remaining = owner (tone))
                    schedule (tone, *remaining);
        }
    addTones (key, emit, Attack::Gesture);
}

const MidiTransformer::Key* MidiTransformer::owner (const Tone& tone) const noexcept
{
    const Key* found = nullptr;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if ((tone.owners & (1U << i)) != 0 && keys[i].active
            && (found == nullptr || keys[i].serial < found->serial))
            found = &keys[i];
    return found;
}

void MidiTransformer::schedule (Tone& tone, const Key& key) noexcept
{
    tone.deadline = strumDeadline (key, tone.pitch, tone.tuningCents);
}

std::uint64_t MidiTransformer::strumDeadline (const Key& key, int pitch, int tuningCents) const noexcept
{
    const bool roll = config.chords.gestures.strike && key.degree >= 0;
    if (config.chords.strum == 0 && ! roll)
        return key.frame;
    decltype (key.pitches) sorted {};
    std::size_t count = 0;
    for (std::size_t i = 0; i < key.count; ++i)
        if (key.pitches[i] >= 0 && key.pitches[i] <= 127)
            sorted[count++] = tunedPitch (
                key.pitches[i], key.outputTuningCents (key.pitches[i]));
    for (std::size_t i = 1; i < count; ++i)
        for (auto j = i; j > 0 && sorted[j] < sorted[j - 1]; --j)
            std::swap (sorted[j], sorted[j - 1]);
    std::size_t position = 0;
    for (std::size_t i = 0; i < count; ++i)
        if (sorted[i] == tunedPitch (pitch, tuningCents))
            position = config.chords.strum < 0 ? count - 1 - i : i;
    const auto amount = static_cast<long double> (std::abs (config.chords.strum)) / 100.0L;
    auto gap = static_cast<long double> (rate) * (amount == 0 ? 0.03L : std::pow (amount, 10.0L / 3.0L));
    if (roll)
        gap *= (127 - key.velocity) / 126.0L;
    return static_cast<std::uint64_t> (deadline (static_cast<std::int64_t> (key.frame), gap * position));
}

std::int64_t MidiTransformer::deadline (std::int64_t start, long double span) noexcept
{
    return start + static_cast<std::int64_t> (std::ceil (std::max (0.0L, span) - 1.0e-9L));
}

void MidiTransformer::emitGesture (const Key& key, std::uint64_t serial, int layer, Emit emit) noexcept
{
    const auto send = [&] (MidiEvent::Type type, int value, int controller = 0)
    {
        MidiEvent event;
        event.type = type;
        event.sampleOffset = now - blockStart;
        event.channel = key.channel;
        event.local = key.local;
        event.stream = key.stream;
        event.value = value;
        event.controller = controller;
        event.performanceSerial = serial;
        event.performanceLayer = static_cast<std::int8_t> (layer);
        emit (event);
    };
    if (key.gesture.hasBend) send (MidiEvent::Type::PitchBend, key.direction != 0 ? 8192 : key.gesture.bend);
    if (key.gesture.hasSlide) send (MidiEvent::Type::ControlChange, key.gesture.slide, 74);
    if (key.gesture.hasPressure) send (MidiEvent::Type::ChannelPressure, key.gesture.pressure);
}

void MidiTransformer::strike (Tone& tone, const Key& key, int layer, Emit emit) noexcept
{
    tone.serial = (1ULL << 63) | ++nextStrike;
    MidiEvent event;
    event.type = MidiEvent::Type::NoteOn;
    event.sampleOffset = now - blockStart;
    event.note = tone.pitch;
    event.velocity = key.velocity;
    event.channel = key.channel;
    event.local = key.local;
    event.stream = key.stream;
    event.performanceSerial = tone.serial;
    event.performanceLayer = static_cast<std::int8_t> (layer);
    tone.tuningCents = key.outputTuningCents (tone.pitch);
    event.tuningCents = tone.tuningCents;
    emit (event);
    emitGesture (key, tone.serial, layer, emit);
}

void MidiTransformer::release (const Tone& tone, int velocity, Emit emit, int layer) noexcept
{
    if (! tone.active || tone.serial == 0)
        return;
    MidiEvent event;
    event.type = MidiEvent::Type::NoteOff;
    event.sampleOffset = now - blockStart;
    event.note = tone.pitch;
    event.velocity = velocity;
    event.channel = tone.channel;
    event.local = tone.local;
    event.stream = tone.stream;
    event.performanceSerial = tone.serial;
    event.performanceLayer = static_cast<std::int8_t> (layer);
    event.tuningCents = tone.tuningCents;
    emit (event);
}

void MidiTransformer::releaseClock (Clock& clock, int velocity, Emit emit) noexcept
{
    if (! clock.gate)
        return;
    for (auto& tone : layerTones[clock.layer])
        if (tone.active && tone.stream == clock.stream)
        {
            release (tone, velocity, emit, clock.layer);
            tone = {};
        }
    clock.gate = false;
}

void MidiTransformer::rebuild (Emit emit) noexcept
{
    for (auto& key : keys)
        if (key.active)
        {
            pitches (key);
            if (! active())
            {
                MidiEvent event;
                event.type = MidiEvent::Type::NoteOn;
                event.sampleOffset = now - blockStart;
                event.note = key.note;
                event.velocity = key.velocity;
                event.channel = key.channel;
                event.local = key.local;
                event.stream = key.stream;
                event.tuningCents = key.outputTuningCents (key.note);
                emit (event);
            }
            else if (! config.arpeggiator)
                addTones (key, emit, Attack::Rebuild);
            else if (key.held)
            {
                auto& stream = clocks[key.stream];
                for (std::size_t layer = 0; layer < stream.size(); ++layer)
                    if (! stream[layer].running)
                    {
                        auto& clock = stream[layer];
                        clock = {};
                        clock.running = true;
                        clock.start = static_cast<std::int64_t> (now);
                        clock.anchor = clock.start;
                        clock.layer = static_cast<std::int8_t> (layer);
                        clock.settings = config.layers[layer];
                        clock.swing = config.swing;
                        clock.duration = duration (clock, 0, clock.swing);
                        const auto division = performanceDivision (clock.settings);
                        const auto beat = config.sync ? 60.0L / tempo : static_cast<long double> (config.freeBeatMs) / 1000.0L;
                        clock.base = static_cast<long double> (rate) * beat * division.numerator / division.denominator;
                        clock.random = 0x9E3779B9U ^ static_cast<std::uint32_t> ((key.stream + 1) * 97 + layer);
                        alignToGrid (clock);
                    }
            }
        }
    for (auto& tone : tones)
        if (tone.active && tone.pending && tone.deadline <= now)
            if (const auto* key = owner (tone))
            {
                tone.pending = false;
                strike (tone, *key, -1, emit);
            }
}

void MidiTransformer::keyEvent (const MidiEvent& event, Emit emit) noexcept
{
    auto index = keyIndex (event);
    if (event.type == MidiEvent::Type::NoteOff)
    {
        if (index == keys.size())
            return;
        auto& key = keys[index];
        if (config.arpeggiator && config.hold)
        {
            key.held = false;
            return;
        }
        if (! config.arpeggiator && config.chords.gestures.lift && event.velocity > 0)
            for (auto& tone : tones)
                if (tone.owners == (1U << index) && tone.pitch == key.melody && ! tone.pending)
                {
                    tone.owners = 0;
                    tone.liftVelocity = event.velocity;
                    tone.deadline = static_cast<std::uint64_t> (deadline (static_cast<std::int64_t> (now),
                        rate * 0.2L * event.velocity / 127));
                    break;
                }
        releaseKey (index, event.velocity, emit);
        key = {};
        if (config.arpeggiator)
            stopEmpty (streamIndex (event.stream), emit);
        if (config.chords.gestures != ChordGestures {} || ! hasKeys (streamIndex (event.stream)))
        {
            const bool channelHeld = std::any_of (keys.begin(), keys.end(), [&] (const Key& candidate)
                { return candidate.active && candidate.channel == event.channel && candidate.local == event.local; });
            if (! channelHeld)
                gestures[event.local ? 1 : 0][static_cast<std::size_t> (event.channel - 1)] = {};
        }
        return;
    }
    if (index < keys.size())
    {
        releaseKey (index, 0, emit);
    }
    else
    {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (! keys[i].active) { index = i; break; }
        if (index == keys.size()) { limit = true; return; }
    }
    auto& key = keys[index];
    key = {};
    key.active = key.held = true;
    key.local = event.local;
    key.channel = event.channel;
    key.note = event.note;
    key.stream = streamIndex (event.stream);
    key.velocity = event.velocity;
    key.tuningCents = event.tuningCents;
    key.hasTuningTable = event.hasTuningTable;
    key.tuningCentsTable = event.tuningCentsTable;
    key.frame = now;
    key.serial = ++nextKey;
    key.gesture = gestures[event.local ? 1 : 0][static_cast<std::size_t> (event.channel - 1)];
    pitches (key);
    if (! config.arpeggiator)
    {
        for (auto& tone : tones)
            if (tone.liftVelocity && tone.channel == key.channel && tone.local == key.local)
            {
                release (tone, tone.liftVelocity, emit);
                tone = {};
            }
        addTones (key, emit, Attack::Strike);
        return;
    }
    auto& stream = clocks[key.stream];
    for (std::size_t layer = 0; layer < stream.size(); ++layer)
        if (! stream[layer].running)
        {
            auto& clock = stream[layer];
            clock = {};
            clock.running = true;
            clock.start = static_cast<std::int64_t> (now);
            clock.anchor = clock.start;
            clock.layer = static_cast<std::int8_t> (layer);
            clock.settings = config.layers[layer];
            clock.swing = config.swing;
            clock.duration = duration (clock, 0, clock.swing);
            const auto division = performanceDivision (clock.settings);
            const auto beat = config.sync ? 60.0L / tempo : static_cast<long double> (config.freeBeatMs) / 1000.0L;
            clock.base = static_cast<long double> (rate) * beat * division.numerator / division.denominator;
            clock.random = 0x9E3779B9U ^ static_cast<std::uint32_t> ((key.stream + 1) * 97 + layer);
            alignToGrid (clock);
        }
}

void MidiTransformer::addTones (const Key& key, Emit emit, Attack attack) noexcept
{
    const auto mask = static_cast<std::uint16_t> (1U << (&key - keys.data()));
    for (std::size_t i = 0; i < key.count; ++i)
    {
        const auto pitch = key.pitches[i];
        Tone* tone = nullptr;
        for (auto& candidate : tones)
            if (candidate.active && candidate.pitch == pitch && candidate.channel == key.channel
                && candidate.local == key.local && candidate.stream == key.stream
                && candidate.tuningCents == key.outputTuningCents (pitch))
            { tone = &candidate; break; }
        if (tone == nullptr)
            for (auto& candidate : tones)
                if (! candidate.active) { tone = &candidate; break; }
        if (tone == nullptr)
            for (auto& candidate : tones)
                if (candidate.liftVelocity)
                {
                    release (candidate, candidate.liftVelocity, emit);
                    candidate = {};
                    tone = &candidate;
                    break;
                }
        if (tone == nullptr) { limit = true; continue; }
        if ((tone->owners & mask) != 0)
            continue;
        if (! tone->active)
        {
            *tone = {};
            tone->active = true;
            tone->pending = true;
            tone->pitch = pitch;
            tone->channel = key.channel;
            tone->local = key.local;
            tone->stream = key.stream;
            tone->tuningCents = key.outputTuningCents (pitch);
        }
        tone->liftVelocity = 0;
        tone->owners |= mask;
        if (attack == Attack::Gesture)
            tone->deadline = now;
        else if (const auto* first = owner (*tone))
            schedule (*tone, *first);
        if (attack != Attack::Rebuild && tone->pending && tone->deadline <= now)
        {
            tone->pending = false;
            strike (*tone, key, -1, emit);
        }
    }
}

void MidiTransformer::stopEmpty (std::size_t stream, Emit emit) noexcept
{
    if (hasKeys (stream))
        return;
    for (auto& clock : clocks[stream])
    {
        releaseClock (clock, 0, emit);
        clock = {};
    }
}

void MidiTransformer::clearChannel (const MidiEvent& event, Emit emit) noexcept
{
    for (auto& tone : tones)
        if (tone.liftVelocity && tone.channel == event.channel && tone.local == event.local)
        {
            auto off = event;
            off.performanceSerial = tone.serial;
            off.stream = tone.stream;
            off.note = tone.pitch;
            emit (off);
            tone = {};
        }
    const auto stream = streamIndex (event.stream);
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        auto& key = keys[i];
        if (! key.active || key.channel != event.channel || key.local != event.local
            || (config.arpeggiator && key.stream != stream))
            continue;
        releaseKey (i, event.velocity, emit, event.type == MidiEvent::Type::AllSoundOff);
        key = {};
    }
    for (std::size_t s = 0; s < clocks.size(); ++s)
        stopEmpty (s, emit);
    if (! std::any_of (keys.begin(), keys.end(), [&] (const Key& key)
        { return key.active && key.channel == event.channel && key.local == event.local; }))
        gestures[event.local ? 1 : 0][static_cast<std::size_t> (event.channel - 1)] = {};
}

void MidiTransformer::clearOrigin (bool local, Emit emit) noexcept
{
    for (auto& tone : tones)
        if (tone.liftVelocity && tone.local == local)
        {
            release (tone, 0, emit);
            tone = {};
        }
    for (auto& key : keys)
        if (key.active && key.local == local)
        {
            MidiEvent event;
            event.type = MidiEvent::Type::AllSoundOff;
            event.channel = key.channel;
            event.local = local;
            event.stream = key.stream;
            clearChannel (event, emit);
        }
    gestures[local ? 1 : 0] = {};
}

std::size_t MidiTransformer::choices (std::size_t stream, std::array<Choice, toneCapacity>& output) const noexcept
{
    std::size_t count = 0;
    for (std::size_t index = 0; index < keys.size(); ++index)
    {
        const auto& key = keys[index];
        if (! key.active || key.stream != stream)
            continue;
        const auto ownerBit = static_cast<std::uint16_t> (1U << index);
        for (std::size_t p = 0; p < key.count; ++p)
        {
            const int pitch = key.pitches[p];
            // Studio Player applies Strum before the Arpeggiator: a strummed tone joins the pattern at its deadline.
            if (strumDeadline (key, pitch, key.outputTuningCents (pitch)) > now)
                continue;
            bool found = false;
            for (std::size_t i = 0; i < count; ++i)
                if (output[i].pitch == pitch
                    && output[i].tuningCents == key.outputTuningCents (pitch)
                    && output[i].key->channel == key.channel
                    && output[i].key->local == key.local)
                {
                    if (key.serial < output[i].key->serial)
                        output[i].key = &key;
                    output[i].owners |= ownerBit;
                    found = true;
                    break;
                }
            if (! found && count < output.size())
                output[count++] = {
                    &key, pitch, key.outputTuningCents (pitch), ownerBit};
        }
    }
    return count;
}

MidiTransformer::Choice MidiTransformer::choice (std::size_t stream, std::size_t layer, const ArpLayer& settings) noexcept
{
    std::array<Choice, toneCapacity> list {};
    const auto count = choices (stream, list);
    if (count == 0)
        return {};
    auto& clock = clocks[stream][layer];
    const auto compare = [settings] (const Choice& a, const Choice& b)
    {
        if (settings.order == ArpOrder::AsPlayed)
            return a.key->serial < b.key->serial;
        const auto aPitch = tunedPitch (a.pitch, a.tuningCents);
        const auto bPitch = tunedPitch (b.pitch, b.tuningCents);
        if (aPitch != bPitch)
            return settings.order == ArpOrder::Down || settings.order == ArpOrder::DownUp
                || settings.order == ArpOrder::DownDownUp ? aPitch > bPitch : aPitch < bPitch;
        return a.key->channel < b.key->channel;
    };
    for (std::size_t i = 1; i < count; ++i)
        for (auto j = i; j > 0 && compare (list[j], list[j - 1]); --j)
            std::swap (list[j], list[j - 1]);
    std::size_t available = 0;
    std::array<Choice, toneCapacity * 4> expanded {};
    // Studio Player plays Layer 2 one octave down and Layer 3 one octave up.
    const auto transpose = performanceLayerTranspose[layer];
    for (int octave = 0; octave < settings.octaves; ++octave)
        for (std::size_t i = 0; i < count; ++i)
            if (const auto pitch = list[i].pitch + 12 * octave + transpose; pitch >= 0 && pitch <= 127)
                expanded[available++] = {list[i].key, pitch, list[i].tuningCents, list[i].owners};
    if (available == 0)
        return {};
    if (settings.order == ArpOrder::Random)
        return expanded[static_cast<std::size_t> (randomNext (clock.random)) % available];
    auto cursor = clock.cursor;
    if (settings.order == ArpOrder::AsPlayed || settings.order == ArpOrder::Up || settings.order == ArpOrder::Down)
        return expanded[static_cast<std::size_t> (cursor % available)];
    const auto repeat = settings.order == ArpOrder::UpUpDown || settings.order == ArpOrder::DownDownUp;
    const auto length = available > 1 ? 2 * available - 2 : 1;
    const auto cycle = repeat ? length + available : length;
    const auto position = cursor % cycle;
    if (position < available)
        return expanded[static_cast<std::size_t> (position)];
    const auto backwards = position - available;
    if (repeat)
    {
        if (position < 2 * available)
            return expanded[static_cast<std::size_t> (backwards)];
        return expanded[static_cast<std::size_t> (available - 2 - (position - 2 * available))];
    }
    return expanded[static_cast<std::size_t> (available - 2 - backwards)];
}

long double MidiTransformer::beatSamples() const noexcept
{
    const auto beat = config.sync ? 60.0L / tempo : static_cast<long double> (config.freeBeatMs) / 1000.0L;
    return static_cast<long double> (rate) * beat;
}

long double MidiTransformer::swingShift (const Clock& clock, std::uint64_t step, int swing, long double beat) const noexcept
{
    // Studio Player delays only the steps on odd sixteenth lines, by Swing x 1/12 beat. Other steps stay straight.
    if (swing == 0 || step < clock.phaseStep)
        return 0.0L;
    const auto division = performanceDivision (clock.settings);
    const auto sixteenths = 4.0L * (clock.phaseBeat + static_cast<long double> (step - clock.phaseStep)
                                    * division.numerator / division.denominator);
    const auto line = std::round (sixteenths);
    if (std::abs (sixteenths - line) > 1.0e-6L || std::fmod (std::abs (line), 2.0L) < 0.5L)
        return 0.0L;
    const auto delay = beat * static_cast<long double> (swing) / 1200.0L;
    // Studio Player has no step shorter than 1/32. A finer step keeps its order and plays straight.
    return delay < beat * division.numerator / division.denominator ? delay : 0.0L;
}

long double MidiTransformer::duration (const Clock& clock, std::uint64_t step, int swing) const noexcept
{
    const auto division = performanceDivision (clock.settings);
    const auto beat = beatSamples();
    return beat * division.numerator / division.denominator
        + swingShift (clock, step + 1, swing, beat) - swingShift (clock, step, swing, beat);
}

std::int64_t MidiTransformer::stepDeadline (const Clock& clock) const noexcept
{
    const auto n = clock.step - clock.anchorStep + 1;
    const auto division = performanceDivision (clock.settings);
    const auto beat = clock.base * division.denominator / division.numerator;
    const auto span = clock.base * static_cast<long double> (n) - clock.anchorShift
        + swingShift (clock, clock.step + 1, clock.swing, beat);
    return deadline (clock.anchor, span + clock.anchorFraction);
}

void MidiTransformer::advance (std::size_t stream, std::size_t layer, Emit emit) noexcept
{
    auto& clock = clocks[stream][layer];
    if (! clock.running)
        return;
    const auto end = stepDeadline (clock);
    if (! clock.boundary && static_cast<std::int64_t> (now) < end)
        return;
    releaseClock (clock, 0, emit);
    const bool boundary = clock.boundary;
    clock.start = boundary ? static_cast<std::int64_t> (now) : end;
    clock.boundary = false;
    ++clock.step;
    const auto division = performanceDivision (clock.settings);
    const auto applied = boundary ? 0.0L
        : swingShift (clock, clock.step, clock.swing, clock.base * division.denominator / division.numerator);
    const auto fraction = boundary ? 0.0L : clock.anchorFraction
        + clock.base * static_cast<long double> (clock.step - clock.anchorStep)
        - clock.anchorShift + applied - static_cast<long double> (end - clock.anchor);
    if (boundary)
    {
        clock.anchor = clock.start;
        clock.anchorStep = clock.step;
        clock.anchorFraction = 0.0L;
        clock.anchorShift = 0.0L;
    }
    startStep (stream, layer, applied, fraction, emit);
}

unsigned MidiTransformer::patternMask (const std::array<unsigned, 16>& dependencies) noexcept
{
    unsigned mask = 0;
    if (config.arpeggiator)
        for (const auto& layer : config.routes)
            for (const auto& route : layer)
                if (! route.bypassed && route.amount != 0)
                    mask |= dependencies[static_cast<std::size_t> (route.source)];
    if (hadSources && ! mask)
    {
        values = {};
        for (auto& stream : clocks)
            stream[0].sourcesStarted = false;
    }
    hadSources = mask != 0;
    return mask;
}

void MidiTransformer::startStep (std::size_t stream, std::size_t layer, long double applied,
                                 long double fraction, Emit emit) noexcept
{
    auto& clock = clocks[stream][layer];
    auto selected = config.layers[layer];
    const auto offset = [&] (std::size_t slot)
    {
        const auto& route = config.routes[layer][slot];
        const auto source = values[stream][static_cast<std::size_t> (route.source)];
        return route.bypassed || ! std::isfinite (source) ? 0
            : static_cast<int> (std::round (route.amount * std::clamp (source, -1.0F, 1.0F)));
    };
    const auto shift = offset (0);
    if (selected.fineSubdivision >= 0)
        selected.fineSubdivision = std::clamp (selected.fineSubdivision + shift, 0,
                                               static_cast<int> (performanceDivisions.size()) - 1);
    else if (shift != 0)
        selected.rate = std::clamp (shift > 0 ? selected.rate >> shift : selected.rate << -shift, 1, 128);
    selected.gate = std::clamp (selected.gate + offset (1), 1, 100);
    selected.hits = std::clamp (selected.hits + offset (2), 0, 32);
    selected.offset = std::clamp (selected.offset + offset (3), 0, 32);

    const bool grid = selected.rate != clock.settings.rate || selected.feel != clock.settings.feel
        || selected.fineSubdivision != clock.settings.fineSubdivision;
    clock.settings = selected;
    if (grid || config.swing != clock.swing)
    {
        clock.swing = config.swing;
        clock.anchor = clock.start;
        // Keep the part of the interval before the rounded start across changes of division.
        clock.anchorFraction = fraction;
        clock.anchorStep = clock.step;
        clock.anchorShift = applied;
        // A new step length starts a new straight grid at this step.
        if (grid)
        {
            clock.phaseStep = clock.step;
            clock.phaseBeat = clock.anchorShift = 0.0L;
        }
        const auto next = performanceDivision (clock.settings);
        clock.base = beatSamples() * next.numerator / next.denominator;
    }
    clock.duration = duration (clock, clock.step, clock.swing);
    if (selected.hits == 0)
        return;
    const auto ring = static_cast<std::uint64_t> (performanceRingLength (selected));
    const auto position = (clock.step + 2 * ring - static_cast<std::uint64_t> (selected.offset) % ring) % ring;
    if ((position * static_cast<std::uint64_t> (selected.hits)) % ring >= static_cast<std::uint64_t> (selected.hits))
        return;
    hit (stream, layer, emit);
}

void MidiTransformer::hit (std::size_t stream, std::size_t layer, Emit emit) noexcept
{
    auto& clock = clocks[stream][layer];
    auto& activeTones = layerTones[layer];
    auto slot = activeTones.begin();
    const auto play = [&] (const Choice& found, int transpose)
    {
        const auto pitch = found.pitch + transpose;
        if (pitch < 0 || pitch > 127)
            return;
        while (slot != activeTones.end() && slot->active)
            ++slot;
        if (slot == activeTones.end()) { limit = true; return; }
        auto& tone = *slot++;
        tone.active = true;
        tone.pitch = pitch;
        tone.channel = found.key->channel;
        tone.local = found.key->local;
        tone.stream = found.key->stream;
        tone.owners = found.owners;
        strike (tone, *found.key, static_cast<int> (layer), emit);
        clock.gate = true;
        clock.stream = tone.stream;
    };
    if (clock.settings.order == ArpOrder::ChordRepeat)
    {
        std::array<Choice, toneCapacity> list {};
        const auto count = choices (stream, list);
        if (count == 0)
            return;
        const auto octave = static_cast<int> (clock.cursor % clock.settings.octaves);
        for (std::size_t i = 0; i < count; ++i)
            play (list[i], performanceLayerTranspose[layer] + 12 * octave);
    }
    else
    {
        const auto found = choice (stream, layer, clock.settings);
        if (found.key == nullptr)
            return;
        play (found, 0);
    }
    ++clock.cursor;
}

void MidiTransformer::frameImpl (std::uint64_t frameNumber, Emit emit) noexcept
{
    now = frameNumber;
    if (! active())
        return;
    for (auto& tone : tones)
        if (tone.liftVelocity && frameNumber >= tone.deadline)
        {
            release (tone, tone.liftVelocity, emit);
            tone = {};
        }
        else if (tone.active && tone.pending && frameNumber >= tone.deadline)
        {
            const auto* key = owner (tone);
            if (key != nullptr)
            {
                tone.pending = false;
                strike (tone, *key, -1, emit);
            }
        }
    if (! config.arpeggiator)
        return;
    for (auto& stream : clocks)
        for (auto& clock : stream)
            if (clock.running && clock.gate
                && static_cast<std::int64_t> (now) >= deadline (clock.start, clock.duration * clock.settings.gate / 100.0L))
                releaseClock (clock, 0, emit);
    for (std::size_t stream = 0; stream < clocks.size(); ++stream)
        for (std::size_t layer = 0; layer < clocks[stream].size(); ++layer)
        {
            auto& clock = clocks[stream][layer];
            if (clock.running && ! clock.started)
            {
                if (static_cast<std::int64_t> (now) < clock.start)
                    continue;
                clock.started = true;
                clock.grid = false;
                startStep (stream, layer, clock.anchorShift, 0.0L, emit);
                continue;
            }
            advance (stream, layer, emit);
        }
}

void MidiTransformer::activity (PerformanceActivity& out) const noexcept
{
    out = {};
    out.availableSources = availableSources;
    if (! active())
        return;
    for (std::size_t layer = 0; layer < out.steps.size(); ++layer)
    {
        const Clock* newest = nullptr;
        for (const auto& stream : clocks)
            if (stream[layer].running && stream[layer].started
                && (newest == nullptr || stream[layer].start > newest->start))
                newest = &stream[layer];
        const auto& hits = config.routes[layer][2];
        if (newest != nullptr && (newest->settings.hits > 0 || (! hits.bypassed && hits.amount != 0
            && (availableSources & (1U << static_cast<int> (hits.source))))))
        {
            out.effective[layer] = newest->settings;
            out.steps[layer] = static_cast<int> (newest->step
                % static_cast<std::uint64_t> (performanceRingLength (newest->settings)));
        }
    }
    const auto mark = [&out] (int pitch) {
        if (pitch >= 0 && pitch < 128)
            out.notes[static_cast<std::size_t> (pitch / 64)] |= std::uint64_t {1} << (pitch % 64);
    };
    for (const auto& layer : layerTones)
        for (const auto& tone : layer)
            if (tone.active)
                mark (tone.pitch);
    if (! config.arpeggiator)
        for (const auto& tone : tones)
            if (tone.active && ! tone.pending)
                mark (tone.pitch);
}
} // namespace solstice::synth
