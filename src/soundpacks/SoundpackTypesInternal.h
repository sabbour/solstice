#pragma once

#include "SoundpackTypes.h"

namespace solstice::soundpacks::detail {

struct PinnedAssetFactory {
    static PinnedAssetReference pin(const std::filesystem::path& path,
                                    std::shared_ptr<void> lifetime);
};

PinnedAssetReference pinAsset(const std::filesystem::path& path,
                              std::shared_ptr<void> lifetime);

} // namespace solstice::soundpacks::detail
