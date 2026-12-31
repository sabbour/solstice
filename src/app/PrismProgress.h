#pragma once

#include <charconv>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace solstice::app {

/** The worker counts bytes in one file, including the accepted resume offset. Zero means an unknown total. */
struct PrismTransfer
{
    std::uint64_t received = 0;
    std::uint64_t total = 0;
};

/** Owned worker snapshot. A negative fraction selects a moving bar. Transfers use their byte counts instead. */
struct PrismProgressUpdate
{
    std::string stage;
    double fraction = -1.0;
    std::optional<PrismTransfer> transfer;
};

/** The job worker calls this optional receiver synchronously. It must not throw or call the UI. */
using PrismProgress = std::function<void(PrismProgressUpdate)>;

/** Parse one borrowed worker line on any thread. Ignore logs, malformed counts, and estimates. */
inline std::optional<PrismTransfer> prismTransferLine(std::string_view line)
{
    constexpr std::string_view prefix = "PRISM downloading ";
    if (line.substr(0, prefix.size()) != prefix)
        return {};
    line.remove_prefix(prefix.size());
    PrismTransfer bytes;
    const auto* end = line.data() + line.size();
    const auto count = std::from_chars(line.data(), end, bytes.received);
    if (count.ec != std::errc() || count.ptr == end || *count.ptr != ' ')
        return {};
    if (std::string_view(count.ptr + 1, static_cast<std::size_t>(end - count.ptr - 1)) != "NA") {
        const auto total = std::from_chars(count.ptr + 1, end, bytes.total);
        if (total.ec != std::errc() || total.ptr != end || (bytes.total && bytes.received > bytes.total))
            return {};
    }
    return bytes;
}

} // namespace solstice::app
