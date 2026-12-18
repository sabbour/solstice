#pragma once

#include "components/HelpModel.h"
#include "components/PianoKeyboard.h"
#include "panels/PresetBrowserModel.h"
#include "panels/PresetPlaylistModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * The details of the loaded preset in the PRESET INFO column. The app reads
 * them from the loaded file and sends a copy on the message thread. The
 * value has no I/O and cannot fail.
 */
struct PresetDetailsModel
{
    std::string name;
    std::string lastModified; // for example "05 DEC 2026"
    std::string path;
    std::vector<std::string> tags;
    std::array<double, 5> macros {}; // Macro 1, 2, 3, X, and Y, 0 to 1
    std::string voiceMode;
    std::string slideMode;
};

/**
 * One service-free model for the preset browser page. The app owns the
 * library, the playlists, and the details. It sends a copy on the message
 * thread. The page keeps the copy until the next update. The value has no
 * I/O and cannot fail.
 */
struct PresetBrowserPageModel
{
    PresetBrowserModel library;
    std::vector<PresetPlaylistModel> playlists;
    std::optional<PresetDetailsModel> details; // empty if no readable preset is loaded
    bool autoDetect = false;
    // The reasons why the macros and the piano send no sound. Empty while the audition engine is ready.
    std::vector<HelpNotice> auditionNotices;
};

/** Requests that the app close the browser and show the last editor page. */
struct ClosePresetBrowser
{
};

/** Requests that the app open the Soundpack store. */
struct OpenSoundpackStore
{
};

/** Requests that the file manager show the library folder. */
struct RevealLibrary
{
};

/** Turns AUTO DETECT on or off. */
struct SetAutoDetect
{
    bool on = false;
};

/** Plays one macro of the loaded preset. Index 0 to 4 is Macro 1, 2, 3, X, and Y. */
struct PlayMacro
{
    int index = 0;
    double value = 0.0;
};

/** Plays one gesture step on the audition piano. */
struct AuditionNote
{
    PianoGestureAction gesture;
};

/** Typed actions from the preset browser page. Any thread can copy them. They perform no I/O. */
using PresetBrowserPageAction = std::variant<PresetBrowserAction,
                                             PresetPlaylistAction,
                                             ClosePresetBrowser,
                                             OpenSoundpackStore,
                                             RevealLibrary,
                                             SetAutoDetect,
                                             PlayMacro,
                                             AuditionNote>;

/** Receives each action of the page. The callback must not delete the page. */
using PresetBrowserPageCallback = std::function<void(const PresetBrowserPageAction&)>;

/** The tab of the preset list column. */
enum class PresetBrowserView
{
    Presets,
    Playlists,
    EditPlaylist
};

/**
 * The preset browser page. AppShell shows it in place of the top panel and
 * the lower workspace, at tokens::canvas::browser::page. The page has four
 * columns: the library and Soundpack tiles, FILTERS, the preset list, and
 * PRESET INFO. The audition piano spans the bottom. Each group carries the
 * region of the layout contract in docs/specs/EDITOR_UI.md.
 *
 * The page has one highlight. It marks the row of library.loadedId. One click
 * on another readable row sends LoadPreset. A click on the loaded row sends
 * nothing. With focus in the list, Up and Down send LoadPreset for the
 * previous or next readable row. At the first or last row, the key does
 * nothing. Enter sends nothing. Escape sends ClosePresetBrowser. The page
 * does not move the highlight itself. The app moves it with a new model
 * after a load.
 *
 * An unreadable row shows the file name and the read error. It sends no
 * load and has no heart. A play-only row shows its format version. The
 * Soundpacks location and the Equator engine stay available as filters.
 * The app returns no rows for them.
 *
 * Each control, row, chip, and tile carries its catalog help. A read-only,
 * play-only, or unreadable row adds the reason to its help. The macros and
 * the piano add the audition notices of the model. Reading the help sends no
 * action. The shell shows the help of the pointed or focused control in the
 * mode box.
 *
 * The page keeps only the shown tab, the open playlist, and the library
 * search text. The app owns all other state.
 *
 * The app owns the page. Construct and use it on the JUCE message thread.
 * It starts no I/O and writes no disk state. Allocation can throw an
 * exception. Other operations cannot fail.
 */
class SeaboardSurface;

class PresetBrowserPage final : public juce::Component
{
public:
    /** Makes the columns. */
    PresetBrowserPage();
    /** Destruction cannot fail. */
    ~PresetBrowserPage() override;

    /** Shows a model. A row that has keyboard focus gives the focus to the loaded row. */
    void setModel(PresetBrowserPageModel model);
    /** Returns the last model. */
    const PresetBrowserPageModel& model() const noexcept;
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(PresetBrowserPageCallback callback);

    /** Shows a tab of the preset list column. EDIT PLAYLIST needs an open playlist that is not read-only. */
    void showView(PresetBrowserView view);
    /** Returns the shown tab. */
    PresetBrowserView view() const noexcept;
    /** Opens a playlist in the PLAYLISTS tab and sends OpenPlaylist. A second call for the same ID closes it. */
    void openPlaylist(const std::string& id);
    /** Returns the ID of the open playlist, or an empty string. */
    const std::string& openPlaylistId() const noexcept;

    /**
     * Handles a key from the preset rows. Up and Down send LoadPreset for the
     * previous or next readable row. In PLAYLISTS and EDIT PLAYLIST with an
     * open playlist, the rows are the playlist entries in playlist order.
     * Otherwise they are the library rows. With no loaded row in the list, Down
     * loads the first readable row and Up loads the last. Enter does
     * nothing. Returns true if the key was used.
     */
    bool listKeyPressed(const juce::KeyPress& key);

    /**
     * Returns the mode box. Its bounds are tokens::canvas::browser::modeBox.
     * Help shows browser help at the same place. The page owns it.
     */
    juce::Component& modeBox() noexcept;

    /**
     * Shows the live feedback notes on the audition piano. The app sends the
     * same notes that it sends to the lower workspace piano. A model update
     * keeps them. Call it on the message thread. It cannot fail.
     */
    void setPianoFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Returns the audition piano. The page owns it. */
    PianoKeyboard& piano() noexcept;
    /** Returns the audition Seaboard Block. The page owns it. */
    SeaboardSurface& seaboard() noexcept;
    /**
     * Shows a piano view and a Seaboard Block range. A change ends the local
     * notes first. A first note outside the range moves to the nearest octave
     * in the range.
     */
    void setPianoView(PianoViewAction view);
    /** Returns the shown piano view and range. */
    const PianoViewAction& pianoView() const noexcept { return pianoView_; }
    /**
     * Sets the callback for the view selector and the octave buttons. The page
     * ends its local notes, then sends the action. The owner sends the new
     * view back with setPianoView. An empty callback makes the page apply
     * each action itself.
     */
    void setPianoViewCallback(PianoViewCallback callback);
    /** Ends each local note of the piano and the Seaboard Block. */
    void releaseNotes();

    /** Draws the column frames. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends ClosePresetBrowser. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Ends each local note when the page leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    struct Parts;

    void send(PresetBrowserPageAction action);
    void sendQuery(PresetQuery query);
    void load(const std::string& id);
    void update();
    void updateRows();
    void updatePlaylists();
    void updateEditor();
    void updateInfo();
    void layoutRows();
    void changePianoView(PianoViewAction view);
    void updatePianoView();

    std::unique_ptr<Parts> parts_;
    PresetBrowserPageModel model_;
    PresetBrowserPageCallback callback_;
    PresetBrowserView view_ { PresetBrowserView::Presets };
    PianoViewAction pianoView_;
    PianoViewCallback pianoViewCallback_;
    std::string openPlaylist_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBrowserPage)
};
} // namespace solstice::ui
