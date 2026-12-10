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
 * The enum owns no state. Any thread can read its values. Value conversion does not fail.
 */
enum class DisplayFormula
{
    None,
    Raw,
    Choice,
    Linear,
    ClampedLinear,
    Cubic,
    Exponential,
    Square,
    GainDb
};

/**
 * The transform points to a generated formula and owned parameter values.
 * Any thread can read it. Conversion functions reject values outside finite inverse domains.
 */
struct DisplayTransform
{
    DisplayFormula formula = DisplayFormula::None;
    double scale = 1.0;
    double offset = 0.0;
    double base = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    double gainMultiplier = 1.0;
};

/**
 * One enum value. The catalog owns the static label and raw token.
 * Any thread can read both values.
 */
struct EnumChoice
{
    std::string_view raw;
    std::string_view label;
};

/**
 * One display or edit dependency. The catalog owns the static field ID and raw token.
 * Any thread can read both values.
 */
struct ControlDependency
{
    std::string_view fieldId;
    std::string_view raw;
};

/**
 * A catalog entry points to static text and owns small generated value vectors.
 * Any thread can copy or read it. Copy operations can throw an allocation exception.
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
    /** Confirmed or display range. */
    double minimum, maximum;
    /** True when export evidence confirms the range or enum. */
    bool rangeKnown;
    /** Confirmed step, or zero for a continuous range. */
    double step;
    /** Confirmed raw range tokens, or empty strings for an enum or unconfirmed range. */
    std::string_view minimumText, maximumText;
    /** Confirmed enum values in index order. */
    std::vector<EnumChoice> choices;
    /** Confirmed display unit. */
    std::string_view unit;
    /** Generated display and inverse formula. */
    DisplayTransform displayTransform;
    /** Fields and raw values that make display and editing available. */
    std::vector<ControlDependency> dependencies;
    /** Host limit shown with the control value. */
    std::string_view studioPlayerNote;
    /** Scale from a written value to the Studio Player VST3 readback. */
    double studioPlayerReadScale = 1.0;
    /** MODMATRIX destination whose weight uses the same VST3 scale. */
    std::string_view studioPlayerModulationDestination;
    /** Confirming export paths. */
    std::vector<std::string_view> evidence;
    /** Parsed rawDefault value. */
    double fixtureValue;
    /** RawDefault bytes. */
    std::string_view fixtureText;
};

/**
 * One generated help topic. The catalog owns all text and ID views for the
 * process lifetime. Any thread can read a topic. Lookup does not fail.
 */
struct HelpSpec
{
    /** Stable schema or UI ID. */
    std::string_view id;
    /** Exact label from the editor interface specification. */
    std::string_view title;
    /** Short purpose text for a tooltip. */
    std::string_view summary;
    /** Extended text for the Help strip. */
    std::string_view detail;
    /** Meaning of the low value, when the schema gives a useful meaning. */
    std::string_view lowEffect;
    /** Meaning of the high value, when the schema gives a useful meaning. */
    std::string_view highEffect;
    /** Stable IDs of related controls. */
    std::vector<std::string_view> relatedControlIds;
    /** Labels of related controls, in relatedControlIds order. */
    std::vector<std::string_view> relatedControlLabels;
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

/**
 * The catalog stays static for the process lifetime. Any thread can read it. The function does not fail.
 */
const std::vector<HelpSpec>& helpCatalog();

/**
 * The result points into the static help catalog. Any thread can call it.
 * It returns nullptr for an unknown stable ID.
 */
const HelpSpec* findHelp(std::string_view id);

/**
 * Returns the spec of a source field, including the per-source fields that
 * the generated catalog lists for only one source. The schema export shows
 * the Noise fields only on Source 6, the Granular fields only on Source 3,
 * and the Sampler fields only on Sources 4 and 5. For an ID of the form
 * "Source N Noise ...", "Source N Sampler ...", or "Source N Granular ...",
 * with N from 1 to 6, the function returns a copy of the catalog spec of the
 * lowest source that has the field. The copy has the ID and section of
 * Source N, Primary placement, and no export evidence. It is Editable, except
 * a choice field with no confirmed choices, which stays ReadOnly. A catalog
 * spec that is Editable with export evidence is returned as it is. Each
 * other ID gives the result of findControl.
 *
 * The result points into static storage for the process lifetime. Any thread
 * can call it. The first call builds the table. Allocation can throw an
 * exception. It returns nullptr for an unknown ID.
 */
const ControlSpec* findSourceControl(std::string_view schemaId);

/**
 * Returns true for a per-source copy from findSourceControl. Such a spec has
 * no export evidence, so an edit must change only a value that the document
 * stores. Use planStoredControlRawValue for it. Any thread can call it. It
 * cannot fail.
 */
bool storedSourceControl(const ControlSpec& spec);

/**
 * Returns the specs of the fields of one source type for one source, in
 * catalog order. source is 1 to 6. type is "Noise", "Sampler", or
 * "Granular". Each spec comes from findSourceControl. Another source or type
 * gives an empty vector. Any thread can call it. Allocation can throw an
 * exception.
 */
std::vector<const ControlSpec*> sourceTypeControls(int source, std::string_view type);

/**
 * Returns the help topic of a source field. A per-source copy from
 * findSourceControl that has no topic of its own gets the topic of the
 * catalog field that it copies. Each other ID gives the result of findHelp.
 * The result points into the static help catalog. Any thread can call it.
 * It returns nullptr for an unknown ID.
 */
const HelpSpec* findSourceHelp(std::string_view id);
} // namespace solstice::ui
