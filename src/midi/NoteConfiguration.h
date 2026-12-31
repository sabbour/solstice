#pragma once

#include <array>

namespace solstice::midi
{
inline constexpr std::array<int, 20> bendRanges {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 24, 36, 48, 60, 72, 84, 96 };

/** MIDI input settings outside the preset. Any thread can copy and validate
    this value. Invalid channels or semitone ranges return false. */
struct NoteSettings
{
    int standardChannel = 0; // All
    int standardBend = 2;
    int memberBend = 48;
    int globalBend = 12;

    bool valid() const noexcept
    {
        const auto validRange = [](int value)
        {
            for (int range : bendRanges)
                if (value == range)
                    return true;
            return false;
        };
        return standardChannel >= 0 && standardChannel <= 16
            && validRange(standardBend) && validRange(memberBend) && validRange(globalBend);
    }
};

/** One editor layout. Any thread can copy the value without failure. */
struct NoteConfiguration
{
    bool enabled = true;
    bool upperZone = false;
    int memberChannels = 15;
    NoteSettings notes;

    bool operator!=(const NoteConfiguration& other) const noexcept
    {
        return enabled != other.enabled || upperZone != other.upperZone
            || memberChannels != other.memberChannels
            || notes.standardChannel != other.notes.standardChannel
            || notes.standardBend != other.notes.standardBend
            || notes.memberBend != other.notes.memberBend || notes.globalBend != other.notes.globalBend;
    }
};
}
