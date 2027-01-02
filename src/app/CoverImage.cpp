#ifdef _WIN32
#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#endif

#include "CoverImage.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

#ifdef _WIN32
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#endif

namespace solstice::app
{
namespace
{
constexpr int maxSourceEdge { 10000 };

CoverImageResult failure(std::string message)
{
    CoverImageResult result;
    result.message = std::move(message);
    return result;
}

#ifdef _WIN32
// GDI+ must be started before openSource makes the bitmap, and the bitmap must go before GDI+ shuts down.
template <typename OpenSource>
CoverImageResult decodeWith(OpenSource openSource,
                            int maxEdge,
                            std::optional<soundpacks::CoverCrop> crop,
                            bool portrait)
{
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return failure("The image system did not start.");

    struct Shutdown
    {
        ULONG_PTR token;
        ~Shutdown() { Gdiplus::GdiplusShutdown(token); }
    } shutdown { token };

    CoverImageResult result;
    {
        // GDI+ reads the image header here. The pixel decode starts at DrawImage.
        const auto opened = openSource();
        if (opened == nullptr)
            return failure("The image is not a supported format.");
        auto& source = *opened;
        if (source.GetLastStatus() != Gdiplus::Ok)
            return failure("The image is not a supported format.");

        const auto width = static_cast<int>(source.GetWidth());
        const auto height = static_cast<int>(source.GetHeight());
        if (width <= 0 || height <= 0)
            return failure("The image has no pixels.");
        if (width > maxSourceEdge || height > maxSourceEdge)
            return failure("The image is larger than 10000 pixels.");

        auto region = Gdiplus::Rect(0, 0, width, height);
        if (!crop && portrait)
            crop = soundpacks::largestCoverCrop(width, height);
        if (crop)
        {
            if (crop->width <= 0 || crop->height <= 0 || crop->x < 0 || crop->y < 0
                || crop->x > width - crop->width || crop->y > height - crop->height)
                return failure("The crop is outside the image.");
            region = Gdiplus::Rect(crop->x, crop->y, crop->width, crop->height);
        }

        const auto scale = std::min(1.0, static_cast<double>(std::max(1, maxEdge))
                                             / static_cast<double>(std::max(region.Width, region.Height)));
        const auto outputWidth = std::max(1, static_cast<int>(std::lround(region.Width * scale)));
        const auto outputHeight = std::max(1, static_cast<int>(std::lround(region.Height * scale)));

        Gdiplus::Bitmap output(outputWidth, outputHeight, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics graphics(&output);
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            if (graphics.DrawImage(&source, Gdiplus::Rect(0, 0, outputWidth, outputHeight),
                                   region.X, region.Y, region.Width, region.Height,
                                   Gdiplus::UnitPixel) != Gdiplus::Ok)
                return failure("The image could not be read.");
        }

        Gdiplus::BitmapData data {};
        auto all = Gdiplus::Rect(0, 0, outputWidth, outputHeight);
        if (output.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok)
            return failure("The image could not be read.");

        // A software image has no device resources, so the worker thread can make it.
        juce::Image image(juce::Image::ARGB, outputWidth, outputHeight, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < outputHeight; ++y)
            {
                const auto* row = reinterpret_cast<const std::uint32_t*>(
                    static_cast<const std::uint8_t*>(data.Scan0) + static_cast<std::ptrdiff_t>(y) * data.Stride);
                for (int x = 0; x < outputWidth; ++x)
                {
                    const auto argb = row[x];
                    pixels.setPixelColour(x, y, juce::Colour(static_cast<juce::uint8>((argb >> 16) & 0xff),
                                                             static_cast<juce::uint8>((argb >> 8) & 0xff),
                                                             static_cast<juce::uint8>(argb & 0xff),
                                                             static_cast<juce::uint8>((argb >> 24) & 0xff)));
                }
            }
        }
        output.UnlockBits(&data);

        result.ok = true;
        result.sourceWidth = width;
        result.sourceHeight = height;
        result.image = image;
    }
    return result;
}
#else
CoverImageResult decodeJuceImage(const juce::Image& source,
                                 int maxEdge,
                                 std::optional<soundpacks::CoverCrop> crop,
                                 bool portrait)
{
    if (!source.isValid())
        return failure("The image is not a supported format.");
    const auto width = source.getWidth();
    const auto height = source.getHeight();
    if (width <= 0 || height <= 0)
        return failure("The image has no pixels.");
    if (width > maxSourceEdge || height > maxSourceEdge)
        return failure("The image is larger than 10000 pixels.");

    juce::Rectangle<int> region(0, 0, width, height);
    if (!crop && portrait)
        crop = soundpacks::largestCoverCrop(width, height);
    if (crop)
    {
        if (crop->width <= 0 || crop->height <= 0 || crop->x < 0 || crop->y < 0
            || crop->x > width - crop->width || crop->y > height - crop->height)
            return failure("The crop is outside the image.");
        region = { crop->x, crop->y, crop->width, crop->height };
    }

    const auto scale = std::min(1.0, static_cast<double>(std::max(1, maxEdge))
                                         / static_cast<double>(std::max(region.getWidth(), region.getHeight())));
    const auto outputWidth = std::max(1, static_cast<int>(std::lround(region.getWidth() * scale)));
    const auto outputHeight = std::max(1, static_cast<int>(std::lround(region.getHeight() * scale)));
    const auto clipped = source.getClippedImage(region);
    const auto scaled = clipped.rescaled(outputWidth, outputHeight, juce::Graphics::highResamplingQuality);

    CoverImageResult result;
    result.ok = true;
    result.sourceWidth = width;
    result.sourceHeight = height;
    result.image = juce::SoftwareImageType().convert(scaled);
    return result;
}
#endif
} // namespace

CoverImageResult decodeCoverImage(const std::filesystem::path& file,
                                  int maxEdge,
                                  std::optional<soundpacks::CoverCrop> crop,
                                  bool portrait)
{
#ifdef _WIN32
    return decodeWith([&file] { return std::make_unique<Gdiplus::Bitmap>(file.c_str()); }, maxEdge, crop, portrait);
#else
    return decodeJuceImage(
        juce::ImageFileFormat::loadFrom(juce::File(juce::String::fromUTF8(file.u8string().c_str()))),
        maxEdge, crop, portrait);
#endif
}

CoverImageResult decodeImageBytes(std::string_view bytes, int maxEdge)
{
#ifdef _WIN32
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<UINT>::max()))
        return failure("The image has no data.");
    struct Stream
    {
        IStream* stream;
        ~Stream()
        {
            if (stream != nullptr)
                stream->Release();
        }
    } stream { SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())) };
    if (stream.stream == nullptr)
        return failure("The image could not be read.");
    return decodeWith([&stream] { return std::make_unique<Gdiplus::Bitmap>(stream.stream); }, maxEdge, std::nullopt,
                      false);
#else
    if (bytes.empty())
        return failure("The image has no data.");
    return decodeJuceImage(juce::ImageFileFormat::loadFrom(bytes.data(), bytes.size()),
                           maxEdge, std::nullopt, false);
#endif
}
} // namespace solstice::app
