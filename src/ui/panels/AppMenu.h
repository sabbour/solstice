#pragma once

#include "components/HelpModel.h"
#include "components/Toggle.h"
#include "shell/ShellProfile.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace solstice::ui
{
/** One command of the app menu. Any thread can read it. It cannot fail. */
enum class AppMenuCommand
{
    Open,
    AudioMidiSettings,
    RoliSetup,
    Animation,
    SolsticeEngine,
    Vst3Engine,
    SelectVst3,
    TouchSettings,
    Manual,
    Support,
    CheckForUpdates,
    ViewRelease,
    About,
    Close
};

/** The sound engine that the desktop app menu marks as active. Any thread can read it. It cannot fail. */
enum class AppMenuEngine
{
    Solstice,
    Vst3
};

/**
 * View model of the app menu. The Animation toggle shows animation. While
 * animationEnabled is false, the toggle is disabled and animationReason is
 * its tooltip. In the Plugin profile the settings row reads "MIDI Settings…"
 * and still sends AudioMidiSettings, and the engine rows do not show. engine
 * is the engine row that shows a check mark in the Desktop profile.
 * touchSettings shows the Touch Settings row in both profiles. The owner sets
 * it only when Windows reports a touch screen. updates shows the update rows
 * of the desktop app. A value type. Any thread can make and copy it. Copy can
 * throw an allocation exception.
 */
struct AppMenuModel
{
    /**
     * The update rows. shown adds Check for Updates. Release text adds View
     * Release, with the text at its right end. detail is the help value of
     * View Release. checking disables both rows.
     */
    struct Updates
    {
        bool shown { false };
        bool checking { false };
        juce::String release;
        juce::String detail;
    };

    bool animation { false };
    bool animationEnabled { false };
    juce::String animationReason;
    ShellProfile profile { ShellProfile::Desktop };
    AppMenuEngine engine { AppMenuEngine::Solstice };
    bool touchSettings { false };
    Updates updates;
};

/**
 * The app menu under the menu icon. It covers the whole canvas without a
 * scrim and shows its rows in one card under the top bar at the right edge,
 * as tokens::canvas::appMenu gives. The rows are Open…, Audio and MIDI
 * Settings… (MIDI Settings… in the Plugin profile), ROLI Setup, the Animation
 * toggle, Solstice Engine, VST3 Engine, Select VST3…, Touch Settings, Manual,
 * Support, Check for Updates, View Release, and About Solstice. The Plugin
 * profile omits ROLI Setup, the engine rows, and the update rows, so the card
 * is shorter. Touch Settings and the update rows show only while the model
 * asks for them, and then the card is one row taller for each row. The active
 * engine row shows a check mark. Touch Settings, Manual, Support, and View
 * Release show an external link icon. AppShell::showModal shows the panel. The panel is a keyboard focus
 * container, so Tab and the Up and Down keys stay in the card.
 *
 * A row sends its command. The Animation toggle sends Animation. Escape and a
 * click outside the card send Close, so a click on the menu icon also closes
 * the menu. The panel does not remove itself. The owner closes the modal and
 * runs the command.
 *
 * Help: each row has the catalog help of its command. While the Animation
 * toggle is disabled, its help has animationReason as an unavailable notice.
 * The panel itself is a help target with the menu topic. Reading the help
 * sends no action.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class AppMenu final : public juce::Component, public HelpTarget
{
public:
    /** Returns the menu topic. Called on the JUCE message thread. It sends no action. */
    std::optional<HelpModel> helpModel() const override;
    /** Makes the menu with the default model. */
    AppMenu();
    /** Destruction cannot fail. */
    ~AppMenu() override;

    /** Shows a model. The panel copies it. */
    void setModel(AppMenuModel model);
    /** Sets the callback for each command. An empty callback drops each command. */
    void setCommandCallback(std::function<void(AppMenuCommand)> callback);

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the visible rows in order. The Animation row is the toggle. The panel owns them. */
    std::vector<juce::Component*> controls();
    /** Returns the button of a command row. The command must not be Animation or Close. The panel owns it. */
    juce::Button& row(AppMenuCommand command) noexcept;
    /** Returns the Animation toggle. The panel owns it. */
    Toggle& animationToggle() noexcept { return animation_; }

    /** Draws the card and the row icons. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** A click outside the card sends Close. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Escape sends Close. Up and Down move between the rows. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Row;

    void send(AppMenuCommand command);

    std::array<std::unique_ptr<Row>, 12> rows_;
    Toggle animation_;
    ShellProfile profile_ { ShellProfile::Desktop };
    bool touchSettings_ { false };
    int updateRows_ { 0 };
    std::function<void(AppMenuCommand)> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppMenu)
};
} // namespace solstice::ui
