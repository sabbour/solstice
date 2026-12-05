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

/**
 * Returns true if the app can show the editor pages for an onboarding view model. Both
 * targets must be patched and both folders must be ready. A busy or failed state gives false.
 * Any thread can call this pure function. It cannot fail.
 */
bool canEnterEditor(const ui::OnboardingViewModel& viewModel);
} // namespace solstice::app
