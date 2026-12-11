#include "PresetWiring.h"
#include "PresetDocumentModel.h"

#include "schema/ControlValue.h"
#include "panels/SchemaControls.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <optional>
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
    const auto* spec = ui::findSourceControl(schemaId);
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

// The Expression curve name of a point edit, for example "SLIDE0" from "SLIDE0.point.2.x".
std::optional<std::string> expressionPointCurve(std::string_view fieldId)
{
    const auto dot = fieldId.find(".point.");
    if (dot == std::string_view::npos || dot < 2)
        return std::nullopt;
    const auto name = fieldId.substr(0, dot);
    const auto prefix = name.substr(0, name.size() - 1);
    if (name.back() < '0' || name.back() > '3'
        || (prefix != "STRIKE" && prefix != "GLIDE" && prefix != "SLIDE"
            && prefix != "PRESS" && prefix != "LIFT"))
        return std::nullopt;
    return std::string(name);
}

double parsedNumber(const std::string& text, double fallback)
{
    char* end = nullptr;
    const auto value = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(value) ? value : fallback;
}

// Adds the node count and each stored point of one Expression curve. On load, Equator2 converts a SLIDE curve whose
// first x does not agree with the Slide mode flag (PRESET_FORMAT.md, Load-time changes). The expected values include
// that conversion.
void appendExpressionReadback(
    const preset::PresetDocument& document,
    const std::string& name,
    std::vector<host::PresetReadbackField>& fields)
{
    const auto& curves = document.expressionCurves();
    const auto curve = std::find_if(curves.begin(), curves.end(),
        [&name](const preset::ExpressionCurve& candidate) { return candidate.name == name; });
    if (curve == curves.end())
        return;

    std::function<double(double)> convert;
    if (name.rfind("SLIDE", 0) == 0 && ! curve->points.empty())
    {
        const auto& parameters = document.parameters();
        const auto flag = std::find_if(parameters.begin(), parameters.end(),
            [](const preset::ParameterRecord& parameter)
            {
                return parameter.id == "Slide Absolute To Relative Mode Enabled";
            });
        const auto first = parsedNumber(curve->points.front().x.value, 0.5);
        const auto mode = flag == parameters.end() ? -1.0 : parsedNumber(flag->value.value, -1.0);
        if (mode == 0.0 && first == -1.0)
            convert = [](double value) { return (value + 1.0) / 2.0; };
        else if (mode == 1.0 && first == 0.0)
            convert = [](double value) { return 2.0 * value - 1.0; };
    }
    const auto expected = [&convert](const preset::AttributeValue& value)
    {
        if (! convert)
            return value.value;
        return juce::String(convert(parsedNumber(value.value, 0.0)), 12).toStdString();
    };

    fields.push_back({ name + ".node.count", std::to_string(curve->points.size()), 1.0 });
    for (std::size_t index = 0; index < curve->points.size(); ++index)
    {
        const auto& point = curve->points[index];
        const auto prefix = name + ".node." + std::to_string(index);
        fields.push_back({ prefix + ".x", expected(point.x), 1.0 });
        fields.push_back({ prefix + ".y", expected(point.y), 1.0 });
        if (point.coef)
            fields.push_back({ prefix + ".coef", point.coef->value, 1.0 });
    }
}

std::string feedbackKey(const host::HostMidiFeedbackNote& note)
{
    const auto source = std::string(note.sourceId.data());
    return source + ":"
        + std::to_string(note.local ? note.voiceId : note.channel)
        + ":" + std::to_string(note.note);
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

std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const preset::PlanResult& plan)
{
    std::vector<host::PresetReadbackField> fields;
    std::vector<std::string> curves;
    for (const auto& edit : plan.plan.edits)
    {
        if (isReadbackField(edit.fieldId))
            fields.push_back({
                edit.fieldId,
                edit.replacement,
                readbackScale(document, edit.fieldId)
            });
        else if (const auto curve = expressionPointCurve(edit.fieldId);
                 curve && std::find(curves.begin(), curves.end(), *curve) == curves.end())
            curves.push_back(*curve);
    }
    for (const auto& curve : curves)
        appendExpressionReadback(document, curve, fields);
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
    choices_ = projectStructure(*session_.document(), wavetables_, instruments_, session_.editable(),
                                editorState_.synth, editorState_.values);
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
        ui::findSourceControl(event.id.toStdString());
    if (spec == nullptr)
        return effectSetting(event);

    // A Knob gives continuous values. The schema accepts only values on the step grid.
    // A per-source copy has no export evidence, so it changes only a value that the preset stores.
    const auto raw = ui::snapControlRawValue(*spec, event.value);
    const auto plan = ui::storedSourceControl(*spec)
        ? ui::planStoredControlRawValue(*session_.document(), *spec, raw)
        : ui::planControlRawValue(*session_.document(), *spec, raw);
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
    if (const auto* node = std::get_if<ui::NodeEvent>(&action))
        return node->id.startsWith("expression.") ? expression(*node) : keytracking(*node);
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
        // The planner decides which transitions it can write. It blocks each Sampler and Granular transition.
        const auto code = juce::roundToInt(control->value);
        if (code < static_cast<int>(preset::SourceType::Wavetable) || code > static_cast<int>(preset::SourceType::Granular))
            return { false, "The source type is not known." };
        return sourceType(*source, static_cast<preset::SourceType>(code), documentGeneration());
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
    PresetWiringResult result;
    auto index = findConnection(source, destination);
    if (! index)
    {
        result = addConnection(source, destination, documentGeneration());
        if (! result.ok() || ! result.changed)
            return result;
        index = findConnection(source, destination);
        if (! index)
            return { false, "The new connection is not in the preset." };
    }
    if (! weight)
        return result;
    auto changed = connectionWeight(*index, session_.revision(), *weight);
    if (! changed.ok())
        return changed;
    return { result.changed || changed.changed, {}, result.warnings };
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
        if (noOp(plan))
        {
            sync();
            return {};
        }
        const auto result = session_.applyEdit(session_.revision(), plan);
        if (! result.ok)
            return { false, resultError(result) };
        sync();
        if (host_.reload)
            host_.reload(session_.document(), presetReadbackFields(*session_.document(), plan), true);
        return { true, {} };
    }
    return { false, "The control is not a preset field." };
}

PresetWiringResult PresetWiring::route(
    const ui::ControlEvent& event)
{
    if (! stores(event.gesture))
        return {};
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
    if (event.gesture != ui::ControlGesture::Commit)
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
    return applyStructuralPlan(
        generation, session_.planExpressionPointMove(session_.revision(), curve, point, moveX, moveY));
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
    if (host_.reload)
        host_.reload(
            session_.document(),
            presetReadbackFields(*session_.document(), plan),
            true);
    return { true, {} };
}

PresetWiringResult PresetWiring::connectionNode(
    const std::size_t index,
    const std::uint64_t revision,
    const std::size_t node,
    const double x,
    const double y)
{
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
