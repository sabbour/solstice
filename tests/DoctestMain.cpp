#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
#if defined(SOLSTICE_REAL_HOST_TEST)
    const char* enabled = std::getenv("SOLSTICE_REAL_HOST");
    if (enabled == nullptr || std::strcmp(enabled, "1") != 0)
        return 77;
#endif

    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}
