#pragma once

#include "Preset.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>

namespace solstice::test
{
// Worker thread. Returns owned bytes or no value on a read error.
inline std::optional<std::string> readFile(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    std::string bytes(std::istreambuf_iterator<char>(file), {});
    if (file.bad())
        return std::nullopt;
    return bytes;
}

// Worker thread. Returns the same shared in-memory copy as the editor.
// On failure, keeps the original document and copies the first diagnostic code.
inline std::shared_ptr<const preset::PresetDocument> sessionDocument(
    std::string bytes, std::string* failure = nullptr)
{
    auto parsed = preset::parse(std::move(bytes));
    if (parsed.valid())
        return parsed.document;
    if (preset::playable(*parsed.document))
    {
        auto upgraded = preset::upgradeTo2011(*parsed.document);
        if (upgraded.valid())
            return upgraded.document;
        if (failure)
            *failure = "upgrade:" + upgraded.diagnostics.front().code;
    }
    else if (failure)
    {
        const auto& diagnostics = parsed.diagnostics();
        const auto item = std::find_if(diagnostics.begin(), diagnostics.end(),
            [](const auto& d) { return d.code != "invalid-version"; });
        *failure = "parser:" + (item == diagnostics.end() ? diagnostics.front() : *item).code;
    }
    return parsed.document;
}
} // namespace solstice::test
