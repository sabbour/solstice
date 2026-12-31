#include "panels/PrismJobTray.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"
#include "theme/Tokens.h"

namespace solstice::ui
{
namespace
{
constexpr int padding { tokens::space::md };

juce::String statusText(PrismJobState state)
{
    switch (state)
    {
    case PrismJobState::Running: return "Running";
    case PrismJobState::Cancelling: return "Cancelling";
    case PrismJobState::Done: return "Done";
    case PrismJobState::Stopped: return "Stopped";
    case PrismJobState::Failed: return "Failed";
    case PrismJobState::Interrupted: return "Interrupted";
    }
    return {};
}

StatusTone statusTone(PrismJobState state)
{
    switch (state)
    {
    case PrismJobState::Running: return StatusTone::Information;
    case PrismJobState::Done: return StatusTone::Success;
    case PrismJobState::Failed: return StatusTone::Error;
    case PrismJobState::Interrupted: return StatusTone::Warning;
    case PrismJobState::Cancelling:
    case PrismJobState::Stopped: return StatusTone::Caption;
    }
    return StatusTone::Caption;
}

ListRowModel rowModel(const juce::String& id, const PrismJobRow& row, bool busy, int trailingWidth)
{
    ListRowModel model;
    model.id = id;
    model.title = row.title;
    model.detail = row.detail;
    model.statusText = row.elapsed.isNotEmpty() ? row.elapsed : statusText(row.state);
    model.statusTone = statusTone(row.state);
    model.busy = busy;
    model.trailingWidth = trailingWidth;
    return model;
}
} // namespace

PrismJobTray::PrismJobTray() : title_(tokens::type::sectionTitle), count_(tokens::type::caption, juce::Justification::centredRight)
{
    setTitle("PRISM jobs");
    setFocusContainerType(FocusContainerType::focusContainer);
    setWantsKeyboardFocus(false);

    title_.setText(titleText);
    close_.setModel({ "prism.jobs.close", "Close PRISM jobs", Icon::Close, false });
    close_.setEventCallback([this](const ItemEvent&) { send({ PrismActionKind::CloseJobs, {} }); });
    cancel_.setCompact(true);
    cancel_.onClick = [this] { cancel(); };
    cancel_.addMouseListener(&press_, false);
    closeInterrupted_.setModel({ "prism.jobs.interrupted.close", "Close the interrupted job", Icon::Close, false, true, false, false, true });
    closeInterrupted_.setEventCallback([this](const ItemEvent&) {
        if (model_.interrupted)
            send({ PrismActionKind::CloseInterrupted, model_.interrupted->id });
    });
    retry_.setCompact(true);
    retry_.onClick = [this] {
        if (model_.interrupted && model_.interruptedRetry)
            send({ PrismActionKind::RetryInterrupted, model_.interrupted->id });
    };

    addAndMakeVisible(title_);
    addAndMakeVisible(count_);
    addAndMakeVisible(close_);
    addChildComponent(current_);
    addChildComponent(currentProgress_);
    addChildComponent(cancel_);
    addChildComponent(last_);
    addChildComponent(interrupted_);
    addChildComponent(closeInterrupted_);
    addChildComponent(retry_);
    setModel({});
}

PrismJobTray::~PrismJobTray()
{
    cancel_.removeMouseListener(&press_);
}

void PrismJobTray::CancelPress::mouseDown(const juce::MouseEvent&)
{
    id = owner_.model_.current ? owner_.model_.current->id : juce::String();
}

void PrismJobTray::CancelPress::mouseUp(const juce::MouseEvent&)
{
    id.reset();
}

void PrismJobTray::cancel()
{
    const auto id = press_.id ? *press_.id : model_.current ? model_.current->id : juce::String();
    press_.id.reset();
    if (id.isNotEmpty())
        send({ PrismActionKind::Cancel, id });
}

void PrismJobTray::setModel(PrismJobTrayModel model)
{
    model_ = std::move(model);
    count_.setText(juce::String(model_.current ? 1 : 0) + " running");

    const auto current = model_.current.has_value();
    if (current)
        current_.setModel(rowModel("prism.jobs.current", *model_.current, true,
                                   cancel_.preferredWidth(tokens::space::md) + tokens::space::md));
    current_.setVisible(current);
    const auto moving = current && model_.current->elapsed.isNotEmpty() && model_.current->progress < 0.0;
    if (current)
        currentProgress_.setTitle(model_.current->title + " progress");
    if (moving)
        currentProgress_.setIndeterminate();
    else
        currentProgress_.setValue(current ? model_.current->progress : 0.0);
    currentProgress_.setVisible(moving || (current && model_.current->progress >= 0.0));
    cancel_.setVisible(current);
    cancel_.setEnabled(current && model_.current->state == PrismJobState::Running);

    if (model_.last)
    {
        last_.setModel(rowModel("prism.jobs.last", *model_.last, false, 0));
        last_.setTooltip(model_.last->detail);
    }
    last_.setVisible(model_.last.has_value());

    const auto interrupted = model_.interrupted.has_value();
    const auto retry = interrupted && model_.interruptedRetry;
    if (interrupted)
    {
        auto trailing = closeInterrupted_.preferredSize() + tokens::space::md;
        if (retry)
            trailing += retry_.preferredWidth(tokens::space::md) + tokens::space::sm;
        interrupted_.setModel(rowModel("prism.jobs.interrupted", *model_.interrupted, false, trailing));
        interrupted_.setTooltip(model_.interrupted->detail);
    }
    interrupted_.setVisible(interrupted);
    closeInterrupted_.setVisible(interrupted);
    retry_.setVisible(retry);
    retry_.setEnabled(retry && !current);
    // The interrupted row has its own close button, so the tray close shows only for the jobs of this session.
    close_.setVisible(current || model_.last.has_value());

    setSize(getWidth(), preferredHeight());
    resized();
    repaint();
}

void PrismJobTray::setActionCallback(std::function<void(const PrismAction&)> callback)
{
    callback_ = std::move(callback);
}

int PrismJobTray::preferredHeight() const
{
    auto height = padding * 2 + close_.preferredSize();
    if (model_.current)
        height += tokens::space::sm + current_.preferredHeight();
    if (currentProgress_.isVisible())
        height += tokens::space::sm;
    if (model_.interrupted)
        height += tokens::space::sm + interrupted_.preferredHeight();
    if (model_.last)
        height += tokens::space::sm + last_.preferredHeight();
    return height;
}

void PrismJobTray::send(PrismAction action)
{
    if (callback_)
        callback_(action);
}

void PrismJobTray::paint(juce::Graphics& graphics)
{
    const auto bounds = getLocalBounds().toFloat().reduced(tokens::size::hairline / 2.0f);
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRoundedRectangle(bounds, tokens::size::controlRadius);
    graphics.setColour(colour(tokens::colour::activeTrack));
    graphics.drawRoundedRectangle(bounds, tokens::size::controlRadius, tokens::size::hairline);
}

void PrismJobTray::resized()
{
    auto area = getLocalBounds().reduced(padding);
    auto header = area.removeFromTop(close_.preferredSize());
    close_.setBounds(header.removeFromRight(close_.preferredSize()));
    header.removeFromRight(tokens::space::sm);
    const auto lineHeight = tokens::type::sectionTitle.lineHeight;
    const auto titleWidth = header.getWidth() / 2;
    title_.setBounds(header.removeFromLeft(titleWidth).withSizeKeepingCentre(titleWidth, lineHeight));
    count_.setBounds(header.withSizeKeepingCentre(header.getWidth(), lineHeight));

    if (current_.isVisible())
    {
        area.removeFromTop(tokens::space::sm);
        const auto row = area.removeFromTop(current_.preferredHeight());
        current_.setBounds(row);
        const auto cancelWidth = cancel_.preferredWidth(tokens::space::md);
        cancel_.setBounds(row.withTrimmedRight(tokens::space::md)
                              .removeFromRight(cancelWidth)
                              .withSizeKeepingCentre(cancelWidth, cancel_.preferredHeight()));
        if (currentProgress_.isVisible())
            currentProgress_.setBounds(area.removeFromTop(tokens::space::sm));
    }
    if (interrupted_.isVisible())
    {
        area.removeFromTop(tokens::space::sm);
        const auto row = area.removeFromTop(interrupted_.preferredHeight());
        interrupted_.setBounds(row);
        const auto size = closeInterrupted_.preferredSize();
        auto trailing = row.withTrimmedRight(tokens::space::md);
        closeInterrupted_.setBounds(trailing.removeFromRight(size).withSizeKeepingCentre(size, size));
        if (retry_.isVisible())
        {
            trailing.removeFromRight(tokens::space::sm);
            const auto retryWidth = retry_.preferredWidth(tokens::space::md);
            retry_.setBounds(trailing.removeFromRight(retryWidth).withSizeKeepingCentre(retryWidth, retry_.preferredHeight()));
        }
    }
    if (last_.isVisible())
    {
        area.removeFromTop(tokens::space::sm);
        last_.setBounds(area.removeFromTop(last_.preferredHeight()));
    }
}
} // namespace solstice::ui
