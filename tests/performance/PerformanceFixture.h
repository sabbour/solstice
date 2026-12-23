#pragma once

#include "MidiTransformer.h"
#include "Preset.h"
#include "RuntimePreset.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace performance
{
namespace synth = solstice::synth;
inline constexpr std::size_t releaseFrame = 24000, renderFrames = 48000;
inline constexpr int midiChannel = 2;
inline constexpr auto uuid = "00000000000000000000000000000379";

struct Note
{
    std::size_t frame;
    bool on;
    int pitch, velocity, channel;
    bool local = false;
    int controller = 0, value = 0;
    std::uint64_t serial = 0;
    int layer = -1;
};

struct Parameter
{
    std::string id;
    std::size_t frame;
    float requested, observed;
    bool found = true;
};

struct Scalars
{
    double peak = 0, rms = 0, side = 0, tail = 0;
};

inline synth::PerformanceConfig configuration()
{
    synth::PerformanceConfig config;
    config.chords.enabled = true;
    config.chords.root = 0;
    config.chords.scale = synth::PerformanceScale::Major;
    config.chords.shapes.fill (synth::ChordShape::Triad);
    config.chords.bass = false;
    return config;
}

inline std::string route (const std::string& source, const std::string& destination)
{
    return "    <CONNECTION source=\"" + source + "\" dest=\"" + destination
        + "\" weight=\"1\">\r\n      <CURVE_STATE>\r\n"
        + "        <NODE x=\"0\" y=\"0\" coef=\"0.5\"/>\r\n"
        + "        <NODE x=\"1\" y=\"1\" coef=\"0\"/>\r\n"
        + "      </CURVE_STATE>\r\n    </CONNECTION>\r\n";
}

// noiseType is the Source 1 Noise Type token: "0.0" is White and "1.0" is Pink. Null keeps the default.
inline std::string fixture (const bool broken = false, const bool directSource = false,
                            const char* noiseType = nullptr)
{
    auto baseline = solstice::preset::baseline();
    const auto set = [&] (const std::string& id, const char* value)
    {
        const auto entry = std::find_if (baseline.parameters.begin(), baseline.parameters.end(),
            [&] (const auto& parameter) { return parameter.id == id; });
        if (entry == baseline.parameters.end())
            throw std::runtime_error ("The performance fixture parameter is missing: " + id);
        entry->defaultToken = value;
    };
    for (int i = 1; i <= 6; ++i)
    {
        const auto prefix = "Source " + std::to_string (i);
        set (prefix + " Enabled", i == 1 ? "1" : "0");
        if (i != 1)
            continue;
        set (prefix + " Type", "2");
        set (prefix + " Level", directSource ? "1" : "0");
        for (const auto* bus : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
            set (prefix + " to " + bus + " Mixer Gain",
                 std::string (bus) == "FX 2" ? "1" : "0");
    }
    set ("Output to FX 1 Mixer Gain", "0");
    // The direct baseline needs the Amp Envelope output route. Without it, Equator2 holds each voice at full level.
    set ("Output to FX 2 Mixer Gain", directSource ? "0" : "1");
    set ("Output to Dry Mixer Gain", "0");
    set ("Effect Routing Type", "1");
    set ("Effect 7 Type", "4");
    set ("Effect 7 Enabled", "1");
    set ("Amp Envelope Attack", "0");
    set ("Amp Envelope Release", "0.2");
    auto bytes = solstice::preset::emitCanonical (baseline, uuid);
    // The baseline has no Noise fields, so Equator2 uses Pink. Add the requested type after Source 1 Type.
    if (noiseType != nullptr)
    {
        const auto type = bytes.find ("<PARAM id=\"Source 1 Type\"");
        if (type == std::string::npos)
            throw std::runtime_error ("The performance fixture Source 1 Type is missing.");
        const auto lineStart = bytes.rfind ('\n', type) + 1;
        const auto indent = bytes.substr (lineStart, type - lineStart);
        bytes.insert (bytes.find ('\n', type) + 1,
            indent + "<PARAM id=\"Source 1 Noise Type\" value=\"" + noiseType + "\"/>\r\n");
    }
    const auto first = bytes.find ("<MODMATRIX>");
    const auto last = bytes.find ("</MODMATRIX>", first);
    if (first == std::string::npos || last == std::string::npos)
        throw std::runtime_error ("The performance fixture matrix is missing.");
    const auto routes = directSource ? route ("Amp Envelope:0", "Output Mixer Gain:1")
        : broken ? route ("Macro:0", "Source 1:999")
        : route ("Macro:0", "Source 1:0") + route ("Macro:4", "Effect 7:16");
    bytes.replace (first + std::string_view {"<MODMATRIX>"}.size(),
        last - first - std::string_view {"<MODMATRIX>"}.size(), "\r\n" + routes);
    return bytes;
}

inline synth::MidiEvent key (const std::size_t frame, const int pitch, const int velocity, const bool on)
{
    synth::MidiEvent event;
    event.type = on ? synth::MidiEvent::Type::NoteOn : synth::MidiEvent::Type::NoteOff;
    event.sampleOffset = frame;
    event.note = pitch; event.velocity = velocity; event.channel = midiChannel;
    return event;
}

inline std::vector<Note> fixedNotes()
{
    return {{0, true, 60, 96, midiChannel}, {0, true, 64, 96, midiChannel}, {0, true, 67, 96, midiChannel},
            {releaseFrame, false, 60, 80, midiChannel}, {releaseFrame, false, 64, 80, midiChannel},
            {releaseFrame, false, 67, 80, midiChannel}};
}

inline std::vector<Note> scheduledNotes()
{
    synth::MidiTransformer transformer;
    std::vector<Note> notes;
    const auto emit = [&] (const synth::MidiEvent& event)
    {
        if (event.type == synth::MidiEvent::Type::NoteOn || event.type == synth::MidiEvent::Type::NoteOff)
            notes.push_back ({event.sampleOffset, event.type == synth::MidiEvent::Type::NoteOn,
                event.note, event.velocity, event.channel, event.local, event.controller, event.value,
                event.performanceSerial, event.performanceLayer});
    };
    const auto config = configuration();
    transformer.beginBlock (48000.0, 120.0, config, 0, emit);
    transformer.input (key (0, 60, 96, true), emit);
    for (std::size_t frame = 0; frame < releaseFrame; ++frame)
        transformer.frame (frame, emit);
    transformer.input (key (releaseFrame, 60, 80, false), emit);
    return notes;
}

inline juce::MidiBuffer midi (const std::vector<Note>& notes, const std::size_t start, const std::size_t end)
{
    juce::MidiBuffer result;
    for (const auto& note : notes)
        if (note.frame >= start && note.frame < end)
            result.addEvent (note.on ? juce::MidiMessage::noteOn (note.channel, note.pitch,
                static_cast<std::uint8_t> (note.velocity))
                : juce::MidiMessage::noteOff (note.channel, note.pitch,
                static_cast<std::uint8_t> (note.velocity)), static_cast<int> (note.frame - start));
    return result;
}

inline std::string noteDifference (const std::vector<Note>& expected, const std::vector<Note>& actual)
{
    for (std::size_t i = 0; i < std::max (expected.size(), actual.size()); ++i)
    {
        if (i >= actual.size()) return "MIDI missing event " + std::to_string (i);
        if (i >= expected.size()) return "MIDI extra event " + std::to_string (i);
        const auto& a = expected[i]; const auto& b = actual[i];
        const auto location = "MIDI event " + std::to_string (i);
        if (a.frame != b.frame) return location + " frame " + std::to_string (a.frame) + " != " + std::to_string (b.frame);
        if (a.on != b.on) return location + " kind";
        if (a.pitch != b.pitch) return location + " pitch";
        if (a.velocity != b.velocity) return location + " velocity";
        if (a.channel != b.channel) return location + " channel";
        if (a.local != b.local) return location + " origin";
        if (a.controller != b.controller || a.value != b.value) return location + " controller/value";
    }
    return {};
}

inline std::string parameterDifference (const std::vector<Parameter>& expected,
                                        const std::vector<Parameter>& actual)
{
    for (std::size_t i = 0; i < std::max (expected.size(), actual.size()); ++i)
    {
        if (i >= actual.size()) return "Parameter missing " + expected[i].id;
        if (i >= expected.size()) return "Parameter extra " + actual[i].id;
        const auto& a = expected[i]; const auto& b = actual[i];
        if (a.id != b.id || ! b.found) return "Parameter missing " + a.id;
        if (a.frame != b.frame) return "Parameter frame " + a.id;
        if (! std::isfinite (b.observed) || a.requested != b.requested
            || std::abs (a.requested - b.observed) > 0.001F)
            return "Parameter readback " + a.id;
    }
    return {};
}

inline Scalars scalars (const std::vector<float>& samples, const std::size_t begin = 0)
{
    Scalars result;
    double sum = 0, side = 0, tail = 0;
    std::size_t count = 0, tailCount = 0;
    for (std::size_t i = begin; i + 1 < samples.size(); i += 2)
    {
        const auto left = static_cast<double> (samples[i]), right = static_cast<double> (samples[i + 1]);
        result.peak = std::max (result.peak, std::max (std::abs (left), std::abs (right)));
        sum += (left * left + right * right) / 2;
        side += (left - right) * (left - right) / 4;
        ++count;
        if (i / 2 >= releaseFrame + 12000)
        {
            tail += (left * left + right * right) / 2;
            ++tailCount;
        }
    }
    if (count) { result.rms = std::sqrt (sum / count); result.side = std::sqrt (side / count); }
    if (tailCount) result.tail = std::sqrt (tail / tailCount);
    return result;
}

inline std::string audioDifference (const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.size() != b.size()) return "Audio frame count";
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (! std::isfinite (a[i]) || ! std::isfinite (b[i]))
            return "Audio nonfinite sample " + std::to_string (i);
        if (a[i] != b[i])
            return "Audio sample " + std::to_string (i);
    }
    return {};
}

inline std::string scalarDifference (const Scalars& a, const Scalars& b)
{
    const auto db = [] (const double value) { return 20 * std::log10 (std::max (value, 1e-12)); };
    if (! std::isfinite (a.peak) || ! std::isfinite (b.peak)) return "Audio peak nonfinite";
    if ((a.peak <= 1.0 / 32768) != (b.peak <= 1.0 / 32768)) return "Audio silence";
    if (std::abs (db (a.peak) - db (b.peak)) > 0.05) return "Audio peak";
    if (std::abs (db (a.rms) - db (b.rms)) > 0.05) return "Audio RMS";
    if (std::abs (db (a.side) - db (b.side)) > 0.25) return "Audio side RMS";
    if (std::abs (db (a.tail) - db (b.tail)) > 0.05) return "Audio release tail";
    return {};
}

using Render = std::function<void (juce::AudioBuffer<float>&, juce::MidiBuffer&, std::size_t)>;
inline std::vector<float> render (const std::vector<Note>& notes, const Render& process,
                                  const std::size_t block = 512)
{
    std::vector<float> samples (2 * renderFrames);
    juce::AudioBuffer<float> buffer (2, static_cast<int> (block));
    for (std::size_t frame = 0; frame < renderFrames; frame += block)
    {
        const auto end = std::min (frame + block, renderFrames);
        auto events = midi (notes, frame, end);
        process (buffer, events, frame);
        for (std::size_t i = frame; i < end; ++i)
            for (int c = 0; c < 2; ++c)
                samples[2 * i + static_cast<std::size_t> (c)] = buffer.getSample (c, static_cast<int> (i - frame));
    }
    return samples;
}
} // namespace performance
