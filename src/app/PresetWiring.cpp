#include "PresetWiring.h"
#include "PresetDocumentModel.h"

#include "schema/ControlValue.h"
#include "panels/SchemaControls.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>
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

double readbackScale(std::string_view schemaId)
{
    const auto* spec = ui::findControl(schemaId);
    return spec == nullptr ? 1.0 : spec->studioPlayerReadScale;
}

double readbackScale(
    const preset::PresetDocument& document,
    std::string_view fieldId)
{
    constexpr std::string_view prefix { "MODMATRIX.connection." };
    constexpr std::string_view suffix { ".weight" };
    if (fieldId.size() < prefix.size() + suffix.size()
        || fieldId.substr(0, prefix.size()) != prefix
        || fieldId.substr(fieldId.size() - suffix.size()) != suffix)
        return 1.0;

    const auto text = fieldId.substr(
        prefix.size(),
        fieldId.size() - prefix.size() - suffix.size());
    std::size_t index = 0;
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), index);
    if (parsed.ec != std::errc {}
        || parsed.ptr != text.data() + text.size()
        || index >= document.connections().size())
        return 1.0;

    const auto destination =
        std::string_view(document.connections()[index].destination);
    for (const auto& spec : ui::controlCatalog())
        if (spec.studioPlayerModulationDestination == destination)
            return spec.studioPlayerReadScale;
    return 1.0;
}

double readbackScale(
    const preset::PresetDocument& document,
    const std::string& fieldId)
{
    constexpr std::string_view prefix { "PARAM." };
    constexpr std::string_view suffix { ".value" };
    if (fieldId.size() >= prefix.size() + suffix.size()
        && std::string_view(fieldId).substr(0, prefix.size()) == prefix
        && std::string_view(fieldId).substr(
               fieldId.size() - suffix.size()) == suffix)
    {
        return readbackScale(std::string_view(fieldId).substr(
            prefix.size(),
            fieldId.size() - prefix.size() - suffix.size()));
    }
    return readbackScale(document, std::string_view(fieldId));
}

bool isReadbackField(const std::string& fieldId)
{
    constexpr std::string_view parameterPrefix { "PARAM." };
    constexpr std::string_view parameterSuffix { ".value" };
    constexpr std::string_view connectionPrefix {
        "MODMATRIX.connection."
    };
    constexpr std::string_view weightSuffix { ".weight" };
    const auto text = std::string_view(fieldId);
    return (text.size() >= parameterPrefix.size()
                + parameterSuffix.size()
            && text.substr(0, parameterPrefix.size()) == parameterPrefix
            && text.substr(text.size() - parameterSuffix.size())
                == parameterSuffix)
        || (text.size() >= connectionPrefix.size() + weightSuffix.size()
            && text.substr(0, connectionPrefix.size()) == connectionPrefix
            && text.substr(text.size() - weightSuffix.size())
                == weightSuffix);
}

std::string feedbackKey(const host::HostMidiFeedbackNote& note)
{
    const auto source = std::string(note.sourceId.data());
    return source + ":"
        + std::to_string(note.local ? note.voiceId : note.channel)
        + ":" + std::to_string(note.note);
}
} // namespace

std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const preset::PlanResult& plan)
{
    std::vector<host::PresetReadbackField> fields;
    for (const auto& edit : plan.plan.edits)
    {
        if (isReadbackField(edit.fieldId))
            fields.push_back({
                edit.fieldId,
                edit.replacement,
                readbackScale(document, edit.fieldId)
            });
    }
    return fields;
}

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
    // A locked preset gives its own reason. Its fields keep their real dependency state.
    if (const auto notice = presetNotice(session_))
    {
        for (auto& entry : editorState_.values)
        {
            entry.second.presetLocked = true;
            entry.second.notices.push_back(*notice);
        }
    }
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
            session_.document(),
            presetReadbackFields(*session_.document(), plan),
            true);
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

PresetWiringResult PresetWiring::connectionWeight(
    const std::size_t index,
    const std::uint64_t revision,
    const double weight)
{
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };

    // The planner accepts a plain decimal: no plus sign and no exponent. The preset survey observed weights
    // from -1 to 2. A half-scale destination stores 2 for an amount of 100%.
    auto text = juce::String(juce::jlimit(-2.0, 2.0, weight), 4)
                    .trimCharactersAtEnd("0")
                    .trimCharactersAtEnd(".");
    if (text.isEmpty() || text == "-" || text == "-0")
        text = "0";
    const auto plan = preset::planModMatrixWeight(
        *session_.document(), index, text.toStdString());
    if (! plan.valid())
        return { false, planError(plan) };
    if (noOp(plan))
    {
        sync();
        return {};
    }

    const auto result = session_.applyEdit(revision, plan);
    if (! result.ok)
        return { false, resultError(result) };

    sync();
    if (host_.reload)
        host_.reload(
            session_.document(),
            presetReadbackFields(*session_.document(), plan),
            true);
    return { true, {} };
}

std::uint64_t PresetWiring::documentGeneration() const noexcept
{
    return session_.documentGeneration();
}

PresetWiringResult PresetWiring::applyStructuralPlan(
    const std::uint64_t documentGeneration,
    const preset::PlanResult& plan)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    if (! plan.valid())
        return { false, planError(plan), plan.warnings };
    if (noOp(plan))
    {
        sync();
        return { false, {}, plan.warnings };
    }

    const auto result = session_.applyEdit(session_.revision(), plan);
    if (! result.ok)
        return { false, resultError(result), result.warnings };

    sync();
    if (host_.reload)
        host_.reload(
            session_.document(),
            presetReadbackFields(*session_.document(), plan),
            true);
    return { true, {}, result.warnings };
}

PresetWiringResult PresetWiring::effectType(
    const std::size_t slot,
    const preset::EffectType type,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planEffectType(session_.revision(), slot, type));
}

PresetWiringResult PresetWiring::effectMove(
    const std::size_t fromSlot,
    const std::size_t toSlot,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planEffectMove(session_.revision(), fromSlot, toSlot));
}

PresetWiringResult PresetWiring::addConnection(
    std::string source,
    std::string destination,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planModMatrixAdd(
            session_.revision(), std::move(source), std::move(destination)));
}

PresetWiringResult PresetWiring::removeConnection(
    const std::size_t connectionIndex,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planModMatrixRemove(session_.revision(), connectionIndex));
}

PresetWiringResult PresetWiring::sourceType(
    const std::size_t source,
    const preset::SourceType type,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planSourceType(session_.revision(), source, type));
}

PresetWiringResult PresetWiring::wavetableChoice(
    const std::size_t source,
    std::string id,
    std::optional<std::string> name,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planWavetableChoice(
            session_.revision(), source, std::move(id), std::move(name)));
}

PresetWiringResult PresetWiring::addKeytrackingPoint(
    const std::size_t curve,
    std::string pitch,
    std::string amount,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planKeytrackingPointAdd(
            session_.revision(), curve, std::move(pitch), std::move(amount)));
}

PresetWiringResult PresetWiring::moveKeytrackingPoint(
    const std::size_t curve,
    const std::size_t point,
    std::string pitch,
    std::string amount,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planKeytrackingPointMove(
            session_.revision(), curve, point, std::move(pitch), std::move(amount)));
}

PresetWiringResult PresetWiring::removeKeytrackingPoint(
    const std::size_t curve,
    const std::size_t point,
    const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planKeytrackingPointRemove(session_.revision(), curve, point));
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
