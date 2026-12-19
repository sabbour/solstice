#include "panels/PrismPanel.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int padding { tokens::space::lg };
constexpr int dropHeight { tokens::canvas::prism::dropHeight };
constexpr int waveformHeight { tokens::canvas::prism::waveformHeight };
constexpr int bannerHeight { tokens::size::controlHeight + tokens::space::sm };
const juce::String subtitleText { "Recreate a sound from a song." };
const juce::String dropCaption { "WAV files only. Audio stays on this computer." };
const juce::String emptyRecentText { "Sources that you open show here. They open again without a new import." };
const juce::String footerText { "Audio stays on this computer." };
const juce::String toolsCaption { "Download these files to one folder, then choose it." };
const juce::String searchDetail { "Only the search text goes to YouTube." };
const juce::String permissionText { "I have permission to use this audio" };

juce::String clockText(double seconds)
{
    const auto total = juce::jmax(0, static_cast<int>(std::lround(seconds)));
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

// The top of a section: its title and the space above it.
juce::Rectangle<int> takeSection(juce::Rectangle<int>& area)
{
    area.removeFromTop(tokens::space::xl);
    const auto title = area.removeFromTop(tokens::type::sectionTitle.lineHeight);
    area.removeFromTop(tokens::space::sm);
    return title;
}
} // namespace

// Draws the waveform columns of the open source in a recessed well. It sends no action.
class PrismPanel::Waveform final : public juce::Component
{
public:
    Waveform()
    {
        setTitle("Source waveform");
        setInterceptsMouseClicks(false, false);
    }

    void setPeaks(const std::vector<PrismWaveformPeak>& peaks, const juce::String& description)
    {
        peaks_ = peaks;
        setDescription(description);
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto bounds = getLocalBounds().toFloat();
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(bounds, tokens::size::insetRadius);
        drawInsetFrame(graphics, bounds);

        const auto inner = bounds.reduced(tokens::space::sm, tokens::space::sm);
        const auto centre = inner.getCentreY();
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(inner.getX(), centre, inner.getWidth(), tokens::size::hairline);
        if (peaks_.empty())
            return;

        // One column per pixel. Each column takes the widest peak of the buckets under it.
        const auto columns = juce::jmax(1, static_cast<int>(inner.getWidth()));
        const auto half = inner.getHeight() * 0.5f;
        graphics.setColour(colour(tokens::colour::secondaryInk));
        for (int column = 0; column < columns; ++column)
        {
            const auto first = static_cast<std::size_t>(column) * peaks_.size() / static_cast<std::size_t>(columns);
            const auto last = juce::jmax(first + 1, static_cast<std::size_t>(column + 1) * peaks_.size() / static_cast<std::size_t>(columns));
            auto low = 0.0f;
            auto high = 0.0f;
            for (auto index = first; index < last && index < peaks_.size(); ++index)
            {
                low = juce::jmin(low, peaks_[index].minimum);
                high = juce::jmax(high, peaks_[index].maximum);
            }
            const auto top = centre - juce::jlimit(0.0f, 1.0f, high) * half;
            const auto bottom = centre - juce::jlimit(-1.0f, 0.0f, low) * half;
            graphics.fillRect(inner.getX() + static_cast<float>(column), top, 1.0f, juce::jmax(tokens::size::hairline, bottom - top));
        }
    }

private:
    std::vector<PrismWaveformPeak> peaks_;
};

PrismPanel::PrismPanel() : waveform_(std::make_unique<Waveform>())
{
    setTitle(titleText);
    setFocusContainerType(FocusContainerType::focusContainer);
    setWantsKeyboardFocus(false);

    close_.setModel({ "prism.close", "Close PRISM", Icon::Close, false });
    close_.setEventCallback([this](const ItemEvent&) { send({ PrismActionKind::Close, {} }); });
    open_.onClick = [this] { send({ PrismActionKind::OpenFile, {} }); };
    cancel_.setCompact(true);
    cancel_.onClick = [this] { send({ PrismActionKind::Cancel, {} }); };

    addAndMakeVisible(close_);
    addAndMakeVisible(open_);
    addChildComponent(activity_);
    addChildComponent(cancel_);
    addChildComponent(error_);
    addChildComponent(*waveform_);

    for (int index = 0; index < maximumToolFiles; ++index)
    {
        auto link = std::make_unique<LinkButton>(juce::String(), tokens::type::detail);
        auto* raw = link.get();
        link->onClick = [this, raw]
        {
            const auto index = static_cast<std::size_t>(std::find_if(toolLinks_.begin(), toolLinks_.end(),
                                                                     [raw](const auto& entry) { return entry.get() == raw; })
                                                        - toolLinks_.begin());
            if (index < model_.youtube.toolFiles.size())
                send({ PrismActionKind::OpenLink, model_.youtube.toolFiles[index].url });
        };
        addChildComponent(*link);
        toolLinks_.push_back(std::move(link));
    }
    chooseTools_.onClick = [this] { send({ PrismActionKind::ChooseToolFolder, {} }); };
    addChildComponent(chooseTools_);
    search_.setEventCallback([this](const TextEvent& event)
    {
        if (event.gesture == TextGesture::Commit && event.text.trim().isNotEmpty())
            send({ PrismActionKind::Search, event.text.trim() });
    });
    searchButton_.onClick = [this]
    {
        if (search_.text().trim().isNotEmpty())
            send({ PrismActionKind::Search, search_.text().trim() });
    };
    addChildComponent(search_);
    addChildComponent(searchButton_);
    for (int index = 0; index < maximumSearchRows; ++index)
    {
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this](const ItemEvent& event)
        {
            if (event.gesture == ItemGesture::Select)
                send({ PrismActionKind::SelectResult, event.id });
        });
        addChildComponent(*row);
        results_.push_back(std::move(row));
    }
    permission_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset)
            send({ PrismActionKind::SetPermission, event.value >= 0.5 ? "1" : "0" });
    });
    import_.onClick = [this] { send({ PrismActionKind::ImportResult, model_.youtube.selectedId }); };
    addChildComponent(permission_);
    addChildComponent(import_);
    for (int index = 0; index < maximumRecentRows; ++index)
    {
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this](const ItemEvent& event)
        {
            if (event.gesture == ItemGesture::Select)
                send({ PrismActionKind::SelectSource, event.id });
        });
        addChildComponent(*row);
        recent_.push_back(std::move(row));
    }
    update();
}

PrismPanel::~PrismPanel() = default;

void PrismPanel::setModel(PrismPanelModel model)
{
    model_ = std::move(model);
    update();
}

void PrismPanel::setActionCallback(std::function<void(const PrismAction&)> callback)
{
    callback_ = std::move(callback);
}

juce::Component& PrismPanel::waveformView() noexcept
{
    return *waveform_;
}

void PrismPanel::send(PrismAction action)
{
    if (callback_)
        callback_(action);
}

void PrismPanel::update()
{
    const auto importing = model_.state == PrismImportState::Importing;
    ListRowModel activity;
    activity.id = "prism.activity";
    activity.title = model_.activity;
    activity.detail = model_.activityDetail.isNotEmpty() ? model_.activityDetail : juce::String("Copying the file and reading the waveform.");
    activity.busy = true;
    activity.trailingWidth = cancel_.preferredWidth(tokens::space::md) + tokens::space::md;
    activity_.setModel(activity);
    activity_.setVisible(importing);
    cancel_.setVisible(importing);
    open_.setEnabled(!importing);

    error_.setMessage(model_.error, StatusTone::Error);
    error_.setVisible(model_.state == PrismImportState::Failed && model_.error.isNotEmpty());

    updateYouTube(importing);

    const auto hasSource = model_.sourceId.isNotEmpty();
    waveform_->setPeaks(model_.waveform, model_.sourceName + ", " + clockText(model_.durationSeconds));
    waveform_->setVisible(hasSource);

    for (std::size_t index = 0; index < recent_.size(); ++index)
    {
        auto& row = *recent_[index];
        if (index >= model_.recent.size())
        {
            row.setVisible(false);
            continue;
        }
        const auto& source = model_.recent[index];
        ListRowModel rowModel;
        rowModel.id = source.id;
        rowModel.title = source.name;
        rowModel.detail = source.detail;
        rowModel.selected = source.id == model_.sourceId;
        rowModel.enabled = !importing;
        row.setModel(rowModel);
        row.setVisible(true);
    }
    resized();
    repaint();
}

void PrismPanel::updateYouTube(bool busy)
{
    const auto& youtube = model_.youtube;
    const auto needsTools = youtube.state == PrismYouTubeState::NeedsTools;
    const auto ready = youtube.state == PrismYouTubeState::Ready;

    for (std::size_t index = 0; index < toolLinks_.size(); ++index)
    {
        auto& link = *toolLinks_[index];
        const auto shown = needsTools && index < youtube.toolFiles.size();
        if (shown)
        {
            const auto& file = youtube.toolFiles[index];
            link.setButtonText(file.name);
            link.setTitle(file.name);
            link.setDescription(file.detail);
            link.setTooltip(file.url);
        }
        link.setVisible(shown);
    }
    chooseTools_.setVisible(needsTools);
    chooseTools_.setEnabled(!busy && !youtube.toolFiles.empty());

    TextModel search;
    search.id = "prism.youtube.search";
    search.label = "Search YouTube";
    search.labelVisible = false;
    search.placeholder = "Search YouTube";
    search.text = youtube.query;
    search.detail = searchDetail;
    search.enabled = !busy;
    search_.setModel(search);
    search_.setVisible(ready);
    searchButton_.setVisible(ready);
    searchButton_.setEnabled(!busy);

    for (std::size_t index = 0; index < results_.size(); ++index)
    {
        auto& row = *results_[index];
        if (!ready || index >= youtube.results.size())
        {
            row.setVisible(false);
            continue;
        }
        const auto& result = youtube.results[index];
        ListRowModel rowModel;
        rowModel.id = result.id;
        rowModel.title = result.title;
        rowModel.detail = result.detail;
        rowModel.selected = result.id == youtube.selectedId;
        rowModel.enabled = !busy;
        row.setModel(rowModel);
        row.setVisible(true);
    }

    const auto chosen = ready && !youtube.results.empty();
    ControlModel permission;
    permission.id = "prism.youtube.permission";
    permission.label = permissionText;
    permission.value = youtube.permission ? 1.0 : 0.0;
    permission.maximum = 1.0;
    permission.enabled = !busy && youtube.selectedId.isNotEmpty();
    permission_.setModel(permission);
    permission_.setVisible(chosen);
    import_.setVisible(chosen);
    import_.setEnabled(!busy && youtube.permission && youtube.selectedId.isNotEmpty());
}

juce::Rectangle<int> PrismPanel::footerArea() const
{
    return getLocalBounds().reduced(padding, 0).removeFromBottom(tokens::space::xl + tokens::type::caption.lineHeight)
        .withHeight(tokens::type::caption.lineHeight);
}

void PrismPanel::layoutYouTube(juce::Rectangle<int>& area)
{
    toolDetails_.clear();
    youtubeCaption_ = {};
    youtubeMessage_ = {};
    if (model_.youtube.state == PrismYouTubeState::Unavailable)
    {
        youtubeArea_ = {};
        return;
    }
    const auto top = area.getY();
    takeSection(area);
    if (model_.youtube.state == PrismYouTubeState::NeedsTools)
    {
        youtubeCaption_ = area.removeFromTop(tokens::type::caption.lineHeight);
        for (auto& link : toolLinks_)
        {
            if (!link->isVisible())
                continue;
            area.removeFromTop(tokens::space::xs);
            const auto line = area.removeFromTop(tokens::type::detail.lineHeight);
            link->setBounds(line.withWidth(juce::jmin(line.getWidth(), link->preferredWidth())));
            toolDetails_.push_back(area.removeFromTop(tokens::type::caption.lineHeight));
        }
        if (!model_.youtube.message.isEmpty())
            youtubeMessage_ = area.removeFromTop(tokens::type::caption.lineHeight);
        area.removeFromTop(tokens::space::sm);
        chooseTools_.setBounds(area.removeFromTop(chooseTools_.preferredHeight())
                                   .withWidth(chooseTools_.preferredWidth(tokens::space::lg)));
    }
    else
    {
        auto row = area.removeFromTop(search_.preferredHeight());
        const auto buttonWidth = searchButton_.preferredWidth(tokens::space::lg);
        auto button = row.removeFromRight(buttonWidth);
        row.removeFromRight(tokens::space::sm);
        search_.setBounds(row);
        const auto well = search_.wellBounds().translated(row.getX(), row.getY());
        searchButton_.setBounds(button.withY(well.getY()).withHeight(well.getHeight()));
        area.removeFromTop(tokens::space::sm);
        for (auto& result : results_)
            if (result->isVisible())
                result->setBounds(area.removeFromTop(result->preferredHeight()));
        if (permission_.isVisible())
        {
            area.removeFromTop(tokens::space::sm);
            auto line = area.removeFromTop(juce::jmax(permission_.preferredHeight(), import_.preferredHeight()));
            const auto importWidth = import_.preferredWidth(tokens::space::lg);
            import_.setBounds(line.removeFromRight(importWidth).withSizeKeepingCentre(importWidth, import_.preferredHeight()));
            line.removeFromRight(tokens::space::sm);
            permission_.setBounds(line.withSizeKeepingCentre(line.getWidth(), permission_.preferredHeight()));
        }
        else if (model_.youtube.message.isNotEmpty())
        {
            youtubeMessage_ = area.removeFromTop(tokens::type::caption.lineHeight);
        }
    }
    youtubeArea_ = getLocalBounds().withTop(top).withBottom(area.getY());
}

juce::Rectangle<int> PrismPanel::dropArea() const
{
    auto area = getLocalBounds().reduced(padding, 0);
    area.removeFromTop(tokens::editor::topBarHeight + tokens::space::md + tokens::type::pageSubtitle.lineHeight + tokens::space::md);
    return area.removeFromTop(dropHeight);
}

void PrismPanel::resized()
{
    const auto header = getLocalBounds().removeFromTop(tokens::editor::topBarHeight);
    const auto closeSize = close_.preferredSize();
    close_.setBounds(header.withTrimmedRight(tokens::space::sm).removeFromRight(closeSize).withSizeKeepingCentre(closeSize, closeSize));

    const auto drop = dropArea();
    const auto openWidth = open_.preferredWidth(tokens::space::xl);
    open_.setBounds(juce::Rectangle<int>(openWidth, open_.preferredHeight())
                        .withCentre({ drop.getCentreX(), drop.getY() + tokens::canvas::prism::dropButtonCentre }));

    auto area = getLocalBounds().reduced(padding, 0).withTop(drop.getBottom());
    if (activity_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        const auto row = area.removeFromTop(activity_.preferredHeight());
        activity_.setBounds(row);
        const auto cancelWidth = cancel_.preferredWidth(tokens::space::md);
        cancel_.setBounds(row.withTrimmedRight(tokens::space::md).removeFromRight(cancelWidth)
                              .withSizeKeepingCentre(cancelWidth, cancel_.preferredHeight()));
    }
    if (error_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        error_.setBounds(area.removeFromTop(bannerHeight));
    }
    layoutYouTube(area);
    if (waveform_->isVisible())
    {
        takeSection(area);
        area.removeFromTop(tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight + tokens::space::sm);
        waveform_->setBounds(area.removeFromTop(waveformHeight));
        area.removeFromTop(tokens::type::caption.lineHeight);
    }
    takeSection(area);
    const auto limit = footerArea().getY() - tokens::space::md;
    for (std::size_t index = 0; index < recent_.size(); ++index)
    {
        auto& row = *recent_[index];
        if (index >= model_.recent.size())
            continue;
        const auto bounds = area.removeFromTop(row.preferredHeight());
        row.setBounds(bounds);
        row.setVisible(bounds.getBottom() <= limit);
    }
}

void PrismPanel::paint(juce::Graphics& graphics)
{
    const auto bounds = getLocalBounds();
    graphics.fillAll(colour(tokens::colour::chrome));
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(bounds.withWidth(static_cast<int>(tokens::size::hairline)));

    const auto header = bounds.withHeight(tokens::editor::topBarHeight);
    graphics.fillRect(header.withTop(header.getBottom() - static_cast<int>(tokens::size::hairline)));
    drawText(graphics, titleText, header.reduced(padding, 0), tokens::type::wordmark);

    auto area = bounds.reduced(padding, 0).withTrimmedTop(header.getHeight() + tokens::space::md);
    drawText(graphics, subtitleText, area.removeFromTop(tokens::type::pageSubtitle.lineHeight), tokens::type::pageSubtitle);

    // The drop target: a dashed well that shows the focus colour while a file is over the panel.
    const auto drop = dropArea().toFloat();
    graphics.setColour(colour(dragging_ ? tokens::colour::activeTrack : tokens::colour::controlWell));
    graphics.fillRoundedRectangle(drop, tokens::size::tileRadius);
    juce::Path outline;
    outline.addRoundedRectangle(drop.reduced(0.5f), tokens::size::tileRadius);
    juce::Path dashed;
    const float dashes[] { static_cast<float>(tokens::space::xs), static_cast<float>(tokens::space::xs) };
    juce::PathStrokeType(tokens::size::hairline).createDashedStroke(dashed, outline, dashes, 2);
    graphics.setColour(colour(dragging_ ? tokens::colour::focus : tokens::colour::caption));
    graphics.fillPath(dashed);

    const auto iconSize = static_cast<float>(tokens::canvas::prism::dropIcon);
    drawIcon(graphics, Icon::File, juce::Rectangle<float>(iconSize, iconSize).withCentre({ drop.getCentreX(), drop.getY() + static_cast<float>(tokens::canvas::prism::dropIconCentre) }),
             colour(dragging_ ? tokens::colour::focus : tokens::colour::secondaryInk));
    const auto dropInt = dropArea();
    drawText(graphics, dropText, dropInt.withY(dropInt.getY() + tokens::canvas::prism::dropTitleTop).withHeight(tokens::type::itemTitle.lineHeight),
             tokens::type::itemTitle, juce::Justification::centred);
    drawText(graphics, dropCaption, dropInt.withY(dropInt.getBottom() - tokens::space::lg - tokens::type::caption.lineHeight)
                                        .withHeight(tokens::type::caption.lineHeight),
             tokens::type::caption, juce::Justification::centred);

    auto flow = bounds.reduced(padding, 0).withTop(dropInt.getBottom());
    if (activity_.isVisible())
        flow.removeFromTop(tokens::space::md + activity_.preferredHeight());
    if (error_.isVisible())
        flow.removeFromTop(tokens::space::md + bannerHeight);

    if (!youtubeArea_.isEmpty())
    {
        drawText(graphics, "YOUTUBE", takeSection(flow), tokens::type::sectionTitle);
        if (!youtubeCaption_.isEmpty())
            drawText(graphics, toolsCaption, youtubeCaption_, tokens::type::caption);
        for (std::size_t index = 0; index < toolDetails_.size() && index < model_.youtube.toolFiles.size(); ++index)
            drawText(graphics, model_.youtube.toolFiles[index].detail, toolDetails_[index], tokens::type::caption);
        if (!youtubeMessage_.isEmpty())
            drawText(graphics, model_.youtube.message, youtubeMessage_, tokens::type::caption);
        flow = flow.withTop(youtubeArea_.getBottom());
    }

    if (waveform_->isVisible())
    {
        drawText(graphics, "SOURCE WAVEFORM", takeSection(flow), tokens::type::sectionTitle);
        drawText(graphics, model_.sourceName, flow.removeFromTop(tokens::type::itemTitle.lineHeight), tokens::type::itemTitle);
        drawText(graphics, model_.sourceDetail, flow.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);
        flow.removeFromTop(tokens::space::sm + waveformHeight);
        const auto axis = flow.removeFromTop(tokens::type::caption.lineHeight);
        drawText(graphics, "0:00", axis, tokens::type::caption);
        drawText(graphics, clockText(model_.durationSeconds), axis, tokens::type::caption, juce::Justification::centredRight);
    }

    drawText(graphics, "RECENT SOURCES", takeSection(flow), tokens::type::sectionTitle);
    if (model_.recent.empty())
        drawText(graphics, emptyRecentText, flow.removeFromTop(tokens::type::caption.lineHeight * 2), tokens::type::caption,
                 juce::Justification::topLeft);

    const auto footer = footerArea();
    const auto iconArea = footer.withWidth(tokens::size::icon).toFloat();
    drawIcon(graphics, Icon::Information, iconArea, colour(tokens::colour::information));
    drawText(graphics, footerText, footer.withTrimmedLeft(tokens::size::icon + tokens::space::sm), tokens::type::caption,
             colour(tokens::colour::information));
}

bool PrismPanel::keyPressed(const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey)
        return false;
    send({ PrismActionKind::Close, {} });
    return true;
}

bool PrismPanel::isInterestedInFileDrag(const juce::StringArray& files)
{
    return !files.isEmpty();
}

void PrismPanel::fileDragEnter(const juce::StringArray&, int, int)
{
    dragging_ = true;
    repaint();
}

void PrismPanel::fileDragExit(const juce::StringArray&)
{
    dragging_ = false;
    repaint();
}

void PrismPanel::filesDropped(const juce::StringArray& files, int, int)
{
    dragging_ = false;
    repaint();
    if (!files.isEmpty() && model_.state != PrismImportState::Importing)
        send({ PrismActionKind::DropFile, files[0] });
}
} // namespace solstice::ui
