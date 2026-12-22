#pragma once

#include "components/HelpModel.h"
#include "components/Icons.h"
#include "theme/Tokens.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>

/**
 * View models and events for the workflow primitives. Each model is plain
 * data. The owner makes a copy for each update and sends it with setModel.
 * The primitive keeps its copy until the next update. Any thread can make or
 * copy a model or an event. They cannot fail.
 *
 * A primitive sends each event on the JUCE message thread. The event is a
 * copy. The receiver can keep it. The callback can send a new model to the
 * primitive. The callback must not delete the primitive. A disabled,
 * read-only, or busy primitive sends no event. A primitive does not store
 * the result of an event. The owner sends a new model.
 */
namespace solstice::ui
{
/** View model for TextField, SearchField, FileSelector, and PathField. */
struct TextModel
{
    juce::String id;          // automation ID
    juce::String label;       // visible label and accessible name
    juce::String text;        // committed text. For a path control, this is the path.
    juce::String placeholder; // text to show when the field is empty
    juce::String detail;      // caption under the field. The error text replaces it.
    bool labelVisible { true };
    bool enabled { true };
    bool readOnly { false };
    bool invalid { false };
    bool busy { false };
    bool compact { false };
    juce::String errorText;
    std::optional<HelpModel> help; // help of the field. The field text is its value.
};

/** Kind of user gesture in a TextEvent. */
enum class TextGesture
{
    Preview, // the text changed during an edit. Only SearchField sends it.
    Commit,  // Return, focus loss, or the clear button ended the edit with new text.
    Cancel   // Escape ended the edit. The text is the start text.
};

/** One text action from a text primitive. */
struct TextEvent
{
    juce::String id;
    TextGesture gesture { TextGesture::Commit };
    juce::String text;
};

/** Receives each text event. */
using TextEventCallback = std::function<void(const TextEvent&)>;

/**
 * Request to choose a file or a folder. FileSelector and PathField send it.
 * The owner opens the dialog. The primitive never opens a dialog.
 */
struct BrowseRequested
{
    juce::String id;
    juce::String path; // the path that the control shows
};

/** Receives each browse request. */
using BrowseCallback = std::function<void(const BrowseRequested&)>;

/** View model for TagInput. */
struct TagInputModel
{
    juce::String id;
    juce::String label; // visible label and accessible name
    juce::StringArray tags;
    juce::String placeholder;
    bool labelVisible { true };
    bool enabled { true };
    bool readOnly { false };
    bool invalid { false };
    bool busy { false };
    bool compact { false };
    juce::String errorText;
};

/** Kind of user gesture in a TagEvent. */
enum class TagGesture
{
    Add,
    Remove
};

/** One tag action from TagInput. The tag text has no leading or trailing spaces. */
struct TagEvent
{
    juce::String id;
    TagGesture gesture { TagGesture::Add };
    juce::String tag;
};

/** Receives each tag event. */
using TagEventCallback = std::function<void(const TagEvent&)>;

/** Kind of user gesture in an ItemEvent. */
enum class ItemGesture
{
    Press,  // IconButton was clicked or activated.
    Select, // ListRow or TabButton asks to become the selected item.
    Check   // ListRow asks to change its checkbox. ItemEvent::checked has the new state.
};

/** One action from IconButton, ListRow, or TabButton. */
struct ItemEvent
{
    juce::String id;
    ItemGesture gesture { ItemGesture::Press };
    bool checked { false };
};

/** Receives each item event. */
using ItemEventCallback = std::function<void(const ItemEvent&)>;

/** View model for IconButton. */
struct IconButtonModel
{
    juce::String id;
    juce::String label; // accessible name and tooltip. The button shows no text.
    Icon icon { Icon::Add };
    bool framed { true }; // false gives a button with no fill until hover, for use inside a field
    bool enabled { true };
    bool selected { false };
    bool busy { false };
    bool compact { false };
};

/** An icon before the title of a ListRow. The label names the icon in the tooltip and the accessible description. */
struct RowMarker
{
    Icon icon { Icon::Keys };
    juce::String label; // for example "MPE preset"
    std::uint32_t colour { tokens::colour::primaryInk }; // a token from tokens::colour. A disabled row uses disabledInk.
};

/** View model for ListRow. */
struct ListRowModel
{
    juce::String id;
    juce::String title; // visible title and accessible name
    juce::String detail;
    juce::String statusText; // empty text shows no status badge
    StatusTone statusTone { StatusTone::Caption };
    bool checkable { false };
    bool checked { false };
    bool selected { false };
    bool enabled { true };
    bool invalid { false };
    bool busy { false };
    bool compact { false };
    int trailingWidth { 0 }; // width at the right end for a control that the owner puts over the row
    int leadingWidth { 0 };  // width at the left end, after the padding, for a view that the owner puts over the row
    std::optional<RowMarker> marker; // icon before the title. No marker shows no icon.
    std::optional<HelpModel> help; // help of the row. No help keeps the help that the owner set before.
};

/** View model for TabButton. */
struct TabModel
{
    juce::String id;
    juce::String label; // visible label and accessible name
    std::optional<Icon> icon; // an icon left of the label, or no icon
    bool selected { false };
    bool enabled { true };
    bool compact { false };
};

/** View model for ValidationMessage. */
struct ValidationModel
{
    juce::String id;
    StatusTone tone { StatusTone::Information };
    juce::String text;       // one line, for example "Metadata valid"
    juce::String detail;     // second line. Compact messages do not show it.
    juce::String statusText; // short result at the right end, for example "OK"
    bool compact { false };
};
} // namespace solstice::ui
