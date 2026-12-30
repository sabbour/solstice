#include "panels/SeaboardPage.h"

#include "components/Icons.h"
#include "components/PianoKeyboard.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int notesPerOctave { 12 };
// JUCE blurs a shadow with a spread of the square root of its radius. The page blurs the body shadow at one eighth of
// its size and scales it up, so the shadow radius gives a soft spread of 40% of the radius.
constexpr int shadowStep { 8 };

// A rectangle of tokens::canvas::seaboard in page coordinates. The page starts at the top of the stage.
juce::Rectangle<int> pageArea(const tokens::canvas::Bounds& bounds)
{
    const auto& stage = tokens::canvas::seaboard::stage;
    return { bounds.x - stage.x, bounds.y - stage.y, bounds.width, bounds.height };
}

IconButtonModel chevronModel(const juce::String& id, const juce::String& label, Icon icon, bool enabled)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = icon;
    model.framed = false;
    model.enabled = enabled;
    model.compact = true;
    return model;
}
} // namespace

// The page fill, the body shadow, and the body art. JUCE keeps the drawing in an image, so a mark repaint only copies it.
class SeaboardPage::Stage final : public juce::Component
{
public:
    Stage()
    {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setBufferedToImage(true);
    }

    void setDimmed(bool dimmed)
    {
        if (dimmed == dimmed_)
            return;
        dimmed_ = dimmed;
        repaint();
    }

    int paints() const noexcept { return paints_; }

    void setAppearance(SeaboardAppearance appearance)
    {
        if (appearance_ == appearance)
            return;
        appearance_ = appearance;
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        ++paints_;
        graphics.fillAll(colour(tokens::colour::window));
        const auto body = pageArea(tokens::canvas::seaboard::body).toFloat();
        paintShadow(graphics, body);

        const auto* art = seaboardArt();
        const auto* composite = dynamic_cast<const juce::DrawableComposite*>(art);
        if (composite == nullptr)
            return;
        // The view box is the body, so the keywaves of the art have the centres of the surface cells.
        const auto transform = juce::RectanglePlacement(juce::RectanglePlacement::stretchToFit)
                                   .getTransformToFit(composite->getContentArea(), body);
        if (!dimmed_)
        {
            art->draw(graphics, 1.0f, transform);
        }
        else
        {
            // A surface that refuses input dims its light lines. A copy takes the caption ink for this one draw.
            auto copy = art->createCopy();
            copy->replaceColour(colour(tokens::colour::secondaryInk), colour(tokens::colour::caption));
            copy->draw(graphics, 1.0f, transform);
        }
        if (appearance_ == SeaboardAppearance::Piano)
        {
            const auto field = pageArea(tokens::canvas::seaboard::surface).toFloat()
                                   .reduced(0.0f, static_cast<float>(tokens::size::seaboardRibbonHeight));
            const auto width = field.getWidth() / static_cast<float>(seaboardNoteCount);
            for (int index = 0; index < seaboardNoteCount; ++index)
            {
                if (PianoKeyboard::isBlackKey(index))
                    continue;
                const auto cell = field.withX(field.getX() + width * static_cast<float>(index)).withWidth(width);
                graphics.setColour(colour(tokens::colour::primaryInk));
                graphics.fillRect(cell);
                graphics.setColour(colour(tokens::colour::keywaveShadow));
                graphics.drawRect(cell, tokens::size::hairline);
            }
        }
    }

private:
    static void paintShadow(juce::Graphics& graphics, juce::Rectangle<float> body)
    {
        namespace size = tokens::size;
        const auto step = static_cast<float>(shadowStep);
        const auto area = body.translated(0.0f, static_cast<float>(size::seaboardShadowOffset))
                              .expanded(static_cast<float>(size::seaboardShadowRadius + shadowStep));
        juce::Image small(juce::Image::ARGB, juce::roundToInt(std::ceil(area.getWidth() / step)),
                          juce::roundToInt(std::ceil(area.getHeight() / step)), true);
        const auto target = area.withSize(static_cast<float>(small.getWidth()) * step, static_cast<float>(small.getHeight()) * step);
        {
            juce::Graphics shadow(small);
            juce::Path outline;
            outline.addRoundedRectangle(body.translated(-area.getX(), static_cast<float>(size::seaboardShadowOffset) - area.getY())
                                            .transformedBy(juce::AffineTransform::scale(1.0f / step)),
                                        size::seaboardBodyRadius / step);
            juce::DropShadow(colour(tokens::colour::seaboardShadow), size::seaboardShadowRadius / shadowStep, {})
                .drawForPath(shadow, outline);
        }
        graphics.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        graphics.drawImage(small, target);
    }

    bool dimmed_ { false };
    SeaboardAppearance appearance_ { SeaboardAppearance::Dark };
    int paints_ { 0 };
};

// The help target of the playing surface. The shell reads the help of the nearest target above the surface.
class SeaboardPage::SurfaceFrame final : public juce::Component, public SettableHelpTarget
{
public:
    SurfaceFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(surface);
    }

    void resized() override { surface.setBounds(getLocalBounds()); }

    SeaboardSurface surface;
};

// The holder of the preset selector. The label line of the selector sits above the holder, so only the box shows.
class SeaboardPage::PresetFrame final : public juce::Component
{
public:
    PresetFrame()
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(selector);
    }

    void resized() override
    {
        const auto label = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        selector.setBounds(0, -label, getWidth(), label + getHeight());
    }

    ComboBox selector;
};

SeaboardPage::SeaboardPage()
    : stage_(std::make_unique<Stage>()),
      frame_(std::make_unique<SurfaceFrame>()),
      presetFrame_(std::make_unique<PresetFrame>()),
      surface_(frame_->surface),
      presetSelector_(presetFrame_->selector)
{
    addAndMakeVisible(*stage_);
    addAndMakeVisible(*presetFrame_);
    addAndMakeVisible(octaveDown_);
    addAndMakeVisible(*frame_);
    addAndMakeVisible(octaveUp_);
    addChildComponent(strip_);
    presetFrame_->setExplicitFocusOrder(4);
    octaveDown_.setExplicitFocusOrder(5);
    frame_->setExplicitFocusOrder(6);
    surface_.setExplicitFocusOrder(1);
    octaveUp_.setExplicitFocusOrder(7);
    strip_.setExplicitFocusOrder(8);
    // The switch comes first in the reading order. It is hidden until the owner sets its callback.
    viewSwitch_.setOptions({ "Seaboard", "Perform" });
    viewSwitch_.setExplicitFocusOrder(1);
    addChildComponent(viewSwitch_);
    viewSwitch_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit && juce::roundToInt(event.value) == 1 && performCallback_)
            performCallback_();
        showViewSwitch();
    });
    // The Tuning button follows the switch. It is hidden until the owner sets its callback.
    tuning_.setExplicitFocusOrder(2);
    addChildComponent(tuning_);
    keys_.setOptions({ "Dark", "Piano" });
    keys_.keepFocusOnClick();
    keys_.setExplicitFocusOrder(3);
    addAndMakeVisible(keys_);
    keys_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset)
            setAppearance(event.value >= 0.5 ? SeaboardAppearance::Piano : SeaboardAppearance::Dark);
    });
    setAppearance(SeaboardAppearance::Dark);
    octaveDown_.setEventCallback([this](const ItemEvent&) { stepOctave(-1); });
    octaveUp_.setEventCallback([this](const ItemEvent&) { stepOctave(1); });
    presetSelector_.setEventCallback([this](const ControlEvent& event) { choosePreset(event); });
    presetSelector_.setChoices({});
    // The menu opens in a fixed area under the box. Thus it does not measure each of thousands of names first.
    presetSelector_.setMenuArea([this]
    {
        const auto rows = static_cast<int>(presets_.rows.size());
        const auto height = juce::jmin(tokens::editor::menuMaxHeight,
                                       rows * tokens::editor::menuRowHeight + 2 * tokens::space::xs);
        const auto box = presetSelector_.getLocalArea(presetFrame_.get(), presetFrame_->getLocalBounds());
        return box.withY(box.getBottom()).withHeight(height);
    });
    update();
    setPresets(presets_);
}

SeaboardPage::~SeaboardPage() = default;

void SeaboardPage::setModel(SeaboardPageModel model)
{
    model_ = std::move(model);
    update();
}

void SeaboardPage::setPianoCallback(PianoGestureCallback callback)
{
    surface_.setGestureCallback(callback);
    strip_.setGestureCallback(std::move(callback));
}

void SeaboardPage::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    strip_.setFeedback(feedback);
    surface_.setFeedback(std::move(feedback));
}

void SeaboardPage::releaseNotes()
{
    surface_.releaseGestures();
    strip_.releaseGestures();
}

void SeaboardPage::stepOctave(int octaves)
{
    auto surface = surface_.model();
    const auto next = clampSeaboardFirstNote(surface.firstNote + octaves * notesPerOctave);
    if (next == surface.firstNote)
        return;
    // The surface ends its notes before the range changes, so no note moves under a finger.
    surface.firstNote = next;
    surface_.setModel(surface);
    // The strip gets new notes, so it ends its gestures too.
    update();
}

void SeaboardPage::setPresets(SeaboardPresetsModel model)
{
    // A list can have thousands of rows, so the selector builds its items again only when the list changes.
    const auto rowsChanged = model.rows != presets_.rows;
    presets_ = std::move(model);
    const auto& rows = presets_.rows;
    if (rowsChanged)
    {
        std::vector<SelectorChoice> choices;
        choices.reserve(rows.size());
        for (std::size_t index = 0; index < rows.size(); ++index)
        {
            SelectorChoice choice { rows[index].name, static_cast<double>(index) };
            if (rows[index].type.has_value())
                choice.marker = presetKindMarker(*rows[index].type);
            choices.push_back(std::move(choice));
        }
        presetSelector_.setChoices(std::move(choices));
    }

    const auto loaded = std::find_if(rows.begin(), rows.end(),
                                     [this](const auto& row) { return row.id == presets_.loadedId; });
    ControlModel selector;
    selector.id = "seaboard.preset";
    selector.label = "Preset";
    selector.maximum = juce::jmax(0.0, static_cast<double>(rows.size()) - 1.0);
    selector.step = 1.0;
    // A preset that is not in the list, for example a new preset, shows its name and selects no row.
    selector.value = loaded != rows.end() ? static_cast<double>(std::distance(rows.begin(), loaded)) : -1.0;
    selector.valueText = loaded != rows.end() ? juce::String() : presets_.name;
    selector.compact = true;
    selector.enabled = !rows.empty();
    selector.help = catalogHelp("seaboard.preset");
    presetSelector_.setModel(std::move(selector));
}

void SeaboardPage::setPresetCallback(std::function<void(const LoadPreset&)> callback)
{
    presetCallback_ = std::move(callback);
}

void SeaboardPage::choosePreset(const ControlEvent& event)
{
    const auto index = juce::roundToInt(event.value);
    if (event.gesture != ControlGesture::Commit || index < 0 || index >= static_cast<int>(presets_.rows.size()))
        return;
    LoadPreset action { presets_.rows[static_cast<std::size_t>(index)].id };
    if (action.id == presets_.loadedId)
        return;
    // The new preset replaces the sound under the fingers, so the local notes end first, as on a page change.
    releaseNotes();
    if (presetCallback_)
        presetCallback_(action);
}

juce::Component& SeaboardPage::stage() noexcept
{
    return *stage_;
}

int SeaboardPage::instrumentPaints() const noexcept
{
    return stage_->paints();
}

void SeaboardPage::update()
{
    MpePianoModel surface;
    surface.firstNote = surface_.model().firstNote;
    surface.keyboard.id = "seaboard.surface";
    surface.keyboard.label = "Seaboard Block";
    surface.keyboard.enabled = model_.pianoEnabled;
    surface.keyboard.statusCaption = model_.pianoEnabled ? juce::String() : model_.pianoStatus;
    surface.reducedMotion = model_.reducedMotion;
    surface.keyboard.keyCents = model_.keyCents;
    stage_->setDimmed(!model_.pianoEnabled);
    const auto& shown = surface_.model();
    if (shown.keyboard.id != surface.keyboard.id || shown.keyboard.enabled != surface.keyboard.enabled
        || shown.keyboard.statusCaption != surface.keyboard.statusCaption || shown.reducedMotion != surface.reducedMotion
        || shown.keyboard.keyCents != surface.keyboard.keyCents)
        surface_.setModel(surface);

    auto help = catalogHelp("seaboard.surface", std::nullopt, model_.pianoEnabled ? std::vector<HelpNotice>() : model_.pianoNotices);
    jassert(help.has_value());
    surface_.setDescription(help.has_value() ? descriptionText(*help) : juce::String());
    frame_->setHelpModel(std::move(help));

    // The page shows no range text, so the chevron help gives the range as its value.
    const auto first = surface_.firstNote();
    const auto range = PianoKeyboard::noteName(first) + " - " + PianoKeyboard::noteName(surface_.lastNote());
    octaveDown_.setModel(chevronModel("seaboard.octave-down", "Octave down", Icon::ChevronLeft, first > seaboardLowestFirstNote));
    attachHelp(octaveDown_, catalogHelp("seaboard.octave-down", range));
    updateStrip();
    octaveUp_.setModel(chevronModel("seaboard.octave-up", "Octave up", Icon::Chevron, first < seaboardHighestFirstNote));
    attachHelp(octaveUp_, catalogHelp("seaboard.octave-up", range));
}

void SeaboardPage::resized()
{
    stage_->setBounds(getLocalBounds());
    presetFrame_->setBounds(pageArea(tokens::canvas::seaboard::presets));
    frame_->setBounds(pageArea(tokens::canvas::seaboard::surface));
    octaveDown_.setBounds(pageArea(tokens::canvas::seaboard::octaveDown));
    octaveUp_.setBounds(pageArea(tokens::canvas::seaboard::octaveUp));
    strip_.setBounds(pageArea(tokens::canvas::seaboard::quarterTones));
    updateStrip();
    const auto switchArea = pageArea(tokens::canvas::seaboard::viewSwitch);
    viewSwitch_.setBounds(switchArea.withHeight(viewSwitch_.preferredHeight()));
    const auto tuningArea = pageArea(tokens::canvas::seaboard::tuningButton);
    tuning_.setBounds(tuningArea.withHeight(tuning_.preferredHeight()));
    const auto keysArea = pageArea(tokens::canvas::seaboard::keys);
    keys_.setBounds(keysArea.withHeight(keys_.preferredHeight()));
}

void SeaboardPage::setAppearance(SeaboardAppearance appearance)
{
    stage_->setAppearance(appearance);
    surface_.setAppearance(appearance);
    ControlModel model;
    model.id = "seaboard.keys";
    model.label = "Keys";
    model.maximum = 1.0;
    model.step = 1.0;
    model.value = appearance == SeaboardAppearance::Piano ? 1.0 : 0.0;
    model.compact = true;
    keys_.setModel(std::move(model));
}

void SeaboardPage::updateStrip()
{
    QuarterToneRowModel row;
    row.id = "seaboard.quarterTones";
    row.label = "Seaboard Block +50 cents";
    row.enabled = model_.pianoEnabled;
    row.bendRange = surface_.model().keyboard.bendRange;
    const auto width = surface_.cellBounds(surface_.firstNote()).getWidth();
    row.semitoneWidth = width;
    if (model_.quarterTones && width > 0.0f)
    {
        // Each cell starts at the centre of its keywave, so it sits between that pitch and the next one.
        for (auto note = surface_.firstNote(); note <= surface_.lastNote(); ++note)
        {
            const auto centre = strip_.getLocalPoint(&surface_, surface_.cellBounds(note).getCentre()).x;
            row.cells.push_back({ note, { centre, 0.0f, width, static_cast<float>(strip_.getHeight()) } });
        }
        row.captionBounds = { 0.0f, 0.0f, row.cells.front().bounds.getX(), static_cast<float>(strip_.getHeight()) };
    }
    strip_.setModel(std::move(row));
    strip_.setVisible(model_.quarterTones);
}

void SeaboardPage::setPerformCallback(std::function<void()> callback)
{
    performCallback_ = std::move(callback);
    showViewSwitch();
}

void SeaboardPage::setTuningCallback(std::function<void()> callback)
{
    tuning_.setVisible(static_cast<bool>(callback));
    tuning_.setCallback(std::move(callback));
}

void SeaboardPage::setTuningButton(TuningButtonModel model)
{
    tuning_.setModel(std::move(model));
}

void SeaboardPage::showViewSwitch()
{
    ControlModel model;
    model.id = "seaboard.view";
    model.label = "View";
    model.maximum = 1.0;
    model.step = 1.0;
    model.compact = true;
    viewSwitch_.setModel(model);
    viewSwitch_.setVisible(static_cast<bool>(performCallback_));
}

void SeaboardPage::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();

    // AppShell removes the page when the user leaves it. Notes that the user holds must not stay on.
    if (getParentComponent() == nullptr)
        releaseNotes();
}
} // namespace solstice::ui
