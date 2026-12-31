#pragma once

#include "HostSession.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdint>
#include <memory>
#include <string>

namespace differential
{
// Both reference probes borrow the session on the message thread. Each state
// owns its wrapper and core. A nonempty error means the operation failed.
struct Equator2ReferenceState
{
    std::unique_ptr<juce::XmlElement> wrapper;
    juce::ValueTree core;

    std::string read (solstice::host::HostSession& session)
    {
        const auto state = session.getState();
        if (! state.ok())
            return state.error;
        wrapper = juce::AudioProcessor::getXmlFromBinary (
            state.bytes.data(), static_cast<int> (state.bytes.size()));
        if (wrapper == nullptr)
            return "The Equator2 state wrapper is invalid.";
        const auto* component = wrapper->getChildByName ("IComponent");
        if (component == nullptr)
            return "The Equator2 state has no IComponent.";
        juce::MemoryBlock data;
        if (! data.fromBase64Encoding (component->getAllSubText()) || data.getSize() <= 4)
            return "The Equator2 component payload is invalid.";
        juce::MemoryInputStream stream (data, false);
        if (static_cast<std::uint32_t> (stream.readInt()) != coreMarker)
            return "Equator2 VST3 component state has an unknown layout.";
        stream.readString();
        core = juce::ValueTree::readFromStream (stream);
        if (! core.hasType ("Eq2CoreState"))
            return "The Equator2 core state type changed.";
        return {};
    }

    std::string apply (solstice::host::HostSession& session, const juce::ValueTree& requested)
    {
        const auto previous = core.getChildWithName ("EQUATOR_PRESET");
        if (! previous.isValid())
            return "The Equator2 state has no preset.";
        const auto index = core.indexOf (previous);
        core.removeChild (index, nullptr);
        core.addChild (requested, index, nullptr);
        core.setProperty ("modified", false, nullptr);
        juce::MemoryOutputStream component;
        component.writeInt (static_cast<int> (coreMarker));
        component.writeString (requested.getProperty ("uuid").toString());
        core.writeToStream (component);
        auto* node = wrapper->getChildByName ("IComponent");
        node->deleteAllChildElements();
        node->addTextElement (component.getMemoryBlock().toBase64Encoding());
        juce::MemoryBlock wrapped;
        juce::AudioProcessor::copyXmlToBinary (*wrapper, wrapped);
        solstice::host::PluginStateBlob blob;
        const auto* start = static_cast<const std::byte*> (wrapped.getData());
        blob.bytes.assign (start, start + wrapped.getSize());
        return session.setState (blob).error;
    }

private:
    static constexpr auto coreMarker = 0xFF470020U;
};
} // namespace differential
