include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SolsticeArchitecture.cmake")

function(assert_arch expected explicit compiler system)
    solstice_select_architecture(actual "${explicit}" "${compiler}" "${system}")
    if (NOT actual STREQUAL expected)
        message(FATAL_ERROR
            "Expected ${expected}, got ${actual} for explicit=${explicit}, compiler=${compiler}, system=${system}")
    endif()
endfunction()

# Explicit preset values win over the compiler and host.
assert_arch(x64 x64 ARM64 ARM64)
assert_arch(arm64 arm64 x64 AMD64)

# Ninja regeneration of an older x64 cache runs on an ARM64 host.
assert_arch(x64 "" x64 ARM64)
assert_arch(x64 "" AMD64 ARM64)

# A native ARM64 compiler still selects ARM64 dependencies.
assert_arch(arm64 "" ARM64 AMD64)

# Older compilers can lack an architecture ID, so the host is the fallback.
assert_arch(arm64 "" "" ARM64)
assert_arch(x64 "" "" AMD64)
