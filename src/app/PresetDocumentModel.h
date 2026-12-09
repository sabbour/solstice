#pragma once

#include "PresetSession.h"

#include "shell/AppShell.h"

namespace solstice::app
{
/**
 * Makes the top bar and preset banner model for the current preset of a
 * session. name is the preset name for the top bar.
 *
 * A factory preset in version 2.0.11 gets a banner with the Information tone
 * and Save As. A play-only preset gets a banner with the Warning tone and no
 * Save As. An editable preset gets no banner. The banner text names the
 * source, the collection, and the version, for example
 * "Equator2 Factory · Equator2 Fundamental · version 2.0.11".
 *
 * The caller owns the returned value. Call it on the message thread, because
 * the session belongs to that thread. It reads only session state and cannot
 * fail. Allocation can throw an exception.
 */
ui::DocumentModel documentModel(const PresetSession& session, juce::String name);
} // namespace solstice::app
