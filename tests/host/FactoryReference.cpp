// Offline Factory recorder for tools/differential/factory_reference.py.
#include "Equator2ReferenceState.h"
#include "LiveAudioEngine.h"
#include "PresetReload.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using solstice::host::HostSession;
using solstice::host::MidiRenderEvent;
using solstice::host::pumpMessages;
using namespace std::chrono_literals;

constexpr std::size_t preRoll = 24576;
constexpr std::size_t frames = 168000;
constexpr int channel = 2;

auto render (HostSession& session, const std::vector<MidiRenderEvent>& events, std::size_t count)
{
    // A message callback during offline processing can cut a playing voice.
    auto worker = std::async (std::launch::async, [&] { return session.renderTimeline (events, count); });
    if (worker.wait_for (120s) != std::future_status::ready)
        std::_Exit (70);
    auto result = worker.get();
    if (! result.ok())
        throw std::runtime_error (result.error);
    if (result.channels != 2)
        throw std::runtime_error ("The Factory comparison needs stereo audio.");
    return result;
}

void apply (HostSession& session, const juce::ValueTree& preset)
{
    differential::Equator2ReferenceState state;
    if (auto error = state.read (session); ! error.empty())
        throw std::runtime_error (error);
    if (auto error = state.apply (session, preset); ! error.empty())
        throw std::runtime_error (error);
    for (int attempt = 0; attempt < 40; ++attempt)
    {
        pumpMessages (50);
        differential::Equator2ReferenceState current;
        if (auto error = current.read (session); ! error.empty())
            throw std::runtime_error (error);
        if (current.core.getChildWithName ("EQUATOR_PRESET")["uuid"] == preset["uuid"])
            return;
    }
    throw std::runtime_error ("Equator2 did not load the Factory preset.");
}

void prime (HostSession& session, const juce::ValueTree& preset)
{
    solstice::host::makeHostSessionEngine (session)->reset();
    apply (session, preset);
    const auto block = std::async (std::launch::async, [&]
    {
        return session.renderMidi ({}, HostSession::blockSize);
    }).get();
    if (! block.ok())
        throw std::runtime_error (block.error);
    apply (session, preset);
}

int prepare (HostSession& session, const juce::ValueTree& preset, int pitch, juce::uint8 velocity)
{
    const std::vector<MidiRenderEvent> probe {
        {512, juce::MidiMessage::noteOn (channel, pitch, velocity)},
        {24000, juce::MidiMessage::noteOff (channel, pitch)}};
    const auto deadline = std::chrono::steady_clock::now() + 180s;
    float previous = 0.0F;
    int stable = 0;
    for (int attempt = 1; std::chrono::steady_clock::now() < deadline; ++attempt)
    {
        prime (session, preset);
        pumpMessages (250);
        const auto sound = render (session, probe, 32768);
        float peak = 0.0F;
        for (std::size_t i = 4096 * 2; i < 24000 * 2; ++i)
            peak = std::max (peak, std::abs (sound.interleavedSamples[i]));
        stable = peak > 0.0001F && std::abs (peak - previous) <= 0.15F * std::max (peak, previous)
            ? stable + 1 : 0;
        previous = peak;
        if (stable == 2)
        {
            // The third note can outlast the silent lead-in. Reset before the
            // recording, while the instrument and its sample banks stay loaded.
            prime (session, preset);
            pumpMessages (250);
            render (session, {}, 96000);
            return attempt;
        }
    }
    throw std::runtime_error ("The Factory preset did not reach a stable level.");
}

void record (HostSession& session, const juce::var& request)
{
    const auto* notes = request["notes"].getArray();
    if (notes == nullptr || notes->isEmpty() || static_cast<int> (request["frames"]) != frames)
        throw std::runtime_error ("Invalid Factory timeline.");
    const std::filesystem::path path (request["out"].toString().toWideCharPointer());
    if (std::filesystem::exists (path))
        throw std::runtime_error ("The Factory recording already exists.");
    const auto xml = juce::XmlDocument::parse (juce::File (request["preset"].toString()));
    if (! xml || ! xml->hasTagName ("EQUATOR_PRESET") || ! xml->hasAttribute ("uuid"))
        throw std::runtime_error ("Cannot read the Factory preset.");
    const auto velocity = static_cast<juce::uint8> (static_cast<int> (request["velocity"]));
    const auto attempts = prepare (session, juce::ValueTree::fromXml (*xml),
                                   static_cast<int> (request["probeNote"]), velocity);
    std::vector<MidiRenderEvent> events;
    const auto frame = [] (double seconds)
    {
        return preRoll + static_cast<std::size_t> (std::llround (seconds * HostSession::sampleRate));
    };
    for (const auto& note : *notes)
    {
        const int pitch = note[0];
        events.push_back ({frame (note[1]), juce::MidiMessage::noteOn (channel, pitch, velocity)});
        events.push_back ({frame (note[2]), juce::MidiMessage::noteOff (channel, pitch)});
    }
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
    {
        if (a.sampleOffset != b.sampleOffset)
            return a.sampleOffset < b.sampleOffset;
        return a.message.isNoteOff() && b.message.isNoteOn();
    });
    const auto start = preRoll + static_cast<std::size_t> (std::max (0, session.latencyFrames()));
    const auto total = start + frames + 4096;
    const auto sound = render (session, events, total);
    // Keep the original repeat check and host history. Only the first take is scored.
    render (session, {}, 96000);
    const auto repeat = render (session, events, total);
    const auto rms = [start] (const auto& take)
    {
        double sum = 0.0;
        for (auto i = start * 2; i < (start + frames) * 2; ++i)
        {
            const double sample = take.interleavedSamples[i];
            sum += sample * sample;
        }
        return std::sqrt (sum / (frames * 2));
    };
    std::ofstream output (path, std::ios::binary);
    output.write (reinterpret_cast<const char*> (sound.interleavedSamples.data() + start * 2),
                  frames * 2 * sizeof (float));
    output.close();
    if (! output)
        throw std::runtime_error ("Cannot create the Factory recording.");
    pumpMessages (100);
    std::cout << "ok {\"settled\":true,\"readyAttempts\":" << attempts
              << ",\"rms\":" << rms (sound) << ",\"rmsRepeat\":" << rms (repeat) << "}" << std::endl;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto loaded = HostSession::loadEquator2Reference (LR"(C:\Program Files\Common Files\VST3\Equator2.vst3)");
    if (! loaded.ok())
    {
        std::cout << "err: " << loaded.error << std::endl;
        return 1;
    }
    std::string line;
    while (std::getline (std::cin, line))
    {
        try
        {
            record (*loaded.session, juce::JSON::parse (juce::String (line)));
        }
        catch (const std::exception& error)
        {
            std::cout << "err: " << error.what() << std::endl;
            return 1;
        }
    }
}
