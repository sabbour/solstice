#include <doctest/doctest.h>

#include "SolsticeVST3Path.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <cmath>
#include <set>
#include <string>

TEST_CASE("VST3 host loads Solstice and renders MIDI")
{
    juce::ScopedJuceInitialiser_GUI initialiseJuce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    format.findAllTypesForFile (
        descriptions, juce::String (solsticeVst3Path));
    REQUIRE(descriptions.size() == 1);
    CHECK(descriptions[0]->name == "Solstice");
    CHECK(descriptions[0]->isInstrument);

    juce::String error;
    auto instance = format.createInstanceFromDescription (
        *descriptions[0], 48000.0, 2048, error);
    REQUIRE_MESSAGE(instance != nullptr, error.toStdString());
    CHECK(instance->getTotalNumOutputChannels() == 2);
    std::set<std::string> names;
    for (const auto* parameter : instance->getParameters())
        names.insert (parameter->getName (128).toStdString());
    for (const auto* name : {
             "Macro 1", "Macro 2", "Macro 3", "X", "Y", "Master"})
        CHECK(names.count (name) == 1);

    instance->prepareToPlay (48000.0, 2048);
    juce::AudioBuffer<float> audio (2, 2048);
    juce::MidiBuffer midi;
    midi.addEvent (
        juce::MidiMessage::noteOn (2, 60, 100.0F), 512);
    midi.addEvent (
        juce::MidiMessage::noteOff (2, 60, 100.0F), 1536);
    instance->processBlock (audio, midi);

    double peak = 0.0;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        peak = std::max (
            peak,
            static_cast<double> (
                audio.getMagnitude (channel, 0, audio.getNumSamples())));
    CHECK(peak > 0.000001);
}
