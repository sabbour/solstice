#include "LivePreview.h"

#include "Modulation.h"

#include <algorithm>
#include <cmath>

namespace solstice::host
{
float liveMasterGain (const float level) noexcept
{
    return std::isfinite (level) ? 2.0F * synth::mixerGain (std::clamp (level, 0.0F, 1.0F)) : 0.0F;
}

std::string LivePreviewPlayer::play (std::unique_ptr<const LivePreviewClip> clip, const std::size_t startFrame, const bool loop)
{
    collect();
    if (clip == nullptr || ! clip->valid())
        return "The preview audio is invalid.";
    if (startFrame >= clip->left.size())
        return "The preview start is after the end of the audio.";
    const auto free = std::find (owners_.begin(), owners_.end(), nullptr);
    if (free == owners_.end())
        return "The audio output has not taken the last command. Try again.";
    const auto slot = static_cast<std::size_t> (free - owners_.begin());
    clips_[slot] = clip.get();
    starts_[slot] = startFrame;
    loops_[slot] = loop;
    *free = std::move (clip);
    paused_.store (false, std::memory_order_release);
    request_.store ((++nextCommand_ << 2) | slot, std::memory_order_release);
    return {};
}

void LivePreviewPlayer::seek (const std::size_t frame) noexcept
{
    const auto request = request_.load (std::memory_order_acquire);
    if ((request & 3) == noSlot || ended_.load (std::memory_order_acquire) == request)
        return;
    seekFrame_.store (frame, std::memory_order_relaxed);
    seekFor_.store (request, std::memory_order_relaxed);
    seek_.fetch_add (1, std::memory_order_release);
}

void LivePreviewPlayer::pause (const bool paused) noexcept
{
    paused_.store (paused, std::memory_order_release);
}

void LivePreviewPlayer::stop() noexcept
{
    request_.store ((++nextCommand_ << 2) | noSlot, std::memory_order_release);
    collect();
}

LivePreviewStatus LivePreviewPlayer::status() noexcept
{
    collect();
    const auto request = request_.load (std::memory_order_acquire);
    const auto slot = request & 3;
    if (slot == noSlot || ended_.load (std::memory_order_acquire) == request)
        return {};
    // A seek that the audio callback has not taken yet gives its frame, so the playhead moves at once.
    if (seekSeen_.load (std::memory_order_acquire) != seek_.load (std::memory_order_acquire)
        && seekFor_.load (std::memory_order_relaxed) == request)
    {
        const auto size = clips_[slot] != nullptr ? clips_[slot]->left.size() : std::size_t {1};
        return {true, std::min (seekFrame_.load (std::memory_order_relaxed), size - 1)};
    }
    const auto frame = seen_.load (std::memory_order_acquire) == request
        ? frame_.load (std::memory_order_acquire)
        : starts_[slot];
    return {true, frame};
}

void LivePreviewPlayer::setGain (const float gain) noexcept
{
    gain_.store (std::isfinite (gain) && gain > 0.0F ? gain : 0.0F, std::memory_order_release);
}

void LivePreviewPlayer::clear() noexcept
{
    request_.store (noSlot, std::memory_order_release);
    seen_.store (noSlot, std::memory_order_release);
    ended_.store (noSlot, std::memory_order_release);
    frame_.store (0, std::memory_order_release);
    paused_.store (false, std::memory_order_release);
    seekSeen_.store (seek_.load (std::memory_order_acquire), std::memory_order_release);
    current_ = noSlot;
    playing_ = nullptr;
    position_ = 0;
    clips_ = {};
    for (auto& owner : owners_)
        owner.reset();
}

// The audio callback stores seen_ only after it loads request_. When seen_ equals the current request, the callback
// has dropped every older slot, so only the requested slot can still be in use.
void LivePreviewPlayer::collect() noexcept
{
    const auto request = request_.load (std::memory_order_acquire);
    if (seen_.load (std::memory_order_acquire) != request)
        return;
    const auto keep = request & 3;
    for (std::size_t slot = 0; slot < owners_.size(); ++slot)
        if (slot != keep)
        {
            clips_[slot] = nullptr;
            owners_[slot].reset();
        }
}

bool LivePreviewPlayer::render (float* const* output, const int channels, const int frames, const double deviceRate) noexcept
{
    const auto request = request_.load (std::memory_order_acquire);
    if (request != current_)
    {
        current_ = request;
        const auto slot = request & 3;
        playing_ = slot == noSlot ? nullptr : clips_[slot];
        position_ = slot == noSlot ? 0 : starts_[slot];
        loop_ = slot != noSlot && loops_[slot];
        // status reads frame_ once seen_ names this command, so the start frame goes out first.
        frame_.store (position_, std::memory_order_release);
        seen_.store (request, std::memory_order_release);
    }
    const auto seek = seek_.load (std::memory_order_acquire);
    if (seek != seekSeen_.load (std::memory_order_relaxed))
    {
        if (playing_ != nullptr && seekFor_.load (std::memory_order_relaxed) == current_)
        {
            position_ = std::min (seekFrame_.load (std::memory_order_relaxed), playing_->left.size() - 1);
            frame_.store (position_, std::memory_order_release);
        }
        seekSeen_.store (seek, std::memory_order_release);
    }
    if (playing_ == nullptr || frames <= 0 || paused_.load (std::memory_order_acquire))
        return false;
    if (deviceRate != playing_->sampleRate)
    {
        playing_ = nullptr;
        ended_.store (current_, std::memory_order_release);
        return false;
    }
    const auto gain = gain_.load (std::memory_order_acquire);
    const auto size = playing_->left.size();
    const auto count = static_cast<std::size_t> (frames);
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* target = output[channel];
        if (target == nullptr)
            continue;
        const auto* source = channel == 0 ? playing_->left.data()
            : channel == 1                ? playing_->right.data()
                                          : nullptr;
        auto frame = position_;
        for (std::size_t index = 0; index < count; ++index, ++frame)
        {
            if (loop_ && frame >= size)
                frame = 0;
            target[index] = source != nullptr && frame < size ? gain * source[frame] : 0.0F;
        }
    }
    position_ = loop_ ? (position_ + count) % size : std::min (size, position_ + count);
    frame_.store (position_, std::memory_order_release);
    if (position_ >= size)
    {
        playing_ = nullptr;
        ended_.store (current_, std::memory_order_release);
    }
    return true;
}
} // namespace solstice::host
