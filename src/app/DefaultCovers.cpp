#include "DefaultCovers.h"

#include "SolsticeCovers.h"

#include <algorithm>

namespace solstice::app
{
std::vector<std::byte> DefaultCover::bytes() const
{
    const auto* first = static_cast<const std::byte*>(data);
    return { first, first + size };
}

const std::vector<DefaultCover>& defaultCovers()
{
    static const std::vector<DefaultCover> covers = []
    {
        std::vector<DefaultCover> list;
        for (int index = 0; index < SolsticeCovers::namedResourceListSize; ++index)
        {
            int size = 0;
            const auto* data = SolsticeCovers::getNamedResource(SolsticeCovers::namedResourceList[index], size);
            list.push_back({ SolsticeCovers::originalFilenames[index], data, static_cast<std::size_t>(size) });
        }
        // The CMake source order must not change the index that a seed selects.
        std::sort(list.begin(), list.end(), [](const DefaultCover& left, const DefaultCover& right)
        {
            return left.fileName < right.fileName;
        });
        return list;
    }();
    return covers;
}
} // namespace solstice::app
