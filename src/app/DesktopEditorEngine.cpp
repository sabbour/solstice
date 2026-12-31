#include "DesktopEditorEngine.h"
#include "PresetWiring.h"

#include "PresetStateAdapter.h"
#include "panels/SchemaControls.h"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace solstice::app
{
namespace
{
struct ReadbackFieldId
{
    std::string_view parameter;
    std::size_t connection = 0;
    bool isConnection = false;
};

solstice::editor::CommitResult commit(const host::HostResult& result)
{
    return { result.ok(), result.error };
}

std::optional<ReadbackFieldId> parseReadbackFieldId(
    const std::string_view field)
{
    constexpr std::string_view parameterPrefix { "PARAM." };
    constexpr std::string_view parameterSuffix { ".value" };
    if (field.size() >= parameterPrefix.size() + parameterSuffix.size()
        && field.substr(0, parameterPrefix.size()) == parameterPrefix
        && field.substr(field.size() - parameterSuffix.size())
            == parameterSuffix)
        return ReadbackFieldId {
            field.substr(
                parameterPrefix.size(),
                field.size() - parameterPrefix.size() - parameterSuffix.size()),
            0,
            false
        };

    constexpr std::string_view connectionPrefix {
        "MODMATRIX.connection."
    };
    constexpr std::string_view weightSuffix { ".weight" };
    if (field.size() < connectionPrefix.size() + weightSuffix.size()
        || field.substr(0, connectionPrefix.size()) != connectionPrefix
        || field.substr(field.size() - weightSuffix.size())
            != weightSuffix)
        return std::nullopt;

    const auto digits = field.substr(
        connectionPrefix.size(),
        field.size() - connectionPrefix.size() - weightSuffix.size());
    std::size_t index = 0;
    const auto parsed = std::from_chars(
        digits.data(), digits.data() + digits.size(), index);
    if (parsed.ec != std::errc {}
        || parsed.ptr != digits.data() + digits.size())
        return std::nullopt;
    return ReadbackFieldId { {}, index, true };
}

double readbackScale(
    const preset::PresetDocument& document,
    const ReadbackFieldId& field)
{
    if (!field.isConnection)
    {
        const auto* spec = ui::findSourceControl(field.parameter);
        return spec == nullptr ? 1.0 : spec->studioPlayerReadScale;
    }
    if (field.connection >= document.connections().size())
        return 1.0;

    for (const auto& spec : ui::controlCatalog())
        if (spec.studioPlayerModulationDestination
            == document.connections()[field.connection].destination)
            return spec.studioPlayerReadScale;
    return 1.0;
}

std::optional<std::string> fieldValue(
    const preset::PresetDocument& document,
    const ReadbackFieldId& field)
{
    if (!field.isConnection)
    {
        for (const auto& parameter : document.parameters())
            if (parameter.id == field.parameter)
                return parameter.value.value;
        return std::nullopt;
    }
    if (field.connection >= document.connections().size())
        return std::nullopt;
    return document.connections()[field.connection].weight.value;
}

std::optional<std::string> expressionPointCurve(
    const std::string_view field)
{
    auto dot = field.find(".point.");
    if (dot == std::string_view::npos)
        dot = field.find(".curve.replace");
    if (dot == std::string_view::npos || dot < 2)
        return std::nullopt;
    const auto name = field.substr(0, dot);
    const auto prefix = name.substr(0, name.size() - 1);
    if (name.back() < '0' || name.back() > '3'
        || (prefix != "STRIKE" && prefix != "GLIDE" && prefix != "SLIDE"
            && prefix != "PRESS" && prefix != "LIFT"))
        return std::nullopt;
    return std::string(name);
}

double parsedNumber(const std::string& text, const double fallback)
{
    char* end = nullptr;
    const auto value = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(value)
        ? value
        : fallback;
}

void appendExpressionReadback(
    const preset::PresetDocument& document,
    const std::string& name,
    std::vector<host::PresetReadbackField>& fields)
{
    const auto& curves = document.expressionCurves();
    const auto curve = std::find_if(
        curves.begin(), curves.end(),
        [&name](const preset::ExpressionCurve& candidate)
        { return candidate.name == name; });
    if (curve == curves.end())
        return;

    std::function<double(double)> convert;
    if (name.rfind("SLIDE", 0) == 0 && !curve->points.empty())
    {
        const auto& parameters = document.parameters();
        const auto flag = std::find_if(
            parameters.begin(), parameters.end(),
            [](const preset::ParameterRecord& parameter)
            {
                return parameter.id
                    == "Slide Absolute To Relative Mode Enabled";
            });
        const auto first =
            parsedNumber(curve->points.front().x.value, 0.5);
        const auto mode = flag == parameters.end()
            ? -1.0
            : parsedNumber(flag->value.value, -1.0);
        if (mode == 0.0 && first == -1.0)
            convert = [](double value) { return (value + 1.0) / 2.0; };
        else if (mode == 1.0 && first == 0.0)
            convert = [](double value) { return 2.0 * value - 1.0; };
    }
    const auto expected =
        [&convert](const preset::AttributeValue& value)
        {
            if (!convert)
                return value.value;
            return juce::String(
                convert(parsedNumber(value.value, 0.0)), 12).toStdString();
        };

    fields.push_back({
        name + ".node.count",
        std::to_string(curve->points.size()),
        1.0
    });
    for (std::size_t index = 0; index < curve->points.size(); ++index)
    {
        const auto& point = curve->points[index];
        const auto prefix =
            name + ".node." + std::to_string(index);
        fields.push_back({ prefix + ".x", expected(point.x), 1.0 });
        fields.push_back({ prefix + ".y", expected(point.y), 1.0 });
        if (point.coef)
            fields.push_back({
                prefix + ".coef", point.coef->value, 1.0 });
    }
}

solstice::editor::EngineFeedback toEditorFeedback(
    host::HostMidiFeedbackSnapshot source)
{
    solstice::editor::EngineFeedback result;
    result.noteCount = source.noteCount;
    for (std::size_t index = 0; index < source.noteCount; ++index)
    {
        const auto& note = source.notes[index];
        result.notes[index] = {
            note.sourceId, note.voiceId, note.channel, note.note,
            note.strikeVelocity, note.pressure, note.pitchBend, note.slide,
            note.liftVelocity, note.active, note.local, note.quarterTone
        };
    }
    return result;
}

HostPresetContext presetContext(const solstice::editor::DocumentCommit& value)
{
    HostPresetContext result;
    if (value.path)
        result.basename = value.path->filename().u8string();
    if (value.document)
    {
        result.version = value.document->version().value;
        result.access = value.document->valid() ? "editable" : "play-only";
    }
    return result;
}
} // namespace

DesktopEditorEngine::DesktopEditorEngine(
    HostService& host,
    std::function<void(const std::string&)> showMessage)
    : host_(host),
      showMessage_(std::move(showMessage))
{
}

solstice::editor::EngineStatus DesktopEditorEngine::status() const
{
    return status_;
}

void DesktopEditorEngine::setStatusCallback(
    std::function<void(const solstice::editor::EngineStatus&)> callback)
{
    host_.setStatusCallback(
        [this, callback = std::move(callback)](const ui::HostStatusModel& model)
        {
            status_ = {
                model.state == ui::HostState::Ready
                    ? solstice::editor::EngineState::Ready
                    : model.state == ui::HostState::Error
                        ? solstice::editor::EngineState::Error
                        : solstice::editor::EngineState::Loading,
                model.text.toStdString(),
                model.detail.toStdString(),
                model.presetBlocked
            };
            if (callback)
                callback(status_);
        });
}

solstice::editor::CommitResult DesktopEditorEngine::applyPreset(
    solstice::editor::DocumentCommit value,
    std::vector<std::string> changedFields,
    const bool keepLiveValues)
{
    if (!value.document)
        return { false, "The preset document is unavailable." };
    lastCommit_ = value;
    lastChangedFields_ = changedFields;
    lastKeepLiveValues_ = keepLiveValues;
    host_.setPresetContext(presetContext(value));
    auto fields = presetReadbackFields(
        *value.document, changedFields);
    const auto result = host_.reloadDocument(
        std::move(value.document), std::move(fields), keepLiveValues);
    if (!result.ok() && changedFields.empty() && showMessage_)
        showMessage_(result.error);
    return commit(result);
}

void DesktopEditorEngine::retry()
{
    if (lastCommit_)
        (void) applyPreset(
            *lastCommit_, lastChangedFields_, lastKeepLiveValues_);
}

ui::LiveMacros DesktopEditorEngine::liveMacros() const
{
    return host_.liveMacros();
}

solstice::editor::CommitResult DesktopEditorEngine::setPerformance(
    const solstice::editor::PerformanceControl control,
    const double value,
    const solstice::editor::GestureEdge)
{
    if (control == solstice::editor::PerformanceControl::Master)
        return commit(host_.setOutputLevel(value));
    return commit(host_.setMacroValue(
        static_cast<int>(control), value));
}

solstice::editor::CommitResult DesktopEditorEngine::setPerformanceConfig(
    const synth::PerformanceConfig& config)
{
    const auto result = commit(host_.setPerformanceConfig(config));
    if (result.ok())
        performanceConfig_ = config;
    return result;
}

bool DesktopEditorEngine::standaloneClockAvailable() const
{
    return engineChoice() == solstice::editor::EngineChoice::Solstice;
}

solstice::editor::CommitResult DesktopEditorEngine::setStandaloneTempo(const double value)
{
    return commit(host_.setStandaloneTempo(value));
}

solstice::editor::CommitResult DesktopEditorEngine::pianoGesture(
    const ui::PianoGestureAction& action)
{
    const auto result = host_.pianoGesture(action);
    return { result.accepted, result.error };
}

void DesktopEditorEngine::resetNotes()
{
    host_.resetMidi();
}

solstice::editor::EngineFeedback DesktopEditorEngine::feedback() const
{
    auto result = toEditorFeedback(host_.feedback());
    result.destination = { host_.destinationSnapshot().value_or(synth::LiveDestinationSnapshot {}),
                           host_.destinationStamp() };
    return result;
}

synth::LiveOutputSnapshot DesktopEditorEngine::output() const
{
    return host_.outputSnapshot().value_or(
        synth::LiveOutputSnapshot {});
}

solstice::editor::MpeLayout DesktopEditorEngine::mpe() const
{
    const auto source = host_.mpeLayout();
    return { source.enabled, source.upperZone, source.memberChannels, source.notes };
}

solstice::editor::CommitResult DesktopEditorEngine::setMpe(
    const solstice::editor::MpeLayout& layout)
{
    return commit(host_.setMpeLayout({
        layout.enabled, layout.upperZone, layout.memberChannels, layout.notes }));
}

std::uint64_t DesktopEditorEngine::generation() const noexcept
{
    return host_.generation();
}

std::optional<double> DesktopEditorEngine::masterLevel() const
{
    return host_.outputLevel();
}

std::string DesktopEditorEngine::masterText(const double value) const
{
    const auto format = host_.outputLevelFormat();
    return format ? format(value).toStdString() : std::string {};
}

bool DesktopEditorEngine::pianoReady() const
{
    return host_.pianoReady();
}

int DesktopEditorEngine::pitchBendRange() const
{
    return engineChoice() == solstice::editor::EngineChoice::Solstice
        ? EditorEngine::pitchBendRange() : host::HostMidiRouter::pitchBendRange();
}

solstice::synth::TuningSettings DesktopEditorEngine::tuning() const
{
    return host_.tuning();
}

solstice::editor::CommitResult DesktopEditorEngine::setTuning(const synth::TuningSettings& settings)
{
    if (engineChoice() != solstice::editor::EngineChoice::Solstice)
        return { false, "Tuning modes require the Solstice engine." };
    if (!host_.setTuning(settings))
        return { false, "The tuning setting is not valid." };
    return {};
}

bool DesktopEditorEngine::nativeAudio() const
{
    const auto status = host_.audioEngineStatus();
    return status.activeEngine == AudioEngine::Solstice
        || (status.requestedEngine == AudioEngine::Solstice
            && status.phase == AudioEnginePhase::Loading);
}

bool DesktopEditorEngine::livePreview() const
{
    return nativeAudio();
}

solstice::editor::EngineChoice DesktopEditorEngine::engineChoice() const
{
    const auto status = host_.audioEngineStatus();
    // The desktop editor starts the Solstice engine, so an engine that has not started counts as Solstice.
    if (status.phase == AudioEnginePhase::Idle)
        return solstice::editor::EngineChoice::Solstice;
    const auto engine = status.phase == AudioEnginePhase::Loading
        ? status.requestedEngine
        : status.activeEngine;
    return engine == AudioEngine::Solstice
        ? solstice::editor::EngineChoice::Solstice
        : solstice::editor::EngineChoice::Vst3;
}

solstice::editor::CommitResult DesktopEditorEngine::selectEngine(
    const solstice::editor::EngineChoice engine)
{
    return commit(host_.switchAudioEngine(
        engine == solstice::editor::EngineChoice::Solstice
            ? AudioEngine::Solstice
            : AudioEngine::RoliStudioPlayer));
}

void DesktopEditorEngine::chooseVst3()
{
    host_.resetMidi();
    host_.selectPlugin();
}

std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const preset::PlanResult& plan)
{
    std::vector<host::PresetReadbackField> fields;
    std::vector<std::string> curves;
    for (const auto& edit : plan.plan.edits)
    {
        if (const auto parsed = parseReadbackFieldId(edit.fieldId))
        {
            fields.push_back({
                edit.fieldId,
                edit.replacement,
                readbackScale(document, *parsed)
            });
        }
        else if (const auto curve = expressionPointCurve(edit.fieldId);
                 curve
                 && std::find(curves.begin(), curves.end(), *curve)
                     == curves.end())
        {
            curves.push_back(*curve);
        }
    }
    for (const auto& curve : curves)
        appendExpressionReadback(document, curve, fields);
    return fields;
}

std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const std::vector<std::string>& fields)
{
    std::vector<host::PresetReadbackField> result;
    std::vector<std::string> curves;
    for (const auto& field : fields)
    {
        const auto parsed = parseReadbackFieldId(field);
        if (!parsed)
        {
            if (const auto curve = expressionPointCurve(field);
                curve
                && std::find(curves.begin(), curves.end(), *curve)
                    == curves.end())
            {
                curves.push_back(*curve);
            }
            continue;
        }
        if (const auto value = fieldValue(document, *parsed))
            result.push_back({
                field, *value, readbackScale(document, *parsed) });
    }
    for (const auto& curve : curves)
        appendExpressionReadback(document, curve, result);
    return result;
}

class PresetWiring::HostAdapter final
    : public solstice::editor::EditorEngine
{
public:
    explicit HostAdapter(PresetWiringHost host)
        : host_(std::move(host))
    {
    }

    solstice::editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(
        std::function<void(
            const solstice::editor::EngineStatus&)>) override {}
    solstice::editor::CommitResult applyPreset(
        solstice::editor::DocumentCommit commit,
        std::vector<std::string> fields,
        const bool keepLiveValues) override
    {
        if (host_.reload)
            host_.reload(
                commit.document,
                presetReadbackFields(*commit.document, fields),
                keepLiveValues);
        return {};
    }
    void retry() override {}
    ui::LiveMacros liveMacros() const override { return {}; }
    solstice::editor::CommitResult setPerformance(
        const solstice::editor::PerformanceControl control,
        const double value,
        const solstice::editor::GestureEdge) override
    {
        if (!host_.macro)
            return { false, "The host is not available." };
        return commit(host_.macro(static_cast<int>(control), value));
    }
    solstice::editor::CommitResult pianoGesture(
        const ui::PianoGestureAction&) override
    {
        return { false, "The host is not available." };
    }
    void resetNotes() override {}
    solstice::editor::EngineFeedback feedback() const override { return {}; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    solstice::editor::MpeLayout mpe() const override { return {}; }
    solstice::editor::CommitResult setMpe(
        const solstice::editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override
    {
        return host_.generation ? host_.generation() : 0;
    }

private:
    PresetWiringHost host_;
};

PresetWiring::PresetWiring(
    PresetSession& session,
    EditorViewState& state,
    PresetWiringHost host)
    : solstice::editor::PresetWiring(
          session,
          state,
          std::make_unique<HostAdapter>(std::move(host)))
{
}

PianoFeedbackMapper::PianoFeedbackMapper(std::function<double()> clock)
    : mapper_(std::move(clock))
{
}

std::vector<ui::PianoNoteFeedback> PianoFeedbackMapper::map(
    const host::HostMidiFeedbackSnapshot& snapshot, const int bendRange)
{
    return mapper_.map(toEditorFeedback(snapshot), bendRange);
}

void PianoFeedbackMapper::clear()
{
    mapper_.clear();
}

void PianoFeedbackMapper::resume(
    const std::function<host::HostMidiFeedbackSnapshot()>& read)
{
    mapper_.resume([&read] { return toEditorFeedback(read()); });
}
} // namespace solstice::app
