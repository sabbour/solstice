#include "SoundpackTypes.h"

#include <utility>

namespace solstice::soundpacks {

struct PinnedAssetReference::State {
    std::filesystem::path path;
};

const std::filesystem::path PinnedAssetReference::emptyPath_;

PinnedAssetReference::PinnedAssetReference(std::shared_ptr<const State> state)
    : state_(std::move(state))
{
}

const std::filesystem::path& PinnedAssetReference::path() const
{
    return state_ ? state_->path : emptyPath_;
}

bool PinnedAssetReference::valid() const
{
    return state_ != nullptr;
}

} // namespace solstice::soundpacks
