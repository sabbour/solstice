#include "PresetReload.h"

#include "Preset.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <juce_events/juce_events.h>
#include <chrono>
#include <thread>
#endif

namespace solstice::host
{
namespace
{
constexpr double relativeTolerance = 1e-5;
constexpr double absoluteTolerance = 1e-6;

PresetReloadAction failedAction (const std::uint64_t revision,
                                 std::string error)
{
    return {PresetReloadAction::Kind::Failed,
            revision,
            {},
            std::move (error),
            {}};
}

bool fieldMatches (const PresetReadbackField& expected,
                   const std::string& readback)
{
    if (expected.rawValue.empty() || readback.empty())
        return false;

    char* writtenEnd = nullptr;
    char* readEnd = nullptr;
    const auto written = std::strtod (expected.rawValue.c_str(), &writtenEnd);
    const auto read = std::strtod (readback.c_str(), &readEnd);
    if (writtenEnd == expected.rawValue.c_str() + expected.rawValue.size()
        && readEnd == readback.c_str() + readback.size()
        && std::isfinite (expected.scale)
        && std::isfinite (written)
        && std::isfinite (read))
    {
        const auto scaled = written * expected.scale;
        const auto tolerance = std::max (
            absoluteTolerance,
            relativeTolerance * std::max (std::abs (read), std::abs (scaled)));
        return std::abs (read - scaled) <= tolerance;
    }

    return readback == expected.rawValue;
}

bool versionMatches (
    const std::string& expected, const std::string& readback)
{
    if (expected == readback)
        return true;
    // Studio Player rewrites the 2.0.11 document version during load.
    return expected == "2.0.11" && readback == "2.0.16";
}

} // namespace

void pumpMessages (const int milliseconds)
{
#ifdef _WIN32
    const auto end =
        GetTickCount64() + static_cast<ULONGLONG> (std::max (0, milliseconds));
    while (GetTickCount64() < end)
    {
        MSG message {};
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage (&message);
            DispatchMessageW (&message);
        }
        Sleep (5);
    }
#else
    const auto duration = std::max (0, milliseconds);
    std::this_thread::sleep_for (std::chrono::milliseconds (duration));
#endif
}

PresetReloadAction PresetReload::start (
    const std::uint64_t revision,
    const solstice::preset::PresetDocument& preset,
    const PluginStateBlob& currentState,
    const int settlePolls,
    std::vector<PresetReadbackField> expectedFields)
{
    revision_ = revision;
    presetBytes_ = *preset.bytes();
    expectedUuid_ = preset.uuid().value;
    expectedVersion_ = preset.version().value;
    expectedEngineNode_ = expectedVersion_.size() >= 2
            && expectedVersion_[0] == '1' && expectedVersion_[1] == '.'
        ? "Equator" : "Equator2";
    expectedFields_ = std::move (expectedFields);
    lastTransientError_.clear();
    settlePolls_ = std::max (0, settlePolls);
    sequentialMatches_ = 0;
    attempt_ = 1;
    polls_ = 0;
    return buildState (currentState);
}

PresetReloadAction PresetReload::buildState (
    const PluginStateBlob& currentState)
{
    const auto state =
        PresetStateAdapter::build (presetBytes_, currentState);
    if (! state.ok())
        return failedAction (revision_, state.error);
    return {PresetReloadAction::Kind::SetState,
            revision_,
            state,
            {}};
}

PresetReloadAction PresetReload::onReadback (
    const PluginStateBlob& readback)
{
    const auto loaded = PresetStateAdapter::readLoadedPreset (readback);
    if (! loaded.error.empty() && ! loaded.transient)
        return failedAction (revision_, loaded.error);

    ++polls_;
    std::vector<PresetFieldMismatch> mismatches;
    if (loaded.error.empty())
    {
        lastTransientError_.clear();
        for (const auto& expected : expectedFields_)
        {
            const auto field = loaded.values.find (expected.id);
            const auto readbackValue =
                field != loaded.values.end() ? field->second : std::string {};
            if (field == loaded.values.end()
                || ! fieldMatches (expected, readbackValue))
            {
                mismatches.push_back (
                    {expected.id, expected.rawValue, readbackValue});
            }
        }

        if (loaded.engineNode == expectedEngineNode_
            && loaded.uuid == expectedUuid_
            && versionMatches (expectedVersion_, loaded.version)
            && mismatches.empty())
        {
            ++sequentialMatches_;
            if (sequentialMatches_ >= settlePolls_ + 1)
                return {PresetReloadAction::Kind::Done,
                        revision_,
                        readback,
                        {},
                        {}};
        }
        else
        {
            sequentialMatches_ = 0;
        }
    }
    else
    {
        lastTransientError_ = loaded.error;
        sequentialMatches_ = 0;
    }

    if (polls_ < presetReloadMaximumPolls)
        return {PresetReloadAction::Kind::Poll,
                revision_,
                {},
                {},
                {}};

    if (attempt_ >= presetReloadMaximumAttempts)
    {
        if (loaded.error.empty()
            && ! expectedFields_.empty()
            && loaded.engineNode == expectedEngineNode_
            && loaded.uuid == expectedUuid_
            && versionMatches (expectedVersion_, loaded.version))
        {
            return {PresetReloadAction::Kind::Done,
                    revision_,
                    readback,
                    {},
                    std::move (mismatches)};
        }

        if (! lastTransientError_.empty())
            return failedAction (
                revision_,
                "The plugin did not keep the preset state. Last error: "
                    + lastTransientError_);

        return failedAction (
            revision_, "The plugin did not keep the preset state.");
    }

    ++attempt_;
    polls_ = 0;
    sequentialMatches_ = 0;
    return buildState (readback);
}

ReloadResult reloadBlocking (
    HostSession& session,
    const solstice::preset::PresetDocument& preset,
    const int settlePolls,
    std::vector<PresetReadbackField> expectedFields)
{
    const auto currentState = session.getState();
    if (! currentState.ok())
        return {{}, currentState.error};

    PresetReload reload;
    auto action = reload.start (
        1, preset, currentState, settlePolls, std::move (expectedFields));
    while (true)
    {
        switch (action.kind)
        {
        case PresetReloadAction::Kind::SetState:
            if (const auto result = session.setState (action.state);
                ! result.ok())
                return {{}, result.error};
            break;
        case PresetReloadAction::Kind::Poll:
            break;
        case PresetReloadAction::Kind::Done:
            if (! action.mismatches.empty())
            {
                const auto& first = action.mismatches.front();
                return {
                    {},
                    "The plugin did not keep field " + first.id
                        + ". Expected " + first.expected
                        + ", got " + first.readback + "."};
            }
            return {action.state, {}};
        case PresetReloadAction::Kind::Failed:
            return {{}, action.error};
        }

        pumpMessages (presetReloadPollIntervalMilliseconds);
        const auto readback = session.getState();
        if (! readback.ok())
            return {{}, readback.error};
        action = reload.onReadback (readback);
    }
}
} // namespace solstice::host
