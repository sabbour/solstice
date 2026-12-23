// Local PRISM diagnosis tool: renders an installed preset in Equator2.vst3.
// It reads one JSON request per stdin line:
// {"preset": path, "notes": [[midi, start, end], ...], "frames": N, "out": path,
//  "velocity": 100, "channel": 2}
// Each request loads a new Equator2 instance, applies the preset bytes, waits until
// the voice sounds, renders the notes on one MIDI channel as renderPrismNotes does,
// and writes `frames` interleaved stereo float32 samples after the pre-roll and the
// plugin latency. It prints "ok {json}" or "err: message". Run one process at a time.
#include "HostSession.h"
#include "LiveAudioEngine.h"
#include "PresetReload.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using solstice::host::HostSession;
using solstice::host::MidiRenderEvent;
using solstice::host::RenderResult;

constexpr auto referencePath = LR"(C:\Program Files\Common Files\VST3\Equator2.vst3)";
constexpr auto coreMarker = 0xFF470020U;
constexpr std::size_t preRoll = 24576;
constexpr std::size_t latencyPad = 4096;

struct State {
    std::unique_ptr<juce::XmlElement> wrapper;
    juce::ValueTree core;
};

std::string readState(HostSession& session, State& out)
{
    const auto state = session.getState();
    if (! state.ok())
        return state.error;
    out.wrapper = juce::AudioProcessor::getXmlFromBinary(
        state.bytes.data(), static_cast<int>(state.bytes.size()));
    if (out.wrapper == nullptr)
        return "invalid state wrapper";
    const auto* component = out.wrapper->getChildByName("IComponent");
    if (component == nullptr)
        return "no IComponent";
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding(component->getAllSubText()) || data.getSize() <= 4)
        return "invalid component payload";
    juce::MemoryInputStream stream(data, false);
    if (static_cast<std::uint32_t>(stream.readInt()) != coreMarker)
        return "unknown component layout";
    stream.readString();
    out.core = juce::ValueTree::readFromStream(stream);
    return out.core.hasType("Eq2CoreState") ? std::string {} : "unknown core state";
}

std::string applyPreset(HostSession& session, const std::string& bytes)
{
    State state;
    if (auto error = readState(session, state); ! error.empty())
        return error;
    const auto xml = juce::XmlDocument::parse(juce::String::fromUTF8(bytes.data(), static_cast<int>(bytes.size())));
    if (xml == nullptr)
        return "preset is not XML";
    const auto requested = juce::ValueTree::fromXml(*xml);
    const auto previous = state.core.getChildWithName("EQUATOR_PRESET");
    if (! previous.isValid())
        return "state has no preset";
    const auto index = state.core.indexOf(previous);
    state.core.removeChild(index, nullptr);
    state.core.addChild(requested, index, nullptr);
    state.core.setProperty("modified", false, nullptr);
    juce::MemoryOutputStream component;
    component.writeInt(static_cast<int>(coreMarker));
    component.writeString(requested.getProperty("uuid").toString());
    state.core.writeToStream(component);
    auto* node = state.wrapper->getChildByName("IComponent");
    node->deleteAllChildElements();
    node->addTextElement(component.getMemoryBlock().toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary(*state.wrapper, wrapped);
    solstice::host::PluginStateBlob blob;
    const auto* start = static_cast<const std::byte*>(wrapped.getData());
    blob.bytes.assign(start, start + wrapped.getSize());
    if (const auto loaded = session.setState(blob); ! loaded.ok())
        return loaded.error;
    for (int attempt = 0; attempt < 40; ++attempt) {
        solstice::host::pumpMessages(50);
        State current;
        if (auto error = readState(session, current); ! error.empty())
            return error;
        if (current.core.getChildWithName("EQUATOR_PRESET").getProperty("uuid").toString()
            == requested.getProperty("uuid").toString())
            return {};
    }
    return "Equator2 did not load the preset";
}

RenderResult renderOffline(HostSession& session, const std::vector<MidiRenderEvent>& events,
                           std::size_t frames)
{
    // Do not run the message loop while Equator2 renders.
    auto future = std::async(std::launch::async, [&] { return session.renderTimeline(events, frames, 120.0); });
    if (future.wait_for(std::chrono::seconds(120)) != std::future_status::ready)
        std::_Exit(70);
    return future.get();
}

double peak(const RenderResult& render, std::size_t from, std::size_t to)
{
    double value = 0.0;
    for (auto i = from * 2; i < std::min(to * 2, render.interleavedSamples.size()); ++i)
        value = std::max(value, static_cast<double>(std::abs(render.interleavedSamples[i])));
    return value;
}

std::string handle(const juce::var& request, std::string& info)
{
    std::ifstream input(request["preset"].toString().toStdString(), std::ios::binary);
    if (! input)
        return "preset: open failed";
    const std::string bytes {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    const auto frames = static_cast<std::size_t>(static_cast<juce::int64>(request["frames"]));
    if (frames == 0 || frames > 960000)
        return "frames must be between 1 and 960000";
    const int velocity = request.hasProperty("velocity") ? static_cast<int>(request["velocity"]) : 100;
    const int channel = request.hasProperty("channel") ? static_cast<int>(request["channel"]) : 2;

    auto loaded = HostSession::loadEquator2Reference(referencePath);
    if (! loaded.ok())
        return "load: " + loaded.error;
    auto& session = *loaded.session;
    const auto prime = [&]() -> std::string {
        solstice::host::makeHostSessionEngine(session)->reset();
        if (auto error = applyPreset(session, bytes); ! error.empty())
            return error;
        const auto block = session.renderMidi({}, 512);
        if (! block.ok())
            return block.error;
        return applyPreset(session, bytes);
    };
    if (auto error = prime(); ! error.empty())
        return "apply: " + error;

    // Wait until a held probe note sounds, so samples and wavetables are ready.
    const int probeNote = request.hasProperty("probeNote") ? static_cast<int>(request["probeNote"]) : 60;
    std::vector<MidiRenderEvent> probe {
        {512, juce::MidiMessage::noteOn(channel, probeNote, static_cast<juce::uint8>(velocity))},
        {24000, juce::MidiMessage::noteOff(channel, probeNote)}};
    const int pumpMs = request.hasProperty("pumpMs") ? static_cast<int>(request["pumpMs"]) : 250;
    const bool reprime = request.hasProperty("reprime") ? static_cast<bool>(request["reprime"]) : true;
    int attempts = 0;
    double readyPeak = 0.0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    do {
        solstice::host::pumpMessages(pumpMs);
        const auto ready = renderOffline(session, probe, 32768);
        if (! ready.ok())
            return "readiness: " + ready.error;
        ++attempts;
        readyPeak = peak(ready, 4096, 24000);
        if (readyPeak > 1.0e-4)
            break;
        if (reprime)
            if (auto error = prime(); ! error.empty())
                return "re-prime: " + error;
    } while (std::chrono::steady_clock::now() < deadline);
    solstice::host::pumpMessages(250);
    // Let the probe note release fully before the real render.
    (void) renderOffline(session, {}, 96000);

    const auto latency = static_cast<std::size_t>(std::max(0, session.latencyFrames()));
    std::vector<MidiRenderEvent> events;
    if (const auto* notes = request["notes"].getArray()) {
        std::vector<std::pair<std::size_t, juce::MidiMessage>> list;
        for (const auto& note : *notes) {
            const auto on = preRoll + static_cast<std::size_t>(std::llround(static_cast<double>(note[1]) * 48000.0));
            const auto off = preRoll + static_cast<std::size_t>(std::llround(static_cast<double>(note[2]) * 48000.0));
            list.push_back({on, juce::MidiMessage::noteOn(channel, static_cast<int>(note[0]), static_cast<juce::uint8>(velocity))});
            list.push_back({off, juce::MidiMessage::noteOff(channel, static_cast<int>(note[0]))});
        }
        // Same order as renderPrismNotes: per sample, a note off before the next note on.
        std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first)
                return a.first < b.first;
            return a.second.isNoteOff() && b.second.isNoteOn();
        });
        for (auto& item : list)
            events.push_back({item.first, item.second});
    }
    const auto total = preRoll + frames + latency + latencyPad;
    const auto render = renderOffline(session, events, total);
    if (! render.ok())
        return "render: " + render.error;
    std::ofstream out(request["out"].toString().toStdString(), std::ios::binary);
    out.write(reinterpret_cast<const char*>(render.interleavedSamples.data() + (preRoll + latency) * 2),
              static_cast<std::streamsize>(frames * 2 * sizeof(float)));
    if (! out)
        return "write failed";
    info = "{\"latency\":" + std::to_string(latency) + ",\"readyAttempts\":" + std::to_string(attempts)
        + ",\"readyPeak\":" + std::to_string(readyPeak) + "}";
    solstice::host::pumpMessages(100);
    return {};
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    // Keep the Equator2 module mapped for the process, as the differential harness does.
    juce::DynamicLibrary module;
    {
        const std::filesystem::path bundle(referencePath);
        const auto binary = std::filesystem::is_directory(bundle)
            ? bundle / "Contents" / "x86_64-win" / bundle.filename() : bundle;
        module.open(juce::String(binary.wstring().c_str()));
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> descriptions;
        format.findAllTypesForFile(descriptions, juce::File(bundle.wstring().c_str()).getFullPathName());
    }
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty())
            continue;
        std::string error, info;
        try {
            error = handle(juce::JSON::parse(juce::String(line)), info);
        } catch (const std::exception& exception) {
            error = exception.what();
        }
        std::cout << (error.empty() ? "ok " + info : "err: " + error) << std::endl;
    }
    return 0;
}
