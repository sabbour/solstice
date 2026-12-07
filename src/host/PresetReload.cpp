#include "PresetReload.h"

#include "Preset.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include <windows.h>

namespace solstice::host
{
namespace
{
constexpr double rawTolerance = 1e-6;

PresetReloadAction failedAction (const std::uint64_t revision,
                                 std::string error)
{
    return {PresetReloadAction::Kind::Failed,
            revision,
            {},
            std::move (error)};
}

bool fieldMatches (const PresetReadbackField& expected,
                   const std::string& readback)
{
    if (expected.rawValue.empty() || readback.empty())
        return false;

    if (expected.scale == 1.0)
        return readback == expected.rawValue;

    char* writtenEnd = nullptr;
    char* readEnd = nullptr;
    const auto written = std::strtod (expected.rawValue.c_str(), &writtenEnd);
    const auto read = std::strtod (readback.c_str(), &readEnd);
    if (writtenEnd != expected.rawValue.c_str() + expected.rawValue.size()
        || readEnd != readback.c_str() + readback.size())
        return false;
    const auto scaled = written * expected.scale;
    return std::isfinite (expected.scale)
        && std::isfinite (written)
        && std::isfinite (read)
        && std::abs (read - scaled)
            <= rawTolerance * std::max ({1.0, std::abs (read), std::abs (scaled)});
}

} // namespace

void pumpMessages (const int milliseconds)
{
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
    expectedFields_ = std::move (expectedFields);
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
    if (! loaded.error.empty())
        return failedAction (revision_, loaded.error);

    ++polls_;
    const auto fieldsMatch = std::all_of (
        expectedFields_.begin(),
        expectedFields_.end(),
        [&loaded] (const PresetReadbackField& expected)
        {
            const auto field = loaded.values.find (expected.id);
            return field != loaded.values.end()
                && fieldMatches (expected, field->second);
        });
    if (loaded.uuid == expectedUuid_ && fieldsMatch)
    {
        ++sequentialMatches_;
        if (sequentialMatches_ >= settlePolls_ + 1)
            return {PresetReloadAction::Kind::Done,
                    revision_,
                    readback,
                    {}};
    }
    else
    {
        sequentialMatches_ = 0;
    }

    if (polls_ < presetReloadMaximumPolls)
        return {PresetReloadAction::Kind::Poll,
                revision_,
                {},
                {}};

    if (attempt_ >= presetReloadMaximumAttempts)
        return failedAction (
            revision_, "The plugin did not keep the preset state.");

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
