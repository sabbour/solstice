#include "SolsticeAudioProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new solstice::plugin::SolsticeAudioProcessor();
}
