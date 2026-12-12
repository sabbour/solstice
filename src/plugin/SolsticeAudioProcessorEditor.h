#pragma once

#include "EditorView.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace solstice::editor
{
class EditorController;
}

namespace solstice::plugin
{
class SolsticeAudioProcessor;

/**
 * The VST3 plug-in window. It shows the shared Solstice editor with the
 * plug-in shell profile.
 *
 * The host owns the window and destroys it before the processor. The window
 * owns one EditorView and borrows the processor-owned controller. The
 * constructor attaches the view, shows the last page, and opens at the canvas
 * scale stored in the processor state. The window keeps the 1461 to 972 canvas
 * ratio between the 68% scale floor and twice the canvas size, and it stores
 * each new scale in the processor. The destructor first ends the open
 * automation gestures and releases the piano notes that the editor holds.
 * Then it detaches the view, so the document, the history, and the library
 * stay with the instance. DAW notes and effect tails continue.
 * Construct, use, and destroy it on the JUCE message thread. Allocation can
 * throw an exception.
 */
class SolsticeAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    SolsticeAudioProcessorEditor (
        SolsticeAudioProcessor& processor,
        editor::EditorController& controller);
    ~SolsticeAudioProcessorEditor() override;

    SolsticeAudioProcessorEditor (const SolsticeAudioProcessorEditor&) = delete;
    SolsticeAudioProcessorEditor& operator= (
        const SolsticeAudioProcessorEditor&) = delete;

    /** Returns the shared editor content. It cannot fail. */
    [[nodiscard]] editor::EditorView& view() noexcept { return view_; }

    void resized() override;

private:
    SolsticeAudioProcessor& processor_;
    editor::EditorController& controller_;
    editor::EditorView view_;
    bool storesScale_ = false;
};
} // namespace solstice::plugin
