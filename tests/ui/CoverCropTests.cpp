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
    model.crop = { 600, 200, 1000 };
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

juce::Point<int> corner(const CropSquare& crop, CropCorner which)
{
    const auto left = which == CropCorner::TopLeft || which == CropCorner::BottomLeft;
    const auto top = which == CropCorner::TopLeft || which == CropCorner::TopRight;
    return { left ? crop.x : crop.x + crop.size, top ? crop.y : crop.y + crop.size };
}

CropCorner opposite(CropCorner which)
{
    return cropCorners[(static_cast<std::size_t>(which) + 2) % cropCorners.size()];
}

void checkInside(const CropSquare& crop, int width = sourceWidth, int height = sourceHeight)
{
    CAPTURE(crop.x);
    CAPTURE(crop.y);
    CAPTURE(crop.size);
    CHECK(cropFitsSource(crop, width, height));
    CHECK(crop.size >= minimumCropSize(width, height));
}

juce::Colour meanColour(CropPreview& preview)
{
    juce::Image image(juce::Image::ARGB, preview.getWidth(), preview.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics graphics(image);
        preview.paintEntireComponent(graphics, true);
    }

    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    // The outer pixel is the hairline frame. The mean uses the image inside it.
    const auto area = image.getBounds().reduced(1);
    for (int y = area.getY(); y < area.getBottom(); ++y)
    {
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto pixel = image.getPixelAt(x, y);
            red += pixel.getRed();
            green += pixel.getGreen();
            blue += pixel.getBlue();
        }
    }

    const auto count = static_cast<double>(area.getWidth() * area.getHeight());
    return juce::Colour::fromRGB(static_cast<juce::uint8>(red / count), static_cast<juce::uint8>(green / count),
                                 static_cast<juce::uint8>(blue / count));
}
} // namespace

TEST_CASE("Crop rules keep a square inside sources of each shape")
{
    const std::vector<juce::Point<int>> sources { { 2400, 1600 }, { 1600, 2400 }, { 300, 300 }, { 7, 3 }, { 1, 1 } };

    for (const auto source : sources)
    {
        const auto width = source.x;
        const auto height = source.y;
        CAPTURE(width);
        CAPTURE(height);

        // Reset selects the largest centred square, so a rectangle keeps its aspect ratio.
        const auto reset = largestCentredCrop(width, height);
        checkInside(reset, width, height);
        CHECK(reset.size == juce::jmin(width, height));
        CHECK(reset.x == (width - reset.size) / 2);
        CHECK(reset.y == (height - reset.size) / 2);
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

        for (const auto crop : { CropSquare {}, CropSquare { -5, -5, 100000 }, CropSquare { width, height, 1 } })
            checkInside(limitCrop(crop, width, height), width, height);
    }

    CHECK(limitCrop({ 1, 2, 3 }, 0, 100) == CropSquare {});
}

TEST_CASE("Handles, drag, arrows, zoom, and Reset Crop keep the crop square inside the source")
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
        CHECK(panel.candidate().size > before.size);
        CHECK(corner(panel.candidate(), opposite(which)) == corner(before, opposite(which)));

        drag(editor, editor.handle(which).getBounds().getCentre().toFloat(), editor.squareBounds().getCentre());
        checkInside(panel.candidate());
    }

    // A drag inside the square moves it and stops at the source edge.
    panel.setModel(fixture());
    drag(editor, editor.squareBounds().getCentre(), editor.squareBounds().getCentre() + juce::Point<float>(5000.0f, 5000.0f));
    CHECK(panel.candidate() == CropSquare { sourceWidth - 1000, sourceHeight - 1000, 1000 });

    // Escape during a drag goes back to the start crop.
    panel.setModel(fixture());
    const auto centre = editor.squareBounds().getCentre();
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
    CHECK(panel.candidate().size == sourceHeight);
    checkInside(panel.candidate());

    // The Zoom slider changes the size around the centre.
    panel.setModel(fixture());
    CHECK(panel.zoomSlider().model().valueText == "160");
    CHECK(panel.zoomSlider().keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(cropZoomPercent(panel.candidate(), sourceWidth, sourceHeight) == 161);
    checkInside(panel.candidate());

    // Reset Crop selects the largest centred square.
    panel.resetButton().onClick();
    CHECK(panel.candidate() == CropSquare { 400, 0, 1600 });
    CHECK(panel.zoomSlider().model().value == cropZoom::minimumPercent);

    // The crop uses source pixels, so the crop keeps its value when the panel size changes.
    const auto kept = panel.candidate();
    panel.setSize(700, 900);
    CHECK(panel.candidate() == kept);
    CHECK(editor.squareBounds().getWidth() == doctest::Approx(editor.imageBounds().getHeight()));
}

TEST_CASE("The zoom keys change the size of a crop on a small source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto side : { 3, 4, 5, 20, 25 })
    {
        CAPTURE(side);
        CropEditor editor;
        editor.setCropCallback([&](const CropSquare& crop)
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

        // Each + makes the square smaller until it reaches the smallest size.
        while (editor.model().crop.size > minimumCropSize(side, side))
        {
            const auto before = editor.model().crop.size;
            CHECK(editor.keyPressed(key('=', juce::ModifierKeys::shiftModifier, '+')));
            REQUIRE(editor.model().crop.size < before);
            checkInside(editor.model().crop, side, side);
        }
        // The size is a whole pixel count, so the smallest square can give less than the maximum zoom.
        CHECK(cropZoomPercent(editor.model().crop, side, side) <= cropZoom::maximumPercent);

        // Each - makes the square larger until it fills the short side.
        while (editor.model().crop.size < side)
        {
            const auto before = editor.model().crop.size;
            CHECK(editor.keyPressed(key('-', {}, '-')));
            REQUIRE(editor.model().crop.size > before);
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
    model.crop = { 0, 0, 640 };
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
    CHECK(panel.candidate() == CropSquare { 0, 0, 1600 });
    slider->mouseDrag(mouseEvent(*slider, start, start));
    CHECK(panel.candidate() == model.crop);

    slider->mouseDrag(mouseEvent(*slider, end, start));
    CHECK(panel.candidate().size == 1600);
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
    CHECK(panel.packPreview().crop() == candidate);
    CHECK(panel.rowPreview().crop() == candidate);

    panel.applyButton().onClick();
    REQUIRE(events.size() == 1);
    CHECK(events[0].action == CoverCropAction::Apply);
    CHECK(events[0].packId == "starter");
    CHECK(events[0].sourceRevision == "7");
    CHECK(events[0].crop == candidate);

    CHECK(panel.model().crop == candidate);
    CHECK(panel.packPreview().crop() == candidate);
    CHECK(panel.rowPreview().crop() == candidate);
    CHECK(panel.packPreview().imageArea() == panel.rowPreview().imageArea());
    CHECK(panel.packPreview().getWidth() == tokens::size::coverArt);
    CHECK(panel.rowPreview().getWidth() < panel.packPreview().getWidth());

    // Both previews draw the same part of the image, so their mean colors agree.
    const auto large = meanColour(panel.packPreview());
    const auto small = meanColour(panel.rowPreview());
    CHECK(std::abs(large.getRed() - small.getRed()) <= 6);
    CHECK(std::abs(large.getGreen() - small.getGreen()) <= 6);
    CHECK(std::abs(large.getBlue() - small.getBlue()) <= 6);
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
