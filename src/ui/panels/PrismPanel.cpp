#include "panels/PrismPanel.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace solstice::ui
{
namespace
{
constexpr int margin { tokens::space::xl };
constexpr int sourceColumnWidth { tokens::canvas::prism::sourceColumnWidth };
constexpr int dropHeight { tokens::canvas::prism::dropHeight };
constexpr int waveformHeight { tokens::canvas::prism::waveformHeight };
// The SEPARATOR values in the order of the segments.
constexpr const char* separatorIds[] { "htdemucs", "deformer" };
constexpr const char* noteModelIds[] { "small", "medium", "large" };
// The MATCH MODE values in the order of the segments.
constexpr const char* matchModeIds[] { "factory", "scratch", "both" };
const juce::String subtitleText { "Match a clip of a song to a preset candidate that you can play." };
const juce::String dropCaption { "WAV files only. Audio stays on this computer." };
const juce::String emptyRecentText { "Sources that you open show here. They open again without a new import." };
const juce::String emptyWaveformText { "Open a WAV file, import from YouTube, or select a recent source. Its waveform shows here." };
const juce::String footerText { "Audio stays on this computer." };
const juce::String toolsDetail { "The first search downloads yt-dlp, Deno, and FFmpeg." };
const juce::String searchDetail { "Only the search text goes to YouTube." };
const juce::String signedOutText { "Not signed in. Some videos need a sign-in." };
const juce::String signedInText { "Signed in to YouTube." };
const juce::String clipHint { "Drag across the waveform to mark one clip of up to 4 seconds." };
const char* const listenHint { "P plays or pauses. Space sets the clip start, then its end." };
const juce::String stemHint { "Select the stem that holds the synth." };

juce::String clockText(double seconds)
{
    const auto total = juce::jmax(0, static_cast<int>(std::lround(seconds)));
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

// A position with tenths of a second, for example "1:02.4".
juce::String tenthsText(double seconds)
{
    const auto tenths = juce::jmax(0, static_cast<int>(std::lround(seconds * 10.0)));
    return juce::String(tenths / 600) + ":" + juce::String((tenths / 10) % 60).paddedLeft('0', 2) + "." + juce::String(tenths % 10);
}

// A position with hundredths of a second, for example "0:12.10".
juce::String hundredthsText(double seconds)
{
    const auto hundredths = juce::jmax(0, static_cast<int>(std::lround(seconds * 100.0)));
    return juce::String(hundredths / 6000) + ":" + juce::String((hundredths / 100) % 60).paddedLeft('0', 2) + "."
           + juce::String(hundredths % 100).paddedLeft('0', 2);
}

// The pitch name with sharps and the octave of MIDI note 60 as 4, for example "A4" or "C#3".
juce::String pitchText(int midiNote)
{
    static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto note = juce::jlimit(0, 127, midiNote);
    return juce::String(names[note % 12]) + juce::String(note / 12 - 1);
}

juce::String noteActionName(int offset)
{
    return offset == 4 ? "+3rd" : offset == 7 ? "+5th" : offset == 12 ? "+Oct" : "Root";
}

juce::String noteText(const PrismNoteRow& note)
{
    return pitchText(note.midiNote) + ", " + juce::String(note.frequencyHz, 1) + " Hz, " + hundredthsText(note.startSeconds)
           + " to " + hundredthsText(note.endSeconds);
}

bool clipMarked(const PrismPanelModel& model)
{
    return model.clipEnd > model.clipStart && model.sampleRate > 0.0;
}

// The selected clip. One slot keeps the short text. With more slots, the text starts with the clip number.
juce::String clipText(const PrismPanelModel& model)
{
    const auto numbered = model.clips.size() > 1;
    const auto number = juce::String(static_cast<int>(model.selectedClip) + 1);
    if (!clipMarked(model))
        return numbered ? "Drag across the waveform to mark clip " + number + ". Leave a gap between the two clips." : clipHint;
    const auto start = static_cast<double>(model.clipStart) / model.sampleRate;
    const auto end = static_cast<double>(model.clipEnd) / model.sampleRate;
    return (numbered ? "Clip " + number + ": " : juce::String("Clip ")) + tenthsText(start) + " to " + tenthsText(end) + ", "
           + juce::String(end - start, 1) + " s";
}

juce::String stemText(const PrismPanelModel& model)
{
    const auto selected = std::find_if(model.stems.begin(), model.stems.end(),
                                       [&model](const PrismStemRow& stem) { return stem.id == model.selectedStem; });
    if (selected == model.stems.end())
        return stemHint;
    const auto count = static_cast<int>(model.stems.size());
    return selected->name + " is selected. All " + (count == 6 ? juce::String("six") : juce::String(count))
           + " stems stay cached for this clip.";
}

// The top of a section: its title and the space above it.
juce::Rectangle<int> takeSection(juce::Rectangle<int>& area)
{
    area.removeFromTop(tokens::space::xl);
    const auto title = area.removeFromTop(tokens::type::sectionTitle.lineHeight);
    area.removeFromTop(tokens::space::sm);
    return title;
}

// The name of the selected stem, or empty without a selected stem.
juce::String selectedStemName(const PrismPanelModel& model)
{
    const auto selected = std::find_if(model.stems.begin(), model.stems.end(),
                                       [&model](const PrismStemRow& stem) { return stem.id == model.selectedStem; });
    return selected == model.stems.end() ? juce::String() : selected->name;
}

// The four stages of the work in the header. A match result keeps the last stage, also while a new job runs.
constexpr int stageCount { 4 };
constexpr const char* stageNames[stageCount] { "CHOOSE AUDIO", "MARK A CLIP", "CHOOSE THE STEM", "MATCH" };

int stageIndex(const PrismPanelModel& model)
{
    if (model.sourceId.isEmpty())
        return 0;
    if (model.match.state != PrismMatchState::None)
        return 3;
    if (!clipMarked(model))
        return 1;
    if (selectedStemName(model).isNotEmpty() && model.notesState == PrismNotesState::Ready && !model.notes.empty())
        return 3;
    return 2;
}

// The selected clip, stem, and source in one line, for example "Clip 0:12.0 to 0:13.8, Other stem, in Song.wav".
// The source name is last, so a long name is the part that the line cuts.
juce::String selectionText(const PrismPanelModel& model)
{
    if (model.sourceId.isEmpty())
        return "No audio selected";
    if (!clipMarked(model))
        return "No clip marked in " + model.sourceName;
    juce::String text;
    if (model.match.pair && model.match.state != PrismMatchState::None)
        text << "Clips 1 and 2";
    else
    {
        const auto start = static_cast<double>(model.clipStart) / model.sampleRate;
        const auto end = static_cast<double>(model.clipEnd) / model.sampleRate;
        text << (model.clips.size() > 1 ? "Clip " + juce::String(static_cast<int>(model.selectedClip) + 1) + " "
                                        : juce::String("Clip "))
             << tenthsText(start) << " to " << tenthsText(end);
    }
    const auto stem = selectedStemName(model);
    if (stem.isNotEmpty())
        text << ", " << stem << " stem";
    return text + ", in " + model.sourceName;
}

// The next action for the match result of the selected stem.
juce::String nextMatchText(const PrismPanelModel& model, const juce::String& stem)
{
    const auto& match = model.match;
    const auto again = match.pair ? juce::String("Select Match both clips again") : juce::String("Select Start matching");
    switch (match.state)
    {
        case PrismMatchState::NoImprovement:
            if (!match.hasCandidate)
                return "Mark another clip or select another stem, then select Start matching.";
            [[fallthrough]];
        case PrismMatchState::Improved:
        {
            if (match.savedName.isNotEmpty())
                return "Open " + match.savedName + " from My presets, or mark another clip to match again.";
            juce::String text;
            if (match.canPlay)
                text << "Compare Play Reference with Play Candidate. ";
            if (match.canOpen)
                text << "Select Load Candidate to play it in the editor, or Save As to keep it in My presets.";
            else if (match.canSave)
                text << "Select Save As to keep the candidate as a new preset in My presets.";
            return text.isNotEmpty() ? text.trimEnd() : juce::String("Mark another clip to match again.");
        }
        case PrismMatchState::Opened:
            return "Play the candidate on your keyboard. Select SAVE AS in the top bar to keep it, or Discard to go back.";
        case PrismMatchState::FieldOff:
            return "Open a preset with " + match.owner + " on, then " + (match.pair ? juce::String("select Match both clips")
                                                                                   : "select " + stem) + " again.";
        case PrismMatchState::Stopped: return again + " to match.";
        case PrismMatchState::Stale: return again + " to match the current editor preset.";
        case PrismMatchState::None: return "Listen to " + stem + " with Play stem. Choose a mode and select Start matching.";
    }
    return again + " to match.";
}

// The next action for the user. A running job asks the user to wait, and each stage names its own action.
juce::String nextText(const PrismPanelModel& model, bool busy)
{
    if (model.matchPaused)
        return "Compare the sounds. Select Continue +60 s to resume, or Stop and keep to finish.";
    if (model.activeMatchRun != 0)
        return "Compare the reference with the best sounds, or select Stop and keep to finish.";
    if (busy)
        return "Wait for this step, or select Cancel. You can edit the preset while it runs.";
    if (model.pendingClips > 0 && model.state == PrismImportState::Failed)
        return "Read the message above Separate stems, then try again.";
    if (model.pendingClips > 0)
        return "Select Separate stems. Then select the stem that holds the synth.";
    if (model.state == PrismImportState::Failed && model.error.isNotEmpty())
        return "Read the message, then try again or choose other audio.";
    const auto stem = selectedStemName(model);
    switch (stageIndex(model))
    {
        case 0: return "Drop a WAV file, select Open file, search YouTube, or select a recent source.";
        case 1: return "Drag across the waveform to mark up to 4 seconds of the synth. Space also marks a clip while the source plays.";
        case 2:
            if (model.stems.empty())
                return "Mark the clip again to start a new analysis.";
            if (stem.isEmpty())
                return "Select the stem that holds the synth.";
            if (model.notesState == PrismNotesState::Ready)
                return "Mark another clip or select another stem.";
            return "Select " + stem + " again to find the notes.";
        default: return nextMatchText(model, stem);
    }
}
} // namespace

// Draws the waveform columns of the open source in a recessed well and the marked clips over them. The other
// marked clips show as an outlined tint, and the selected clip has the focus edges. A drag or a keyboard edit
// changes a preview of the selected clip. Release or Return sends the preview to the commit callback.
class PrismPanel::Waveform final : public juce::Component
{
public:
    std::function<void(std::uint64_t, std::uint64_t)> onCommit;
    std::function<void(std::uint64_t)> onSeek;

    // The time strip at the top of the well. A click or a drag there moves the playhead.
    static constexpr int stripHeight { tokens::space::lg };

    Waveform()
    {
        setTitle("Source waveform");
        setMouseCursor(juce::MouseCursor::IBeamCursor);
    }

    void setPlayhead(std::uint64_t frame, bool marking, std::uint64_t markIn)
    {
        if (frame == playhead_ && marking == marking_ && markIn == markIn_)
            return;
        playhead_ = frame;
        marking_ = marking;
        markIn_ = markIn;
        repaint();
    }

    void setPeaks(const std::vector<PrismWaveformPeak>& peaks, const juce::String& description)
    {
        peaks_ = peaks;
        setDescription(description);
        repaint();
    }

    void setSource(double sampleRate, std::uint64_t frameCount, std::uint64_t clipStart, std::uint64_t clipEnd, bool hasSource,
                   bool enabled)
    {
        const auto changed = clipStart != clipStart_ || clipEnd != clipEnd_ || frameCount != frameCount_;
        sampleRate_ = sampleRate;
        frameCount_ = frameCount;
        clipStart_ = clipStart;
        clipEnd_ = clipEnd;
        seekable_ = hasSource && sampleRate > 0.0 && frameCount > 0;
        enabled_ = enabled && seekable_;
        // Unrelated model updates keep an unfinished drag or keyboard edit.
        if (!enabled_ || (changed && !dragging_))
        {
            dragging_ = false;
            previewStart_ = clipStart;
            previewEnd_ = clipEnd;
        }
        // The playhead and Seek work during a job, so the waveform keeps the focus and the clicks.
        setWantsKeyboardFocus(seekable_);
        setInterceptsMouseClicks(seekable_, false);
        repaint();
    }

    void setOtherClips(std::vector<PrismClipRow> clips)
    {
        others_ = std::move(clips);
        repaint();
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        setMouseCursor(inStrip(event.position.y) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::IBeamCursor);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!seekable_)
            return;
        scrubbing_ = inStrip(event.position.y);
        if (scrubbing_)
        {
            seek(frameAt(event.position.x));
            return;
        }
        clicked_ = true;
        anchor_ = frameAt(event.position.x);
        if (!enabled_)
            return;
        previewStart_ = previewEnd_ = anchor_;
        dragging_ = true;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (scrubbing_)
        {
            seek(frameAt(event.position.x));
            return;
        }
        if (event.getDistanceFromDragStart() > tokens::space::xs)
            clicked_ = false;
        if (!dragging_)
            return;
        const auto frame = frameAt(event.position.x);
        const auto limit = maximumFrames();
        if (frame >= anchor_)
        {
            previewStart_ = anchor_;
            previewEnd_ = juce::jmin(frame, anchor_ + limit);
        }
        else
        {
            previewStart_ = anchor_ - juce::jmin(anchor_ - frame, limit);
            previewEnd_ = anchor_;
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (std::exchange(scrubbing_, false))
            return;
        // A click without a drag moves the playhead and keeps the clip.
        if (std::exchange(clicked_, false))
        {
            dragging_ = false;
            previewStart_ = clipStart_;
            previewEnd_ = clipEnd_;
            seek(anchor_);
            return;
        }
        if (!dragging_)
            return;
        dragging_ = false;
        commit();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (!enabled_)
            return false;
        if (key == juce::KeyPress::returnKey)
        {
            commit();
            return true;
        }
        const auto left = key.getKeyCode() == juce::KeyPress::leftKey;
        if (!left && key.getKeyCode() != juce::KeyPress::rightKey)
            return false;
        const auto step = juce::jmax<std::uint64_t>(1, static_cast<std::uint64_t>(sampleRate_ * 0.1));
        if (previewEnd_ <= previewStart_)
        {
            previewStart_ = 0;
            previewEnd_ = juce::jmin(frameCount_, static_cast<std::uint64_t>(sampleRate_));
        }
        else if (key.getModifiers().isShiftDown())
        {
            const auto length = previewEnd_ - previewStart_;
            const auto next = left ? (length > step ? length - step : length) : juce::jmin(length + step, maximumFrames());
            previewEnd_ = juce::jmin(frameCount_, previewStart_ + next);
        }
        else
        {
            const auto length = previewEnd_ - previewStart_;
            previewStart_ = left ? (previewStart_ > step ? previewStart_ - step : 0)
                                 : juce::jmin(previewStart_ + step, frameCount_ - length);
            previewEnd_ = previewStart_ + length;
        }
        repaint();
        return true;
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto bounds = getLocalBounds().toFloat();
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(bounds, tokens::size::insetRadius);
        drawInsetFrame(graphics, bounds);

        const auto inner = innerBounds();
        const auto centre = inner.getCentreY();
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(inner.getX(), centre, inner.getWidth(), tokens::size::hairline);
        if (!peaks_.empty())
        {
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

        if (frameCount_ > 0)
        {
            for (const auto& other : others_)
            {
                if (other.end <= other.start)
                    continue;
                const auto x0 = xAt(other.start);
                const auto x1 = juce::jmax(x0 + tokens::size::hairline, xAt(other.end));
                const juce::Rectangle<float> clip(x0, inner.getY(), x1 - x0, inner.getHeight());
                graphics.setColour(colour(tokens::colour::clipFill));
                graphics.fillRect(clip);
                graphics.setColour(colour(tokens::colour::caption));
                graphics.drawRect(clip, tokens::size::hairline);
            }
        }
        if (previewEnd_ > previewStart_ && frameCount_ > 0)
        {
            const auto x0 = xAt(previewStart_);
            const auto x1 = juce::jmax(x0 + tokens::size::indicatorWidth, xAt(previewEnd_));
            const juce::Rectangle<float> clip(x0, inner.getY(), x1 - x0, inner.getHeight());
            graphics.setColour(colour(tokens::colour::clipFill));
            graphics.fillRect(clip);
            graphics.setColour(colour(tokens::colour::focus));
            graphics.fillRect(clip.withWidth(tokens::size::indicatorWidth));
            graphics.fillRect(clip.withX(clip.getRight() - tokens::size::indicatorWidth).withWidth(tokens::size::indicatorWidth));
        }
        if (frameCount_ > 0)
        {
            const auto strip = stripBounds();
            graphics.setColour(colour(tokens::colour::panel));
            graphics.fillRect(strip);
            // While Space waits for the clip end, the tint runs from the clip start to the playhead.
            if (marking_)
            {
                const auto x0 = xAt(juce::jmin(markIn_, playhead_));
                const auto x1 = xAt(juce::jmax(markIn_, playhead_));
                graphics.setColour(colour(tokens::colour::clipFill));
                graphics.fillRect(juce::Rectangle<float>(x0, inner.getY(), x1 - x0, inner.getHeight()));
                graphics.setColour(colour(tokens::colour::focus));
                graphics.fillRect(juce::Rectangle<float>(xAt(markIn_), strip.getY(), tokens::size::indicatorWidth,
                                                         inner.getBottom() - strip.getY()));
            }
            const auto x = xAt(juce::jmin(playhead_, frameCount_));
            graphics.setColour(colour(tokens::colour::primaryInk));
            graphics.fillRect(juce::Rectangle<float>(x - tokens::size::hairline * 0.5f, strip.getY(), tokens::size::hairline,
                                                     inner.getBottom() - strip.getY()));
            juce::Path handle;
            const auto half = strip.getHeight() * 0.5f;
            handle.addTriangle(x - half, strip.getY(), x + half, strip.getY(), x, strip.getBottom());
            graphics.fillPath(handle);
        }
        if (hasKeyboardFocus(false))
            drawFocusRing(graphics, bounds, false);
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    juce::Rectangle<float> innerBounds() const
    {
        return getLocalBounds().toFloat().reduced(tokens::space::sm, tokens::space::sm).withTrimmedTop(static_cast<float>(stripHeight));
    }

    juce::Rectangle<float> stripBounds() const
    {
        const auto inner = innerBounds();
        return { inner.getX(), static_cast<float>(tokens::space::xs), inner.getWidth(), static_cast<float>(stripHeight) };
    }

    bool inStrip(float y) const
    {
        return y < innerBounds().getY();
    }

    void seek(std::uint64_t frame)
    {
        if (onSeek)
            onSeek(frame);
    }

    std::uint64_t maximumFrames() const
    {
        return static_cast<std::uint64_t>(sampleRate_ * maximumClipSeconds);
    }

    std::uint64_t frameAt(float x) const
    {
        const auto inner = innerBounds();
        const auto ratio = juce::jlimit(0.0, 1.0, static_cast<double>((x - inner.getX()) / juce::jmax(1.0f, inner.getWidth())));
        return static_cast<std::uint64_t>(std::llround(ratio * static_cast<double>(frameCount_)));
    }

    float xAt(std::uint64_t frame) const
    {
        const auto inner = innerBounds();
        return inner.getX() + inner.getWidth() * static_cast<float>(static_cast<double>(frame) / static_cast<double>(frameCount_));
    }

    void commit()
    {
        const auto start = previewStart_;
        const auto end = previewEnd_;
        // The owner sets the clip again from its model. A refused clip goes back to the last clip.
        previewStart_ = clipStart_;
        previewEnd_ = clipEnd_;
        if (end > start && onCommit)
            onCommit(start, end);
        repaint();
    }

    std::vector<PrismWaveformPeak> peaks_;
    std::vector<PrismClipRow> others_;
    double sampleRate_ { 0.0 };
    std::uint64_t frameCount_ { 0 };
    std::uint64_t clipStart_ { 0 };
    std::uint64_t clipEnd_ { 0 };
    std::uint64_t previewStart_ { 0 };
    std::uint64_t previewEnd_ { 0 };
    std::uint64_t anchor_ { 0 };
    std::uint64_t playhead_ { 0 };
    std::uint64_t markIn_ { 0 };
    bool marking_ { false };
    bool dragging_ { false };
    bool scrubbing_ { false };
    bool clicked_ { false };
    bool seekable_ { false };
    bool enabled_ { false };
};

// The still of one result row. It fills its 16:9 bounds and crops the centre, which also hides the letterbox bars
// of a 4:3 hqdefault image. Clicks pass to the row below, so the row keeps one select target.
class PrismPanel::Thumbnail final : public juce::Component
{
public:
    Thumbnail()
    {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }

    void setImage(juce::Image image)
    {
        image_ = std::move(image);
        repaint();
    }

    const juce::Image& image() const noexcept { return image_; }

    void paint(juce::Graphics& graphics) override
    {
        const auto bounds = getLocalBounds().toFloat();
        juce::Path clip;
        clip.addRoundedRectangle(bounds, tokens::size::insetRadius);
        graphics.saveState();
        graphics.reduceClipRegion(clip);
        graphics.setColour(colour(tokens::colour::raisedControl));
        graphics.fillRect(bounds);
        if (image_.isValid())
            graphics.drawImage(image_, bounds, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
        graphics.restoreState();
    }

private:
    juce::Image image_;
};

class PrismPanel::SearchMap final : public juce::Component
{
public:
    explicit SearchMap(PrismPanel& panel) : owner(panel), search(panel.model_.match.search)
    {
        setComponentID("prism.searchMap");
        setTitle("Search map");
        setHelpText("Left and Right select a trial. Up and Down inspect controls. Enter plays the trial. Home selects the best.");
        owner.heatmap_.setCompact(true);
        owner.heatmap_.onClick = [this] { expand(!expanded); };
    }

    void refresh(bool reset)
    {
        if (reset || search.samples.empty())
        {
            expanded = false;
            control = 0;
            selected = 0;
        }
        const auto keep = selected != 0;
        selected = 0;
        trials.clear();
        minimum = maximum = search.best.loss;
        const auto add = [&](const PrismSearchPoint& point)
        {
            if (keep && point.generation == selectedGeneration && point.draw == selectedDraw)
                selected = trials.size();
            trials.push_back(&point);
            minimum = std::min(minimum, point.loss);
            maximum = std::max(maximum, point.loss);
        };
        add(search.best);
        for (const auto* points : { &search.samples, &search.previous })
            for (const auto& point : *points)
                if (point.generation != search.best.generation || point.draw != search.best.draw)
                    add(point);

        sections.clear();
        for (std::size_t i = 0; i < search.controls.size(); ++i)
        {
            const auto& name = search.controls[i];
            auto section = name.upToFirstOccurrenceOf(" ", false, false);
            auto next = name.fromFirstOccurrenceOf(" ", false, false).upToFirstOccurrenceOf(" ", false, false);
            if (name.startsWith("Amp Envelope "))
                section = "Amp Envelope";
            else if (next.isNotEmpty() && next.containsOnly("0123456789"))
                section += " " + next;
            else if (section != "Input" && section != "Effect")
                section = "Global";
            sections[section].push_back(i);
        }
        if (control >= search.controls.size())
            control = 0;
        setWantsKeyboardFocus(!search.samples.empty());
        updateToggle();
        describe();
        repaint();
    }

    int extraHeight() const
    {
        if (!expanded)
            return 0;
        return tokens::space::md + tokens::type::caption.lineHeight
            + static_cast<int>(sections.size()) * tokens::size::compactControlHeight
            + static_cast<int>(search.controls.size()) * tokens::type::detail.lineHeight;
    }

    void layout(juce::Rectangle<int>& area)
    {
        area.removeFromTop(tokens::space::xs);
        auto row = area.removeFromTop(owner.heatmap_.preferredHeight());
        owner.heatmap_.setBounds(row.removeFromRight(owner.heatmap_.preferredWidth(tokens::space::md)));
        owner.trial_.setBounds(row.withTrimmedRight(tokens::space::sm));
    }

    void layoutMatrix(juce::Rectangle<int>& area) { matrix = area.removeFromTop(extraHeight()); }

    void paintHeatmap(juce::Graphics& graphics) const
    {
        if (!expanded || matrix.isEmpty())
            return;
        auto area = matrix.withTrimmedTop(tokens::space::md);
        const auto labelWidth = std::min(area.getWidth() * 2 / 5, tokens::size::controlColumn * 3);
        auto header = area.removeFromTop(tokens::type::caption.lineHeight);
        auto labels = header.removeFromLeft(labelWidth);
        drawText(graphics, "CONTROL", labels, tokens::type::sectionTitle);
        drawText(graphics, "Selected", labels.withTrimmedRight(tokens::space::md), tokens::type::caption,
                 juce::Justification::centredRight);
        drawText(graphics, "Best per generation", header, tokens::type::sectionTitle);
        drawText(graphics, "0", header.withTrimmedRight(tokens::size::curveThumbnailWidth + tokens::space::lg),
                 tokens::type::caption, juce::Justification::centredRight);
        drawText(graphics, "1", header, tokens::type::caption, juce::Justification::centredRight);
        const auto scale = header.withTrimmedRight(tokens::space::md).removeFromRight(tokens::size::curveThumbnailWidth);
        graphics.setGradientFill(juce::ColourGradient(valueColour(0), scale.getTopLeft().toFloat(),
                                                      valueColour(1), scale.getTopRight().toFloat(), false));
        graphics.fillRect(scale.reduced(0, tokens::space::xs));
        const auto& values = trials[selected]->values;
        const auto count = search.heatmap.size();
        for (const auto& [section, indices] : sections)
        {
            auto band = area.removeFromTop(tokens::size::compactControlHeight);
            drawText(graphics, section, band.removeFromLeft(labelWidth), tokens::type::controlLabel);
            if (count != 0)
            {
                drawText(graphics, "Gen 1", band, tokens::type::caption);
                if (count > 1)
                    drawText(graphics, "Gen " + number(count), band, tokens::type::caption, juce::Justification::centredRight);
            }
            for (const auto index : indices)
            {
                auto row = area.removeFromTop(tokens::type::detail.lineHeight);
                if (!graphics.clipRegionIntersects(row))
                    continue;
                auto label = row.removeFromLeft(labelWidth).withTrimmedRight(tokens::space::md);
                auto value = label.removeFromRight(tokens::size::curveThumbnailWidth);
                const auto& name = search.controls[index];
                drawText(graphics, name.startsWith(section + " ") ? name.substring(section.length() + 1) : name,
                         label, tokens::type::detail);
                if (index < values.size())
                    drawText(graphics, juce::String(values[index], 3), value, tokens::type::compactButton,
                             colour(index == control ? tokens::colour::press : tokens::colour::primaryInk),
                             juce::Justification::centredRight);
                for (std::size_t i = 0; i < count; ++i)
                {
                    if (index >= search.heatmap[i].size())
                        continue;
                    const auto edge = [&](std::size_t n) {
                        return row.getX() + static_cast<int>(n * static_cast<std::size_t>(row.getWidth()) / count);
                    };
                    graphics.setColour(valueColour(search.heatmap[i][index]));
                    graphics.fillRect(row.withLeft(edge(i)).withRight(edge(i + 1)).withTrimmedBottom(
                        static_cast<int>(tokens::size::hairline)));
                }
            }
        }
    }

    void paint(juce::Graphics&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    void mouseMove(const juce::MouseEvent& event) override
    {
        setMouseCursor(closestTrial(event) < trials.size() ? juce::MouseCursor::PointingHandCursor
                                                          : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        const auto closest = closestTrial(event);
        if (closest < trials.size())
        {
            selected = closest;
            audition();
        }
    }

    std::size_t closestTrial(const juce::MouseEvent& event) const
    {
        if (search.samples.empty() || !well().contains(event.getPosition()))
            return trials.size();
        auto distance = tokens::size::graphNodeHitRadius;
        auto closest = trials.size();
        for (std::size_t i = 0; i < trials.size(); ++i)
        {
            const auto delta = position(*trials[i]).getDistanceFrom(event.position);
            if (delta < distance)
            {
                closest = i;
                distance = delta;
            }
        }
        return closest;
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (search.samples.empty() || key.getModifiers().isAnyModifierKeyDown())
            return false;
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
        {
            audition();
            return true;
        }
        if (key == juce::KeyPress::rightKey)
            selected = (selected + 1) % trials.size();
        else if (key == juce::KeyPress::leftKey)
            selected = (selected + trials.size() - 1) % trials.size();
        else if (key == juce::KeyPress::homeKey)
            selected = 0;
        else if (key == juce::KeyPress::downKey && !search.controls.empty())
            control = (control + 1) % search.controls.size();
        else if (key == juce::KeyPress::upKey && !search.controls.empty())
            control = (control + search.controls.size() - 1) % search.controls.size();
        else
            return false;
        describe();
        repaint();
        return true;
    }

private:
    static juce::String number(std::size_t n) { return juce::String(static_cast<juce::int64>(n)); }
    static juce::Colour valueColour(double value)
    {
        return colour(tokens::colour::raisedControl).interpolatedWith(colour(tokens::colour::press), static_cast<float>(value));
    }

    void updateToggle()
    {
        owner.heatmap_.setButtonText(expanded ? "Hide heatmap" : "Show heatmap");
        owner.heatmap_.setTitle(owner.heatmap_.getButtonText());
    }

    void expand(bool show)
    {
        expanded = show;
        updateToggle();
        owner.resized();
        owner.content_.repaint();
    }

    void describe()
    {
        const auto& point = *trials[selected];
        selectedGeneration = point.generation;
        selectedDraw = point.draw;
        auto text = selected == 0 ? juce::String("Best   ") : juce::String();
        text += point.generation == 0 ? juce::String("Start") : "Gen " + number(point.generation) + "   Trial " + number(point.draw + 1);
        text += "   Loss " + juce::String(point.loss, 3);
        if (control < search.controls.size() && control < point.values.size())
            text += "   " + search.controls[control] + "  " + juce::String(point.values[control], 3);
        if (!point.render)
            text += "   No audio";
        owner.trial_.setText(text);
        setDescription(text);
        if (expanded)
            owner.content_.repaint(matrix);
    }

    void audition()
    {
        const auto render = trials[selected]->render;
        describe();
        repaint();
        if (!expanded && !sections.empty())
            expand(true);
        if (render)
            owner.send({ PrismActionKind::PreviewImprovement, owner.model_.resultMode, 0, owner.model_.activeMatchRun, render });
    }

    juce::Rectangle<int> well() const
    {
        return getLocalBounds().withTrimmedTop(tokens::type::sectionTitle.lineHeight + tokens::type::caption.lineHeight)
                               .withTrimmedBottom(tokens::type::caption.lineHeight);
    }

    juce::Point<float> position(const PrismSearchPoint& point) const
    {
        const auto plot = well().reduced(tokens::space::md).toFloat();
        return { plot.getX() + static_cast<float>(point.x) * plot.getWidth(),
                 plot.getBottom() - static_cast<float>(point.y) * plot.getHeight() };
    }

    PrismPanel& owner;
    const PrismSearchGeneration& search;
    std::vector<const PrismSearchPoint*> trials;
    std::map<juce::String, std::vector<std::size_t>> sections;
    std::size_t selected {}, selectedGeneration {}, selectedDraw {}, control {};
    double minimum {}, maximum {};
    bool expanded {};
    juce::Rectangle<int> matrix;
};

PrismPanel::PrismPanel() : waveform_(std::make_unique<Waveform>()), searchMap_(std::make_unique<SearchMap>(*this))
{
    setTitle(titleText);
    setFocusContainerType(FocusContainerType::focusContainer);
    setWantsKeyboardFocus(false);
    changeSource_.setCompact(true);
    changeSource_.onClick = [this]
    {
        choosingSource_ = !choosingSource_;
        scroll_.setViewPosition(0, 0);
        update();
    };
    content_.addChildComponent(changeSource_);

    for (auto* line : { &stageLine_, &selectionLine_, &nextStep_ })
        content_.addAndMakeVisible(*line);

    open_.onClick = [this] { send({ PrismActionKind::OpenFile, {} }); };
    tokenSettings_.setCompact(true);
    tokenSettings_.onClick = [this] { send({ PrismActionKind::OpenHuggingFaceSettings, {} }); };
    tokenNotice_.setMessage("Add a Hugging Face read token to download MuScriptor. Note detection then works offline.",
                            StatusTone::Information);
    tokenNotice_.setTrailing(&tokenSettings_, tokenSettings_.preferredWidth(tokens::space::md));
    content_.addChildComponent(tokenNotice_);
    cancel_.setCompact(true);
    cancel_.onClick = [this] { send({ PrismActionKind::Cancel, {} }); };

    content_.addAndMakeVisible(open_);
    content_.addChildComponent(activity_);
    content_.addChildComponent(activityProgress_);
    content_.addChildComponent(cancel_);
    content_.addChildComponent(error_);
    content_.addChildComponent(*waveform_);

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
    content_.addChildComponent(search_);
    content_.addChildComponent(searchButton_);
    for (int index = 0; index < maximumSearchRows; ++index)
    {
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this](const ItemEvent& event)
        {
            if (event.gesture == ItemGesture::Select)
                send({ PrismActionKind::SelectResult, event.id });
        });
        content_.addChildComponent(*row);
        results_.push_back(std::move(row));
        auto thumbnail = std::make_unique<Thumbnail>();
        content_.addChildComponent(*thumbnail);
        thumbnails_.push_back(std::move(thumbnail));
        auto import = std::make_unique<ActionButton>("Import", ActionButton::Variant::Secondary);
        import->setCompact(true);
        import->onClick = [this, index]
        {
            if (static_cast<std::size_t>(index) < model_.youtube.results.size())
                send({ PrismActionKind::ImportResult, model_.youtube.results[static_cast<std::size_t>(index)].id });
        };
        content_.addChildComponent(*import);
        imports_.push_back(std::move(import));
    }
    content_.addChildComponent(accountLine_);
    accountButton_.setCompact(true);
    accountButton_.onClick = [this]
    {
        const auto& youtube = model_.youtube;
        const auto signOut = youtube.account == PrismYouTubeAccountState::SignedIn && !youtube.signInNeeded;
        send({ signOut ? PrismActionKind::SignOut : PrismActionKind::SignIn, {} });
    };
    content_.addChildComponent(accountButton_);
    waveform_->onCommit = [this](std::uint64_t start, std::uint64_t end)
    {
        send({ PrismActionKind::MarkClip, juce::String(static_cast<juce::int64>(start)) + "-" + juce::String(static_cast<juce::int64>(end)) });
    };
    waveform_->onSeek = [this](std::uint64_t frame)
    {
        send({ PrismActionKind::Seek, juce::String(static_cast<juce::int64>(frame)) });
    };
    // The transport gives the focus back to the waveform, so the next Space marks the clip and does not press the button.
    const auto transport = [this](ActionButton& button, PrismActionKind kind, std::function<juce::String()> value)
    {
        button.setCompact(true);
        button.onClick = [this, kind, value = std::move(value)]
        {
            if (waveform_->isShowing())
                waveform_->grabKeyboardFocus();
            send({ kind, value ? value() : juce::String() });
        };
        content_.addChildComponent(button);
    };
    playSource_.setTitle("Play or pause the source");
    transport(playSource_, PrismActionKind::PlaySource, {});
    playClip_.setTitle("Play the selected clip");
    transport(playClip_, PrismActionKind::PlayClip, [this] { return juce::String(static_cast<int>(model_.selectedClip)); });
    playStem_.setTitle("Play the selected stem of the selected clip");
    transport(playStem_, PrismActionKind::PlayStem, {});
    separate_.setTitle("Separate stems");
    separate_.onClick = [this] { send({ PrismActionKind::SeparateClips, {} }); };
    content_.addChildComponent(separate_);
    startMatch_.onClick = [this] { send({ PrismActionKind::StartMatch, {} }); };
    content_.addChildComponent(startMatch_);
    for (int index = 0; index < maximumClips; ++index)
    {
        auto chip = std::make_unique<Chip>("Clip " + juce::String(index + 1));
        chip->setTitle("Clip " + juce::String(index + 1));
        chip->setSelectCallback([this, index](bool)
        {
            if (static_cast<std::size_t>(index) < model_.clips.size())
                send({ PrismActionKind::SelectClip, juce::String(index) });
        });
        content_.addChildComponent(*chip);
        clipChips_.push_back(std::move(chip));
    }
    addClip_.setCompact(true);
    addClip_.setTitle("Add a second clip of this source");
    addClip_.onClick = [this] { send({ PrismActionKind::AddClip, {} }); };
    content_.addChildComponent(addClip_);
    matchBoth_.setCompact(true);
    matchBoth_.setTitle("Match one candidate to both clips");
    matchBoth_.onClick = [this] { send({ PrismActionKind::MatchBothClips, {} }); };
    content_.addChildComponent(matchBoth_);
    separator_.setOptions({ "HTDemucs", "DeFormer" });
    separator_.setEventCallback([this](const ControlEvent& event)
    {
        if (model_.state == PrismImportState::Importing || !model_.canChooseSeparator)
            return;
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;
        const juce::String id { separatorIds[event.value >= 0.5 ? 1 : 0] };
        if (id != model_.separator)
            send({ PrismActionKind::SelectSeparator, id });
    });
    content_.addChildComponent(separator_);
    separatorCaption_.setText(separatorText);
    separatorCaption_.setMaximumLines(2);
    content_.addChildComponent(separatorCaption_);
    noteModel_.setOptions({ "Small", "Medium", "Large" });
    noteModel_.setEventCallback([this](const ControlEvent& event)
    {
        if (!model_.canChooseNoteModel || model_.sourceId.isEmpty())
            return;
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;
        const juce::String id { noteModelIds[juce::jlimit(0, 2, juce::roundToInt(event.value))] };
        if (id != model_.noteModelSize)
            send({ PrismActionKind::SelectNoteModel, id });
    });
    content_.addChildComponent(noteModel_);
    matchMode_.setOptions({ "Factory", "From scratch", "Compare both" });
    matchMode_.setEventCallback([this](const ControlEvent& event)
    {
        if (!model_.canChooseMatchMode)
            return;
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;
        const juce::String id { matchModeIds[juce::jlimit(0, 2, juce::roundToInt(event.value))] };
        if (id != model_.matchMode)
            send({ PrismActionKind::SelectMatchMode, id });
    });
    content_.addChildComponent(matchMode_);
    resultMode_.setOptions({ "Factory", "From scratch" });
    resultMode_.setEventCallback([this](const ControlEvent& event)
    {
        if (model_.canSwitchResult && (event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset))
        {
            const juce::String id { matchModeIds[event.value >= 0.5 ? 1 : 0] };
            if (id != model_.resultMode)
                send({ PrismActionKind::SelectResultMode, id });
        }
    });
    content_.addChildComponent(resultMode_);
    matchTimeLimit_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset)
            send({ PrismActionKind::SetMatchSeconds, {}, static_cast<int>(event.value) });
    });
    content_.addChildComponent(matchTimeLimit_);
    factoryPreset_.setComponentID("prism.factoryPreset");
    trial_.setComponentID("prism.trial");
    heatmap_.setComponentID("prism.heatmap");
    content_.addChildComponent(factoryPreset_);
    content_.addChildComponent(*searchMap_);
    content_.addChildComponent(trial_);
    content_.addChildComponent(heatmap_);
    extendMatch_.onClick = [this] {
        send({ model_.matchPaused ? PrismActionKind::ContinueMatch : PrismActionKind::ExtendMatch,
               {}, 0, model_.activeMatchRun });
    };
    stopAndKeep_.onClick = [this] { send({ PrismActionKind::StopAndKeep, {}, 0, model_.activeMatchRun }); };
    stopPreview_.onClick = [this] {
        if (model_.playingRender != 0)
            send({ PrismActionKind::PreviewImprovement, model_.resultMode, 0, model_.activeMatchRun });
        else
            send({ PrismActionKind::StopPlayback, {} });
    };
    for (auto* button : { &extendMatch_, &stopAndKeep_, &stopPreview_ })
    {
        button->setCompact(true);
        content_.addChildComponent(*button);
    }
    for (std::size_t i = 0; i < previews_.size(); ++i)
    {
        previews_[i].setCompact(true);
        previews_[i].onClick = [this, i] {
            if (i < model_.previews.size())
                send({ PrismActionKind::PreviewImprovement, model_.resultMode, 0, model_.activeMatchRun, model_.previews[i].renders });
        };
        content_.addChildComponent(previews_[i]);
    }
    matchModeCaption_.setMaximumLines(2);
    content_.addChildComponent(matchModeCaption_);
    for (int index = 0; index < maximumStems; ++index)
    {
        auto chip = std::make_unique<Chip>(juce::String());
        auto* raw = chip.get();
        chip->setSelectCallback([this, raw](bool)
        {
            const auto found = std::find_if(stems_.begin(), stems_.end(), [raw](const auto& entry) { return entry.get() == raw; });
            const auto position = static_cast<std::size_t>(found - stems_.begin());
            if (position < model_.stems.size())
                send({ PrismActionKind::SelectStem, model_.stems[position].id });
        });
        content_.addChildComponent(*chip);
        stems_.push_back(std::move(chip));
    }
    for (int index = 0; index < maximumNoteRows; ++index)
    {
        auto line = std::make_unique<TextLine>(tokens::type::detail);
        content_.addChildComponent(*line);
        notes_.push_back(std::move(line));
    }
    content_.addChildComponent(notesCaption_);
    content_.addChildComponent(noNotes_);
    content_.addChildComponent(matchScore_);
    content_.addChildComponent(matchHelp_);
    matchHelp_.setMaximumLines(2);
    content_.addChildComponent(matchChange_);
    for (int index = 0; index < maximumChangeRows; ++index)
    {
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this](const ItemEvent& event)
        {
            if (event.gesture == ItemGesture::Select)
                send({ PrismActionKind::HighlightControl, event.id });
        });
        content_.addChildComponent(*row);
        changes_.push_back(std::move(row));
    }
    content_.addChildComponent(matchClipScores_);
    content_.addChildComponent(matchCaption_);
    matchCaption_.setMaximumLines(2);
    saveCandidate_.setTitle("Save the candidate as a new preset in My presets. The editor preset does not change.");
    saveCandidate_.onClick = [this] { send({ PrismActionKind::SaveCandidate, {} }); };
    content_.addChildComponent(saveCandidate_);
    openCandidate_.setTitle("Load the candidate in the editor as an unsaved preset");
    openCandidate_.onClick = [this] { send({ PrismActionKind::OpenCandidate, {} }); };
    content_.addChildComponent(openCandidate_);
    discardCandidate_.setTitle("Discard the candidate and open the preset from before again");
    discardCandidate_.onClick = [this] { send({ PrismActionKind::DiscardCandidate, {} }); };
    content_.addChildComponent(discardCandidate_);
    playReference_.setTitle("Play the reference stem");
    playReference_.onClick = [this] { send({ PrismActionKind::PlayReference, {} }); };
    playCandidate_.setTitle("Play the candidate preset");
    playCandidate_.onClick = [this] { send({ PrismActionKind::PlayCandidate, {} }); };
    stopPlayback_.setTitle("Stop playback");
    stopPlayback_.onClick = [this] { send({ PrismActionKind::StopPlayback, {} }); };
    for (auto* button : { &playReference_, &playCandidate_, &stopPlayback_ })
    {
        button->setCompact(true);
        content_.addChildComponent(*button);
    }
    loop_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset)
            send({ PrismActionKind::SetLoop, event.value >= 0.5 ? "1" : "0" });
    });
    content_.addChildComponent(loop_);
    static const char* const noteTitles[] { "Play the candidate at the root note",
                                            "Play the candidate four semitones above the root note",
                                            "Play the candidate seven semitones above the root note",
                                            "Play the candidate one octave above the root note" };
    for (std::size_t index = 0; index < noteButtons_.size(); ++index)
    {
        auto& button = noteButtons_[index];
        button.setTitle(noteTitles[index]);
        button.setCompact(true);
        button.onClick = [this, index] { send({ PrismActionKind::PlayNote, juce::String(prismNoteOffsets[index]) }); };
        content_.addChildComponent(button);
    }
    for (int index = 0; index < maximumRecentRows; ++index)
    {
        auto row = std::make_unique<ListRow>();
        row->setEventCallback([this](const ItemEvent& event)
        {
            if (event.gesture == ItemGesture::Select)
                send({ PrismActionKind::SelectSource, event.id });
        });
        content_.addChildComponent(*row);
        recent_.push_back(std::move(row));
        auto remove = std::make_unique<IconButton>();
        remove->setEventCallback([this, index](const ItemEvent&)
        {
            if (static_cast<std::size_t>(index) < model_.recent.size())
                send({ PrismActionKind::RemoveSource, model_.recent[static_cast<std::size_t>(index)].id });
        });
        content_.addChildComponent(*remove);
        recentRemove_.push_back(std::move(remove));
    }
    addAndMakeVisible(scroll_);
    update();
}

PrismPanel::~PrismPanel() = default;

void PrismPanel::setScores(const std::vector<PrismMatchModel::ScorePoint>& scores)
{
    const bool resize = scores.empty() != model_.match.scores.empty();
    model_.match.scores = scores;
    if (resize)
    {
        searchMap_->setVisible(!model_.match.search.samples.empty() || !scores.empty() || extendMatch_.isVisible());
        resized();
    }
    content_.repaint(scoreGraph_);
}

void PrismPanel::setModel(PrismPanelModel model)
{
    if (model.sourceId != model_.sourceId)
    {
        choosingSource_ = false;
        scroll_.setViewPosition(0, 0);
    }
    if (model.youtube.signInNeeded && !model_.youtube.signInNeeded)
        choosingSource_ = true;
    const auto reset = model.sourceId != model_.sourceId || model.resultMode != model_.resultMode
        || model.activeMatchRun != model_.activeMatchRun;
    model_ = std::move(model);
    searchMap_->refresh(reset);
    update();
}

void PrismPanel::setPlayhead(std::uint64_t frame)
{
    if (model_.listen.playhead == frame)
        return;
    model_.listen.playhead = frame;
    waveform_->setPlayhead(frame, model_.listen.marking, model_.listen.markIn);
    if (!transportTime_.isEmpty())
        content_.repaint(transportTime_);
}

juce::String PrismPanel::timeText() const
{
    if (!(model_.sampleRate > 0.0))
        return {};
    return tenthsText(static_cast<double>(model_.listen.playhead) / model_.sampleRate) + " / " + tenthsText(model_.durationSeconds);
}

bool PrismPanel::keyPressed(const juce::KeyPress& key)
{
    if (model_.sourceId.isEmpty())
        return false;
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::spaceKey))
    {
        send({ PrismActionKind::MarkPoint, {} });
        return true;
    }
    const auto letter = juce::CharacterFunctions::toLowerCase(static_cast<juce::juce_wchar>(key.getKeyCode()));
    if (letter == 'p' || juce::CharacterFunctions::toLowerCase(key.getTextCharacter()) == 'p')
    {
        send({ PrismActionKind::PlaySource, {} });
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && model_.listen.marking)
    {
        send({ PrismActionKind::CancelMark, {} });
        return true;
    }
    return false;
}

void PrismPanel::setActionCallback(std::function<void(const PrismAction&)> callback)
{
    callback_ = std::move(callback);
}

juce::Component& PrismPanel::waveformView() noexcept
{
    return *waveform_;
}

juce::Component& PrismPanel::thumbnailView(std::size_t index) noexcept
{
    return *thumbnails_[index];
}

const juce::Image& PrismPanel::thumbnailImage(std::size_t index) const noexcept
{
    return thumbnails_[index]->image();
}

void PrismPanel::send(PrismAction action)
{
    if (callback_)
        callback_(action);
}

void PrismPanel::setActivityElapsed(const juce::String& elapsed)
{
    model_.activityElapsed = elapsed;
    auto row = activity_.model();
    row.statusText = elapsed;
    activity_.setModel(row);
}

void PrismPanel::update()
{
    const auto importing = model_.state == PrismImportState::Importing;
    ListRowModel activity;
    activity.id = "prism.activity";
    activity.title = model_.activity;
    activity.detail = model_.activityDetail.isNotEmpty() ? model_.activityDetail : juce::String("Copying the file and reading the waveform.");
    activity.busy = true;
    activity.statusText = model_.activityElapsed;
    activity.statusTone = StatusTone::Information;
    activity.trailingWidth = cancel_.preferredWidth(tokens::space::md) + tokens::space::md;
    activity_.setModel(activity);
    activity_.setVisible(importing);
    activityProgress_.setTitle(model_.activity + " progress");
    const auto moving = importing && model_.activityElapsed.isNotEmpty() && model_.activityProgress < 0.0;
    if (moving)
        activityProgress_.setIndeterminate();
    else
        activityProgress_.setValue(model_.activityProgress);
    activityProgress_.setVisible(moving || (importing && model_.activityProgress >= 0.0));
    cancel_.setVisible(importing);
    open_.setEnabled(!importing);
    tokenNotice_.setVisible(model_.needsHuggingFaceToken);

    error_.setMessage(model_.error, StatusTone::Error);
    error_.setVisible(model_.state == PrismImportState::Failed && model_.error.isNotEmpty());

    const auto hasSource = model_.sourceId.isNotEmpty();
    changeSource_.setVisible(hasSource);
    changeSource_.setButtonText(choosingSource_ ? "Hide sources" : "Change source");
    changeSource_.setTitle(changeSource_.getButtonText());
    open_.setVisible(!hasSource || choosingSource_);
    updateYouTube(importing);
    waveform_->setPeaks(model_.waveform, model_.sourceName + ", " + clockText(model_.durationSeconds) + ". " + clipText(model_));
    waveform_->setSource(model_.sampleRate, model_.frameCount, model_.clipStart, model_.clipEnd, hasSource, hasSource && !importing);
    waveform_->setPlayhead(model_.listen.playhead, model_.listen.marking, model_.listen.markIn);
    std::vector<PrismClipRow> others;
    for (std::size_t index = 0; index < model_.clips.size(); ++index)
        if (index != model_.selectedClip)
            others.push_back(model_.clips[index]);
    waveform_->setOtherClips(std::move(others));
    waveform_->setVisible(hasSource);

    for (std::size_t index = 0; index < clipChips_.size(); ++index)
    {
        auto& chip = *clipChips_[index];
        chip.setSelected(index == model_.selectedClip);
        chip.setEnabled(!importing);
        chip.setVisible(hasSource && index < model_.clips.size());
    }
    const auto& clips = model_.clips;
    addClip_.setVisible(hasSource && clips.size() == 1 && clips.front().end > clips.front().start);
    addClip_.setEnabled(!importing);
    matchBoth_.setVisible(hasSource && clips.size() == 2 && model_.canMatchBoth);
    matchBoth_.setEnabled(!importing);
    separate_.setVisible(hasSource && model_.pendingClips > 0);
    separate_.setEnabled(!importing);
    startMatch_.setVisible(hasSource && model_.pendingClips == 0 && !model_.stems.empty() && model_.activeMatchRun == 0);
    startMatch_.setEnabled(model_.canStartMatch && !importing);

    const auto& listen = model_.listen;
    const auto playingSource = listen.playing == PrismListenState::Source && !listen.paused;
    playSource_.setButtonText(playingSource ? "Pause" : "Play");
    playSource_.setVariant(playingSource ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
    playSource_.setVisible(hasSource);
    playSource_.setEnabled(listen.canPlay);
    const auto playingClip = listen.playing == PrismListenState::Clip && listen.clip == static_cast<int>(model_.selectedClip);
    playClip_.setButtonText(playingClip ? "Stop clip" : "Play clip");
    playClip_.setVariant(playingClip ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
    playClip_.setVisible(hasSource && clipMarked(model_));
    playClip_.setEnabled(listen.canPlay);
    const auto playingStem = listen.playing == PrismListenState::Stem;
    playStem_.setButtonText(playingStem ? "Stop stem" : "Play stem");
    playStem_.setVariant(playingStem ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
    playStem_.setVisible(hasSource && listen.canPlayStem);

    ControlModel separator;
    separator.id = "prism.separator";
    separator.label = "SEPARATOR";
    separator.minimum = 0.0;
    separator.maximum = 1.0;
    separator.step = 1.0;
    separator.value = model_.separator == separatorIds[1] ? 1.0 : 0.0;
    separator.enabled = !importing;
    separator.compact = true;
    separator_.setModel(separator);
    separator_.setVisible(hasSource && model_.canChooseSeparator);
    separatorCaption_.setVisible(separator_.isVisible());

    ControlModel noteSize;
    noteSize.id = "prism.noteModel";
    noteSize.label = "NOTE MODEL";
    noteSize.maximum = 2.0;
    noteSize.defaultValue = 2.0;
    noteSize.step = 1.0;
    noteSize.value = model_.noteModelSize == "small" ? 0.0 : model_.noteModelSize == "medium" ? 1.0 : 2.0;
    noteSize.enabled = model_.canChooseNoteModel;
    noteSize.compact = true;
    noteModel_.setModel(noteSize);
    noteModel_.setVisible(hasSource);

    ControlModel matchMode;
    matchMode.id = "prism.matchMode";
    matchMode.label = "MATCH MODE";
    matchMode.minimum = 0.0;
    matchMode.maximum = 2.0;
    matchMode.step = 1.0;
    matchMode.value = model_.matchMode == "both" ? 2.0 : model_.matchMode == "scratch" ? 1.0 : 0.0;
    matchMode.compact = true;
    matchMode_.setModel(matchMode);
    matchMode_.setVisible(hasSource && model_.canChooseMatchMode);
    auto result = matchMode;
    result.id = "prism.resultMode";
    result.label = "VIEW RESULT";
    result.maximum = 1.0;
    result.value = model_.resultMode == "scratch" ? 1.0 : 0.0;
    resultMode_.setModel(result);
    resultMode_.setVisible(hasSource && model_.canSwitchResult);
    ControlModel limit;
    limit.id = "prism.matchSeconds";
    limit.label = "TIME LIMIT";
    limit.unit = "s";
    limit.minimum = 1;
    limit.maximum = PrismPanelModel::maximumMatchSeconds;
    limit.defaultValue = PrismPanelModel::defaultMatchSeconds;
    limit.step = 1;
    limit.value = model_.matchSeconds;
    limit.compact = true;
    matchTimeLimit_.setModel(limit);
    matchTimeLimit_.setVisible(matchMode_.isVisible());
    extendMatch_.setVisible(hasSource && model_.activeMatchRun != 0);
    extendMatch_.setButtonText(model_.matchPaused ? "Continue +60 s" : "+60 s");
    extendMatch_.setTitle(model_.matchPaused ? "Continue matching for 60 seconds" : "Add 60 seconds to this match");
    extendMatch_.setVariant(model_.matchPaused ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
    extendMatch_.setEnabled(model_.activeMatchSeconds < PrismPanelModel::maximumMatchSeconds);
    stopAndKeep_.setVisible(extendMatch_.isVisible());
    const auto hasMap = !model_.match.search.samples.empty();
    factoryPreset_.setVisible(model_.resultMode == "factory" && model_.match.factoryPreset.isNotEmpty());
    factoryPreset_.setText("Factory start: " + model_.match.factoryPreset);
    searchMap_->setVisible(hasMap || !model_.match.scores.empty() || extendMatch_.isVisible());
    trial_.setVisible(hasMap);
    heatmap_.setVisible(hasMap && !model_.match.search.controls.empty());
    stopPreview_.setVisible(hasSource && (!model_.previews.empty() || model_.canPlayReference || model_.playingRender != 0));
    stopPreview_.setEnabled(model_.playingRender != 0 || model_.match.playing != PrismAuditionState::None);
    for (std::size_t i = 0; i < previews_.size(); ++i)
    {
        auto& button = previews_[i];
        button.setVisible(stopPreview_.isVisible() && i < model_.previews.size());
        if (!button.isVisible())
            continue;
        const auto& point = model_.previews[i];
        const juce::String render(static_cast<juce::int64>(point.renders));
        const auto rank = juce::String(static_cast<int>(i + 1));
        button.setButtonText("Play " + rank + "  " + juce::String(point.current) + "/100");
        button.setTitle("Play match " + rank + ", render " + render + ", score " + juce::String(point.current) + " out of 100");
        button.setVariant(point.renders == model_.playingRender ? ActionButton::Variant::Primary
                                                               : ActionButton::Variant::Secondary);
    }
    matchModeCaption_.setText(model_.match.timeLimitNotice.isNotEmpty()
        ? model_.match.timeLimitNotice : juce::String(matchModeText));
    matchModeCaption_.setVisible(matchMode_.isVisible());

    for (std::size_t index = 0; index < stems_.size(); ++index)
    {
        auto& chip = *stems_[index];
        const auto shown = hasSource && index < model_.stems.size();
        if (shown)
        {
            const auto& stem = model_.stems[index];
            chip.setButtonText(stem.name);
            chip.setTitle(stem.name + " stem");
            chip.setSelected(stem.id == model_.selectedStem);
        }
        chip.setEnabled(!importing || model_.canSelectStem);
        chip.setVisible(shown);
    }
    const auto stemSelected = std::any_of(model_.stems.begin(), model_.stems.end(),
                                          [this](const PrismStemRow& stem) { return stem.id == model_.selectedStem; });
    updateNotes(hasSource && stemSelected && model_.notesState != PrismNotesState::None);
    updateMatch(hasSource && stemSelected && model_.match.state != PrismMatchState::None, importing);

    for (std::size_t index = 0; index < recent_.size(); ++index)
    {
        auto& row = *recent_[index];
        auto& remove = *recentRemove_[index];
        if (!open_.isVisible() || index >= model_.recent.size())
        {
            row.setVisible(false);
            remove.setVisible(false);
            continue;
        }
        const auto& source = model_.recent[index];
        // Remove stays enabled during a job, because the owner stops the jobs of the source first.
        remove.setModel({ "prism.recent.remove." + source.id, "Remove " + source.name, Icon::Remove, false, true, false,
                          false, true });
        ListRowModel rowModel;
        rowModel.id = source.id;
        rowModel.title = source.name;
        rowModel.detail = source.detail;
        rowModel.selected = source.id == model_.sourceId;
        rowModel.enabled = !importing;
        rowModel.trailingWidth = remove.preferredSize() + tokens::space::md;
        row.setModel(rowModel);
        row.setVisible(true);
    }
    updateStatus(importing);
    resized();
    repaint();
}

void PrismPanel::updateStatus(bool busy)
{
    const auto stage = model_.pendingClips > 0 ? 2 : stageIndex(model_);
    const auto name = stage == 2 && model_.stems.empty() ? "SEPARATE STEMS" : stageNames[stage];
    juce::String text { "STEP " + juce::String(stage + 1) + " OF " + juce::String(stageCount) + ": " + name };
    if (busy && model_.activity.isNotEmpty())
        text << ", " << model_.activity.toUpperCase();
    stageLine_.setText(text);
    selectionLine_.setText(selectionText(model_));
    nextStep_.setText("Next: " + nextText(model_, busy));
}

void PrismPanel::updateYouTube(bool busy)
{
    const auto& youtube = model_.youtube;
    const auto ready = open_.isVisible() && youtube.state == PrismYouTubeState::Ready;

    TextModel search;
    search.id = "prism.youtube.search";
    search.label = "Search YouTube or paste a link";
    search.labelVisible = false;
    search.placeholder = "Search YouTube or paste a link";
    search.text = youtube.query;
    search.detail = youtube.toolsReady ? searchDetail : toolsDetail;
    search.enabled = !busy;
    search_.setModel(search);
    search_.setVisible(ready);
    searchButton_.setVisible(ready);
    searchButton_.setEnabled(!busy);

    for (std::size_t index = 0; index < results_.size(); ++index)
    {
        auto& row = *results_[index];
        auto& import = *imports_[index];
        auto& thumbnail = *thumbnails_[index];
        if (!ready || index >= youtube.results.size())
        {
            row.setVisible(false);
            import.setVisible(false);
            thumbnail.setVisible(false);
            continue;
        }
        const auto& result = youtube.results[index];
        ListRowModel rowModel;
        rowModel.id = result.id;
        rowModel.title = result.title;
        rowModel.detail = result.detail;
        rowModel.statusText = result.source;
        rowModel.selected = result.id == youtube.selectedId;
        rowModel.enabled = !busy;
        rowModel.trailingWidth = import.preferredWidth(tokens::space::md) + tokens::space::sm;
        rowModel.leadingWidth = tokens::canvas::prism::thumbnailWidth + tokens::space::md;
        row.setModel(rowModel);
        row.setVisible(true);
        thumbnail.setImage(result.thumbnail);
        thumbnail.setVisible(true);
        import.setTitle("Import " + result.title);
        import.setEnabled(!busy);
        import.setVisible(true);
    }

    // After YouTube refused the saved sign-in, the button offers a new sign-in in place of Sign out.
    const auto signedIn = youtube.account == PrismYouTubeAccountState::SignedIn;
    const auto signOut = signedIn && !youtube.signInNeeded;
    const auto accountShown = ready && youtube.account != PrismYouTubeAccountState::Unknown;
    accountLine_.setText(signedIn ? signedInText : signedOutText);
    accountLine_.setVisible(accountShown);
    accountButton_.setButtonText(signOut ? "Sign out" : "Sign in to YouTube");
    accountButton_.setTitle(signOut ? "Sign out of YouTube and delete the saved sign-in" : "Sign in to YouTube in Solstice");
    accountButton_.setVariant(youtube.signInNeeded ? ActionButton::Variant::Primary
                                                                : ActionButton::Variant::Secondary);
    accountButton_.setEnabled(!busy);
    accountButton_.setVisible(accountShown);
}

void PrismPanel::updateNotes(bool shown)
{
    const auto stem = std::find_if(model_.stems.begin(), model_.stems.end(),
                                   [this](const PrismStemRow& row) { return row.id == model_.selectedStem; });
    const auto name = stem == model_.stems.end() ? juce::String() : stem->name;
    const auto ready = shown && model_.notesState == PrismNotesState::Ready;
    const auto count = model_.notes.size();
    const auto noteModel = model_.noteModel.isNotEmpty() ? model_.noteModel : juce::String("MuScriptor");

    noNotes_.setMessage(noteModel + " found no notes in " + name + ". Mark another clip or select another stem.",
                        StatusTone::Warning);
    noNotes_.setVisible(ready && count == 0);

    juce::String caption;
    if (shown && model_.notesState == PrismNotesState::Running)
        caption = model_.activity.isNotEmpty() ? model_.activity + "."
                                               : noteModel + " is finding notes in " + name + ".";
    else if (shown && model_.notesState == PrismNotesState::Stopped)
        caption = "Note analysis stopped. Select " + name + " again to find the notes.";
    else if (shown && model_.notesState == PrismNotesState::Failed)
        caption = noteModel + " did not find the notes in " + name + ". Read the message, then select " + name + " again.";
    else if (ready && count > 0)
    {
        caption = noteModel + " found " + juce::String(static_cast<int>(count)) + (count == 1 ? " note in " : " notes in ")
                  + name + ".";
        if (count > notes_.size())
            caption << " The first " << static_cast<int>(notes_.size()) << " show here.";
    }
    notesCaption_.setText(caption);
    notesCaption_.setVisible(caption.isNotEmpty());

    for (std::size_t index = 0; index < notes_.size(); ++index)
    {
        auto& line = *notes_[index];
        const auto visible = ready && index < count;
        line.setText(visible ? noteText(model_.notes[index]) : juce::String());
        line.setVisible(visible);
    }
}

void PrismPanel::updateMatch(bool shown, bool busy)
{
    const auto stem = std::find_if(model_.stems.begin(), model_.stems.end(),
                                   [this](const PrismStemRow& row) { return row.id == model_.selectedStem; });
    const auto name = stem == model_.stems.end() ? juce::String() : stem->name;
    const auto& match = model_.match;
    const auto candidate = match.hasCandidate;
    const juce::String arrow { juce::CharPointer_UTF8("\xe2\x86\x92") };
    const juce::String kept { "The editor preset did not change." };

    juce::String score;
    juce::String change;
    juce::String caption;
    if (shown && match.state == PrismMatchState::Improved)
    {
        score = "Score " + juce::String(match.beforeScore) + " " + arrow + " " + juce::String(match.afterScore);
        if (match.changes.empty())
            change = match.control + " " + match.before + " " + arrow + " " + match.after;
        caption = match.savedName.isNotEmpty() ? "Saved to My presets as " + match.savedName + ". " + kept
                                               : "This is a candidate. " + kept;
        if (match.playError.isNotEmpty())
            caption = match.playError;
        else if (match.playing == PrismAuditionState::Reference)
            caption = match.loop ? "Looping the reference. Live sound is paused until you select Stop."
                                 : "Playing the reference. Live sound is paused until it stops.";
        else if (match.playing == PrismAuditionState::Candidate)
            caption = match.loop ? "Looping the candidate. Live sound is paused until you select Stop."
                                 : "Playing the candidate. Live sound is paused until it stops.";
        else if (match.playing == PrismAuditionState::Note)
            caption = "Playing " + noteActionName(match.playingOffset) + ", " + pitchText(match.rootNote + match.playingOffset)
                + ", on the candidate. Live sound is paused until it stops.";
    }
    else if (shown && match.state == PrismMatchState::NoImprovement)
    {
        score = "Score " + juce::String(match.beforeScore);
        if (candidate) {
            change = match.scratch ? "Refinement did not improve the predicted patch."
                                   : "No predicted edit improved the factory preset.";
            caption = match.savedName.isNotEmpty() ? "Saved to My presets as " + match.savedName + ". " + kept
                                                   : "This is a candidate. " + kept;
            if (match.playError.isNotEmpty())
                caption = match.playError;
            else if (match.playing == PrismAuditionState::Reference)
                caption = "Playing the reference. Live sound is paused until it stops.";
            else if (match.playing == PrismAuditionState::Candidate)
                caption = "Playing the candidate. Live sound is paused until it stops.";
            else if (match.playing == PrismAuditionState::Note)
                caption = "Playing a note on the candidate. Live sound is paused until it stops.";
        } else {
            change = "No better " + match.control + " found. It stays at " + match.before + ".";
            caption = kept;
        }
    }
    else if (shown && match.state == PrismMatchState::FieldOff)
    {
        change = match.owner + " is off, so " + match.control + " has no effect.";
        caption = "Choose a preset with " + match.owner + " on, then select " + name + " again.";
    }
    else if (shown && match.state == PrismMatchState::Stopped)
    {
        caption = "Matching stopped. Select Start matching to try again.";
    }
    else if (shown && match.state == PrismMatchState::Stale)
    {
        caption = "The editor preset changed. Select Start matching to match it again.";
    }
    else if (shown && match.state == PrismMatchState::Opened)
    {
        score = "Score " + juce::String(match.beforeScore) + " " + arrow + " " + juce::String(match.afterScore);
        if (match.changes.empty())
            change = match.control + " " + match.before + " " + arrow + " " + match.after;
        caption = "The candidate is open in the editor. SAVE AS keeps it as a new preset. Discard opens the earlier preset again.";
    }
    juce::String clipScores;
    if (shown && match.pair)
    {
        const auto clip = "Clip " + juce::String(static_cast<int>(model_.selectedClip + 1));
        const auto both = juce::String("Match both clips");
        if (match.state == PrismMatchState::Improved)
        {
            clipScores = "Clip 1 " + juce::String(match.clipBefore[0]) + " " + arrow + " " + juce::String(match.clipAfter[0])
                + ", Clip 2 " + juce::String(match.clipBefore[1]) + " " + arrow + " " + juce::String(match.clipAfter[1]);
            if (match.playError.isEmpty() && match.playing == PrismAuditionState::None)
                caption = match.savedName.isNotEmpty() ? "Saved to My presets as " + match.savedName + ". " + kept
                                                       : "One candidate for both clips. A/B plays " + clip + ". " + kept;
        }
        else if (match.state == PrismMatchState::NoImprovement)
        {
            clipScores = "Clip 1 " + juce::String(match.clipBefore[0]) + ", Clip 2 " + juce::String(match.clipBefore[1]);
            if (candidate) {
                change = match.scratch ? "Refinement did not improve the predicted patch for both clips."
                                       : "No predicted edit improved the factory preset for both clips.";
                if (match.playError.isEmpty() && match.playing == PrismAuditionState::None)
                    caption = match.savedName.isNotEmpty() ? "Saved to My presets as " + match.savedName + ". " + kept
                                                           : "One candidate for both clips. A/B plays " + clip + ". " + kept;
            } else {
                change = match.worseClip >= 0
                    ? "The best candidate makes Clip " + juce::String(match.worseClip + 1) + " worse."
                    : juce::String("No candidate improves both clips.");
                caption = "Each clip keeps its own result. " + kept;
            }
        }
        else if (match.state == PrismMatchState::FieldOff)
        {
            caption = "Choose a preset with " + match.owner + " on, then select " + both + " again.";
        }
    }
    matchClipScores_.setText(clipScores);
    matchClipScores_.setVisible(clipScores.isNotEmpty());
    matchScore_.setText(score);
    matchScore_.setVisible(score.isNotEmpty());
    juce::String scoreHelp;
    if (score.isNotEmpty())
    {
        const auto reference = "The reference is the " + name + " stem of " + (match.pair ? "both clips." : "the clip.");
        scoreHelp = match.state == PrismMatchState::NoImprovement && !candidate
                        ? reference + " The score from 0 to 100 shows how close the editor preset sounds to it."
                        : reference + (match.scratch ? " The candidate is a new patch that PRISM made from the audio."
                                                     : " The candidate is a preset copy with the proposed changes.")
                              + " The score from 0 to 100 shows how close the two sound.";
    }
    matchHelp_.setText(scoreHelp);
    matchHelp_.setVisible(scoreHelp.isNotEmpty());
    matchChange_.setText(change);
    matchChange_.setVisible(change.isNotEmpty());
    const auto listed = shown && (match.state == PrismMatchState::Improved || match.state == PrismMatchState::Opened);
    for (std::size_t index = 0; index < changes_.size(); ++index)
    {
        auto& row = *changes_[index];
        if (!listed || index >= match.changes.size())
        {
            row.setVisible(false);
            continue;
        }
        const auto& line = match.changes[index];
        ListRowModel rowModel;
        rowModel.id = line.fieldId;
        rowModel.compact = true;
        rowModel.title = line.control + " " + line.before + " " + arrow + " " + line.after;
        rowModel.detail = line.reason;
        rowModel.statusText = line.clear ? "clear" : "estimate";
        rowModel.statusTone = line.clear ? StatusTone::Success : StatusTone::Caption;
        HelpModel help;
        help.id = "prism.change";
        help.title = rowModel.title;
        help.summary = line.reason;
        help.detail = line.clear ? juce::String("The clip gives clear evidence for this change.")
                                 : juce::String("The clip gives weak evidence, so this change is an estimate.");
        help.detail << " Select the line to show the control in the editor.";
        rowModel.help = help;
        row.setModel(std::move(rowModel));
        row.setVisible(true);
    }
    if (stopPreview_.isVisible() && match.playError.isNotEmpty())
        caption = match.playError;
    matchCaption_.setText(caption);
    matchCaption_.setVisible(caption.isNotEmpty());
    const auto candidateState = match.state == PrismMatchState::Improved
        || match.state == PrismMatchState::NoImprovement;
    saveCandidate_.setVisible(shown && candidateState && match.canSave);
    saveCandidate_.setEnabled(!busy);
    openCandidate_.setVisible(shown && candidateState && match.canOpen);
    openCandidate_.setEnabled(!busy);
    discardCandidate_.setVisible(shown && match.state == PrismMatchState::Opened);
    const auto playable = shown && candidateState && match.canPlay;
    const auto style = [&match](PrismAuditionState state) {
        return match.playing == state ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary;
    };
    playReference_.setVariant(style(PrismAuditionState::Reference));
    playCandidate_.setVariant(style(PrismAuditionState::Candidate));
    playReference_.setEnabled(model_.canPlayReference || (playable && !busy));
    playCandidate_.setEnabled(!busy);
    stopPlayback_.setEnabled(match.playing != PrismAuditionState::None);
    for (auto* button : { &playReference_, &playCandidate_, &stopPlayback_ })
        button->setVisible(playable);
    playReference_.setVisible(playable || (stopPreview_.isVisible() && model_.canPlayReference));
    ControlModel loop;
    loop.id = "prism.match.loop";
    loop.label = "Loop";
    loop.value = match.loop ? 1.0 : 0.0;
    loop.maximum = 1.0;
    loop.compact = true;
    loop.enabled = !busy;
    loop_.setModel(loop);
    loop_.setVisible(playable);
    for (std::size_t index = 0; index < noteButtons_.size(); ++index)
    {
        auto& button = noteButtons_[index];
        const auto offset = prismNoteOffsets[index];
        const auto playing = match.playing == PrismAuditionState::Note && match.playingOffset == offset;
        button.setVariant(playing ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
        button.setEnabled(!busy && match.rootNote >= 0 && match.rootNote + offset <= prismHighestNote);
        button.setVisible(playable && match.rootNote >= 0);
    }
}

void PrismPanel::layoutYouTube(juce::Rectangle<int>& area)
{
    youtubeTitle_ = {};
    youtubeMessage_ = {};
    if (model_.youtube.state == PrismYouTubeState::Unavailable)
        return;
    youtubeTitle_ = takeSection(area);
    if (accountLine_.isVisible())
    {
        auto line = area.removeFromTop(juce::jmax(tokens::type::caption.lineHeight, accountButton_.preferredHeight()));
        const auto accountWidth = accountButton_.preferredWidth(tokens::space::md);
        accountButton_.setBounds(line.removeFromRight(accountWidth).withSizeKeepingCentre(accountWidth, accountButton_.preferredHeight()));
        line.removeFromRight(tokens::space::sm);
        accountLine_.setBounds(line);
        area.removeFromTop(tokens::space::sm);
    }
    auto row = area.removeFromTop(search_.preferredHeight());
    const auto buttonWidth = searchButton_.preferredWidth(tokens::space::lg);
    auto button = row.removeFromRight(buttonWidth);
    row.removeFromRight(tokens::space::sm);
    search_.setBounds(row);
    const auto well = search_.wellBounds().translated(row.getX(), row.getY());
    searchButton_.setBounds(button.withY(well.getY()).withHeight(well.getHeight()));
    area.removeFromTop(tokens::space::sm);
    for (std::size_t index = 0; index < results_.size(); ++index)
    {
        auto& result = *results_[index];
        if (!result.isVisible())
            continue;
        const auto line = area.removeFromTop(result.preferredHeight());
        result.setBounds(line);
        thumbnails_[index]->setBounds(line.withTrimmedLeft(tokens::space::rowPaddingX)
                                          .removeFromLeft(tokens::canvas::prism::thumbnailWidth)
                                          .withSizeKeepingCentre(tokens::canvas::prism::thumbnailWidth,
                                                                 tokens::canvas::prism::thumbnailHeight));
        auto& import = *imports_[index];
        const auto importWidth = import.preferredWidth(tokens::space::md);
        import.setBounds(line.withTrimmedRight(tokens::space::sm).removeFromRight(importWidth)
                             .withSizeKeepingCentre(importWidth, import.preferredHeight()));
    }
    if (model_.youtube.message.isNotEmpty())
        youtubeMessage_ = area.removeFromTop(tokens::type::caption.lineHeight);
}

void PrismPanel::layoutSource(juce::Rectangle<int>& area)
{
    drop_ = {};
    recentTitle_ = {};
    emptyRecent_ = {};
    youtubeTitle_ = {};
    youtubeMessage_ = {};
    if (open_.isVisible())
    {
        auto source = area;
        const auto split = area.getWidth() >= tokens::size::workflowNarrowWidth;
        if (split)
        {
            source = area.removeFromLeft(sourceColumnWidth);
            area.removeFromLeft(tokens::space::xxl);
        }
        drop_ = source.removeFromTop(dropHeight);
        const auto openWidth = open_.preferredWidth(tokens::space::xl);
        open_.setBounds(juce::Rectangle<int>(openWidth, open_.preferredHeight())
                            .withCentre({ drop_.getCentreX(), drop_.getY() + tokens::canvas::prism::dropButtonCentre }));
        if (split)
        {
            layoutRecent(source);
            layoutYouTube(area);
            area.setTop(juce::jmax(area.getY(), source.getY()));
            area.setLeft(margin);
        }
        else
        {
            layoutYouTube(source);
            layoutRecent(source);
            area = source;
        }
    }
    if (activity_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        const auto row = area.removeFromTop(activity_.preferredHeight());
        activity_.setBounds(row);
        const auto cancelWidth = cancel_.preferredWidth(tokens::space::md);
        cancel_.setBounds(row.withTrimmedRight(tokens::space::md).removeFromRight(cancelWidth)
                              .withSizeKeepingCentre(cancelWidth, cancel_.preferredHeight()));
        if (activityProgress_.isVisible())
            activityProgress_.setBounds(area.removeFromTop(tokens::space::sm));
    }
    if (error_.isVisible() && !separate_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        error_.setBounds(area.removeFromTop(error_.wrappedHeight(area.getWidth())));
    }
}

void PrismPanel::layoutWaveform(juce::Rectangle<int>& area)
{
    scoreGraph_ = {};
    waveformTitle_ = takeSection(area);
    sourceLines_ = {};
    axis_ = {};
    clipCaption_ = {};
    emptyWaveform_ = {};
    if (!waveform_->isVisible())
    {
        emptyWaveform_ = area.removeFromTop(tokens::type::caption.lineHeight * 2);
        return;
    }
    sourceLines_ = area.removeFromTop(tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight);
    area.removeFromTop(tokens::space::sm);
    waveform_->setBounds(area.removeFromTop(waveformHeight));
    axis_ = area.removeFromTop(tokens::type::caption.lineHeight);
    transportTime_ = {};
    transportHint_ = {};
    if (playSource_.isVisible())
    {
        area.removeFromTop(tokens::space::xs);
        auto line = area.removeFromTop(playSource_.preferredHeight());
        // Play and Pause get the same width, so the time does not move when the text changes.
        const auto playWidth = static_cast<int>(std::ceil(juce::jmax(textWidth("Pause", tokens::type::compactButton),
                                                                     textWidth("Play", tokens::type::compactButton))))
                               + tokens::space::md * 2;
        playSource_.setBounds(line.removeFromLeft(playWidth));
        line.removeFromLeft(tokens::space::sm);
        transportTime_ = line.removeFromLeft(static_cast<int>(std::ceil(textWidth("00:00.0 / 00:00.0", tokens::type::detail))));
        line.removeFromLeft(tokens::space::sm);
        for (auto* button : { &playClip_, &playStem_ })
        {
            if (!button->isVisible())
                continue;
            const auto width = static_cast<int>(std::ceil(textWidth(button == &playClip_ ? "Stop clip" : "Stop stem",
                                                                    tokens::type::compactButton)))
                               + tokens::space::md * 2;
            button->setBounds(line.removeFromLeft(width));
            line.removeFromLeft(tokens::space::xs);
        }
        line.removeFromLeft(tokens::space::sm);
        transportHint_ = line.getWidth() < tokens::canvas::prism::setupMinimumWidth
            ? area.removeFromTop(tokens::type::caption.lineHeight) : line;
        area.removeFromTop(tokens::space::xs);
    }
    clipCaption_ = area.removeFromTop(tokens::type::caption.lineHeight);
    if (clipChips_.front()->isVisible())
    {
        area.removeFromTop(tokens::space::sm);
        auto line = area.removeFromTop(tokens::size::compactControlHeight);
        for (auto& chip : clipChips_)
        {
            if (!chip->isVisible())
                continue;
            chip->setBounds(line.removeFromLeft(chip->preferredWidth()));
            line.removeFromLeft(tokens::space::xs);
        }
        if (addClip_.isVisible())
        {
            addClip_.setBounds(line.removeFromLeft(addClip_.preferredWidth(tokens::space::md)));
            line.removeFromLeft(tokens::space::xs);
        }
        if (matchBoth_.isVisible())
            matchBoth_.setBounds(line.removeFromLeft(matchBoth_.preferredWidth(tokens::space::md)));
    }
}

void PrismPanel::layoutSettings(juce::Rectangle<int>& area)
{
    if (separator_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        // Both segments get the width of the longer option, so HTDemucs and DeFormer have equal targets.
        const auto option = static_cast<int>(std::ceil(juce::jmax(textWidth("HTDemucs", tokens::type::compactButton),
                                                                  textWidth("DeFormer", tokens::type::compactButton))));
        const auto width = juce::jmin(area.getWidth(), (option + tokens::space::lg * 2) * 2);
        separator_.setBounds(area.removeFromTop(separator_.preferredHeight()).withWidth(width));
        const auto lines = textWidth(separatorText, tokens::type::caption) > static_cast<float>(area.getWidth()) ? 2 : 1;
        separatorCaption_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight * lines));
    }
    if (noteModel_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        noteModel_.setBounds(area.removeFromTop(noteModel_.preferredHeight()));
    }
    if (matchMode_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        matchMode_.setBounds(area.removeFromTop(matchMode_.preferredHeight()));
        const auto lines = textWidth(matchModeCaption_.getText(), tokens::type::caption) > static_cast<float>(area.getWidth()) ? 2 : 1;
        matchModeCaption_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight * lines));
        area.removeFromTop(tokens::space::sm);
        matchTimeLimit_.setBounds(area.removeFromTop(matchTimeLimit_.preferredHeight()).withWidth(tokens::canvas::prism::timeLimitWidth));
    }
    if (separate_.isVisible())
    {
        area.removeFromTop(tokens::space::md);
        if (error_.isVisible())
        {
            const auto width = juce::jmin(area.getWidth(), sourceColumnWidth);
            error_.setBounds(area.removeFromTop(error_.wrappedHeight(width)).withWidth(width));
            area.removeFromTop(tokens::space::sm);
        }
        separate_.setBounds(area.removeFromTop(separate_.preferredHeight()).withWidth(separate_.preferredWidth(tokens::space::xxl)));
    }
}

void PrismPanel::layoutScores(juce::Rectangle<int>& area)
{
    area.removeFromTop(tokens::space::md);
    if (startMatch_.isVisible() || extendMatch_.isVisible() || resultMode_.isVisible())
    {
        const auto height = resultMode_.isVisible() ? resultMode_.preferredHeight() : startMatch_.preferredHeight();
        auto actions = area.removeFromTop(height);
        if (resultMode_.isVisible())
            resultMode_.setBounds(actions.removeFromRight(tokens::canvas::prism::resultSelectorWidth));
        for (auto* button : { &startMatch_, &extendMatch_, &stopAndKeep_ })
        {
            if (!button->isVisible())
                continue;
            const auto width = button->preferredWidth(tokens::space::md);
            button->setBounds(actions.removeFromLeft(width).withHeight(button->preferredHeight())
                                  .withY(actions.getBottom() - button->preferredHeight()));
            actions.removeFromLeft(tokens::space::sm);
        }
        area.removeFromTop(tokens::space::sm);
    }
    if (factoryPreset_.isVisible())
    {
        factoryPreset_.setBounds(area.removeFromTop(tokens::type::controlLabel.lineHeight));
        area.removeFromTop(tokens::space::xs);
    }
    if (searchMap_->isVisible())
    {
        auto plots = area.removeFromTop(tokens::canvas::prism::scoreGraphHeight);
        scoreGraph_ = plots.removeFromLeft((plots.getWidth() - tokens::space::lg) / 2);
        plots.removeFromLeft(tokens::space::lg);
        searchMap_->setBounds(plots);
        if (trial_.isVisible())
            searchMap_->layout(area);
    }
    if (!stopPreview_.isVisible())
    {
        searchMap_->layoutMatrix(area);
        return;
    }
    area.removeFromTop(tokens::space::sm);
    auto row = area.removeFromTop(stopPreview_.preferredHeight());
    const auto place = [&](ActionButton& button)
    {
        const auto width = button.preferredWidth(tokens::space::sm);
        if (row.getWidth() < width)
        {
            area.removeFromTop(tokens::space::xs);
            row = area.removeFromTop(button.preferredHeight());
        }
        button.setBounds(row.removeFromLeft(width));
        row.removeFromLeft(tokens::space::xs);
    };
    if (playReference_.isVisible())
        place(playReference_);
    for (auto& button : previews_)
        if (button.isVisible())
            place(button);
    place(stopPreview_);
    searchMap_->layoutMatrix(area);
}

void PrismPanel::layoutStems(juce::Rectangle<int>& area)
{
    stemTitle_ = {};
    stemCaption_ = {};
    if (std::any_of(stems_.begin(), stems_.end(), [](const auto& chip) { return chip->isVisible(); }))
    {
        stemTitle_ = takeSection(area);
        auto line = area.removeFromTop(tokens::size::compactControlHeight);
        for (auto& chip : stems_)
        {
            if (!chip->isVisible())
                continue;
            const auto width = chip->preferredWidth();
            if (line.getWidth() < width)
            {
                area.removeFromTop(tokens::space::xs);
                line = area.removeFromTop(tokens::size::compactControlHeight);
            }
            chip->setBounds(line.removeFromLeft(width));
            line.removeFromLeft(tokens::space::xs);
        }
        area.removeFromTop(tokens::space::xs);
        stemCaption_ = area.removeFromTop(tokens::type::caption.lineHeight * 2);
    }
    notesTitle_ = {};
    if (noNotes_.isVisible() || notesCaption_.isVisible())
    {
        notesTitle_ = takeSection(area);
        if (noNotes_.isVisible())
            noNotes_.setBounds(area.removeFromTop(noNotes_.wrappedHeight(area.getWidth())));
        if (notesCaption_.isVisible())
            notesCaption_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight));
        if (notes_.front()->isVisible())
            area.removeFromTop(tokens::space::xs);
        for (auto& line : notes_)
            if (line->isVisible())
                line->setBounds(area.removeFromTop(tokens::type::detail.lineHeight));
    }
}

void PrismPanel::layoutMatch(juce::Rectangle<int>& area)
{
    matchTitle_ = {};
    changesTitle_ = {};
    if (!matchCaption_.isVisible())
        return;
    matchTitle_ = takeSection(area);
    if (saveCandidate_.isVisible() || openCandidate_.isVisible() || discardCandidate_.isVisible())
    {
        auto line = area.removeFromTop(juce::jmax(tokens::type::itemTitle.lineHeight, saveCandidate_.preferredHeight()));
        // The score line keeps the candidate actions at its right end.
        for (auto* button : { &discardCandidate_, &saveCandidate_, &openCandidate_ })
        {
            if (!button->isVisible())
                continue;
            const auto width = button->preferredWidth(tokens::space::lg);
            button->setBounds(line.removeFromRight(width).withSizeKeepingCentre(width, button->preferredHeight()));
            line.removeFromRight(tokens::space::xs);
        }
        line.removeFromRight(tokens::space::xs);
        matchScore_.setBounds(line.withSizeKeepingCentre(line.getWidth(), tokens::type::itemTitle.lineHeight));
    }
    else if (matchScore_.isVisible())
    {
        matchScore_.setBounds(area.removeFromTop(tokens::type::itemTitle.lineHeight));
    }
    if (matchClipScores_.isVisible())
        matchClipScores_.setBounds(area.removeFromTop(tokens::type::detail.lineHeight));
    if (matchHelp_.isVisible())
    {
        const auto lines = textWidth(matchHelp_.getText(), tokens::type::caption) > static_cast<float>(area.getWidth()) ? 2 : 1;
        matchHelp_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight * lines));
    }
    if (matchChange_.isVisible())
        matchChange_.setBounds(area.removeFromTop(tokens::type::detail.lineHeight));
    if (playCandidate_.isVisible())
    {
        area.removeFromTop(tokens::space::xs);
        auto line = area.removeFromTop(juce::jmax(playReference_.preferredHeight(), loop_.preferredHeight()));
        for (auto* button : { &playReference_, &playCandidate_, &stopPlayback_ })
        {
            if (button == &playReference_ && stopPreview_.isVisible())
                continue;
            const auto width = button->preferredWidth(tokens::space::md);
            button->setBounds(line.removeFromLeft(width).withSizeKeepingCentre(width, button->preferredHeight()));
            line.removeFromLeft(tokens::space::xs);
        }
        line.removeFromLeft(tokens::space::sm);
        loop_.setBounds(line.withSizeKeepingCentre(line.getWidth(), loop_.preferredHeight()));
        area.removeFromTop(tokens::space::xs);
    }
    if (noteButtons_.front().isVisible())
    {
        auto line = area.removeFromTop(noteButtons_.front().preferredHeight());
        for (auto& button : noteButtons_)
        {
            const auto width = button.preferredWidth(tokens::space::md);
            button.setBounds(line.removeFromLeft(width));
            line.removeFromLeft(tokens::space::xs);
        }
        area.removeFromTop(tokens::space::xs);
    }
    if (changes_.front()->isVisible())
    {
        changesTitle_ = takeSection(area);
        for (auto& row : changes_)
            if (row->isVisible())
                row->setBounds(area.removeFromTop(row->preferredHeight()));
        area.removeFromTop(tokens::space::xs);
    }
    matchCaption_.setBounds(area.removeFromTop(tokens::type::caption.lineHeight * 2));
}

void PrismPanel::layoutRecent(juce::Rectangle<int>& area)
{
    recentTitle_ = takeSection(area);
    emptyRecent_ = model_.recent.empty() ? area.removeFromTop(tokens::type::caption.lineHeight * 2) : juce::Rectangle<int>();
    for (std::size_t index = 0; index < recent_.size() && index < model_.recent.size(); ++index)
    {
        auto& row = *recent_[index];
        const auto bounds = area.removeFromTop(row.preferredHeight());
        row.setBounds(bounds);
        row.setVisible(true);
        auto& remove = *recentRemove_[index];
        const auto size = remove.preferredSize();
        remove.setBounds(bounds.withTrimmedRight(tokens::space::md).removeFromRight(size).withSizeKeepingCentre(size, size));
        // A row that the column cut to zero height keeps no room for its button.
        remove.setVisible(row.isVisible() && bounds.getHeight() >= size);
    }
}

void PrismPanel::layoutStatus(juce::Rectangle<int>& area)
{
    stageLine_.setBounds(area.removeFromTop(tokens::type::sectionTitle.lineHeight));
    selectionLine_.setBounds(area.removeFromTop(tokens::type::itemTitle.lineHeight));
    const auto lines = textWidth(nextStep_.getText(), tokens::type::detail) > static_cast<float>(area.getWidth()) ? 2 : 1;
    nextStep_.setMaximumLines(lines);
    nextStep_.setBounds(area.removeFromTop(tokens::type::detail.lineHeight * lines));
}

void PrismPanel::resized()
{
    scroll_.setBounds(getLocalBounds());
    scroll_.relayout();
}

int PrismPanel::layoutPage(int width)
{
    // Measure the complete page before clipping it to the visible height.
    auto area = getLocalBounds().withWidth(width).reduced(margin, 0)
                    .withHeight(tokens::canvas::height * 3 + searchMap_->extraHeight());
    area.removeFromTop(tokens::space::lg);
    const auto narrow = area.getWidth() < tokens::size::workflowNarrowWidth;
    const auto top = area.getY();
    title_ = area.removeFromTop(tokens::type::pageTitle.lineHeight);
    subtitle_ = area.removeFromTop(tokens::type::pageSubtitle.lineHeight);
    if (changeSource_.isVisible())
    {
        const auto changeWidth = changeSource_.preferredWidth(tokens::space::md);
        changeSource_.setBounds(title_.withWidth(juce::jmin(sourceColumnWidth, title_.getWidth())).removeFromRight(changeWidth)
                                    .withHeight(changeSource_.preferredHeight()));
    }
    if (narrow)
    {
        area.removeFromTop(tokens::space::md);
        layoutStatus(area);
    }
    else
    {
        // The status shows above the work area, beside the title, so the stage and the next action stay in view.
        auto status = area.withY(top).withTrimmedLeft(sourceColumnWidth + tokens::space::xxl * 2);
        layoutStatus(status);
        area.setTop(juce::jmax(area.getY(), status.getY()));
    }
    area.removeFromTop(tokens::space::lg);
    divider_ = {};
    if (tokenNotice_.isVisible())
    {
        tokenNotice_.setBounds(area.removeFromTop(tokenNotice_.wrappedHeight(area.getWidth())));
        area.removeFromTop(tokens::space::md);
    }
    layoutSource(area);
    layoutWaveform(area);
    if (narrow)
    {
        const auto hasPlots = searchMap_->isVisible() || factoryPreset_.isVisible();
        if (!hasPlots)
        {
            layoutSettings(area);
            layoutStems(area);
        }
        layoutScores(area);
        layoutMatch(area);
        if (hasPlots)
        {
            layoutSettings(area);
            layoutStems(area);
        }
    }
    else
    {
        auto setup = area.removeFromLeft(juce::jmax(tokens::canvas::prism::setupMinimumWidth, area.getWidth() * 3 / 10));
        auto gap = area.removeFromLeft(tokens::space::xxl);
        layoutSettings(setup);
        layoutStems(setup);
        layoutScores(area);
        layoutMatch(area);
        area.setTop(juce::jmax(setup.getY(), area.getY()));
        gap.setBottom(area.getY());
        if (waveform_->isVisible())
            divider_ = gap.withTrimmedTop(tokens::space::md).withSizeKeepingCentre(
                static_cast<int>(tokens::size::hairline), juce::jmax(0, gap.getHeight() - tokens::space::md));
    }
    const auto height = juce::jmax(getHeight(), area.getY() + tokens::space::xxl + tokens::type::caption.lineHeight);
    footer_ = getLocalBounds().withWidth(width).reduced(margin, 0).withHeight(tokens::type::caption.lineHeight)
                  .withY(height - tokens::space::lg - tokens::type::caption.lineHeight);
    return height;
}

juce::Point<float> PrismPanel::scorePosition(const PrismMatchModel::ScorePoint& point) const
{
    auto graph = scoreGraph_;
    graph.removeFromTop(tokens::type::caption.lineHeight * 2);
    graph.removeFromBottom(tokens::type::caption.lineHeight);
    const auto plot = graph.reduced(tokens::space::xs).toFloat();
    const auto renders = juce::jmax(1.0f, static_cast<float>(model_.match.scores.back().renders));
    return { plot.getX() + plot.getWidth() * static_cast<float>(point.renders) / renders,
             plot.getBottom() - plot.getHeight() * static_cast<float>(point.current) / 100.0f };
}

void PrismPanel::playClosest(const juce::MouseEvent& event)
{
    if (!stopPreview_.isVisible() || model_.match.scores.empty() || !scoreGraph_.contains(event.getPosition()))
        return;
    auto distance = tokens::size::graphNodeHitRadius;
    std::size_t render = 0;
    for (const auto& point : model_.previews)
    {
        const auto delta = scorePosition(point).getDistanceFrom(event.position);
        if (delta <= distance)
        {
            distance = delta;
            render = point.renders;
        }
    }
    if (render)
        send({ PrismActionKind::PreviewImprovement, model_.resultMode, 0, model_.activeMatchRun, render });
}

void PrismPanel::SearchMap::paint(juce::Graphics& graphics)
{
    auto graph = getLocalBounds();
    auto header = graph.removeFromTop(tokens::type::sectionTitle.lineHeight);
    drawText(graphics, "SEARCH MAP", header, tokens::type::sectionTitle);
    if (!search.samples.empty())
        drawText(graphics, number(search.controls.size()) + " controls   " + juce::String(search.explained * 100.0, 1) + "% variance", header,
                 tokens::type::caption, juce::Justification::centredRight);
    auto key = graph.removeFromTop(tokens::type::caption.lineHeight);
    auto axes = graph.removeFromBottom(tokens::type::caption.lineHeight);
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(graph.toFloat(), tokens::size::insetRadius);
    if (search.samples.empty())
    {
        drawText(graphics, "Waiting for the first generation", graph, tokens::type::caption, juce::Justification::centred);
        return;
    }
    auto legend = [&](const juce::String& text, std::uint32_t ink)
    {
        const auto width = juce::roundToInt(textWidth(text, tokens::type::caption)) + tokens::space::xs;
        drawText(graphics, text, key.removeFromLeft(width), tokens::type::caption, colour(ink));
    };
    const auto low = colour(tokens::colour::press);
    const auto high = colour(tokens::colour::glide);
    legend("Loss", tokens::colour::secondaryInk);
    legend(juce::String(minimum, 3), tokens::colour::press);
    const auto scale = key.removeFromLeft(tokens::size::curveThumbnailWidth).reduced(0, tokens::space::xs);
    graphics.setGradientFill(juce::ColourGradient(low, scale.getTopLeft().toFloat(), high, scale.getTopRight().toFloat(), false));
    graphics.fillRect(scale);
    key.removeFromLeft(tokens::space::xs);
    legend(juce::String(maximum, 3), tokens::colour::glide);
    drawText(graphics, "Gen " + number(search.generation), key, tokens::type::caption, juce::Justification::centredRight);
    drawText(graphics, "PCA: PC 1 / PC 2", axes, tokens::type::caption);
    drawText(graphics, hasKeyboardFocus(false) ? "Arrows inspect. Enter plays." : "Select a dot to listen",
             axes, tokens::type::caption, juce::Justification::centredRight);
    if (hasKeyboardFocus(false))
        drawFocusRing(graphics, graph.toFloat(), false);
    juce::Graphics::ScopedSaveState state(graphics);
    graphics.reduceClipRegion(graph);
    const auto plot = graph.reduced(tokens::space::md).toFloat();
    graphics.setColour(colour(tokens::colour::hairline));
    for (int i = 1; i < 4; ++i)
    {
        const auto ratio = static_cast<float>(i) / 4.0f;
        const auto x = plot.getX() + ratio * plot.getWidth();
        const auto y = plot.getY() + ratio * plot.getHeight();
        graphics.drawLine(x, plot.getY(), x, plot.getBottom(), tokens::size::hairline);
        graphics.drawLine(plot.getX(), y, plot.getRight(), y, tokens::size::hairline);
    }
    if (search.majorRadius > 0 && search.minorRadius > 0)
    {
        // Rotate in normalized coordinates before stretching the two axes to the plot.
        juce::Path ellipse;
        const auto a = static_cast<float>(search.majorRadius);
        const auto b = static_cast<float>(search.minorRadius);
        ellipse.addEllipse(-a, -b, a * 2, b * 2);
        const auto center = position(search.center);
        const auto transform = juce::AffineTransform::rotation(static_cast<float>(search.angleRadians))
                                   .scaled(plot.getWidth(), -plot.getHeight()).translated(center.x, center.y);
        ellipse.applyTransform(transform);
        graphics.setColour(colour(tokens::colour::grainWindow));
        graphics.fillPath(ellipse);
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.strokePath(ellipse, juce::PathStrokeType(tokens::size::hairline));
    }
    const auto diameter = tokens::size::graphNodeDiameter;
    const juce::Rectangle<float> dot(diameter, diameter);
    if (!search.trail.empty())
    {
        juce::Path path;
        path.startNewSubPath(position(search.trail.front()));
        graphics.setColour(colour(tokens::colour::secondaryInk));
        for (const auto& point : search.trail)
        {
            path.lineTo(position(point));
            graphics.fillEllipse(dot.withCentre(position(point)).reduced(tokens::size::indicatorWidth));
        }
        path.lineTo(position(search.center));
        graphics.strokePath(path, juce::PathStrokeType(tokens::size::hairline));
    }
    for (const auto* points : { &search.previous, &search.samples })
        for (const auto& point : *points)
        {
            const auto fraction = maximum > minimum ? (point.loss - minimum) / (maximum - minimum) : 0.0;
            auto ink = low.interpolatedWith(high, static_cast<float>(fraction));
            if (points == &search.previous)
                ink = ink.withAlpha(colour(tokens::colour::inactiveVeil).getFloatAlpha());
            graphics.setColour(ink);
            graphics.fillEllipse(dot.withCentre(position(point)));
        }
    juce::Path star;
    star.addStar(position(search.best), 5, diameter / 2, diameter);
    graphics.setColour(colour(tokens::colour::display));
    graphics.strokePath(star, juce::PathStrokeType(tokens::size::graphTraceWidth));
    graphics.setColour(colour(tokens::colour::primaryInk));
    graphics.fillPath(star);
    if (selected != 0 || hasKeyboardFocus(false))
        graphics.drawEllipse(dot.withCentre(position(*trials[selected])).expanded(tokens::size::trackWidth),
                             tokens::size::focusRingWidth);
}

void PrismPanel::paintPage(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));
    drawText(graphics, titleText, title_, tokens::type::pageTitle);
    drawText(graphics, subtitleText, subtitle_, tokens::type::pageSubtitle);
    if (!divider_.isEmpty())
    {
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(divider_);
    }

    // The drop target: a dashed well that shows the focus colour while a file is over the page.
    if (!drop_.isEmpty())
    {
        const auto drop = drop_.toFloat();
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
        drawText(graphics, dropText, drop_.withY(drop_.getY() + tokens::canvas::prism::dropTitleTop).withHeight(tokens::type::itemTitle.lineHeight),
                 tokens::type::itemTitle, juce::Justification::centred);
        drawText(graphics, dropCaption, drop_.withY(drop_.getBottom() - tokens::space::lg - tokens::type::caption.lineHeight)
                                            .withHeight(tokens::type::caption.lineHeight),
                 tokens::type::caption, juce::Justification::centred);
    }

    if (!youtubeTitle_.isEmpty())
    {
        drawText(graphics, "YOUTUBE", youtubeTitle_, tokens::type::sectionTitle);
        if (!youtubeMessage_.isEmpty())
            drawText(graphics, model_.youtube.message, youtubeMessage_, tokens::type::caption);
    }

    drawText(graphics, "SOURCE WAVEFORM", waveformTitle_, tokens::type::sectionTitle);
    searchMap_->paintHeatmap(graphics);
    if (!scoreGraph_.isEmpty())
        drawText(graphics, "SCORE HISTORY", scoreGraph_.withHeight(tokens::type::sectionTitle.lineHeight),
                 tokens::type::sectionTitle);
    if (!scoreGraph_.isEmpty() && model_.match.scores.empty())
    {
        auto header = scoreGraph_.withHeight(tokens::type::caption.lineHeight);
        drawText(graphics, "Waiting for the first score", scoreGraph_, tokens::type::caption, juce::Justification::centred);
        drawText(graphics, "Limit " + juce::String(model_.activeMatchSeconds) + " s", header,
                 tokens::type::caption, juce::Justification::centredRight);
    }
    else if (!scoreGraph_.isEmpty())
    {
        auto graph = scoreGraph_;
        const auto active = extendMatch_.isVisible();
        auto header = graph.removeFromTop(tokens::type::caption.lineHeight);
        const auto& scores = model_.match.scores;
        const auto& last = scores.back();
        auto key = graph.removeFromTop(tokens::type::caption.lineHeight);
        drawText(graphics, "Current " + juce::String(last.current) + "/100",
                 key.removeFromLeft(key.getWidth() / 2), tokens::type::compactButton, colour(tokens::colour::secondaryInk));
        drawText(graphics, "Best " + juce::String(last.best) + "/100", key, tokens::type::compactButton,
                 colour(tokens::colour::press));
        const auto limit = active ? " / " + juce::String(model_.activeMatchSeconds) : juce::String();
        drawText(graphics, juce::String(last.seconds, 1) + limit + " s", header, tokens::type::caption,
                 juce::Justification::centredRight);
        auto axis = graph.removeFromBottom(tokens::type::caption.lineHeight);
        drawText(graphics, "0 renders", axis, tokens::type::caption);
        drawText(graphics, juce::String(static_cast<juce::int64>(last.renders)) + " renders", axis,
                 tokens::type::caption, juce::Justification::centredRight);
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(graph.toFloat(), tokens::size::insetRadius);
        juce::Path trace;
        juce::Path current;
        juce::Point<float> end;
        for (const auto& score : scores)
        {
            const auto value = scorePosition(score);
            auto best = score;
            best.current = score.best;
            const auto position = scorePosition(best);
            if (&score == &scores.front())
            {
                current.startNewSubPath(value);
                trace.startNewSubPath(position);
            }
            else
            {
                current.lineTo(value);
                trace.lineTo(position.x, end.y);
                trace.lineTo(position);
            }
            end = position;
        }
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.strokePath(current, juce::PathStrokeType(tokens::size::hairline));
        graphics.setColour(colour(tokens::colour::press));
        graphics.strokePath(trace, juce::PathStrokeType(tokens::size::graphTraceWidth));
        constexpr auto diameter = tokens::size::graphNodeDiameter;
        if (model_.previews.empty())
            graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(end));
        for (const auto& preview : model_.previews)
        {
            graphics.setColour(colour(model_.playingRender == preview.renders ? tokens::colour::primaryInk
                                                                              : tokens::colour::press));
            graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(scorePosition(preview)));
        }
    }
    if (!emptyWaveform_.isEmpty())
        drawText(graphics, emptyWaveformText, emptyWaveform_, tokens::type::caption, juce::Justification::topLeft);
    if (!sourceLines_.isEmpty())
    {
        auto lines = sourceLines_;
        drawText(graphics, model_.sourceName, lines.removeFromTop(tokens::type::itemTitle.lineHeight), tokens::type::itemTitle);
        drawText(graphics, model_.sourceDetail, lines, tokens::type::detail);
        drawText(graphics, "0:00", axis_, tokens::type::caption);
        drawText(graphics, clockText(model_.durationSeconds), axis_, tokens::type::caption, juce::Justification::centredRight);
        drawText(graphics, clipText(model_), clipCaption_, tokens::type::caption,
                 colour(clipMarked(model_) ? tokens::colour::secondaryInk : tokens::colour::caption));
        if (!transportTime_.isEmpty())
            drawText(graphics, timeText(), transportTime_, tokens::type::detail);
        if (!transportHint_.isEmpty())
        {
            const auto& listen = model_.listen;
            const auto hint = listen.error.isNotEmpty() ? listen.error
                            : listen.marking ? "Clip start at " + tenthsText(static_cast<double>(listen.markIn) / model_.sampleRate)
                                                   + ". Press Space to set the end, or Escape to cancel."
                                             : juce::String(listenHint);
            drawText(graphics, hint, transportHint_, tokens::type::caption,
                     colour(listen.error.isNotEmpty() ? tokens::colour::error : tokens::colour::caption));
        }
    }

    if (!stemTitle_.isEmpty())
    {
        drawText(graphics, "STEMS", stemTitle_, tokens::type::sectionTitle);
        graphics.setFont(font(tokens::type::caption));
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.drawFittedText(stemText(model_), stemCaption_, juce::Justification::topLeft, 2, 1.0f);
    }

    if (!notesTitle_.isEmpty())
        drawText(graphics, "NOTES", notesTitle_, tokens::type::sectionTitle);
    if (!matchTitle_.isEmpty())
        drawText(graphics, "MATCH", matchTitle_, tokens::type::sectionTitle);
    if (!changesTitle_.isEmpty())
        drawText(graphics, "CHANGES", changesTitle_, tokens::type::sectionTitle);

    drawText(graphics, "RECENT SOURCES", recentTitle_, tokens::type::sectionTitle);
    if (!emptyRecent_.isEmpty())
        drawText(graphics, emptyRecentText, emptyRecent_, tokens::type::caption, juce::Justification::topLeft);

    const auto iconArea = footer_.withWidth(tokens::size::icon).toFloat();
    drawIcon(graphics, Icon::Information, iconArea, colour(tokens::colour::information));
    drawText(graphics, footerText, footer_.withTrimmedLeft(tokens::size::icon + tokens::space::sm), tokens::type::caption,
             colour(tokens::colour::information));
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
