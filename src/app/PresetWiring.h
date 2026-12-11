#pragma once

#include "../editor/PresetWiring.h"
#include "EditorViewState.h"
#include "HostMidi.h"
#include "HostSession.h"
#include "PresetSession.h"
#include "PresetStateAdapter.h"
#include "StructureProjection.h"

namespace solstice::app
{
using solstice::editor::PresetWiringResult;
using solstice::editor::WavetableSource;
using solstice::editor::presetWarningText;

std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const preset::PlanResult& plan);
std::vector<host::PresetReadbackField> presetReadbackFields(
    const preset::PresetDocument& document,
    const std::vector<std::string>& fields);

/**
 * Compatibility callbacks for desktop registrations that still own host
 * setup. New editor products implement EditorEngine.
 *
 * The caller owns every callback target for the lifetime of PresetWiring.
 * Callbacks run on the JUCE message thread. Host failures return through the
 * existing host result values.
 */
struct PresetWiringHost
{
    using Reload = std::function<void(
        std::shared_ptr<const preset::PresetDocument>,
        std::vector<host::PresetReadbackField>,
        bool preserveLiveValues)>;
    using Macro = std::function<host::HostResult(int macro, double value)>;

    Reload reload;
    Macro macro;
    std::function<std::uint64_t()> generation;
};

class PresetWiring final : public solstice::editor::PresetWiring
{
public:
    using solstice::editor::PresetWiring::PresetWiring;

    PresetWiring(
        PresetSession& session,
        EditorViewState& state,
        PresetWiringHost host);

private:
    class HostAdapter;
};

/**
 * Adapts host MIDI feedback to the shared editor piano mapper.
 *
 * The caller owns the mapper on the message thread. It keeps the same release
 * markers and lifetime as the shared mapper. Allocation can throw.
 */
class PianoFeedbackMapper
{
public:
    explicit PianoFeedbackMapper(std::function<double()> clock = {});
    std::vector<ui::PianoNoteFeedback> map(
        const host::HostMidiFeedbackSnapshot& snapshot, int bendRange);
    void clear();
    void resume(
        const std::function<host::HostMidiFeedbackSnapshot()>& read);

private:
    solstice::editor::PianoFeedbackMapper mapper_;
};
} // namespace solstice::app
