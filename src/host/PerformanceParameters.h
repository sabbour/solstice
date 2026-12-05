#pragma once

#include "HostSession.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace solstice::host
{
/**
 * One copied parameter index and native ID.
 * The value owns no host resource. Any thread can copy it.
 * It cannot fail after discovery.
 */
struct PerformanceParameter
{
    std::size_t index = 0;
    std::int64_t id = 0;
};

/**
 * Performance parameter slots. The result owns each value.
 * Any thread can read it. Discovery errors return in error.
 */
struct PerformanceParameters
{
    PerformanceParameter macro1;
    PerformanceParameter macro2;
    PerformanceParameter macro3;
    PerformanceParameter x;
    PerformanceParameter y;
    PerformanceParameter level;
    std::string error;

    // Any thread. This function returns true when error is empty.
    [[nodiscard]] bool ok() const { return error.empty(); }
};

/**
 * Finds the six performance slots by exact parameter name.
 * The function borrows the parameter list and owns the result.
 * The message thread calls it. A missing name returns an error.
 */
[[nodiscard]] PerformanceParameters findPerformanceParameters (
    const ParameterResult& parameters);
} // namespace solstice::host
