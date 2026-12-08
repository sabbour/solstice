#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "components/FileSelector.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/PathField.h"
#include "components/SearchField.h"
#include "components/TabButton.h"
#include "components/TagInput.h"
#include "components/TextField.h"

#include <array>
#include <memory>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::Component* firstFocusable(juce::Component& component)
{
    if (component.getWantsKeyboardFocus())
        return &component;

    for (auto* child : component.getChildren())
        if (auto* match = firstFocusable(*child))
            return match;

    return nullptr;
}

FieldEditor& editorOf(juce::Component& primitive)
{
    auto* editor = dynamic_cast<FieldEditor*>(firstFocusable(primitive));
    REQUIRE(editor != nullptr);
    return *editor;
}

// The editor is not on the desktop in a test, so the test calls the focus handler directly.
void type(FieldEditor& editor, const juce::String& text)
{
    if (!editor.isReadOnly())
        editor.focusGained(juce::Component::focusChangedByTabKey);

    for (const auto character : text)
        editor.keyPressed(juce::KeyPress(static_cast<int>(character), {}, character));
}

juce::KeyPress key(int code)
{
    return { code, {}, 0 };
}

juce::MouseEvent click(juce::Component& component)
{
    const auto centre = component.getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             centre,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             centre,
             now,
             1,
             false };
}

TextModel textModel(juce::String text)
{
    TextModel model;
    model.id = "preset.name";
    model.label = "Preset name";
    model.text = std::move(text);
    return model;
}

template <typename Event>
struct Recorder
{
    std::vector<Event> events;

    std::function<void(const Event&)> callback()
    {
        return [this](const Event& event) { events.push_back(event); };
    }
};

int desktopWindowCount()
{
    return juce::Desktop::getInstance().getNumComponents()
         + juce::ModalComponentManager::getInstance()->getNumModalComponents();
}
} // namespace

TEST_CASE("A text field commits on Return and focus loss and cancels with Escape")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TextField field;
    Recorder<TextEvent> recorder;
    field.setModel(textModel("Synth"));
    field.setEventCallback(recorder.callback());
    field.setSize(240, field.preferredHeight());
    auto& editor = editorOf(field);

    CHECK(editor.getTitle() == "Preset name");
    CHECK(field.getComponentID() == "preset.name");

    type(editor, " Pad");
    CHECK(editor.keyPressed(key(juce::KeyPress::returnKey)));

    type(editor, "X");
    CHECK(editor.keyPressed(key(juce::KeyPress::escapeKey)));
    CHECK(field.text() == "Synth Pad");

    type(editor, "s");
    editor.focusLost(juce::Component::focusChangedDirectly);
    // With no change, focus loss sends nothing and Return and Escape go to the parent.
    editor.focusLost(juce::Component::focusChangedDirectly);
    CHECK_FALSE(editor.keyPressed(key(juce::KeyPress::returnKey)));
    CHECK_FALSE(editor.keyPressed(key(juce::KeyPress::escapeKey)));

    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[0].gesture == TextGesture::Commit);
    CHECK(recorder.events[0].text == "Synth Pad");
    CHECK(recorder.events[0].id == "preset.name");
    CHECK(recorder.events[1].gesture == TextGesture::Cancel);
    CHECK(recorder.events[1].text == "Synth Pad");
    CHECK(recorder.events[2].gesture == TextGesture::Commit);
    CHECK(recorder.events[2].text == "Synth Pads");
}

TEST_CASE("A text field keeps typed text over a new model and refuses input when read-only")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TextField field;
    Recorder<TextEvent> recorder;
    field.setModel(textModel("Lead"));
    field.setEventCallback(recorder.callback());
    auto& editor = editorOf(field);

    type(editor, "s");
    field.setModel(textModel("Bass"));
    CHECK(field.text() == "Leads");

    auto readOnly = textModel("Bass");
    readOnly.readOnly = true;
    field.setModel(readOnly);
    CHECK(field.text() == "Bass");
    type(editor, "x");
    CHECK_FALSE(editor.keyPressed(key(juce::KeyPress::returnKey)));
    editor.focusLost(juce::Component::focusChangedDirectly);
    field.clear();

    CHECK(field.text() == "Bass");
    CHECK(recorder.events.empty());
}

TEST_CASE("A search field previews each edit and the clear button commits empty text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SearchField field;
    Recorder<TextEvent> recorder;
    field.setModel(textModel({}));
    field.setEventCallback(recorder.callback());
    auto& editor = editorOf(field);

    type(editor, "pa");
    editor.keyPressed(key(juce::KeyPress::backspaceKey));
    CHECK(editor.keyPressed(key(juce::KeyPress::escapeKey)));
    type(editor, "x");
    field.clear();

    REQUIRE(recorder.events.size() == 6);
    CHECK(recorder.events[0].gesture == TextGesture::Preview);
    CHECK(recorder.events[0].text == "p");
    CHECK(recorder.events[1].text == "pa");
    CHECK(recorder.events[2].text == "p");
    CHECK(recorder.events[3].gesture == TextGesture::Cancel);
    CHECK(recorder.events[3].text == "");
    CHECK(recorder.events[4].gesture == TextGesture::Preview);
    CHECK(recorder.events[4].text == "x");
    CHECK(recorder.events[5].gesture == TextGesture::Commit);
    CHECK(recorder.events[5].text == "");
}

TEST_CASE("An assistive tool click gives a text field keyboard focus and a new value replaces an open edit")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component window;
    TextField first;
    SearchField second;
    Recorder<TextEvent> recorder;
    first.setModel(textModel("Lead"));
    first.setEventCallback(recorder.callback());
    second.setModel(textModel({}));
    second.setEventCallback(recorder.callback());
    window.addAndMakeVisible(first);
    window.addAndMakeVisible(second);
    first.setBounds(0, 0, 240, first.preferredHeight());
    second.setBounds(0, first.getBottom(), 240, second.preferredHeight());
    window.setBounds(0, 0, 240, second.getBottom());
    solstice::test::DesktopTestWindow desktop(window);

    // UI Automation sends Invoke as Press and SetFocus as Focus.
    auto& firstEditor = editorOf(first);
    auto* firstHandler = firstEditor.getAccessibilityHandler();
    REQUIRE(firstHandler != nullptr);
    REQUIRE(firstHandler->getActions().invoke(juce::AccessibilityActionType::press));
    CHECK(firstEditor.hasKeyboardFocus(false));

    auto& secondEditor = editorOf(second);
    auto* secondHandler = secondEditor.getAccessibilityHandler();
    REQUIRE(secondHandler != nullptr);
    REQUIRE(secondHandler->getActions().invoke(juce::AccessibilityActionType::focus));
    CHECK(secondEditor.hasKeyboardFocus(false));

    // A search value sends the Preview of typed text and then the Commit of Return.
    secondHandler->getValueInterface()->setValueAsString("pad");
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == TextGesture::Preview);
    CHECK(recorder.events[0].text == "pad");
    CHECK(recorder.events[1].gesture == TextGesture::Commit);
    CHECK(recorder.events[1].text == "pad");

    // A value replaces typed text that is not committed. A single-line field gets a space for a line break.
    type(firstEditor, "s");
    firstHandler->getValueInterface()->setValueAsString("Bass\r\nLine");
    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[2].id == "preset.name");
    CHECK(recorder.events[2].gesture == TextGesture::Commit);
    CHECK(recorder.events[2].text == "Bass Line");
    CHECK_FALSE(first.isDirty());

}

TEST_CASE("A tag input adds tags on Return and comma and removes them with Backspace or the remove button")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TagInput input;
    Recorder<TagEvent> recorder;
    TagInputModel model;
    model.id = "pack.tags";
    model.label = "Tags";
    model.tags = { "lead", "ambient" };
    input.setModel(model);
    input.setEventCallback(recorder.callback());
    input.setSize(320, input.preferredHeight(320));
    auto& editor = editorOf(input);

    type(editor, " pad ");
    CHECK(editor.keyPressed(key(juce::KeyPress::returnKey)));
    type(editor, "keys,bass");
    CHECK(input.pendingText() == "bass");
    type(editor, ",lead,");
    editor.keyPressed(key(juce::KeyPress::backspaceKey));
    input.removeTag("lead");
    input.removeTag("unknown");

    auto* remove = dynamic_cast<IconButton*>(input.findChildWithID("pack.tags.remove.ambient"));
    if (remove == nullptr)
        for (auto* chip : input.getChildren())
            if (auto* match = dynamic_cast<IconButton*>(chip->findChildWithID("pack.tags.remove.ambient")))
                remove = match;
    REQUIRE(remove != nullptr);
    CHECK(remove->getTitle() == "Remove ambient");
    remove->keyPressed(key(juce::KeyPress::spaceKey));

    REQUIRE(recorder.events.size() == 6);
    CHECK(recorder.events[0].gesture == TagGesture::Add);
    CHECK(recorder.events[0].tag == "pad");
    CHECK(recorder.events[1].tag == "keys");
    CHECK(recorder.events[2].tag == "bass");
    CHECK(recorder.events[3].gesture == TagGesture::Remove);
    CHECK(recorder.events[3].tag == "ambient");
    CHECK(recorder.events[4].gesture == TagGesture::Remove);
    CHECK(recorder.events[4].tag == "lead");
    CHECK(recorder.events[5].tag == "ambient");
    CHECK(editor.getText().isEmpty());
}

TEST_CASE("A list row selects on click and Return and toggles its checkbox with Space")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ListRow row;
    Recorder<ItemEvent> recorder;
    ListRowModel model;
    model.id = "pack.deep";
    model.title = "Deep Horizons";
    model.detail = "Version 1.1.0";
    model.statusText = "Installed";
    model.checkable = true;
    row.setModel(model);
    row.setEventCallback(recorder.callback());
    row.setSize(320, row.preferredHeight());

    row.mouseUp(click(row));
    CHECK(row.keyPressed(key(juce::KeyPress::returnKey)));
    CHECK(row.keyPressed(key(juce::KeyPress::spaceKey)));
    model.checked = true;
    row.setModel(model);
    CHECK(row.keyPressed(key(juce::KeyPress::spaceKey)));

    auto* check = dynamic_cast<juce::Button*>(row.getChildComponent(0));
    REQUIRE(check != nullptr);
    check->onClick();

    REQUIRE(recorder.events.size() == 5);
    CHECK(recorder.events[0].gesture == ItemGesture::Select);
    CHECK(recorder.events[0].id == "pack.deep");
    CHECK(recorder.events[1].gesture == ItemGesture::Select);
    CHECK(recorder.events[2].gesture == ItemGesture::Check);
    CHECK(recorder.events[2].checked);
    CHECK(recorder.events[3].gesture == ItemGesture::Check);
    CHECK_FALSE(recorder.events[3].checked);
    CHECK_FALSE(recorder.events[4].checked);
    CHECK(row.getTitle() == "Deep Horizons");

    model.enabled = false;
    row.setModel(model);
    row.keyPressed(key(juce::KeyPress::returnKey));
    row.keyPressed(key(juce::KeyPress::spaceKey));
    model.enabled = true;
    model.busy = true;
    row.setModel(model);
    row.mouseUp(click(row));
    CHECK(recorder.events.size() == 5);
}

TEST_CASE("Arrow keys move the selection through a tab group and skip disabled tabs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component group;
    std::array<TabButton, 4> tabs;
    Recorder<ItemEvent> recorder;
    const juce::StringArray labels { "General", "Modulation", "Effects", "Global" };

    for (int index = 0; index < 4; ++index)
    {
        TabModel model;
        model.id = labels[index].toLowerCase();
        model.label = labels[index];
        model.selected = index == 0;
        model.enabled = index != 2;
        tabs[static_cast<std::size_t>(index)].setModel(model);
        tabs[static_cast<std::size_t>(index)].setEventCallback(recorder.callback());
        group.addAndMakeVisible(tabs[static_cast<std::size_t>(index)]);
    }

    CHECK(tabs[0].keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(tabs[1].keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(tabs[3].keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(tabs[0].keyPressed(key(juce::KeyPress::leftKey)));
    CHECK(tabs[1].keyPressed(key(juce::KeyPress::endKey)));
    CHECK(tabs[3].keyPressed(key(juce::KeyPress::homeKey)));
    CHECK(tabs[1].keyPressed(key(juce::KeyPress::spaceKey)));
    CHECK_FALSE(tabs[1].keyPressed(key(juce::KeyPress::upKey)));

    std::vector<juce::String> selected;
    for (const auto& event : recorder.events)
    {
        CHECK(event.gesture == ItemGesture::Select);
        selected.push_back(event.id);
    }

    CHECK(selected == std::vector<juce::String> { "modulation", "global", "general", "global", "global", "general", "modulation" });
}

TEST_CASE("File selector and path field send BrowseRequested and open no dialog")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto windowsBefore = desktopWindowCount();
    Recorder<BrowseRequested> recorder;

    FileSelector selector;
    auto model = textModel("C:\\Packs");
    model.id = "install.folder";
    selector.setModel(model);
    selector.setBrowseCallback(recorder.callback());
    selector.setSize(240, selector.preferredHeight());
    auto* well = firstFocusable(selector);
    REQUIRE(well != nullptr);
    well->mouseUp(click(*well));
    CHECK(well->keyPressed(key(juce::KeyPress::returnKey)));
    CHECK(well->keyPressed(key(juce::KeyPress::spaceKey)));

    PathField path;
    model.id = "package.output";
    path.setModel(model);
    path.setBrowseCallback(recorder.callback());
    path.setSize(320, path.preferredHeight());
    type(editorOf(path), "\\Out");
    auto* browse = dynamic_cast<juce::Button*>(path.findChildWithID("package.output.browse"));
    REQUIRE(browse != nullptr);
    browse->onClick();

    model.readOnly = true;
    selector.setModel(model);
    path.setModel(model);
    selector.requestBrowse();
    path.requestBrowse();

    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[0].id == "install.folder");
    CHECK(recorder.events[0].path == "C:\\Packs");
    CHECK(recorder.events[3].id == "package.output");
    CHECK(recorder.events[3].path == "C:\\Packs\\Out");
    CHECK(desktopWindowCount() == windowsBefore);
}

TEST_CASE("Icon buttons load every icon and press with Return and Space")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto icon : allIcons())
    {
        CAPTURE(static_cast<int>(icon));
        CHECK(iconDrawable(icon) != nullptr);
    }

    IconButton button;
    Recorder<ItemEvent> recorder;
    IconButtonModel model;
    model.id = "pack.duplicate";
    model.label = "Duplicate pack";
    model.icon = Icon::Duplicate;
    button.setModel(model);
    button.setEventCallback(recorder.callback());

    CHECK(button.getTitle() == "Duplicate pack");
    CHECK(button.keyPressed(key(juce::KeyPress::returnKey)));
    CHECK(button.keyPressed(key(juce::KeyPress::spaceKey)));
    model.busy = true;
    button.setModel(model);
    button.press();

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ItemGesture::Press);
    CHECK(recorder.events[0].id == "pack.duplicate");
}
