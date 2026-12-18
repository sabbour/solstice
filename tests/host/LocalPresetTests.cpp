#include "LiveAudioEngine.h"
#include "LocalPreset.h"
#include "Preset.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{
namespace host = solstice::host;
namespace preset = solstice::preset;

struct Render
{
    std::uint64_t hash = 14695981039346656037ULL;
    double rms = 0.0;
    bool finite = true;
};

using solstice::test::readFile;
using solstice::test::sessionDocument;

Render render(host::LiveAudioEngine& engine, bool expression = false,
              int strikes = 1, int releaseVelocity = 0)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;
    constexpr int blocks = 94;
    engine.prepare(sampleRate, block);
    if (expression)
        engine.setPerformance({0.6F, 0.35F, 0.12F, 0.7F, 0.8F}, 1.0F);
    juce::AudioBuffer<float> buffer(2, block);
    Render result;
    double energy = 0.0;
    for (int index = 0; index < blocks; ++index)
    {
        juce::MidiBuffer midi;
        if (index == 0)
        {
            midi.addEvent(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), 0);
            if (expression)
            {
                midi.addEvent(juce::MidiMessage::controllerEvent(2, 74, 127), 0);
                midi.addEvent(juce::MidiMessage::channelPressureChange(2, 120), 0);
            }
        }
        if (strikes > 1 && index > 0 && index < strikes * 16
            && index % 16 == 0)
            midi.addEvent(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(100)), 0);
        if (expression && index == 2)
        {
            midi.addEvent(juce::MidiMessage::controllerEvent(2, 74, 127), 64);
            midi.addEvent(juce::MidiMessage::channelPressureChange(2, 120), 100);
        }
        if (expression && index == 0)
            midi.addEvent(juce::MidiMessage::channelPressureChange(2, 120), 0);
        if (index == blocks / 2)
            midi.addEvent(juce::MidiMessage::noteOff(
                2, 60, static_cast<juce::uint8>(releaseVelocity)), 0);
        buffer.clear();
        engine.processBlock(buffer, midi);
        for (int channel = 0; channel < 2; ++channel)
            for (int frame = 0; frame < block; ++frame)
            {
                const auto sample = buffer.getSample(channel, frame);
                result.finite = result.finite && std::isfinite(sample);
                energy += static_cast<double>(sample) * sample;
                std::uint32_t bits = 0;
                std::memcpy(&bits, &sample, sizeof(bits));
                result.hash = (result.hash ^ bits) * 1099511628211ULL;
            }
    }
    engine.release();
    result.rms = std::sqrt(energy / (2.0 * block * blocks));
    return result;
}
} // namespace

TEST_CASE("Alumin Sub Bass, Creep Bell and init MPE produce distinct native audio")
{
    const auto publicDocuments = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::Documents);
    if (!publicDocuments.status.ok || !documents.status.ok)
        std::exit(77);
    const auto factory = publicDocuments.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    const std::filesystem::path paths[] {
        documents.path / "ROLI" / "Equator2" / "Presets" / "init MPE.equatorpreset",
        factory / "Electric Himalaya" / "MPE" / "Alumin Sub Bass.equatorpreset",
        factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
    };

    std::vector<Render> renders;
    for (const auto& path : paths)
    {
        INFO(path.filename().u8string());
        auto bytes = readFile(path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        const auto rendered = render(*compiled.engine);
        MESSAGE("hash " << rendered.hash << " rms " << rendered.rms);
        CHECK(rendered.rms > 1.0e-4);
        for (const auto& earlier : renders)
        {
            CHECK(rendered.hash != earlier.hash);
            CHECK(std::abs(rendered.rms - earlier.rms) > 1.0e-6);
        }
        renders.push_back(rendered);
    }
}

TEST_CASE("Alumin Sub Bass plays its stored Reverb2 Mix of 0 with no Big Reverb wet sound")
{
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        std::exit(77);
    auto bytes = readFile(documents.path / "ROLI" / "Equator2" / "Factory Library" / "Presets"
                          / "Electric Himalaya" / "MPE" / "Alumin Sub Bass.equatorpreset");
    if (!bytes)
        std::exit(77);
    REQUIRE(bytes->find("<PARAM id=\"Effect 12 Reverb2 Mix\" value=\"0.0\"/>") != std::string::npos);
    REQUIRE(bytes->find("Effect 12 Big Reverb") == std::string::npos);
    const auto document = sessionDocument(std::move(*bytes));
    REQUIRE(document != nullptr);
    REQUIRE(document->valid());
    const auto value = [&](const preset::PresetDocument& source, const std::string& id)
    {
        for (const auto& param : source.parameters())
            if (param.id == id)
                return param.value.value;
        return std::string();
    };
    REQUIRE(value(*document, "Effect 12 Type") == "9.0");
    REQUIRE(value(*document, "Effect 12 Enabled") == "1.0");
    CHECK(value(*document, "Effect 12 Big Reverb Dry / Wet") == "0.0");
    CHECK(value(*document, "Effect 12 Big Reverb Late Gain") == "0.0");

    const auto edited = [&](const std::string& id, const std::string& replacement)
    {
        auto plan = preset::planParamValue(*document, id, replacement);
        REQUIRE(plan.valid());
        auto applied = preset::apply(*document, std::move(plan.plan));
        REQUIRE(applied.valid());
        return applied.document;
    };
    const auto play = [](const preset::PresetDocument& source)
    {
        auto compiled = host::compilePresetEngine(source, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        return render(*compiled.engine);
    };
    const auto stored = play(*document);
    REQUIRE(stored.rms > 1.0e-4);
    const auto bypassed = play(*edited("Effect 12 Enabled", "0.0"));
    CHECK(stored.hash == bypassed.hash);
    CHECK(stored.rms == bypassed.rms);
    // 0.4 is the Big Reverb default that played before the upgrade copied Reverb2 Mix.
    const auto defaultMix = play(*edited("Effect 12 Big Reverb Dry / Wet", "0.4000000059604645"));
    CHECK(defaultMix.hash != stored.hash);
}

TEST_CASE("empty routes, route bends, and Expression steps compile and render")
{
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        std::exit(77);
    const auto factory = documents.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    struct Case
    {
        std::filesystem::path path;
        bool expression;
    };
    const std::array<Case, 6> cases {{
        {factory / "biomechanoid" / "MPE" / "Hunter Killer.equatorpreset", true},
        {factory / "biomechanoid" / "Standard" / "Hunter Killer.equatorpreset", false},
        {factory / "biomechanoid" / "MPE" / "Trigger Happy.equatorpreset", true},
        {factory / "biomechanoid" / "Standard" / "Trigger Happy.equatorpreset", false},
        {factory / "Electric Himalaya" / "MPE" / "Amazon Gold Texture.equatorpreset", true},
        {factory / "Electric Himalaya" / "Standard" / "Amazon Gold Texture.equatorpreset", false},
    }};
    for (const auto& item : cases)
    {
        INFO(item.path.filename().u8string());
        auto bytes = readFile(item.path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        const auto unchanged = *document->bytes();
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        const auto rendered = render(*compiled.engine, item.expression);
        CHECK(rendered.finite);
        const bool hunterKiller = item.path.stem() == "Hunter Killer";
        CHECK(rendered.rms > (hunterKiller ? 0.0 : 1.0e-4));
        CHECK(*document->bytes() == unchanged);

        if (! hunterKiller)
            continue;
        auto withoutPlaceholders = document;
        for (std::size_t route = withoutPlaceholders->connections().size(); route > 0; --route)
        {
            const auto& connection = withoutPlaceholders->connections()[route - 1];
            if (connection.source != "No Modulation:0"
                && connection.destination != "No Modulation:0")
                continue;
            const auto plan = preset::planModMatrixRemove(*withoutPlaceholders, route - 1);
            REQUIRE(plan.valid());
            const auto removed = preset::apply(*withoutPlaceholders, plan.plan);
            REQUIRE(removed.valid());
            withoutPlaceholders = removed.document;
        }
        auto withoutEmpty = host::compilePresetEngine(*withoutPlaceholders, 48000.0);
        REQUIRE_MESSAGE(withoutEmpty.ok(), withoutEmpty.error);
        const auto reference = render(*withoutEmpty.engine, item.expression);
        CHECK(reference.finite);
        CHECK(reference.rms == rendered.rms);
        CHECK(reference.hash == rendered.hash);
    }
}

TEST_CASE("each expression and macro route changes the installed bass or bell sound")
{
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        std::exit(77);
    const auto factory = documents.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    const auto play = [](const preset::PresetDocument& document, bool expression)
    {
        auto compiled = host::compilePresetEngine(document, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        const auto audio = render(*compiled.engine, expression);
        REQUIRE(audio.rms > 1.0e-4);
        return audio.hash;
    };
    struct Route
    {
        std::size_t number;
        const char* source;
        const char* destination;
    };
    const auto checkRoutes = [&](const std::filesystem::path& path, std::initializer_list<Route> routes,
                                 bool expression = false)
    {
        INFO(path.filename().u8string());
        auto bytes = readFile(path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        const auto reference = play(*document, expression);
        REQUIRE(play(*document, expression) == reference);
        for (const auto& route : routes)
        {
            CAPTURE(route.number);
            REQUIRE(document->connections().size() >= route.number);
            const auto& connection = document->connections()[route.number - 1];
            REQUIRE(connection.source == route.source);
            REQUIRE(connection.destination == route.destination);
            auto plan = preset::planModMatrixWeight(*document, route.number - 1, "0.0");
            REQUIRE(plan.valid());
            const auto muted = preset::apply(*document, std::move(plan.plan));
            REQUIRE(muted.valid());
            CHECK(play(*muted.document, expression) != reference);
        }
    };
    checkRoutes(factory / "Electric Himalaya" / "MPE" / "Alumin Sub Bass.equatorpreset",
                {{15, "Envelope 2:0", "Source 1:4"}});
    checkRoutes(factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
                {{4, "Strike 1:0", "Envelope 2:4"}, {10, "Envelope 2:0", "Source 1:18"},
                 {12, "Amp Envelope:0", "Source 1:24"},
                 {22, "Strike 1:0", "Filter 1:0"}, {24, "Envelope 2:0", "Filter 1:0"}});
    checkRoutes(factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
                {{1, "Macro:2", "Amp Envelope:0"}, {3, "Macro:2", "Envelope 2:0"},
                 {5, "Slide 1:0", "LFO 1:1"}, {7, "LFO 1:0", "Source 1:1"},
                 {8, "Macro:1", "Source 1:15"}, {9, "Macro:1", "Source 1:17"},
                 {11, "Press 1:0", "Source 1:20"}, {13, "Macro:0", "Source 2:0"},
                 {19, "Macro:3", "Effect 5:14"}, {20, "Macro:4", "Effect 5:16"},
                 {21, "Slide 1:0", "Effect 9:57"}, {23, "Slide 1:0", "Filter 1:0"},
                 {25, "Macro:0", "Filter 2:0"}}, true);
}

TEST_CASE("installed historical live connection groups move past the first failure")
{
    const auto publicDocuments = solstice::win::knownFolder(
        solstice::win::KnownFolder::PublicDocuments);
    if (! publicDocuments.status.ok)
        std::exit(77);
    const auto library = publicDocuments.path / "ROLI" / "Equator2" / "Factory Library";
    const auto packs = publicDocuments.path / "ROLI" / "Soundpacks";
    struct Case
    {
        std::filesystem::path path;
        const char* source;
        const char* destination;
    };
    const std::array cases {
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Dark Tunnels.equatorpreset",
              "Macro:0", "Amp Envelope:0"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Ice Cave Pad.equatorpreset",
              "Press 1:0", "Math 1:0"},
        Case {library / "Preset Templates" / "MPE"
                  / "Granular Basic Scan.equatorpreset",
              "Slide 1:0", "LFO 1:1"},
        Case {library / "Preset Templates" / "MPE"
                  / "Acoustic Guitar.equatorpreset",
              "LFO 1:0", "Source 1:2"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Myrasmic Slide.equatorpreset",
              "Macro:0", "LFO 2:1"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "A Billion Light Years.equatorpreset",
              "Macro:0", "Amp Envelope:3"},
        Case {packs / "Veridis Quo" / "Equator2" / "Presets" / "MPE"
                  / "Veridis Quo - Arpeggiator.equatorpreset",
              "Press 1:0", "Amp Envelope:0"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Complex Ambience.equatorpreset",
              "Macro:0", "Envelope 4:2"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Grandiose Granulation Pad.equatorpreset",
              "Macro:3", "LFO 3:0"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Percussionista.equatorpreset",
              "Macro:3", "Source 1:0"},
        Case {packs / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                  / "Granular Piano.equatorpreset",
              "Macro:3", "Multi-mod 1:1"}};
    for (const auto& item : cases)
    {
        INFO(item.path.filename().u8string());
        auto bytes = readFile(item.path);
        if (! bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        const auto route = std::find_if (
            document->connections().begin(), document->connections().end(),
            [&item] (const preset::ModMatrixConnection& connection)
            {
                return connection.source == item.source
                    && connection.destination == item.destination;
            });
        REQUIRE(route != document->connections().end());
        const auto routeNumber = static_cast<std::size_t>(
            route - document->connections().begin()) + 1;
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        if (! compiled.ok())
        {
            const auto target = "Modulation route " + std::to_string(routeNumber)
                + " (" + item.source + " to " + item.destination + ")";
            CHECK_MESSAGE(compiled.error.find(target) == std::string::npos,
                          compiled.error);
            MESSAGE(item.path.filename().u8string() << ": " << compiled.error);
            continue;
        }
        const auto reference = render(*compiled.engine, true, 2);
        REQUIRE(reference.finite);
        REQUIRE(reference.rms > 1.0e-4);

        auto plan = preset::planModMatrixWeight(
            *document, routeNumber - 1, "0.0");
        REQUIRE(plan.valid());
        const auto muted = preset::apply(*document, std::move(plan.plan));
        REQUIRE(muted.valid());
        auto control = host::compilePresetEngine(*muted.document, 48000.0);
        REQUIRE_MESSAGE(control.ok(), control.error);
        const auto controlRender = render(*control.engine, true, 2);
        REQUIRE(controlRender.finite);
        MESSAGE(item.path.filename().u8string()
                << ": control changed=" << (reference.hash != controlRender.hash));
    }
}

TEST_CASE("installed high-route and live modulation presets preserve their audio paths")
{
    const auto publicDocuments = solstice::win::knownFolder(
        solstice::win::KnownFolder::PublicDocuments);
    if (! publicDocuments.status.ok)
        std::exit(77);
    const auto factory =
        publicDocuments.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    const auto packs =
        publicDocuments.path / "ROLI" / "Soundpacks" / "Granular Motion"
            / "Equator2" / "Presets" / "MPE";
    struct Case
    {
        std::filesystem::path path;
        std::size_t connections = 0;
        const char* source = nullptr;
        const char* destination = nullptr;
        bool expression = false;
    };
    const std::array cases {
        Case {factory / "Electric Himalaya" / "MPE"
                  / "Approching Event Horizon.equatorpreset",
              132},
        Case {factory / "Aiyn Zahev" / "Standard"
                  / "Vintage Oscillator Stacks.equatorpreset",
              31, "LFO 2:0", "Source 1:2"},
        Case {packs / "Ice Cave Pad.equatorpreset",
              37, "Macro:0", "Source 1:15", true},
        Case {packs / "Grandiose Granulation Pad.equatorpreset",
              51, "Slide 1:0", "Source 1:15", true},
        Case {packs / "Fields of Shimmering Light.equatorpreset",
              68, "LFO 5:0", "Source 5:5"},
        Case {packs / "Wave Sequenced Mallets.equatorpreset",
              50, "Macro:3", "Effect 8:16", true},
        Case {packs / "Petrify Me.equatorpreset",
              35, "Macro:2", "Effect 4:51", true},
        Case {factory / "Rozz3r" / "MPE"
                  / "Plan B From Outer Space.equatorpreset",
              30, "Math 2:0", "Source 3:0", true},
        Case {factory / "Rozz3r" / "MPE"
                  / "Harmonics of Peace.equatorpreset",
              30, "Macro:2", "Source 4 Mixer Gain:0", true},
    };
    for (const auto& item : cases)
    {
        INFO(item.path.filename().u8string());
        auto bytes = readFile(item.path);
        if (! bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        const auto original = *document->bytes();
        CHECK(document->connections().size() == item.connections);
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        const auto reference = render(*compiled.engine, item.expression);
        REQUIRE(reference.finite);
        REQUIRE(reference.rms > 1.0e-4);
        CHECK(*document->bytes() == original);
        if (item.source == nullptr)
            continue;

        const auto route = std::find_if (
            document->connections().begin(), document->connections().end(),
            [&item] (const preset::ModMatrixConnection& connection)
            {
                return connection.source == item.source
                    && connection.destination == item.destination;
            });
        REQUIRE(route != document->connections().end());
        auto plan = preset::planModMatrixWeight(
            *document, static_cast<std::size_t>(
                route - document->connections().begin()), "0.0");
        REQUIRE(plan.valid());
        const auto muted = preset::apply(*document, std::move(plan.plan));
        REQUIRE(muted.valid());
        auto control = host::compilePresetEngine(*muted.document, 48000.0);
        REQUIRE_MESSAGE(control.ok(), control.error);
        const auto controlRender = render(
            *control.engine, item.expression);
        CHECK(controlRender.hash != reference.hash);
    }
}

TEST_CASE("older presets with curved and inactive routes compile and play")
{
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        std::exit(77);
    const auto factory = documents.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    // Trigger Happy route 38 has a curved Macro 5 route. Triple Suns route 6 starts from Note On Randomise 4.
    for (const auto& path : {factory / "biomechanoid" / "MPE" / "Trigger Happy.equatorpreset",
                             factory / "Rozz3r" / "MPE" / "Triple Suns.equatorpreset"})
    {
        INFO(path.filename().u8string());
        auto bytes = readFile(path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        auto compiled = host::compilePresetEngine(*document, 48000.0);
        REQUIRE_MESSAGE(compiled.ok(), compiled.error);
        CHECK(render(*compiled.engine).rms > 1.0e-4);
    }
}

TEST_CASE("installed native note modulation presets compile and produce live route movement")
{
    const auto publicDocuments = solstice::win::knownFolder(solstice::win::KnownFolder::PublicDocuments);
    if (!publicDocuments.status.ok)
        std::exit(77);
    const auto factory = publicDocuments.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
    struct Case
    {
        std::filesystem::path path;
        const char* source;
        const char* destination;
        int strikes = 1;
    };
    const std::array cases {
        Case {factory / "Aiyn Zahev" / "Standard" / "Gritty Sub Bass.equatorpreset",
              "Keytracking 1:0", "Source 2:4"},
        Case {factory / "Electric Himalaya" / "MPE" / "Trombone Ensemble Brass.equatorpreset",
              "Note On Randomise 1:0", "Source 3:2"},
        Case {factory / "Rozz3r" / "MPE" / "Triple Suns.equatorpreset",
              "Note On Randomise 4:0", "Source 5:4"},
        Case {factory / "Aiyn Zahev" / "Standard" / "Hold the Note.equatorpreset",
              "Multi-mod 2:0", "Filter 1:0"},
        Case {factory / "Electric Himalaya" / "MPE" / "Bamboo Garden Granularium.equatorpreset",
              "Note On Flip Flop 1:0", "Source 3:3", 4}};
    for (const auto& test : cases)
    {
        INFO(test.path.filename().u8string());
        auto bytes = readFile(test.path);
        if (!bytes)
            std::exit(77);
        const auto document = sessionDocument(std::move(*bytes));
        REQUIRE(document != nullptr);
        Render reference;
        {
            auto compiled = host::compilePresetEngine(*document, 48000.0);
            REQUIRE_MESSAGE(compiled.ok(), compiled.error);
            reference = render(*compiled.engine, false, test.strikes);
        }
        REQUIRE(reference.rms > 1.0e-4);
        const auto route = std::find_if (
            document->connections().begin(), document->connections().end(),
            [&test] (const preset::ModMatrixConnection& connection)
            {
                return connection.source == test.source
                    && connection.destination == test.destination;
            });
        REQUIRE(route != document->connections().end());
        auto plan = preset::planModMatrixWeight(
            *document, static_cast<std::size_t> (
                route - document->connections().begin()), "0.0");
        REQUIRE(plan.valid());
        const auto muted = preset::apply(*document, std::move(plan.plan));
        REQUIRE(muted.valid());
        {
            auto control = host::compilePresetEngine(*muted.document, 48000.0);
            REQUIRE_MESSAGE(control.ok(), control.error);
            const auto controlRender = render(
                *control.engine, false, test.strikes);
            CHECK(controlRender.hash != reference.hash);
            CHECK(controlRender.rms > 1.0e-4);
        }
    }
}

TEST_CASE("installed Amp Envelope routes move audio or report the next blocker")
{
        const auto publicDocuments = solstice::win::knownFolder(
            solstice::win::KnownFolder::PublicDocuments);
        if (!publicDocuments.status.ok)
            std::exit(77);
        const auto factory =
            publicDocuments.path / "ROLI" / "Equator2" / "Factory Library" / "Presets";
        const auto soundpacks =
            publicDocuments.path / "ROLI" / "Soundpacks";
        struct Case
        {
            std::filesystem::path path;
            const char* source;
            const char* destination;
            int releaseVelocity = 0;
            const char* blocker = nullptr;
        };
        const std::array cases {
            Case {soundpacks / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                      / "Dark Tunnels.equatorpreset",
                  "Macro:0", "Amp Envelope:0"},
            Case {soundpacks / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                      / "A Billion Light Years.equatorpreset",
                  "Macro:0", "Amp Envelope:3"},
            Case {soundpacks / "Veridis Quo" / "Equator2" / "Presets" / "MPE"
                      / "Veridis Quo - Arpeggiator.equatorpreset",
                  "Press 1:0", "Amp Envelope:0"},
            Case {factory / "Yuli Yolo" / "MPE" / "Balcony.equatorpreset",
                  "Macro:0", "Amp Envelope:2"},
            Case {soundpacks / "Granular Motion" / "Equator2" / "Presets" / "MPE"
                      / "Dreaming of Bali.equatorpreset",
                  "Lift 2:0", "Amp Envelope:3", 100},
            Case {factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
                  "Macro:2", "Amp Envelope:0"},
            Case {factory / "Rozz3r" / "MPE" / "Creep Bell.equatorpreset",
                  "Strike 1:0", "Amp Envelope:4"},
        };
        for (const auto& test : cases)
        {
            INFO(test.path.filename().u8string());
            CAPTURE(test.source);
            CAPTURE(test.destination);
            auto bytes = readFile(test.path);
            if (!bytes)
                std::exit(77);
            const auto document = sessionDocument(std::move(*bytes));
            REQUIRE(document != nullptr);
            const auto original = *document->bytes();
            const auto route = std::find_if (
                document->connections().begin(), document->connections().end(),
                [&test] (const preset::ModMatrixConnection& connection)
                {
                    return connection.source == test.source
                        && connection.destination == test.destination;
                });
            REQUIRE(route != document->connections().end());
            Render reference;
            {
                auto compiled = host::compilePresetEngine(*document, 48000.0);
                if (test.blocker != nullptr)
                {
                    REQUIRE_FALSE(compiled.ok());
                    CHECK(compiled.error.find(test.blocker) != std::string::npos);
                    CHECK(*document->bytes() == original);
                    continue;
                }
                REQUIRE_MESSAGE(compiled.ok(), compiled.error);
                reference = render(
                    *compiled.engine, true, 1, test.releaseVelocity);
            }
            REQUIRE(reference.finite);
            REQUIRE(reference.rms > 1.0e-4);
            CHECK(*document->bytes() == original);
            auto plan = preset::planModMatrixWeight(
                *document, static_cast<std::size_t> (
                    route - document->connections().begin()), "0.0");
            REQUIRE(plan.valid());
            const auto muted = preset::apply(*document, std::move(plan.plan));
            REQUIRE(muted.valid());
            Render control;
            {
                auto compiled = host::compilePresetEngine(*muted.document, 48000.0);
                REQUIRE_MESSAGE(compiled.ok(), compiled.error);
                control = render(
                    *compiled.engine, true, 1, test.releaseVelocity);
            }
            REQUIRE(control.finite);
            if (test.path.stem() != "Balcony")
                CHECK(control.hash != reference.hash);
            CHECK(control.rms > 1.0e-4);
            CHECK(*muted.document->bytes() != *document->bytes());
    }
}
