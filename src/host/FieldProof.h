#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::host
{
class HostSession;

/**
 * One field fact read from the preset format 2.0.11 field values file.
 * The fact owns all strings. Any thread can copy it.
 * A fact with choiceCount above zero is a choice field with raw values 0 to choiceCount - 1.
 */
struct FieldProofFact
{
    std::string id;
    double minimum = 0.0;
    double maximum = 0.0;
    double step = 0.0;
    double readScale = 1.0;
    std::size_t choiceCount = 0;
};

/** One wavetable slot change in a render context. The struct owns both strings. */
struct FieldProofWavetable
{
    std::size_t source = 1;
    std::string id;
    std::string name;
};

/** One scalar write in a render context. The write owns both strings. */
struct FieldProofWrite
{
    std::string field;
    std::string raw;
};

/**
 * One modulation connection change in a render context.
 * index is the connection order in MODMATRIX. An empty source or destination keeps the original text.
 */
struct FieldProofConnection
{
    std::size_t index = 0;
    std::string source;
    std::string destination;
};

/**
 * One MIDI event in a render context. kind is noteOn, noteOff, or controller.
 * number is the note or controller number. value is the velocity or controller value.
 */
struct FieldProofEvent
{
    std::size_t frame = 0;
    std::string kind;
    int channel = 1;
    int number = 60;
    int value = 100;
};

/**
 * One way to make a field template audible. An empty event list uses one note
 * on channel 1 for one second. controlMetric and controlDirection enable a
 * scalar close, audible, and direction proof for stochastic sample output.
 * controlDirection accepts higher, lower, or either.
 */
struct FieldProofVariant
{
    std::vector<FieldProofWrite> writes;
    std::vector<FieldProofConnection> connections;
    std::vector<FieldProofWavetable> wavetables;
    std::vector<FieldProofEvent> events;
    std::string controlMetric;
    std::string controlDirection;
};

/**
 * The render context of one field template. The context owns all data.
 * field is the instance that gets the direct render. A context without variants
 * cannot make the template audible, and reason tells why.
 */
struct FieldProofContext
{
    std::string id;
    std::string field;
    std::vector<FieldProofVariant> variants;
    std::string reason;
};

/**
 * One value check. The result owns its tokens.
 * batched is false when the value comes from a load of this field alone.
 */
struct FieldProofValue
{
    std::string check;
    std::string written;
    std::string read;
    bool batched = true;
};

/**
 * The proof of one field. The result owns all data.
 * renderProof is direct, inherited, or empty when no render result applies.
 */
struct FieldProofResult
{
    std::string field;
    std::string templateId;
    std::string renderProof;
    std::string renderSource;
    std::vector<FieldProofValue> values;
    std::string clamp;
    std::string clampWritten;
    std::string clampRead;
    double renderDifferenceRms = 0.0;
    double renderNoiseRms = 0.0;
    double renderLowRms = 0.0;
    double renderHighRms = 0.0;
    double renderLowSideRms = 0.0;
    double renderHighSideRms = 0.0;
    double renderControlDelta = 0.0;
    bool renderClosePass = false;
    bool renderAudiblePass = false;
    bool renderControlDirectionPass = false;
    std::string renderControlMetric;
    std::string renderControlExpectedDirection;
    std::string renderControlDirection;
    int renderVariant = -1;
    std::vector<std::string> context;
    bool readbackPass = false;
    bool clampPass = false;
    bool renderPass = false;
    bool renderExcluded = false;
    std::string renderExclusion;
    bool pass = false;
    std::vector<std::string> failures;
};

/** Field facts or a read error. The result owns all data. */
struct FieldProofFactsResult
{
    std::vector<FieldProofFact> facts;
    std::string error;

    [[nodiscard]] bool ok() const { return error.empty(); }
};

/** Render contexts or a read error. The result owns all data. */
struct FieldProofContextsResult
{
    std::vector<FieldProofContext> contexts;
    std::string error;

    [[nodiscard]] bool ok() const { return error.empty(); }
};

/**
 * Reads the facts of every field that has a range or choices.
 * Any thread can call it. Unreadable files return an error.
 */
[[nodiscard]] FieldProofFactsResult readFieldProofFacts (
    const std::filesystem::path& path);

/**
 * Reads the render context of each field template.
 * Any thread can call it. Unreadable files return an error.
 */
[[nodiscard]] FieldProofContextsResult readFieldProofContexts (
    const std::filesystem::path& path);

/**
 * Returns the template of a field ID. Each number in the ID becomes N.
 * Any thread can call it.
 */
[[nodiscard]] std::string fieldProofTemplate (const std::string& field);

/**
 * Proves fields in one loaded host. The message thread calls it.
 * The function does not keep the session, baseline, or log after it returns.
 * The value checks load batch presets and do not render. The render checks run
 * after all value checks. Load and render errors become failed field results.
 * log receives one line for each preset load. Allocation exceptions propagate.
 */
[[nodiscard]] std::vector<FieldProofResult> proveFieldFacts (
    HostSession& session,
    const solstice::preset::PresetDocument& baseline,
    const std::vector<FieldProofFact>& facts,
    const std::vector<FieldProofContext>& contexts,
    const std::function<void (const std::string&)>& log = {});
} // namespace solstice::host
