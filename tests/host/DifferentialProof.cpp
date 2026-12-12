#include <doctest/doctest.h>

#include "DifferentialMetrics.h"
#include "LocalAssetResolver.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "PresetReload.h"
#include "Win.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <future>
#include <iostream>
#include <map>
#include <string_view>

namespace
{
using solstice::host::HostSession;
using solstice::host::RenderResult;
constexpr auto referencePath = LR"(C:\Program Files\Common Files\VST3\Equator2.vst3)";
constexpr auto uuid = "2c1d99b1f8d047889d08e2efb5d5f237";
constexpr auto expectedPresetHash = "68C0BE0BCA26BCE954B297420459A1000255E7773D44654219483DA96AB14163";
constexpr auto coreMarker = 0xFF470020U;
constexpr std::uint32_t renderRate = 48000;
constexpr std::size_t blockSize = 512;
constexpr std::size_t frames = 98304;
static_assert (HostSession::sampleRate == renderRate && HostSession::blockSize == blockSize);
constexpr differential::FrameRange soft {8192, 16384}, loud {57344, 65536};

std::shared_ptr<const solstice::preset::PresetDocument> makePreset()
{
    using namespace solstice::preset;
    auto base = baseline();
    const auto set = [&] (std::string_view id, const char* value)
    {
        const auto parameter = std::find_if (base.parameters.begin(), base.parameters.end(),
                                             [id] (const auto& item) { return item.id == id; });
        CAPTURE(id);
        REQUIRE(parameter != base.parameters.end());
        parameter->defaultToken = value;
    };
    for (int source = 1; source <= 6; ++source)
        set ("Source " + std::to_string (source) + " Enabled", source == 1 ? "1" : "0");
    for (const auto* bus : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
        set (std::string ("Source 1 to ") + bus + " Mixer Gain",
             std::string_view (bus) == "Dry" ? "1" : "0");
    set ("Filter Routing Type", "1");
    set ("Output to FX 1 Mixer Gain", "0");
    set ("Output to FX 2 Mixer Gain", "0");
    set ("Output to Dry Mixer Gain", "0");
    set ("Amp Envelope Level", "0.25");
    set ("Amp Envelope Release", "0.2");
    set ("Preset Level", "1");

    auto bytes = emitCanonical (base, uuid);
    const auto begin = bytes.find ("<MODMATRIX>");
    const auto end = bytes.find ("</MODMATRIX>", begin);
    REQUIRE(begin != std::string::npos);
    REQUIRE(end != std::string::npos);
    const auto body = begin + std::string_view ("<MODMATRIX>").size();
    bytes.replace (body, end - body, "\r\n");
    const auto initial = parse (std::move (bytes));
    REQUIRE(initial.valid());
    auto document = initial.document;
    const auto commit = [&] (const PlanResult& plan)
    {
        REQUIRE(plan.valid());
        const auto result = apply (*document, plan.plan);
        REQUIRE(result.valid());
        document = result.document;
    };
    commit (planSourceType (*document, 1, SourceType::Noise));
    commit (planParamValue (*document, "Source 1 Noise Width", "0"));
    commit (planModMatrixAdd (*document, "Strike 1:0", "Amp Envelope:4"));
    commit (planModMatrixWeight (*document, 0, "0.5"));
    commit (planModMatrixAdd (*document, "Amp Envelope:0", "Output Mixer Gain:2"));
    commit (planModMatrixWeight (*document, 1, "1"));
    return document;
}

struct ReferenceState
{
    std::unique_ptr<juce::XmlElement> wrapper;
    juce::ValueTree core;
};

// The direct Equator2 component contains the same core payload as the Studio
// Player synth node, but has no enclosing graph or bank.
ReferenceState readReferenceState (HostSession& session)
{
    const auto state = session.getState();
    REQUIRE(state.ok());
    auto wrapper = juce::AudioProcessor::getXmlFromBinary (
        state.bytes.data(), static_cast<int> (state.bytes.size()));
    REQUIRE(wrapper != nullptr);
    const auto* component = wrapper->getChildByName ("IComponent");
    REQUIRE(component != nullptr);
    juce::MemoryBlock data;
    REQUIRE(data.fromBase64Encoding (component->getAllSubText()));
    REQUIRE(data.getSize() > 4);
    juce::MemoryInputStream stream (data, false);
    REQUIRE_MESSAGE(static_cast<std::uint32_t> (stream.readInt()) == coreMarker,
                    "Equator2 VST3 component state has an unknown layout.");
    stream.readString();
    auto core = juce::ValueTree::readFromStream (stream);
    REQUIRE(core.hasType ("Eq2CoreState"));
    return {std::move (wrapper), core};
}

void applyReferencePreset (HostSession& session, const std::string& bytes)
{
    auto state = readReferenceState (session);
    const auto xml = juce::XmlDocument::parse (juce::String (bytes));
    REQUIRE(xml != nullptr);
    const auto preset = juce::ValueTree::fromXml (*xml);
    const auto previous = state.core.getChildWithName ("EQUATOR_PRESET");
    REQUIRE(previous.isValid());
    const auto index = state.core.indexOf (previous);
    state.core.removeChild (index, nullptr);
    state.core.addChild (preset, index, nullptr);
    state.core.setProperty ("modified", false, nullptr);
    juce::MemoryOutputStream component;
    component.writeInt (static_cast<int> (coreMarker));
    component.writeString (uuid);
    state.core.writeToStream (component);
    auto* node = state.wrapper->getChildByName ("IComponent");
    node->deleteAllChildElements();
    node->addTextElement (component.getMemoryBlock().toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary (*state.wrapper, wrapped);
    solstice::host::PluginStateBlob blob;
    const auto* start = static_cast<const std::byte*> (wrapped.getData());
    blob.bytes.assign (start, start + wrapped.getSize());
    const auto loaded = session.setState (blob);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    juce::ValueTree readback;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        solstice::host::pumpMessages (50);
        readback = readReferenceState (session).core.getChildWithName ("EQUATOR_PRESET");
        if (readback.getProperty ("uuid").toString() == uuid)
            break;
    }
    REQUIRE_MESSAGE(readback.getProperty ("uuid").toString() == uuid, "Equator2 did not load the fixed preset.");
    std::map<juce::String, juce::String> values;
    for (const auto item : readback)
        if (item.hasType ("PARAM"))
            values.emplace (item["id"].toString(), item["value"].toString());
    for (const auto item : preset)
        if (item.hasType ("PARAM"))
        {
            const auto id = item["id"].toString();
            const auto found = values.find (id);
            CAPTURE(id);
            REQUIRE(found != values.end());
            REQUIRE(found->second.getDoubleValue() == doctest::Approx (item["value"].toString().getDoubleValue())
                    .epsilon (1e-6));
        }
    REQUIRE(preset.getChildWithName ("MODMATRIX").isEquivalentTo (readback.getChildWithName ("MODMATRIX")));
    REQUIRE(preset.getChildWithName ("STRIKE0").isEquivalentTo (readback.getChildWithName ("STRIKE0")));
}

std::vector<solstice::host::MidiRenderEvent> fixedMidi()
{
    return {{1024, juce::MidiMessage::noteOn (2, 60, juce::uint8 (48))},
            {24576, juce::MidiMessage::noteOff (2, 60, juce::uint8 (64))},
            {50176, juce::MidiMessage::noteOn (2, 60, juce::uint8 (112))},
            {73728, juce::MidiMessage::noteOff (2, 60, juce::uint8 (64))}};
}

RenderResult renderNative (const solstice::synth::RuntimePreset& preset,
                           const std::vector<solstice::host::MidiRenderEvent>& events)
{
    const auto processor = std::make_unique<solstice::synth::PresetProcessor> (preset, renderRate);
    const auto adapter = std::make_unique<solstice::synth::PresetProcessorAdapter> (*processor);
    juce::AudioBuffer<float> buffer (2, static_cast<int> (blockSize));
    RenderResult result {{}, renderRate, 2, frames, std::vector<float> (frames * 2)};
    for (std::size_t start = 0; start < frames; start += blockSize)
    {
        juce::MidiBuffer midi;
        for (const auto& event : events)
            if (event.sampleOffset >= start && event.sampleOffset < start + blockSize)
                midi.addEvent (event.message, static_cast<int> (event.sampleOffset - start));
        adapter->processBlock (buffer, midi);
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            result.interleavedSamples[2 * (start + i)] = buffer.getReadPointer (0)[i];
            result.interleavedSamples[2 * (start + i) + 1] = buffer.getReadPointer (1)[i];
        }
    }
    return result;
}

void report (const std::string& presetHash, const std::string& referenceHash,
             const std::vector<solstice::host::MidiRenderEvent>& events,
             const std::array<RenderResult, 2>& reference, const std::array<RenderResult, 2>& native)
{
    using namespace differential;
    const auto measureRepeat = [] (const RenderResult& render)
    {
        CAPTURE(render.error);
        REQUIRE(render.sampleRate == renderRate);
        REQUIRE(render.frames == frames);
        const auto result = measure (render, soft, loud);
        REQUIRE_MESSAGE(result.has_value(), "Render is silent, invalid, or not stereo.");
        return *result;
    };
    const auto r1 = measureRepeat (reference[0]), r2 = measureRepeat (reference[1]);
    const auto n1 = measureRepeat (native[0]), n2 = measureRepeat (native[1]);
    const auto scalar = [&] (double Features::*field, double floor = unitFloor)
    {
        return compare (r1.*field, r2.*field, n1.*field, n2.*field, floor);
    };
    const std::pair<const char*, Metric> metrics[] {
        {"outputRms", scalar (&Features::rms)},
        {"peak", scalar (&Features::peak)},
        {"midRms", scalar (&Features::mid)},
        {"sideRms", scalar (&Features::side)},
        {"spectrumShape", compareShape (r1.spectrum, r2.spectrum, n1.spectrum, n2.spectrum)},
        {"envelopeShape", compareShape (r1.envelope, r2.envelope, n1.envelope, n2.envelope)},
        {"onsetFrame", scalar (&Features::onset, windowFrames)},
        {"strikeResponse", scalar (&Features::modulation)},
    };
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("case", "pink-noise-dry-strike");
    evidence->setProperty ("presetUuid", uuid);
    evidence->setProperty ("presetSha256", juce::String (presetHash));
    evidence->setProperty ("equator2Vst3Sha256", juce::String (referenceHash));
    evidence->setProperty ("assets", juce::Array<juce::var> {});
    evidence->setProperty ("sampleRate", static_cast<int> (renderRate));
    evidence->setProperty ("blockSize", static_cast<int> (blockSize));
    evidence->setProperty ("frames", static_cast<int> (frames));
    evidence->setProperty ("windowFrames", static_cast<int> (windowFrames));
    evidence->setProperty ("softWindowStart", static_cast<int> (soft.begin));
    evidence->setProperty ("softWindowEnd", static_cast<int> (soft.end));
    evidence->setProperty ("loudWindowStart", static_cast<int> (loud.begin));
    evidence->setProperty ("loudWindowEnd", static_cast<int> (loud.end));
    juce::Array<juce::var> midi;
    for (const auto& event : events)
    {
        auto data = std::make_unique<juce::DynamicObject>();
        data->setProperty ("frame", static_cast<int> (event.sampleOffset));
        data->setProperty ("bytes", juce::String::toHexString (
            event.message.getRawData(), event.message.getRawDataSize(), 0));
        midi.add (juce::var (data.release()));
    }
    evidence->setProperty ("midi", midi);
    evidence->setProperty ("equator2RepeatRms", repeatRms (reference[0], reference[1]));
    evidence->setProperty ("solsticeRepeatRms", repeatRms (native[0], native[1]));
    const auto nativeRepeatExact = native[0].interleavedSamples == native[1].interleavedSamples;
    evidence->setProperty ("solsticeRepeatExact", nativeRepeatExact);

    auto results = std::make_unique<juce::DynamicObject>();
    const char* firstMismatch = nativeRepeatExact ? nullptr : "solsticeRepeatExact";
    for (const auto& [name, metric] : metrics)
    {
        results->setProperty (name, scalarEvidence (metric));
        if (firstMismatch == nullptr && ! metric.matches())
            firstMismatch = name;
    }
    if (firstMismatch != nullptr)
        evidence->setProperty ("firstMismatch", firstMismatch);
    evidence->setProperty ("status", firstMismatch == nullptr ? "match-within-tolerance" : "mismatch");
    const auto mismatch = firstMismatch != nullptr ? results->getProperty (firstMismatch) : juce::var {};
    evidence->setProperty ("metrics", juce::var (results.release()));
    const auto output = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
        .getSiblingFile ("equator2-differential.json");
    REQUIRE(output.replaceWithText (juce::JSON::toString (juce::var (evidence.release())) + "\n"));
    std::cout << "Evidence: " << output.getFullPathName() << '\n';
    if (firstMismatch != nullptr)
        FAIL((std::string (firstMismatch) + ": " + juce::JSON::toString (mismatch, true).toStdString()));
}
} // namespace

TEST_CASE("compare Equator2 and Solstice")
{
    const auto document = makePreset();
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    REQUIRE(hash.status.ok);
    REQUIRE(hash.sha256 == expectedPresetHash);
    const solstice::synth::LocalAssetResolver assets ({}, {});
    const auto compiled = solstice::synth::compileRuntimePreset (*document, assets);
    REQUIRE_MESSAGE(compiled.preset.has_value(), compiled.errorMessage (*document));
    const auto events = fixedMidi();
    const std::array native {renderNative (*compiled.preset, events), renderNative (*compiled.preset, events)};

    juce::ScopedJuceInitialiser_GUI juce;
    const std::filesystem::path path (referencePath);
    const auto binary = std::filesystem::is_directory (path)
        ? path / "Contents" / "x86_64-win" / path.filename() : path;
    const auto referenceHash = solstice::win::sha256File (binary);
    REQUIRE_MESSAGE(referenceHash.status.ok, referenceHash.status.message);
    std::array<RenderResult, 2> reference;
    for (auto& render : reference)
    {
        auto loaded = HostSession::loadEquator2Reference (path);
        REQUIRE_MESSAGE(loaded.ok(), loaded.error);
        applyReferencePreset (*loaded.session, *document->bytes());
        render = std::async (std::launch::async, [&]
        {
            return loaded.session->renderMidi (events, frames);
        }).get();
    }
    report (hash.sha256, referenceHash.sha256, events, reference, native);
}
