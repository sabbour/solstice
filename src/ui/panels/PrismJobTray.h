#pragma once

#include "components/ActionButton.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/ProgressBar.h"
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
    Failed,
    Interrupted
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
    // The completed fraction of a running job from 0 to 1. A negative value means that the job gives no progress.
    double progress { -1.0 };
    juce::String elapsed;
};

/**
 * The view model of the PRISM job tray. current is the job that runs now, and
 * last is the result of the last job that ended. interrupted is a job that
 * stopped when Solstice closed. Its id names the record that its close button
 * removes and that Retry runs again. interruptedRetry shows Retry on that row.
 * A value type. Any thread can copy it. Copy can throw an allocation
 * exception.
 */
struct PrismJobTrayModel
{
    std::optional<PrismJobRow> current;
    std::optional<PrismJobRow> last;
    std::optional<PrismJobRow> interrupted;
    bool interruptedRetry = false;
};

/**
 * The PRISM job tray. AppShell::setJobTray shows it below the top bar while
 * the PRISM panel is closed. It shows the title JOBS, the number of running
 * jobs, a close button, the current job with Cancel, and the result of the
 * last job. A progress bar below the current job shows its progress when it
 * is 0 or more. With elapsed time and no fraction, the bar shows a moving
 * segment. Cancel sends PrismActionKind::Cancel with the ID of the current
 * job, and it is disabled while the job cancels. A mouse click sends the ID
 * of the job that showed when the button went down, so a job that ends while
 * the button is held is never replaced by the next job. A key or an
 * accessibility press sends the ID of the job that shows now. The close button sends
 * PrismActionKind::CloseJobs. It shows only with a current job or a last
 * result. The interrupted row has no Cancel. Its own close button sends
 * PrismActionKind::CloseInterrupted with the row ID. With interruptedRetry,
 * the row also shows Retry, which sends PrismActionKind::RetryInterrupted
 * with the row ID. Retry is disabled while a current job shows, because PRISM
 * runs one job at a time. The tray sets its own
 * height to fit the rows and keeps its position and width.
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
    /** Returns the progress bar of the current job. It shows when the current job has progress. The tray owns it. */
    ProgressBar& currentProgressBar() noexcept { return currentProgress_; }
    /** Returns Cancel of the current job. It shows only with a current job. The tray owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns the row of the last result. It shows only with a last result. The tray owns it. */
    ListRow& lastRow() noexcept { return last_; }
    /** Returns the close button. The tray owns it. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the row of the interrupted job. It shows only with an interrupted job. The tray owns it. */
    ListRow& interruptedRow() noexcept { return interrupted_; }
    /** Returns the close button of the interrupted row. It shows with that row. The tray owns it. */
    IconButton& closeInterruptedButton() noexcept { return closeInterrupted_; }
    /** Returns Retry of the interrupted row. It shows with interruptedRetry. The tray owns it. */
    ActionButton& retryButton() noexcept { return retry_; }

    /** JUCE calls these methods on the message thread. */
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    // Keeps the job ID of a mouse press on Cancel. The button sends its click before this listener sees mouse up.
    struct CancelPress final : public juce::MouseListener
    {
        explicit CancelPress(PrismJobTray& owner) : owner_(owner) {}
        void mouseDown(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        PrismJobTray& owner_;
        std::optional<juce::String> id;
    };

    void send(PrismAction action);
    void cancel();

    PrismJobTrayModel model_;
    std::function<void(const PrismAction&)> callback_;
    TextLine title_;
    TextLine count_;
    IconButton close_;
    ListRow current_;
    ProgressBar currentProgress_;
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    ListRow last_;
    ListRow interrupted_;
    IconButton closeInterrupted_;
    ActionButton retry_ { "Retry", ActionButton::Variant::Secondary };
    CancelPress press_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrismJobTray)
};
} // namespace solstice::ui
