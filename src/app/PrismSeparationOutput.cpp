#include "PrismSeparationOutput.h"

namespace solstice::app {
namespace {

bool written(const PrismCacheWriteResult& result)
{
    return result.state == PrismCacheWrite::Published || result.state == PrismCacheWrite::Existing;
}

} // namespace

PrismSeparationOutputResult publishPrismSeparationOutput(
    PrismCache& cache,
    const std::vector<std::filesystem::path>& stems,
    const std::filesystem::path& completed,
    std::string_view metadata,
    const std::function<std::string(std::size_t)>& encode,
    const std::function<bool()>& cancellation)
{
    const auto cancelled = [&cancellation] { return cancellation && cancellation(); };
    for (std::size_t stem = 0; stem < stems.size(); ++stem) {
        if (cancelled())
            return { PrismSeparationOutputStatus::Cancelled, {} };
        const auto wav = encode(stem);
        if (wav.empty())
            return { PrismSeparationOutputStatus::EncodeError, "A separated PRISM clip cannot be encoded as WAV." };
        const auto published = cache.publish(stems[stem], wav);
        if (! written(published))
            return { PrismSeparationOutputStatus::IoError,
                     "A separated PRISM stem cannot be published. " + published.error };
    }
    if (cancelled())
        return { PrismSeparationOutputStatus::Cancelled, {} };
    const auto published = cache.publish(completed, metadata);
    if (! written(published))
        return { PrismSeparationOutputStatus::IoError,
                 "The separated PRISM clip cannot be marked complete. " + published.error };
    return { PrismSeparationOutputStatus::Ready, {} };
}

} // namespace solstice::app
