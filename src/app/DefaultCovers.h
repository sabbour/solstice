#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace solstice::app
{
/**
 * One default Soundpack cover that Solstice embeds. fileName is the source
 * file name in assets/soundpack-covers, for example riso-bloom.jpg. data
 * points to static JPEG bytes that stay valid for the life of the process.
 */
struct DefaultCover
{
    std::string fileName;
    const void* data { nullptr };
    std::size_t size { 0 };

    /** Returns a copy of the bytes. Any thread can call. Allocation can throw an exception. */
    std::vector<std::byte> bytes() const;
};

/**
 * Returns the embedded default covers in file-name order. The list is static,
 * so the caller can keep references to it. Any thread can call. The first call
 * builds the list, and allocation can throw an exception.
 */
const std::vector<DefaultCover>& defaultCovers();
} // namespace solstice::app
