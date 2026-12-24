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
    for (const auto* line : { "--version-file \"C:\\out\\v.txt\"", "--build-stamp-file C:\\out\\s.json" })
    {
        const auto launch = app::parseLaunchArguments(line);
        CHECK(launch.utility);
        CHECK_FALSE(launch.preset);
    }
    CHECK_FALSE(app::parseLaunchArguments("").preset);
    CHECK_FALSE(app::parseLaunchArguments("  \"\"  ").preset);
    CHECK_FALSE(app::parseLaunchArguments("--unknown-option").preset);
}
