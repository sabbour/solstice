#pragma once

#include "Setup.h"
#include "panels/OnboardingControls.h"

namespace solstice::app
{
/**
 * Builds display data from one setup snapshot. The caller keeps the report during the call.
 * The returned model owns all strings. Any thread can call this pure function.
 * It performs no I/O. Allocation exceptions propagate.
 */
ui::OnboardingViewModel makeOnboardingViewModel(const setup::SetupReport& report);
} // namespace solstice::app
