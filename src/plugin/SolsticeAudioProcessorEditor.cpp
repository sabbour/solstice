#include "SolsticeAudioProcessorEditor.h"

#include "EditorController.h"
#include "EditorScale.h"
#include "SolsticeAudioProcessor.h"

#include "theme/Tokens.h"

namespace solstice::plugin
{
SolsticeAudioProcessorEditor::SolsticeAudioProcessorEditor (
    SolsticeAudioProcessor& processor,
    editor::EditorController& controller)
    : AudioProcessorEditor (processor),
      processor_ (processor),
      controller_ (controller)
{
    // setResizeLimits resizes the window, so read the stored scale before that.
    const auto stored = processor.editorScale();
    addAndMakeVisible (view_.shell());
    controller_.attach (view_);
    controller_.showPage (controller_.page());

    namespace canvas = ui::tokens::canvas;
    const auto minimum = editor::canvasSize (canvas::minimumScale);
    const auto maximum = editor::canvasSize (editor::maximumCanvasScale);
    setResizable (true, true);
    setResizeLimits (minimum.x, minimum.y, maximum.x, maximum.y);
    if (auto* limits = getConstrainer())
        limits->setFixedAspectRatio (
            static_cast<double> (canvas::width) / canvas::height);

    juce::Rectangle<int> freeArea;
    if (const auto* display =
            juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        freeArea = display->userArea;
    // Rounding, not truncation, gives the same size again for a scale that this window stored.
    const auto scale = editor::restoredCanvasScale (stored, freeArea);
    const auto width = juce::roundToInt (canvas::width * scale);
    setSize (width, juce::roundToInt (
        static_cast<double> (width) * canvas::height / canvas::width));
    storesScale_ = true;
    resized();
}

SolsticeAudioProcessorEditor::~SolsticeAudioProcessorEditor()
{
    controller_.releaseInput();
    controller_.detach();
}

void SolsticeAudioProcessorEditor::resized()
{
    view_.shell().setBounds (getLocalBounds());
    if (storesScale_)
        processor_.setEditorScale (static_cast<float> (
        static_cast<double> (getWidth()) / ui::tokens::canvas::width));
}
} // namespace solstice::plugin
