#pragma once

#include "PerformanceConfig.h"
#include "panels/AudioMidiSettings.h"

#include <optional>

namespace solstice::editor
{
/**
 * Returns the selector view of a stored native tuning. The caller sets
 * availability. Any thread can call it. Allocation can throw an exception.
 */
inline ui::TuningModel tuningModel(const synth::TuningSettings& settings)
{
    ui::TuningModel model;
    model.mode = static_cast<ui::TuningModeChoice>(settings.mode);
    model.profile = static_cast<int>(settings.profile);
    model.tonic = settings.tonic;
    return model;
}

/**
 * Returns the tuning after one TuningMode, MaqamProfile, or MaqamTonic action.
 * A mode change keeps the profile and tonic. Another action kind or an index
 * out of range gives no value. Any thread can call it. It cannot fail.
 */
inline std::optional<synth::TuningSettings> applyTuningAction(const synth::TuningSettings& current,
                                                              const ui::AudioMidiAction& action) noexcept
{
    auto mode = current.mode;
    auto profile = current.profile;
    auto tonic = current.tonic;
    switch (action.kind)
    {
        case ui::AudioMidiAction::Kind::TuningMode:
            if (action.index < 0 || action.index > static_cast<int>(synth::TuningMode::Maqam))
                return std::nullopt;
            mode = static_cast<synth::TuningMode>(action.index);
            break;
        case ui::AudioMidiAction::Kind::MaqamProfile:
            if (action.index < 0 || action.index > static_cast<int>(synth::MaqamProfile::BayatiNahawand))
                return std::nullopt;
            profile = static_cast<synth::MaqamProfile>(action.index);
            break;
        case ui::AudioMidiAction::Kind::MaqamTonic:
            if (action.index < 0 || action.index > 11)
                return std::nullopt;
            tonic = action.index;
            break;
        default:
            return std::nullopt;
    }
    return synth::makeTuningSettings(mode, profile, tonic);
}
} // namespace solstice::editor
