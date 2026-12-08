#pragma once

#include "panels/RoutingPage.h"

namespace solstice::gallery::editor
{
/**
 * Sends the ROUTING fixture of mock 02 to the page. Source 1 plays and is
 * the selected SYNTH source. The other sources and Filter 2 are off. The
 * Filter 1 output to FX 1 has a modulation connection, so it shows the
 * modulation ring. The page keeps its callbacks. Call it on the JUCE message
 * thread. Allocation can throw an exception.
 */
void applyRoutingFixture(ui::RoutingPage& page);
} // namespace solstice::gallery::editor
