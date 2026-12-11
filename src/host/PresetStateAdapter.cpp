#include "PresetStateAdapter.h"

#include "Preset.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace solstice::host
{
namespace
{
// This layout comes from black-box VST3 state observations.
// Constants below are byte offsets, not values exposed by the preset document.
constexpr std::uint32_t hostMagic = 0x21324356U;
constexpr std::size_t bankSizeOffset = 0x14;
constexpr std::size_t bankSizeBase = 0x18;
constexpr std::size_t chunkSizeOffset = 0xAC;
constexpr std::size_t chunkOffset = 0xB0;
constexpr std::array<std::uint8_t, 4> equator2StateHeader {
    0x20, 0x00, 0x47, 0xFF};

PluginStateBlob fail (std::string error)
{
    return {{}, std::move (error)};
}

std::uint32_t readBigEndian (const juce::MemoryBlock& block,
                             const std::size_t offset)
{
    // The VST2 bank fields use big-endian bytes inside the JUCE XML wrapper.
    const auto* data =
        static_cast<const std::uint8_t*> (block.getData()) + offset;
    return (static_cast<std::uint32_t> (data[0]) << 24U)
        | (static_cast<std::uint32_t> (data[1]) << 16U)
        | (static_cast<std::uint32_t> (data[2]) << 8U)
        | static_cast<std::uint32_t> (data[3]);
}

void writeBigEndian (juce::MemoryBlock& block,
                     const std::size_t offset,
                     const std::uint32_t value)
{
    auto* data = static_cast<std::uint8_t*> (block.getData()) + offset;
    data[0] = static_cast<std::uint8_t> (value >> 24U);
    data[1] = static_cast<std::uint8_t> (value >> 16U);
    data[2] = static_cast<std::uint8_t> (value >> 8U);
    data[3] = static_cast<std::uint8_t> (value);
}

bool hasTag (const juce::MemoryBlock& block,
             const std::size_t offset,
             const char* tag)
{
    return block.getSize() >= offset + 4
        && std::memcmp (
               static_cast<const char*> (block.getData()) + offset, tag, 4)
            == 0;
}

struct DecodedState
{
    juce::String hostXml;
    int componentStart = 0;
    int componentEnd = 0;
    juce::MemoryBlock component;
    std::uint32_t chunkSize = 0;
    std::size_t treeSize = 0;
    juce::ValueTree player;
};

std::string decode (const PluginStateBlob& currentState,
                    DecodedState& decoded)
{
    const auto& state = currentState.bytes;
    // Eight wrapper bytes precede at least one XML byte and the final null byte.
    if (state.size() < 9)
        return "Current plugin state is too short.";

    const auto magic =
        juce::ByteOrder::littleEndianInt (state.data());
    const auto xmlSize =
        juce::ByteOrder::littleEndianInt (state.data() + 4);
    // Eight bytes contain the host wrapper magic and XML length.
    if (magic != hostMagic || xmlSize > state.size() - 8)
        return "Current plugin state is not a ROLI Studio Player state.";

    decoded.hostXml = juce::String::fromUTF8 (
        reinterpret_cast<const char*> (state.data() + 8),
        static_cast<int> (xmlSize));
    const auto openTag = juce::String ("<IComponent>");
    const auto start = decoded.hostXml.indexOf (openTag);
    decoded.componentEnd = decoded.hostXml.indexOf ("</IComponent>");
    if (start < 0 || decoded.componentEnd < start)
        return "Current plugin state has no component state.";
    decoded.componentStart = start + openTag.length();

    auto& component = decoded.component;
    // JUCE's base64 text carries one VST2-style component bank inside the XML.
    if (! component.fromBase64Encoding (decoded.hostXml.substring (
            decoded.componentStart, decoded.componentEnd))
        || ! hasTag (component, 0, "VstW")
        || ! hasTag (component, 0x10, "CcnK")
        || ! hasTag (component, 0x18, "FBCh")
        || component.getSize() < chunkOffset)
        return "Current plugin component state has an unknown layout.";

    decoded.chunkSize = readBigEndian (component, chunkSizeOffset);
    if (decoded.chunkSize > component.getSize() - chunkOffset)
        return "Current plugin component state is truncated.";

    juce::MemoryInputStream chunkStream (
        static_cast<const char*> (component.getData()) + chunkOffset,
        decoded.chunkSize,
        false);
    decoded.player = juce::ValueTree::readFromStream (chunkStream);
    // Bytes after the tree belong to the chunk and must return byte-for-byte.
    decoded.treeSize =
        static_cast<std::size_t> (chunkStream.getPosition());
    return {};
}

struct DecodedEquatorState
{
    juce::ValueTree core;
    std::string error;
    bool transient = false;
};

DecodedEquatorState decodeEquator2State (const juce::ValueTree& node)
{
    DecodedEquatorState result;
    if (! node.isValid() || ! node.hasProperty ("stateData"))
        return result;
    const auto stateData = node.getProperty ("stateData").toString();
    if (stateData.isEmpty())
        return result;

    juce::MemoryBlock data;
    if (! data.fromBase64Encoding (stateData))
    {
        result.error = "Equator2 plugin state is not readable.";
        result.transient = true;
        return result;
    }
    if (data.getSize() <= equator2StateHeader.size()
        || std::memcmp (
               data.getData(),
               equator2StateHeader.data(),
               equator2StateHeader.size())
            != 0)
    {
        result.error = "Equator2 plugin state has an unknown layout.";
        result.transient = true;
        return result;
    }

    const auto* bytes = static_cast<const char*> (data.getData());
    const auto size = data.getSize();
    auto position = equator2StateHeader.size();
    while (position < size && bytes[position] != 0)
        ++position;
    if (position >= size)
    {
        result.error = "Equator2 plugin state has no UUID terminator.";
        result.transient = true;
        return result;
    }

    result.core = juce::ValueTree::readFromData (
        bytes + position + 1, size - position - 1);
    if (! result.core.isValid() || ! result.core.hasType ("Eq2CoreState"))
    {
        result.error = "Equator2 plugin state has an unreadable core state.";
        result.transient = true;
        result.core = {};
    }
    return result;
}

juce::MemoryBlock equator2State (
    const juce::ValueTree& preset,
    const juce::ValueTree& previousCore)
{
    juce::ValueTree core ("Eq2CoreState");
    if (previousCore.isValid())
        core.copyPropertiesFrom (previousCore, nullptr);
    core.setProperty ("modified", false, nullptr);
    core.appendChild (preset, nullptr);
    if (previousCore.isValid())
        for (const auto child : previousCore)
            if (! child.hasType ("EQUATOR_PRESET"))
                core.appendChild (child.createCopy(), nullptr);

    juce::MemoryOutputStream stream;
    // This four-byte marker and UUID precede the JUCE binary tree.
    stream.write (equator2StateHeader.data(), equator2StateHeader.size());
    stream.writeString (preset.getProperty ("uuid").toString());
    core.writeToStream (stream);
    return stream.getMemoryBlock();
}

void readPresetFields (const juce::ValueTree& preset,
                       std::map<std::string, std::string>& values)
{
    values["EQUATOR_PRESET.uuid"] =
        preset.getProperty ("uuid").toString().toStdString();

    for (const auto& child : preset)
        if (child.hasType ("PARAM"))
            values["PARAM." + child.getProperty ("id").toString().toStdString()
                   + ".value"] =
                child.getProperty ("value").toString().toStdString();

    const auto matrix = preset.getChildWithName ("MODMATRIX");
    if (matrix.isValid())
    {
        values["MODMATRIX.connection.count"] =
            std::to_string (matrix.getNumChildren());
        for (int connectionIndex = 0;
             connectionIndex < matrix.getNumChildren();
             ++connectionIndex)
        {
            const auto connection = matrix.getChild (connectionIndex);
            const auto prefix = "MODMATRIX.connection."
                + std::to_string (connectionIndex);
            if (connection.hasProperty ("source"))
                values[prefix + ".source"] =
                    connection.getProperty ("source").toString().toStdString();
            if (connection.hasProperty ("dest"))
                values[prefix + ".dest"] =
                    connection.getProperty ("dest").toString().toStdString();
            if (connection.hasProperty ("weight"))
                values[prefix + ".weight"] =
                    connection.getProperty ("weight").toString().toStdString();

            const auto curve = connection.getChildWithName ("CURVE_STATE");
            for (int nodeIndex = 0; nodeIndex < curve.getNumChildren(); ++nodeIndex)
            {
                const auto node = curve.getChild (nodeIndex);
                for (const auto* field : {"x", "y", "coef"})
                    if (node.hasProperty (field))
                        values[prefix + ".node." + std::to_string (nodeIndex)
                               + "." + field] =
                            node.getProperty (field).toString().toStdString();
            }
        }
    }

    const auto effectChain = preset.getChildWithName ("EFFECT_CHAIN");
    if (effectChain.isValid())
    {
        values["EFFECT_CHAIN.slot.count"] =
            std::to_string (effectChain.getNumChildren());
        for (int slotIndex = 0;
             slotIndex < effectChain.getNumChildren();
             ++slotIndex)
        {
            const auto slot = effectChain.getChild (slotIndex);
            const auto prefix =
                "EFFECT_CHAIN.slot." + std::to_string (slotIndex);
            if (slot.hasProperty ("categoryId"))
                values[prefix + ".categoryId"] =
                    slot.getProperty ("categoryId").toString().toStdString();
            if (slot.hasProperty ("modified"))
                values[prefix + ".modified"] =
                    slot.getProperty ("modified").toString().toStdString();
        }
    }

    const auto wavetable = preset.getChildWithName ("WAVETABlE");
    if (wavetable.isValid())
    {
        values["WAVETABlE.slot.count"] =
            std::to_string (wavetable.getNumChildren());
        for (int slotIndex = 0;
             slotIndex < wavetable.getNumChildren();
             ++slotIndex)
        {
            const auto slot = wavetable.getChild (slotIndex);
            const auto prefix =
                "WAVETABlE.slot." + std::to_string (slotIndex);
            if (slot.hasProperty ("id"))
                values[prefix + ".id"] =
                    slot.getProperty ("id").toString().toStdString();
            if (slot.hasProperty ("name"))
                values[prefix + ".name"] =
                    slot.getProperty ("name").toString().toStdString();
        }
    }

    for (int curve = 1; curve <= 4; ++curve)
    {
        const auto name = "KEYTRACKING" + std::to_string (curve);
        const auto block = preset.getChildWithName (juce::Identifier (name));
        if (! block.isValid())
            continue;
        if (block.hasProperty ("mode"))
            values[name + ".mode"] =
                block.getProperty ("mode").toString().toStdString();
        values[name + ".node.count"] =
            std::to_string (block.getNumChildren());
        for (int nodeIndex = 0;
             nodeIndex < block.getNumChildren();
             ++nodeIndex)
        {
            const auto node = block.getChild (nodeIndex);
            const auto prefix =
                name + ".node." + std::to_string (nodeIndex);
            if (node.hasProperty ("pitch"))
                values[prefix + ".pitch"] =
                    node.getProperty ("pitch").toString().toStdString();
            if (node.hasProperty ("amount"))
                values[prefix + ".amount"] =
                    node.getProperty ("amount").toString().toStdString();
        }
    }

    for (const auto* dimension : {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"})
        for (int instance = 0; instance < 4; ++instance)
        {
            const auto name = dimension + std::to_string (instance);
            const auto block = preset.getChildWithName (juce::Identifier (name));
            if (! block.isValid())
                continue;
            // An empty <CURVE_STATE/> and a missing CURVE_STATE both read back as zero nodes.
            const auto curve = block.getChildWithName ("CURVE_STATE");
            values[name + ".node.count"] = std::to_string (curve.getNumChildren());
            for (int nodeIndex = 0; nodeIndex < curve.getNumChildren(); ++nodeIndex)
            {
                const auto node = curve.getChild (nodeIndex);
                for (const auto* field : {"x", "y", "coef"})
                    if (node.hasProperty (field))
                        values[name + ".node." + std::to_string (nodeIndex)
                               + "." + field] =
                            node.getProperty (field).toString().toStdString();
            }
        }
}
} // namespace

PluginStateBlob PresetStateAdapter::build (
    const std::string_view presetBytes,
    const PluginStateBlob& currentState)
{
    if (presetBytes.empty())
        return fail ("Preset bytes are empty.");
    if (presetBytes.find ("<EQUATOR_PRESET ") == std::string_view::npos
        || presetBytes.find ("</EQUATOR_PRESET>") == std::string_view::npos)
        return fail (
            "Preset bytes do not contain an Equator preset document.");
    if (presetBytes.size()
        > static_cast<std::size_t> (std::numeric_limits<int>::max()))
        return fail ("Preset bytes are too large.");

    const auto presetXml = juce::XmlDocument::parse (juce::String::fromUTF8 (
        presetBytes.data(), static_cast<int> (presetBytes.size())));
    if (presetXml == nullptr || ! presetXml->hasTagName ("EQUATOR_PRESET"))
        return fail ("Preset bytes are not a readable Equator preset document.");
    const auto preset = juce::ValueTree::fromXml (*presetXml);

    DecodedState decoded;
    if (auto error = decode (currentState, decoded); ! error.empty())
        return fail (std::move (error));

    auto& player = decoded.player;
    auto graph = player.getChildWithName ("PluginGraph");
    if (! player.hasType ("RoliStudioPlayer") || ! graph.isValid())
        return fail ("Current plugin state has no plugin graph.");

    auto synthIndex = graph.indexOf (graph.getChildWithName ("Equator2"));
    if (synthIndex < 0)
        synthIndex = graph.indexOf (graph.getChildWithName ("Equator"));
    if (synthIndex < 0)
        return fail ("Current plugin state has no Equator node.");

    // Equator2 plays 2.x presets. The older Equator node does not.
    const auto oldNode = graph.getChild (synthIndex);
    juce::ValueTree node ("Equator2");
    node.copyPropertiesFrom (oldNode, nullptr);
    // Keep the graph node identity but remove a library preset identifier.
    node.removeProperty ("presetUid", nullptr);
    const auto previousCore = decodeEquator2State (oldNode);
    node.setProperty (
        "stateData",
        equator2State (preset, previousCore.core).toBase64Encoding(),
        nullptr);
    // Keep the node position so the plugin graph order and other nodes stay unchanged.
    graph.removeChild (synthIndex, nullptr);
    graph.addChild (node, synthIndex, nullptr);

    juce::MemoryOutputStream chunk;
    player.writeToStream (chunk);
    // Append the opaque bytes after the ValueTree because the plugin owns that tail.
    chunk.write (
        static_cast<const char*> (decoded.component.getData())
            + chunkOffset + decoded.treeSize,
        decoded.chunkSize - decoded.treeSize);

    juce::MemoryBlock newComponent (
        decoded.component.getData(), chunkOffset);
    newComponent.append (chunk.getData(), chunk.getDataSize());
    if (chunk.getDataSize()
        > std::numeric_limits<std::uint32_t>::max())
        return fail ("Plugin state chunk is too large.");
    writeBigEndian (
        newComponent,
        chunkSizeOffset,
        static_cast<std::uint32_t> (chunk.getDataSize()));
    writeBigEndian (
        newComponent,
        bankSizeOffset,
        static_cast<std::uint32_t> (
            newComponent.getSize() - bankSizeBase));

    const auto newXml =
        (decoded.hostXml.substring (0, decoded.componentStart)
         + newComponent.toBase64Encoding()
         + decoded.hostXml.substring (decoded.componentEnd))
            .toStdString();
    if (newXml.size()
        > std::numeric_limits<std::uint32_t>::max())
        return fail ("Plugin state XML is too large.");

    PluginStateBlob result;
    // The public state wrapper stores both length fields in little-endian byte order.
    result.bytes.resize (8 + newXml.size() + 1);
    auto* output = result.bytes.data();
    const auto xmlSize = static_cast<std::uint32_t> (newXml.size());
    for (std::size_t index = 0; index < 4; ++index)
    {
        output[index] = static_cast<std::byte> (
            (hostMagic >> (index * 8U)) & 0xFFU);
        output[index + 4] = static_cast<std::byte> (
            (xmlSize >> (index * 8U)) & 0xFFU);
    }
    std::memcpy (output + 8, newXml.data(), newXml.size());
    return result;
}

PluginStateBlob PresetStateAdapter::build (
    const solstice::preset::PresetDocument& preset,
    const PluginStateBlob& currentState)
{
    return build (*preset.bytes(), currentState);
}

LoadedPreset PresetStateAdapter::readLoadedPreset (
    const PluginStateBlob& state)
{
    DecodedState decoded;
    LoadedPreset result;
    if (auto error = decode (state, decoded); ! error.empty())
    {
        result.error = std::move (error);
        return result;
    }

    const auto graph = decoded.player.getChildWithName ("PluginGraph");
    if (! decoded.player.hasType ("RoliStudioPlayer") || ! graph.isValid())
    {
        result.error = "Current plugin state has no plugin graph.";
        return result;
    }

    const auto node = graph.getChildWithName ("Equator2");
    if (! node.isValid() || ! node.hasProperty ("stateData"))
        return result;

    const auto decodedCore = decodeEquator2State (node);
    if (! decodedCore.error.empty())
    {
        result.error = decodedCore.error;
        result.transient = decodedCore.transient;
        return result;
    }
    if (! decodedCore.core.isValid())
        return result;

    result.hasMpeConfiguration =
        decodedCore.core.getChildWithName ("MPEConfiguration").isValid();
    const auto preset = decodedCore.core.getChildWithName ("EQUATOR_PRESET");
    if (! preset.isValid())
        return result;

    result.uuid = preset
        .getProperty ("uuid")
        .toString()
        .toStdString();
    readPresetFields (preset, result.values);
    return result;
}

std::string PresetStateAdapter::loadedPresetUuid (
    const PluginStateBlob& state)
{
    return readLoadedPreset (state).uuid;
}
} // namespace solstice::host
