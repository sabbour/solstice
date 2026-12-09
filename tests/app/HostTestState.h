#pragma once

// Host test data for the app tests. The functions return new values and keep no state. Call them on any thread.

#include "HostService.h"

#include <juce_data_structures/juce_data_structures.h>

namespace solstice::app::test
{
// A plugin state blob in the format of ROLI Studio Player. It has the Equator node, so a preset reload can start.
inline solstice::host::PluginStateBlob playerState()
{
    juce::ValueTree player("RoliStudioPlayer");
    juce::ValueTree graph("PluginGraph");
    graph.appendChild(
        juce::ValueTree("Equator")
            .setProperty("graphNodeId", 5, nullptr),
        nullptr);
    player.appendChild(graph, nullptr);

    juce::MemoryOutputStream chunk;
    player.writeToStream(chunk);
    chunk.writeString("tail");

    juce::MemoryOutputStream component;
    component.write("VstW", 4);
    component.writeIntBigEndian(8);
    component.writeIntBigEndian(1);
    component.writeIntBigEndian(0);
    component.write("CcnK", 4);
    component.writeIntBigEndian(
        static_cast<int>(0xB0 - 0x18 + chunk.getDataSize()));
    component.write("FBCh", 4);
    component.writeIntBigEndian(2);
    component.write("RSMe", 4);
    component.writeIntBigEndian(1);
    component.writeIntBigEndian(0);
    component.writeRepeatedByte(0, 128);
    component.writeIntBigEndian(static_cast<int>(chunk.getDataSize()));
    component.write(chunk.getData(), chunk.getDataSize());

    const auto xml =
        ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
         "<VST3PluginState><IComponent>"
         + component.getMemoryBlock().toBase64Encoding()
         + "</IComponent></VST3PluginState>")
            .toStdString();
    juce::MemoryOutputStream blob;
    blob.writeInt(0x21324356);
    blob.writeInt(static_cast<int>(xml.size()));
    blob.write(xml.data(), xml.size());
    blob.writeByte(0);

    const auto* data = static_cast<const std::byte*>(blob.getData());
    return {{data, data + blob.getDataSize()}, {}};
}

// The performance parameters of ROLI Studio Player: five macros and the volume.
inline solstice::host::ParameterResult performanceParameterList()
{
    return {{}, {
        {0, 659925057, "Synth Macro 1", 0.0F},
        {1, 659925058, "Synth Macro 2", 0.0F},
        {2, 659925059, "Synth Macro 3", 0.0F},
        {3, 659925060, "Synth Macro 4", 0.0F},
        {4, 659925061, "Synth Macro 5", 0.0F},
        {5, 1335647034, "Volume", 0.0F},
    }};
}
} // namespace solstice::app::test
