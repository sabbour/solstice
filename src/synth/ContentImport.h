#pragma once

#include <filesystem>
#include <string>

namespace solstice::synth
{
/**
 * The result of one user content import. On success, id is the stored preset ID: 32 hexadecimal digits for a
 * wavetable, or the hyphenated UUID for a sample set. file is the new .equatorwavetable or .roliinstrument file.
 * On failure, message tells the user why, and no file stays on disk. Plain data. Any thread can copy it.
 */
struct ContentImportResult
{
    bool ok { false };
    std::string message;
    std::string id;
    std::string name;
    std::filesystem::path file;
};

/**
 * Converts one WAV, AIFF, or FLAC file into a user wavetable in folder. A file of 2048 frames or less becomes one
 * cycle, resampled to 2048 frames. A longer file must hold whole cycles of 2048 frames, up to 256 cycles. The
 * channels are mixed to mono. The new file is folder\<name>.equatorwavetable with category "User" and a new ID.
 * An existing file name gets a number suffix, so no file is replaced.
 * Call it off the audio thread. It creates folder if it is missing. Allocation can throw an exception.
 */
ContentImportResult importUserWavetable(const std::filesystem::path& audio, const std::filesystem::path& folder);

/**
 * Converts one WAV, AIFF, or FLAC file into a user sample set in folder: folder\<name>\<name>.roliinstrument with one
 * Region over all keys, rooted at C3 (MIDI note 60), and folder\<name>\<name>.roliaudio with the audio. The set gets
 * a new ID. An existing folder name gets a number suffix, so no file is replaced.
 * Call it off the audio thread. It creates folder if it is missing. Allocation can throw an exception.
 */
ContentImportResult importUserSample(const std::filesystem::path& audio, const std::filesystem::path& folder);
} // namespace solstice::synth
