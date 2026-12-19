#include "panels/SeaboardPage.h"

#include "components/Icons.h"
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
            return;
        }
        // A surface that refuses input dims its light lines. A copy takes the caption ink for this one draw.
        auto copy = art->createCopy();
        copy->replaceColour(colour(tokens::colour::secondaryInk), colour(tokens::colour::caption));
        copy->draw(graphics, 1.0f, transform);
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
    stage_->setDimmed(!model_.pianoEnabled);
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
