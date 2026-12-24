#pragma once

#include "panels/SynthPage.h"

#include <vector>

namespace solstice::gallery::editor
{
/** The SYNTH states of the gallery fixtures. */
enum class SynthState
{
    ExpandedWavetable, // Source 1 is expanded, as in mock 01
    ExpandedNoise,     // Source 6 is a Noise source, as in mock 13
    ExpandedSampler,   // Source 4 is a Sampler source with its stored fields, as in mock 13
    ExpandedGranular,  // Source 3 is a Granular source with the Equator2 columns, as in mock 13b
    Analyzer           // no source is selected, as in mock 59
};

/** One SYNTH fixture: the snapshot stem and the state. Plain data with static text. */
struct SynthFixture
{
    const char* name;
    SynthState state;
};

/**
 * Returns the SYNTH fixtures in snapshot order. The first one is the default
 * page. The list has static lifetime. Call it on any thread. It cannot fail.
 */
const std::vector<SynthFixture>& synthFixtures();

/**
 * Returns a fixed analyzer snapshot: a mixed waveform and a spectrum with a
 * low peak. It is drawn fixture data, not audio. Any thread can call it.
 * Allocation can throw an exception.
 */
ui::AnalyzerSnapshot analyzerFixture();

/**
 * Sends the fixture model of a state to the page and selects its source. The
 * page keeps its callbacks. Call it on the JUCE message thread. Allocation can
 * throw an exception.
 */
void applySynthFixture(ui::SynthPage& page, SynthState state);
} // namespace solstice::gallery::editor
