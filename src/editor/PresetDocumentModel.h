#pragma once

#include "PresetSession.h"

#include "components/HelpModel.h"
#include "shell/AppShell.h"

#include <optional>

namespace solstice::editor
{
/**
 * Makes the top bar and preset banner model for the current preset of a
 * session. name is the preset name for the top bar.
 *
 * A factory preset in version 2.0.11 gets a banner with the Information tone.
 * The banner tells the user that Save replaces the factory file and that Save
 * As keeps the original. A play-only preset gets a banner with the Warning
 * tone. A user preset that accepts edits gets no banner. The banner text names the
 * source, the collection, and the version, for example
 * "Equator2 Factory · Equator2 Fundamental · version 2.0.11". The notice of
 * presetNotice goes to the help of both Save As buttons.
 *
 * When engine is in the Error state with presetBlocked, the banner has the
 * Error tone, the text "Failed to load " and the name, and the engine detail
 * as the reason. This banner replaces the source banner, because the previous
 * sound continues and the selected preset is not heard.
 *
 * The caller owns the returned value. Call it on the message thread, because
 * the session belongs to that thread. It reads only session state and cannot
 * fail. Allocation can throw an exception.
 */
ui::DocumentModel documentModel(const PresetSession& session, juce::String name,
                                const ui::HostStatusModel& engine = {});

/**
 * Returns the reason why the current preset of a session accepts no edits,
 * and the next action. A play-only preset gives a PlayOnly notice. An
 * editable preset, which includes a factory preset in version 2.0.11, gives no
 * notice. The editor controls, the page help, and the Save As help use the
 * same notice.
 *
 * Call it on the message thread, because the session belongs to that thread.
 * It reads only session state and cannot fail. Allocation can throw an
 * exception.
 */
std::optional<ui::HelpNotice> presetNotice(const PresetSession& session);
} // namespace solstice::editor
