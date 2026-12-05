#pragma once

#include "components/Toggle.h"

namespace solstice::ui
{
/**
 * Two-state value control drawn as a checkbox. It has the Toggle contracts:
 * its parent owns it, every call is on the JUCE message thread, and it
 * cannot fail.
 */
class Checkbox final : public Toggle
{
public:
    /** Construction cannot fail. */
    Checkbox() : Toggle(Style::Checkbox) {}
};
} // namespace solstice::ui
