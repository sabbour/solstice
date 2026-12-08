#pragma once

#include <array>
#include <string_view>

/**
 * The tag labels of the preset browser and SAVE AS, in the chip order of the
 * filter and tag contract in docs/specs/EDITOR_UI.md. The labels are static
 * data. Any thread can read them. They cannot fail.
 */
namespace solstice::ui::preset_tags
{
inline constexpr std::array<std::string_view, 7> source { "Acoustic", "Analog",   "Digital",  "Electric",
                                                          "Granular", "Hybrid", "Wavetable" };

inline constexpr std::array<std::string_view, 23> instrument {
    "Bass",       "Bells", "Brass", "Combination", "Drums", "Effect", "Guitar", "Keys",
    "Lead",       "Mallet", "Orchestral", "Organ", "Pad",  "Percussion", "Piano", "Pluck",
    "Split",      "Strings", "Synth", "Texture", "Vocal", "Woodwind", "Uncategorized"
};

inline constexpr std::array<std::string_view, 17> articulation {
    "Absolute Slide", "Attack", "Bow",         "Breath", "Chord",  "Complex",   "Glitch",    "Layered", "Motion",
    "Percussive",     "Plucked", "Sharp", "Soft Attack", "Struck", "Sustained", "Tempo-Sync", "Unison"
};

inline constexpr std::array<std::string_view, 26> timbre {
    "Aggressive", "Airy",    "Ambient", "Atmospheric", "Bright", "Buzzy",    "Cold",    "Complex", "Dark",
    "Detuned",    "Dissonant", "Distorted", "Ethnic", "Fat",     "Formant",  "Glassy",  "Membrane", "Metallic",
    "Noisy",      "Resonant", "Rich",    "Sharp",       "Soft",   "Vintage",  "Warm",    "Wood"
};
} // namespace solstice::ui::preset_tags
