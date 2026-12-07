#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdlib>
#include <cstring>

#if defined(SOLSTICE_FACTORY_LIBRARY_TEST)
#include "Win.h"

#include <filesystem>
#endif

int main(int argc, char** argv)
{
#if defined(SOLSTICE_REAL_HOST_TEST)
    const char* enabled = std::getenv("SOLSTICE_REAL_HOST");
    if (enabled == nullptr || std::strcmp(enabled, "1") != 0)
        return 77;
#endif

#if defined(SOLSTICE_FACTORY_LIBRARY_TEST)
    const auto documents =
        solstice::win::knownFolder (
            solstice::win::KnownFolder::PublicDocuments);
    if (! documents.status.ok
        || ! std::filesystem::is_directory (
            documents.path / "ROLI" / "Equator2" / "Factory Library"))
        return 77;
#endif

    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}
