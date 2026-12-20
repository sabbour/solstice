#pragma once

#include "components/ActionButton.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/TextLine.h"
#include "panels/PrismPanel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace solstice::ui
{
/** The state of one PRISM job in the job tray. Any thread can read it. It cannot fail. */
enum class PrismJobState
{
    Running,
    Cancelling,
    Done,
    Stopped,
    Failed
};

/**
 * One PRISM job row. id is the job ID that Cancel sends back, so a late click
 * cannot cancel a newer job. title names the job, for example "Separating
 * 0:12.0 to 0:13.8". detail has the job detail, or the reason of a failure.
 * A value type. Any thread can copy it. Copy can throw an allocation exception.
 */
struct PrismJobRow
{
    juce::String id;
    juce::String title;
    juce::String detail;
    PrismJobState state { PrismJobState::Running };
};

/**
 * The view model of the PRISM job tray. current is the job that runs now, and
 * last is the result of the last job that ended. A value type. Any thread can
 * copy it. Copy can throw an allocation exception.
 */
struct PrismJobTrayModel
{
    std::optional<PrismJobRow> current;
    std::optional<PrismJobRow> last;
};

/**
 * The PRISM job tray. AppShell::setJobTray shows it below the top bar while
 * the PRISM panel is closed. It shows the title JOBS, the number of running
 * jobs, a close button, the current job with Cancel, and the result of the
 * last job. Cancel sends PrismActionKind::Cancel with the ID of the current
 * job, and it is disabled while the job cancels. The close button sends
 * PrismActionKind::CloseJobs. The tray sets its own height to fit the rows
 * and keeps its position and width.
 *
 * The tray shows the model that the app sends and does not change it. It
 * does no file work and calls no service. The app owns the tray. Construct
 * and use it on the JUCE message thread. It writes no disk state. Allocation
 * can throw an exception. Other operations cannot fail.
 */
class PrismJobTray final : public juce::Component
{
public:
    static constexpr const char* titleText { "JOBS" };

    /** Makes the tray with an empty model. */
    PrismJobTray();
    /** Destruction cannot fail. */
    ~PrismJobTray() override;

    /** Shows a model and sets the height that fits it. */
    void setModel(PrismJobTrayModel model);
    /** Returns the last model. */
    const PrismJobTrayModel& model() const noexcept { return model_; }
    /** Sets the one callback for Cancel and close. An empty callback drops each action. */
    void setActionCallback(std::function<void(const PrismAction&)> callback);
    /** Returns the height that fits the model. */
    int preferredHeight() const;

    /** Returns the count caption, for example "1 running". The tray owns it. */
    TextLine& countLine() noexcept { return count_; }
    /** Returns the row of the current job. It shows only with a current job. The tray owns it. */
    ListRow& currentRow() noexcept { return current_; }
    /** Returns Cancel of the current job. It shows only with a current job. The tray owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns the row of the last result. It shows only with a last result. The tray owns it. */
    ListRow& lastRow() noexcept { return last_; }
    /** Returns the close button. The tray owns it. */
    IconButton& closeButton() noexcept { return close_; }

    /** JUCE calls these methods on the message thread. */
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void send(PrismAction action);

    PrismJobTrayModel model_;
    std::function<void(const PrismAction&)> callback_;
    TextLine title_;
    TextLine count_;
    IconButton close_;
    ListRow current_;
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ListRow last_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrismJobTray)
};
} // namespace solstice::ui
