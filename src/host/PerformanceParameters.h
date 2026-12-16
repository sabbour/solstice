#pragma once

#include "HostMidi.h"
#include "HostSession.h"

#include <array>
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
 * Finds the six performance slots by exact public name and native ID.
 * The function borrows the parameter list and owns the result.
 * The message thread calls it. A missing identity returns an error.
 */
[[nodiscard]] PerformanceParameters findPerformanceParameters (
    const ParameterResult& parameters);
/**
 * The five MPE settings of ROLI Studio Player as live parameters: "MPE
 * Enabled", "MPE Zone Type", "MPE Number of Channels", "MIDI First Channel",
 * and "MIDI Last Channel". The plugin state keeps the same settings. The
 * result owns each value. Any thread can read it. Found is false when a name
 * is missing.
 */
struct MpeParameters
{
    PerformanceParameter enabled;
    PerformanceParameter zoneType;
    PerformanceParameter channels;
    PerformanceParameter firstChannel;
    PerformanceParameter lastChannel;
    bool found = false;
};

/**
 * Finds the MPE settings by exact parameter name. The function borrows the
 * parameter list. Any thread can call it. A missing name gives found false.
 */
[[nodiscard]] MpeParameters findMpeParameters (const ParameterResult& parameters);

/**
 * The normalized parameter values of one layout, in MpeParameters order. The
 * plugin maps "MPE Number of Channels" 0 to 1 onto 1 to 15 channels and each
 * MIDI channel parameter 0 to 1 onto channels 1 to 16. With MPE off, the
 * channel range is 1 to 16, so each input channel plays. Any thread can call
 * it. It cannot fail.
 */
[[nodiscard]] std::array<float, 5> mpeParameterValues (const MpeLayout& layout);
} // namespace solstice::host
