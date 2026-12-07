#include "panels/LowerWorkspace.h"

#include "theme/SolsticeTheme.h"

#include <array>
#include <utility>

namespace solstice::ui
{
namespace
{
// The canvas rectangle of each composite, in the order of LowerWorkspace::panels_.
constexpr std::array<tokens::canvas::Bounds, 6> panelBounds { tokens::canvas::macros,    tokens::canvas::modulationBody,
                                                              tokens::canvas::math,      tokens::canvas::envelopes,
                                                              tokens::canvas::lfos,      tokens::canvas::keytracking };
} // namespace

LowerWorkspace::LowerWorkspace()
{
    setTitle("Workspace");

    macros_.setActionCallback([this](const MacroPadAction& action)
    {
        if (const auto* event = std::get_if<ControlEvent>(&action))
            send(*event);
        else if (const auto* live = std::get_if<MacroAction>(&action))
        {
            if (macroCallback_ && model_.enabled)
                macroCallback_(*live);
        }
        else if (const auto* advanced = std::get_if<AdvancedEvent>(&action))
        {
            macroAdvanced_ = advanced->open;
            updateComposites();
            resized();
        }
    });

    // The instance editors keep their own advanced state. The workspace only measures them again.
    const auto editorCallback = [this](const EditorAction& action)
    {
        if (const auto* event = std::get_if<ControlEvent>(&action))
            send(*event);
        else if (const auto* node = std::get_if<NodeEvent>(&action))
            send(*node);
        else if (std::holds_alternative<AdvancedEvent>(action))
            resized();
    };
    math_.setActionCallback(editorCallback);
    envelopes_.setActionCallback(editorCallback);
    lfos_.setActionCallback(editorCallback);
    modulation_.setActionCallback(editorCallback);

    // A piano gesture is performance input, not an edit, so it has its own callback.
    keytracking_.setActionCallback([this](const PianoKeytrackingAction& action)
    {
        if (const auto* node = std::get_if<NodeEvent>(&action))
            send(*node);
        else if (const auto* gesture = std::get_if<PianoGestureAction>(&action))
        {
            if (pianoCallback_)
                pianoCallback_(*gesture);
        }
    });

    const auto panel = [this](auto& composite)
    {
        panels_.push_back(
            std::make_unique<ScrollPanel>(composite, [&composite](int width) { return composite.heightForWidth(width); }));
        addAndMakeVisible(*panels_.back());
    };
    panel(macros_);
    panel(modulation_);
    panel(math_);
    panel(envelopes_);
    panel(lfos_);
    panel(keytracking_);

    model_.structure = synthStructureFixture();
    updateComposites();
}

LowerWorkspace::~LowerWorkspace() = default;

void LowerWorkspace::setModel(LowerWorkspaceModel model)
{
    model_ = std::move(model);
    updateComposites();
    resized();
}

void LowerWorkspace::setActionCallback(SynthPageCallback callback)
{
    callback_ = std::move(callback);
}

void LowerWorkspace::setPianoCallback(PianoGestureCallback callback)
{
    pianoCallback_ = std::move(callback);
}

void LowerWorkspace::setMacroCallback(MacroActionCallback callback)
{
    macroCallback_ = std::move(callback);
}

void LowerWorkspace::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    keytracking_.setFeedback(std::move(feedback));
}

void LowerWorkspace::setLiveMacros(const LiveMacros& live)
{
    model_.liveMacros = live;
    macros_.setLive(live);
}

ScrollPanel* LowerWorkspace::panelOf(const juce::Component& composite) noexcept
{
    for (auto& panel : panels_)
        if (panel->getViewedComponent() == &composite)
            return panel.get();

    return nullptr;
}

void LowerWorkspace::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();

    // AppShell removes the workspace when the user leaves the editor pages. Notes that the user holds must not stay on.
    if (getParentComponent() == nullptr)
        keytracking_.keyboard().releaseGestures();
}

void LowerWorkspace::send(const SynthPageAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void LowerWorkspace::updateComposites()
{
    const auto& structure = model_.structure;

    MacroPadModel macros;
    macros.values = model_.values;
    macros.descriptions = structure.macroDescriptions;
    macros.pad = structure.macroPad;
    macros.live = model_.liveMacros;
    macros.enabled = model_.enabled;
    macros.advancedOpen = macroAdvanced_;
    macros_.setModel(std::move(macros));

    const PanelModel panel { model_.values, model_.enabled };
    math_.setModel(panel);
    envelopes_.setModel(panel);
    lfos_.setModel(panel);

    auto modulation = structure.modulation;
    modulation.enabled = model_.enabled;
    modulation.readOnly = modulation.readOnly || !structure.structureEditable;
    modulation_.setModel(std::move(modulation));

    PianoKeytrackingModel keytracking;
    keytracking.curves = structure.keytracking;
    keytracking.keyboard.id = "Keytracking Piano";
    keytracking.keyboard.label = "Keytracking piano";
    keytracking.enabled = model_.enabled;
    keytracking.readOnly = !structure.structureEditable;
    keytracking.modified = structure.keytrackingModified;
    keytracking_.setModel(std::move(keytracking));
}

void LowerWorkspace::resized()
{
    // The workspace origin is the top-left corner of the workspace rectangle on the canvas.
    const auto origin = canvasRectangle(tokens::canvas::workspace).getPosition();
    for (std::size_t index = 0; index < panels_.size(); ++index)
    {
        panels_[index]->setBounds(canvasRectangle(panelBounds[index]) - origin);
        panels_[index]->relayout();
    }
}
} // namespace solstice::ui
