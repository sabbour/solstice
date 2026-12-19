#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/** Converts an ARGB token to a JUCE color. Any thread can call it. It cannot fail. */
juce::Colour colour(std::uint32_t argb);

/**
 * Makes the font for a type role. The font uses the embedded Red Hat Display
 * face that matches the role weight: 400 Regular, 500 Medium, 600 SemiBold,
 * or 700 Bold. The first call loads the four faces from binary data in
 * memory. The process keeps them until it exits.
 *
 * Call it on the JUCE message thread, after JUCE GUI initialization. If a face
 * does not load, the theme uses the Regular face and a debug build asserts. If
 * the Regular face does not load, JUCE uses its default sans-serif face.
 */
juce::Font font(const tokens::TypeRole& role);

/** Returns the width of one line of text in a type role. Call it on the message thread. It cannot fail. */
float textWidth(const juce::String& text, const tokens::TypeRole& role);

/** Draws one line of text in a type role and its token color. Call it on the message thread. It cannot fail. */
void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Justification justification = juce::Justification::centredLeft);

/** Draws one line of text in a type role and a different color. Call it on the message thread. It cannot fail. */
void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Colour textColour,
              juce::Justification justification = juce::Justification::centredLeft);

/** Draws a page section frame. Call it on the message thread. It cannot fail. */
void drawTileFrame(juce::Graphics& graphics, juce::Rectangle<float> area);

/** Draws a list row or message frame. Call it on the message thread. It cannot fail. */
void drawInsetFrame(juce::Graphics& graphics, juce::Rectangle<float> area);

/** Draws a status dot centred on a point. Call it on the message thread. It cannot fail. */
void drawStatusDot(juce::Graphics& graphics, juce::Point<float> centre, StatusTone tone);

/**
 * Returns the label role of a button. A button with the property
 * "solstice.compact" uses the compact role. Call it on the message thread. It cannot fail.
 */
const tokens::TypeRole& buttonRole(const juce::Button& button);

/** Component property names that value primitives set for the look and feel. */
namespace property
{
inline constexpr const char* readOnly { "solstice.readOnly" };
inline constexpr const char* invalid { "solstice.invalid" };
inline constexpr const char* busy { "solstice.busy" };
inline constexpr const char* compact { "solstice.compact" };
/** "switch" or "checkbox" on a juce::ToggleButton. */
inline constexpr const char* style { "solstice.style" };
/** If true, the focus ring is round. */
inline constexpr const char* focusRound { "solstice.focusRound" };
/** If true, the component draws its own focus cue, so the shell draws no focus ring around it. */
inline constexpr const char* ownFocusCue { "solstice.ownFocusCue" };
/** If true on a juce::ComboBox, the text starts after an icon that the box draws before it. */
inline constexpr const char* leadingIcon { "solstice.leadingIcon" };
/** Fixture override on a component or an ancestor: "hover" or "active". */
inline constexpr const char* visualState { "solstice.visualState" };
/**
 * If true on a rotary slider or an ancestor, an enabled value arc that is not
 * read-only, busy, or invalid uses the bright ink. The default arc is grey.
 */
inline constexpr const char* brightArc { "solstice.brightArc" };
/** Short text in the middle of a rotary slider. The pointer then starts outside the text. */
inline constexpr const char* capText { "solstice.capText" };
/**
 * Modulation span of a rotary slider. modulationMinimum and modulationMaximum
 * are double offsets from the slider value in slider travel. 1 is the full
 * travel. If modulationMinimum is on the slider, drawRotarySlider draws the
 * span and a base value tick. modulationDimension is the int value of an
 * MpeDimension. modulationCurrent is an optional offset for a moving marker.
 */
inline constexpr const char* modulationMinimum { "solstice.modulationMinimum" };
inline constexpr const char* modulationMaximum { "solstice.modulationMaximum" };
inline constexpr const char* modulationDimension { "solstice.modulationDimension" };
inline constexpr const char* modulationCurrent { "solstice.modulationCurrent" };
} // namespace property

/** Visual state of one control. */
struct ControlState
{
    bool enabled { true };
    bool hover { false };
    bool active { false };
    bool readOnly { false };
    bool invalid { false };
    bool busy { false };
    bool compact { false };
};

/**
 * Reads the visual state of a control. Hover and active come from JUCE mouse
 * state or from a visualState property on the component or an ancestor. The
 * other flags come from the component properties. Call it on the message
 * thread. It cannot fail.
 */
ControlState controlState(const juce::Component& component);

/** Writes the model flags as component properties. Call it on the message thread. It cannot fail. */
void setControlFlags(juce::Component& component, bool readOnly, bool invalid, bool busy, bool compact);

/**
 * Repaints a control when the mouse enters or leaves it or one of its
 * children. JUCE sends enter and exit only to the component under the mouse,
 * so a control that draws hover from controlState or primitiveState needs
 * this helper. The control owns the helper as a member. Construct and
 * destroy it on the message thread. It cannot fail.
 */
class HoverRepaint final : private juce::MouseListener
{
public:
    explicit HoverRepaint(juce::Component& owner) : owner_(owner) { owner_.addMouseListener(this, true); }
    ~HoverRepaint() override { owner_.removeMouseListener(this); }

private:
    void mouseEnter(const juce::MouseEvent&) override { owner_.repaint(); }
    void mouseExit(const juce::MouseEvent&) override { owner_.repaint(); }

    juce::Component& owner_;

    JUCE_DECLARE_NON_COPYABLE(HoverRepaint)
};

/** Token colors for one control state. DESIGN.md "Value control states" gives the rules. */
struct ControlPalette
{
    juce::Colour body;
    juce::Colour field;
    juce::Colour outline;
    juce::Colour track;
    juce::Colour fill;
    juce::Colour thumb;
    juce::Colour ink;
    juce::Colour labelInk;
};

/** Returns the token colors for a state. Any thread can call it. It cannot fail. */
ControlPalette controlPalette(const ControlState& state);

/**
 * Draws a value in the control value role and a unit in the caption role
 * after it. Call it on the message thread. It cannot fail.
 */
void drawValueText(juce::Graphics& graphics,
                   const juce::String& value,
                   const juce::String& unit,
                   juce::Rectangle<int> area,
                   juce::Colour valueInk,
                   juce::Justification justification);

/**
 * Draws the focus ring around an area. A round ring uses the full corner
 * radius. Call it on the message thread. It cannot fail.
 */
void drawFocusRing(juce::Graphics& graphics, juce::Rectangle<float> area, bool round);

/** Returns true if the component asks for a round focus ring. Call it on the message thread. It cannot fail. */
bool hasRoundFocusRing(const juce::Component& component);

/** Converts a canvas rectangle token to a JUCE rectangle. Any thread can call it. It cannot fail. */
inline juce::Rectangle<int> canvasRectangle(tokens::canvas::Bounds bounds)
{
    return { bounds.x, bounds.y, bounds.width, bounds.height };
}

/**
 * Returns the options for a menu that a control opens. The menu points at the
 * opener. If the opener is in an AppShell, the menu is a child of the shell
 * canvas, so it draws at the canvas scale and stays inside the canvas.
 * Outside a shell, the menu is a desktop window. Call it on the message
 * thread. It cannot fail.
 */
juce::PopupMenu::Options popupMenuOptions(juce::Component& opener);

/**
 * Application look and feel. AppShell owns one instance and installs it on its
 * component tree. Construct and use it on the JUCE message thread. Drawing
 * cannot fail and writes no disk state.
 */
class SolsticeLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    /** Sets the token colors. Construction cannot fail. */
    SolsticeLookAndFeel();

    /**
     * Sets the component that holds the menus of the controls that use this
     * look and feel. AppShell sets its canvas. The caller keeps the component
     * alive while the look and feel uses it. nullptr makes each menu a
     * desktop window.
     */
    void setMenuParent(juce::Component* parent) noexcept { menuParent_ = parent; }
    /** Returns the menu parent, or nullptr. */
    juce::Component* menuParent() const noexcept { return menuParent_; }
    /** Adds the menu parent to the ComboBox menu options. JUCE calls it on the message thread. */
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox&, juce::Label&) override;

    /** JUCE calls this method on the message thread for text layout. It cannot fail. */
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawLinearSlider(juce::Graphics&,
                          int,
                          int,
                          int,
                          int,
                          float,
                          float,
                          float,
                          juce::Slider::SliderStyle,
                          juce::Slider&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    int getSliderThumbRadius(juce::Slider&) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    /** JUCE calls this method on the message thread for text layout. It cannot fail. */
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    /** JUCE calls this method on the message thread for text layout. It cannot fail. */
    juce::Font getPopupMenuFont() override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    /** JUCE calls this method on the message thread for tooltip layout. It cannot fail. */
    juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawTooltip(juce::Graphics&, const juce::String& text, int width, int height) override;

private:
    juce::Component* menuParent_ { nullptr };
};
} // namespace solstice::ui
