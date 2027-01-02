#ifdef _WIN32
#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>
#endif

#include "SoundpackTiles.h"

#include <juce_core/juce_core.h>
#ifndef _WIN32
#include <juce_graphics/juce_graphics.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

#ifdef _WIN32
#pragma comment(lib, "gdiplus.lib")
#endif

namespace solstice::editor
{
namespace
{
constexpr int artEdge = 256;
constexpr int maxSourceEdge = 10000;
constexpr std::uintmax_t maxManifestBytes = 8u * 1024u * 1024u;

struct SquareCrop
{
    int x = 0;
    int y = 0;
    int edge = 0;
};

std::wstring folded(const std::filesystem::path& path)
{
    auto text = path.lexically_normal().generic_wstring();
    std::transform(text.begin(), text.end(), text.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

// Windows paths ignore letter case, so the check folds case before it compares.
bool inside(const std::filesystem::path& folder, const std::filesystem::path& file)
{
    auto prefix = folded(folder);
    if (!prefix.empty() && prefix.back() != L'/')
        prefix.push_back(L'/');
    const auto value = folded(file);
    return value.size() > prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

std::optional<std::filesystem::path> artPath(const std::filesystem::path& pack, const juce::String& value)
{
    const auto text = value.trim().replaceCharacter('\\', '/');
    if (text.isEmpty())
        return std::nullopt;
    std::filesystem::path path(text.toWideCharPointer());
    if (!path.is_absolute())
        path = pack / path;
    if (!inside(pack, path))
        return std::nullopt;
    return path.lexically_normal();
}

std::optional<SquareCrop> squareCrop(const juce::XmlElement& cover)
{
    for (const auto* crop : cover.getChildWithTagNameIterator("Crop"))
    {
        const auto width = crop->getIntAttribute("width");
        if (width > 0 && width == crop->getIntAttribute("height"))
            return SquareCrop { crop->getIntAttribute("x"), crop->getIntAttribute("y"), width };
    }
    return std::nullopt;
}

juce::Image decodeArt(const std::filesystem::path& file, std::optional<SquareCrop> crop)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error))
        return {};

#ifdef _WIN32
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return {};
    struct Shutdown
    {
        ULONG_PTR token;
        ~Shutdown() { Gdiplus::GdiplusShutdown(token); }
    } shutdown { token };

    // GDI+ finds the format from the file bytes, so the extension and its letter case do not matter.
    Gdiplus::Bitmap source(file.c_str());
    if (source.GetLastStatus() != Gdiplus::Ok)
        return {};
    const auto width = static_cast<int>(source.GetWidth());
    const auto height = static_cast<int>(source.GetHeight());
    if (width <= 0 || height <= 0 || width > maxSourceEdge || height > maxSourceEdge)
        return {};

    if (!crop || crop->x < 0 || crop->y < 0 || crop->x > width - crop->edge || crop->y > height - crop->edge)
    {
        const auto edge = std::min(width, height);
        crop = SquareCrop { (width - edge) / 2, (height - edge) / 2, edge };
    }
    const auto output = std::min(artEdge, crop->edge);

    Gdiplus::Bitmap scaled(output, output, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics graphics(&scaled);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        if (graphics.DrawImage(&source, Gdiplus::Rect(0, 0, output, output), crop->x, crop->y,
                               crop->edge, crop->edge, Gdiplus::UnitPixel) != Gdiplus::Ok)
            return {};
    }

    Gdiplus::BitmapData data {};
    auto all = Gdiplus::Rect(0, 0, output, output);
    if (scaled.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok)
        return {};

    // A software image has no device resources, so the worker thread can make it.
    juce::Image image(juce::Image::ARGB, output, output, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < output; ++y)
        {
            const auto* row = reinterpret_cast<const std::uint32_t*>(
                static_cast<const std::uint8_t*>(data.Scan0) + static_cast<std::ptrdiff_t>(y) * data.Stride);
            for (int x = 0; x < output; ++x)
                pixels.setPixelColour(x, y, juce::Colour(row[x]));
        }
    }
    scaled.UnlockBits(&data);
    return image;
#else
    const auto source = juce::ImageFileFormat::loadFrom(
        juce::File(juce::String::fromUTF8(file.u8string().c_str())));
    if (!source.isValid())
        return {};
    const auto width = source.getWidth();
    const auto height = source.getHeight();
    if (width <= 0 || height <= 0 || width > maxSourceEdge || height > maxSourceEdge)
        return {};
    if (!crop || crop->x < 0 || crop->y < 0 || crop->x > width - crop->edge || crop->y > height - crop->edge)
    {
        const auto edge = std::min(width, height);
        crop = SquareCrop { (width - edge) / 2, (height - edge) / 2, edge };
    }
    const auto output = std::min(artEdge, crop->edge);
    const auto clipped = source.getClippedImage({ crop->x, crop->y, crop->edge, crop->edge });
    const auto scaled = clipped.rescaled(output, output, juce::Graphics::highResamplingQuality);
    return juce::SoftwareImageType().convert(scaled);
#endif
}

std::optional<std::filesystem::path> manifestIn(const std::filesystem::path& pack)
{
    std::vector<std::filesystem::path> manifests;
    std::error_code error;
    for (std::filesystem::directory_iterator it(pack, error), end; !error && it != end; it.increment(error))
    {
        std::error_code typeError;
        const auto extension = juce::String(it->path().extension().wstring().c_str());
        if (extension.equalsIgnoreCase(".manifest") && it->is_regular_file(typeError))
            manifests.push_back(it->path());
    }
    if (manifests.empty())
        return std::nullopt;
    return *std::min_element(manifests.begin(), manifests.end());
}

bool equatorEngine(const juce::XmlElement& preset)
{
    const auto engine = preset.getStringAttribute("engine");
    return engine == "Equator" || engine == "Equator2";
}

// Returns true when the manifest has an Equator or Equator2 preset, and adds
// the valid UUIDs of these presets to uuids.
bool readEquatorPresets(const juce::XmlElement& manifest, std::vector<std::string>& uuids)
{
    bool found = false;
    std::function<void(const juce::XmlElement&)> visit = [&](const juce::XmlElement& element) {
        for (const auto* child : element.getChildIterator())
        {
            if (child->hasTagName("Preset"))
            {
                if (!equatorEngine(*child))
                    continue;
                found = true;
                const auto uuid = child->getStringAttribute("uuid").trim().toLowerCase();
                if (uuid.length() == 32 && uuid.containsOnly("0123456789abcdef"))
                    uuids.push_back(uuid.toStdString());
            }
            else
                visit(*child);
        }
    };
    visit(manifest);
    std::sort(uuids.begin(), uuids.end());
    uuids.erase(std::unique(uuids.begin(), uuids.end()), uuids.end());
    return found;
}

std::optional<ui::PackTileModel> readPack(const std::filesystem::path& pack)
{
    const auto manifest = manifestIn(pack);
    if (!manifest)
        return std::nullopt;
    std::error_code error;
    const auto size = std::filesystem::file_size(*manifest, error);
    if (error || size > maxManifestBytes)
        return std::nullopt;

    const auto xml = juce::parseXML(juce::File(juce::String(manifest->wstring().c_str())));
    if (xml == nullptr || !xml->hasTagName("SoundPack"))
        return std::nullopt;
    ui::PackTileModel tile;
    if (!readEquatorPresets(*xml, tile.presetUuids))
        return std::nullopt;
    const auto name = xml->getStringAttribute("name").trim();
    if (name.isEmpty())
        return std::nullopt;

    tile.name = name.toStdString();
    tile.soundpack = true;
    if (const auto* cover = xml->getChildByName("CoverArt"))
    {
        if (const auto main = artPath(pack, cover->getStringAttribute("mainPath")))
            tile.art = decodeArt(*main, squareCrop(*cover));
        if (!tile.art.isValid())
            if (const auto thumbnail = artPath(pack, cover->getStringAttribute("thumbnailPath")))
                tile.art = decodeArt(*thumbnail, std::nullopt);
    }
    return tile;
}
} // namespace

std::vector<ui::PackTileModel> discoverSoundpackTiles(const std::filesystem::path& root,
                                                      const std::atomic<bool>& cancel)
{
    std::vector<std::filesystem::path> packs;
    std::error_code error;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error))
    {
        std::error_code typeError;
        if (it->is_directory(typeError))
            packs.push_back(it->path());
    }
    std::sort(packs.begin(), packs.end());

    std::vector<ui::PackTileModel> tiles;
    for (const auto& pack : packs)
    {
        if (cancel.load(std::memory_order_relaxed))
            break;
        if (auto tile = readPack(pack))
            tiles.push_back(std::move(*tile));
    }
    return tiles;
}

} // namespace solstice::editor
