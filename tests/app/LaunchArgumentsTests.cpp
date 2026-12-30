#include "LaunchArguments.h"

#include <doctest/doctest.h>

#include <filesystem>

namespace app = solstice::app;

TEST_CASE("The launch arguments give the preset path that Explorer sends")
{
    const auto launch = app::parseLaunchArguments(
        "\"C:\\Users\\Ana\\My Presets\\Warm Pad.equatorpreset\"");
    CHECK_FALSE(launch.utility);
    REQUIRE(launch.preset);
    CHECK(*launch.preset == std::filesystem::path(L"C:\\Users\\Ana\\My Presets\\Warm Pad.equatorpreset"));

    const auto relative = app::parseLaunchArguments("Glass.equatorpreset");
    REQUIRE(relative.preset);
    CHECK(relative.preset->is_absolute());
    CHECK(relative.preset->filename() == "Glass.equatorpreset");
}

TEST_CASE("The version and stamp runs and an empty command line open no preset")
{
    for (const auto* line : { "--version-file \"C:\\out\\v.txt\"", "--build-stamp-file C:\\out\\s.json",
                             R"("--version-file" "C:\My Files\v.txt")", R"("--build-stamp-file" "C:\My Files\s.json")" })
    {
        const auto launch = app::parseLaunchArguments(line);
        CHECK(launch.utility);
        CHECK_FALSE(launch.preset);
    }
    CHECK_FALSE(app::parseLaunchArguments("").preset);
    CHECK_FALSE(app::parseLaunchArguments("  \"\"  ").preset);
    CHECK_FALSE(app::parseLaunchArguments("--unknown-option").preset);
}

TEST_CASE("Headless PRISM accepts quoted switches and actions without a desktop preset")
{
    for (const auto* prefix : { R"("--prism")", R"("--prism-headless")", R"("--headless")",
                                R"("--headless" "--prism")" }) {
        CAPTURE(prefix);
        const auto launch = app::parseLaunchArguments(std::string(prefix)
            + R"( "match" "--input" "C:\Music Clips\tone.wav" "--clip" "10:48010" "--offline")");
        CHECK(launch.utility);
        CHECK_FALSE(launch.preset);
        REQUIRE(launch.prism);
        CHECK(launch.prism->error.empty());
        CHECK(launch.prism->action == "match");
        CHECK(launch.prism->input == std::filesystem::path(L"C:\\Music Clips\\tone.wav"));
        CHECK(launch.prism->offline);
    }
}

TEST_CASE("Headless PRISM keeps invalid quoted commands out of the editor")
{
    for (const auto* line : { R"("--prism" "match")", R"("--prism-headless" "separate" "--input")",
                             R"("--headless" "unknown")", R"("--prism" --prism-headless help)" }) {
        CAPTURE(line);
        const auto launch = app::parseLaunchArguments(line);
        CHECK(launch.utility);
        CHECK_FALSE(launch.preset);
        REQUIRE(launch.prism);
        CHECK_FALSE(launch.prism->error.empty());
    }
}

TEST_CASE("Headless PRISM parses quoted paths and frame ranges without a desktop preset")
{
    const auto launch = app::parseLaunchArguments(
        "--headless --prism match --input \"C:\\Music Clips\\tone.wav\" --clip 10:48010 "
        "--separator deformer --stem keys --preset \"C:\\My Presets\\start.equatorpreset\" "
        "--factory-root \"C:\\Factory Library\" --cache-root \"C:\\Deep Cache\" "
        "--output C:\\out.json --candidate C:\\new.equatorpreset --pin \"Filter 1 Cutoff\" "
        "--pin \"Amp Envelope Release\" --offline");
    CHECK(launch.utility);
    CHECK_FALSE(launch.preset);
    REQUIRE(launch.prism);
    const auto& command = *launch.prism;
    CHECK(command.error.empty());
    CHECK(command.action == "match");
    CHECK(command.input == std::filesystem::path(L"C:\\Music Clips\\tone.wav"));
    CHECK(command.start == 10);
    CHECK(command.end == 48010);
    CHECK(command.separator == "deformer");
    CHECK(command.stem == "keys");
    CHECK(command.preset == std::filesystem::path(L"C:\\My Presets\\start.equatorpreset"));
    CHECK(command.factoryRoot == std::filesystem::path(L"C:\\Factory Library"));
    CHECK(command.cacheRoot == std::filesystem::path(L"C:\\Deep Cache"));
    CHECK(command.output == std::filesystem::path(L"C:\\out.json"));
    CHECK(command.candidate == std::filesystem::path(L"C:\\new.equatorpreset"));
    REQUIRE(command.pins.size() == 2);
    CHECK(command.pins[0] == "Filter 1 Cutoff");
    CHECK(command.pins[1] == "Amp Envelope Release");
    CHECK(command.offline);
}

TEST_CASE("Headless PRISM reports invalid arguments and allows cached source and help")
{
    const auto cached = app::parseLaunchArguments("--prism --source-id ABC --clip 0:1");
    REQUIRE(cached.prism);
    CHECK(cached.prism->error.empty());
    CHECK(cached.prism->action == "separate");
    CHECK(cached.prism->sourceId == "ABC");
    CHECK(app::parseLaunchArguments("--prism help").prism->help);
    CHECK(app::parseLaunchArguments("--prism --help").prism->help);
    for (const auto* line : {
             "--prism separate --input x.wav --clip 4:4",
             "--prism separate --input x.wav --clip 0:18446744073709551616",
             "--prism separate --input x.wav --clip 0:1 --clip 1:2",
             "--prism separate --input x.wav --clip 0:1 --stem keys",
             "--prism separate --input x.wav --clip 0:1 --unknown",
             "--prism separate --input x.wav --clip 0:1 --output",
             "--prism separate --input x.wav --clip 0:1 --separator bad",
             "--prism separate --input x.wav --source-id A --clip 0:1",
             "--prism separate --input x.wav" }) {
        const auto parsed = app::parseLaunchArguments(line);
        REQUIRE(parsed.prism);
        CHECK_FALSE(parsed.prism->error.empty());
    }
}

TEST_CASE("Headless PRISM selects Factory or From scratch explicitly")
{
    const auto factory = app::parseLaunchArguments("--prism match --input x.wav --clip 0:1");
    REQUIRE(factory.prism);
    CHECK(factory.prism->mode == "factory");
    const auto scratch = app::parseLaunchArguments(
        "--prism match --input x.wav --clip 0:1 --mode from-scratch --scratch-model \"C:\\Local Model\" --offline");
    REQUIRE(scratch.prism);
    CHECK(scratch.prism->error.empty());
    CHECK(scratch.prism->mode == "scratch");
    CHECK(scratch.prism->scratchModel == std::filesystem::path(L"C:\\Local Model"));
    CHECK(scratch.prism->offline);
    CHECK_FALSE(app::parseLaunchArguments("--prism match --input x.wav --clip 0:1 --mode bad").prism->error.empty());
    CHECK_FALSE(app::parseLaunchArguments("--prism separate --input x.wav --clip 0:1 --mode scratch").prism->error.empty());
}

TEST_CASE("Headless PRISM validates an optional match deadline in whole seconds")
{
    const auto base = std::string("--prism match --input x.wav --clip 0:1");
    const auto ordinary = app::parseLaunchArguments(base);
    REQUIRE(ordinary.prism);
    CHECK(ordinary.prism->error.empty());
    CHECK(ordinary.prism->matchDeadlineSeconds == 0);
    const auto deadline = app::parseLaunchArguments(base + " --match-deadline-seconds 12");
    REQUIRE(deadline.prism);
    CHECK(deadline.prism->error.empty());
    CHECK(deadline.prism->matchDeadlineSeconds == 12);
    for (const auto* value : { "0", "-1", "+1", "1.5", "abc", "18446744073709551616" }) {
        const auto invalid = app::parseLaunchArguments(base + " --match-deadline-seconds " + value);
        REQUIRE(invalid.prism);
        CHECK_FALSE(invalid.prism->error.empty());
    }
    CHECK_FALSE(app::parseLaunchArguments(base + " --match-deadline-seconds").prism->error.empty());
    CHECK_FALSE(app::parseLaunchArguments(base + " --match-deadline-seconds 1 --match-deadline-seconds 2")
        .prism->error.empty());
    CHECK_FALSE(app::parseLaunchArguments("--prism separate --input x.wav --clip 0:1 --match-deadline-seconds 1")
        .prism->error.empty());
}
