#include "shell/AppShell.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace solstice::ui
{
namespace
{
// The Tab order: the left top bar group, the preset banner, the page, the workspace, then the center and the right
// groups.
constexpr int leftGroupFocusOrder { 1 };
constexpr int bannerFocusOrder { 2 };
constexpr int pageFocusOrder { 3 };
constexpr int workspaceFocusOrder { 4 };
constexpr int centerGroupFocusOrder { 5 };
constexpr int rightGroupFocusOrder { 6 };

// A canvas that overflows the client by this much or less at the minimum scale uses the fit scale. Rounding of the
// window size then does not add a scroll bar.
constexpr int overflowTolerance { 1 };

const juce::String unsavedMarker { " *" };
const juce::String wordmarkText { "SOLSTICE" };
const juce::String masterLabel { "MASTER" };

const juce::String emptyUndoText { "The history has no edit to undo." };
const juce::String emptyRedoText { "The history has no edit to redo." };
const juce::String emptyUndoAction { "Change a control to add an edit to the history." };
const juce::String emptyRedoAction { "Undo an edit to add it to the redo history." };
const juce::String masterReason { "The audio engine is not ready, so the app has no output level." };
const juce::String masterAction { "Wait for the engine to be ready." };
const juce::String hostErrorReason { "The audio engine did not load." };
const juce::String hostErrorAction { "Click Select VST3." };
const juce::String hostLoadingReason { "The audio engine is loading. MASTER and the audio settings wait for it to be ready." };
const juce::String engineMasterReason { "The audio engine is not ready, so the plug-in has no output level." };
const juce::String engineMasterAction { "Wait for the engine to be ready." };
const juce::String engineErrorReason { "The Solstice engine did not start." };
const juce::String engineErrorAction { "Click Retry." };
const juce::String engineLoadingReason { "The audio engine is loading. MASTER waits for Engine Ready." };

// The preset name keeps this width in one row. A narrower top bar moves the name and the file buttons to a second row.
constexpr int presetNameMinWidth { tokens::size::controlColumn };

// Mirrors ActionButton::preferredWidth and TabButton::preferredWidth for a density that the buttons do not show yet.
int buttonWidth(const juce::String& label, bool compact, int padding)
{
    const auto& role = compact ? tokens::type::compactButton : tokens::type::button;
    return static_cast<int>(std::ceil(textWidth(label, role))) + padding * 2;
}

// The flow tabs and buttons use md padding at the normal width, so the full bar fits beside the wordmark at 1024 px.
// The compact flow bar uses sm for the buttons. The fixed bar uses sm for both, so the left group fits in its
// measured width.
constexpr int flowTabPadding { tokens::space::md };
constexpr int fixedPadding { tokens::space::sm };

int buttonPadding(bool compact)
{
    return compact ? tokens::space::sm : tokens::space::md;
}

// The gap between the preset group and the menu in the flow bar. INSTALL left the tabs, so the gap gives its width
// back and the bar keeps one row at 1024 px.
constexpr int groupGap { tokens::space::sm };

int wordmarkTextWidth()
{
    // One extra px keeps the last letter clear of the ellipsis test of juce::Graphics::drawText.
    return static_cast<int>(std::ceil(textWidth(wordmarkText, tokens::type::wordmark))) + 1;
}

// The flow wordmark and the space after it.
int wordmarkSpan(bool compact)
{
    return wordmarkTextWidth() + (compact ? tokens::space::lg : tokens::space::xl);
}

// The mark stands on the text baseline at the icon height, as in the lockup of assets/solstice-wordmark.svg.
constexpr float markHeight { static_cast<float>(tokens::size::icon) };

int markSpan()
{
    return static_cast<int>(std::ceil(solsticeMarkWidth(markHeight))) + tokens::space::sm;
}

juce::Rectangle<int> rectangle(const tokens::canvas::Bounds& bounds)
{
    return { bounds.x, bounds.y, bounds.width, bounds.height };
}

// Moves the view the smallest distance that shows the control and a gutter around it.
// A control larger than the view aligns with the top or left edge.
void scrollIntoView(juce::Viewport& viewport, juce::Component& control)
{
    auto* viewed = viewport.getViewedComponent();
    if (viewed == nullptr || !viewed->isParentOf(&control))
        return;

    const auto area = viewed->getLocalArea(&control, control.getLocalBounds()).expanded(tokens::space::gutter);
    const auto view = viewport.getViewArea();
    const auto axis = [](int start, int end, int viewStart, int viewSize)
    {
        if (start < viewStart || end - start > viewSize)
            return start;
        return end > viewStart + viewSize ? end - viewSize : viewStart;
    };

    viewport.setViewPosition(axis(area.getX(), area.getRight(), view.getX(), view.getWidth()),
                             axis(area.getY(), area.getBottom(), view.getY(), view.getHeight()));
}

IconButtonModel iconModel(juce::String id, juce::String label, Icon icon)
{
    IconButtonModel model;
    model.id = std::move(id);
    model.label = std::move(label);
    model.icon = icon;
    model.compact = true;
    return model;
}

// One control of a region and its bounds in canvas coordinates.
using Placement = std::pair<juce::Component*, juce::Rectangle<int>>;

// Gives a region the union of the control bounds in its group, and each control its bounds in the region.
void place(juce::Component& region, const std::vector<Placement>& items)
{
    juce::Rectangle<int> area;
    for (const auto& [control, bounds] : items)
        area = area.isEmpty() ? bounds : area.getUnion(bounds);

    const auto* group = region.getParentComponent();
    const auto origin = group != nullptr ? group->getPosition() : juce::Point<int>();
    region.setBounds(area - origin);
    for (const auto& [control, bounds] : items)
        control->setBounds(bounds - area.getPosition());
}
} // namespace

juce::String editorTabName(EditorTab tab)
{
    switch (tab)
    {
        case EditorTab::Synth:
            return "SYNTH";
        case EditorTab::Routing:
            return "ROUTING";
        case EditorTab::Effects:
            return "EFFECTS";
        case EditorTab::Seaboard:
            return "SEABOARD";
        case EditorTab::Install:
            return "INSTALL";
    }

    return {};
}

juce::String editorTabId(EditorTab tab)
{
    return "tab." + editorTabName(tab).toLowerCase();
}

StatusTone hostStatusTone(HostState state) noexcept
{
    switch (state)
    {
        case HostState::Ready:
            return StatusTone::Success;
        case HostState::Error:
            return StatusTone::Error;
        case HostState::Loading:
            break;
    }

    return StatusTone::Caption;
}

// The canvas draws the top bar under its children and the focus ring over them, so both scale with the canvas.
class AppShell::Canvas final : public juce::Component
{
public:
    explicit Canvas(AppShell& shell) : shell_(shell)
    {
        setTitle("Canvas");
        setOpaque(true);
    }

    void paint(juce::Graphics& graphics) override { shell_.paintCanvas(graphics); }
    void paintOverChildren(juce::Graphics& graphics) override { shell_.paintFocusRing(graphics); }

private:
    AppShell& shell_;
};

// One container of the layout contract, for example "File actions". It takes no clicks itself.
struct AppShell::Region final : public juce::Component
{
    explicit Region(const juce::String& name)
    {
        setTitle(name);
        setInterceptsMouseClicks(false, true);
    }
};

// The wordmark opens About Solstice. The fixed bar draws the Solstice mark before the letters.
class AppShell::Wordmark final : public juce::Button, public SettableHelpTarget
{
public:
    Wordmark() : juce::Button(wordmarkText)
    {
        setTitle(wordmarkText);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void setMark(bool mark)
    {
        mark_ = mark;
        repaint();
    }

    int preferredWidth() const
    {
        return (mark_ ? markSpan() : 0) + wordmarkTextWidth();
    }

    void paintButton(juce::Graphics& graphics, bool, bool) override
    {
        auto area = getLocalBounds();
        if (mark_)
        {
            // The horizon of the mark sits on the baseline of the letters.
            const auto letters = font(tokens::type::wordmark);
            const auto baseline = static_cast<float>(area.getY())
                                + (static_cast<float>(area.getHeight()) - letters.getHeight()) * 0.5f + letters.getAscent();
            const auto width = solsticeMarkWidth(markHeight);
            drawSolsticeMark(graphics, { 0.0f, baseline - markHeight, width, markHeight }, colour(tokens::colour::chrome));
            area.removeFromLeft(markSpan());
        }

        drawText(graphics, wordmarkText, area, tokens::type::wordmark);
    }

private:
    bool mark_ { false };
};

// The name keeps the unsaved marker visible: a long name gets an ellipsis, and the marker follows it. In the fixed
// bar the name is a field with the preset type icon. A click opens the preset browser.
class AppShell::PresetName final : public juce::Button, public SettableHelpTarget
{
public:
    PresetName() : juce::Button("Preset name")
    {
        setTitle("Preset name");
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void setDocument(const juce::String& name, bool unsaved)
    {
        name_ = name;
        unsaved_ = unsaved;
        setDescription(text());
        repaint();
    }

    void setFramed(bool framed)
    {
        framed_ = framed;
        repaint();
    }

    juce::String text() const
    {
        return unsaved_ ? name_ + unsavedMarker : name_;
    }

    void paintButton(juce::Graphics& graphics, bool isMouseOver, bool) override
    {
        auto area = getLocalBounds();
        if (framed_)
        {
            const auto frame = area.toFloat().reduced(tokens::size::hairline * 0.5f);
            graphics.setColour(colour(isMouseOver ? tokens::colour::raisedControl : tokens::colour::controlWell));
            graphics.fillRoundedRectangle(frame, tokens::size::controlRadius);
            graphics.setColour(colour(isMouseOver ? tokens::colour::caption : tokens::colour::hairline));
            graphics.drawRoundedRectangle(frame, tokens::size::controlRadius, tokens::size::hairline);

            area.reduce(tokens::space::sm, 0);
            const auto size = iconSize(false);
            drawIcon(graphics, Icon::Keys, area.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(),
                     colour(tokens::colour::primaryInk));
            area.removeFromLeft(tokens::space::sm);
        }

        const auto& role = tokens::type::itemTitle;
        const auto marker = unsaved_ ? static_cast<int>(std::ceil(textWidth(unsavedMarker, role))) : 0;
        const auto name = juce::jmin(area.getWidth() - marker, static_cast<int>(std::ceil(textWidth(name_, role))));
        drawText(graphics, name_, area.removeFromLeft(name), role);
        if (unsaved_)
            drawText(graphics, unsavedMarker, area.removeFromLeft(marker), role);
    }

private:
    juce::String name_;
    bool unsaved_ { false };
    bool framed_ { false };
};

// MASTER is a small knob with its label at the right. The value replaces the label during hover, drag, and focus,
// as on every knob.
class AppShell::MasterKnob final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    MasterKnob()
    {
        slider_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        slider_.setMouseDragSensitivity(tokens::size::knobDragTravel);
        slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider_.setScrollWheelEnabled(false);
        slider_.getProperties().set(property::focusRound, true);
        addAndMakeVisible(slider_);
        setModel({});
    }

    void setModel(ControlModel model)
    {
        model.id = "master";
        model.label = masterLabel;
        model.compact = true;
        control_.setModel(std::move(model));
        binding_.sync();
        applyModel(*this, slider_, control_, control_.valueText(binding_.shownValue(), 1));
        repaint();
    }

    const ControlModel& model() const noexcept { return control_.model(); }

    juce::String valueText() const { return control_.valueText(model().value, 1); }

    std::optional<HelpModel> helpModel() const override { return control_.help(valueText()); }

    void setEventCallback(ControlEventCallback callback)
    {
        control_.setEventCallback(std::move(callback));
    }

    static int preferredWidth()
    {
        return tokens::editor::compactControlHeight + tokens::space::xs
             + static_cast<int>(std::ceil(textWidth(masterLabel, tokens::type::caption))) + tokens::space::sm;
    }

    bool showsValue() const
    {
        return control_.gestureActive() || slider_.hasKeyboardFocus(false) || primitiveState(*this, slider_).hover;
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto palette = controlPalette(primitiveState(*this, slider_));
        const auto line = getLocalBounds().withTrimmedLeft(tokens::editor::compactControlHeight + tokens::space::xs);
        if (showsValue())
            drawValueText(graphics, control_.valueText(binding_.shownValue(), 1), model().unit, line, palette.ink,
                          juce::Justification::centredLeft);
        else
            drawControlLabel(graphics, model(), line, tokens::type::caption, palette.labelInk, juce::Justification::centredLeft);
    }

    void resized() override
    {
        const auto size = tokens::editor::compactControlHeight;
        slider_.setBounds(getLocalBounds().removeFromLeft(size).withSizeKeepingCentre(size, size));
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDoubleClick(const juce::MouseEvent&) override { binding_.reset(); }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        // The slider sends one wheel event to this component twice. The knob uses only the parent call.
        if (event.eventComponent != this)
            return;

        const auto amount = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
        if (!control_.acceptsInput() || amount == 0.0f || control_.gestureActive())
            return;

        const auto direction = (wheel.isReversed ? -amount : amount) > 0.0f ? 1.0 : -1.0;
        control_.step(direction * (event.mods.isShiftDown() ? fineStep(model()) : coarseStep(model())));
        binding_.sync();
    }

    bool keyPressed(const juce::KeyPress& key) override { return binding_.handleKey(key); }
    void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        // The inner slider holds the accessible value. An unavailable knob takes the focus and gives its help.
        return makePrimitiveAccessibility(*this, control_, [this] { return valueText(); });
    }

private:
    ValueControl control_;
    juce::Slider slider_;
    SliderBinding binding_ { slider_, control_, *this };
};

// Roving Tab stop: only the selected tab is in the Tab order. Left and Right in TabButton move between the tabs.
class AppShell::Traverser final : public juce::ComponentTraverser
{
public:
    explicit Traverser(AppShell& shell) : shell_(shell) {}

    juce::Component* getDefaultComponent(juce::Component* parent) override
    {
        const auto all = getAllComponents(parent);
        return all.empty() ? nullptr : all.front();
    }

    juce::Component* getNextComponent(juce::Component* current) override { return step(current, 1); }
    juce::Component* getPreviousComponent(juce::Component* current) override { return step(current, -1); }

    std::vector<juce::Component*> getAllComponents(juce::Component* parent) override
    {
        auto all = juce::KeyboardFocusTraverser().getAllComponents(parent);
        // HelpView is not a Tab stop. Only F1 moves the focus into it.
        all.erase(std::remove_if(all.begin(), all.end(),
                                 [this](const juce::Component* component)
                                 { return shell_.isUnselectedTab(component) || component == &shell_.helpView_; }),
                  all.end());
        return all;
    }

private:
    juce::Component* step(juce::Component* current, int direction)
    {
        const auto all = getAllComponents(&shell_);
        if (all.empty())
            return nullptr;

        // A click does not focus a tab. A focused tab that is not selected then moves from the place of the selected tab.
        if (shell_.isUnselectedTab(current))
            current = &shell_.tabButton(shell_.rovingTab());

        const auto found = std::find(all.begin(), all.end(), current);
        if (found == all.end())
            return all.front();

        const auto count = static_cast<int>(all.size());
        const auto index = static_cast<int>(found - all.begin());
        return all[static_cast<std::size_t>(((index + direction) % count + count) % count)];
    }

    AppShell& shell_;
};

// Follows the pointer on the canvas and its children for the help topic and the tooltip. It changes no control state.
class AppShell::HelpPointer final : public juce::MouseListener
{
public:
    explicit HelpPointer(AppShell& shell) : shell_(shell) {}

    void mouseEnter(const juce::MouseEvent& event) override { hover(event.eventComponent); }
    void mouseMove(const juce::MouseEvent& event) override { hover(event.eventComponent); }

    void mouseExit(const juce::MouseEvent& event) override
    {
        // The enter event of the next component follows. If no enter follows, the pointer left the canvas.
        if (shell_.hover_ == event.eventComponent)
            hover(nullptr);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        // JUCE moves the focus before it calls the listeners, so a focus change now comes from this press.
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (focused != shell_.lastFocus_.getComponent())
            shell_.ignoredFocus_ = focused;
        shell_.hideTooltip();
        shell_.keyboard_ = nullptr;
        shell_.dragTarget_ = event.eventComponent;
        shell_.updateHelp();
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        shell_.dragTarget_ = nullptr;
        auto& canvas = *shell_.canvas_;
        const auto position = event.getEventRelativeTo(&canvas).getPosition();
        shell_.hover_ = canvas.getLocalBounds().contains(position) ? canvas.getComponentAt(position) : nullptr;
        // A release starts a new delay, also on the same target.
        shell_.hideTooltip();
        shell_.updateHelp();
    }

private:
    void hover(juce::Component* component) { shell_.setPointerTarget(component); }

    AppShell& shell_;
};

// The "Preset banner" region under the top bar. It draws the panel strip and its bottom hairline. It takes no clicks
// itself.
class AppShell::PresetBanner final : public juce::Component
{
public:
    PresetBanner()
    {
        setTitle("Preset banner");
        setInterceptsMouseClicks(false, true);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds();
        graphics.setColour(colour(tokens::colour::panel));
        graphics.fillRect(area);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(area.withTop(area.getBottom() - static_cast<int>(tokens::size::hairline)));
    }
};

// The tone dot, the source and version, and the reason of the preset banner. Assistive tools read the name and then
// the text in the description.
class AppShell::BannerStatus final : public juce::Component
{
public:
    BannerStatus()
    {
        setTitle("Preset source and version");
        setInterceptsMouseClicks(false, false);
    }

    void setText(const juce::String& source, const juce::String& reason, StatusTone tone)
    {
        if (source == source_ && reason == reason_ && tone == tone_)
            return;
        source_ = source;
        reason_ = reason;
        tone_ = tone;
        setDescription(reason.isEmpty() ? source : source + ". " + reason);
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        drawStatusDot(graphics,
                      { static_cast<float>(area.getX()) + tokens::size::statusDot * 0.5f,
                        static_cast<float>(area.getCentreY()) },
                      tone_);
        area.removeFromLeft(StatusBadge::textOffset());
        const auto sourceWidth = static_cast<int>(std::ceil(textWidth(source_, tokens::type::controlValue)));
        drawText(graphics, source_, area.removeFromLeft(juce::jmin(area.getWidth(), sourceWidth)), tokens::type::controlValue);
        area.removeFromLeft(tokens::space::xl);
        drawText(graphics, reason_, area, tokens::type::pageSubtitle);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::String source_;
    juce::String reason_;
    StatusTone tone_ { StatusTone::Information };
};

AppShell::AppShell()
    : canvas_(std::make_unique<Canvas>(*this)),
      wordmark_(std::make_unique<Wordmark>()),
      presetName_(std::make_unique<PresetName>()),
      master_(std::make_unique<MasterKnob>()),
      banner_(std::make_unique<PresetBanner>()),
      bannerStatus_(std::make_unique<BannerStatus>())
{
    setLookAndFeel(&lookAndFeel_);
    // Menus of the controls in the shell open as children of the canvas, so they scale with it.
    lookAndFeel_.setMenuParent(canvas_.get());
    setTitle("Solstice");
    setOpaque(true);
    // The shell is the focus container, so its traverser sets the Tab order of the top bar and the page.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

    holder_.addAndMakeVisible(*canvas_);
    viewport_.setViewedComponent(&holder_, false);
    viewport_.setScrollBarsShown(true, true);
    // The viewport is not a Tab stop. The focus listener scrolls it to the focused control.
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport_);

    const std::array<std::pair<const char*, int>, 3> groups { { { "Top bar left", leftGroupFocusOrder },
                                                                { "Top bar center", centerGroupFocusOrder },
                                                                { "Top bar right", rightGroupFocusOrder } } };
    for (std::size_t index = 0; index < groups_.size(); ++index)
    {
        auto& group = groups_[index];
        group.setTitle(groups[index].first);
        group.setExplicitFocusOrder(groups[index].second);
        group.setInterceptsMouseClicks(false, true);
        canvas_->addAndMakeVisible(group);
    }

    // Each region holds its controls in reading order. The explicit order keeps Tab in that order. The layout reads
    // regions_ by index in this creation order: Wordmark, Global, Preset navigation, File actions, History, Monitor,
    // App menu, Install and host, Host recovery, PRISM. The tab group is the region tabs_.
    const auto addRegion = [this](TopBarSide side, juce::Component& region, std::initializer_list<juce::Component*> controls)
    {
        auto& group = topBarGroup(side);
        region.setExplicitFocusOrder(group.getNumChildComponents() + 1);
        group.addAndMakeVisible(region);
        auto order = 1;
        for (auto* control : controls)
        {
            control->setExplicitFocusOrder(order++);
            region.addChildComponent(*control);
        }
    };
    const auto ownedRegion = [this](const char* name) -> Region&
    {
        regions_.push_back(std::make_unique<Region>(name));
        return *regions_.back();
    };

    wordmark_->onClick = [this] { sendCommand(TopBarCommand::About); };
    attachHelp(*wordmark_, catalogHelp("wordmark"));
    addRegion(TopBarSide::Left, ownedRegion("Wordmark"), { wordmark_.get() });
    wordmark_->setVisible(true);

    tabs_.setTitle("Editor tabs");
    tabs_.setInterceptsMouseClicks(false, true);
    for (const auto tab : editorTabs)
    {
        tabButton(tab).setEventCallback([this, tab](const ItemEvent&) { selectPage(tab); });
        attachHelp(tabButton(tab), catalogHelp(editorTabId(tab).toStdString()));
    }
    addRegion(TopBarSide::Left, tabs_, { &tabButton(EditorTab::Synth), &tabButton(EditorTab::Routing), &tabButton(EditorTab::Effects) });
    for (const auto tab : editorTabs)
        tabButton(tab).setVisible(true);

    attachHelp(global_, catalogHelp("global"));
    global_.onClick = [this]
    {
        if (globalCallback_)
            globalCallback_();
    };
    addRegion(TopBarSide::Left, ownedRegion("Global"), { &global_ });

    // The SEABOARD region starts the center group. It is created after the other owned regions, so it has its own member.
    seaboard_.setEventCallback([this](const ItemEvent&) { selectPage(EditorTab::Seaboard); });
    attachHelp(seaboard_, catalogHelp(editorTabId(EditorTab::Seaboard).toStdString()));
    seaboardRegion_ = std::make_unique<Region>("Seaboard");
    addRegion(TopBarSide::Center, *seaboardRegion_, { &seaboard_ });

    previous_.setModel(iconModel("preset.previous", "Previous preset", Icon::ChevronLeft));
    previous_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::PreviousPreset); });
    next_.setModel(iconModel("preset.next", "Next preset", Icon::Chevron));
    next_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::NextPreset); });
    presetName_->onClick = [this] { sendCommand(TopBarCommand::Browse); };
    addRegion(TopBarSide::Center, ownedRegion("Preset navigation"), { &previous_, &next_, presetName_.get() });

    const std::array<std::tuple<ActionButton*, DocumentCommand, const char*>, 3> fileButtons {
        std::tuple { &save_, DocumentCommand::Save, "file.save" },
        std::tuple { &saveAs_, DocumentCommand::SaveAs, "file.save-as" },
        std::tuple { &new_, DocumentCommand::New, "file.new" },
    };
    for (const auto& [button, command, help] : fileButtons)
    {
        attachHelp(*button, catalogHelp(help));
        button->onClick = [this, command = command] { sendDocument(command); };
    }
    addRegion(TopBarSide::Center, ownedRegion("File actions"), { &save_, &saveAs_, &new_ });

    undo_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::Undo); });
    redo_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::Redo); });
    addRegion(TopBarSide::Right, ownedRegion("History"), { &undo_, &redo_ });

    // The analyzer toggle reports the toggle role, so assistive tools read its state.
    analyzer_.setToggleable(true);
    analyzer_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::Analyzer); });
    midiReset_.setModel(iconModel("midi.reset", "MIDI reset", Icon::MidiReset));
    attachHelp(midiReset_, catalogHelp("midi.reset"));
    midiReset_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::MidiReset); });
    addRegion(TopBarSide::Right, ownedRegion("Monitor"), { &analyzer_, master_.get(), &midiReset_ });

    menu_.setModel(iconModel("menu", "Menu", Icon::Menu));
    menu_.setEventCallback([this](const ItemEvent&) { sendCommand(TopBarCommand::Menu); });
    attachHelp(menu_, catalogHelp("menu"));
    addRegion(TopBarSide::Right, ownedRegion("App menu"), { &menu_ });

    attachHelp(install_, catalogHelp("tab.install"));
    install_.onClick = [this] { selectPage(EditorTab::Install); };
    addRegion(TopBarSide::Right, ownedRegion("Install and host"), { &install_, &hostBadge_ });

    attachHelp(selectPlugin_, catalogHelp("host.select"));
    selectPlugin_.onClick = [this]
    {
        if (selectPluginCallback_)
            selectPluginCallback_();
    };
    addRegion(TopBarSide::Right, ownedRegion("Host recovery"), { &selectPlugin_ });

    attachHelp(prism_, catalogHelp("prism"));
    prism_.onClick = [this]
    {
        if (prismCallback_)
            prismCallback_();
    };
    addRegion(TopBarSide::Right, ownedRegion("PRISM"), { &prism_, &prismJobs_ });

    // The preset banner is one region under the top bar: the status, then the banner Save As.
    banner_->setExplicitFocusOrder(bannerFocusOrder);
    banner_->addAndMakeVisible(*bannerStatus_);
    bannerSaveAs_.onClick = [this] { sendDocument(DocumentCommand::SaveAs); };
    bannerSaveAs_.setExplicitFocusOrder(1);
    banner_->addChildComponent(bannerSaveAs_);
    canvas_->addChildComponent(*banner_);

    // Navigation starts hidden. Only the wordmark shows.
    tabs_.setVisible(false);
    for (const auto side : { TopBarSide::Center, TopBarSide::Right })
        topBarGroup(side).setVisible(false);

    updateTabs();
    updateHostStatus();
    updateDocument();
    updateTopBar();

    // HelpView and the tooltip stay above the page, the workspace, and the modal.
    helpView_.setReturnCallback([this] { leaveHelp(); });
    canvas_->addChildComponent(helpView_);
    canvas_->addChildComponent(tooltip_);
    helpPointer_ = std::make_unique<HelpPointer>(*this);
    canvas_->addMouseListener(helpPointer_.get(), true);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

AppShell::~AppShell()
{
    stopTimer();
    canvas_->removeMouseListener(helpPointer_.get());
    juce::Desktop::getInstance().removeFocusChangeListener(this);

    for (auto* owned : { modal_.getComponent(), page_.getComponent(), workspace_.getComponent(), sidePanel_.getComponent(),
                         jobTray_.getComponent() })
        if (owned != nullptr)
            canvas_->removeChildComponent(owned);

    lookAndFeel_.setMenuParent(nullptr);
    setLookAndFeel(nullptr);
}

void AppShell::setPage(juce::Component* page, juce::String pageName, juce::Component* workspace)
{
    const auto leaves = [](juce::Component* current, juce::Component* next)
    {
        return current != nullptr && current != next && current->hasKeyboardFocus(true);
    };
    const auto focusLeaves = leaves(page_.getComponent(), page) || leaves(workspace_.getComponent(), workspace);
    // The SEABOARD page hides the preset banner, so a change to or from it changes the canvas height.
    const auto banner = bannerHeight();
    // A new page, workspace, or name removes the topic and the tooltip of the last surface.
    if (page_.getComponent() != page || workspace_.getComponent() != workspace || pageName_ != pageName)
        clearHelp();

    if (page_ != nullptr && page_.getComponent() != page)
        canvas_->removeChildComponent(page_.getComponent());

    // The same workspace stays in the canvas, so it keeps its state and its held piano notes across the editor pages.
    if (workspace_ != nullptr && workspace_.getComponent() != workspace)
        canvas_->removeChildComponent(workspace_.getComponent());

    page_ = page;
    workspace_ = workspace;
    pageName_ = std::move(pageName);
    setDescription(pageName_);

    if (page != nullptr)
    {
        page->setExplicitFocusOrder(pageFocusOrder);
        canvas_->addAndMakeVisible(page);
    }

    if (workspace != nullptr)
    {
        workspace->setExplicitFocusOrder(workspaceFocusOrder);
        canvas_->addAndMakeVisible(workspace);
    }

    // The job tray and the modal stay above a new page.
    if (jobTray_ != nullptr)
        jobTray_->toFront(false);
    if (modal_ != nullptr)
        modal_->toFront(false);
    raiseHelp();

    if (bannerHeight() != banner)
        resized();
    else
        layoutCanvas();
    repaint();

    // A focused control that leaves the canvas gives the focus to the tab of the page that replaces it.
    if (focusLeaves && navigationVisible_)
    {
        if (selectedTab_ == EditorTab::Install)
            moveFocus(install_);
        else
            moveFocus(tabButton(selectedTab_));
    }
}

juce::Rectangle<int> AppShell::pageBounds(bool withWorkspace) const
{
    auto area = editorArea().withTrimmedTop(topBarHeight(editorArea().getWidth()) + bannerHeight());
    if (helpPlace() == HelpPlace::Strip)
        area.removeFromBottom(stripHeight());
    return withWorkspace ? area.withHeight(juce::jmin(area.getHeight(), tokens::canvas::topPanel.height)) : area;
}

juce::Rectangle<int> AppShell::editorArea() const
{
    return canvas_->getLocalBounds().withTrimmedRight(sidePanelWidth());
}

int AppShell::sidePanelWidth() const noexcept
{
    return sidePanel_ != nullptr ? tokens::canvas::sidePanelWidth : 0;
}

void AppShell::setPrismCallback(std::function<void()> callback)
{
    prismCallback_ = std::move(callback);
    updatePrism();
    resized();
}

void AppShell::setSidePanel(juce::Component* panel)
{
    if (sidePanel_.getComponent() == panel)
        return;

    const auto focusLeaves = sidePanel_ != nullptr && sidePanel_->hasKeyboardFocus(true);
    if (sidePanel_ != nullptr)
        canvas_->removeChildComponent(sidePanel_.getComponent());
    sidePanel_ = panel;
    if (panel != nullptr)
    {
        panel->setExplicitFocusOrder(rightGroupFocusOrder + 1);
        canvas_->addAndMakeVisible(panel);
    }
    if (modal_ != nullptr)
        modal_->toFront(false);
    raiseHelp();
    updatePrism();
    resized();
    repaint();
    if (focusLeaves && prism_.isVisible())
        moveFocus(prism_);
}

void AppShell::setJobTray(juce::Component* tray)
{
    if (jobTray_.getComponent() == tray)
        return;

    const auto focusLeaves = jobTray_ != nullptr && jobTray_->hasKeyboardFocus(true);
    if (jobTray_ != nullptr)
        canvas_->removeChildComponent(jobTray_.getComponent());
    jobTray_ = tray;
    if (tray != nullptr)
    {
        tray->setExplicitFocusOrder(rightGroupFocusOrder + 1);
        canvas_->addChildComponent(tray);
        tray->toFront(false);
    }
    if (modal_ != nullptr)
        modal_->toFront(false);
    raiseHelp();
    updatePrism();
    layoutCanvas();
    repaint();
    if (focusLeaves && prism_.isVisible())
        moveFocus(prism_);
}

void AppShell::setPrismJobCount(int count)
{
    count = juce::jmax(0, count);
    if (prismJobCount_ == count)
        return;
    prismJobCount_ = count;
    prismJobs_.setStatus(juce::String(count), StatusTone::Information);
    prismJobs_.setTooltip(juce::String(count) + (count == 1 ? " PRISM job is running" : " PRISM jobs are running"));
    updatePrism();
    resized();
}

void AppShell::updatePrism()
{
    prism_.setVisible(prismCallback_ != nullptr && navigationVisible_ && profile_ == ShellProfile::Desktop);
    prism_.setVariant(sidePanel_ != nullptr ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
    prismJobs_.setVisible(prism_.isVisible() && prismJobCount_ > 0);
    if (jobTray_ != nullptr)
        jobTray_->setVisible(prism_.isVisible() && sidePanel_ == nullptr);
}

int AppShell::topBarHeight(int width) const
{
    return navigationVisible_ && !fitsOneRow(width) ? barRowHeight() * 2 : barRowHeight();
}

int AppShell::barRowHeight() const noexcept
{
    return fixedCanvas_ ? tokens::editor::topBarHeight : tokens::size::topBarHeight;
}

int AppShell::bannerHeight() const noexcept
{
    return isPresetBannerVisible() ? tokens::canvas::presetBanner.height : 0;
}

int AppShell::canvasHeight() const noexcept
{
    return tokens::canvas::height + bannerHeight();
}

bool AppShell::isPresetBannerVisible() const noexcept
{
    return navigationVisible_ && selectedTab_ != EditorTab::Install && !showsSeaboard() && document_.bannerText.isNotEmpty();
}

juce::Component& AppShell::presetBanner() noexcept
{
    return *banner_;
}

juce::Component& AppShell::presetBannerStatus() noexcept
{
    return *bannerStatus_;
}

bool AppShell::isCompactBar(int width) const noexcept
{
    return fixedCanvas_ || width < tokens::size::workflowNarrowWidth;
}

juce::Component& AppShell::topBarGroup(TopBarSide side) noexcept
{
    return groups_[static_cast<std::size_t>(side)];
}

void AppShell::setFixedCanvas(bool fixed)
{
    fixedCanvas_ = fixed;
    wordmark_->setMark(fixed);
    presetName_->setFramed(fixed);
    updateTabs();
    updateTopBar();
    resized();
    repaint();
}

void AppShell::setMinimumCanvasScale(double scale)
{
    minimumScale_ = juce::jlimit(tokens::canvas::minimumScale, tokens::canvas::largeDisplayMinimumScale, scale);
    resized();
}

juce::Component& AppShell::canvas() noexcept
{
    return *canvas_;
}

void AppShell::setFocusedControl(juce::Component* focused)
{
    focusedControl_ = focused != nullptr && isParentOf(focused) ? focused : nullptr;
    // Viewport does not follow keyboard focus, so the inner viewport scrolls first.
    if (focused != nullptr && isParentOf(focused))
        for (auto* viewport = focused->findParentComponentOfClass<juce::Viewport>(); viewport != nullptr && isParentOf(viewport);
             viewport = viewport->findParentComponentOfClass<juce::Viewport>())
            scrollIntoView(*viewport, *focused);
    repaint();
}

void AppShell::setNavigationVisible(bool visible)
{
    navigationVisible_ = visible;
    tabs_.setVisible(visible);
    global_.setVisible(visible);
    // The wordmark group stays for onboarding. The other groups hold only navigation.
    for (const auto side : { TopBarSide::Center, TopBarSide::Right })
        topBarGroup(side).setVisible(visible);
    menu_.setVisible(visible);
    install_.setVisible(visible && profile_ == ShellProfile::Desktop);
    updatePrism();
    updateHostStatus();
    updateDocument();
    updateTopBar();

    // The opener is hidden now, so the modal closes without a focus return to the top bar.
    if (!visible)
        closeModal();

    resized();
    repaint();
}

void AppShell::setProfile(ShellProfile profile)
{
    if (profile_ == profile)
        return;
    profile_ = profile;
    const auto plugin = profile == ShellProfile::Plugin;
    // The INSTALL slot stays in the layout while INSTALL is hidden, so no other top bar control moves.
    regions_[7]->setTitle(plugin ? "Engine" : "Install and host");
    regions_[8]->setTitle(plugin ? "Engine recovery" : "Host recovery");
    const juce::String recovery { plugin ? "Retry" : "Select VST3" };
    selectPlugin_.setButtonText(recovery);
    selectPlugin_.setComponentID(recovery);
    selectPlugin_.setTitle(recovery);
    attachHelp(selectPlugin_, catalogHelp(plugin ? "engine.retry" : "host.select"));
    install_.setVisible(navigationVisible_ && !plugin);
    updatePrism();
    updateHostStatus();
    updateTopBar();
    resized();
    repaint();
}

void AppShell::setSelectedTab(EditorTab tab)
{
    const auto place = helpPlace();
    const auto banner = bannerHeight();
    selectedTab_ = tab;
    updateTabs();
    // INSTALL adds or removes the Help strip and hides the preset banner, so the page area changes.
    if (bannerHeight() != banner)
        resized();
    else if (helpPlace() != place)
        layoutCanvas();
}

void AppShell::setTabCallback(std::function<void(EditorTab)> callback)
{
    tabCallback_ = std::move(callback);
}

void AppShell::setGlobalCallback(std::function<void()> callback)
{
    globalCallback_ = std::move(callback);
}

void AppShell::selectPage(EditorTab tab)
{
    if (tabCallback_)
        tabCallback_(tab);
}

void AppShell::setDocument(DocumentModel model)
{
    document_ = std::move(model);
    updateDocument();
    resized();
}

void AppShell::setUnsaved(bool unsaved)
{
    document_.unsaved = unsaved;
    updateDocument();
    resized();
}

void AppShell::setDocumentCallback(std::function<void(DocumentCommand)> callback)
{
    documentCallback_ = std::move(callback);
}

juce::String AppShell::presetNameText() const
{
    return presetName_->text();
}

juce::Button& AppShell::wordmarkButton() noexcept
{
    return *wordmark_;
}

juce::Button& AppShell::presetName() noexcept
{
    return *presetName_;
}

juce::Component& AppShell::masterKnob() noexcept
{
    return *master_;
}

void AppShell::setTopBarModel(TopBarModel model)
{
    topBar_ = std::move(model);
    updateTopBar();
}

void AppShell::setCommandCallback(std::function<void(TopBarCommand)> callback)
{
    commandCallback_ = std::move(callback);
}

void AppShell::setMasterCallback(ControlEventCallback callback)
{
    master_->setEventCallback(std::move(callback));
}

void AppShell::sendDocument(DocumentCommand command)
{
    if (documentCallback_)
        documentCallback_(command);
}

void AppShell::sendCommand(TopBarCommand command)
{
    if (commandCallback_)
        commandCallback_(command);
}

void AppShell::updateDocument()
{
    presetName_->setDocument(document_.name, document_.unsaved);
    attachHelp(*presetName_, catalogHelp("preset.name", presetName_->text()));
    presetName_->setVisible(navigationVisible_);
    save_.setVisible(navigationVisible_ && document_.unsaved && document_.canSave);
    saveAs_.setVisible(navigationVisible_);
    saveAs_.setEnabled(document_.canSaveAs);
    attachHelp(saveAs_, catalogHelp("file.save-as", std::nullopt, document_.notices));
    attachHelp(bannerSaveAs_, catalogHelp("preset.banner.save-as", std::nullopt, document_.notices));
    new_.setVisible(navigationVisible_);
    bannerStatus_->setText(document_.bannerText, document_.bannerReason, document_.bannerTone);
    bannerSaveAs_.setVisible(document_.canSaveAs);
    banner_->setVisible(isPresetBannerVisible());
}

void AppShell::updateTopBar()
{
    // The flow bar of the gallery and the workflow snapshots has no editor history, preset steps, or monitor.
    const auto editor = navigationVisible_ && fixedCanvas_;

    auto previous = iconModel("preset.previous", "Previous preset", Icon::ChevronLeft);
    auto next = iconModel("preset.next", "Next preset", Icon::Chevron);
    previous.enabled = next.enabled = topBar_.canStep;
    previous_.setModel(previous);
    next_.setModel(next);
    std::vector<HelpNotice> step;
    if (!topBar_.canStep && topBar_.stepReason.isNotEmpty())
        step.push_back({ HelpNoticeKind::DisabledDependency, topBar_.stepReason, topBar_.stepAction });
    attachHelp(previous_, catalogHelp("preset.previous", std::nullopt, step));
    attachHelp(next_, catalogHelp("preset.next", std::nullopt, step));

    auto undo = iconModel("history.undo", "Undo", Icon::Undo);
    undo.enabled = topBar_.canUndo;
    undo_.setModel(undo);
    auto redo = iconModel("history.redo", "Redo", Icon::Redo);
    redo.enabled = topBar_.canRedo;
    redo_.setModel(redo);
    attachHelp(undo_, catalogHelp("history.undo", std::nullopt, historyNotices(topBar_.canUndo, emptyUndoText, emptyUndoAction)));
    attachHelp(redo_, catalogHelp("history.redo", std::nullopt, historyNotices(topBar_.canRedo, emptyRedoText, emptyRedoAction)));

    auto analyzer = iconModel("monitor.analyzer", "Waveform analyzer", Icon::Analyzer);
    analyzer.selected = topBar_.analyzer;
    analyzer_.setModel(analyzer);
    attachHelp(analyzer_, catalogHelp("monitor.analyzer", juce::String(topBar_.analyzer ? "On" : "Off")));
    std::vector<HelpNotice> master;
    if (!topBar_.master.enabled)
        master.push_back({ HelpNoticeKind::DisabledDependency,
                           profile_ == ShellProfile::Plugin ? engineMasterReason : masterReason,
                           profile_ == ShellProfile::Plugin ? engineMasterAction : masterAction });
    auto masterModel = topBar_.master;
    masterModel.help = catalogHelp("master", std::nullopt, master);
    master_->setModel(std::move(masterModel));

    for (auto* control : std::initializer_list<juce::Component*> { &previous_, &next_, &undo_, &redo_, &analyzer_,
                                                                   master_.get(), &midiReset_ })
        control->setVisible(editor);
}

void AppShell::setHostStatus(HostStatusModel model)
{
    hostStatus_ = std::move(model);
    updateHostStatus();
    resized();
    repaint();
}

void AppShell::setSelectPluginCallback(std::function<void()> callback)
{
    selectPluginCallback_ = std::move(callback);
}

TabButton& AppShell::tabButton(EditorTab tab) noexcept
{
    jassert(tab != EditorTab::Install);
    if (tab == EditorTab::Seaboard)
        return seaboard_;
    return tabButtons_[static_cast<std::size_t>(tab == EditorTab::Install ? EditorTab::Synth : tab)];
}

void AppShell::showModal(juce::Component* modal, juce::Component* opener)
{
    if (modal == nullptr)
        return;

    if (modal_.getComponent() != modal)
        clearHelp();

    // A replaced modal keeps the first opener, so focus goes back to the control in the page or the top bar.
    if (modal_ == nullptr)
        opener_ = opener != nullptr ? opener : juce::Component::getCurrentlyFocusedComponent();
    else if (modal_.getComponent() != modal)
        canvas_->removeChildComponent(modal_.getComponent());

    modal_ = modal;
    canvas_->addAndMakeVisible(modal);
    modal->setBounds(canvas_->getLocalBounds());
    modal->toFront(false);
    raiseHelp();
    auto* focus = modal->createKeyboardFocusTraverser()->getDefaultComponent(modal);
    if (focus == nullptr)
        focus = modal;
    moveFocus(*focus);
    setFocusedControl(focus);
    updateHelp();
    repaint();
}

void AppShell::closeModal()
{
    if (modal_ == nullptr)
        return;

    clearHelp();
    canvas_->removeChildComponent(modal_.getComponent());
    modal_ = nullptr;

    if (opener_ != nullptr && opener_->isVisible())
    {
        if (opener_->isShowing())
            moveFocus(*opener_);
        setFocusedControl(opener_.getComponent());
    }

    opener_ = nullptr;
    updateHelp();
    repaint();
}

void AppShell::setPageHelp(PageHelpProvider provider)
{
    pageHelp_ = std::move(provider);
    layoutCanvas();
    repaint();
}

HelpPlace AppShell::helpPlace() const
{
    // INSTALL and onboarding keep their own layout. The strip shows their page topic.
    if (!navigationVisible_ || selectedTab_ == EditorTab::Install)
        return pageHelp_ && page_ != nullptr ? HelpPlace::Strip : HelpPlace::None;
    if (!fixedCanvas_)
        return HelpPlace::None;
    if (workspace_ != nullptr || modal_ != nullptr)
        return HelpPlace::InfoPanel;
    // The SEABOARD page shows only the instrument on its stage, so its help stays in the tooltip.
    if (showsSeaboard())
        return HelpPlace::None;
    // The preset browser has no workspace. Its audition piano covers the Info panel, so the help uses the mode box.
    return HelpPlace::ModeBox;
}

std::optional<HelpModel> AppShell::helpTopic() const
{
    return topic_;
}

std::optional<HelpModel> AppShell::pageTopic() const
{
    if (!pageHelp_)
        return std::nullopt;
    return pageHelp_(pageName_, modal_.getComponent());
}

bool AppShell::showPendingTooltip()
{
    if (!tooltipPending_)
        return false;

    stopTimer();
    tooltipPending_ = false;
    auto* owner = tooltipOwner_.getComponent();
    if (owner == nullptr || !isHelpSource(owner))
        return false;

    juce::String text;
    if (const auto* target = dynamic_cast<const HelpTarget*>(owner))
        if (const auto model = target->helpModel())
            text = tooltipText(*model);
    if (text.isEmpty())
        if (auto* client = dynamic_cast<juce::TooltipClient*>(owner))
            text = client->getTooltip();
    if (text.isEmpty())
        return false;

    tooltip_.setText(text);
    const auto size = tooltip_.preferredBounds().getBottomRight();
    const auto anchor = canvas_->getLocalArea(owner, owner->getLocalBounds());
    std::vector<juce::Rectangle<int>> avoid;
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused != nullptr && canvas_->isParentOf(focused) && focused->isShowing())
        avoid.push_back(canvas_->getLocalArea(focused, focused->getLocalBounds()));
    if (helpView_.isVisible())
        avoid.push_back(helpView_.getBounds());

    const auto placed = placeTooltip(size, anchor, canvas_->getLocalBounds(), avoid);
    if (!placed.has_value())
        return false;

    tooltip_.setBounds(*placed);
    tooltip_.setVisible(true);
    tooltip_.toFront(false);
    return true;
}

void AppShell::setPointerTarget(juce::Component* component)
{
    if (dragTarget_ != nullptr || hover_ == component)
        return;
    hover_ = component;
    updateHelp();
}

void AppShell::hideTooltip()
{
    stopTimer();
    tooltipPending_ = false;
    tooltipOwner_ = nullptr;
    tooltip_.setVisible(false);
}

bool AppShell::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::F1Key))
    {
        if (helpView_.hasKeyboardFocus(true))
            leaveHelp();
        else
            enterHelp();
        return true;
    }

    // Escape also follows the page behavior, so the shell does not use it. The target keeps its place, so the
    // bubble shows again only after the target changes.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        const auto owner = tooltipOwner_;
        hideTooltip();
        tooltipOwner_ = owner;
    }
    return false;
}

void AppShell::timerCallback()
{
    // An app that is not active shows no tooltip and no pointer topic.
    if (!juce::Process::isForegroundProcess())
    {
        hover_ = nullptr;
        hideTooltip();
        updateHelp();
        return;
    }
    showPendingTooltip();
}

void AppShell::updateHelp()
{
    const auto place = helpPlace();
    const auto overHelp = helpView_.isVisible() && hover_ != nullptr
                       && (hover_ == &helpView_ || helpView_.isParentOf(hover_.getComponent()));
    if (pinned_.has_value())
        topic_ = pinned_;
    else if (!overHelp)
    {
        // The pointer comes first, then the keyboard focus. While a drag runs, only its target counts.
        topic_.reset();
        const std::array<juce::Component*, 2> sources { dragTarget_ != nullptr ? dragTarget_.getComponent() : hover_.getComponent(),
                                                        dragTarget_ != nullptr ? nullptr : keyboard_.getComponent() };
        for (auto* source : sources)
        {
            if (source == nullptr || !isHelpSource(source))
                continue;
            for (auto* item = source; item != nullptr && item != canvas_.get(); item = item->getParentComponent())
                if (const auto* target = dynamic_cast<const HelpTarget*>(item))
                    if ((topic_ = target->helpModel()).has_value())
                        break;
            if (topic_.has_value())
                break;
        }
    }

    auto shown = topic_;
    if (!shown.has_value() && place == HelpPlace::Strip)
    {
        shown = pageTopic();
        if (!shown.has_value())
            shown = HelpModel { "page." + pageName_.toLowerCase(), pageName_, {}, {}, {}, {}, {} };
    }

    const juce::String stripPage = place != HelpPlace::Strip ? juce::String() : navigationVisible_ ? "INSTALL" : "Onboarding";
    if (helpView_.place() != place
        || (place == HelpPlace::Strip && helpView_.getProperties()["solstice.page"].toString() != stripPage))
        helpView_.setPlace(place, stripPage);
    const auto& current = helpView_.model();
    if (shown.has_value() != current.has_value()
        || (shown.has_value() && (shown->id != current->id || helpText(*shown) != helpText(*current))))
        helpView_.setModel(shown);

    const auto visible = place != HelpPlace::None && shown.has_value();
    if (visible)
        helpView_.setBounds(helpBounds(place));
    helpView_.setVisible(visible);

    // A new tooltip target hides the bubble and starts a new delay. During a drag no tooltip shows.
    auto* owner = dragTarget_ != nullptr ? nullptr : tooltipOwner(hover_.getComponent());
    if (owner == nullptr && dragTarget_ == nullptr)
        owner = tooltipOwner(keyboard_.getComponent());
    if (owner != tooltipOwner_.getComponent())
    {
        hideTooltip();
        tooltipOwner_ = owner;
        if (owner != nullptr)
        {
            tooltipPending_ = true;
            startTimer(tokens::size::tooltipDelayMs);
        }
    }
}

void AppShell::clearHelp()
{
    hover_ = nullptr;
    keyboard_ = nullptr;
    dragTarget_ = nullptr;
    helpReturn_ = nullptr;
    pinned_.reset();
    hideTooltip();
    updateHelp();
}

void AppShell::raiseHelp()
{
    helpView_.toFront(false);
    tooltip_.toFront(false);
}

void AppShell::enterHelp()
{
    auto model = topic_.has_value() ? topic_ : pageTopic();
    if (!model.has_value() && helpPlace() == HelpPlace::Strip)
        model = helpView_.model();
    if (!model.has_value() || helpPlace() == HelpPlace::None)
        return;

    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    helpReturn_ = focused != nullptr && isParentOf(focused) ? focused : nullptr;
    pinned_ = std::move(model);
    hideTooltip();
    updateHelp();
    moveFocus(helpView_);
    helpView_.announce();
}

void AppShell::leaveHelp()
{
    pinned_.reset();
    auto* target = helpReturn_.getComponent();
    helpReturn_ = nullptr;
    if (target != nullptr && (!target->isShowing() || (modal_ != nullptr && !modal_->isParentOf(target))))
        target = nullptr;
    if (target == nullptr && modal_ != nullptr)
    {
        target = modal_->createKeyboardFocusTraverser()->getDefaultComponent(modal_.getComponent());
        if (target == nullptr)
            target = modal_.getComponent();
    }
    if (target == nullptr && navigationVisible_)
        target = selectedTab_ == EditorTab::Install ? static_cast<juce::Component*>(&install_) : &tabButton(selectedTab_);
    if (target == nullptr)
        target = page_.getComponent();

    updateHelp();
    if (target != nullptr)
        moveFocus(*target);
}

void AppShell::moveFocus(juce::Component& target)
{
    // A native peer can accept focus later. Keep the request for the posted focus callback.
    if (target.isShowing())
        ignoredFocus_ = &target;
    target.grabKeyboardFocus();
}

juce::Component* AppShell::tooltipOwner(juce::Component* source) const
{
    if (source == nullptr || !isHelpSource(source))
        return nullptr;
    // A help model above the source comes before the getTooltip text of a primitive inside the target.
    for (auto* item = source; item != nullptr && item != canvas_.get(); item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const HelpTarget*>(item); target != nullptr && target->helpModel().has_value())
            return item;
    for (auto* item = source; item != nullptr && item != canvas_.get(); item = item->getParentComponent())
        if (auto* client = dynamic_cast<juce::TooltipClient*>(item); client != nullptr && client->getTooltip().isNotEmpty())
            return item;
    return nullptr;
}

bool AppShell::isHelpSource(const juce::Component* component) const
{
    if (component == nullptr || !canvas_->isParentOf(component))
        return false;
    // The shell can paint without a window, as in the snapshots, so the check stops at the shell.
    for (auto* item = component; item != this; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    if (component == &helpView_ || helpView_.isParentOf(component) || component == &tooltip_)
        return false;
    // While a modal shows, only its controls give help.
    return modal_ == nullptr || modal_ == component || modal_->isParentOf(component);
}

juce::Rectangle<int> AppShell::helpBounds(HelpPlace place) const
{
    switch (place)
    {
        case HelpPlace::InfoPanel: return rectangle(tokens::canvas::info).translated(0, bannerHeight());
        case HelpPlace::ModeBox: return rectangle(tokens::canvas::browser::modeBox).translated(0, bannerHeight());
        case HelpPlace::Strip:
            return editorArea().withTrimmedTop(topBarHeight(editorArea().getWidth()) + bannerHeight()).removeFromBottom(stripHeight());
        case HelpPlace::None: break;
    }
    return {};
}

int AppShell::stripHeight() const
{
    // The strip has the Info panel height of the editor.
    return tokens::canvas::info.height;
}

void AppShell::paint(juce::Graphics& graphics)
{
    // The space around a centered canvas shows the window token.
    graphics.fillAll(colour(tokens::colour::window));
}

void AppShell::paintCanvas(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    const auto width = editorArea().getWidth();
    const auto topBar = editorArea().removeFromTop(topBarHeight(width));
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(topBar);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(topBar.withTop(topBar.getBottom() - static_cast<int>(tokens::size::hairline)));

    // The tabs name the page when they show. The page name is then not drawn a second time.
    if (!navigationVisible_)
    {
        const auto text = topBar.withHeight(barRowHeight()).reduced(tokens::space::lg, 0);
        drawText(graphics, pageName_, text, tokens::type::pageName, juce::Justification::centredRight);
    }
}

void AppShell::paintFocusRing(juce::Graphics& graphics)
{
    // The canvas draws one focus ring so every nested control uses the same token. The ring scales with the canvas.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    auto& canvas = *canvas_;

    if (focused == nullptr || !canvas.isParentOf(focused) || !focused->isShowing()
        || focused->getProperties()[property::ownFocusCue])
        return;

    // A control in a viewport can scroll out of view. Its ring must not cover the top bar or a tile outside the viewport.
    for (auto* viewport = focused->findParentComponentOfClass<juce::Viewport>();
         viewport != nullptr && canvas.isParentOf(viewport);
         viewport = viewport->findParentComponentOfClass<juce::Viewport>())
        graphics.reduceClipRegion(canvas.getLocalArea(viewport, viewport->getLocalBounds()));

    drawFocusRing(graphics,
                  canvas.getLocalArea(focused, focused->getLocalBounds()).toFloat(),
                  hasRoundFocusRing(*focused));
}

bool AppShell::fitsOneRow(int width) const
{
    // The fixed canvas always has the width for one row.
    if (!navigationVisible_ || fixedCanvas_)
        return true;

    // The widths come from the labels at this width, so the row count does not depend on the last layout.
    // SAVE always counts, so an edit does not move the page. The wordmark counts, so the shell uses a second row
    // before it hides the wordmark.
    const auto compact = isCompactBar(width);
    const auto padding = buttonPadding(compact);
    auto used = wordmarkSpan(compact);
    for (const auto tab : editorTabs)
        used += buttonWidth(editorTabName(tab), compact, flowTabPadding);

    for (const auto* label : { "GLOBAL", "SAVE", "SAVE AS", "NEW" })
        used += tokens::space::sm + buttonWidth(label, compact, padding);

    used += tokens::space::sm + presetNameMinWidth;
    used += groupGap + (compact ? tokens::size::compactControlHeight : tokens::size::controlHeight);
    used += tokens::space::sm + buttonWidth("INSTALL", compact, padding);
    used += tokens::space::sm + hostBadge_.preferredWidth();
    if (hostStatus_.state == HostState::Error)
        used += tokens::space::sm + buttonWidth(selectPlugin_.getButtonText(), compact, padding);
    return used <= width - tokens::space::lg * 2;
}

void AppShell::resized()
{
    layoutViewport();
    layoutCanvas();
}

void AppShell::layoutViewport()
{
    const auto client = getLocalBounds();

    if (!fixedCanvas_)
    {
        scale_ = 1.0;
        canvas_->setTransform({});
        canvas_->setBounds(client.withZeroOrigin());
        holder_.setSize(client.getWidth(), client.getHeight());
        viewport_.setBounds(client);
        return;
    }

    // One uniform scale: the smaller of the two client-to-canvas ratios.
    const auto width = static_cast<double>(tokens::canvas::width + sidePanelWidth());
    const auto height = static_cast<double>(canvasHeight());
    auto scale = juce::jmin(client.getWidth() / width, client.getHeight() / height);

    // A client too small for the minimum scale keeps that scale. The canvas then scrolls on the axis that overflows.
    const auto minimumWidth = juce::roundToInt(width * minimumScale_);
    const auto minimumHeight = juce::roundToInt(height * minimumScale_);
    if (scale < minimumScale_
        && (minimumWidth > client.getWidth() + overflowTolerance || minimumHeight > client.getHeight() + overflowTolerance))
        scale = minimumScale_;

    scale_ = scale;
    canvas_->setBounds(rectangle(tokens::canvas::client).withWidth(tokens::canvas::width + sidePanelWidth()).withHeight(canvasHeight()));
    canvas_->setTransform(juce::AffineTransform::scale(static_cast<float>(scale)));
    const auto scaledWidth = static_cast<int>(std::ceil(width * scale - 1.0e-6));
    const auto scaledHeight = static_cast<int>(std::ceil(height * scale - 1.0e-6));
    holder_.setSize(scaledWidth, scaledHeight);

    // The viewport is as large as the scaled canvas on an axis that fits, so the canvas stays centered there.
    // An axis that overflows fills the client and scrolls. Its scroll bar takes space from the other axis.
    const auto thickness = viewport_.getScrollBarThickness();
    const auto scrollsVertically = scaledHeight > client.getHeight() + overflowTolerance;
    const auto scrollsHorizontally = scaledWidth > client.getWidth() + overflowTolerance;
    const auto viewWidth = juce::jmin(client.getWidth(), scaledWidth + (scrollsVertically ? thickness : 0));
    const auto viewHeight = juce::jmin(client.getHeight(), scaledHeight + (scrollsHorizontally ? thickness : 0));
    viewport_.setBounds(client.withSizeKeepingCentre(viewWidth, viewHeight));
}

void AppShell::layoutCanvas()
{
    const auto area = editorArea();

    if (sidePanel_ != nullptr)
        sidePanel_->setBounds(canvas_->getLocalBounds().removeFromRight(sidePanelWidth()));

    // Pages receive space below the top bar and never draw window chrome. A workspace takes the area under the
    // top panel of an editor page.
    if (page_ != nullptr)
        page_->setBounds(pageBounds(workspace_ != nullptr));

    if (workspace_ != nullptr)
        workspace_->setBounds(pageBounds().withTrimmedTop(pageBounds(true).getHeight()));

    if (modal_ != nullptr)
        modal_->setBounds(canvas_->getLocalBounds());

    // The job tray sits under the top bar and the preset banner at the right edge of the editor area. It keeps the
    // height that it sets for its rows.
    if (jobTray_ != nullptr)
    {
        const auto width = juce::jmin(tokens::canvas::sidePanelWidth, area.getWidth() - 2 * tokens::space::sm);
        jobTray_->setBounds(area.getRight() - tokens::space::sm - width, pageBounds().getY() + tokens::space::sm, width,
                            jobTray_->getHeight());
    }

    // The fixed canvas and a flow shell below the narrow breakpoint use compact top bar buttons.
    const auto compact = isCompactBar(area.getWidth());
    if (compact != compactBar_)
    {
        compactBar_ = compact;
        for (auto* button : { &global_, &save_, &saveAs_, &new_, &install_, &selectPlugin_, &bannerSaveAs_, &prism_ })
            button->setCompact(compact);
        auto menuModel = menu_.model();
        menuModel.compact = compact;
        menu_.setModel(menuModel);
        updateTabs();
    }

    if (fixedCanvas_)
        layoutFixedBar();
    else
        layoutFlowBar();
    layoutBanner();

    updateHelp();
}

void AppShell::layoutBanner()
{
    banner_->setVisible(isPresetBannerVisible());
    if (!banner_->isVisible())
        return;

    // The banner has the measured rectangle under the top bar. In the flow mode it spans the canvas width, and
    // Save As keeps the measured margin from the right edge.
    const auto& measured = tokens::canvas::presetBanner;
    const auto area = juce::Rectangle<int>(0, topBarHeight(editorArea().getWidth()), editorArea().getWidth(), measured.height);
    banner_->setBounds(area);
    const auto saveAs = rectangle(tokens::canvas::presetBannerSaveAs)
                            .withX(area.getWidth() - (tokens::canvas::width - tokens::canvas::presetBannerSaveAs.x))
                            .translated(0, -measured.y);
    bannerSaveAs_.setBounds(saveAs);

    auto text = area.withZeroOrigin().withTrimmedBottom(static_cast<int>(tokens::size::hairline));
    text.removeFromLeft(tokens::canvas::presetBannerInset);
    text.setRight(document_.canSaveAs ? saveAs.getX() - tokens::space::md
                                      : text.getRight() - tokens::canvas::presetBannerInset);
    bannerStatus_->setBounds(text);
}

void AppShell::layoutFixedBar()
{
    wordmarkVisible_ = true;
    const auto rowHeight = tokens::editor::topBarHeight;
    const auto height = tokens::size::compactControlHeight;
    const auto top = (rowHeight - height) / 2;
    const auto icon = undo_.preferredSize();
    const auto row = [top, height](juce::Rectangle<int>& line, int width, bool fromRight = false)
    {
        auto slot = fromRight ? line.removeFromRight(width) : line.removeFromLeft(width);
        return slot.withY(top).withHeight(height);
    };

    for (const auto side : { TopBarSide::Left, TopBarSide::Center, TopBarSide::Right })
        topBarGroup(side).setBounds(rectangle(side == TopBarSide::Left     ? tokens::canvas::topBarLeft
                                              : side == TopBarSide::Center ? tokens::canvas::topBarCenter
                                                                           : tokens::canvas::topBarRight));

    // Left: the wordmark, the icon tabs after it, and GLOBAL at the right end of the group.
    auto left = rectangle(tokens::canvas::topBarLeft).reduced(tokens::space::sm, 0);
    const auto wordmark = left.removeFromLeft(wordmark_->preferredWidth());
    place(*regions_[0], { { wordmark_.get(), wordmark } });
    left.removeFromLeft(tokens::space::sm);
    const auto global = row(left, global_.preferredWidth(fixedPadding), true);
    place(*regions_[1], { { &global_, global } });
    std::vector<Placement> tabs;
    for (const auto tab : editorTabs)
        tabs.emplace_back(&tabButton(tab), row(left, tabButton(tab).preferredWidth(fixedPadding)));
    place(tabs_, tabs);

    // Center: the SEABOARD tab, the step buttons, the preset name, and the file buttons. The left and right groups
    // have no free slot for SEABOARD in every host state, so the preset name gives up the width. SAVE keeps its slot
    // while it hides, so an edit does not move the other controls. The preset name takes the rest of the group.
    auto center = rectangle(tokens::canvas::topBarCenter).reduced(tokens::space::sm, 0);
    place(*seaboardRegion_, { { &seaboard_, row(center, seaboard_.preferredWidth(fixedPadding)) } });
    center.removeFromLeft(tokens::space::md);
    const auto previous = row(center, icon);
    center.removeFromLeft(tokens::space::xs);
    const auto next = row(center, icon);
    center.removeFromLeft(tokens::space::sm);
    const auto newButton = row(center, new_.preferredWidth(fixedPadding), true);
    center.removeFromRight(tokens::space::xs);
    const auto saveAs = row(center, saveAs_.preferredWidth(fixedPadding), true);
    center.removeFromRight(tokens::space::xs);
    const auto save = row(center, save_.preferredWidth(fixedPadding), true);
    center.removeFromRight(tokens::space::sm);
    place(*regions_[2], { { &previous_, previous }, { &next_, next }, { presetName_.get(), center.withY(top).withHeight(height) } });
    place(*regions_[3], { { &save_, save }, { &saveAs_, saveAs }, { &new_, newButton } });

    // Right: history, monitor, and menu from the left edge of the group. INSTALL, the VST3 status, and Select VST3
    // from the right edge.
    auto right = rectangle(tokens::canvas::topBarRight).reduced(tokens::space::sm, 0);
    const auto undo = row(right, icon);
    right.removeFromLeft(tokens::space::xs);
    const auto redo = row(right, icon);
    right.removeFromLeft(tokens::space::md);
    place(*regions_[4], { { &undo_, undo }, { &redo_, redo } });
    const auto analyzer = row(right, icon);
    right.removeFromLeft(tokens::space::sm);
    const auto master = right.removeFromLeft(MasterKnob::preferredWidth()).withY(0).withHeight(rowHeight);
    right.removeFromLeft(tokens::space::xs);
    const auto reset = row(right, icon);
    right.removeFromLeft(tokens::space::md);
    place(*regions_[5], { { &analyzer_, analyzer }, { master_.get(), master }, { &midiReset_, reset } });
    place(*regions_[6], { { &menu_, row(right, icon) } });

    if (hostStatus_.state == HostState::Error)
    {
        place(*regions_[8], { { &selectPlugin_, row(right, selectPlugin_.preferredWidth(fixedPadding), true) } });
        right.removeFromRight(tokens::space::sm);
    }
    const auto badgeWidth = hostBadge_.preferredWidth();
    const auto badge = right.removeFromRight(badgeWidth).withSizeKeepingCentre(badgeWidth, tokens::type::detail.lineHeight);
    right.removeFromRight(tokens::space::sm);
    place(*regions_[7], { { &install_, row(right, install_.preferredWidth(fixedPadding), true) }, { &hostBadge_, badge } });
    if (prism_.isVisible())
    {
        right.removeFromRight(tokens::space::xs);
        std::vector<Placement> prism;
        const auto prismWidth = prism_.preferredWidth(fixedPadding);
        const auto jobsWidth = prismJobs_.preferredWidth();
        // With Select VST3, the group can lack room for the badge. The badge then gets no area, and the tray keeps
        // the count.
        if (prismJobs_.isVisible() && right.getWidth() >= jobsWidth + tokens::space::xs + prismWidth)
        {
            prism.emplace_back(&prismJobs_, right.removeFromRight(jobsWidth).withSizeKeepingCentre(jobsWidth, tokens::type::detail.lineHeight));
            right.removeFromRight(tokens::space::xs);
        }
        else if (prismJobs_.isVisible())
        {
            prismJobs_.setBounds({});
        }
        prism.emplace(prism.begin(), &prism_, row(right, prismWidth, true));
        place(*regions_[9], prism);
    }
}

void AppShell::layoutFlowBar()
{
    const auto area = editorArea();
    const auto canvasWidth = area.getWidth();
    const auto compact = isCompactBar(canvasWidth);
    const auto oneRow = fitsOneRow(canvasWidth);
    const auto rowHeight = barRowHeight();
    const auto barHeight = topBarHeight(canvasWidth);
    auto bar = area.withHeight(rowHeight).reduced(tokens::space::lg, 0);
    const auto height = compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
    const auto controlTop = (rowHeight - height) / 2;
    const auto padding = buttonPadding(compact);

    // Each group covers the whole bar, so the canvas coordinates of a control are also its group coordinates.
    for (auto& group : groups_)
        group.setBounds(area.withHeight(barHeight));

    // The right side fills from the right edge: Select VST3, the VST3 badge, INSTALL, then the menu.
    if (hostStatus_.state == HostState::Error)
    {
        const auto width = selectPlugin_.preferredWidth(padding);
        place(*regions_[8], { { &selectPlugin_, { bar.removeFromRight(width).getX(), controlTop, width, height } } });
        bar.removeFromRight(tokens::space::sm);
    }
    const auto badgeWidth = hostBadge_.preferredWidth();
    const auto badge = bar.removeFromRight(badgeWidth).withSizeKeepingCentre(badgeWidth, tokens::type::detail.lineHeight);
    bar.removeFromRight(tokens::space::sm);
    const auto installWidth = install_.preferredWidth(padding);
    const juce::Rectangle<int> install { bar.removeFromRight(installWidth).getX(), controlTop, installWidth, height };
    place(*regions_[7], { { &install_, install }, { &hostBadge_, badge } });
    bar.removeFromRight(tokens::space::sm);
    if (prism_.isVisible())
    {
        std::vector<Placement> prism;
        if (prismJobs_.isVisible())
        {
            const auto jobsWidth = prismJobs_.preferredWidth();
            prism.emplace_back(&prismJobs_, bar.removeFromRight(jobsWidth).withSizeKeepingCentre(jobsWidth, tokens::type::detail.lineHeight)
                                                .withY((rowHeight - tokens::type::detail.lineHeight) / 2));
            bar.removeFromRight(tokens::space::xs);
        }
        const auto prismWidth = prism_.preferredWidth(padding);
        prism.emplace(prism.begin(), &prism_, juce::Rectangle<int> { bar.removeFromRight(prismWidth).getX(), controlTop, prismWidth, height });
        place(*regions_[9], prism);
        bar.removeFromRight(tokens::space::sm);
    }
    const auto menuSize = menu_.preferredSize();
    place(*regions_[6], { { &menu_, { bar.removeFromRight(menuSize).getX(), (rowHeight - menuSize) / 2, menuSize, menuSize } } });
    bar.removeFromRight(groupGap);

    // The file buttons fill from the right of their row: NEW, SAVE AS, then SAVE. The preset name takes the rest.
    auto fileRow = oneRow ? bar : area.withTrimmedTop(rowHeight).withHeight(rowHeight).reduced(tokens::space::lg, 0);
    const auto fileTop = fileRow.getY() + controlTop;
    std::vector<Placement> files;
    for (auto* button : { &new_, &saveAs_, &save_ })
    {
        if (!button->isVisible())
            continue;

        const auto width = button->preferredWidth(padding);
        files.insert(files.begin(), { button, { fileRow.removeFromRight(width).getX(), fileTop, width, height } });
        fileRow.removeFromRight(tokens::space::sm);
    }
    place(*regions_[3], files);

    auto tabsWidth = 0;
    std::vector<int> tabWidths;
    for (const auto tab : editorTabs)
    {
        tabWidths.push_back(tabButton(tab).preferredWidth(flowTabPadding));
        tabsWidth += tabWidths.back();
    }
    const auto globalWidth = global_.preferredWidth(padding);

    // fitsOneRow counts the wordmark. In two rows, the shell hides the wordmark only if the first row does not fit
    // beside it. The navigation then starts at the left margin.
    wordmarkVisible_ = !navigationVisible_ || oneRow
                    || bar.getX() + wordmarkSpan(compact) + tabsWidth + tokens::space::sm + globalWidth <= bar.getRight();
    wordmark_->setVisible(wordmarkVisible_);
    place(*regions_[0], { { wordmark_.get(), { bar.getX(), 0, wordmarkTextWidth(), rowHeight } } });

    std::vector<Placement> tabs;
    auto tabX = bar.getX() + (wordmarkVisible_ ? wordmarkSpan(compact) : 0);
    for (std::size_t index = 0; index < editorTabs.size(); ++index)
    {
        tabs.emplace_back(&tabButton(editorTabs[index]), juce::Rectangle<int> { tabX, controlTop, tabWidths[index], height });
        tabX += tabWidths[index];
    }
    place(tabs_, tabs);
    place(*regions_[1], { { &global_, { tabX + tokens::space::sm, controlTop, globalWidth, height } } });

    const auto nameLeft = oneRow ? tabX + tokens::space::sm + globalWidth + tokens::space::sm : fileRow.getX();
    const auto nameArea = juce::Rectangle<int>(nameLeft, fileRow.getY(), juce::jmax(0, fileRow.getRight() - nameLeft), rowHeight);
    place(*regions_[2], { { presetName_.get(), nameArea.withSizeKeepingCentre(nameArea.getWidth(), tokens::type::itemTitle.lineHeight) } });
}

std::unique_ptr<juce::ComponentTraverser> AppShell::createKeyboardFocusTraverser()
{
    return std::make_unique<Traverser>(*this);
}

void AppShell::globalFocusChanged(juce::Component* focused)
{
    setFocusedControl(focused);
    lastFocus_ = focused;

    // A focus change from a pointer press or from the shell itself selects no topic.
    if (focused != nullptr && focused == ignoredFocus_.getComponent())
    {
        ignoredFocus_ = nullptr;
        return;
    }
    if (focused != nullptr)
        ignoredFocus_ = nullptr;

    if (focused == &helpView_)
        return;
    keyboard_ = focused != nullptr && isHelpSource(focused) ? focused : nullptr;
    updateHelp();
}

void AppShell::updateTabs()
{
    // The fixed bar shows the icon tabs of the reference. The flow bar keeps text tabs, so the gallery row stays short.
    const std::array<Icon, 3> icons { Icon::Synth, Icon::Routing, Icon::Effects };
    for (std::size_t index = 0; index < editorTabs.size(); ++index)
    {
        const auto tab = editorTabs[index];
        TabModel model;
        model.id = editorTabId(tab);
        model.label = editorTabName(tab);
        if (fixedCanvas_)
            model.icon = icons[index];
        model.selected = tab == selectedTab_;
        model.compact = compactBar_;
        tabButton(tab).setModel(model);
    }

    // The flow bar of the gallery keeps the three editor tabs only, so its row stays short.
    TabModel seaboard;
    seaboard.id = editorTabId(EditorTab::Seaboard);
    seaboard.label = editorTabName(EditorTab::Seaboard);
    seaboard.icon = Icon::Seaboard;
    seaboard.selected = selectedTab_ == EditorTab::Seaboard;
    seaboard.compact = compactBar_;
    seaboard_.setModel(seaboard);
    seaboard_.setVisible(fixedCanvas_);

    install_.setComponentID(editorTabId(EditorTab::Install));
    install_.setVariant(selectedTab_ == EditorTab::Install ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
}

std::vector<HelpNotice> AppShell::historyNotices(bool available, const juce::String& emptyText,
                                                 const juce::String& emptyAction) const
{
    if (available)
        return {};
    if (topBar_.historyNotice.has_value())
        return { *topBar_.historyNotice };
    return { { HelpNoticeKind::DisabledDependency, emptyText, emptyAction } };
}

void AppShell::updateHostStatus()
{
    const auto plugin = profile_ == ShellProfile::Plugin;
    hostBadge_.setStatus(hostStatus_.text, hostStatusTone(hostStatus_.state));
    std::vector<HelpNotice> notices;
    if (hostStatus_.state == HostState::Error)
        notices.push_back({ HelpNoticeKind::DisabledDependency,
                            hostStatus_.detail.isNotEmpty() ? hostStatus_.detail : (plugin ? engineErrorReason : hostErrorReason),
                            plugin ? engineErrorAction : hostErrorAction });
    else if (hostStatus_.state == HostState::Loading)
        notices.push_back({ HelpNoticeKind::DisabledDependency, plugin ? engineLoadingReason : hostLoadingReason,
                            plugin ? engineMasterAction : masterAction });
    // In the Ready state, the detail is the path of the loaded bundle, so the value shows it after the state.
    const auto value = hostStatus_.state == HostState::Ready && hostStatus_.detail.isNotEmpty()
        ? hostStatus_.text + ": " + hostStatus_.detail
        : hostStatus_.text;
    attachHelp(hostBadge_, catalogHelp(plugin ? "engine.status" : "host.status", value, notices));
    // The shell finds the help target under the pointer, and that search skips a component without mouse clicks.
    hostBadge_.setInterceptsMouseClicks(true, false);
    hostBadge_.setVisible(navigationVisible_);
    selectPlugin_.setVisible(navigationVisible_ && hostStatus_.state == HostState::Error);
}

bool AppShell::isUnselectedTab(const juce::Component* component) const
{
    const auto roving = rovingTab();
    for (const auto tab : editorTabs)
        if (component == &tabButtons_[static_cast<std::size_t>(tab)])
            return tab != roving;

    return false;
}

bool AppShell::showsSeaboard() const
{
    return page_ != nullptr && pageName_ == editorTabName(EditorTab::Seaboard);
}

EditorTab AppShell::rovingTab() const noexcept
{
    // While INSTALL or SEABOARD shows, the SYNTH tab is the Tab stop of the tab group.
    return selectedTab_ == EditorTab::Install || selectedTab_ == EditorTab::Seaboard ? EditorTab::Synth : selectedTab_;
}
} // namespace solstice::ui
