#pragma once

#include "PrismCache.h"
#include "PrismNoteAnalysis.h"
#include "PrismSeparationInput.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

enum class PrismStemChoiceStatus
{
    // The chosen stem has the largest share of the energy at the stable pitches of the clip.
    Measured,
    // The clip has no stable pitch or no stem has energy at it, so the choice is Other, or Keys for DeFormer.
    Estimate,
    // The choice could not run. The user selects a stem.
    Unavailable,
    Cancelled
};

/** The index of Other in prismStemNames. PRISM uses it when the clip has no stable pitch. */
inline constexpr std::size_t prismEstimateStem = 2;

/**
 * Returns the index of the stem that PRISM chooses without pitch evidence: the
 * stem file other.wav, then keys.wav, then the first stem. Any thread can call
 * it. It reads only the paths.
 */
[[nodiscard]] std::size_t prismEstimateStemIndex(const std::vector<std::filesystem::path>& stems);

/** The shortest mix note that counts as stable pitch evidence. */
inline constexpr double prismMinimumStableNoteSeconds = 0.05;

/**
 * The automatic stem choice of one clip. The caller owns the value. Any thread
 * can read it. stem is an index in the stem list of the clip and is valid for
 * Measured and Estimate. share holds the mean part of the band energy that
 * each stem has at one clip pitch, and decides the choice. energy holds the
 * mean energy of each stem at the clip pitches. Both are in stem order.
 * pitchFrames is the number of analysis frames with stable pitch evidence.
 */
struct PrismStemChoice
{
    PrismStemChoiceStatus status = PrismStemChoiceStatus::Unavailable;
    std::size_t stem = prismEstimateStem;
    std::vector<double> share;
    std::vector<double> energy;
    std::size_t pitchFrames = 0;
    std::string error;
};

/**
 * Chooses the stem with the largest share of the energy near the stable
 * pitches of the clip.
 *
 * A job worker can call this function. The stem files are only read. pitches
 * are the notes of the source mix in clip seconds. A note shorter than
 * prismMinimumStableNoteSeconds is not evidence. The function measures each
 * channel of each stem in Hann windows, takes the energy within a quarter
 * tone of each active pitch, and averages the channels. A pitch in opposite
 * polarity on two channels therefore keeps its energy. Each active pitch of a
 * window gives one vote, and the stems share it by their part of the band
 * energy. The stem with the highest mean share wins, so one loud low pitch,
 * such as a kick, cannot outweigh the other pitches of the clip. Only windows
 * with stable pitch evidence count. With no evidence, or no stem energy at
 * the pitches, the result is the stem of prismEstimateStemIndex as an
 * Estimate. A stem that cannot be read returns Unavailable, and a cancel
 * returns Cancelled.
 */
[[nodiscard]] PrismStemChoice choosePrismStem(
    const std::vector<std::filesystem::path>& stems,
    const std::vector<PrismNote>& pitches,
    const std::function<bool()>& cancelled = {});

/**
 * Finds the pitches of one clip in the source mix, then calls choosePrismStem.
 *
 * A job worker can call this function. The cache must outlive the call. It
 * decodes the clip with preparePrismSeparationInput, publishes the clip mix
 * as a WAV file below the clip folder of the source, and gives it to analyze,
 * which is the note analyzer of the app. The cache keeps the mix and its
 * notes, so a second call for the same clip reuses them. Decode, analysis, and
 * cache failures return Unavailable with the reason. A cancel returns Cancelled.
 */
[[nodiscard]] PrismStemChoice choosePrismStemForClip(
    PrismCache& cache,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::vector<std::filesystem::path>& stems,
    const std::function<PrismNoteAnalysisResult(PrismCache&, std::string_view, const PrismNoteAnalysisInput&,
                                                const std::function<bool()>&)>& analyze,
    const std::function<bool()>& cancelled = {},
    PrismNoteModel model = PrismNoteModel::Large);

} // namespace solstice::app
