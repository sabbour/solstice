#include "HostService.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
namespace app = solstice::app;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "host-service-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};
} // namespace

TEST_CASE("plugin path prefers the setting before the setup target")
{
    const std::filesystem::path target =
        "C:\\Program Files\\Common Files\\VST3\\"
        "ROLI Studio Player.vst3\\Contents\\x86_64-win\\"
        "ROLI Studio Player.vst3";

    CHECK(app::resolvePluginPath("D:\\Custom.vst3", target)
          == std::filesystem::path("D:\\Custom.vst3"));
    CHECK(app::resolvePluginPath("", target)
          == std::filesystem::path(
              "C:\\Program Files\\Common Files\\VST3\\"
              "ROLI Studio Player.vst3"));
}

TEST_CASE("plugin selection maps the inner binary to its bundle")
{
    const std::filesystem::path bundle =
        "C:\\Program Files\\Common Files\\VST3\\ROLI Studio Player.vst3";
    const auto binary =
        bundle / "Contents" / "x86_64-win" / "ROLI Studio Player.vst3";

    CHECK(app::pluginBundleFromSelection(bundle) == bundle);
    CHECK(app::pluginBundleFromSelection(binary) == bundle);
}

TEST_CASE("wrong bundle hash reports an error")
{
    TestDirectory directory;
    const auto bundle = directory.path() / "Test Plugin.vst3";
    std::filesystem::create_directories(
        bundle / "Contents" / "x86_64-win");
    std::ofstream(app::bundleBinary(bundle),
                  std::ios::binary).write("not patched", 11);

    CHECK(app::checkPatchedBundle(bundle)
          == "This VST3 is not the patched ROLI Studio Player.");
}

TEST_CASE("failed load keeps the plugin path setting")
{
    CHECK(app::pluginPathSetting(
              "C:\\Old.vst3", "D:\\New.vst3", false)
          == "C:\\Old.vst3");
    CHECK(app::pluginPathSetting(
              "C:\\Old.vst3", "D:\\New.vst3", true)
          == "D:\\New.vst3");
}

TEST_CASE("old hash and timer revisions have no effect")
{
    app::RevisionGuard revisions;
    const auto oldHashRevision = revisions.advance();
    const auto newRevision = revisions.advance();

    CHECK_FALSE(revisions.accepts(oldHashRevision));
    CHECK(revisions.accepts(newRevision));

    const auto oldTimerRevision = revisions.advance();
    static_cast<void>(revisions.advance());
    CHECK_FALSE(revisions.accepts(oldTimerRevision));
}
