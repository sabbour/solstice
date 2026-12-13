#include <doctest/doctest.h>

#include "AssetDecoder.h"
#include "DifferentialCampaign.h"
#include "DifferentialMetrics.h"
#include "LocalAssetResolver.h"
#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "PresetReload.h"
#include "Win.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
namespace preset = solstice::preset;
namespace synth = solstice::synth;
using solstice::host::HostSession;
using solstice::host::PerformanceParameter;
using solstice::host::RenderResult;

constexpr auto referencePath = LR"(C:\Program Files\Common Files\VST3\Equator2.vst3)";
constexpr auto uuid = "2c1d99b1f8d047889d08e2efb5d5f237";
constexpr auto pinkPresetHash = "68C0BE0BCA26BCE954B297420459A1000255E7773D44654219483DA96AB14163";
constexpr auto coreMarker = 0xFF470020U;
constexpr std::uint32_t renderRate = 48000;
constexpr std::size_t blockSize = 512;
constexpr std::size_t frames = 98304;
constexpr differential::FrameRange soft {8192, 16384}, loud {57344, 65536};
static_assert (HostSession::sampleRate == renderRate && HostSession::blockSize == blockSize);

template <class T>
struct ValueResult
{
    std::optional<T> value;
    std::string error;
    [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

struct BuiltPreset
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::string hash;
};

struct ReferenceReadback
{
    std::map<juce::String, juce::String> parameters;
    juce::ValueTree preset;
};

struct ReferenceState
{
    std::unique_ptr<juce::XmlElement> wrapper;
    juce::ValueTree core;
};

struct ReferencePlugin
{
    std::filesystem::path plugin;
    std::string hash;
    std::string version;
    std::string error;
};

struct RenderBatch
{
    std::array<RenderResult, 2> renders;
    std::string hash[2];
    [[nodiscard]] bool ok() const noexcept
    {
        return renders[0].ok() && renders[1].ok();
    }
};

const preset::ParameterRecord* parameterValue (
    const preset::PresetDocument& document, std::string_view id)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if (parameters.begin(), parameters.end(),
        [id] (const auto& item) { return item.id == id; });
    if (found == parameters.end())
        return nullptr;
    return &*found;
}

std::shared_ptr<const preset::PresetDocument> applyPlan (
    const preset::PresetDocument& document, preset::PlanResult plan, std::string& error)
{
    if (! plan.valid())
    {
        error = plan.diagnostics.empty()
            ? "The edit plan failed." : plan.diagnostics.front().message;
        return {};
    }
    auto edited = preset::apply (document, std::move (plan.plan));
    if (! edited.valid())
    {
        error = edited.diagnostics.empty()
            ? "The preset edit failed." : edited.diagnostics.front().message;
        return {};
    }
    return edited.document;
}

ValueResult<std::shared_ptr<const preset::PresetDocument>> parseCanonical (
    const preset::Baseline& baseline, std::string& error)
{
    auto bytes = preset::emitCanonical (baseline, uuid);
    const auto begin = bytes.find ("<MODMATRIX>");
    const auto end = bytes.find ("</MODMATRIX>", begin);
    if (begin == std::string::npos || end == std::string::npos)
    {
        error = "The baseline MODMATRIX block is missing.";
        return {{}, error};
    }
    const auto body = begin + std::string_view ("<MODMATRIX>").size();
    bytes.replace (body, end - body, "\r\n");
    auto parsed = preset::parse (std::move (bytes));
    if (! parsed.valid())
        return {{}, parsed.diagnostics().empty() ? "The preset parse failed."
                                                 : parsed.diagnostics().front().message};
    return {parsed.document, {}};
}

preset::SourceType sourceType (const differential::CaseSource source)
{
    using differential::CaseSource;
    switch (source)
    {
        case CaseSource::Wavetable: return preset::SourceType::Wavetable;
        case CaseSource::Sampler: return preset::SourceType::Sampler;
        case CaseSource::WhiteNoise:
        case CaseSource::PinkNoise:
        case CaseSource::CrackleNoise: return preset::SourceType::Noise;
        case CaseSource::Granular: return preset::SourceType::Granular;
    }
    return preset::SourceType::Noise;
}

std::optional<preset::EffectType> effectType (const differential::CaseEffect effect)
{
    using differential::CaseEffect;
    switch (effect)
    {
        case CaseEffect::Bitcrusher: return preset::EffectType::Bitcrusher;
        case CaseEffect::SimpleDistortion: return preset::EffectType::SimpleDist;
        case CaseEffect::Equalizer: return preset::EffectType::Eq;
        case CaseEffect::Filter: return preset::EffectType::Filter;
        case CaseEffect::UtilityGain: return preset::EffectType::UtilityGain;
        case CaseEffect::None: break;
    }
    return std::nullopt;
}

std::shared_ptr<const preset::PresetDocument> updateParameter (
    std::shared_ptr<const preset::PresetDocument> document,
    const differential::ParameterEdit& edit, std::string& error)
{
    return applyPlan (*document, preset::planParamValue (*document, edit.id, edit.value), error);
}

std::shared_ptr<const preset::PresetDocument> addRoute (
    std::shared_ptr<const preset::PresetDocument> document,
    const differential::RouteEdit& edit, std::string& error)
{
    const auto added = applyPlan (
        *document, preset::planModMatrixAdd (*document, edit.source, edit.destination), error);
    if (! added)
        return {};
    const auto route = added->connections().size() - 1;
    return applyPlan (*added, preset::planModMatrixWeight (*added, route, edit.weight), error);
}

ValueResult<BuiltPreset> buildPreset (const differential::DifferentialCase& definition)
{
    auto baseline = preset::baseline();
    const auto set = [&] (const std::string& id, const std::string& value)
    {
        const auto found = std::find_if (baseline.parameters.begin(), baseline.parameters.end(),
            [&] (const auto& item) { return item.id == id; });
        if (found == baseline.parameters.end())
            return false;
        found->defaultToken = value;
        return true;
    };
    for (int source = 1; source <= 6; ++source)
        set ("Source " + std::to_string (source) + " Enabled", source == 1 ? "1" : "0");
    for (const auto* bus : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
        set ("Source 1 to " + std::string (bus) + " Mixer Gain",
             std::string_view (bus) == "Dry" ? "1" : "0");
    set ("Filter Routing Type", "1");
    set ("Output to FX 1 Mixer Gain", "0");
    set ("Output to FX 2 Mixer Gain", "0");
    set ("Output to Dry Mixer Gain", "0");
    set ("Amp Envelope Level", "0.25");
    set ("Amp Envelope Release", "0.2");
    set ("Preset Level", "1");
    std::string error;
    auto parsed = parseCanonical (baseline, error);
    if (! parsed.ok())
        return {{}, error};
    auto document = *parsed.value;
    const auto kind = sourceType (definition.source);
    if (kind != preset::SourceType::Wavetable)
    {
        document = applyPlan (*document, preset::planSourceType (*document, 1, kind), error);
        if (! document)
            return {{}, error};
    }
    if (definition.source == differential::CaseSource::WhiteNoise
        || definition.source == differential::CaseSource::CrackleNoise)
    {
        const auto value = definition.source == differential::CaseSource::WhiteNoise ? "0" : "2";
        document = updateParameter (document, {"Source 1 Noise Type", value}, error);
        if (! document)
            return {{}, error};
    }
    if (definition.source == differential::CaseSource::Granular)
    {
        document = applyPlan (*document, preset::planSamplerInstrumentChoice (
            *document, 1, "818b302d-dcb9-420d-a70f-1b5bc78559b5", "Granular - Textures"), error);
        if (! document)
            return {{}, error};
    }
    if (const auto effect = effectType (definition.effect))
    {
        document = applyPlan (*document, preset::planEffectType (*document, 1, *effect), error);
        if (! document)
            return {{}, error};
    }
    for (const auto& edit : definition.parameters)
    {
        document = updateParameter (document, edit, error);
        if (! document)
            return {{}, error};
    }
    for (const auto& route : definition.routes)
    {
        document = addRoute (document, route, error);
        if (! document)
            return {{}, error};
    }
    const bool hasAmpOutput = std::any_of (
        document->connections().begin(), document->connections().end(),
        [] (const auto& route) { return route.source == "Amp Envelope:0"; });
    if (! hasAmpOutput)
    {
        document = addRoute (
            document, {"Amp Envelope:0", "Output Mixer Gain:2", "1"}, error);
        if (! document)
            return {{}, error};
    }
    const auto hash = solstice::win::sha256Bytes (*document->bytes());
    if (! hash.status.ok)
        return {{}, hash.status.message};
    if (definition.id == "pink-noise-dry-strike" && hash.sha256 != pinkPresetHash)
        return {{}, "The Pink Noise fixture changed SHA-256 from the frozen case: "
                 + hash.sha256};
    return {BuiltPreset {document, hash.sha256}, {}};
}

std::filesystem::path referenceBinary()
{
    const std::filesystem::path path (referencePath);
    return std::filesystem::is_directory (path)
        ? path / "Contents" / "x86_64-win" / path.filename() : path;
}

ReferencePlugin inspectReferencePlugin()
{
    const std::filesystem::path path (referencePath);
    const auto binary = referenceBinary();
    const auto hash = solstice::win::sha256File (binary);
    if (! hash.status.ok)
        return {{}, {}, {}, hash.status.message};
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    format.findAllTypesForFile (
        descriptions, juce::File (path.wstring().c_str()).getFullPathName());
    std::string version;
    if (! descriptions.isEmpty())
        version = descriptions[0]->version.toStdString();
    return {path, hash.sha256, version, {}};
}

ValueResult<ReferenceState> readReferenceState (HostSession& session)
{
    const auto state = session.getState();
    if (! state.ok())
        return {{}, state.error};
    auto wrapper = juce::AudioProcessor::getXmlFromBinary (
        state.bytes.data(), static_cast<int> (state.bytes.size()));
    if (wrapper == nullptr)
        return {{}, "The Equator2 state wrapper is invalid."};
    const auto* component = wrapper->getChildByName ("IComponent");
    if (component == nullptr)
        return {{}, "The Equator2 state has no IComponent."};
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding (component->getAllSubText()) || data.getSize() <= 4)
        return {{}, "The Equator2 component payload is invalid."};
    juce::MemoryInputStream stream (data, false);
    if (static_cast<std::uint32_t> (stream.readInt()) != coreMarker)
        return {{}, "Equator2 VST3 component state has an unknown layout."};
    stream.readString();
    auto core = juce::ValueTree::readFromStream (stream);
    if (! core.hasType ("Eq2CoreState"))
        return {{}, "The Equator2 core state type changed."};
    return {ReferenceState {std::move (wrapper), std::move (core)}, {}};
}

ValueResult<ReferenceReadback> applyReferencePreset (
    HostSession& session, const preset::PresetDocument& document)
{
    auto state = readReferenceState (session);
    if (! state.ok())
        return {{}, state.error};
    const auto xml = juce::XmlDocument::parse (juce::String (*document.bytes()));
    if (xml == nullptr)
        return {{}, "The generated preset does not parse as Equator2 XML."};
    const auto requested = juce::ValueTree::fromXml (*xml);
    const auto previous = state.value->core.getChildWithName ("EQUATOR_PRESET");
    if (! previous.isValid())
        return {{}, "The Equator2 state has no preset."};
    const auto index = state.value->core.indexOf (previous);
    state.value->core.removeChild (index, nullptr);
    state.value->core.addChild (requested, index, nullptr);
    state.value->core.setProperty ("modified", false, nullptr);
    juce::MemoryOutputStream component;
    component.writeInt (static_cast<int> (coreMarker));
    component.writeString (uuid);
    state.value->core.writeToStream (component);
    auto* node = state.value->wrapper->getChildByName ("IComponent");
    node->deleteAllChildElements();
    node->addTextElement (component.getMemoryBlock().toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary (*state.value->wrapper, wrapped);
    solstice::host::PluginStateBlob blob;
    const auto* start = static_cast<const std::byte*> (wrapped.getData());
    blob.bytes.assign (start, start + wrapped.getSize());
    const auto loaded = session.setState (blob);
    if (! loaded.ok())
        return {{}, loaded.error};

    juce::ValueTree readback;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        solstice::host::pumpMessages (50);
        auto current = readReferenceState (session);
        if (! current.ok())
            return {{}, current.error};
        readback = current.value->core.getChildWithName ("EQUATOR_PRESET");
        if (readback.getProperty ("uuid").toString() == uuid)
            break;
    }
    if (readback.getProperty ("uuid").toString() != uuid)
        return {{}, "Equator2 did not load the fixed preset."};
    std::map<juce::String, juce::String> values;
    for (const auto item : readback)
        if (item.hasType ("PARAM"))
            values.emplace (item["id"].toString(), item["value"].toString());
    return {ReferenceReadback {std::move (values), std::move (readback)}, {}};
}

ValueResult<std::array<float, 6>> applyPerformance (
    HostSession& session, const std::optional<differential::PerformanceFixture>& fixture)
{
    if (! fixture)
        return {std::array<float, 6> {}, {}};
    const auto listed = session.listParameters();
    if (! listed.ok())
        return {{}, listed.error};
    constexpr std::array<std::string_view, 5> macroNames {
        "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Macro 5"
    };
    std::array<PerformanceParameter, 5> macros {};
    for (std::size_t index = 0; index < macros.size(); ++index)
    {
        const auto found = std::find_if (
            listed.parameters.begin(), listed.parameters.end(),
            [name = macroNames[index]] (const auto& parameter)
            { return parameter.name == name; });
        if (found == listed.parameters.end())
            return {{}, "VST3 parameter is missing: " + std::string (macroNames[index]) + "."};
        macros[index] = {found->index, found->id};
    }
    const std::array<float, 5> macroValues {
        fixture->macro1, fixture->macro2, fixture->macro3,
        fixture->macro4, fixture->macro5
    };
    for (std::size_t i = 0; i < macros.size(); ++i)
    {
        const auto applied = session.setParameterValue (macros[i], macroValues[i]);
        if (! applied.ok())
            return {{}, applied.error};
    }
    std::array<float, 6> readback {};
    for (std::size_t i = 0; i < macros.size(); ++i)
    {
        const auto read = session.readParameterValue (macros[i]);
        if (! read.ok())
            return {{}, read.error};
        readback[i] = read.value;
    }
    readback.back() = 1.0F;
    if (fixture->master == 1.0F)
        return {readback, {}};
    const auto volume = std::find_if (
        listed.parameters.begin(), listed.parameters.end(),
        [] (const auto& parameter) { return parameter.name == "Volume"; });
    if (volume == listed.parameters.end())
        return {{}, "VST3 parameter is missing: Volume."};
    const PerformanceParameter master {volume->index, volume->id};
    const auto applied = session.setParameterValue (master, fixture->master);
    if (! applied.ok())
        return {{}, applied.error};
    const auto read = session.readParameterValue (master);
    if (! read.ok())
        return {{}, read.error};
    readback.back() = read.value;
    return {readback, {}};
}

std::vector<solstice::host::MidiRenderEvent> fixedMidi (
    const differential::MidiFixture fixture)
{
    std::vector<solstice::host::MidiRenderEvent> events {
        {1024, juce::MidiMessage::noteOn (2, 60, juce::uint8 (48))},
        {24576, juce::MidiMessage::noteOff (2, 60, juce::uint8 (64))},
        {50176, juce::MidiMessage::noteOn (2, 60, juce::uint8 (112))},
        {73728, juce::MidiMessage::noteOff (2, 60, juce::uint8 (64))}
    };
    if (fixture == differential::MidiFixture::Glide)
    {
        events.insert (events.begin() + 1,
            {4096, juce::MidiMessage::pitchWheel (2, 12288)});
        events.push_back (
            {53248, juce::MidiMessage::pitchWheel (2, 4096)});
    }
    std::sort (events.begin(), events.end(),
        [] (const auto& left, const auto& right)
        { return left.sampleOffset < right.sampleOffset; });
    return events;
}

synth::PerformanceSnapshot performanceSnapshot (
    const std::optional<differential::PerformanceFixture>& fixture)
{
    if (! fixture)
        return {};
    return {fixture->macro1, fixture->macro2, fixture->macro3,
            fixture->macro4, fixture->macro5, fixture->master};
}

RenderResult renderNative (
    const synth::RuntimePreset& preset,
    const std::vector<solstice::host::MidiRenderEvent>& events,
    const synth::PerformanceSnapshot& performance)
{
    const auto processor = std::make_unique<synth::PresetProcessor> (preset, renderRate);
    const auto adapter = std::make_unique<synth::PresetProcessorAdapter> (*processor);
    juce::AudioBuffer<float> buffer (2, static_cast<int> (blockSize));
    RenderResult result {{}, renderRate, 2, frames, std::vector<float> (frames * 2)};
    for (std::size_t start = 0; start < frames; start += blockSize)
    {
        juce::MidiBuffer midi;
        for (const auto& event : events)
            if (event.sampleOffset >= start && event.sampleOffset < start + blockSize)
                midi.addEvent (event.message, static_cast<int> (event.sampleOffset - start));
        adapter->processBlock (buffer, midi, performance);
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            result.interleavedSamples[2 * (start + i)] = buffer.getReadPointer (0)[i];
            result.interleavedSamples[2 * (start + i) + 1] = buffer.getReadPointer (1)[i];
        }
    }
    return result;
}

std::string hashRender (const RenderResult& render)
{
    if (render.interleavedSamples.empty())
        return {};
    const std::string_view bytes {
        reinterpret_cast<const char*> (render.interleavedSamples.data()),
        render.interleavedSamples.size() * sizeof (float)
    };
    const auto hash = solstice::win::sha256Bytes (bytes);
    return hash.status.ok ? hash.sha256 : std::string {};
}

std::string lowercase (std::string text)
{
    std::transform (text.begin(), text.end(), text.begin(),
        [] (unsigned char value) { return static_cast<char> (std::tolower (value)); });
    return text;
}

std::optional<std::pair<std::uint32_t, std::string>> fileIdentity (
    const std::filesystem::path& file)
{
    std::ifstream input (file, std::ios::binary);
    if (! input)
        return std::nullopt;
    std::array<char, 136> bytes {};
    input.read (bytes.data(), static_cast<std::streamsize> (bytes.size()));
    const auto size = static_cast<std::size_t> (input.gcount());
    if (size < 10 || std::string_view (bytes.data(), 4) != "ROLI")
        return std::nullopt;
    std::uint32_t version = 0;
    for (std::uint32_t shift = 0; shift < 32; shift += 8)
        version |= static_cast<std::uint32_t> (
            static_cast<unsigned char> (bytes[4 + shift / 8])) << shift;
    const auto begin = bytes.begin() + 8;
    const auto end = bytes.begin() + static_cast<std::ptrdiff_t> (size);
    const auto close = std::find (begin, end, '\0');
    if (close == end || close == begin || std::distance (begin, close) > 64)
        return std::nullopt;
    return std::pair<std::uint32_t, std::string> {version, {begin, close}};
}

std::vector<std::filesystem::path> assetFiles (
    const std::vector<std::filesystem::path>& roots, std::string_view extension)
{
    std::vector<std::filesystem::path> files;
    for (const auto& root : roots)
    {
        std::error_code error;
        std::filesystem::recursive_directory_iterator iterator (
            root, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        while (iterator != end)
        {
            std::error_code typeError;
            if (! typeError && iterator->is_regular_file (typeError)
                && lowercase (iterator->path().extension().u8string()) == extension)
                files.push_back (iterator->path());
            iterator.increment (error);
            if (error)
                error.clear();
        }
    }
    std::sort (files.begin(), files.end());
    files.erase (std::unique (files.begin(), files.end()), files.end());
    return files;
}

std::vector<std::filesystem::path> assetRoots (
    const bool wavetable)
{
    const auto documents = solstice::win::knownFolder (
        solstice::win::KnownFolder::PublicDocuments);
    if (! documents.status.ok)
        return {};
    const auto roli = documents.path / "ROLI";
    return wavetable
        ? std::vector<std::filesystem::path> {
            roli / "Equator2" / "Factory Library" / "Wavetables",
            roli / "Soundpacks"
          }
        : std::vector<std::filesystem::path> {
            roli / "Equator2" / "Factory Library" / "Samples",
            roli / "Soundpacks"
          };
}

juce::var assetEvidence (
    const preset::PresetDocument& document, const differential::CaseSource source)
{
    juce::Array<juce::var> evidence;
    std::string kind;
    std::string id;
    if (source == differential::CaseSource::Wavetable)
    {
        kind = "wavetable";
        for (const auto& slot : document.wavetableSlots())
            if (slot.source == 0)
                id = slot.id.value;
    }
    else if (source == differential::CaseSource::Sampler
             || source == differential::CaseSource::Granular)
    {
        kind = "instrument";
        for (const auto& instrument : document.samplerInstruments())
            if (instrument.source == 0)
                id = instrument.uuid.value;
    }
    if (id.empty())
        return evidence;

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("kind", juce::String (kind));
    object->setProperty ("id", juce::String (id));
    const bool wavetable = kind == "wavetable";
    const auto files = assetFiles (
        assetRoots (wavetable), wavetable ? ".equatorwavetable" : ".roliinstrument");
    std::filesystem::path match;
    for (const auto& file : files)
    {
        const auto identity = fileIdentity (file);
        if (! identity)
            continue;
        std::string candidate = identity->second;
        if (! wavetable && candidate.size() == 32)
            candidate = candidate.substr (0, 8) + "-" + candidate.substr (8, 4) + "-"
                + candidate.substr (12, 4) + "-" + candidate.substr (16, 4) + "-"
                + candidate.substr (20);
        if (candidate == id)
        {
            match = file;
            break;
        }
    }
    juce::Array<juce::var> inputs;
    if (! match.empty())
    {
        const auto appendHash = [&] (const std::filesystem::path& file)
        {
            const auto hash = solstice::win::sha256File (file);
            if (! hash.status.ok)
                return false;
            auto input = std::make_unique<juce::DynamicObject>();
            input->setProperty ("role", juce::String (
                file.extension().u8string() == ".roliinstrument"
                    ? "instrument" : file.extension().u8string() == ".equatorwavetable"
                    ? "wavetable" : "audio"));
            input->setProperty ("sha256", juce::String (hash.sha256));
            inputs.add (juce::var (input.release()));
            return true;
        };
        if (appendHash (match) && ! wavetable)
        {
            const auto decoded = synth::decodeRoliInstrument (match);
            if (decoded.ok())
            {
                std::unordered_set<std::string> audioFiles;
                for (const auto& region : decoded.value.regions)
                    if (audioFiles.insert (region.sampleFile.generic_u8string()).second)
                        appendHash (region.sampleFile);
            }
        }
    }
    object->setProperty ("inputs", inputs);
    object->setProperty ("available", ! match.empty());
    evidence.add (juce::var (object.release()));
    return evidence;
}

juce::var parameterEvidence (
    const preset::PresetDocument& document, const std::vector<std::string>& fields)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& field : fields)
    {
        const auto value = parameterValue (document, field);
        object->setProperty (
            juce::String (field),
            value != nullptr ? juce::var (juce::String (value->value.value)) : juce::var {});
    }
    return juce::var (object.release());
}

juce::var referenceParameterEvidence (
    const ReferenceReadback& reference, const std::vector<std::string>& fields)
{
    auto object = std::make_unique<juce::DynamicObject>();
    for (const auto& field : fields)
    {
        const auto found = reference.parameters.find (juce::String (field));
        object->setProperty (juce::String (field),
            found == reference.parameters.end() ? juce::var {} : juce::var (found->second));
    }
    return juce::var (object.release());
}

juce::var routeEvidence (const preset::PresetDocument& document)
{
    juce::Array<juce::var> routes;
    for (const auto& connection : document.connections())
    {
        auto route = std::make_unique<juce::DynamicObject>();
        route->setProperty ("source", juce::String (connection.source));
        route->setProperty ("destination", juce::String (connection.destination));
        route->setProperty ("weight", juce::String (connection.weight.value));
        routes.add (juce::var (route.release()));
    }
    return routes;
}

juce::var readbackRouteEvidence (const juce::ValueTree& presetValue)
{
    juce::Array<juce::var> routes;
    const auto matrix = presetValue.getChildWithName ("MODMATRIX");
    for (const auto connection : matrix)
        if (connection.hasType ("CONNECTION"))
        {
            auto route = std::make_unique<juce::DynamicObject>();
            route->setProperty ("source", connection["source"]);
            route->setProperty ("destination", connection["dest"]);
            route->setProperty ("weight", connection["weight"]);
            routes.add (juce::var (route.release()));
        }
    return routes;
}

juce::var midiEvidence (const std::vector<solstice::host::MidiRenderEvent>& events)
{
    juce::Array<juce::var> midi;
    for (const auto& event : events)
    {
        auto item = std::make_unique<juce::DynamicObject>();
        item->setProperty ("frame", static_cast<int> (event.sampleOffset));
        item->setProperty ("bytes", juce::String::toHexString (
            event.message.getRawData(), event.message.getRawDataSize(), 0));
        midi.add (juce::var (item.release()));
    }
    return midi;
}

juce::var performanceEvidence (const std::array<float, 6>& values)
{
    auto performance = std::make_unique<juce::DynamicObject>();
    constexpr std::array<std::string_view, 6> names {
        "macro1", "macro2", "macro3", "macro4", "macro5", "master"
    };
    for (std::size_t index = 0; index < names.size(); ++index)
        performance->setProperty (
            juce::String (names[index].data(), static_cast<int> (names[index].size())),
            values[index]);
    return juce::var (performance.release());
}

std::array<float, 6> performanceValues (
    const std::optional<differential::PerformanceFixture>& fixture)
{
    if (! fixture)
        return {};
    return {fixture->macro1, fixture->macro2, fixture->macro3,
            fixture->macro4, fixture->macro5, fixture->master};
}

bool routesMatch (const preset::PresetDocument& document, const juce::ValueTree& readback)
{
    const auto requested = routeEvidence (document);
    const auto actual = readbackRouteEvidence (readback);
    return juce::JSON::toString (requested) == juce::JSON::toString (actual);
}

juce::var emptyCaseEvidence (const differential::DifferentialCase& definition,
                             const ReferencePlugin& reference)
{
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("preset", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("source", juce::String (sourceName (definition.source).data()));
    evidence->setProperty ("assets", juce::Array<juce::var> {});
    evidence->setProperty ("midi", juce::Array<juce::var> {});
    evidence->setProperty ("audio", juce::var (std::make_unique<juce::DynamicObject>().release()));
    auto engines = std::make_unique<juce::DynamicObject>();
    auto equator2 = std::make_unique<juce::DynamicObject>();
    equator2->setProperty ("version", juce::String (reference.version));
    equator2->setProperty ("vst3Sha256", juce::String (reference.hash));
    engines->setProperty ("equator2", juce::var (equator2.release()));
    auto solstice = std::make_unique<juce::DynamicObject>();
    const auto executable = solstice::win::sha256File (
        juce::File::getSpecialLocation (juce::File::currentExecutableFile)
            .getFullPathName().toStdString());
    solstice->setProperty ("runnerSha256",
        juce::String (executable.status.ok ? executable.sha256 : std::string {}));
    engines->setProperty ("solstice", juce::var (solstice.release()));
    evidence->setProperty ("engines", juce::var (engines.release()));
    evidence->setProperty ("requested", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("readback", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
    evidence->setProperty ("runs", juce::var (std::make_unique<juce::DynamicObject>().release()));
    return juce::var (evidence.release());
}

differential::CaseResult blockedCase (
    const differential::DifferentialCase& definition, const ReferencePlugin& reference,
    std::string stage, std::string message)
{
    return {differential::CaseStatus::Blocked, std::move (stage), std::move (message),
            emptyCaseEvidence (definition, reference)};
}

RenderBatch renderReferenceBatch (
    const ReferencePlugin& plugin, const preset::PresetDocument& document,
    const differential::DifferentialCase& definition,
    const std::vector<solstice::host::MidiRenderEvent>& events,
    ReferenceReadback& firstReadback,
    std::array<float, 6>& performanceReadback, std::string& error)
{
    RenderBatch batch;
    for (std::size_t run = 0; run < batch.renders.size(); ++run)
    {
        auto loaded = HostSession::loadEquator2Reference (plugin.plugin);
        if (! loaded.ok())
        {
            error = loaded.error;
            return batch;
        }
        auto readback = applyReferencePreset (*loaded.session, document);
        if (! readback.ok())
        {
            error = readback.error;
            return batch;
        }
        if (run == 0)
            firstReadback = std::move (*readback.value);
        const auto appliedPerformance = applyPerformance (
            *loaded.session, definition.performance);
        if (! appliedPerformance.ok())
        {
            error = appliedPerformance.error;
            return batch;
        }
        if (run == 0 && appliedPerformance.value)
            performanceReadback = *appliedPerformance.value;
        batch.renders[run] = std::async (std::launch::async, [&]
        {
            return loaded.session->renderMidi (events, frames);
        }).get();
        if (! batch.renders[run].ok())
        {
            error = batch.renders[run].error;
            return batch;
        }
        batch.hash[run] = hashRender (batch.renders[run]);
    }
    return batch;
}

std::pair<differential::CaseResult, juce::var> measureCase (
    const differential::DifferentialCase& definition, const ReferencePlugin& reference,
    const BuiltPreset& built, const RenderBatch& equator2, const RenderBatch& solstice,
    const ReferenceReadback& readback)
{
    using namespace differential;
    auto evidence = emptyCaseEvidence (definition, reference);
    auto* presetEvidence = evidence["preset"].getDynamicObject();
    presetEvidence->setProperty ("uuid", juce::String (uuid));
    presetEvidence->setProperty ("sha256", juce::String (built.hash));
    evidence.getDynamicObject()->setProperty ("assets",
        assetEvidence (*built.document, definition.source));
    auto audio = std::make_unique<juce::DynamicObject>();
    audio->setProperty ("sampleRate", static_cast<int> (renderRate));
    audio->setProperty ("blockSize", static_cast<int> (blockSize));
    audio->setProperty ("frames", static_cast<int> (frames));
    audio->setProperty ("channels", 2);
    audio->setProperty ("windowFrames", static_cast<int> (windowFrames));
    audio->setProperty ("softWindowStart", static_cast<int> (soft.begin));
    audio->setProperty ("softWindowEnd", static_cast<int> (soft.end));
    audio->setProperty ("loudWindowStart", static_cast<int> (loud.begin));
    audio->setProperty ("loudWindowEnd", static_cast<int> (loud.end));
    evidence.getDynamicObject()->setProperty ("audio", juce::var (audio.release()));

    auto requested = evidence["requested"].getDynamicObject();
    requested->setProperty ("parameters", parameterEvidence (*built.document, definition.fieldIds));
    requested->setProperty ("routes", routeEvidence (*built.document));
    auto actual = evidence["readback"].getDynamicObject();
    actual->setProperty ("parameters",
        referenceParameterEvidence (readback, definition.fieldIds));
    actual->setProperty ("routes", readbackRouteEvidence (readback.preset));

    auto runs = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, batch] : std::array {
        std::pair<const char*, const RenderBatch*> {"equator2", &equator2},
        std::pair<const char*, const RenderBatch*> {"solstice", &solstice}
    })
    {
        juce::Array<juce::var> runEvidence;
        for (std::size_t run = 0; run < batch->renders.size(); ++run)
        {
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty ("audioSha256", juce::String (batch->hash[run]));
            item->setProperty ("ok", batch->renders[run].ok());
            runEvidence.add (juce::var (item.release()));
        }
        runs->setProperty (name, runEvidence);
    }
    evidence.getDynamicObject()->setProperty ("runs", juce::var (runs.release()));

    const auto measure = [] (const RenderResult& render)
    {
        return differential::measure (render, soft, loud);
    };
    const auto r1 = measure (equator2.renders[0]), r2 = measure (equator2.renders[1]);
    const auto n1 = measure (solstice.renders[0]), n2 = measure (solstice.renders[1]);
    if (! r1 || ! r2 || ! n1 || ! n2)
    {
        return {{CaseStatus::Blocked, "measurement",
                 "A render is silent, invalid, or not stereo.", evidence}, evidence};
    }
    const auto scalar = [&] (double Features::*field, double floor = unitFloor)
    {
        return compare ((*r1).*field, (*r2).*field, (*n1).*field, (*n2).*field, floor);
    };
    const std::pair<const char*, Metric> metrics[] {
        {"outputRms", scalar (&Features::rms)},
        {"peak", scalar (&Features::peak)},
        {"midRms", scalar (&Features::mid)},
        {"sideRms", scalar (&Features::side)},
        {"spectrumShape", compareShape (
            r1->spectrum, r2->spectrum, n1->spectrum, n2->spectrum)},
        {"envelopeShape", compareShape (
            r1->envelope, r2->envelope, n1->envelope, n2->envelope)},
        {"onsetFrame", scalar (&Features::onset, windowFrames)},
        {"strikeResponse", scalar (&Features::modulation)},
    };
    auto* metricsObject = evidence["metrics"].getDynamicObject();
    auto metricEvidence = std::make_unique<juce::DynamicObject>();
    const auto solsticeRepeatExact =
        solstice.renders[0].interleavedSamples == solstice.renders[1].interleavedSamples;
    metricEvidence->setProperty ("equator2RepeatRms",
        repeatRms (equator2.renders[0], equator2.renders[1]));
    metricEvidence->setProperty ("solsticeRepeatRms",
        repeatRms (solstice.renders[0], solstice.renders[1]));
    metricEvidence->setProperty ("solsticeRepeatExact", solsticeRepeatExact);
    const char* firstMismatch = solsticeRepeatExact ? nullptr : "solsticeRepeatExact";
    for (const auto& [name, metric] : metrics)
    {
        metricEvidence->setProperty (name, scalarEvidence (metric));
        if (firstMismatch == nullptr && ! metric.matches())
            firstMismatch = name;
    }
    metricsObject->setProperty ("summary", juce::var (metricEvidence.release()));
    for (const auto& [name, metric] : metrics)
        metricsObject->setProperty (name, scalarEvidence (metric));
    if (firstMismatch != nullptr)
        return {{CaseStatus::Mismatch, "metric", firstMismatch, evidence}, evidence};
    return {{CaseStatus::Match, {}, {}, evidence}, evidence};
}

bool selectedCase (const differential::DifferentialCase& definition)
{
    juce::String filter (
        std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") ? std::getenv ("SOLSTICE_DIFFERENTIAL_FILTER") : "");
    return filter.isEmpty()
        || juce::String (definition.id).containsIgnoreCase (filter)
        || juce::String (familyName (definition.family).data()).containsIgnoreCase (filter);
}

std::vector<differential::DifferentialCase> selectedManifest()
{
    std::vector<differential::DifferentialCase> selected;
    std::copy_if (differential::differentialManifest().begin(),
                  differential::differentialManifest().end(),
                  std::back_inserter (selected), selectedCase);
    return selected;
}
} // namespace

TEST_CASE("run the cross-family differential campaign")
{
    using namespace differential;
    juce::ScopedJuceInitialiser_GUI juce;
    const auto reference = inspectReferencePlugin();
    const synth::LocalAssetResolver assets;
    const auto manifest = selectedManifest();
    if (manifest.empty())
        FAIL("SOLSTICE_DIFFERENTIAL_FILTER selected no cases.");

    const auto batch = executeBatch (manifest, [&] (const DifferentialCase& definition)
    {
        auto evidence = emptyCaseEvidence (definition, reference);
        const auto midi = fixedMidi (definition.midi);
        evidence.getDynamicObject()->setProperty ("midi", midiEvidence (midi));
        auto* audio = evidence["audio"].getDynamicObject();
        audio->setProperty ("sampleRate", static_cast<int> (renderRate));
        audio->setProperty ("blockSize", static_cast<int> (blockSize));
        audio->setProperty ("frames", static_cast<int> (frames));
        audio->setProperty ("channels", 2);
        const auto built = buildPreset (definition);
        if (! built.ok())
        {
            return CaseResult {
                CaseStatus::Blocked, "preset-build", built.error, evidence};
        }
        auto* presetEvidence = evidence["preset"].getDynamicObject();
        presetEvidence->setProperty ("uuid", juce::String (uuid));
        presetEvidence->setProperty ("sha256", juce::String (built.value->hash));
        evidence.getDynamicObject()->setProperty (
            "assets", assetEvidence (*built.value->document, definition.source));
        auto requested = evidence["requested"].getDynamicObject();
        requested->setProperty ("parameters",
            parameterEvidence (*built.value->document, definition.fieldIds));
        requested->setProperty ("routes", routeEvidence (*built.value->document));
        requested->setProperty (
            "performance", performanceEvidence (performanceValues (definition.performance)));

        const auto compiled = synth::compileRuntimePreset (*built.value->document, assets);
        if (! compiled.preset)
        {
            return CaseResult {
                CaseStatus::Blocked, "solstice-compile",
                compiled.errorMessage (*built.value->document), evidence};
        }
        if (! reference.error.empty())
            return CaseResult {CaseStatus::Blocked, "reference-load", reference.error, evidence};

        RenderBatch native;
        const auto performance = performanceSnapshot (definition.performance);
        native.renders[0] = renderNative (*compiled.preset, midi, performance);
        native.renders[1] = renderNative (*compiled.preset, midi, performance);
        for (std::size_t run = 0; run < 2; ++run)
            native.hash[run] = hashRender (native.renders[run]);
        if (! native.ok())
            return CaseResult {CaseStatus::Blocked, "solstice-render",
                               "The Solstice render failed.", evidence};

        ReferenceReadback readback;
        std::array<float, 6> performanceReadback {};
        std::string referenceError;
        const auto host = renderReferenceBatch (
            reference, *built.value->document, definition, midi,
            readback, performanceReadback, referenceError);
        if (! referenceError.empty())
            return CaseResult {CaseStatus::Blocked, "reference-render",
                               referenceError, evidence};

        evidence["readback"].getDynamicObject()->setProperty (
            "parameters", referenceParameterEvidence (readback, definition.fieldIds));
        evidence["readback"].getDynamicObject()->setProperty (
            "routes", readbackRouteEvidence (readback.preset));
        evidence["readback"].getDynamicObject()->setProperty (
            "performance", performanceEvidence (performanceReadback));
        bool valuesMatch = true;
        for (const auto& field : definition.fieldIds)
        {
            const auto expected = parameterValue (*built.value->document, field);
            if (expected == nullptr)
                continue;
            const auto found = readback.parameters.find (juce::String (field));
            if (found == readback.parameters.end()
                || found->second.getDoubleValue()
                    != doctest::Approx (std::stod (expected->value.value)).epsilon (1e-6))
            {
                valuesMatch = false;
                break;
            }
        }
        bool performanceMatches = true;
        const auto requestedPerformance = performanceValues (definition.performance);
        for (std::size_t index = 0; definition.performance
             && index < performanceReadback.size(); ++index)
            if (std::abs (requestedPerformance[index] - performanceReadback[index]) > 1.0e-5F)
                performanceMatches = false;
        if (! valuesMatch || ! performanceMatches
            || ! routesMatch (*built.value->document, readback.preset))
            return CaseResult {CaseStatus::Blocked, "reference-readback",
                               "Equator2 did not return the requested controls and routes.",
                               evidence};

        auto measured = measureCase (
            definition, reference, *built.value, host, native, readback);
        return measured.first;
    });

    const auto evidence = campaignEvidence (batch);
    REQUIRE(validCampaignEvidence (evidence));
    const auto output = std::getenv ("SOLSTICE_DIFFERENTIAL_OUTPUT")
        ? juce::File (std::getenv ("SOLSTICE_DIFFERENTIAL_OUTPUT"))
        : juce::File::getSpecialLocation (juce::File::currentExecutableFile)
              .getSiblingFile ("equator2-differential-campaign.json");
    REQUIRE(output.replaceWithText (juce::JSON::toString (evidence, true) + "\n"));
    std::cout << "Evidence: " << output.getFullPathName() << '\n';
    const auto* totals = evidence["statusCounts"].getDynamicObject();
    for (const auto& completed : batch.cases)
        if (completed.result.status != CaseStatus::Match)
            std::cout << completed.definition.id << ": "
                      << statusName (completed.result.status) << ": "
                      << completed.result.firstFailureStage << ": "
                      << completed.result.firstFailure << '\n';
    std::cout << "Pass: " << static_cast<int> (totals->getProperty ("pass"))
              << ", mismatch: " << static_cast<int> (totals->getProperty ("mismatch"))
              << ", blocked: " << static_cast<int> (totals->getProperty ("blocked"))
              << '\n';
    CHECK(static_cast<int> (totals->getProperty ("mismatch")) == 0);
    CHECK(static_cast<int> (totals->getProperty ("blocked")) == 0);
}
