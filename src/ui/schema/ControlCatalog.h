#pragma once

#include <string_view>
#include <vector>

namespace solstice::ui
{
/**
 * The enum owns no state. Any thread can read its values. Value conversion does not fail.
 */
enum class ControlKind
{
    Knob,
    Toggle,
    Stepper
};

/**
 * The enum owns no state. Any thread can read its values. Value conversion does not fail.
 */
enum class ControlPlacement
{
    Primary,
    Advanced,
    Hidden
};

/**
 * The enum owns no state. Any thread can read its values. Value conversion does not fail.
 */
enum class Editability
{
    Editable,
    ReadOnly,
    OutOfScope
};

/**
 * A catalog entry points to static text. Any thread can copy or read it. Copy operations do not fail.
 */
struct ControlSpec
{
    /** Native PARAM id. */
    std::string_view schemaId;
    /** CONTROL_MATRIX section. */
    std::string_view section;
    /** ID without the section prefix when the prefix matches. Otherwise, use the full ID. */
    std::string_view label;
    /** Generated control kind. */
    ControlKind kind;
    /** Generated control placement. */
    ControlPlacement placement;
    /** Schema editability. */
    Editability editability;
    /** Rule range. */
    double minimum, maximum;
    /** False until #6 adds range evidence. */
    bool rangeKnown;
    /** Parsed rawDefault value. */
    double fixtureValue;
    /** RawDefault bytes. */
    std::string_view fixtureText;
};

/**
 * The catalog stays static for the process lifetime. Any thread can read it. The function does not fail.
 */
const std::vector<ControlSpec>& controlCatalog();

/**
 * The result points into the static catalog. Any thread can call it. It returns nullptr for an unknown ID.
 */
const ControlSpec* findControl(std::string_view schemaId);

/**
 * The result owns its vector storage. Its pointers remain in the static catalog. Any thread can call it.
 * The function returns an empty vector for an unknown section. Allocation can throw an exception.
 */
std::vector<const ControlSpec*> controlsInSection(std::string_view section);
} // namespace solstice::ui
