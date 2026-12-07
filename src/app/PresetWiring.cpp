#include "PresetWiring.h"

#include "schema/ControlValue.h"
#include "panels/SchemaControls.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace solstice::app
{
namespace
{
bool stores(ui::ControlGesture gesture)
{
    return gesture == ui::ControlGesture::Commit
        || gesture == ui::ControlGesture::Reset;
}

std::string resultError(const PresetSessionResult& result)
{
    if (! result.error.empty())
        return result.error;
    return result.diagnostics.empty()
        ? std::string {}
        : result.diagnostics.front().message;
}

std::string planError(const preset::PlanResult& plan)
{
    return plan.diagnostics.empty()
        ? std::string {}
        : plan.diagnostics.front().message;
}

bool noOp(const preset::PlanResult& plan)
{
    return std::all_of(
        plan.plan.edits.begin(), plan.plan.edits.end(),
        [](const preset::Edit& edit)
        {
            return edit.expectedOriginal == edit.replacement;
        });
}

std::vector<host::PresetReadbackField> readbackFields(
    const preset::PlanResult& plan)
{
    std::vector<host::PresetReadbackField> fields;
    for (const auto& edit : plan.plan.edits)
    {
        constexpr std::string_view prefix { "PARAM." };
        constexpr std::string_view suffix { ".value" };
        if (edit.fieldId.size() < prefix.size() + suffix.size()
            || edit.fieldId.compare(0, prefix.size(), prefix) != 0
            || edit.fieldId.compare(
                edit.fieldId.size() - suffix.size(),
                suffix.size(), suffix) != 0)
            continue;
        const auto schemaId = std::string_view(
            edit.fieldId).substr(
                prefix.size(),
                edit.fieldId.size() - prefix.size() - suffix.size());
        const auto* spec = ui::findControl(schemaId);
        fields.push_back({
            edit.fieldId,
            edit.replacement,
            spec == nullptr ? 1.0 : spec->studioPlayerReadScale
        });
    }
    return fields;
}

std::string feedbackKey(const host::HostMidiFeedbackNote& note)
{
    const auto source = std::string(note.sourceId.data());
    return source + ":"
        + std::to_string(note.local ? note.voiceId : note.channel)
        + ":" + std::to_string(note.note);
}
} // namespace

PresetWiring::PresetWiring(
    PresetSession& session,
    EditorViewState& editorState,
    PresetWiringHost host)
    : session_(session),
      editorState_(editorState),
      host_(std::move(host))
{
    sync();
}

void PresetWiring::sync()
{
    editorState_.values =
        ui::documentControlValues(*session_.document());
    if (! session_.editable())
        for (auto& entry : editorState_.values)
            entry.second.dependenciesHold = false;
    editorState_.unsaved = session_.unsaved();
}

PresetWiringResult PresetWiring::control(
    const ui::ControlEvent& event)
{
    if (! stores(event.gesture))
        return {};
    const auto* spec =
        ui::findControl(event.id.toStdString());
    if (spec == nullptr)
        return { false, "The control is not a preset field." };

    // A Knob gives continuous values. The schema accepts only values on the step grid.
    const auto plan = ui::planControlRawValue(
        *session_.document(), *spec, ui::snapControlRawValue(*spec, event.value));
    if (! plan.valid())
        return { false, planError(plan) };
    if (noOp(plan))
    {
        sync();
        return {};
    }

    const auto sessionRevision = session_.revision();
    const auto result =
        session_.applyEdit(sessionRevision, plan);
    if (! result.ok)
        return { false, resultError(result) };

    sync();
    if (host_.reload)
        host_.reload(
            session_.document(), readbackFields(plan), true);
    return { true, {} };
}

PresetWiringResult PresetWiring::synth(
    const ui::SynthPageAction& action)
{
    const auto* control = std::get_if<ui::ControlEvent>(&action);
    return control == nullptr
        ? PresetWiringResult {
            false, "The preset structure is read-only." }
        : this->control(*control);
}

PresetWiringResult PresetWiring::macro(
    const ui::MacroAction& action)
{
    if (action.macro < 0
        || action.macro >= ui::liveMacroCount)
        return { false, "The live macro index is invalid." };

    const auto index =
        static_cast<std::size_t>(action.macro);
    const auto terminal =
        action.gesture != ui::ControlGesture::Preview;
    if (action.gestureId != 0
        && macroBlocked_[index] == action.gestureId)
    {
        if (terminal)
            macroBlocked_[index] = 0;
        return {};
    }

    if (action.gestureId != 0
        && macroActive_[index] != action.gestureId)
    {
        macroActive_[index] = action.gestureId;
        macroTags_[index] = {
            session_.revision(),
            host_.generation ? host_.generation() : 0
        };
    }
    else if (action.gestureId == 0)
    {
        macroTags_[index] = {
            session_.revision(),
            host_.generation ? host_.generation() : 0
        };
    }
    if (! macroTagsCurrent(macroTags_[index]))
    {
        macroBlocked_[index] = action.gestureId;
        macroActive_[index] = 0;
        if (terminal)
            macroBlocked_[index] = 0;
        return {};
    }

    host::HostResult result;
    if (host_.macro)
        result = host_.macro(action.macro, action.value);
    else
        result.error = "The host is not available.";

    if (terminal && action.gestureId != 0)
        macroActive_[index] = 0;
    return { result.ok(), result.error };
}

void PresetWiring::documentReplaced(const bool preserveLiveValues)
{
    if (preserveLiveValues)
    {
        for (std::size_t index = 0;
             index < macroActive_.size(); ++index)
            if (macroActive_[index])
            {
                macroTags_[index].sessionRevision =
                    session_.revision();
                macroTags_[index].hostGeneration =
                    host_.generation ? host_.generation() : 0;
            }
    }
    else
        clearMacroGestures();
    sync();
    if (host_.reload)
        host_.reload(session_.document(), {}, preserveLiveValues);
}

bool PresetWiring::macroTagsCurrent(
    const MacroGesture& tags) const
{
    const auto generation =
        host_.generation ? host_.generation() : 0;
    return tags.sessionRevision == session_.revision()
        && tags.hostGeneration == generation;
}

void PresetWiring::clearMacroGestures()
{
    for (std::size_t index = 0;
         index < macroActive_.size(); ++index)
    {
        if (macroActive_[index] != 0)
            macroBlocked_[index] = macroActive_[index];
        macroActive_[index] = 0;
    }
}

PianoFeedbackMapper::PianoFeedbackMapper(
    std::function<double()> clock)
    : clock_(std::move(clock))
{
}

std::vector<ui::PianoNoteFeedback>
PianoFeedbackMapper::map(
    const host::HostMidiFeedbackSnapshot& snapshot,
    const int bendRange)
{
    const auto time = now();
    std::vector<ui::PianoNoteFeedback> result;
    for (std::size_t index = 0;
         index < snapshot.noteCount; ++index)
    {
        const auto& source = snapshot.notes[index];
        ui::PianoNoteFeedback note;
        note.note = source.note;
        note.input = source.local
            ? ui::PianoInput::Local
            : ui::PianoInput::External;
        note.voice = source.channel;
        note.strike = source.strikeVelocity;
        note.press = source.pressure;
        note.glide =
            static_cast<double>(source.pitchBend - 8192)
            * static_cast<double>(bendRange) / 8191.0;
        note.slide = source.slide;
        note.released = ! source.active;
        note.lift = source.liftVelocity;

        const auto key = feedbackKey(source);
        if (source.active)
        {
            result.push_back(note);
            released_.erase(key);
        }
        else
        {
            auto [found, inserted] =
                released_.try_emplace(key);
            if (inserted)
                found->second.releasedAt = time;
            found->second.note = note;
            found->second.note.releaseAgeMs =
                static_cast<int>(time - found->second.releasedAt);
            if (found->second.note.releaseAgeMs
                < ui::pianoLiftDisplayMs)
                result.push_back(found->second.note);
        }
    }

    for (auto item = released_.begin();
         item != released_.end();)
    {
        const auto age =
            static_cast<int>(time - item->second.releasedAt);
        if (age >= ui::pianoLiftDisplayMs)
        {
            item = released_.erase(item);
            continue;
        }

        const auto seen = std::any_of(
            snapshot.notes.begin(),
            snapshot.notes.begin() + snapshot.noteCount,
            [&item](const host::HostMidiFeedbackNote& source)
            {
                return feedbackKey(source) == item->first;
            });
        if (! seen)
        {
            item->second.note.releaseAgeMs = age;
            result.push_back(item->second.note);
        }
        ++item;
    }
    return result;
}

void PianoFeedbackMapper::clear()
{
    released_.clear();
}

void PianoFeedbackMapper::resume(
    const std::function<host::HostMidiFeedbackSnapshot()>& read)
{
    // The router keeps a released note until one feedback read, so this read drops each note released while hidden.
    (void) read();
    clear();
}

double PianoFeedbackMapper::now() const
{
    return clock_
        ? clock_()
        : juce::Time::getMillisecondCounterHiRes();
}
} // namespace solstice::app
