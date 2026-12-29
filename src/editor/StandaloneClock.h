#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace solstice::editor
{
/** Standalone clock state. The editor owns it and calls it on the message thread. It cannot fail or allocate. */
class StandaloneClock
{
public:
    static constexpr double minimumTempo = 30.0;
    static constexpr double maximumTempo = 240.0;
    static constexpr double tapResetMs = 5000.0;

    /** Returns the fractional user tempo. */
    double tempo() const noexcept { return tempo_; }
    /** Returns the displayed BPM without rounding. */
    int displayedTempo() const noexcept { return static_cast<int>(tempo_); }
    /** Sets a finite BPM, clamped to the supported range. Invalid input keeps the previous value. */
    void setTempo(double value) noexcept
    {
        if (std::isfinite(value))
            tempo_ = static_cast<float>(std::clamp(value, minimumTempo, maximumTempo));
    }
    /** Steps the user tempo by one BPM and clamps it. */
    void step(int delta) noexcept { setTempo(tempo_ + delta); }
    /** Records a tap at a monotonic millisecond timestamp. A zero interval leaves the tempo unchanged. */
    void tap(double nowMs) noexcept
    {
        if (!std::isfinite(nowMs))
            return;
        if (!lastTap_ || nowMs < *lastTap_ || nowMs - *lastTap_ >= tapResetMs)
        {
            count_ = 0;
            lastTap_.reset();
        }
        if (!lastTap_)
        {
            lastTap_ = nowMs;
            count_ = 1;
            return;
        }
        const auto interval = nowMs - *lastTap_;
        lastTap_ = nowMs;
        count_ = std::min(count_ + 1, 4);
        if (interval == 0.0)
            return;
        const auto latest = 60000.0 / interval;
        if (count_ == 2)
            setTempo(latest);
        else
            setTempo((tempo_ * (count_ - 1) + latest) / count_);
    }

private:
    float tempo_ { 120.0F };
    std::optional<double> lastTap_;
    int count_ { 0 };
};
} // namespace solstice::editor
