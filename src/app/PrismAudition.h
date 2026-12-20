#pragma once

#include "PrismMatch.h"

#include "LivePreview.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace solstice::app {

class HostService;

/**
 * Sets the reference and the candidate to the same RMS level, so the A/B
 * compares sound and not loudness. The candidate gain stays between 1/8 and
 * 8. If a sample of either then goes above 0.98, both get the same lower gain.
 * Silent or invalid audio stays unchanged. A job worker can call it.
 */
void levelPrismAudition(PrismRenderAudio& reference, PrismRenderAudio& candidate);

/**
 * Makes one stereo preview clip at deviceRate from interleaved render audio.
 * A different rate uses Lagrange interpolation. A mono input plays on both
 * channels. Invalid audio or an invalid rate returns no clip. The message
 * thread or a worker can call it. Allocation can throw.
 */
[[nodiscard]] std::unique_ptr<host::LivePreviewClip> makePrismPreviewClip(
    const PrismRenderAudio& audio, double deviceRate);

/**
 * Returns the MIDI note of the first detected note of a match render, by start
 * time, or -1 without notes. Any thread can call it. It cannot fail.
 */
[[nodiscard]] int prismRootNote(const PrismRenderRequest& render) noexcept;

/** The longest note of a note audition: 2 seconds. A shorter first note keeps its length. */
inline constexpr double prismNoteAuditionMaximumSeconds = 2.0;
/** The shortest note of a note audition: 0.25 seconds. */
inline constexpr double prismNoteAuditionMinimumSeconds = 0.25;
/** The release time after the note of a note audition: 1 second. */
inline constexpr double prismNoteAuditionTailSeconds = 1.0;

/**
 * Makes the render request of one note audition from the render of a match.
 * The note starts at frame 0, semitones above the first detected note, and
 * keeps the length of that note between prismNoteAuditionMinimumSeconds and
 * prismNoteAuditionMaximumSeconds. The render adds
 * prismNoteAuditionTailSeconds for the release. The rate and seed are those of
 * the match. Without notes, with an invalid rate, or with a note outside MIDI
 * 0 to 127, the request has no frames. Any thread can call it. Allocation can
 * throw.
 */
[[nodiscard]] PrismRenderRequest makePrismNoteRequest(const PrismRenderRequest& render, int semitones);

/**
 * The output that plays PRISM audio for A/B. play starts audio at a frame of
 * the 48 kHz render and returns an error text, or an empty text. With loop,
 * the audio repeats from its first frame until stop. stop stops
 * it. status gives whether it plays and its frame in the 48 kHz render. The
 * PRISM controller calls the functions on the message thread. Tests give
 * fakes. Empty functions disable A/B.
 */
struct PrismAuditionOutput {
    std::function<std::string(const PrismRenderAudio&, std::size_t startFrame, bool loop)> play;
    std::function<void()> stop;
    std::function<host::LivePreviewStatus()> status;

    /** Any thread. Returns true when all three functions are set. */
    [[nodiscard]] bool ready() const noexcept { return play && stop && status; }
};

/**
 * Connects PRISM A/B to the live output of host. The live engine keeps its
 * notes while a clip plays, and the live sound comes back after it stops.
 * The host must outlive the returned functions. Message thread only.
 */
[[nodiscard]] PrismAuditionOutput makePrismAuditionOutput(HostService& host);

} // namespace solstice::app
