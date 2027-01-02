#pragma once

#ifdef _WIN32

#include <cstddef>
#include <limits>

#include <windows.h>

namespace solstice::win::detail {

/**
 * Writes size bytes in chunks. Any thread can call it; it owns no data.
 * Writer must copy from offset, set written, and return zero on success or a
 * native error on failure. Positive short writes continue. Zero or oversized
 * writes return ERROR_WRITE_FAULT. The caller retains the data until return.
 */
template <typename Writer>
DWORD writeFileChunks(std::size_t size, Writer writer)
{
    std::size_t offset = 0;
    while (offset < size) {
        const auto remaining = size - offset;
        const auto maximum = std::numeric_limits<DWORD>::max();
        const auto length = static_cast<DWORD>(remaining > maximum ? maximum : remaining);
        DWORD written = 0;
        const auto error = writer(offset, length, written);
        if (error != ERROR_SUCCESS)
            return error;
        if (written == 0 || written > length)
            return ERROR_WRITE_FAULT;
        offset += written;
    }
    return ERROR_SUCCESS;
}

} // namespace solstice::win::detail

#endif // _WIN32
