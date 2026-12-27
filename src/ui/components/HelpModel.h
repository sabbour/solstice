#pragma once

#include "schema/ControlCatalog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace solstice::ui
{
/** The display range of a value control. The texts use the same format as the control. */
struct HelpEndpoints
{
    juce::String minimum;
    juce::String maximum;
    /** What the low end of the range does. Empty text gives no line. */
    juce::String lowEffect;
    /** What the high end of the range does. Empty text gives no line. */
    juce::String highEffect;
};

/** The choice labels of a selector, in menu order. */
struct HelpChoices
{
    juce::StringArray labels;
};

/** The state that a help notice explains. */
enum class HelpNoticeKind
{
    PlayOnly,
    Unsupported,
    DisabledDependency,
    LivePerformance,
    InvalidInput,
    Prism
};

/** One reason why a control is read-only, disabled, live, or marked by PRISM. The owner of the state supplies the text. */
struct HelpNotice
{
    HelpNoticeKind kind { HelpNoticeKind::DisabledDependency };
    juce::String reason;
    /** The next action that removes the state. Empty text gives no action. */
    juce::String nextAction;
};

/**
 * The help of one control, page, or dialog. The tooltip shows the title, the
 * value, the notices, the summary, and the domain. HelpView shows the title,
 * the notices, the summary, and the detail. A value type. Any thread can copy
 * it.
 */
struct HelpModel
{
    /** Stable schema or UI ID. A state change keeps the same ID. */
    juce::String id;
    juce::String title;
    juce::String summary;
    juce::String detail;
    /** Formatted current value from the same view model that draws the control. */
    std::optional<juce::String> value;
    std::variant<std::monostate, HelpEndpoints, HelpChoices> domain;
    std::vector<HelpNotice> notices;
};

/** Selectors with more choices than this show the choice count in the tooltip and the full list in HelpView. */
inline constexpr int tooltipChoiceLimit { 8 };

/**
 * Returns the tooltip text of a help model: the title and the value, each
 * notice, the summary, and the range or the choices. A notice comes before
 * the summary, so the tooltip of an unavailable control starts with the
 * reason. Any thread can call it. It cannot fail. Allocation can throw an
 * exception.
 */
juce::String tooltipText(const HelpModel& model);

/**
 * Returns the full text of a help model in reading order: the title, each
 * notice, the summary, the detail, and the choices. HelpView uses it as the
 * accessible description. Any thread can call it. Allocation can throw an
 * exception.
 */
juce::String helpText(const HelpModel& model);

/**
 * Returns the accessible description of a help model: each notice, the
 * summary, the detail, and the domain. The title and the value have their
 * own accessible properties, so the text does not include them. Any thread
 * can call it. Allocation can throw an exception.
 */
juce::String descriptionText(const HelpModel& model);

/**
 * Returns the domain lines of a help model: the range and the effect at each
 * end, or the full choice list. No domain gives empty text. Any thread can
 * call it. Allocation can throw an exception.
 */
juce::String domainText(const HelpModel& model);

/** Returns the visible name of a notice kind, for example "Play-only". Any thread can call it. */
juce::String noticeName(HelpNoticeKind kind);

/**
 * Returns a help model with the text of a catalog topic. The topic gives no
 * value and no notices. The low and high effects give an endpoint domain
 * with empty range texts. Any thread can call it. Allocation can throw an
 * exception.
 */
HelpModel helpModel(const HelpSpec& topic);

/**
 * Returns the help model of a catalog ID with a value and notices. An ID
 * that is not in the catalog gives nothing. Any thread can call it.
 * Allocation can throw an exception.
 */
std::optional<HelpModel> catalogHelp(std::string_view id, std::optional<juce::String> value = std::nullopt,
                                     std::vector<HelpNotice> notices = {});

/**
 * A component that supplies help. AppShell finds the nearest help target
 * above the component under the pointer or in keyboard focus. AppShell calls
 * helpModel on the JUCE message thread just before it shows the help, so the
 * model follows the current state. An empty result means no help for now.
 * The implementation must not send an action or change state.
 */
class HelpTarget
{
public:
    virtual ~HelpTarget() = default;

    /** Returns the current help, or nothing. Called on the JUCE message thread. */
    virtual std::optional<HelpModel> helpModel() const = 0;
};

/**
 * A help target that keeps a copy of its model. A primitive sets the model
 * from its typed props. Call it on the JUCE message thread. It cannot fail.
 */
class SettableHelpTarget : public HelpTarget
{
public:
    /** Replaces the model. Nothing removes the help. */
    void setHelpModel(std::optional<HelpModel> model) { model_ = std::move(model); }
    /** Returns the model copy. */
    std::optional<HelpModel> helpModel() const override { return model_; }

private:
    std::optional<HelpModel> model_;
};

/**
 * Gives a button, a row, or a label its help. A SettableHelpTarget keeps a
 * copy of the model. The accessible description of the control becomes the
 * value and descriptionText of the model, so a screen reader reads each
 * notice and the explanation. This also applies to a disabled control,
 * which keeps its accessible description. A value primitive takes its help
 * from ControlModel::help, so do not use this function for it. An empty
 * model removes the help and clears the description. The caller owns the
 * control. Call it on the JUCE message thread. It sends no action.
 * Allocation can throw an exception.
 */
void attachHelp(juce::Component& control, const std::optional<HelpModel>& model);
} // namespace solstice::ui
