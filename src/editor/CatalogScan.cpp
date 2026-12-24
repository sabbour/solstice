#include "CatalogScan.h"

#include "Win.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <fstream>

namespace solstice::editor::catalog
{
namespace
{
bool hasExtension(const std::filesystem::path& path, std::string_view extension)
{
    auto ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return ext == extension;
}
} // namespace

std::optional<RoliHeader> readRoliHeader(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    if (!input)
        return std::nullopt;

    std::array<char, 512> header {};
    input.read(header.data(), static_cast<std::streamsize>(header.size()));
    const auto readCount = static_cast<std::size_t>(input.gcount());
    if (readCount < 10)
        return std::nullopt;

    if (header[0] != 'R' || header[1] != 'O' || header[2] != 'L' || header[3] != 'I')
        return std::nullopt;

    const auto version = static_cast<std::uint32_t>(static_cast<unsigned char>(header[4]))
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[5])) << 8U)
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[6])) << 16U)
        | (static_cast<std::uint32_t>(static_cast<unsigned char>(header[7])) << 24U);

    const auto begin = header.begin() + 8;
    const auto end = header.begin() + static_cast<std::ptrdiff_t>(readCount);
    const auto nullPos = std::find(begin, end, '\0');
    if (nullPos == end || nullPos == begin)
        return std::nullopt;

    if (nullPos - begin > 127)
        return std::nullopt;
    return RoliHeader { version, std::string(begin, nullPos), std::string(nullPos + 1, end) };
}

std::vector<std::filesystem::path> findFiles(const std::filesystem::path& root, std::string_view extension)
{
    std::vector<std::filesystem::path> files;
    if (root.empty())
        return files;

    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error)
        return files;

    const auto rootReparse = win::hasReparsePoint(root);
    if (!rootReparse.status.ok || rootReparse.present)
        return files;

    constexpr auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator it(root, options, error);
    std::filesystem::recursive_directory_iterator end;
    while (!error && it != end)
    {
        const auto& entryPath = it->path();
        std::error_code typeError;
        if (it->is_symlink(typeError) || typeError)
        {
            it.disable_recursion_pending();
            it.increment(error);
            continue;
        }
        if (it->is_directory(typeError))
        {
            const auto dirReparse = win::hasReparsePoint(entryPath);
            if (!dirReparse.status.ok || dirReparse.present)
                it.disable_recursion_pending();
            it.increment(error);
            continue;
        }
        if (it->is_regular_file(typeError) && !typeError && hasExtension(entryPath, extension))
            files.push_back(entryPath);
        it.increment(error);
    }
    return files;
}
} // namespace solstice::editor::catalog
