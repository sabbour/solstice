#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "CoverImage.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#pragma comment(lib, "gdiplus.lib")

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
} // namespace

CoverImageResult decodeCoverImage(const std::filesystem::path& file,
                                  int maxEdge,
                                  std::optional<soundpacks::CoverCrop> crop,
                                  bool square)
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
        Gdiplus::Bitmap source(file.c_str());
        if (source.GetLastStatus() != Gdiplus::Ok)
            return failure("The image is not a supported format.");

        const auto width = static_cast<int>(source.GetWidth());
        const auto height = static_cast<int>(source.GetHeight());
        if (width <= 0 || height <= 0)
            return failure("The image has no pixels.");
        if (width > maxSourceEdge || height > maxSourceEdge)
            return failure("The image is larger than 10000 pixels.");

        auto region = Gdiplus::Rect(0, 0, width, height);
        if (!crop && square)
        {
            const auto side = std::min(width, height);
            crop = soundpacks::CoverCrop { (width - side) / 2, (height - side) / 2, side };
        }
        if (crop)
        {
            if (crop->size <= 0 || crop->x < 0 || crop->y < 0
                || crop->x > width - crop->size || crop->y > height - crop->size)
                return failure("The crop is outside the image.");
            region = Gdiplus::Rect(crop->x, crop->y, crop->size, crop->size);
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
} // namespace solstice::app
