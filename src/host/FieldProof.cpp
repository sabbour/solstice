#include "FieldProof.h"

#include "HostSession.h"
#include "Preset.h"
#include "PresetReload.h"
#include "PresetStateAdapter.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <utility>

namespace solstice::host
{
namespace
{
// The plugin stores 32-bit floats, so a readback can differ from a 64-bit token in the eighth digit.
constexpr double rawTolerance = 1e-6;
constexpr double minimumAudibleDifference = 1e-5;
constexpr double noiseMargin = 4.0;
// Sample and Granular controls can vary by seed. This bound compares level, not sample identity.
constexpr double controlCloseRmsRatio = 4.0;
constexpr std::size_t renderFrames = 96000;
// The plugin can finish part of a preset load after the state readback matches.
constexpr int renderSettleMilliseconds = 500;
constexpr int quickReloadAttempts = 4;
constexpr int quickReloadWaitMilliseconds = 30000;
constexpr int quickReloadPollMilliseconds = 100;

std::string rawToken (const double value)
{
    std::ostringstream output;
    output << std::setprecision (17) << value;
    auto token = output.str();
    if (token.find_first_of (".eE") == std::string::npos)
        token += ".0";
    return token;
}

std::optional<double> number (const std::string& token)
{
    if (token.empty())
        return std::nullopt;
    try
    {
        return std::stod (token);
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

bool sameRaw (const std::string& read, const double expected)
{
    const auto actual = number (read);
    return actual.has_value()
        && std::abs (*actual - expected)
               <= rawTolerance * std::max ({1.0, std::abs (*actual), std::abs (expected)});
}

std::string paramKey (const std::string& field)
{
    return "PARAM." + field + ".value";
}

std::string readValue (const LoadedPreset& preset, const std::string& field)
{
    const auto found = preset.values.find (paramKey (field));
    return found == preset.values.end() ? std::string {} : found->second;
}

std::optional<solstice::preset::AttributeValue> connectionAttribute (
    const solstice::preset::PresetDocument& document,
    const std::size_t index,
    const std::string& name)
{
    const auto& bytes = *document.bytes();
    for (const auto& block : document.blocks())
    {
        if (block.name != "MODMATRIX")
            continue;
        auto position = block.span.start;
        for (std::size_t connection = 0;; ++connection)
        {
            position = bytes.find ("<CONNECTION ", position);
            if (position == std::string::npos || position >= block.span.end)
                return std::nullopt;
            if (connection == index)
            {
                const auto tagEnd = bytes.find ('>', position);
                const auto key = " " + name + "=\"";
                const auto at = bytes.find (key, position);
                if (at == std::string::npos || at > tagEnd)
                    return std::nullopt;
                const auto start = at + key.size();
                const auto end = bytes.find ('"', start);
                if (end == std::string::npos || end > tagEnd)
                    return std::nullopt;
                return solstice::preset::AttributeValue {
                    bytes.substr (start, end - start), {start, end}};
            }
            ++position;
        }
    }
    return std::nullopt;
}

double differenceRms (const RenderResult& first, const RenderResult& second)
{
    if (! first.ok() || ! second.ok()
        || first.interleavedSamples.size() != second.interleavedSamples.size()
        || first.interleavedSamples.empty())
        return 0.0;
    double sum = 0.0;
    for (std::size_t index = 0; index < first.interleavedSamples.size(); ++index)
    {
        const auto difference = static_cast<double> (first.interleavedSamples[index])
            - second.interleavedSamples[index];
        sum += difference * difference;
    }
    return std::sqrt (sum / static_cast<double> (first.interleavedSamples.size()));
}

double renderRms (const RenderResult& render)
{
    if (! render.ok() || render.interleavedSamples.empty())
        return 0.0;
    double sum = 0.0;
    for (const auto sample : render.interleavedSamples)
        sum += static_cast<double> (sample) * sample;
    return std::sqrt (sum / static_cast<double> (render.interleavedSamples.size()));
}

double sideRms (const RenderResult& render)
{
    if (! render.ok() || render.channels < 2 || render.interleavedSamples.size() < 2)
        return 0.0;
    double sum = 0.0;
    std::size_t frames = 0;
    for (std::size_t i = 0; i + 1 < render.interleavedSamples.size(); i += render.channels)
    {
        const auto diff = static_cast<double> (render.interleavedSamples[i])
            - static_cast<double> (render.interleavedSamples[i + 1]);
        sum += diff * diff;
        ++frames;
    }
    return frames == 0 ? 0.0 : std::sqrt (sum / static_cast<double> (frames));
}

std::vector<MidiRenderEvent> renderEvents (const FieldProofVariant& variant)
{
    if (variant.events.empty())
        return {{0, juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100))},
                {48000, juce::MidiMessage::noteOff (1, 60)}};
    std::vector<MidiRenderEvent> events;
    for (const auto& event : variant.events)
    {
        if (event.kind == "noteOn")
            events.push_back ({event.frame,
                               juce::MidiMessage::noteOn (
                                   event.channel,
                                   event.number,
                                   static_cast<juce::uint8> (event.value))});
        else if (event.kind == "noteOff")
            events.push_back ({event.frame,
                               juce::MidiMessage::noteOff (event.channel, event.number)});
        else if (event.kind == "pitchWheel")
            events.push_back ({event.frame,
                               juce::MidiMessage::pitchWheel (event.channel, event.value)});
        else if (event.kind == "channelPressure")
            events.push_back ({event.frame,
                               juce::MidiMessage::channelPressureChange (event.channel, event.value)});
        else
            events.push_back ({event.frame,
                               juce::MidiMessage::controllerEvent (
                                   event.channel, event.number, event.value)});
    }
    return events;
}

std::string variantKey (const FieldProofVariant& variant)
{
    std::ostringstream key;
    for (const auto& write : variant.writes)
        key << write.field << '=' << write.raw << ';';
    for (const auto& connection : variant.connections)
        key << connection.index << ':' << connection.source << '>' << connection.destination << ';';
    for (const auto& wt : variant.wavetables)
        key << 'w' << wt.source << '=' << wt.id << ':' << wt.name << ';';
    for (const auto& event : variant.events)
        key << event.frame << event.kind << event.channel << ',' << event.number << ',' << event.value << ';';
    return key.str();
}

std::vector<std::string> describe (const FieldProofVariant& variant)
{
    std::vector<std::string> lines;
    for (const auto& write : variant.writes)
        lines.push_back (write.field + "=" + write.raw);
    for (const auto& connection : variant.connections)
        lines.push_back ("connection " + std::to_string (connection.index) + ": "
                         + connection.source + " -> " + connection.destination);
    for (const auto& wt : variant.wavetables)
        lines.push_back ("wavetable " + std::to_string (wt.source) + ": " + wt.id);
    if (! variant.events.empty())
        lines.push_back ("custom MIDI: " + std::to_string (variant.events.size()) + " events");
    return lines;
}

/** Loads proof presets. Each preset gets a new UUID, so a readback cannot match an earlier load. */
class ProofLoader
{
public:
    struct Loaded
    {
        LoadedPreset preset;
        std::string error;
    };

    ProofLoader (HostSession& sessionIn,
                 const solstice::preset::PresetDocument& baselineIn,
                 const std::function<void (const std::string&)>& logIn)
        : session (sessionIn), baseline (baselineIn), log (logIn)
    {
    }

    Loaded load (const std::vector<FieldProofWrite>& writes,
                 const std::vector<FieldProofConnection>& connections,
                 const std::string& label,
                 const int settlePolls = 0,
                 const std::vector<FieldProofWavetable>& wavetables = {})
    {
        solstice::preset::EditPlan combined;
        combined.sourceRevision = baseline.revision();
        const auto append = [&combined] (const solstice::preset::PlanResult& plan) {
            if (! plan.valid())
                return false;
            combined.edits.insert (combined.edits.end(), plan.plan.edits.begin(), plan.plan.edits.end());
            return true;
        };

        std::map<std::string, std::string> uniqueWrites;
        for (const auto& write : writes)
            uniqueWrites[write.field] = write.raw;
        for (const auto& [field, raw] : uniqueWrites)
            if (! append (solstice::preset::planParamValue (baseline, field, raw)))
                return {{}, "Cannot plan " + field + " at " + raw + "."};
        for (const auto& wt : wavetables)
            if (! append (solstice::preset::planWavetableChoice (baseline, wt.source, wt.id, wt.name)))
                return {{}, "Cannot plan wavetable " + std::to_string (wt.source) + "."};
        for (const auto& connection : connections)
        {
            for (const auto& [name, text] : {std::pair<std::string, std::string> {"source", connection.source},
                                             std::pair<std::string, std::string> {"dest", connection.destination}})
            {
                if (text.empty())
                    continue;
                const auto attribute = connectionAttribute (baseline, connection.index, name);
                const auto fieldId = "MODMATRIX.connection." + std::to_string (connection.index) + "." + name;
                if (! attribute || ! append (solstice::preset::planReplacement (baseline, *attribute, text, fieldId)))
                    return {{}, "Cannot plan " + fieldId + "."};
            }
        }

        std::ostringstream uuid;
        uuid << "50f1" << std::hex << std::setw (28) << std::setfill ('0') << ++loads;
        if (! append (solstice::preset::planRootUuid (baseline, uuid.str())))
            return {{}, "Cannot plan the proof preset UUID."};

        const auto applied = solstice::preset::apply (baseline, std::move (combined));
        if (! applied.valid())
            return {{}, "Cannot apply the proof preset edits."};

        const auto start = std::chrono::steady_clock::now();
        auto attempts = 1;
        const auto reload = settlePolls > 0
            ? reloadBlocking (session, *applied.document, settlePolls)
            : quickReload (*applied.document, attempts);
        if (log)
            log ("load " + std::to_string (loads) + "\t" + label + "\t"
                 + std::to_string (std::chrono::duration_cast<std::chrono::milliseconds> (
                                       std::chrono::steady_clock::now() - start)
                                       .count())
                 + " ms" + (attempts > 1 ? "\tattempts " + std::to_string (attempts) : "")
                 + (reload.ok() ? "" : "\t" + reload.error));
        if (! reload.ok())
            return {{}, reload.error};
        auto preset = PresetStateAdapter::readLoadedPreset (reload.state);
        if (! preset.error.empty())
            return {{}, preset.error};
        return {std::move (preset), {}};
    }

private:
    // The plugin sometimes drops a state that arrives while it finishes earlier work.
    // A short wait and a new state send cost less than the long reload timeout.
    ReloadResult quickReload (const solstice::preset::PresetDocument& document, int& attempts)
    {
        const auto& uuid = document.uuid().value;
        for (attempts = 1; attempts <= quickReloadAttempts; ++attempts)
        {
            const auto current = session.getState();
            if (! current.ok())
                return {{}, current.error};
            const auto state = PresetStateAdapter::build (document, current);
            if (! state.ok())
                return {{}, state.error};
            if (const auto set = session.setState (state); ! set.ok())
                return {{}, set.error};
            const auto sent = std::chrono::steady_clock::now();
            while (std::chrono::steady_clock::now() - sent < std::chrono::milliseconds (quickReloadWaitMilliseconds))
            {
                pumpMessages (quickReloadPollMilliseconds);
                // After the first render, the plugin swaps in a new player graph on the next audio block.
                if (processWhileLoading)
                    (void) session.renderMidi ({}, HostSession::blockSize);
                auto readback = session.getState();
                if (! readback.ok())
                    return {{}, readback.error};
                if (PresetStateAdapter::loadedPresetUuid (readback) == uuid)
                    return {std::move (readback), {}};
            }
        }
        attempts = quickReloadAttempts;
        return {{}, "The plugin did not load the proof preset."};
    }

public:
    bool processWhileLoading = false;

private:
    HostSession& session;
    const solstice::preset::PresetDocument& baseline;
    const std::function<void (const std::string&)>& log;
    std::uint64_t loads = 0;
};

struct ValueCheck
{
    std::size_t index = 0;
    std::string written;
    double expected = 0.0;
};

void finish (FieldProofResult& result)
{
    result.pass = result.readbackPass && result.clampPass && result.renderPass;
}
} // namespace

std::string fieldProofTemplate (const std::string& field)
{
    static const std::regex digits (R"(\b\d+\b)");
    return std::regex_replace (field, digits, "N");
}

FieldProofFactsResult readFieldProofFacts (const std::filesystem::path& path)
{
    try
    {
        std::ifstream stream (path, std::ios::binary);
        if (! stream)
            return {{}, "Could not read field values: " + path.string()};
        const std::string text {std::istreambuf_iterator<char> (stream), std::istreambuf_iterator<char>()};
        const auto json = juce::JSON::parse (juce::String::fromUTF8 (text.data(), static_cast<int> (text.size())));
        const auto* fields = json["fields"].getArray();
        if (fields == nullptr)
            return {{}, "Field values have no fields array."};

        FieldProofFactsResult result;
        for (const auto& value : *fields)
        {
            if (value.getDynamicObject() == nullptr || ! value.hasProperty ("id"))
                return {{}, "A field value is not an object with an ID."};
            const auto* choices = value["enum"].getArray();
            if (value["type"].isVoid() || value["rawMin"].isVoid() || value["rawMax"].isVoid())
                continue;
            FieldProofFact fact;
            fact.id = value["id"].toString().toStdString();
            fact.minimum = static_cast<double> (value["rawMin"]);
            fact.maximum = static_cast<double> (value["rawMax"]);
            fact.step = value["step"].isVoid() ? 0.0 : static_cast<double> (value["step"]);
            fact.readScale = value["studioPlayerReadScale"].isVoid()
                ? 1.0
                : static_cast<double> (value["studioPlayerReadScale"]);
            fact.choiceCount = choices == nullptr ? 0 : static_cast<std::size_t> (choices->size());
            if (fact.minimum > fact.maximum)
                return {{}, "Field " + fact.id + " has a minimum above its maximum."};
            result.facts.push_back (std::move (fact));
        }
        return result;
    }
    catch (const std::exception& exception)
    {
        return {{}, std::string ("Could not parse field values: ") + exception.what()};
    }
}

FieldProofContextsResult readFieldProofContexts (const std::filesystem::path& path)
{
    try
    {
        std::ifstream stream (path, std::ios::binary);
        if (! stream)
            return {{}, "Could not read field contexts: " + path.string()};
        const std::string text {std::istreambuf_iterator<char> (stream), std::istreambuf_iterator<char>()};
        const auto json = juce::JSON::parse (juce::String::fromUTF8 (text.data(), static_cast<int> (text.size())));
        const auto* entries = json["contexts"].getArray();
        if (entries == nullptr)
            return {{}, "Field contexts have no contexts array."};

        FieldProofContextsResult result;
        for (const auto& entry : *entries)
        {
            FieldProofContext context;
            context.id = entry["id"].toString().toStdString();
            context.field = entry["field"].toString().toStdString();
            context.reason = entry["reason"].toString().toStdString();
            if (const auto* variants = entry["variants"].getArray())
                for (const auto& item : *variants)
                {
                    FieldProofVariant variant;
                    if (const auto* writes = item["writes"].getArray())
                        for (const auto& write : *writes)
                            variant.writes.push_back ({write["id"].toString().toStdString(),
                                                       write["raw"].toString().toStdString()});
                    if (const auto* connections = item["connections"].getArray())
                        for (const auto& connection : *connections)
                            variant.connections.push_back ({static_cast<std::size_t> (static_cast<int> (connection["index"])),
                                                            connection["source"].toString().toStdString(),
                                                            connection["dest"].toString().toStdString()});
                    if (const auto* wavetables = item["wavetables"].getArray())
                        for (const auto& wt : *wavetables)
                            variant.wavetables.push_back ({static_cast<std::size_t> (static_cast<int> (wt["source"])),
                                                            wt["id"].toString().toStdString(),
                                                            wt["name"].toString().toStdString()});
                    if (const auto* events = item["events"].getArray())
                        for (const auto& event : *events)
                            variant.events.push_back ({static_cast<std::size_t> (static_cast<int> (event["frame"])),
                                                       event["kind"].toString().toStdString(),
                                                       static_cast<int> (event["channel"]),
                                                       static_cast<int> (event["number"]),
                                                       static_cast<int> (event["value"])});
                    if (const auto* control = item["control"].getDynamicObject())
                    {
                        variant.controlMetric =
                            item["control"]["metric"].toString().toStdString();
                        variant.controlDirection =
                            item["control"]["direction"].toString().toStdString();
                        if (variant.controlMetric != "outputRms"
                            && variant.controlMetric != "sideRms")
                            return {{}, "Field context " + context.id
                                + " has an unsupported control metric."};
                        if (variant.controlDirection != "higher"
                            && variant.controlDirection != "lower"
                            && variant.controlDirection != "either")
                            return {{}, "Field context " + context.id
                                + " has an unsupported control direction."};
                    }
                    context.variants.push_back (std::move (variant));
                }
            if (context.id.empty() || context.field.empty())
                return {{}, "A field context has no template or field."};
            if (context.variants.empty() && context.reason.empty())
                return {{}, "Field context " + context.id + " has no variant and no reason."};
            result.contexts.push_back (std::move (context));
        }
        return result;
    }
    catch (const std::exception& exception)
    {
        return {{}, std::string ("Could not parse field contexts: ") + exception.what()};
    }
}

std::vector<FieldProofResult> proveFieldFacts (
    HostSession& session,
    const solstice::preset::PresetDocument& baseline,
    const std::vector<FieldProofFact>& facts,
    const std::vector<FieldProofContext>& contexts,
    const std::function<void (const std::string&)>& log)
{
    std::vector<FieldProofResult> results (facts.size());
    std::map<std::string, std::size_t> indexOf;
    for (std::size_t index = 0; index < facts.size(); ++index)
    {
        results[index].field = facts[index].id;
        results[index].templateId = fieldProofTemplate (facts[index].id);
        results[index].readbackPass = true;
        results[index].clampPass = true;
        indexOf[facts[index].id] = index;
    }

    ProofLoader loader (session, baseline, log);
    // The first load waits until the plugin keeps the preset. A new instance can replace it with its default program.
    const auto initial = loader.load ({}, {}, "baseline", presetReloadFirstLoadSettlePolls);
    if (! initial.error.empty())
    {
        for (auto& result : results)
        {
            result.readbackPass = false;
            result.clampPass = false;
            result.failures.push_back ("load: " + initial.error);
            finish (result);
        }
        return results;
    }

    const auto check = [&] (const std::string& label, const std::vector<ValueCheck>& checks, const bool clamp) {
        if (checks.empty())
            return;
        std::vector<FieldProofWrite> writes;
        for (const auto& item : checks)
            writes.push_back ({facts[item.index].id, item.written});
        auto batch = loader.load (writes, {}, label);
        if (! batch.error.empty() && checks.size() > 1)
            batch = loader.load (writes, {}, label + " retry");
        for (const auto& item : checks)
        {
            const auto& fact = facts[item.index];
            auto& result = results[item.index];
            auto read = batch.error.empty() ? readValue (batch.preset, fact.id) : std::string {};
            auto batched = true;
            if (! sameRaw (read, item.expected))
            {
                // A batch can hide a field effect. One load of this field alone decides the check.
                const auto alone = loader.load ({{fact.id, item.written}}, {}, label + " " + fact.id);
                read = alone.error.empty() ? readValue (alone.preset, fact.id) : std::string {};
                batched = false;
            }
            const auto passed = sameRaw (read, item.expected);
            if (clamp)
            {
                result.clampWritten = item.written;
                result.clampRead = read;
                const auto actual = number (read);
                result.clamp = passed ? "clamped"
                    : actual && *actual > fact.maximum ? "stored-unclamped"
                                                       : "unexpected";
                if (! passed)
                {
                    result.clampPass = false;
                    result.failures.push_back ("clamp: wrote " + item.written + ", read "
                                               + (read.empty() ? "nothing" : read) + ".");
                }
                continue;
            }
            result.values.push_back ({label, item.written, read, batched});
            if (! passed)
            {
                result.readbackPass = false;
                result.failures.push_back ("readback " + label + ": wrote " + item.written + ", read "
                                           + (read.empty() ? "nothing" : read) + ".");
            }
        }
    };

    std::vector<ValueCheck> minimum;
    std::vector<ValueCheck> maximum;
    std::vector<ValueCheck> interior;
    std::vector<ValueCheck> clamp;
    std::size_t choiceCount = 0;
    for (std::size_t index = 0; index < facts.size(); ++index)
    {
        const auto& fact = facts[index];
        const auto increment = fact.choiceCount > 0 ? 1.0
            : fact.step > 0.0                       ? fact.step
                                                    : 0.1 * (fact.maximum - fact.minimum);
        // ROLI Studio Player scales host-capped fields (such as Wavetable Unison by 4/9) before clamping to [0, 1].
        clamp.push_back ({index,
                          rawToken (fact.maximum + increment),
                          std::min (fact.maximum, (fact.maximum + increment) * fact.readScale)});
        if (fact.choiceCount > 0)
        {
            choiceCount = std::max (choiceCount, fact.choiceCount);
            continue;
        }
        minimum.push_back ({index, rawToken (fact.minimum), fact.minimum * fact.readScale});
        maximum.push_back ({index, rawToken (fact.maximum), fact.maximum * fact.readScale});
        auto middle = fact.minimum + (fact.maximum - fact.minimum) * 0.5;
        if (fact.step > 0.0)
            middle = fact.minimum + std::round ((middle - fact.minimum) / fact.step) * fact.step;
        if (middle > fact.minimum && middle < fact.maximum)
            interior.push_back ({index, rawToken (middle), middle * fact.readScale});
    }
    check ("minimum", minimum, false);
    check ("maximum", maximum, false);
    check ("interior", interior, false);
    for (std::size_t choice = 0; choice < choiceCount; ++choice)
    {
        std::vector<ValueCheck> checks;
        std::vector<FieldProofWrite> lastChoices;
        for (std::size_t index = 0; index < facts.size(); ++index)
        {
            const auto& fact = facts[index];
            if (fact.choiceCount == 0)
                continue;
            const auto value = fact.minimum + static_cast<double> (std::min (choice, fact.choiceCount - 1));
            if (choice < fact.choiceCount)
                checks.push_back ({index, rawToken (value), value});
        }
        check ("choice " + std::to_string (choice), checks, false);
    }
    check ("clamp", clamp, true);

    std::map<std::string, const FieldProofContext*> contextOf;
    for (const auto& context : contexts)
        contextOf[context.id] = &context;
    std::map<std::string, std::vector<std::size_t>> templates;
    for (std::size_t index = 0; index < facts.size(); ++index)
        templates[results[index].templateId].push_back (index);

    struct NoiseMetrics
    {
        double diff = 0.0;
        double energy = 0.0;
        double side = 0.0;
        double firstRms = 0.0;
        double secondRms = 0.0;
    };
    std::map<std::string, NoiseMetrics> noiseFloors;
    const auto renderLoaded = [&] (const ProofLoader::Loaded& loaded,
                                   const FieldProofVariant& variant,
                                   const bool waitForSampleLoad = false) {
        if (! loaded.error.empty())
            return RenderResult {};
        pumpMessages (waitForSampleLoad ? 1000 : renderSettleMilliseconds);
        auto render = session.renderMidi (renderEvents (variant), renderFrames);
        // Sampler and Granular instruments finish loading samples asynchronously after setState.
        if (waitForSampleLoad && render.ok() && renderRms (render) < minimumAudibleDifference)
        {
            for (int poll = 0; poll < 120; ++poll)
            {
                (void) session.renderMidi ({}, HostSession::blockSize);
                pumpMessages (500);
                auto retry = session.renderMidi (renderEvents (variant), renderFrames);
                if (retry.ok() && renderRms (retry) >= minimumAudibleDifference)
                    return retry;
            }
        }
        return render;
    };
    // The first render after the plugin starts processing differs from later renders of the same preset.
    (void) renderLoaded (loader.load ({}, {}, "render warm-up"), {});
    loader.processWhileLoading = true;
    const auto isSampleTemplate = [] (const std::string& id) {
        return id.find ("Sampler") != std::string::npos
            || id.find ("Granular") != std::string::npos;
    };
    const auto noiseFloor = [&] (const FieldProofVariant& variant,
                                 const std::string& label,
                                 const bool waitForSampleLoad) {
        const auto key = variantKey (variant);
        if (const auto found = noiseFloors.find (key); found != noiseFloors.end())
            return found->second;
        // Two loads of the same context show the render difference that the field did not cause.
        const auto first = loader.load (variant.writes, variant.connections, label + " noise A", 0, variant.wavetables);
        const auto firstRender = renderLoaded (first, variant, waitForSampleLoad);
        const auto second = loader.load (variant.writes, variant.connections, label + " noise B", 0, variant.wavetables);
        const auto secondRender = renderLoaded (second, variant, waitForSampleLoad);
        const NoiseMetrics metrics {
            differenceRms (firstRender, secondRender),
            std::abs (renderRms (firstRender) - renderRms (secondRender)),
            std::abs (sideRms (firstRender) - sideRms (secondRender)),
            renderRms (firstRender),
            renderRms (secondRender)
        };
        noiseFloors[key] = metrics;
        return metrics;
    };

    for (const auto& [templateId, members] : templates)
    {
        const auto failAll = [&] (const std::string& reason) {
            for (const auto index : members)
            {
                results[index].renderPass = false;
                results[index].failures.push_back ("render: " + reason);
            }
        };
        const auto contextFound = contextOf.find (templateId);
        if (contextFound == contextOf.end())
        {
            failAll ("no render context for " + templateId + ".");
            continue;
        }
        const auto& context = *contextFound->second;
        if (context.variants.empty())
        {
            for (const auto index : members)
            {
                results[index].renderExcluded = true;
                results[index].renderExclusion = context.reason;
                results[index].renderProof = "excluded";
                results[index].renderSource = context.field;
            }
            continue;
        }
        const auto direct = indexOf.find (context.field);
        if (direct == indexOf.end())
        {
            failAll ("the direct field " + context.field + " is not in this proof run.");
            continue;
        }
        auto& directResult = results[direct->second];
        if (! directResult.readbackPass || ! directResult.clampPass)
        {
            failAll ("the direct field " + context.field + " failed its value checks.");
            continue;
        }

        const auto& fact = facts[direct->second];
        const auto low = rawToken (fact.minimum);
        const auto high = rawToken (fact.maximum);
        auto best = -1.0;
        auto bestNoise = 0.0;
        auto passedVariant = -1;
        const auto waitForSample = isSampleTemplate (templateId);
        for (std::size_t variantIndex = 0; variantIndex < context.variants.size() && passedVariant < 0; ++variantIndex)
        {
            const auto& variant = context.variants[variantIndex];
            const auto label = templateId + " variant " + std::to_string (variantIndex);
            const auto floor = noiseFloor (variant, label, waitForSample);
            auto lowWrites = variant.writes;
            lowWrites.push_back ({fact.id, low});
            auto highWrites = variant.writes;
            highWrites.push_back ({fact.id, high});
            const auto lowLoad = loader.load (lowWrites, variant.connections, label + " minimum", 0, variant.wavetables);
            const auto lowRender = sameRaw (readValue (lowLoad.preset, fact.id), fact.minimum * fact.readScale)
                ? renderLoaded (lowLoad, variant, waitForSample)
                : RenderResult {};
            const auto highLoad = loader.load (highWrites, variant.connections, label + " maximum", 0, variant.wavetables);
            const auto highRender = sameRaw (readValue (highLoad.preset, fact.id), fact.maximum * fact.readScale)
                ? renderLoaded (highLoad, variant, waitForSample)
                : RenderResult {};
            const auto endpointsValid = lowLoad.error.empty()
                && highLoad.error.empty()
                && lowRender.ok()
                && highRender.ok()
                && ! lowRender.interleavedSamples.empty()
                && ! highRender.interleavedSamples.empty();
            const auto difference = differenceRms (lowRender, highRender);
            const auto energyDelta = std::abs (renderRms (lowRender) - renderRms (highRender));
            const auto stereoDelta = std::abs (sideRms (lowRender) - sideRms (highRender));
            const auto lowRms = renderRms (lowRender);
            const auto highRms = renderRms (highRender);
            const auto lowSideRms = sideRms (lowRender);
            const auto highSideRms = sideRms (highRender);
            const auto strictPass = difference > std::max (minimumAudibleDifference, noiseMargin * floor.diff)
                || energyDelta > std::max (minimumAudibleDifference, noiseMargin * floor.energy)
                || stereoDelta > std::max (minimumAudibleDifference, noiseMargin * floor.side);
            const auto closePass = std::min (floor.firstRms, floor.secondRms)
                    > minimumAudibleDifference
                && std::max (floor.firstRms, floor.secondRms)
                    <= controlCloseRmsRatio
                        * std::min (floor.firstRms, floor.secondRms);
            const auto controlValue = [&] (const RenderResult& render)
            {
                return variant.controlMetric == "sideRms"
                    ? sideRms (render)
                    : renderRms (render);
            };
            const auto controlDelta = controlValue (highRender) - controlValue (lowRender);
            const auto controlAudible = std::abs (controlDelta) > minimumAudibleDifference;
            const auto controlDirection = controlDelta > 0.0 ? "higher"
                : controlDelta < 0.0                      ? "lower"
                                                          : "";
            const auto controlDirectionPass =
                ! variant.controlMetric.empty() && ! std::string (controlDirection).empty()
                && (variant.controlDirection == "either"
                    || variant.controlDirection == controlDirection);
            const auto controlPass =
                closePass && controlAudible && controlDirectionPass;
            const auto passed = endpointsValid && (variant.controlMetric.empty()
                ? strictPass
                : controlPass);
            if (passed || difference > best)
            {
                best = difference;
                bestNoise = floor.diff;
                directResult.renderLowRms = lowRms;
                directResult.renderHighRms = highRms;
                directResult.renderLowSideRms = lowSideRms;
                directResult.renderHighSideRms = highSideRms;
                directResult.renderControlDelta = controlDelta;
                directResult.renderClosePass = closePass;
                directResult.renderAudiblePass = variant.controlMetric.empty()
                    ? strictPass
                    : controlAudible;
                directResult.renderControlDirectionPass = controlDirectionPass;
                directResult.renderControlMetric = variant.controlMetric;
                directResult.renderControlExpectedDirection =
                    variant.controlDirection;
                directResult.renderControlDirection = controlDirection;
                directResult.renderVariant = static_cast<int> (variantIndex);
                directResult.context = describe (variant);
            }
            if (passed)
                passedVariant = static_cast<int> (variantIndex);
        }
        directResult.renderDifferenceRms = std::max (best, 0.0);
        directResult.renderNoiseRms = bestNoise;
        directResult.renderProof = "direct";
        directResult.renderSource = context.field;
        if (passedVariant < 0)
        {
            std::ostringstream reason;
            reason << "difference RMS " << directResult.renderDifferenceRms << " with noise RMS " << bestNoise
                   << " is not audible in " << context.variants.size() << " contexts.";
            directResult.failures.push_back ("render: " + reason.str());
            for (const auto index : members)
                if (index != direct->second)
                    results[index].failures.push_back ("render: the template render of " + context.field + " failed.");
            continue;
        }
        directResult.renderPass = true;
        for (const auto index : members)
        {
            if (index == direct->second)
                continue;
            auto& result = results[index];
            if (! result.readbackPass || ! result.clampPass)
            {
                result.failures.push_back ("render: not inherited because the value checks failed.");
                continue;
            }
            result.renderPass = true;
            result.renderProof = "inherited";
            result.renderSource = context.field;
        }
    }

    for (auto& result : results)
        finish (result);
    return results;
}
} // namespace solstice::host
