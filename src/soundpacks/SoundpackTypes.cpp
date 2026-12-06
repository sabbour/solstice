#include "SoundpackTypes.h"
#include "SoundpackTypesInternal.h"

#include <utility>

namespace solstice::soundpacks {

struct PinnedAssetReference::State {
    std::filesystem::path path;
    std::shared_ptr<void> lifetime;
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

namespace detail {

PinnedAssetReference pinAsset(const std::filesystem::path& path,
                              std::shared_ptr<void> lifetime)
{
    return PinnedAssetFactory::pin(path, std::move(lifetime));
}

PinnedAssetReference PinnedAssetFactory::pin(const std::filesystem::path& path,
                                             std::shared_ptr<void> lifetime)
{
    auto state = std::make_shared<PinnedAssetReference::State>();
    state->path = path;
    state->lifetime = std::move(lifetime);
    return PinnedAssetReference(std::move(state));
}

} // namespace detail

} // namespace solstice::soundpacks
