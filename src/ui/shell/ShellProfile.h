#pragma once

namespace solstice::ui
{
/**
 * The host of the shell. Desktop is the Solstice application. Plugin is the
 * Solstice VST3 in a DAW: the top bar hides INSTALL and keeps its slot empty,
 * the badge names the engine, Retry replaces Select VST3, and the menu item
 * reads "MIDI Settings…". A value type. Any thread can read and copy it. It
 * cannot fail.
 */
enum class ShellProfile
{
    Desktop,
    Plugin
};
} // namespace solstice::ui
