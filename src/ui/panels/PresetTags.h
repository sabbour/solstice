#pragma once

#include <array>
#include <cstddef>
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

/** One tag group: its caption and its labels in chip order. */
struct Group
{
    std::string_view name;
    const std::string_view* labels;
    std::size_t count;
};

/** SOURCE, INSTRUMENT, ARTICULATION, and TIMBRE, in the order of the browser and SAVE AS. */
inline constexpr std::array<Group, 4> groups { {
    { "SOURCE", source.data(), source.size() },
    { "INSTRUMENT", instrument.data(), instrument.size() },
    { "ARTICULATION", articulation.data(), articulation.size() },
    { "TIMBRE", timbre.data(), timbre.size() },
} };
} // namespace solstice::ui::preset_tags
