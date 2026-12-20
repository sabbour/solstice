#include "panels/EnvelopeEditor.h"

#include "panels/ControlFactory.h"

#include <array>

namespace solstice::ui
{
namespace
{
// The graph reads these specs by their label in the shown section. The controls still come from the catalog.
struct Field
{
    std::string_view label;
    double EnvelopeModel::*member;
};

constexpr std::array<Field, 7> fields { {
    { "Attack", &EnvelopeModel::attack },
    { "Decay", &EnvelopeModel::decay },
    { "Sustain", &EnvelopeModel::sustain },
    { "Release", &EnvelopeModel::release },
    { "Attack Slope", &EnvelopeModel::attackSlope },
    { "Decay Slope", &EnvelopeModel::decaySlope },
    { "Release Slope", &EnvelopeModel::releaseSlope },
} };

// The schema fields that each EnvelopeNode changes, in the order of the EnvelopeNode values.
const std::array<std::vector<std::string_view>, 5> nodeFields { {
    {},
    { "Attack" },
    { "Decay", "Sustain" },
    { "Sustain" },
    { "Release" },
} };

double EnvelopeModel::*memberOf(std::string_view label)
{
    for (const auto& field : fields)
        if (field.label == label)
            return field.member;

    return nullptr;
}
} // namespace

EnvelopeEditor::EnvelopeEditor()
    : editor_("Envelopes", { "Amp Envelope", "Envelope 2", "Envelope 3", "Envelope 4", "Envelope 5" })
{
    auto graph = std::make_unique<EnvelopeGraph>();
    graph_ = graph.get();
    graph_->setEventCallback([this](const NodeEvent& event) { moveNode(event); });
    editor_.setGraph(std::move(graph), [this] { return graph_->preferredHeight(); });

    editor_.setActionCallback([this](const EditorAction& action)
    {
        if (callback_)
            callback_(action);
    });
    editor_.setSelectionCallback([this] { syncGraph(); });

    addAndMakeVisible(editor_);
    syncGraph();
}

void EnvelopeEditor::setModel(PanelModel model)
{
    editor_.setModel(std::move(model));
    syncGraph();
}

void EnvelopeEditor::setActionCallback(EditorActionCallback callback)
{
    callback_ = std::move(callback);
}

void EnvelopeEditor::resized()
{
    editor_.setBounds(getLocalBounds());
}

void EnvelopeEditor::syncGraph()
{
    const auto instance = editor_.selectedInstance();
    EnvelopeModel envelope;
    envelope.id = specText(editor_.sections()[static_cast<std::size_t>(instance)]);
    envelope.label = envelope.id;
    envelope.enabled = editor_.model().enabled;
    
    for (const auto& field : fields)
    {
        const auto* spec = editor_.findSpec(instance, field.label);
        const auto value = spec != nullptr ? fieldValue(editor_.model().values, *spec) : FieldValue {};

        // A missing field gives no value, so the graph draws no shape from a substitute.
        if (spec == nullptr || !value.present)
            envelope.complete = false;
        else
            envelope.*field.member = value.raw;
    }

    const auto access = [this, instance](std::string_view label)
    {
        const auto* spec = editor_.findSpec(instance, label);
        return spec != nullptr && fieldEditable(*spec, fieldValue(editor_.model().values, *spec)) ? EnvelopeAccess::Editable
                                                                                                    : EnvelopeAccess::ReadOnly;
    };
    envelope.attackAccess = access("Attack");
    envelope.decayAccess = access("Decay");
    envelope.sustainAccess = access("Sustain");
    envelope.releaseAccess = access("Release");
    envelope.attackSlopeAccess = access("Attack Slope");
    envelope.decaySlopeAccess = access("Decay Slope");
    envelope.releaseSlopeAccess = access("Release Slope");

    graph_->setModel(std::move(envelope));
}

// A node has no schema ID. The editor sends the new value of each field that the node changes, so the owner
// stores only schema values.
void EnvelopeEditor::moveNode(const NodeEvent& event)
{
    if (!callback_ || event.node < 0 || event.node >= static_cast<int>(nodeFields.size()))
        return;

    const auto instance = editor_.selectedInstance();

    if (event.change == NodeChange::Bend)
    {
        // A bend changes only the slope field of its stage.
        const auto label = envelopeSlopeField(event.node);
        const auto next = envelopeWithBend(graph_->model(), event.node, event.bend);
        if (const auto* spec = label.empty() ? nullptr : editor_.findSpec(instance, label);
            spec != nullptr && fieldEditable(*spec, fieldValue(editor_.model().values, *spec)))
            callback_(ControlEvent { specText(spec->schemaId), event.gesture, next.*memberOf(label) });
        return;
    }

    const auto next = envelopeWithNode(graph_->model(), event.node, event.position);

    // A node can change a read-only field, for example the Decay node and Sustain. Only editable fields get an event.
    for (const auto label : nodeFields[static_cast<std::size_t>(event.node)])
        if (const auto* spec = editor_.findSpec(instance, label);
            spec != nullptr && fieldEditable(*spec, fieldValue(editor_.model().values, *spec)))
            callback_(ControlEvent { specText(spec->schemaId), event.gesture, next.*memberOf(label) });
}
} // namespace solstice::ui
