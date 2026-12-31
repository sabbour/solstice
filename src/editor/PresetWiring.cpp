#include "PresetWiring.h"
#include "CurveFile.h"
#include "PresetDocumentModel.h"
#include "RuntimePreset.h"

#include "schema/ControlValue.h"
#include "panels/SchemaControls.h"
#include "panels/ModulationPopup.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <optional>
#include <system_error>
#include <utility>

namespace solstice::editor
{
namespace
{
class EmptyEditorEngine final : public EditorEngine
{
public:
    EngineStatus status() const override { return {}; }
    void setStatusCallback(
        std::function<void(const EngineStatus&)>) override {}
    CommitResult applyPreset(
        DocumentCommit,
        std::vector<std::string>,
        bool) override { return {}; }
    void retry() override {}
    ui::LiveMacros liveMacros() const override { return {}; }
    CommitResult setPerformance(
        PerformanceControl, double, GestureEdge) override
    {
        return { false, "The engine is not available." };
    }
    CommitResult pianoGesture(
        const ui::PianoGestureAction&) override
    {
        return { false, "The engine is not available." };
    }
    void resetNotes() override {}
    EngineFeedback feedback() const override { return {}; }
    synth::LiveOutputSnapshot output() const override { return {}; }
    MpeLayout mpe() const override { return {}; }
    CommitResult setMpe(const MpeLayout&) override
    {
        return { false, "The engine is not available." };
    }
    std::uint64_t generation() const noexcept override { return 0; }
};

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

std::string feedbackKey(const EngineFeedbackNote& note)
{
    const auto source = std::string(note.sourceId.data());
    return source + ":"
        + std::to_string(note.local ? note.voiceId : note.channel)
        + ":" + std::to_string(note.note) + (note.quarterTone ? "+" : "");
}

bool sourceParameter(std::string_view id)
{
    constexpr std::string_view prefix { "Source " };
    if (id.size() <= prefix.size() + 1
        || id.substr(0, prefix.size()) != prefix)
        return false;
    const auto digit = id[prefix.size()];
    return digit >= '1' && digit <= '6'
        && id[prefix.size() + 1] == ' ';
}

// A plain decimal token as Equator2 writes it, for example "0.5", "7.0", or "-1.0".
std::string decimalToken(double value)
{
    auto text = juce::String(value, 6).trimCharactersAtEnd("0");
    if (text.endsWithChar('.'))
        text << "0";
    if (! text.containsChar('.'))
        text << ".0";
    if (text == "-0.0")
        text = "0.0";
    return text.toStdString();
}

// Reads the number after a prefix, for example 3 from "route.3.weight" with the prefix "route.".
std::optional<std::size_t> indexAfter(const juce::String& id, const juce::String& prefix)
{
    if (! id.startsWith(prefix))
        return std::nullopt;
    const auto digits = id.substring(prefix.length()).initialSectionContainingOnly("0123456789");
    if (digits.isEmpty())
        return std::nullopt;
    return static_cast<std::size_t>(digits.getLargeIntValue());
}
} // namespace

std::string presetWarningText(
    const std::vector<preset::PlanResult::Warning>& warnings)
{
    std::string text;
    for (const auto& warning : warnings)
    {
        if (! text.empty())
            text += "\n";
        text += warning.message;
        if (warning.code == "missing-destination" && ! warning.fields.empty())
        {
            text += " Routes:";
            for (std::size_t index = 0; index < warning.fields.size(); ++index)
                text += (index == 0 ? " " : ", ") + warning.fields[index];
            text += ".";
        }
    }
    return text;
}

std::vector<std::string> changedFields(const preset::PlanResult& plan)
{
    std::vector<std::string> fields;
    for (const auto& edit : plan.plan.edits)
        if (std::find(fields.begin(), fields.end(), edit.fieldId) == fields.end())
            fields.push_back(edit.fieldId);
    return fields;
}

PresetWiring::PresetWiring(
    PresetSession& session,
    EditorViewState& editorState,
    EditorEngine& engine)
    : session_(session),
      editorState_(editorState),
      engine_(engine)
{
    sync();
}

PresetWiring::PresetWiring(
    PresetSession& session,
    EditorViewState& editorState,
    std::unique_ptr<EditorEngine> engine)
    : session_(session),
      editorState_(editorState),
      ownedEngine_(engine
          ? std::move(engine)
          : std::make_unique<EmptyEditorEngine>()),
      engine_(*ownedEngine_)
{
    sync();
}

void PresetWiring::sync()
{
    editorState_.values =
        ui::documentControlValues(*session_.document());
    choices_ = projectStructure(*session_.document(), wavetables_, instruments_, session_.editable(),
                                editorState_.synth, editorState_.values, session_.revision(), session_.documentGeneration());
    editorState_.synth.userWavetableFolder = juce::String(userWavetables_.wstring().c_str());
    editorState_.synth.userInstrumentFolder = juce::String(userInstruments_.wstring().c_str());
    // A locked preset gives its own reason. Its fields keep their real dependency state.
    if (const auto notice = presetNotice(session_))
    {
        for (auto& entry : editorState_.values)
        {
            entry.second.presetLocked = true;
            entry.second.notices.push_back(*notice);
        }
    }
    // An older preset opens as 2.0.11 without the fields that its format does not store. An edit adds such a field.
    else if (session_.editable())
    {
        for (auto& [id, field] : editorState_.values)
            if (! field.present)
                if (const auto* spec = ui::findSourceControl(id.toStdString()))
                    field.settable = ui::canAddControlField(*session_.document(), *spec);
    }
    // The native synth does not hear a field that its compiler does not read, so the field cannot change the sound.
    nativeAudioShown_ = engine_.nativeAudio();
    if (nativeAudioShown_)
    {
        // The probe explores every source type, so the active source parameter set does not change its result.
        std::vector<std::string> keys;
        keys.reserve(session_.document()->parameters().size());
        for (const auto& parameter : session_.document()->parameters())
            if (! sourceParameter(parameter.id))
                keys.emplace_back(parameter.id);
        if (keys != heardKeys_ || heard_.empty())
        {
            heard_ = synth::runtimePresetParameterIds(*session_.document());
            heardKeys_ = std::move(keys);
        }
        const ui::HelpNotice notice {
            ui::HelpNoticeKind::Unsupported,
            "The Solstice engine does not play this setting.",
            "Select the ROLI Studio Player engine to hear it."
        };
        for (auto& [id, field] : editorState_.values)
            if (field.present && ! std::binary_search(heard_.begin(), heard_.end(), id.toStdString()))
            {
                field.presetLocked = true;
                field.notices.push_back(notice);
            }
    }
    if (marks_)
        marks_(editorState_.values);
    editorState_.unsaved = session_.unsaved();
}

bool PresetWiring::syncAudioEngine()
{
    if (engine_.nativeAudio() == nativeAudioShown_)
        return false;
    sync();
    return true;
}

bool PresetWiring::previews(const ui::ControlGesture gesture) const
{
    return gesture == ui::ControlGesture::Preview
        && engine_.livePreview()
        && session_.editable();
}

PresetWiringResult PresetWiring::preview(const preset::PlanResult& plan)
{
    const auto applied = preset::apply(*session_.document(), plan.plan);
    if (! applied.valid())
        return { false, applied.diagnostics.empty() ? std::string {} : applied.diagnostics.front().message };
    auto commit = currentCommit();
    commit.document = applied.document;
    previewPublished_ = true;
    const auto result = engine_.applyPreset(std::move(commit), changedFields(plan), true);
    return { false, result.ok() ? std::string {} : result.error };
}

PresetWiringResult PresetWiring::control(
    const ui::ControlEvent& event)
{
    // A canceled drag sent Preview bytes, so the engine gets the stored bytes again.
    if (event.gesture == ui::ControlGesture::Cancel && previewPublished_)
    {
        previewPublished_ = false;
        const auto result = engine_.applyPreset(currentCommit(), { event.id.toStdString() }, true);
        return { false, result.ok() ? std::string {} : result.error };
    }
    if (! stores(event.gesture) && ! previews(event.gesture))
        return {};
    const auto* spec =
        ui::findSourceControl(event.id.toStdString());
    if (spec == nullptr)
        return effectSetting(event);

    // A Knob gives continuous values. The schema accepts only values on the step grid.
    // A per-source copy has no export evidence. It uses the same value checks without the evidence check.
    const auto raw = ui::snapControlRawValue(*spec, event.value);
    const auto plan = ui::storedSourceControl(*spec)
        ? ui::planStoredControlRawValue(*session_.document(), *spec, raw)
        : ui::planControlRawValue(*session_.document(), *spec, raw);
    if (! plan.valid())
        return { false, planError(plan) };
    if (! stores(event.gesture))
        return preview(plan);
    if (noOp(plan))
    {
        sync();
        // A Preview sent other bytes, so the engine gets the stored bytes again.
        if (previewPublished_)
            if (const auto error = publish(plan, true); ! error.empty())
                return { false, error };
        return {};
    }

    const auto sessionRevision = session_.revision();
    const auto result =
        session_.applyEdit(sessionRevision, plan);
    if (! result.ok)
        return { false, resultError(result) };

    sync();
    if (const auto error = publish(plan, true); !error.empty())
        return { true, std::move(error) };
    return { true, {} };
}

PresetWiringResult PresetWiring::synth(
    const ui::SynthPageAction& action)
{
    if (const auto* mode = std::get_if<ui::SetKeytrackingMode>(&action))
    {
        if (mode->generation != session_.documentGeneration() || !session_.editable())
            return { false, "The preset changed or is read-only." };
        return applyStructuralPlan(mode->generation, preset::planKeytrackingMode(*session_.document(),
            static_cast<std::size_t>(mode->curve), static_cast<int>(mode->mode)));
    }
    if (const auto* rename = std::get_if<ui::RenameMacro>(&action))
    {
        if (rename->generation != session_.documentGeneration() || !session_.editable())
            return { false, "The preset changed or is read-only." };
        return applyStructuralPlan(rename->generation, preset::planMacroName(*session_.document(),
                                   static_cast<std::size_t>(rename->macro), rename->name.toStdString()));
    }
    if (const auto* node = std::get_if<ui::NodeEvent>(&action))
    {
        if (node->id == "Multi-mod 1" || node->id == "Multi-mod 2")
        {
            if (node->gesture != ui::ControlGesture::Commit)
                return {};
            if (node->change != ui::NodeChange::Move || node->node < 0 || !session_.editable())
                return { false, "Cannot move this Multi-mod point." };
            return applyStructuralPlan(documentGeneration(), preset::planMultiModPointMove(
                *session_.document(), node->id == "Multi-mod 1" ? 1 : 2,
                static_cast<std::size_t>(node->node), node->position.x, node->position.y));
        }
        if (node->id.startsWith("route."))
        {
            const auto index = indexAfter(node->id, "route.");
            if (! index)
                return { false, "The connection is not in the preset." };
            switch (node->change)
            {
                case ui::NodeChange::Move:
                    return connectionNode(
                        *index, session_.revision(),
                        static_cast<std::size_t>(node->node),
                        node->position.x, node->position.y,
                        node->gesture);
                case ui::NodeChange::Add:
                    return connectionNodeAdd(
                        *index, session_.revision(),
                        node->position.x, node->position.y);
                case ui::NodeChange::Remove:
                    return connectionNodeRemove(
                        *index, session_.revision(),
                        static_cast<std::size_t>(node->node));
                case ui::NodeChange::Bend:
                    return connectionBend(
                        *index, session_.revision(),
                        static_cast<std::size_t>(node->node),
                        node->bend, node->gesture);
            }
            return { false, "The curve change is not known." };
        }
        return node->id.startsWith("expression.")
            ? expression(*node) : keytracking(*node);
    }
    const auto* control = std::get_if<ui::ControlEvent>(&action);
    if (control == nullptr)
        return { false, "The preset structure is read-only." };
    if (control->id.startsWith("route."))
        return route(*control);

    const auto source = indexAfter(control->id, "Source ");
    if (source && control->id == "Source " + juce::String(static_cast<int>(*source)) + " Type")
    {
        if (! stores(control->gesture))
            return {};
        const auto code = juce::roundToInt(control->value);
        if (code < static_cast<int>(preset::SourceType::Wavetable) || code > static_cast<int>(preset::SourceType::Granular))
            return { false, "The source type is not known." };
        return sourceType(*source, static_cast<preset::SourceType>(code), documentGeneration());
    }
    if (source && *source >= 1 && *source <= 6
        && control->id == "Source " + juce::String(static_cast<int>(*source)) + " Pitch Bend")
    {
        if (! stores(control->gesture))
            return {};
        if (! session_.editable())
            return { false, "This preset is read-only." };
        // Equator2 stores the switch as the Glidetracking:0 connection to the coarse pitch of the source.
        const std::string glide = "Glidetracking:0";
        const auto pitch = "Source " + std::to_string(*source) + ":1";
        const auto found = findConnection(glide, pitch);
        if (control->value >= 0.5)
            return found ? PresetWiringResult {} : addConnection(glide, pitch, documentGeneration());
        return found ? removeConnection(*found, documentGeneration()) : PresetWiringResult {};
    }
    return this->control(*control);
}

void PresetWiring::setWavetables(std::vector<WavetableEntry> wavetables)
{
    wavetables_ = std::move(wavetables);
    sync();
}

void PresetWiring::setInstruments(std::vector<InstrumentEntry> instruments)
{
    instruments_ = std::move(instruments);
    sync();
}

void PresetWiring::setUserContentFolders(std::filesystem::path wavetables, std::filesystem::path instruments)
{
    userWavetables_ = std::move(wavetables);
    userInstruments_ = std::move(instruments);
    sync();
}

PresetWiringResult PresetWiring::instrumentChoice(const int source, const int instrument)
{
    if (source < 0 || source >= 6)
        return { false, "The source is not known." };
    if (instrument < 0 || instrument >= static_cast<int>(choices_.instruments.size()))
        return { false, "The sample set is not in the list." };
    const auto& choice = choices_.instruments[static_cast<std::size_t>(instrument)];
    const auto& stored = editorState_.synth.sourceInstrument;
    if (static_cast<std::size_t>(source) < stored.size()
        && stored[static_cast<std::size_t>(source)] == instrument)
        return {};
    if (! choice.available)
        return { false, "The sample set is not on this computer." };
    return applyStructuralPlan(
        documentGeneration(),
        session_.planSamplerInstrumentChoice(
            session_.revision(), static_cast<std::size_t>(source) + 1, choice.uuid, choice.name));
}

PresetWiringResult PresetWiring::contentChoice(const int source, const int content)
{
    if (content < 0 || content >= static_cast<int>(choices_.wavetables.size()))
        return { false, "The wavetable is not in the list." };
    const auto& choice = choices_.wavetables[static_cast<std::size_t>(content)];
    return wavetableChoice(static_cast<std::size_t>(source) + 1, choice.id, choice.name, documentGeneration());
}

PresetWiringResult PresetWiring::previewSourceType(
    const std::size_t source,
    const preset::SourceType type) const
{
    const auto plan = session_.planSourceType(session_.revision(), source, type);
    if (! plan.valid())
        return { false, planError(plan), plan.warnings };
    return { false, {}, plan.warnings };
}

PresetWiringResult PresetWiring::replaceConnection(
    const std::size_t index,
    std::string source,
    std::string destination)
{
    const auto& connections = session_.document()->connections();
    if (index >= connections.size())
        return { false, "The connection is not in the preset." };
    const auto old = connections[index];
    if (old.source == source && old.destination == destination)
        return {};

    auto added = addConnection(source, destination, documentGeneration());
    if (! added.ok())
        return added;
    if (! added.changed)
        return { false, "The preset already has this connection." };

    if (const auto stale = findConnection(old.source, old.destination))
        if (auto removed = removeConnection(*stale, documentGeneration()); ! removed.ok())
            return removed;
    if (const auto fresh = findConnection(source, destination))
        if (auto weight = connectionWeight(*fresh, session_.revision(), juce::String(old.weight.value).getDoubleValue());
            ! weight.ok())
            return weight;
    return { true, {}, added.warnings };
}

std::optional<std::size_t> PresetWiring::findConnection(
    const std::string& source,
    const std::string& destination) const
{
    const auto& list = session_.document()->connections();
    for (std::size_t position = 0; position < list.size(); ++position)
        if (list[position].source == source && list[position].destination == destination)
            return position;
    return std::nullopt;
}

PresetWiringResult PresetWiring::setConnection(
    std::string source,
    std::string destination,
    const std::optional<double> weight)
{
    auto index = findConnection(source, destination);
    if (! index)
        return addConnection(std::move(source), std::move(destination), documentGeneration(), weight);
    if (! weight)
        return {};
    auto changed = connectionWeight(*index, session_.revision(), *weight);
    return changed;
}

PresetWiringResult PresetWiring::effectSetting(
    const ui::ControlEvent& event)
{
    const auto slot = indexAfter(event.id, "Effect ");
    const auto& slots = session_.document()->effectSlots();
    if (! slot || *slot < 1 || *slot > slots.size())
        return { false, "The control is not a preset field." };
    const auto prefix = "Effect " + std::to_string(*slot) + " ";
    const auto name = event.id.substring(static_cast<int>(prefix.size())).toStdString();
    const auto type = editorState_.values.find(juce::String(prefix + "Type"));
    if (type == editorState_.values.end())
        return { false, "The control is not a preset field." };
    for (const auto& setting : preset::effectSettings(
             static_cast<preset::EffectType>(juce::roundToInt(type->second.raw))))
    {
        if (setting.name != name)
            continue;
        auto value = juce::jlimit(setting.minimum, setting.maximum, event.value);
        if (setting.step > 0.0)
            value = setting.minimum + std::round((value - setting.minimum) / setting.step) * setting.step;
        const auto plan = session_.planParamValue(session_.revision(), prefix + name, decimalToken(value));
        if (! plan.valid())
            return { false, planError(plan) };
        if (! stores(event.gesture))
            return preview(plan);
        if (noOp(plan))
        {
            sync();
            if (previewPublished_)
                if (const auto error = publish(plan, true); ! error.empty())
                    return { false, error };
            return {};
        }
        const auto result = session_.applyEdit(session_.revision(), plan);
        if (! result.ok)
            return { false, resultError(result) };
        sync();
        if (const auto error = publish(plan, true); !error.empty())
            return { true, std::move(error) };
        return { true, {} };
    }
    return { false, "The control is not a preset field." };
}

PresetWiringResult PresetWiring::route(
    const ui::ControlEvent& event)
{
    if (! stores(event.gesture))
        return {};
    const juce::String addPrefix { "route.add." };
    if (event.id.startsWith(addPrefix))
    {
        const auto endpoints =
            event.id.substring(addPrefix.length());
        const auto separator = endpoints.indexOfChar('.');
        if (separator <= 0
            || endpoints.indexOfChar(separator + 1, '.') >= 0)
            return { false, "The new connection endpoints are invalid." };
        const auto sourceText = endpoints.substring(0, separator);
        const auto destinationText =
            endpoints.substring(separator + 1);
        if (! sourceText.containsOnly("0123456789")
            || ! destinationText.containsOnly("0123456789"))
            return { false, "The new connection endpoints are invalid." };
        const auto source =
            static_cast<std::size_t>(std::stoull(sourceText.toStdString()));
        const auto destination =
            static_cast<std::size_t>(std::stoull(destinationText.toStdString()));
        if (source >= choices_.sources.size()
            || destination >= choices_.destinations.size())
            return { false, "The new connection endpoints are not available." };
        const auto& target = choices_.destinations[destination];
        if (findConnection(choices_.sources[source], target))
            return {};
        const auto field = preset::routeDestinationField(target);
        return addConnection(choices_.sources[source], target, documentGeneration(),
                             ui::newConnectionAmount / 100.0 / (field ? field->amountScale : 1.0));
    }
    if (event.id == "route.add")
    {
        // The first source and destination choice pair that the preset does not have and the plan accepts.
        for (const auto& source : choices_.sources)
            for (const auto& destination : choices_.destinations)
            {
                if (findConnection(source, destination))
                    continue;
                if (auto added = setConnection(source, destination, std::nullopt); added.changed)
                    return added;
            }
        return { false, "The preset has no free route to add." };
    }
    const auto index = indexAfter(event.id, "route.");
    if (! index || *index >= session_.document()->connections().size())
        return { false, "The connection is not in the preset." };
    const auto& connection = session_.document()->connections()[*index];
    const auto choice = static_cast<std::size_t>(juce::jmax(0, juce::roundToInt(event.value)));

    if (event.id.endsWith(".weight"))
    {
        const auto scale = *index < choices_.amountScales.size() ? choices_.amountScales[*index] : 1.0;
        return connectionWeight(*index, session_.revision(), event.value / scale);
    }
    if (event.id.endsWith(".delete"))
        return removeConnection(*index, documentGeneration());
    if (event.id.endsWith(".reset"))
        return connectionCurveReset(*index, session_.revision());
    if (event.id.endsWith(".source"))
    {
        if (choice >= choices_.sources.size())
            return { false, "The source is not in the list." };
        return replaceConnection(*index, choices_.sources[choice], connection.destination);
    }
    if (event.id.endsWith(".destination"))
    {
        if (choice >= choices_.destinations.size())
            return { false, "The destination is not in the list." };
        return replaceConnection(*index, connection.source, choices_.destinations[choice]);
    }
    return { false, "The control is not a preset field." };
}

PresetWiringResult PresetWiring::keytracking(
    const ui::NodeEvent& event)
{
    const auto curve = indexAfter(event.id, "keytracking.");
    if (! curve)
        return { false, "The preset structure is read-only." };
    if (event.gesture != ui::ControlGesture::Commit)
        return {};

    const auto pitch = decimalToken(juce::jlimit(0.0, 1.0, event.position.x));
    const auto amount = decimalToken(juce::jlimit(0.0, 1.0, event.position.y));
    switch (event.change)
    {
        case ui::NodeChange::Add:
            return addKeytrackingPoint(*curve, pitch, amount, documentGeneration());
        case ui::NodeChange::Remove:
            if (event.node < 0)
                return { false, "The point is not in the curve." };
            return removeKeytrackingPoint(*curve, static_cast<std::size_t>(event.node), documentGeneration());
        case ui::NodeChange::Move:
            break;
        case ui::NodeChange::Bend:
            return { false, "A Keytracking curve has no bend." };
    }
    if (event.node < 0)
        return { false, "The point is not in the curve." };
    return moveKeytrackingPoint(*curve, static_cast<std::size_t>(event.node), pitch, amount, documentGeneration());
}

PresetWiringResult PresetWiring::expression(
    const ui::NodeEvent& event)
{
    const auto curve = event.id.fromFirstOccurrenceOf("expression.", false, false).toStdString();
    const auto found = std::find_if(
        choices_.expression.begin(), choices_.expression.end(),
        [&curve](const ExpressionChoice& choice) { return choice.curve == curve; });
    if (found == choices_.expression.end())
        return { false, "The preset structure is read-only." };
    if (event.change == ui::NodeChange::Bend)
    {
        if (event.gesture == ui::ControlGesture::Cancel)
            return cancelPreview(event.id.toStdString());
        if (! stores(event.gesture) && ! previews(event.gesture))
            return {};
        if (event.node < 0)
            return { false, "The point is not in the curve." };
        const auto plan = session_.planExpressionPointCoef(session_.revision(), curve,
            static_cast<std::size_t>(event.node), decimalToken(juce::jlimit(-1.0, 1.0, event.bend)));
        if (! stores(event.gesture))
            return plan.valid() ? preview(plan) : PresetWiringResult { false, planError(plan) };
        if (plan.valid() && noOp(plan) && previewPublished_)
            return cancelPreview(event.id.toStdString());
        return applyStructuralPlan(documentGeneration(), plan);
    }
    if (event.change == ui::NodeChange::Move)
    {
        if (event.gesture == ui::ControlGesture::Cancel)
            return cancelPreview(event.id.toStdString());
        if (! stores(event.gesture) && ! previews(event.gesture))
            return {};
    }
    else if (event.gesture != ui::ControlGesture::Commit)
        return {};

    // The graph shows the stored range as 0 to 1.
    const auto stored = [&found](double graph)
    {
        return decimalToken(found->minimum + juce::jlimit(0.0, 1.0, graph) * (found->maximum - found->minimum));
    };
    const auto x = stored(event.position.x);
    const auto y = stored(event.position.y);
    const auto generation = documentGeneration();
    if (event.change == ui::NodeChange::Add)
        return applyStructuralPlan(generation, session_.planExpressionPointAdd(session_.revision(), curve, x, y));
    if (event.node < 0)
        return { false, "The point is not in the curve." };
    const auto point = static_cast<std::size_t>(event.node);
    if (event.change == ui::NodeChange::Remove)
        return applyStructuralPlan(generation, session_.planExpressionPointRemove(session_.revision(), curve, point));

    // An axis that the move leaves in place keeps its stored token, so the move writes no rounded copy of it.
    auto moveX = x;
    auto moveY = y;
    const auto& document = session_.document()->expressionCurves();
    const auto block = std::find_if(document.begin(), document.end(),
                                    [&curve](const preset::ExpressionCurve& item) { return item.name == curve; });
    if (block != document.end() && point < block->points.size())
    {
        const auto same = [&found](const std::string& token, double graph)
        { return std::abs(expressionGraphValue(*found, token) - graph) < 1.0e-9; };
        const auto& before = block->points[point];
        if (same(before.x.value, event.position.x))
            moveX = before.x.value;
        if (same(before.y.value, event.position.y))
            moveY = before.y.value;
    }
    const auto plan = session_.planExpressionPointMove(session_.revision(), curve, point, moveX, moveY);
    if (! stores(event.gesture))
        return plan.valid() ? preview(plan) : PresetWiringResult { false, planError(plan) };
    if (plan.valid() && noOp(plan) && previewPublished_)
        return cancelPreview(event.id.toStdString());
    return applyStructuralPlan(generation, plan);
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

    // The preset survey observed weights from -1 to 2. A half-scale destination stores 2 for an amount of 100%.
    const auto text = decimalToken(juce::jlimit(-2.0, 2.0, weight));
    const auto plan = preset::planModMatrixWeight(
        *session_.document(), index, text);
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
    if (const auto error = publish(plan, true); !error.empty())
        return { true, std::move(error) };
    return { true, {} };
}

PresetWiringResult PresetWiring::connectionNode(
    const std::size_t index,
    const std::uint64_t revision,
    const std::size_t node,
    const double x,
    const double y,
    const ui::ControlGesture gesture)
{
    if (gesture == ui::ControlGesture::Cancel)
        return cancelPreview("MODMATRIX.connection." + std::to_string(index));
    if (! stores(gesture) && ! previews(gesture))
        return {};
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    const auto& document = *session_.document();
    if (index >= document.connections().size() || node >= document.connections()[index].nodes.size())
        return { false, "The preset has no such transfer function node." };

    auto plan = preset::planModMatrixNodeY(
        document, index, node, decimalToken(juce::jlimit(-1.0, 1.0, y)));
    if (! plan.valid())
        return { false, planError(plan) };
    const auto last = document.connections()[index].nodes.size() - 1;
    if (node > 0 && node < last)
    {
        auto moveX = preset::planModMatrixNodeX(
            document, index, node, decimalToken(juce::jlimit(-1.0, 1.0, x)));
        if (! moveX.valid())
            return { false, planError(moveX) };
        // X comes before Y in the node bytes. The applied edits keep byte order.
        moveX.plan.edits.insert(moveX.plan.edits.end(), plan.plan.edits.begin(), plan.plan.edits.end());
        std::sort(moveX.plan.edits.begin(), moveX.plan.edits.end(),
                  [](const preset::Edit& a, const preset::Edit& b) { return a.start < b.start; });
        plan = std::move(moveX);
    }
    if (! stores(gesture))
        return preview(plan);
    return connectionPlan(revision, plan);
}

PresetWiringResult PresetWiring::connectionBend(
    const std::size_t index,
    const std::uint64_t revision,
    const std::size_t node,
    const double bend,
    const ui::ControlGesture gesture)
{
    if (gesture == ui::ControlGesture::Cancel)
        return cancelPreview("MODMATRIX.connection." + std::to_string(index));
    if (! stores(gesture) && ! previews(gesture))
        return {};
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    const auto& connections = session_.document()->connections();
    if (index >= connections.size() || node >= connections[index].nodes.size())
        return { false, "The node is not in the curve." };
    if (node + 1 == connections[index].nodes.size())
        return { false, "The last node starts no segment, so it has no bend." };
    const auto plan = preset::planModMatrixNodeCoef(
        *session_.document(), index, node, decimalToken(juce::jlimit(-1.0, 1.0, bend)));
    if (! plan.valid())
        return { false, planError(plan) };
    if (! stores(gesture))
        return preview(plan);
    return connectionPlan(revision, plan);
}

PresetWiringResult PresetWiring::connectionNodeAdd(
    const std::size_t index,
    const std::uint64_t revision,
    const double x,
    const double y)
{
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    const auto plan = preset::planModMatrixNodeAdd(*session_.document(), index,
        decimalToken(juce::jlimit(-1.0, 1.0, x)), decimalToken(juce::jlimit(-1.0, 1.0, y)));
    if (! plan.valid())
        return { false, planError(plan) };
    return connectionPlan(revision, plan);
}

PresetWiringResult PresetWiring::connectionNodeRemove(
    const std::size_t index,
    const std::uint64_t revision,
    const std::size_t node)
{
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    const auto plan = preset::planModMatrixNodeRemove(*session_.document(), index, node);
    if (! plan.valid())
        return { false, planError(plan) };
    return connectionPlan(revision, plan);
}

PresetWiringResult PresetWiring::connectionCurveReset(const std::size_t index, const std::uint64_t revision)
{
    if (revision != session_.revision())
        return { false, "The preset changed. Open the pop-up again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    const auto plan = preset::planModMatrixCurveReset(*session_.document(), index);
    if (! plan.valid())
        return { false, planError(plan) };
    return connectionPlan(revision, plan);
}

std::optional<std::string> PresetWiring::connectionCurveText(const std::size_t index, const std::uint64_t revision) const
{
    if (revision != session_.revision() || index >= session_.document()->connections().size())
        return std::nullopt;
    std::string text;
    for (const auto& node : session_.document()->connections()[index].nodes)
    {
        text += "<NODE x=\"" + node.x.value + "\" y=\"" + node.y.value + "\""
            + (node.coef ? " coef=\"" + node.coef->value + "\"" : "") + "/>\n";
    }
    return text;
}

bool PresetWiring::selectedRouteCurve(const ui::RouteCurveFileAction& action) const
{
    const auto& routes = session_.document()->connections();
    return action.revision == session_.revision() && action.generation == session_.documentGeneration()
        && action.index < routes.size() && routes[action.index].source == action.source
        && routes[action.index].destination == action.destination;
}

std::optional<std::string> PresetWiring::exportRouteCurve(const ui::RouteCurveFileAction& action) const
{
    if (!selectedRouteCurve(action))
        return std::nullopt;
    const auto nodes = connectionCurveText(action.index, action.revision);
    if (!nodes || nodes->empty())
        return std::nullopt;
    std::string text = "<EQUATOR_CURVE_PRESET category=\"Transfer Curve\" uuid=\"" + preset::newPresetUuid()
        + "\" version=\"2.0.11\">\n" + *nodes + "</EQUATOR_CURVE_PRESET>\n";
    return preset::emitCurveFile(preset::parseCurveFile(std::move(text)));
}

PresetWiringResult PresetWiring::importRouteCurve(const ui::RouteCurveFileAction& action, const std::string& bytes)
{
    if (!selectedRouteCurve(action))
        return { false, "The selected route changed. Select it again." };
    if (!session_.editable())
        return { false, "This preset is read-only." };
    const auto file = preset::parseCurveFile(bytes);
    if (!file.valid())
        return { false, file.diagnostics.empty() ? "The curve file is invalid." : file.diagnostics.front().message };
    if (file.category && file.category->value != "Transfer Curve")
        return { false, "The curve file is not a Transfer Curve." };
    std::vector<preset::ModMatrixCurvePoint> points;
    for (const auto& node : file.nodes)
        points.push_back({ node.x.value, node.y.value,
            node.coef ? std::optional<std::string>(node.coef->value) : std::nullopt });
    const auto plan = preset::planModMatrixCurveReplace(*session_.document(), action.index, points);
    if (!plan.valid())
        return { false, planError(plan) };
    return connectionPlan(action.revision, plan);
}

bool PresetWiring::selectedExpressionCurve(const ui::ExpressionCurveFileAction& action) const
{
    const auto& curves = session_.document()->expressionCurves();
    return action.revision == session_.revision() && action.generation == session_.documentGeneration()
        && std::any_of(curves.begin(), curves.end(),
            [&action](const preset::ExpressionCurve& curve) { return curve.name == action.curve; });
}

std::optional<std::string> PresetWiring::exportExpressionCurve(const ui::ExpressionCurveFileAction& action) const
{
    if (!selectedExpressionCurve(action))
        return std::nullopt;
    return preset::emitExpressionCurveFile(*session_.document(), action.curve);
}

PresetWiringResult PresetWiring::importExpressionCurve(const ui::ExpressionCurveFileAction& action,
    const std::string& bytes)
{
    if (!selectedExpressionCurve(action))
        return { false, "The selected curve changed. Select it again." };
    if (!session_.editable())
        return { false, "This preset is read-only." };
    const auto file = preset::parseCurveFile(bytes);
    if (!file.valid())
        return { false, file.diagnostics.empty() ? "The curve file is invalid." : file.diagnostics.front().message };
    const auto plan = preset::planExpressionCurveFileApply(*session_.document(), action.curve, file);
    if (!plan.valid())
        return { false, planError(plan) };
    return connectionPlan(action.revision, plan);
}

PresetWiringResult PresetWiring::loadMultiMod(std::size_t instance, std::uint64_t generation, std::string bytes)
{
    const auto file = preset::parseMultiModPreset(std::move(bytes));
    return applyStructuralPlan(generation, preset::planMultiModLoad(*session_.document(), instance, file));
}

PresetWiringResult PresetWiring::cancelPreview(const std::string& field)
{
    // A canceled drag sent Preview bytes, so the engine gets the stored bytes again.
    if (! previewPublished_)
        return {};
    previewPublished_ = false;
    const auto result = engine_.applyPreset(currentCommit(), { field }, true);
    return { false, result.ok() ? std::string {} : result.error };
}

PresetWiringResult PresetWiring::connectionPlan(
    const std::uint64_t revision,
    const preset::PlanResult& plan)
{
    if (noOp(plan))
    {
        sync();
        // A Preview sent other bytes, so the engine gets the stored bytes again.
        if (previewPublished_)
            if (const auto error = publish(plan, true); ! error.empty())
                return { false, error };
        return {};
    }

    const auto result = session_.applyEdit(revision, plan);
    if (! result.ok)
        return { false, resultError(result) };

    sync();
    if (const auto error = publish(plan, true); !error.empty())
        return { true, std::move(error) };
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
    if (const auto error = publish(plan, true); !error.empty())
        return { true, std::move(error), result.warnings };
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

PresetWiringResult PresetWiring::effectChainLoad(
    const preset::EffectChainFile& chain, const std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the chain action again." };
    if (!session_.editable())
        return { false, "This preset is read-only." };
    const auto document = session_.document();
    if (!document)
        return { false, "The preset is unavailable." };
    return applyStructuralPlan(documentGeneration, preset::planEffectChainLoad(*document, chain));
}

PresetWiringResult PresetWiring::effectPresetLoad(std::size_t slot, const preset::EffectPreset& effect,
    std::uint64_t documentGeneration)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the effect action again." };
    if (!session_.editable())
        return { false, "This preset is read-only." };
    const auto document = session_.document();
    if (!document)
        return { false, "The preset is unavailable." };
    return applyStructuralPlan(documentGeneration, preset::planEffectPresetLoad(*document, slot, effect));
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
    const std::uint64_t documentGeneration,
    const std::optional<double> weight)
{
    if (documentGeneration != session_.documentGeneration())
        return { false, "The preset changed. Try the edit again." };
    if (! session_.editable())
        return { false, "This preset is read-only." };
    return applyStructuralPlan(
        documentGeneration,
        session_.planModMatrixAdd(session_.revision(), std::move(source), std::move(destination),
            weight ? decimalToken(juce::jlimit(-2.0, 2.0, *weight)) : std::string("1.0")));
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
    bool begin = false;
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
        begin = true;
        macroActive_[index] = action.gestureId;
        macroTags_[index] = {
            session_.revision(),
            engine_.generation()
        };
    }
    else if (action.gestureId == 0)
    {
        macroTags_[index] = {
            session_.revision(),
            engine_.generation()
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

    const auto control =
        static_cast<PerformanceControl>(action.macro);
    const auto edge = begin
        ? GestureEdge::Begin
        : terminal ? GestureEdge::End : GestureEdge::Change;
    const auto result = engine_.setPerformance(control, action.value, edge);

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
                macroTags_[index].engineGeneration =
                    engine_.generation();
            }
    }
    else
        clearMacroGestures();
    sync();
    previewPublished_ = false;
    engine_.applyPreset(
        currentCommit(),
        {},
        preserveLiveValues);
}

void PresetWiring::documentSaved()
{
    engine_.documentSaved(currentCommit());
}

DocumentCommit PresetWiring::currentCommit() const
{
    const auto& digest = session_.savedDigest();
    return { session_.revision(), session_.document(), session_.path(), session_.source(),
             digest.empty() ? std::optional<std::string> {} : std::optional<std::string>(digest) };
}

std::string PresetWiring::publish(
    const preset::PlanResult& plan,
    const bool keepLiveValues)
{
    previewPublished_ = false;
    const auto result = engine_.applyPreset(
        currentCommit(),
        changedFields(plan),
        keepLiveValues);
    return result.ok() ? std::string {} : result.error;
}

bool PresetWiring::macroTagsCurrent(
    const MacroGesture& tags) const
{
    const auto generation = engine_.generation();
    return tags.sessionRevision == session_.revision()
        && tags.engineGeneration == generation;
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
    const EngineFeedback& snapshot,
    const int bendRange)
{
    const auto time = now();
    std::vector<ui::PianoNoteFeedback> result;
    std::set<std::string> active;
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
        note.quarterTone = source.quarterTone;

        const auto key = feedbackKey(source);
        // A note that the last frame did not show as held starts with one Strike frame. A tap that ended between
        // two frames shows its Strike and its Lift together.
        const auto fresh = active_.count(key) == 0;
        if (source.active)
        {
            note.attack = fresh;
            active.insert(key);
            result.push_back(note);
            released_.erase(key);
        }
        else
        {
            auto [found, inserted] =
                released_.try_emplace(key);
            if (inserted)
                found->second.releasedAt = time;
            note.attack = inserted && fresh;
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
            [&item](const EngineFeedbackNote& source)
            {
                return feedbackKey(source) == item->first;
            });
        if (! seen)
        {
            item->second.note.releaseAgeMs = age;
            item->second.note.attack = false;
            result.push_back(item->second.note);
        }
        ++item;
    }
    active_ = std::move(active);
    return result;
}

void PianoFeedbackMapper::clear()
{
    released_.clear();
    active_.clear();
}

void PianoFeedbackMapper::resume(
    const std::function<EngineFeedback()>& read)
{
    // The router keeps a released note until one feedback read, so this read drops each note released while hidden.
    const auto snapshot = read();
    clear();
    // A note that was held while the piano was hidden is not a new Strike.
    for (std::size_t index = 0; index < snapshot.noteCount; ++index)
        if (snapshot.notes[index].active)
            active_.insert(feedbackKey(snapshot.notes[index]));
}

double PianoFeedbackMapper::now() const
{
    return clock_
        ? clock_()
        : juce::Time::getMillisecondCounterHiRes();
}
} // namespace solstice::editor
