#pragma once

#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

/**
 * Shared layout, drawing, and the inner text editor for the text-like
 * workflow primitives: TextField, SearchField, TagInput, FileSelector, and
 * PathField. Call every function on the JUCE message thread. No function
 * fails or writes disk state.
 */
namespace solstice::ui
{
/** Returns the height of the field well: the control height, or the compact height. */
int fieldWellHeight(bool compact);
/** Returns the height of the label line and its gap. A hidden label gives 0. */
int fieldLabelHeight(bool labelVisible);
/** Returns the height of the line under the field. A compact field has no line. */
int fieldFooterHeight(bool compact);

/** Draws the label line. A busy field gets an information dot before the label. */
void drawFieldLabel(juce::Graphics& graphics,
                    const juce::String& label,
                    bool busy,
                    juce::Rectangle<int> area,
                    juce::Colour ink);
/** Draws the well fill and outline in the palette colors. */
void drawFieldWell(juce::Graphics& graphics, juce::Rectangle<int> area, const ControlPalette& palette);
/**
 * Draws the line under the field. An enabled invalid field shows the error
 * text. Other fields show the detail caption.
 */
void drawFieldFooter(juce::Graphics& graphics,
                     juce::Rectangle<int> area,
                     bool enabled,
                     bool invalid,
                     const juce::String& errorText,
                     const juce::String& detail);
/** Returns the tooltip of a field: the label and the text, and the error text if the field is invalid. */
juce::String fieldTooltip(const juce::String& label, const juce::String& text, bool invalid, const juce::String& errorText);

/**
 * Native text editor for a field. It starts in single-line mode. A multiline
 * field turns on multiline mode and Return line breaks. The editor is
 * transparent. Its parent draws the well under it. It draws the placeholder
 * and no outline.
 *
 * The editor calls the hooks synchronously on the message thread. The JUCE
 * listener callbacks for Return, Escape, and focus loss are asynchronous, so
 * the field uses these hooks instead. The parent owns the editor and must
 * clear the hooks before it destroys the editor. No hook can fail.
 *
 * Assistive tools see the editor as one element with the field label as its
 * name. The element has a value and a text that an assistive tool can read
 * and set, and Focus and Press actions that give the editor keyboard focus.
 * A read-only editor reports a read-only value and refuses a new value.
 */
class FieldEditor final : public juce::TextEditor
{
public:
    /** Sets the token font, the transparent colors, and the single-line mode. */
    FieldEditor();

    /** Called after the text changes. It can be called twice for one change. */
    std::function<void()> edited;
    /** Called for Return, or for Ctrl+Return in a multiline editor. Return true to use the key. */
    std::function<bool()> returnKey;
    /** Called for Escape. Return true to use the key. */
    std::function<bool()> escapeKey;
    /** Called when the editor gets or loses keyboard focus. The argument is true when it gets focus. */
    std::function<void(bool)> focusChange;
    /** Called before the editor handles a key. Return true to use the key. */
    std::function<bool(const juce::KeyPress&)> keyFilter;
    /**
     * Called when an assistive tool sets the text. The argument has "\n" line
     * breaks, and a single-line editor gets spaces for line breaks. If this
     * hook is empty, the editor replaces its text and calls edited.
     */
    std::function<void(const juce::String&)> accessibleSet;

    /** Sets the text shown in the caption color when the editor is empty. */
    void setPlaceholder(juce::String text);
    /** Applies the token font and an ink color to all text. */
    void applyStyle(juce::Colour ink);
    /**
     * Applies a text from an assistive tool through accessibleSet. A
     * read-only editor ignores the text.
     */
    void setAccessibleText(const juce::String& text);
    /** Takes keyboard focus if the editor is showing and wants focus. */
    void takeKeyboardFocus();

    /** Handles the hooks and then the JUCE editor keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Inserts text and calls edited. JUCE calls it on the message thread. */
    void insertTextAtCaret(const juce::String& text) override;
    /** Calls the focus hook after the JUCE editor handles the focus. */
    void focusGained(FocusChangeType cause) override;
    /** Calls the focus hook after the JUCE editor handles the focus. */
    void focusLost(FocusChangeType cause) override;
    /** Draws the placeholder. JUCE calls it on the message thread for painting. */
    void paintOverChildren(juce::Graphics&) override;
    /**
     * Returns the handler with the value and text interfaces and the Focus
     * and Press actions. JUCE calls it on the message thread. The handler
     * refers to this editor and JUCE destroys it before the editor.
     */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String placeholder_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FieldEditor)
};
} // namespace solstice::ui
