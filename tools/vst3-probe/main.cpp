#include "FieldProof.h"
#include "HostSession.h"
#include "Preset.h"
#include "PresetReload.h"
#include "RawStateWait.h"

#include <juce_events/juce_events.h>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#else
#include <fstream>
#include <unistd.h>
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr auto defaultPlugin =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

struct Note
{
    std::size_t onFrame = 0;
    std::size_t offFrame = 0;
    int number = 60;
    int channel = 1;
    int velocity = 100;
};

struct Step
{
    enum class Kind
    {
        initial,
        preset,
        rawState
    };

    Kind kind = Kind::initial;
    std::filesystem::path inputPath;
    std::filesystem::path dumpStatePath;
    std::filesystem::path renderPath;
    int pumpMilliseconds = 0;
    std::size_t renderFrames = 48000U * 2U;
    std::size_t noteOnFrame = 0;
    std::size_t noteOffFrame = 48000U;
    std::optional<double> tempoBpm;
    std::vector<solstice::host::TransportStep> transport;
    std::vector<Note> notes;
};

struct Options
{
    std::filesystem::path pluginPath = defaultPlugin;
    int blockSize = solstice::host::HostSession::blockSize;
    std::vector<Step> steps {Step {}};
    bool dumpParameters = false;
    bool proveFields = false;
    std::string fieldsGlob = "*";
    std::filesystem::path fieldValuesPath = "preset-schema/2.0.11.field-values.json";
    std::filesystem::path fieldContextsPath = "preset-schema/2.0.11.field-contexts.json";
    std::filesystem::path baselinePath = "test-data/equator2-2.0.11/init-mpe.equatorpreset";
    std::filesystem::path outPath = "test-data/equator2-2.0.11/evidence/host-vst3.json";
};

bool takeValue (const std::vector<std::string>& arguments,
                std::size_t& index,
                std::filesystem::path& destination)
{
    if (index + 1 >= arguments.size())
        return false;
    destination = arguments[++index];
    return true;
}

// Reads ON:OFF:NOTE:CHANNEL:VELOCITY, for example 0:30000:60:2:100.
bool parseNote (const std::string& text, Note& note)
{
    std::vector<long long> values;
    std::size_t start = 0;
    while (start <= text.size())
    {
        const auto end = std::min (text.find (':', start), text.size());
        const auto part = text.substr (start, end - start);
        if (part.empty() || part.find_first_not_of ("0123456789") != std::string::npos
            || part.size() > 12)
            return false;
        values.push_back (std::stoll (part));
        start = end + 1;
    }
    if (values.size() != 5 || values[1] <= values[0] || values[2] > 127
        || values[3] < 1 || values[3] > 16 || values[4] < 1 || values[4] > 127)
        return false;
    note = {static_cast<std::size_t> (values[0]), static_cast<std::size_t> (values[1]),
            static_cast<int> (values[2]), static_cast<int> (values[3]), static_cast<int> (values[4])};
    return true;
}

template <typename T>
bool parseNumber (const std::string& text, T& value)
{
    const auto end = text.data() + text.size();
    const auto result = std::from_chars (text.data(), end, value);
    return result.ec == std::errc {} && result.ptr == end;
}

bool parseOptions (const std::vector<std::string>& arguments, Options& options)
{
    // Dump, render, note, and pump options apply to the most recent load step.
    Note note;
    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        if (arguments[index] == "--plugin"
            && takeValue (arguments, index, options.pluginPath))
            continue;
        if (arguments[index] == "--block-size")
        {
            if (++index == arguments.size()
                || (arguments[index] != "128" && arguments[index] != "256" && arguments[index] != "512"))
            {
                std::cerr << "--block-size needs 128, 256 or 512 frames.\n";
                return false;
            }
            options.blockSize = std::stoi (arguments[index]);
            continue;
        }
        if (arguments[index] == "--dump-params")
        {
            options.dumpParameters = true;
            continue;
        }
        if (arguments[index] == "--prove-fields")
        {
            options.proveFields = true;
            continue;
        }
        if (arguments[index] == "--fields" && index + 1 < arguments.size())
        {
            options.fieldsGlob = arguments[++index];
            continue;
        }
        if (arguments[index] == "--field-values"
            && takeValue (arguments, index, options.fieldValuesPath))
            continue;
        if (arguments[index] == "--field-contexts"
            && takeValue (arguments, index, options.fieldContextsPath))
            continue;
        if (arguments[index] == "--baseline"
            && takeValue (arguments, index, options.baselinePath))
            continue;
        if (arguments[index] == "--out"
            && takeValue (arguments, index, options.outPath))
            continue;
        if (arguments[index] == "--dump-state"
            && takeValue (
                arguments, index, options.steps.back().dumpStatePath))
            continue;
        if (arguments[index] == "--render"
            && takeValue (
                arguments, index, options.steps.back().renderPath))
            continue;
        if (arguments[index] == "--render-frames"
            && index + 1 < arguments.size())
        {
            options.steps.back().renderFrames =
                std::stoull (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--note-on-frame"
            && index + 1 < arguments.size())
        {
            options.steps.back().noteOnFrame =
                std::stoull (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--note-off-frame"
            && index + 1 < arguments.size())
        {
            options.steps.back().noteOffFrame =
                std::stoull (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--note" && index + 1 < arguments.size()
            && parseNote (arguments[index + 1], note))
        {
            options.steps.back().notes.push_back (note);
            ++index;
            continue;
        }
        if (arguments[index] == "--transport" && index + 3 < arguments.size())
        {
            auto& step = options.steps.back();
            const auto& frame = arguments[++index];
            const auto& mode = arguments[++index];
            const auto& tempo = arguments[++index];
            solstice::host::TransportStep change {0, mode == "running", {}};
            if (step.tempoBpm || ! parseNumber (frame, change.sampleOffset)
                || (! change.playing && mode != "stopped")
                || (tempo != "none" && ! parseNumber (tempo, change.bpm.emplace())))
            {
                std::cerr << "Use --transport FRAME running|stopped BPM|none instead of --tempo.\n";
                return false;
            }
            step.transport.push_back (change);
            continue;
        }
        if (arguments[index] == "--tempo" && index + 1 < arguments.size()
            && options.steps.back().transport.empty())
        {
            options.steps.back().tempoBpm =
                std::stod (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--pump-ms"
            && index + 1 < arguments.size())
        {
            options.steps.back().pumpMilliseconds =
                std::stoi (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--load-preset"
            || arguments[index] == "--set-state-file")
        {
            Step step;
            step.kind = arguments[index] == "--load-preset"
                ? Step::Kind::preset
                : Step::Kind::rawState;
            if (takeValue (arguments, index, step.inputPath))
            {
                options.steps.push_back (step);
                continue;
            }
        }
        std::cerr << "Unknown or incomplete option: " << arguments[index]
                  << '\n';
        return false;
    }
    return true;
}

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

bool loadPreset (solstice::host::HostSession& session,
                 const std::string& preset,
                 const int settlePolls)
{
    const auto parsed = solstice::preset::parse (preset);
    if (! parsed.valid())
    {
        std::cerr << "Could not parse the preset.\n";
        return false;
    }

    const auto result = solstice::host::reloadBlocking (
        session, *parsed.document, settlePolls);
    if (! result.ok())
    {
        std::cerr << result.error << '\n';
        return false;
    }
    std::cout << "confirmed\t" << parsed.document->uuid().value << '\n';
    return true;
}

bool restoreRawState (solstice::host::HostSession& session,
                      const std::string& input)
{
    solstice::host::PluginStateBlob state;
    const auto* data = reinterpret_cast<const std::byte*> (input.data());
    state.bytes.assign (data, data + input.size());
    const auto expected = solstice::host::PresetStateAdapter::readLoadedPreset (state);
    if (! expected.error.empty() || expected.uuid.empty()
        || expected.engineNode.empty() || expected.version.empty() || expected.values.empty())
    {
        std::cerr << "Raw state has no complete preset: " << expected.error << '\n';
        return false;
    }

    for (int attempt = 0; attempt < solstice::host::presetReloadMaximumAttempts; ++attempt)
    {
        if (const auto result = session.setState (state); ! result.ok())
        {
            std::cerr << result.error << '\n';
            return false;
        }
        for (int poll = 0; poll < solstice::host::presetReloadMaximumPolls; ++poll)
        {
            solstice::host::pumpMessages (solstice::host::presetReloadPollIntervalMilliseconds);
            const auto current = session.getState();
            if (! current.ok())
            {
                std::cerr << current.error << '\n';
                return false;
            }
            const auto loaded = solstice::host::PresetStateAdapter::readLoadedPreset (current);
            if (! loaded.error.empty() && ! loaded.transient)
            {
                std::cerr << loaded.error << '\n';
                return false;
            }
            if (solstice::host::rawStateMatches (expected, loaded))
                return true;
        }
    }
    std::cerr << "The plugin did not restore raw state for UUID " << expected.uuid << ".\n";
    return false;
}

double rms (const solstice::host::RenderResult& render)
{
    if (render.interleavedSamples.empty())
        return 0.0;
    double sum = 0.0;
    for (const auto sample : render.interleavedSamples)
        sum += static_cast<double> (sample) * sample;
    return std::sqrt (
        sum / static_cast<double> (render.interleavedSamples.size()));
}

bool writeFile (const std::filesystem::path& path,
                const solstice::host::PluginStateBlob& state)
{
    std::ofstream stream (path, std::ios::binary);
    if (! stream)
        return false;
    stream.write (reinterpret_cast<const char*> (state.bytes.data()),
                  static_cast<std::streamsize> (state.bytes.size()));
    return stream.good();
}

void writeUint16 (std::ofstream& stream, const std::uint16_t value)
{
    const char bytes[] = {static_cast<char> (value & 0xFFU),
                          static_cast<char> ((value >> 8U) & 0xFFU)};
    stream.write (bytes, sizeof (bytes));
}

void writeUint32 (std::ofstream& stream, const std::uint32_t value)
{
    const char bytes[] = {static_cast<char> (value & 0xFFU),
                          static_cast<char> ((value >> 8U) & 0xFFU),
                          static_cast<char> ((value >> 16U) & 0xFFU),
                          static_cast<char> ((value >> 24U) & 0xFFU)};
    stream.write (bytes, sizeof (bytes));
}

bool writeWaveFile (const std::filesystem::path& path,
                    const solstice::host::RenderResult& render)
{
    if (! render.ok() || render.channels > 2
        || render.frames
               > (std::numeric_limits<std::uint32_t>::max() - 36U)
                     / (render.channels * 2U))
        return false;

    std::ofstream stream (path, std::ios::binary);
    if (! stream)
        return false;
    const auto channels = static_cast<std::uint16_t> (render.channels);
    // The probe writes little-endian 16-bit PCM in interleaved channel order.
    const auto byteRate = render.sampleRate * channels * 2U;
    const auto dataSize =
        static_cast<std::uint32_t> (render.frames * channels * 2U);

    stream.write ("RIFF", 4);
    writeUint32 (stream, 36U + dataSize);
    stream.write ("WAVEfmt ", 8);
    writeUint32 (stream, 16);
    writeUint16 (stream, 1);
    writeUint16 (stream, channels);
    writeUint32 (stream, render.sampleRate);
    writeUint32 (stream, byteRate);
    writeUint16 (stream, static_cast<std::uint16_t> (channels * 2U));
    writeUint16 (stream, 16);
    stream.write ("data", 4);
    writeUint32 (stream, dataSize);

    for (const auto sample : render.interleavedSamples)
    {
        const auto limited = std::clamp (sample, -1.0F, 1.0F);
        const auto integer = static_cast<std::int16_t> (
            std::lround (limited * 32767.0));
        writeUint16 (stream, static_cast<std::uint16_t> (integer));
    }
    return stream.good();
}

bool globMatches (const std::string& value, const std::string& glob)
{
    std::size_t valueIndex = 0;
    std::size_t globIndex = 0;
    auto star = std::string::npos;
    std::size_t retry = 0;
    while (valueIndex < value.size())
    {
        if (globIndex < glob.size()
            && (glob[globIndex] == '?' || glob[globIndex] == value[valueIndex]))
        {
            ++globIndex;
            ++valueIndex;
        }
        else if (globIndex < glob.size() && glob[globIndex] == '*')
        {
            star = globIndex++;
            retry = valueIndex;
        }
        else if (star != std::string::npos)
        {
            globIndex = star + 1;
            valueIndex = ++retry;
        }
        else
            return false;
    }
    while (globIndex < glob.size() && glob[globIndex] == '*')
        ++globIndex;
    return globIndex == glob.size();
}

struct Memory
{
    std::size_t workingSet = 0;
    std::size_t peakWorkingSet = 0;
};

Memory processMemory()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters {};
    counters.cb = sizeof (counters);
    if (GetProcessMemoryInfo (GetCurrentProcess(), &counters, sizeof (counters)) == 0)
        return {};
    return {counters.WorkingSetSize, counters.PeakWorkingSetSize};
#elif defined(__APPLE__)
    mach_task_basic_info info {};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info (mach_task_self(), MACH_TASK_BASIC_INFO,
                   reinterpret_cast<task_info_t> (&info), &count) != KERN_SUCCESS)
        return {};
    return {info.resident_size, info.resident_size_max};
#else
    std::ifstream statm ("/proc/self/statm");
    std::size_t sizePages = 0;
    std::size_t rssPages = 0;
    if (! (statm >> sizePages >> rssPages))
        return {};
    const auto pageSize = static_cast<std::size_t> (::sysconf (_SC_PAGESIZE));
    const auto rss = rssPages * pageSize;
    return {rss, rss};
#endif
}

juce::var stringArray (const std::vector<std::string>& values)
{
    juce::Array<juce::var> array;
    for (const auto& value : values)
        array.add (juce::String (value));
    return array;
}

juce::var resultJson (const solstice::host::FieldProofResult& result)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("field", juce::String (result.field));
    object->setProperty ("template", juce::String (result.templateId));
    juce::Array<juce::var> values;
    for (const auto& value : result.values)
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("check", juce::String (value.check));
        entry->setProperty ("written", juce::String (value.written));
        entry->setProperty ("read", juce::String (value.read));
        entry->setProperty ("batched", value.batched);
        values.add (entry);
    }
    object->setProperty ("values", values);
    object->setProperty ("clamp", juce::String (result.clamp));
    object->setProperty ("clampWritten", juce::String (result.clampWritten));
    object->setProperty ("clampRead", juce::String (result.clampRead));
    object->setProperty ("renderProof", juce::String (result.renderProof));
    object->setProperty ("renderSource", juce::String (result.renderSource));
    object->setProperty ("renderExcluded", result.renderExcluded);
    if (result.renderExcluded)
        object->setProperty ("renderExclusion",
                             juce::String (result.renderExclusion));
    if (result.renderProof == "direct")
    {
        object->setProperty ("renderVariant", result.renderVariant);
        object->setProperty ("renderDifferenceRms", result.renderDifferenceRms);
        object->setProperty ("renderNoiseRms", result.renderNoiseRms);
        object->setProperty ("renderLowRms", result.renderLowRms);
        object->setProperty ("renderHighRms", result.renderHighRms);
        object->setProperty ("renderLowSideRms", result.renderLowSideRms);
        object->setProperty ("renderHighSideRms", result.renderHighSideRms);
        object->setProperty ("renderControlDelta", result.renderControlDelta);
        object->setProperty ("renderControlMetric",
                             juce::String (result.renderControlMetric));
        object->setProperty ("renderControlExpectedDirection",
                             juce::String (result.renderControlExpectedDirection));
        object->setProperty ("renderControlDirection",
                             juce::String (result.renderControlDirection));
        auto* gates = new juce::DynamicObject();
        gates->setProperty ("close", result.renderClosePass);
        gates->setProperty ("audible", result.renderAudiblePass);
        gates->setProperty ("controlDirection", result.renderControlDirectionPass);
        object->setProperty ("renderGates", gates);
        object->setProperty ("context", stringArray (result.context));
    }
    auto* checks = new juce::DynamicObject();
    checks->setProperty ("readback", result.readbackPass);
    checks->setProperty ("clamp", result.clampPass);
    checks->setProperty ("render", result.renderPass);
    checks->setProperty ("renderExcluded", result.renderExcluded);
    object->setProperty ("checks", checks);
    object->setProperty ("pass", result.pass);
    object->setProperty ("failures", stringArray (result.failures));
    return object;
}

juce::String firstRenderFailure (const juce::var& field)
{
    if (const auto* failures = field["failures"].getArray())
        for (const auto& failure : *failures)
            if (failure.toString().startsWith ("render: "))
                return failure.toString().fromFirstOccurrenceOf ("render: ", false, false);
    return {};
}

bool writeProof (const std::filesystem::path& path,
                 const std::vector<solstice::host::FieldProofResult>& results,
                 const double elapsedSeconds)
{
    std::map<juce::String, juce::var> fields;
    if (std::filesystem::exists (path))
    {
        const auto existing = juce::JSON::parse (juce::String::fromUTF8 (readFile (path).c_str()));
        if (const auto* array = existing["fields"].getArray())
            for (const auto& field : *array)
                fields[field["field"].toString()] = field;
    }
    for (const auto& result : results)
    {
        const auto id = juce::String (result.field);
        auto updated = resultJson (result);
        if (const auto existing = fields.find (id); existing != fields.end())
        {
            for (const char* property :
                 {"modulationReadback", "modernReadback"})
                if (existing->second.hasProperty (property))
                    updated.getDynamicObject()->setProperty (
                        property, existing->second[property]);
        }
        fields[id] = updated;
    }

    int passed = 0;
    int accepted = 0;
    int readbackFailed = 0;
    int clampFailed = 0;
    int renderFailed = 0;
    int renderExcluded = 0;
    int renderDirect = 0;
    int renderInherited = 0;
    std::map<juce::String, juce::var> templates;
    juce::Array<juce::var> fieldArray;
    for (const auto& [id, field] : fields)
    {
        passed += static_cast<bool> (field["pass"]) ? 1 : 0;
        readbackFailed += static_cast<bool> (field["checks"]["readback"]) ? 0 : 1;
        clampFailed += static_cast<bool> (field["checks"]["clamp"]) ? 0 : 1;
        const auto rendered = static_cast<bool> (field["checks"]["render"]);
        const auto excluded =
            static_cast<bool> (field["checks"]["renderExcluded"]);
        if (static_cast<bool> (field["checks"]["readback"])
            && static_cast<bool> (field["checks"]["clamp"])
            && (rendered || excluded))
            ++accepted;
        renderFailed += rendered || excluded ? 0 : 1;
        renderExcluded += excluded ? 1 : 0;
        renderDirect += rendered && field["renderProof"] == "direct" ? 1 : 0;
        renderInherited += rendered && field["renderProof"] == "inherited" ? 1 : 0;
        fieldArray.add (field);

        const auto templateId = field["template"].toString();
        if (field["renderProof"] == "direct" || templates.count (templateId) == 0)
        {
            auto* entry = new juce::DynamicObject();
            entry->setProperty ("template", templateId);
            entry->setProperty ("direct", field["renderProof"] == "direct" ? field["field"] : juce::var());
            entry->setProperty ("render", field["renderProof"] == "direct" && rendered);
            entry->setProperty ("excluded", excluded);
            if (field["renderProof"] == "direct")
            {
                entry->setProperty ("differenceRms", field["renderDifferenceRms"]);
                entry->setProperty ("noiseRms", field["renderNoiseRms"]);
                entry->setProperty ("lowRms", field["renderLowRms"]);
                entry->setProperty ("highRms", field["renderHighRms"]);
                entry->setProperty ("lowSideRms", field["renderLowSideRms"]);
                entry->setProperty ("highSideRms", field["renderHighSideRms"]);
                entry->setProperty ("renderGates", field["renderGates"]);
            }
            if (excluded)
                entry->setProperty ("reason", field["renderExclusion"]);
            else if (! (field["renderProof"] == "direct" && rendered))
                entry->setProperty ("reason", firstRenderFailure (field));
            templates[templateId] = entry;
        }
    }

    auto* summary = new juce::DynamicObject();
    summary->setProperty ("fields", static_cast<int> (fields.size()));
    summary->setProperty ("passed", passed);
    summary->setProperty ("failed", static_cast<int> (fields.size()) - accepted);
    summary->setProperty ("readbackFailed", readbackFailed);
    summary->setProperty ("clampFailed", clampFailed);
    summary->setProperty ("renderFailed", renderFailed);
    summary->setProperty ("renderExcluded", renderExcluded);
    summary->setProperty ("accepted", accepted);
    summary->setProperty ("renderDirect", renderDirect);
    summary->setProperty ("renderInherited", renderInherited);

    juce::Array<juce::var> templateArray;
    for (const auto& entry : templates)
        templateArray.add (entry.second);

    auto* root = new juce::DynamicObject();
    root->setProperty ("plugin", "ROLI Studio Player.vst3");
    root->setProperty ("elapsedSeconds", std::round (elapsedSeconds));
    root->setProperty ("peakWorkingSetMegabytes",
                       static_cast<int> (processMemory().peakWorkingSet / (1024U * 1024U)));
    root->setProperty ("summary", summary);
    root->setProperty ("templates", templateArray);
    root->setProperty ("fields", fieldArray);
    std::ofstream output (path, std::ios::binary | std::ios::trunc);
    output << juce::JSON::toString (juce::var (root)).toStdString() << '\n';
    return output.good();
}

int runProof (const Options& options)
{
    const auto facts = solstice::host::readFieldProofFacts (options.fieldValuesPath);
    if (! facts.ok())
    {
        std::cerr << facts.error << '\n';
        return 1;
    }
    const auto contexts = solstice::host::readFieldProofContexts (options.fieldContextsPath);
    if (! contexts.ok())
    {
        std::cerr << contexts.error << '\n';
        return 1;
    }
    std::vector<solstice::host::FieldProofFact> selected;
    for (const auto& fact : facts.facts)
        if (globMatches (fact.id, options.fieldsGlob))
            selected.push_back (fact);
    if (selected.empty())
    {
        std::cerr << "No field matches " << options.fieldsGlob << ".\n";
        return 2;
    }
    const auto baseline = solstice::preset::parse (readFile (options.baselinePath));
    if (! baseline.valid())
    {
        std::cerr << "Could not parse the baseline preset.\n";
        return 1;
    }
    const auto loaded = solstice::host::HostSession::load (options.pluginPath, options.blockSize);
    if (! loaded.ok())
    {
        std::cerr << loaded.error << '\n';
        return 1;
    }

    const auto start = std::chrono::steady_clock::now();
    const auto seconds = [&start] {
        return std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    };
    const auto log = [&seconds] (const std::string& line) {
        const auto memory = processMemory();
        std::cout << std::fixed << std::setprecision (1) << seconds() << " s\t"
                  << memory.workingSet / (1024U * 1024U) << " MB\t" << line << std::endl;
    };
    const auto results = solstice::host::proveFieldFacts (
        *loaded.session, *baseline.document, selected, contexts.contexts, log);
    const auto elapsed = seconds();
    if (! writeProof (options.outPath, results, elapsed))
    {
        std::cerr << "Could not write proof: " << options.outPath.string() << '\n';
        return 1;
    }
    const auto passed = std::count_if (results.begin(), results.end(), [] (const auto& result) { return result.pass; });
    std::cout << "proved\t" << results.size() << "\tpassed\t" << passed << "\telapsedSeconds\t"
              << std::setprecision (0) << elapsed << "\tpeakWorkingSetMegabytes\t"
              << processMemory().peakWorkingSet / (1024U * 1024U) << '\n';
    return 0;
}

int run (const Options& options)
{
    if (options.proveFields)
        return runProof (options);
    const auto loaded = solstice::host::HostSession::load (options.pluginPath, options.blockSize);
    if (! loaded.ok())
    {
        std::cerr << loaded.error << '\n';
        return 1;
    }

    if (options.dumpParameters)
    {
        const auto parameters = loaded.session->listParameters();
        if (! parameters.ok())
        {
            std::cerr << parameters.error << '\n';
            return 1;
        }
        for (const auto& parameter : parameters.parameters)
            std::cout << parameter.index << '\t' << parameter.id << '\t'
                      << std::setprecision (9) << parameter.value << '\t'
                      << parameter.name << '\n';
    }

    bool hasReloadedPreset = false;
    for (const auto& step : options.steps)
    {
        if (step.kind != Step::Kind::initial)
        {
            const auto input = readFile (step.inputPath);
            if (input.empty())
            {
                std::cerr << "Could not read input: "
                          << step.inputPath.string() << '\n';
                return 1;
            }
            if (step.kind == Step::Kind::preset)
            {
                const auto settlePolls = hasReloadedPreset
                    ? 0
                    : solstice::host::presetReloadFirstLoadSettlePolls;
                if (! loadPreset (*loaded.session, input, settlePolls))
                    return 1;
                hasReloadedPreset = true;
            }
            else
            {
                if (! restoreRawState (*loaded.session, input))
                    return 1;
            }
            std::cout << "loaded\t" << step.inputPath.string() << '\n';
        }

        if (step.pumpMilliseconds > 0)
            solstice::host::pumpMessages (step.pumpMilliseconds);

        if (! step.dumpStatePath.empty())
        {
            const auto state = loaded.session->getState();
            if (! state.ok())
            {
                std::cerr << state.error << '\n';
                return 1;
            }
            if (! writeFile (step.dumpStatePath, state))
            {
                std::cerr << "Could not write state: "
                          << step.dumpStatePath.string() << '\n';
                return 1;
            }
        }

        if (! step.renderPath.empty())
        {
            std::vector<Note> notes = step.notes;
            if (notes.empty())
                notes.push_back ({step.noteOnFrame, step.noteOffFrame, 60, 1, 100});
            std::vector<solstice::host::MidiRenderEvent> events;
            for (const auto& note : notes)
            {
                events.push_back ({note.onFrame, juce::MidiMessage::noteOn (
                    note.channel, note.number, static_cast<juce::uint8> (note.velocity))});
                events.push_back ({note.offFrame,
                    juce::MidiMessage::noteOff (note.channel, note.number)});
            }
            // Events at the same frame keep their argument order.
            std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
                { return a.sampleOffset < b.sampleOffset; });
            const auto render = step.transport.empty()
                ? loaded.session->renderMidi (events, step.renderFrames, step.tempoBpm.value_or (0.0))
                : loaded.session->renderTransport (events, step.renderFrames, step.transport);
            if (! render.ok())
            {
                std::cerr << render.error << '\n';
                return 1;
            }
            if (! writeWaveFile (step.renderPath, render))
            {
                std::cerr << "Could not write render: "
                          << step.renderPath.string() << '\n';
                return 1;
            }
            std::cout << "rms\t" << std::setprecision (6) << rms (render)
                      << '\t' << step.renderPath.string() << '\n';
        }
    }

    return 0;
}
} // namespace

int main (const int argc, const char* const argv[])
{
    std::vector<std::string> arguments;
    arguments.reserve (static_cast<std::size_t> (argc - 1));
    for (int index = 1; index < argc; ++index)
        arguments.emplace_back (argv[index]);

    Options options;
    if (! parseOptions (arguments, options))
        // Exit 2 is reserved for command-line errors.
        return 2;

    juce::ScopedJuceInitialiser_GUI initializer;
    return run (options);
}
