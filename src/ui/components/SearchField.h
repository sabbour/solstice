#pragma once

#include "components/TextField.h"

namespace solstice::ui
{
/**
 * Text field for a search term. It shows a search icon and a clear button.
 * It sends Preview after each change, so the owner can filter while the user
 * types. It has the TextField contracts: its parent owns it, every call is on
 * the JUCE message thread, and it cannot fail.
 */
class SearchField final : public TextField
{
public:
    /** Construction cannot fail. */
    SearchField() : TextField(Style::Search) {}
};
} // namespace solstice::ui
