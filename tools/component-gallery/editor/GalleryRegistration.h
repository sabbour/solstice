#pragma once

#include "GallerySection.h"

#include <vector>

namespace solstice::gallery::editor
{
// Each slice of docs/design/equator2-replica.md owns one function and its file in this folder. The function adds the
// sections and fixtures of that slice to the list. gallerySections calls the functions in this order, after the
// existing sections. The gallery app and the snapshot and contract tests read the same list. An empty function has no
// effect. Call each function on the JUCE message thread. Allocation can throw an exception.

/** Slice N: shared selection and cross-panel actions. */
void addPanelStateSections(std::vector<SectionEntry>& sections);
/** Slice C: top bar and app commands. */
void addTopBarSections(std::vector<SectionEntry>& sections);
/** Slice D: SYNTH. */
void addSynthSections(std::vector<SectionEntry>& sections);
/** Slice E: ROUTING. */
void addRoutingSections(std::vector<SectionEntry>& sections);
/** Slice F: EFFECTS. */
void addEffectsSections(std::vector<SectionEntry>& sections);
/** Slice G: lower workspace. */
void addWorkspaceSections(std::vector<SectionEntry>& sections);
/** Slice H: GLOBAL modal. */
void addGlobalSections(std::vector<SectionEntry>& sections);
/** Slice I: modulation pop-up. */
void addModulationPopupSections(std::vector<SectionEntry>& sections);
/** Slice J: shared gestures and choice labels. */
void addGesturesSections(std::vector<SectionEntry>& sections);
/** Slice K: unsaved navigation. */
void addUnsavedSections(std::vector<SectionEntry>& sections);
/** Slice L: preset browser. */
void addPresetBrowserSections(std::vector<SectionEntry>& sections);
/** Slice M: SAVE AS. */
void addSaveAsSections(std::vector<SectionEntry>& sections);
/** #63 Slice B: help fixtures from docs/design/help-and-tooltips.md. */
void addHelpSections(std::vector<SectionEntry>& sections);
} // namespace solstice::gallery::editor