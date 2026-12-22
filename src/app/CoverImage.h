#pragma once

#include "DraftStore.h"

#include <juce_graphics/juce_graphics.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace solstice::app
{
/**
 * A display copy of one cover source. The caller owns the value. image is a
 * software image, so any thread can make, copy, or destroy it. A failure has
 * ok false, a message, and a null image.
 */
struct CoverImageResult
{
    bool ok { false };
    std::string message;
    int sourceWidth { 0 };  // decoded source pixels
    int sourceHeight { 0 }; // decoded source pixels
    juce::Image image;
};

/**
 * Reads the size of one image file, then decodes it into a display copy. The
 * longest edge of the copy is at most maxEdge pixels. With a crop, the copy
 * shows only that rectangle of the source. With no crop and portrait true,
 * the copy shows soundpacks::largestCoverCrop, as the installed cover does. The
 * function reads the size before it decodes the pixels and rejects a source
 * with an edge above 10000 pixels. A background thread must call it. An
 * unreadable or unsupported file, an oversized source, or a crop outside the
 * source returns a failure. The source file does not change.
 */
CoverImageResult decodeCoverImage(const std::filesystem::path& file,
                                  int maxEdge,
                                  std::optional<soundpacks::CoverCrop> crop,
                                  bool portrait);

/**
 * Decodes encoded image bytes in memory, for example a downloaded JPEG, into
 * a display copy with the rules of decodeCoverImage and no crop. A background
 * thread must call it. The caller owns the bytes for the call. Empty,
 * unsupported, or oversized data returns a failure.
 */
CoverImageResult decodeImageBytes(std::string_view bytes, int maxEdge);
} // namespace solstice::app
