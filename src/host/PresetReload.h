#pragma once

#include "HostSession.h"
#include "PresetStateAdapter.h"

#include <cstdint>
#include <string>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::host
{
inline constexpr int presetReloadPollIntervalMilliseconds = 250;
inline constexpr int presetReloadMaximumPolls = 80;
inline constexpr int presetReloadMaximumAttempts = 3;
inline constexpr int presetReloadFirstLoadSettlePolls = 24;

/**
 * One readback field mismatch. The struct owns all three strings.
 * Any thread can copy it. It has no failure state.
 */
struct PresetFieldMismatch
{
    std::string id;
    std::string expected;
    std::string readback;
};

/**
 * One reload action. The action owns its state and error text.
 * Any thread can copy an action. Each action has one reload revision.
 * Invalid operations produce the Failed kind and an error.
 */
struct PresetReloadAction
{
    enum class Kind
    {
        SetState,
        Poll,
        Done,
        Failed
    };

    Kind kind = Kind::Failed;
    std::uint64_t revision = 0;
    PluginStateBlob state;
    std::string error;
    std::vector<PresetFieldMismatch> mismatches;
};

/**
 * A pure reload state machine. One driver owns and advances the machine.
 * The driver calls it on the message thread. It does not retain the caller state.
 * start and onReadback return Failed for state decode or build errors.
 */
class PresetReload
{
public:
    using Action = PresetReloadAction;

    // The driver starts one revision and owns the returned state.
    // Build errors return Failed.
    [[nodiscard]] Action start (
        std::uint64_t revision,
        const solstice::preset::PresetDocument& preset,
        const PluginStateBlob& currentState,
        int settlePolls,
        std::vector<PresetReadbackField> expectedFields = {});

    // The driver sends each sequential state readback.
    // Non-transient decode errors return Failed.
    // Transient payload errors poll and retry like unsettled states.
    // An unsettled third attempt returns Done with mismatches when expected fields exist and the UUID matches, or Failed otherwise.
    [[nodiscard]] Action onReadback (
        const PluginStateBlob& readback);

private:
    Action buildState (const PluginStateBlob& currentState);

    std::uint64_t revision_ = 0;
    std::string presetBytes_;
    std::string expectedUuid_;
    std::string expectedVersion_;
    std::string expectedEngineNode_;
    std::vector<PresetReadbackField> expectedFields_;
    std::string lastTransientError_;
    int settlePolls_ = 0;
    int sequentialMatches_ = 0;
    int attempt_ = 0;
    int polls_ = 0;
};

/**
 * One blocking reload result. The result owns the final state.
 * The message thread receives it. Errors return an empty state.
 */
struct ReloadResult
{
    PluginStateBlob state;
    std::string error;

    // Any thread. This function returns true when the state exists and error is empty.
    [[nodiscard]] bool ok() const { return state.ok() && error.empty(); }
};

/**
 * Dispatches Windows messages on the calling thread for one duration.
 * This function blocks the JUCE message thread. It does not report failure.
 * The reload driver and probe call it.
 */
void pumpMessages (int milliseconds);

/**
 * Reloads a preset and dispatches Windows messages between polls.
 * This function blocks the calling JUCE message thread.
 * Tests and the VST3 probe call it. Errors return in error.
 */
[[nodiscard]] ReloadResult reloadBlocking (
    HostSession& session,
    const solstice::preset::PresetDocument& preset,
    int settlePolls,
    std::vector<PresetReadbackField> expectedFields = {});
} // namespace solstice::host
