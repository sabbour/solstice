#include "../host/LocalPreset.h"
#include "LocalAssetResolver.h"
#include "PresetLibrary.h"
#include "PresetSession.h"
#include "RuntimePreset.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace
{
using namespace solstice;
using Error = synth::RuntimePresetError;
using Diagnostic = synth::RuntimePresetResult::Diagnostic;

const char* errorName(Error error)
{
    switch (error)
    {
        case Error::InvalidDocument: return "invalid-document";
        case Error::UnsupportedSourceType: return "source-type";
        case Error::UnsupportedFilterRouting: return "filter-routing";
        case Error::UnsupportedEffectType: return "effect-type";
        case Error::UnsupportedEffectRouting: return "effect-routing";
        case Error::UnsupportedEffectSetting: return "effect-setting";
        case Error::EffectStorageLimitExceeded: return "effect-storage";
        case Error::UnsupportedEnvelopeRule: return "envelope";
        case Error::UnsupportedEnvelope2Rule: return "envelope";
        case Error::UnsupportedCurveShape: return "curve";
        case Error::UnsupportedModulationRule: return "modulation-rule";
        case Error::UnsupportedRoute: return "route";
        case Error::DuplicateRoute: return "duplicate-route";
        case Error::RouteLimitExceeded: return "route-limit";
        case Error::MissingAsset: return "missing-asset";
    }
    throw std::logic_error("Unknown runtime diagnostic");
}

const char* curveName(synth::ModulationCurveError error)
{
    using Curve = synth::ModulationCurveError;
    switch (error)
    {
        case Curve::None: return "none";
        case Curve::TooFewPoints: return "too-few-points";
        case Curve::TooManyPoints: return "too-many-points";
        case Curve::InvalidCoordinate: return "invalid-coordinate";
        case Curve::UnorderedPoints: return "unordered-points";
        case Curve::UnsupportedCoefficient: return "unsupported-coefficient";
    }
    throw std::logic_error("Unknown curve diagnostic");
}

void parameter(juce::var& row, const preset::PresetDocument& doc, const std::string& field,
               const juce::Identifier& key)
{
    for (const auto& item : doc.parameters())
        if (item.id == field)
        {
            row.getDynamicObject()->setProperty(key, juce::String(item.value.value));
            break;
        }
}

juce::var routeDetails(const preset::PresetDocument& doc, std::size_t route)
{
    juce::var row(new juce::DynamicObject());
    const auto& connection = doc.connections().at(route - 1);
    auto& object = *row.getDynamicObject();
    object.setProperty("route", static_cast<int>(route));
    object.setProperty("source", juce::String(connection.source));
    object.setProperty("destination", juce::String(connection.destination));
    object.setProperty("inherited", connection.inherited);
    if (const auto mapped = preset::routeDestinationField(connection.destination))
        object.setProperty("destinationField", juce::String(mapped->field));
    if (connection.destination.compare(0, 7, "Effect ") == 0)
    {
        const auto slot = connection.destination.substr(0, connection.destination.find(':'));
        parameter(row, doc, slot + " Type", "effectType");
        parameter(row, doc, slot + " Enabled", "effectEnabled");
    }
    return row;
}

juce::var describe(const preset::PresetDocument& doc, const Diagnostic& diagnostic)
{
    auto row = diagnostic.route ? routeDetails(doc, diagnostic.route) : juce::var(new juce::DynamicObject());
    auto& object = *row.getDynamicObject();
    object.setProperty("error", errorName(diagnostic.error));
    auto field = diagnostic.field;
    if (diagnostic.source)
    {
        object.setProperty("sourceSlot", static_cast<int>(diagnostic.source));
        field = "Source " + std::to_string(diagnostic.source) + " Type";
        if (diagnostic.error == Error::MissingAsset)
            object.setProperty("assetId", juce::String(diagnostic.assetId));
    }
    if (diagnostic.effectSlot)
    {
        object.setProperty("effectSlot", static_cast<int>(diagnostic.effectSlot));
        const auto type = "Effect " + std::to_string(diagnostic.effectSlot) + " Type";
        parameter(row, doc, type, "effectType");
        if (field.empty())
            field = type;
    }
    if (diagnostic.error == Error::UnsupportedFilterRouting)
        field = "Filter Routing Type";
    if (diagnostic.error == Error::UnsupportedEffectRouting)
        field = "Effect Routing Type";
    if (!field.empty())
    {
        object.setProperty("field", juce::String(field));
        if (!diagnostic.route)
            parameter(row, doc, field, "value");
    }
    if (diagnostic.curve != synth::ModulationCurveError::None)
        object.setProperty("curve", curveName(diagnostic.curve));
    return row;
}

void render(juce::DynamicObject& row, const synth::RuntimePreset& preset)
{
    struct Metrics
    {
        double rms = 0.0;
        double peakLeft = 0.0;
        double peakRight = 0.0;
        bool finite = true;
    };
    const auto measure = [&] (const synth::PerformanceSnapshot* performance, bool gestures)
    {
        synth::PresetProcessor processor(preset, 48000.0);
        synth::StereoBlock block;
        constexpr std::size_t release = 48000;
        constexpr std::size_t frames = 2 * release;
        // Press and Slide at half range follow the note-on at the same frame.
        const std::array<synth::MidiEvent, 3> start {{
            {synth::MidiEvent::Type::NoteOn, 0, 60, 100, 1},
            {synth::MidiEvent::Type::ChannelPressure, 0, 60, 100, 1, 0, 64},
            {synth::MidiEvent::Type::ControlChange, 0, 60, 100, 1, 74, 64}}};
        const synth::MidiEvent off {
            synth::MidiEvent::Type::NoteOff, release % block.frames, 60, 0, 1};
        Metrics result;
        double energy = 0.0;
        for (std::size_t begin = 0; begin < frames; begin += block.frames)
        {
            const auto count = std::min(block.frames, frames - begin);
            const auto* event = begin == 0 ? start.data()
                : begin <= release && release < begin + count ? &off : nullptr;
            const auto events = event == nullptr ? 0U : begin == 0 && gestures ? 3U : 1U;
            if (performance)
                processor.processBlock (block, event, events, count, *performance);
            else
                processor.processBlock (block, event, events, count);
            for (std::size_t i = 0; i < count; ++i)
            {
                const double left = block.left[i], right = block.right[i];
                result.finite = result.finite
                    && std::isfinite(left) && std::isfinite(right);
                result.peakLeft = std::max(result.peakLeft, std::abs(left));
                result.peakRight = std::max(result.peakRight, std::abs(right));
                energy += left * left + right * right;
            }
        }
        result.rms = std::sqrt(energy / (2.0 * frames));
        return result;
    };
    constexpr std::size_t frames = 2 * 48000;
    // A peak at or below one 16-bit step is inaudible, as for Big Trance Stack in preset_audit.py.
    const auto audible = [] (const Metrics& metrics)
    {
        return metrics.finite && std::max (metrics.peakLeft, metrics.peakRight) > 1.0 / 32768.0;
    };
    auto result = measure (nullptr, false);
    const char* input = "note";
    const synth::PerformanceSnapshot performance {
        0.5F, 0.5F, 0.5F, 0.5F, 0.5F};
    // Crickets FX is silent for a plain note in Studio Player too. Press and Slide raise its levels.
    if (result.finite && ! audible (result))
    {
        const auto gestured = measure (nullptr, true);
        if (audible (gestured))
        {
            result = gestured;
            input = "Press and Slide";
        }
    }
    if (result.finite && ! audible (result))
    {
        const auto controlled = measure (&performance, false);
        if (audible (controlled))
        {
            result = controlled;
            input = "performance controls";
        }
    }
    row.setProperty("renderInput", input);
    row.setProperty("renderFrames", static_cast<int>(frames));
    row.setProperty("renderFinite", result.finite);
    if (result.finite)
    {
        row.setProperty("renderRms", result.rms);
        row.setProperty("peakLeft", result.peakLeft);
        row.setProperty("peakRight", result.peakRight);
    }
}

void audit(juce::var& row, const ui::PresetRowModel& entry,
           const synth::LocalAssetResolver& assets,
           const std::filesystem::path& factory)
{
    auto& object = *row.getDynamicObject();
    auto fileBytes = test::readFile(std::filesystem::u8path(entry.id));
    if (!fileBytes)
    {
        object.setProperty("error", "read");
        return;
    }
    const auto digest = win::sha256Bytes(*fileBytes);
    object.setProperty("sha256", juce::String(digest.sha256));
    std::string failure;
    std::size_t offset = 0;
    const auto document = test::sessionDocument(*fileBytes, &failure, &offset);
    if (!failure.empty())
    {
        object.setProperty("error", juce::String(failure));
        object.setProperty("offset", static_cast<juce::int64>(offset));
        for (const auto& param : document->parameters())
            if (param.tagSpan.start <= offset && offset < param.tagSpan.end)
            {
                object.setProperty("field", juce::String(param.id));
                break;
            }
        for (std::size_t i = 0; i < document->connections().size(); ++i)
        {
            const auto span = document->connections()[i].span;
            if (span.start <= offset && offset < span.end)
            {
                auto first = routeDetails(*document, i + 1);
                first.getDynamicObject()->setProperty("error", juce::String(failure));
                object.setProperty("first", first);
                break;
            }
        }
        return;
    }
    // A save can restore a removed file. Inspect the clean session without writing to the library.
    editor::PresetSession session(factory);
    const auto opened = session.open(std::filesystem::u8path(entry.id));
    const auto& saved = session.originalBytes() ? session.originalBytes() : session.savedBytes();
    const bool exact = opened.ok && !session.unsaved() && saved && *saved == *fileBytes
        && *session.document()->bytes() == *document->bytes()
        && digest.status.ok && session.savedDigest() == digest.sha256;
    object.setProperty("uneditedSaveExact", exact);
    if (!exact)
    {
        object.setProperty("error", "save:byte-change");
        return;
    }
    const auto compiled = synth::compileRuntimePreset(*document, assets);
    if (!compiled.preset)
        object.setProperty("first", describe(*document, compiled.diagnostics.at(0)));
    else
    {
        object.setProperty("compiled", true);
        render(object, *compiled.preset);
        if (entry.name == "Big Trance Stack")
        {
            const auto reopened = test::sessionDocument(*document->bytes(), &failure);
            object.setProperty("saveBytesIdentical", failure.empty() && reopened
                && *reopened->bytes() == *document->bytes());
        }
    }

    // A reported route can differ from the first failure, or compile after a fix.
    for (const auto& [name, source, destination] : {
             std::array{"Trombone Ensemble Brass", "Note On Randomise 1:0", "Source 3:2"},
             std::array{"Triple Suns", "Note On Randomise 4:0", "Source 1:2"},
             std::array{"Trigger Happy", "Macro:4", "Effect 7:3"}})
    {
        if (entry.name != name)
            continue;
        const auto& connections = document->connections();
        const auto match = std::find_if(connections.begin(), connections.end(), [&](const auto& c) {
            return c.source == source && c.destination == destination;
        });
        if (match == connections.end())
            continue;
        const auto route = static_cast<std::size_t>(match - connections.begin()) + 1;
        const auto& diagnostics = compiled.diagnostics;
        const auto issue = std::find_if(diagnostics.begin(), diagnostics.end(),
            [route](const auto& d) { return d.route == route; });
        object.setProperty("anchor", issue == diagnostics.end()
            ? routeDetails(*document, route) : describe(*document, *issue));
    }
}
} // namespace

TEST_CASE("audit local factory and Soundpack presets")
{
    const auto documents = win::knownFolder(win::KnownFolder::PublicDocuments);
    REQUIRE(documents.status.ok);
    const auto root = documents.path / "ROLI";
    const auto factory = root / "Equator2" / "Factory Library";
    auto scan = editor::scanLibrary(factory, root / "Soundpacks");
    for (const auto& folder : scan.status.roots)
    {
        INFO(folder.path);
        REQUIRE_MESSAGE(folder.state == ui::LibraryRootState::Ready, folder.error);
        REQUIRE(folder.error.empty());
    }
    REQUIRE_FALSE(scan.rows.empty());
    const auto renderName = juce::SystemStats::getEnvironmentVariable(
        "SOLSTICE_PRESET_AUDIT_RENDER_NAME", {});
    auto catalog = std::make_shared<synth::LocalAssetCatalog>();
    const auto filter = juce::SystemStats::getEnvironmentVariable(
        "SOLSTICE_PRESET_AUDIT_FILTER", {}).toStdString();
    const auto jobs = juce::SystemStats::getEnvironmentVariable(
        "SOLSTICE_PRESET_AUDIT_JOBS", "1").getIntValue();
    const auto job = juce::SystemStats::getEnvironmentVariable(
        "SOLSTICE_PRESET_AUDIT_JOB", "0").getIntValue();
    REQUIRE(jobs > 0);
    REQUIRE(job >= 0);
    REQUIRE(job < jobs);
    std::sort(scan.rows.begin(), scan.rows.end(), [](const auto& a, const auto& b) {
        return a.id < b.id;
    });
    std::ofstream out("presets.jsonl", std::ios::binary);
    REQUIRE(out.good());
    std::size_t selected = 0;
    for (std::size_t i = job; i < scan.rows.size(); i += jobs)
    {
        const auto& entry = scan.rows[i];
        if (!filter.empty() && entry.id.find(filter) == std::string::npos)
            continue;
        if (renderName.isNotEmpty() && entry.name != renderName.toStdString())
            continue;
        ++selected;
        INFO(entry.id);
        juce::var row(new juce::DynamicObject());
        auto& object = *row.getDynamicObject();
        object.setProperty("path", juce::String(entry.id));
        object.setProperty("name", juce::String(entry.name));
        object.setProperty("format", juce::String(entry.version));
        object.setProperty("library", entry.location == ui::PresetLocation::User ? "Soundpacks"
            : entry.collection == "Preset Templates" ? "Templates" : "Factory");
        if (!entry.error.empty() && entry.version.empty() && entry.error != "The file is not an Equator2 preset.")
            object.setProperty("error", "library:" + juce::String(entry.error));
        else
            audit(row, entry, synth::LocalAssetResolver(catalog), factory);
        out << juce::JSON::toString(row, true).toStdString() << '\n';
    }
    out.close();
    REQUIRE(out.good());
    REQUIRE(selected > 0);
}
