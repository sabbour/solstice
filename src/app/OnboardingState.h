#pragma once

#include "Setup.h"
#include "panels/OnboardingControls.h"
#include "panels/SoundpackModel.h"

#include <string>
#include <vector>

namespace solstice::app
{
/** First page selected by the protected pair-journal check. */
enum class StartupRoute
{
    Synth,
    Recovery,
    Error
};

/** Maps the pair-journal result to the first action. Any thread can call it. */
StartupRoute startupRoute(setup::PairJournalState journalState);

/**
 * Builds display data from one setup snapshot. The caller keeps the report during the call.
 * The returned model owns all strings. Any thread can call this pure function.
 * It performs no I/O. Allocation exceptions propagate.
 */
ui::OnboardingViewModel makeOnboardingViewModel(const setup::SetupReport& report);

/**
 * Returns true when both ROLI targets and both folders are ready. This checks
 * patch eligibility. Native editor launch uses startupRoute instead. A busy or failed state gives false.
 * Any thread can call this pure function. It cannot fail.
 */
bool canEnterEditor(const ui::OnboardingViewModel& viewModel);

/**
 * Returns the startup setup paths after the saved folder choices. A saved
 * setup.userPresets value replaces the preset folder. Solstice always uses the
 * resolved Soundpacks root, so a saved setup.soundpacks value from an older
 * version has no effect. The caller owns the copied settings. Any thread can
 * call this pure function. Allocation exceptions propagate.
 */
setup::SetupPaths applyStoredFolders(setup::SetupPaths paths, const juce::PropertySet& settings);

/**
 * Returns the read-only INSTALL patch badges for the EXE and the VST3, for
 * example "Studio Player EXE 1.4.1 patched". Any thread can call this pure
 * function. Allocation exceptions propagate.
 */
std::vector<ui::PatchBadge> makePatchBadges(const ui::OnboardingViewModel& viewModel);

/**
 * Returns the INSTALL Target error for the Soundpacks root row. A ready root
 * gives empty text. Any thread can call this pure function. Allocation
 * exceptions propagate.
 */
std::string soundpackRootError(const ui::OnboardingViewModel& viewModel);
} // namespace solstice::app
