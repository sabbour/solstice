#pragma once

#include "components/ActionButton.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/MessageBanner.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/** The state of the PRISM source import. Any thread can read it. It cannot fail. */
enum class PrismImportState
{
    Idle,
    Importing,
    Failed
};

/** One waveform column: the lowest and highest sample in [-1, 1]. A value type. Any thread can copy it. */
struct PrismWaveformPeak
{
    float minimum { 0.0f };
    float maximum { 0.0f };
};

/** One recent source row. A value type. Any thread can copy it. Copy can throw an allocation exception. */
struct PrismSourceRow
{
    juce::String id;
    juce::String name;
    juce::String detail; // for example "0:48, 44.1 kHz, stereo"
};

/**
 * The view model of the PRISM panel. activity names the job while state is
 * Importing. error has the reason while state is Failed. An empty sourceId
 * shows no waveform. A value type. Any thread can make and copy it. Copy can
 * throw an allocation exception.
 */
struct PrismPanelModel
{
    PrismImportState state { PrismImportState::Idle };
    juce::String activity;
    juce::String error;
    juce::String sourceId;
    juce::String sourceName;
    juce::String sourceDetail;
    double durationSeconds { 0.0 };
    std::vector<PrismWaveformPeak> waveform;
    std::vector<PrismSourceRow> recent;
};

/** One user action of the PRISM panel. Any thread can read it. It cannot fail. */
enum class PrismActionKind
{
    OpenFile,     // Open file
    DropFile,     // a file drop. value has the full path.
    Cancel,       // Cancel of the running import
    SelectSource, // a recent source row. value has the source ID.
    Close         // the close button or Escape
};

/** One action and its value. A value type. Copy can throw an allocation exception. */
struct PrismAction
{
    PrismActionKind kind { PrismActionKind::OpenFile };
    juce::String value;
};

/**
 * The PRISM panel at the right edge of the editor canvas. AppShell::setSidePanel
 * shows it. It has the title and close button, a drop target with Open
 * file, the import activity with Cancel, an error banner, the waveform of
 * the open source, and the recent sources.
 *
 * The panel shows the model that the app sends and does not change it. It
 * does no file work and calls no service. A file drop over the panel sends
 * DropFile with the first file. The owner checks the file type.
 *
 * The app owns the panel. Construct and use it on the JUCE message thread.
 * It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class PrismPanel final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    static constexpr const char* titleText { "PRISM" };
    static constexpr const char* dropText { "Drop a WAV file here" };
    static constexpr int maximumRecentRows { 5 };

    /** Makes the panel with an empty model. */
    PrismPanel();
    /** Destruction cannot fail. */
    ~PrismPanel() override;

    /** Shows a model. */
    void setModel(PrismPanelModel model);
    /** Returns the last model. */
    const PrismPanelModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(std::function<void(const PrismAction&)> callback);

    /** Returns the Open file button. The panel owns it. */
    ActionButton& openButton() noexcept { return open_; }
    /** Returns the Cancel button. It shows only while state is Importing. The panel owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }
    /** Returns the close button. The panel owns it. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the error banner. It shows only while state is Failed. The panel owns it. */
    MessageBanner& errorBanner() noexcept { return error_; }
    /** Returns the recent source row at an index below maximumRecentRows. The panel owns it. */
    ListRow& recentRow(std::size_t index) noexcept { return *recent_[index]; }
    /** Returns the waveform view. It shows only with a source. The panel owns it. */
    juce::Component& waveformView() noexcept;

    /** JUCE calls these methods on the message thread. */
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    class Waveform;

    void send(PrismAction action);
    void update();
    juce::Rectangle<int> dropArea() const;

    PrismPanelModel model_;
    std::function<void(const PrismAction&)> callback_;
    ActionButton open_ { "Open file", ActionButton::Variant::Primary };
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    IconButton close_;
    ListRow activity_;
    MessageBanner error_;
    std::unique_ptr<Waveform> waveform_;
    std::vector<std::unique_ptr<ListRow>> recent_;
    bool dragging_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrismPanel)
};
} // namespace solstice::ui
