// Renders the Solstice app icon SVG into a Windows .ico file at build time.
// Usage: solstice-app-icon <input.svg> <output.ico>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <iostream>
#include <vector>

namespace
{
constexpr std::array<int, 6> iconSizes { 16, 24, 32, 48, 64, 256 };

juce::MemoryBlock renderPng(const juce::Drawable& drawable, int size)
{
    juce::Image image(juce::Image::ARGB, size, size, true);
    {
        juce::Graphics graphics(image);
        drawable.drawWithin(graphics, { 0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size) },
                            juce::RectanglePlacement::centred, 1.0f);
    }

    juce::MemoryOutputStream png;
    juce::PNGImageFormat().writeImageToStream(image, png);
    return png.getMemoryBlock();
}

void writeShort(juce::OutputStream& out, int value)
{
    out.writeShort(static_cast<short>(value));
}
} // namespace

int main(int argc, char* argv[])
{
    if (argc != 3)
    {
        std::cerr << "Usage: solstice-app-icon <input.svg> <output.ico>\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto input = cwd.getChildFile(juce::String::fromUTF8(argv[1]));
    const auto output = cwd.getChildFile(juce::String::fromUTF8(argv[2]));

    const auto drawable = juce::Drawable::createFromSVGFile(input);
    if (drawable == nullptr)
    {
        std::cerr << "Cannot read the SVG: " << input.getFullPathName() << "\n";
        return 1;
    }

    std::vector<juce::MemoryBlock> images;
    for (const auto size : iconSizes)
        images.push_back(renderPng(*drawable, size));

    // ICONDIR, one ICONDIRENTRY for each size, then the PNG data. Windows reads PNG entries at every size.
    juce::MemoryOutputStream ico;
    writeShort(ico, 0);
    writeShort(ico, 1);
    writeShort(ico, static_cast<int>(images.size()));

    auto offset = 6 + 16 * static_cast<int>(images.size());
    for (size_t i = 0; i < images.size(); ++i)
    {
        const auto size = iconSizes[i];
        ico.writeByte(static_cast<char>(size >= 256 ? 0 : size));
        ico.writeByte(static_cast<char>(size >= 256 ? 0 : size));
        ico.writeByte(0);
        ico.writeByte(0);
        writeShort(ico, 1);
        writeShort(ico, 32);
        ico.writeInt(static_cast<int>(images[i].getSize()));
        ico.writeInt(offset);
        offset += static_cast<int>(images[i].getSize());
    }
    for (const auto& image : images)
        ico.write(image.getData(), image.getSize());

    if (!output.getParentDirectory().createDirectory() || !output.replaceWithData(ico.getData(), ico.getDataSize()))
    {
        std::cerr << "Cannot write the icon: " << output.getFullPathName() << "\n";
        return 1;
    }
    return 0;
}
