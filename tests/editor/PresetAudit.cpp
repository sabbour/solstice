#include "../host/LocalPreset.h"
#include "LocalAssetResolver.h"
#include "PresetLibrary.h"
#include "PresetSession.h"
#include "RuntimePreset.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_core/juce_core.h>

#include <algorithm>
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

struct RenderAudit
{
    double rms = 0.0;
    bool finite = true;
};

RenderAudit render(const synth::RuntimePreset& preset)
{
    synth::PresetProcessor processor(preset, 48000.0);
    synth::StereoBlock block;
    RenderAudit audit;
    constexpr std::size_t blocks = 94;
    double energy = 0.0;
    for (std::size_t index = 0; index < blocks; ++index)
    {
        const synth::MidiEvent event {
            index == 47 ? synth::MidiEvent::Type::NoteOff
                        : synth::MidiEvent::Type::NoteOn,
            0, 60, index == 47 ? 0 : 100, 2};
        processor.processBlock(
            block, index == 0 || index == 47 ? &event : nullptr,
            index == 0 || index == 47 ? 1U : 0U);
        for (const auto sample : block.left)
        {
            audit.finite = audit.finite && std::isfinite(sample);
            energy += static_cast<double>(sample) * sample;
        }
        for (const auto sample : block.right)
        {
            audit.finite = audit.finite && std::isfinite(sample);
            energy += static_cast<double>(sample) * sample;
        }
    }
    audit.rms = std::sqrt(
        energy / static_cast<double>(2 * synth::StereoBlock::frames * blocks));
    return audit;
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
    const auto original = *fileBytes;
    std::string failure;
    const auto document = test::sessionDocument(std::move(*fileBytes), &failure);
    if (!failure.empty())
    {
        object.setProperty("error", juce::String(failure));
        return;
    }
    if (entry.version == "2.0.11")
    {
        const auto exact = *document->bytes() == original;
        object.setProperty("uneditedSaveExact", exact);
        if (!exact)
        {
            object.setProperty("error", "save:byte-change");
            return;
        }
    }
    else if (failure.empty())
    {
        editor::PresetSession session(factory);
        const auto opened = session.open(std::filesystem::u8path(entry.id));
        const bool exactSource = opened.ok && session.originalBytes()
            && *session.originalBytes() == original;
        const bool saved = exactSource && session.save().ok;
        const auto after = test::readFile(std::filesystem::u8path(entry.id));
        const bool exact = saved && after && *after == original;
        object.setProperty("uneditedSaveExact", exact);
        if (!exact)
        {
            object.setProperty("error", "save:byte-change");
            return;
        }
    }
    const auto compiled = synth::compileRuntimePreset(*document, assets);
    if (!compiled.preset)
        object.setProperty("first", describe(*document, compiled.diagnostics.at(0)));
    else if (entry.name == "Hybrid Bass")
    {
        const auto unchanged = *document->bytes();
        synth::PresetProcessor processor(*compiled.preset, 48000.0);
        synth::StereoBlock output;
        const synth::MidiEvent on {synth::MidiEvent::Type::NoteOn, 0, 60, 127};
        const synth::MidiEvent off {synth::MidiEvent::Type::NoteOff, 0, 60, 0};
        double peak = 0.0;
        bool finite = true;
        for (std::size_t block = 0; block < 128; ++block)
        {
            if (block == 0)
                processor.processBlock(output, &on, 1);
            else if (block == 48)
                processor.processBlock(output, &off, 1);
            else
                processor.processBlock(output);
            for (std::size_t frame = 0; frame < synth::StereoBlock::frames; ++frame)
            {
                finite = finite && std::isfinite(output.left[frame])
                    && std::isfinite(output.right[frame]);
                peak = std::max({peak,
                    static_cast<double>(std::abs(output.left[frame])),
                    static_cast<double>(std::abs(output.right[frame]))});
            }
        }
        REQUIRE(finite);
        REQUIRE(peak > 1.0 / 32768.0);
        REQUIRE(*document->bytes() == unchanged);
        object.setProperty("renderPeak", peak);
        object.setProperty("renderBlocks", 128);
        object.setProperty("renderFinite", finite);
        object.setProperty("renderAudible", peak > 1.0 / 32768.0);
        object.setProperty("saveBytesUnchanged", true);
    }
    else if (entry.name == "Big Trance Stack")
    {
        synth::PresetProcessor processor(*compiled.preset, 48000.0);
        const synth::MidiEvent noteOn {
            synth::MidiEvent::Type::NoteOn, 0, 60, 110, 1};
        const synth::MidiEvent noteOff {
            synth::MidiEvent::Type::NoteOff, 0, 60, 0, 1};
        constexpr std::size_t blocks = 160;
        double peakLeft = 0.0, peakRight = 0.0;
        bool finite = true;
        for (std::size_t block = 0; block < blocks; ++block)
        {
            synth::StereoBlock output;
            const synth::MidiEvent* event = block == 0 ? &noteOn
                : block == 128 ? &noteOff : nullptr;
            processor.processBlock (output, event, event == nullptr ? 0 : 1);
            for (const auto sample : output.left)
            {
                finite = finite && std::isfinite (sample);
                peakLeft = std::max (peakLeft, std::abs (static_cast<double> (sample)));
            }
            for (const auto sample : output.right)
            {
                finite = finite && std::isfinite (sample);
                peakRight = std::max (peakRight, std::abs (static_cast<double> (sample)));
            }
        }
        const auto nativeRender = juce::var(new juce::DynamicObject());
        nativeRender.getDynamicObject()->setProperty(
            "frames", static_cast<int>(blocks * synth::StereoBlock::frames));
        nativeRender.getDynamicObject()->setProperty("finite", finite);
        nativeRender.getDynamicObject()->setProperty("peakLeft", peakLeft);
        nativeRender.getDynamicObject()->setProperty("peakRight", peakRight);
        object.setProperty("nativeRender", nativeRender);

        std::string reopenedFailure;
        const auto reopened = test::sessionDocument(
            *document->bytes(), &reopenedFailure);
        const auto identical = reopenedFailure.empty() && reopened
            && *reopened->bytes() == *document->bytes();
        object.setProperty("saveBytesIdentical", identical);
        if (!finite)
            object.setProperty("error", "native-render:nonfinite");
        else if (peakLeft <= 1.0 / 32768.0 || peakRight <= 1.0 / 32768.0)
            object.setProperty("error", "native-render:inaudible");
        else if (!identical)
            object.setProperty("error", "save:bytes-changed");
    }
    else
    {
        const auto audio = render(*compiled.preset);
        object.setProperty("renderFinite", audio.finite);
        object.setProperty("renderRms", audio.rms);
        if (!audio.finite)
            object.setProperty("error", "render:non-finite");
        else if (audio.rms <= 1.0e-4)
            object.setProperty("error", "render:inaudible");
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
    const auto scan = editor::scanLibrary(factory, root / "Soundpacks");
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
    std::ofstream out("presets.jsonl", std::ios::binary);
    REQUIRE(out.good());
    std::size_t selected = 0;
    for (const auto& entry : scan.rows)
    {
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
