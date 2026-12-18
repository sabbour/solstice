#include "panels/SeaboardPage.h"

#include "components/PianoKeyboard.h"
#include "theme/SolsticeTheme.h"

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

// The stage, the body shadow, and the body. JUCE keeps the drawing in an image, so a mark repaint only copies it.
class SeaboardPage::Stage final : public juce::Component
{
public:
    Stage()
    {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setBufferedToImage(true);
    }

    void paint(juce::Graphics& graphics) override
    {
        namespace size = tokens::size;
        namespace palette = tokens::colour;
        graphics.fillAll(colour(palette::stage));

        const auto body = pageArea(tokens::canvas::seaboard::body).toFloat();
        juce::Path outline;
        outline.addRoundedRectangle(body, size::seaboardBodyRadius);
        paintShadow(graphics, body);

        graphics.setGradientFill(juce::ColourGradient::vertical(colour(palette::seaboardBodyTop), body.getY(),
                                                                colour(palette::seaboardBodyBottom), body.getBottom()));
        graphics.fillPath(outline);

        // The rubber edge catches the light along the top of the body.
        graphics.setColour(colour(palette::keywaveHighlight));
        graphics.fillRect(body.reduced(size::seaboardBodyRadius, 0.0f)
                              .withY(body.getY() + size::hairline)
                              .withHeight(size::hairline));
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

SeaboardPage::SeaboardPage()
    : stage_(std::make_unique<Stage>()),
      frame_(std::make_unique<SurfaceFrame>()),
      surface_(frame_->surface)
{
    addAndMakeVisible(*stage_);
    // The chevrons sit outside the surface, so the reading and Tab order is Octave down, the surface, Octave up.
    addAndMakeVisible(octaveDown_);
    addAndMakeVisible(*frame_);
    addAndMakeVisible(octaveUp_);
    octaveDown_.setExplicitFocusOrder(1);
    frame_->setExplicitFocusOrder(2);
    surface_.setExplicitFocusOrder(1);
    octaveUp_.setExplicitFocusOrder(3);
    octaveDown_.setEventCallback([this](const ItemEvent&) { stepOctave(-1); });
    octaveUp_.setEventCallback([this](const ItemEvent&) { stepOctave(1); });
    update();
}

SeaboardPage::~SeaboardPage() = default;

void SeaboardPage::setModel(SeaboardPageModel model)
{
    model_ = std::move(model);
    update();
}

void SeaboardPage::setPianoCallback(PianoGestureCallback callback)
{
    surface_.setGestureCallback(std::move(callback));
}

void SeaboardPage::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    surface_.setFeedback(std::move(feedback));
}

void SeaboardPage::releaseNotes()
{
    surface_.releaseGestures();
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
    update();
}

juce::Component& SeaboardPage::stage() noexcept
{
    return *stage_;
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
    const auto& shown = surface_.model();
    if (shown.keyboard.id != surface.keyboard.id || shown.keyboard.enabled != surface.keyboard.enabled
        || shown.keyboard.statusCaption != surface.keyboard.statusCaption || shown.reducedMotion != surface.reducedMotion)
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
    octaveUp_.setModel(chevronModel("seaboard.octave-up", "Octave up", Icon::Chevron, first < seaboardHighestFirstNote));
    attachHelp(octaveUp_, catalogHelp("seaboard.octave-up", range));
}

void SeaboardPage::resized()
{
    stage_->setBounds(getLocalBounds());
    frame_->setBounds(pageArea(tokens::canvas::seaboard::surface));
    octaveDown_.setBounds(pageArea(tokens::canvas::seaboard::octaveDown));
    octaveUp_.setBounds(pageArea(tokens::canvas::seaboard::octaveUp));
}

void SeaboardPage::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();

    // AppShell removes the page when the user leaves it. Notes that the user holds must not stay on.
    if (getParentComponent() == nullptr)
        releaseNotes();
}
} // namespace solstice::ui
