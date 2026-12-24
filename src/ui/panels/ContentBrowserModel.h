#pragma once

#include <juce_core/juce_core.h>

#include <variant>
#include <vector>

namespace solstice::ui
{
/** The list that a ContentEvent indexes. */
enum class ContentKind
{
    Wavetable,  // the wavetable list of a Wavetable source
    Instrument  // the instrument list of a Sampler or Granular source
};

/**
 * Where one content item comes from. The content browser filters with it:
 * SOUNDPACKS shows Soundpack items, FACTORY shows BuiltIn and Factory items,
 * and USER shows User items. Any thread can read the value. It cannot fail.
 */
enum class ContentOrigin
{
    BuiltIn,   // a wavetable in the Equator2 binary, for example Sine or Digital 3
    Factory,   // a file in the Equator2 Factory Library
    Soundpack, // a file in an installed Soundpack
    User,      // a file in the user content folder
    Stored     // a name that the preset stores, with no local file
};

/**
 * One wavetable or sample instrument in the content browser. name is the row
 * text. category is the category list entry. pack is the Soundpack name of a
 * Soundpack item and empty for the other origins. path is the local file, or
 * empty for a BuiltIn or Stored item. An item that is not available shows the
 * disabled state and cannot be chosen. Plain data. Any thread can make or
 * copy it. Allocation can throw an exception.
 */
struct ContentItem
{
    juce::String name;
    juce::String category;
    juce::String pack;
    ContentOrigin origin { ContentOrigin::Factory };
    juce::String path;
    bool available { true };
};

/**
 * Request to change the content of a source. The source is 0 for Source 1.
 * The content is an index in the list that the kind names. The view sends it
 * on the JUCE message thread. The event is a copy. The receiver can keep it.
 */
struct ContentEvent
{
    int source { 0 };
    int content { 0 };
    ContentKind kind { ContentKind::Wavetable };
};

/** Request to scan the content folders again. The view sends it on the JUCE message thread. */
struct ContentRefresh
{
    ContentKind kind { ContentKind::Wavetable };
};

/**
 * Request to add audio files to the user content folder and load the first
 * one into the source. files holds full paths. The view sends it on the JUCE
 * message thread after a file drop. The event is a copy.
 */
struct ContentImport
{
    int source { 0 };
    ContentKind kind { ContentKind::Wavetable };
    juce::StringArray files;
};

/** Request to show a file or folder in File Explorer. The view sends it on the JUCE message thread. */
struct ContentReveal
{
    juce::String path;
};

/** One action from the content browser. */
using ContentBrowserAction = std::variant<ContentEvent, ContentRefresh, ContentImport, ContentReveal>;
} // namespace solstice::ui
