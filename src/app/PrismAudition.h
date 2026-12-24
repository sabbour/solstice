#pragma once

#include "PrismMatch.h"

#include "LivePreview.h"

#include <cstddef>
#include <filesystem>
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
 * it. status gives whether it plays and its frame in the render. seek and
 * pause change the audio that plays without a new copy. The source playback
 * of the PRISM page uses the same output. The
 * PRISM controller calls the functions on the message thread. Tests give
 * fakes. Empty functions disable A/B.
 */
struct PrismAuditionOutput {
    std::function<std::string(const PrismRenderAudio&, std::size_t startFrame, bool loop)> play;
    std::function<void()> stop;
    std::function<host::LivePreviewStatus()> status;
    /** Moves the audio that plays to a frame of its render. Empty means that the source cannot seek in place. */
    std::function<void(std::size_t frame)> seek;
    /** Pauses or continues the audio that plays. status stays playing while it is paused. Empty means no pause. */
    std::function<void(bool paused)> pause;

    /** Any thread. Returns true when play, stop, and status are set. */
    [[nodiscard]] bool ready() const noexcept { return play && stop && status; }
};

/**
 * Reads one cached source WAV file as interleaved audio at its own rate, so
 * the PRISM page can play the whole source. A job worker can call it. The
 * file is only read. A missing or unreadable file, a file without frames, or
 * a cancel returns audio with an error. Allocation can throw.
 */
[[nodiscard]] PrismRenderAudio readPrismSourceAudio(const std::filesystem::path& path,
                                                    const std::function<bool()>& cancelled = {});

/**
 * Connects PRISM A/B to the live output of host. The live engine keeps its
 * notes while a clip plays, and the live sound comes back after it stops.
 * The host must outlive the returned functions. Message thread only.
 */
[[nodiscard]] PrismAuditionOutput makePrismAuditionOutput(HostService& host);

} // namespace solstice::app
