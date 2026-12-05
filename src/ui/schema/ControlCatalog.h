#pragma once

#include <string_view>
#include <vector>

namespace solstice::ui
{
// The enum has no owned state. Any thread can read its values. Value conversion does not fail.
enum class ControlKind
{
    Knob,
    Toggle,
    Stepper
};

// The enum has no owned state. Any thread can read its values. Value conversion does not fail.
enum class ControlPlacement
{
    Primary,
    Advanced,
    Hidden
};

// The enum has no owned state. Any thread can read its values. Value conversion does not fail.
enum class Editability
{
    Editable,
    ReadOnly,
    OutOfScope
};

// A catalog entry points to static text. Any thread can copy or read it. Copy operations do not fail.
struct ControlSpec
{
    std::string_view schemaId;
    std::string_view section;
    std::string_view label;
    ControlKind kind;
    ControlPlacement placement;
    Editability editability;
    double minimum, maximum;
    bool rangeKnown;
    double fixtureValue;
    std::string_view fixtureText;
};

// The catalog stays static for the process lifetime. Any thread can read it. The function does not fail.
const std::vector<ControlSpec>& controlCatalog();

// The result points into the static catalog. Any thread can call it. It returns nullptr for an unknown ID.
const ControlSpec* findControl(std::string_view schemaId);

// The result owns its vector storage. Its pointers remain in the static catalog. Any thread can call it.
// The function returns an empty vector for an unknown section. Allocation can throw an exception.
std::vector<const ControlSpec*> controlsInSection(std::string_view section);
} // namespace solstice::ui
