#include <doctest/doctest.h>

#include "components/CropEditor.h"
#include "panels/CoverCropPanel.h"
#include "shell/AppShell.h"

#include <vector>

namespace
{
using namespace solstice::ui;

constexpr int sourceWidth { 2400 };
constexpr int sourceHeight { 1600 };

juce::Image sourceImage()
{
    // Four colored quadrants, so a wrong preview area changes the mean color.
    juce::Image image(juce::Image::ARGB, 240, 160, true, juce::SoftwareImageType());
    juce::Graphics graphics(image);
    graphics.fillAll(colour(tokens::colour::strike));
    graphics.setColour(colour(tokens::colour::press));
    graphics.fillRect(120, 0, 120, 80);
    graphics.setColour(colour(tokens::colour::slide));
    graphics.fillRect(0, 80, 120, 80);
    graphics.setColour(colour(tokens::colour::lift));
    graphics.fillRect(120, 80, 120, 80);
    return image;
}

CoverCropModel fixture()
{
    CoverCropModel model;
    model.id = "test.crop";
    model.packId = "starter";
    model.sourceRevision = "7";
    model.sourceName = "cover.png";
    model.sourceWidth = sourceWidth;
    model.sourceHeight = sourceHeight;
    model.image = sourceImage();
    model.crop = { 600, 200, 650, 1000 };
    model.packName = "Chillwave Drifting";
    model.author = "Solstice";
    return model;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> downPosition)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             downPosition,
             now,
             1,
             position != downPosition };
}

void drag(CropEditor& editor, juce::Point<float> from, juce::Point<float> to)
{
    editor.mouseDown(mouseEvent(editor, from, from));
    editor.mouseDrag(mouseEvent(editor, to, from));
    editor.mouseUp(mouseEvent(editor, to, from));
}

juce::KeyPress key(int code, juce::ModifierKeys modifiers = {}, juce::juce_wchar text = 0)
{
    return { code, modifiers, text };
}

juce::Point<int> corner(const CropRect& crop, CropCorner which)
{
    const auto left = which == CropCorner::TopLeft || which == CropCorner::BottomLeft;
    const auto top = which == CropCorner::TopLeft || which == CropCorner::TopRight;
    return { left ? crop.x : crop.x + crop.width, top ? crop.y : crop.y + crop.height };
}

CropCorner opposite(CropCorner which)
{
    return cropCorners[(static_cast<std::size_t>(which) + 2) % cropCorners.size()];
}

void checkInside(const CropRect& crop, int width = sourceWidth, int height = sourceHeight)
{
    CAPTURE(crop.x);
    CAPTURE(crop.y);
    CAPTURE(crop.width);
    CAPTURE(crop.height);
    CHECK(cropFitsSource(crop, width, height));
    CHECK(crop.width >= minimumCropWidth(width, height));
}

} // namespace

TEST_CASE("Crop rules keep a 13:20 crop inside sources of each shape")
{
    const std::vector<juce::Point<int>> sources { { 2400, 1600 }, { 1600, 2400 }, { 300, 300 }, { 7, 3 }, { 1, 1 } };

    for (const auto source : sources)
    {
        const auto width = source.x;
        const auto height = source.y;
        CAPTURE(width);
        CAPTURE(height);

        // Reset selects the largest centred 13:20 crop.
        const auto reset = largestCentredCrop(width, height);
        checkInside(reset, width, height);
        CHECK(reset.width == juce::jmin(width, cropWidthFor(height)));
        CHECK(reset.height == cropHeightFor(reset.width));
        // One more pixel of width does not fit, so the crop is the largest.
        CHECK((reset.width == width || cropHeightFor(reset.width + 1) > height));
        CHECK(reset.x == (width - reset.width) / 2);
        CHECK(reset.y == (height - reset.height) / 2);
        CHECK(cropZoomPercent(reset, width, height) == cropZoom::minimumPercent);

        for (const auto percent : { -50, 100, 140, 250, 1000 })
            checkInside(zoomCrop(reset, percent, width, height), width, height);
        CHECK(cropZoomPercent(zoomCrop(reset, 1000, width, height), width, height) <= cropZoom::maximumPercent);

        const auto small = zoomCrop(reset, cropZoom::maximumPercent, width, height);
        for (const auto delta : { juce::Point<int>(-100000, 0), { 100000, 0 }, { 0, -100000 }, { 0, 100000 }, { 3, -2 } })
            checkInside(moveCrop(small, delta.x, delta.y, width, height), width, height);

        for (const auto which : cropCorners)
        {
            for (const auto target : { juce::Point<int>(-100000, -100000), { 100000, 100000 }, { -100000, 100000 },
                                       { 100000, -100000 }, { width / 2, height / 2 } })
            {
                const auto dragged = dragCropCorner(small, which, target, width, height);
                checkInside(dragged, width, height);
                // The opposite corner stays fixed.
                CHECK(corner(dragged, opposite(which)) == corner(small, opposite(which)));
            }
        }

        for (const auto crop : { CropRect {}, CropRect { -5, -5, 100000, 100000 }, CropRect { width, height, 1, 1 } })
            checkInside(limitCrop(crop, width, height), width, height);
    }

    CHECK(limitCrop({ 1, 2, 3, 4 }, 0, 100) == CropRect {});
}

TEST_CASE("Handles, drag, arrows, zoom, and Reset Crop keep the 13:20 crop inside the source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CoverCropPanel panel;
    panel.setModel(fixture());
    panel.setSize(1024, 700);
    auto& editor = panel.cropEditor();
    REQUIRE(editor.getWidth() > 0);

    // Each handle drags its corner past the source edge. The opposite corner stays fixed.
    for (const auto which : cropCorners)
    {
        CAPTURE(static_cast<int>(which));
        panel.setModel(fixture());
        const auto before = panel.candidate();
        const auto from = editor.handle(which).getBounds().getCentre().toFloat();
        const auto outward = juce::Point<float>(which == CropCorner::TopLeft || which == CropCorner::BottomLeft ? -2000.0f : 2000.0f,
                                                which == CropCorner::TopLeft || which == CropCorner::TopRight ? -2000.0f : 2000.0f);
        drag(editor, from, from + outward);
        checkInside(panel.candidate());
        CHECK(panel.candidate().width > before.width);
        CHECK(corner(panel.candidate(), opposite(which)) == corner(before, opposite(which)));

        drag(editor, editor.handle(which).getBounds().getCentre().toFloat(), editor.frameBounds().getCentre());
        checkInside(panel.candidate());
    }

    // A drag inside the frame moves it and stops at the source edge.
    panel.setModel(fixture());
    drag(editor, editor.frameBounds().getCentre(), editor.frameBounds().getCentre() + juce::Point<float>(5000.0f, 5000.0f));
    CHECK(panel.candidate() == CropRect { sourceWidth - 650, sourceHeight - 1000, 650, 1000 });

    // Escape during a drag goes back to the start crop.
    panel.setModel(fixture());
    const auto centre = editor.frameBounds().getCentre();
    editor.mouseDown(mouseEvent(editor, centre, centre));
    editor.mouseDrag(mouseEvent(editor, centre.translated(-40.0f, 0.0f), centre));
    CHECK(panel.candidate() != fixture().crop);
    CHECK(editor.keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(panel.candidate() == fixture().crop);
    editor.mouseUp(mouseEvent(editor, centre, centre));

    // The arrow keys move by 1 % of the short side. Shift moves by one pixel.
    panel.setModel(fixture());
    CHECK(editor.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(panel.candidate().x == 616);
    CHECK(editor.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier)));
    CHECK(panel.candidate().y == 201);
    for (int press = 0; press < 200; ++press)
        editor.keyPressed(key(juce::KeyPress::leftKey));
    for (int press = 0; press < 200; ++press)
        editor.keyPressed(key(juce::KeyPress::upKey));
    CHECK(panel.candidate().x == 0);
    CHECK(panel.candidate().y == 0);
    checkInside(panel.candidate());

    // + and - change the zoom within its range.
    for (int press = 0; press < 30; ++press)
        CHECK(editor.keyPressed(key('=', juce::ModifierKeys::shiftModifier, '+')));
    CHECK(cropZoomPercent(panel.candidate(), sourceWidth, sourceHeight) == cropZoom::maximumPercent);
    CHECK(panel.zoomSlider().model().value == cropZoom::maximumPercent);
    checkInside(panel.candidate());
    for (int press = 0; press < 30; ++press)
        CHECK(editor.keyPressed(key('-', {}, '-')));
    CHECK(panel.candidate().height == sourceHeight);
    checkInside(panel.candidate());

    // The Zoom slider changes the size around the centre.
    panel.setModel(fixture());
    CHECK(panel.zoomSlider().model().valueText == "160");
    CHECK(panel.zoomSlider().keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(cropZoomPercent(panel.candidate(), sourceWidth, sourceHeight) == 161);
    checkInside(panel.candidate());

    // Reset Crop selects the largest centred crop.
    panel.resetButton().onClick();
    CHECK(panel.candidate() == CropRect { 680, 0, 1040, 1600 });
    CHECK(panel.zoomSlider().model().value == cropZoom::minimumPercent);

    // The crop uses source pixels, so the crop keeps its value when the panel size changes.
    const auto kept = panel.candidate();
    panel.setSize(700, 900);
    CHECK(panel.candidate() == kept);
    CHECK(editor.frameBounds().getHeight() == doctest::Approx(editor.imageBounds().getHeight()));
}

TEST_CASE("The zoom keys change the size of a crop on a small source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto side : { 3, 4, 5, 20, 25 })
    {
        CAPTURE(side);
        CropEditor editor;
        editor.setCropCallback([&](const CropRect& crop)
        {
            auto next = editor.model();
            next.crop = crop;
            editor.setModel(next);
        });

        CropEditorModel model;
        model.image = juce::Image(juce::Image::ARGB, side, side, true, juce::SoftwareImageType());
        model.sourceWidth = side;
        model.sourceHeight = side;
        editor.setModel(model);
        editor.setSize(200, 200);

        // Each + makes the crop smaller until it reaches the smallest size.
        while (editor.model().crop.width > minimumCropWidth(side, side))
        {
            const auto before = editor.model().crop.width;
            CHECK(editor.keyPressed(key('=', juce::ModifierKeys::shiftModifier, '+')));
            REQUIRE(editor.model().crop.width < before);
            checkInside(editor.model().crop, side, side);
        }
        // The size is a whole pixel count, so the smallest crop can give less than the maximum zoom.
        CHECK(cropZoomPercent(editor.model().crop, side, side) <= cropZoom::maximumPercent);

        // Each - makes the crop larger until it is the largest crop that fits.
        while (editor.model().crop.width < largestCentredCrop(side, side).width)
        {
            const auto before = editor.model().crop.width;
            CHECK(editor.keyPressed(key('-', {}, '-')));
            REQUIRE(editor.model().crop.width > before);
            checkInside(editor.model().crop, side, side);
        }
        CHECK(cropZoomPercent(editor.model().crop, side, side) == cropZoom::minimumPercent);
    }
}

TEST_CASE("Escape during a Zoom drag restores the crop from the start of the drag")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CoverCropPanel panel;
    auto model = fixture();
    model.crop = { 0, 0, 416, 640 };
    panel.setModel(model);
    panel.setSize(1024, 700);

    auto* slider = dynamic_cast<juce::Slider*>(panel.zoomSlider().getChildComponent(0));
    REQUIRE(slider != nullptr);
    const auto y = static_cast<float>(slider->getHeight()) * 0.5f;
    const juce::Point<float> start { slider->getPositionOfValue(cropZoom::maximumPercent), y };
    const juce::Point<float> end { slider->getPositionOfValue(cropZoom::minimumPercent), y };

    // Each step of the drag zooms around the centre of the start crop, so a return to 250 % gives the start crop.
    slider->mouseDown(mouseEvent(*slider, start, start));
    slider->mouseDrag(mouseEvent(*slider, end, start));
    CHECK(panel.candidate() == CropRect { 0, 0, 1040, 1600 });
    slider->mouseDrag(mouseEvent(*slider, start, start));
    CHECK(panel.candidate() == model.crop);

    slider->mouseDrag(mouseEvent(*slider, end, start));
    CHECK(panel.candidate().height == 1600);
    CHECK(panel.zoomSlider().keyPressed(key(juce::KeyPress::escapeKey)));
    slider->mouseUp(mouseEvent(*slider, end, start));
    CHECK(panel.candidate() == model.crop);
    CHECK(panel.zoomSlider().model().value == cropZoom::maximumPercent);
}

TEST_CASE("Apply Crop sends the candidate and both previews show the same crop")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CoverCropPanel panel;
    panel.setModel(fixture());
    panel.setSize(1024, 700);

    std::vector<CoverCropEvent> events;
    // The owner saves the crop to the draft and sends the new model.
    panel.setEventCallback([&](const CoverCropEvent& event)
    {
        events.push_back(event);
        auto next = panel.model();
        next.crop = event.crop;
        panel.setModel(next);
    });

    panel.cropEditor().keyPressed(key('=', juce::ModifierKeys::shiftModifier, '+'));
    panel.cropEditor().keyPressed(key(juce::KeyPress::rightKey));
    const auto candidate = panel.candidate();
    REQUIRE(candidate != fixture().crop);
    CHECK(panel.studioPlayerPreview().crop() == candidate);
    CHECK(panel.equator2Preview().crop() == candidate);

    panel.applyButton().onClick();
    REQUIRE(events.size() == 1);
    CHECK(events[0].action == CoverCropAction::Apply);
    CHECK(events[0].packId == "starter");
    CHECK(events[0].sourceRevision == "7");
    CHECK(events[0].crop == candidate);
    CHECK(panel.model().crop == candidate);

    // Each card shows the centre of the crop at the card shape, as the host does.
    const auto factor = static_cast<float>(sourceImage().getWidth()) / static_cast<float>(sourceWidth);
    for (auto* preview : { &panel.studioPlayerPreview(), &panel.equator2Preview() })
    {
        for (const auto width : { 1024, 600 })
        {
            // Both cards fit in the card column beside the image well at the normal and narrow widths.
            panel.setSize(width, 700);
            CHECK(panel.cardBounds().contains(preview->getBounds()));
            CHECK(preview->getX() > panel.cropEditor().getRight());
            CHECK(preview->getBottom() < panel.zoomSlider().getY());
        }
        CHECK_FALSE(panel.studioPlayerPreview().getBounds().intersects(panel.equator2Preview().getBounds()));
        const auto card = CropPreview::cardSize(preview->card()).toFloat();
        const auto area = preview->imageArea();
        CHECK(preview->getWidth() == static_cast<int>(card.x));
        CHECK(preview->getHeight() == static_cast<int>(card.y));
        CHECK(area.getWidth() == doctest::Approx(static_cast<float>(candidate.width) * factor));
        CHECK(area.getWidth() / area.getHeight() == doctest::Approx(card.x / card.y));
        CHECK(area.getHeight() < static_cast<float>(candidate.height) * factor);
        CHECK(area.getCentreY() == doctest::Approx((static_cast<float>(candidate.y) + static_cast<float>(candidate.height) / 2.0f) * factor));
    }
}

TEST_CASE("A host card preview shades the crop and puts the name over the lower part")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto grey = juce::Colour(0xff808080);
    juce::Image source(juce::Image::ARGB, 130, 200, true, juce::SoftwareImageType());
    source.clear(source.getBounds(), grey);

    CropPreview preview { "Equator2 preview", CoverCard::Equator2 };
    const auto size = CropPreview::cardSize(CoverCard::Equator2);
    preview.setSize(size.x, size.y);

    // A name that is too wide for the card goes up to a second line. The last line stays at the measured centre.
    preview.setPreview(source, 130, 200, largestCentredCrop(130, 200), "Chillwave Drifting", {});
    CHECK(preview.nameLines() == juce::StringArray { "Chillwave", "Drifting" });
    preview.setPreview(source, 130, 200, largestCentredCrop(130, 200), "Lemon", {});
    CHECK(preview.nameLines() == juce::StringArray { "Lemon" });

    juce::Image image(juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType());
    {
        juce::Graphics graphics(image);
        preview.paintEntireComponent(graphics, true);
    }

    // The gradient goes from about 7 % black at the top to about 70 % black at the bottom.
    const auto top = image.getPixelAt(size.x / 2, 1).getRed();
    const auto bottom = image.getPixelAt(size.x / 2, size.y - 2).getRed();
    CHECK(top == doctest::Approx(grey.getRed() * 0.93).epsilon(0.05));
    CHECK(bottom == doctest::Approx(grey.getRed() * 0.31).epsilon(0.15));

    // The white name is in the line at the name centre and nowhere near the top.
    auto brightest = [&image, &size](int fromY, int toY)
    {
        int value = 0;
        for (int y = fromY; y < toY; ++y)
            for (int x = 0; x < size.x; ++x)
                value = juce::jmax(value, static_cast<int>(image.getPixelAt(x, y).getRed()));
        return value;
    };
    const auto line = tokens::type::coverName.lineHeight / 2;
    CHECK(brightest(tokens::size::equator2NameCentre - line, tokens::size::equator2NameCentre + line) > 200);
    CHECK(brightest(0, size.y / 2) < grey.getRed() + 2);
}

TEST_CASE("Cancel, Close, and Escape keep the old crop and return the focus to the opener")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    juce::Component page;
    ActionButton opener { "Crop", ActionButton::Variant::Secondary };
    CoverCropPanel panel;
    std::vector<CoverCropEvent> events;

    page.addAndMakeVisible(opener);
    opener.setBounds(24, 24, 96, 32);
    // The app wiring: Crop opens the panel with the draft crop, and each event closes it.
    opener.onClick = [&]
    {
        panel.setModel(fixture());
        shell.showModal(&panel, &opener);
    };
    panel.setEventCallback([&](const CoverCropEvent& event)
    {
        events.push_back(event);
        shell.closeModal();
    });
    shell.setNavigationVisible(true);
    shell.setSelectedTab(EditorTab::Install);
    shell.setPage(&page, "INSTALL");
    shell.setBounds(0, 0, 1024, 700);
    shell.addToDesktop(0);
    shell.setVisible(true);
    REQUIRE(shell.getPeer() != nullptr);

    opener.onClick();
    REQUIRE(shell.modal() == &panel);
    // The first handle has the focus. Tab stays in the card in the documented order.
    CHECK(juce::Component::getCurrentlyFocusedComponent() == &panel.cropEditor().handle(CropCorner::TopLeft));
    const auto order = panel.createKeyboardFocusTraverser()->getAllComponents(&panel);
    REQUIRE(order.size() == 9);
    for (std::size_t index = 0; index < cropCorners.size(); ++index)
        CHECK(order[index] == &panel.cropEditor().handle(cropCorners[index]));
    CHECK(panel.zoomSlider().isParentOf(order[4]));
    CHECK(order[5] == &panel.resetButton());
    CHECK(order[6] == &panel.cancelButton());
    CHECK(order[7] == &panel.applyButton());
    CHECK(order[8] == &panel.closeButton());

    // The keys go from the focused handle to the editor. Escape goes to the panel.
    CHECK(shell.getPeer()->handleKeyPress(key(juce::KeyPress::rightKey)));
    CHECK(panel.candidate() != fixture().crop);
    CHECK(shell.getPeer()->handleKeyPress(key(juce::KeyPress::escapeKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].action == CoverCropAction::Cancel);
    CHECK(events[0].crop == fixture().crop);
    CHECK(panel.candidate() == fixture().crop);
    CHECK(shell.modal() == nullptr);
    CHECK(juce::Component::getCurrentlyFocusedComponent() == &opener);

    // Cancel and Close do the same.
    opener.onClick();
    REQUIRE(shell.modal() == &panel);
    panel.cropEditor().keyPressed(key(juce::KeyPress::downKey));
    panel.cancelButton().onClick();
    CHECK(events.back().action == CoverCropAction::Cancel);
    CHECK(events.back().crop == fixture().crop);
    CHECK(panel.candidate() == fixture().crop);
    CHECK(shell.modal() == nullptr);
    CHECK(juce::Component::getCurrentlyFocusedComponent() == &opener);

    opener.onClick();
    panel.cropEditor().keyPressed(key(juce::KeyPress::downKey));
    panel.closeButton().press();
    CHECK(events.back().action == CoverCropAction::Cancel);
    CHECK(panel.candidate() == fixture().crop);
    CHECK(shell.modal() == nullptr);
    CHECK(juce::Component::getCurrentlyFocusedComponent() == &opener);
    CHECK(events.size() == 3);

    shell.removeFromDesktop();
}
