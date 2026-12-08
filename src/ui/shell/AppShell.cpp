#include "shell/AppShell.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace solstice::ui
{
namespace
{
// The top bar keeps this Tab order: the selected tab, the page, the workspace, GLOBAL, the file buttons, Select VST3,
// then the menu.
constexpr int tabsFocusOrder { 1 };
constexpr int pageFocusOrder { 2 };
constexpr int workspaceFocusOrder { 3 };
constexpr int globalFocusOrder { 4 };
constexpr int saveFocusOrder { 5 };
constexpr int saveAsFocusOrder { 6 };
constexpr int newFocusOrder { 7 };
constexpr int selectPluginFocusOrder { 8 };
constexpr int menuFocusOrder { 9 };

// A canvas that overflows the client by this much or less at the minimum scale uses the fit scale. Rounding of the
// window size then does not add a scroll bar.
constexpr int overflowTolerance { 1 };

const juce::String unsavedMarker { " *" };
const juce::String openCommandText { "Open" };

// The preset name keeps this width in one row. A narrower top bar moves the name and the file buttons to a second row.
constexpr int presetNameMinWidth { tokens::size::controlColumn };

// Mirrors ActionButton::preferredWidth and TabButton::preferredWidth for a density that the buttons do not show yet.
int buttonWidth(const juce::String& label, bool compact, int padding)
{
    const auto& role = compact ? tokens::type::compactButton : tokens::type::button;
    return static_cast<int>(std::ceil(textWidth(label, role))) + padding * 2;
}

// The tabs and the top bar buttons use md padding at the normal width, so the full bar fits beside the wordmark at
// 1024 px. The compact bar uses sm for the buttons.
constexpr int tabPadding { tokens::space::md };

int buttonPadding(bool compact)
{
    return compact ? tokens::space::sm : tokens::space::md;
}

// The gap between the preset group and the VST3 badge.
int groupGap(bool compact)
{
    return compact ? tokens::space::sm : tokens::space::lg;
}

// The wordmark and the space after it.
int wordmarkSpan(bool compact)
{
    return static_cast<int>(std::ceil(textWidth("SOLSTICE", tokens::type::wordmark)))
         + (compact ? tokens::space::lg : tokens::space::xl);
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

// The name line keeps the unsaved marker visible: a long name gets an ellipsis, and the marker follows it.
class AppShell::PresetName final : public juce::Component
{
public:
    PresetName()
    {
        setInterceptsMouseClicks(false, false);
    }

    void setDocument(const juce::String& name, bool unsaved)
    {
        name_ = name;
        unsaved_ = unsaved;
        setTitle(text());
        repaint();
    }

    juce::String text() const
    {
        return unsaved_ ? name_ + unsavedMarker : name_;
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        const auto& role = tokens::type::itemTitle;
        const auto marker = unsaved_ ? static_cast<int>(std::ceil(textWidth(unsavedMarker, role))) : 0;
        const auto name = juce::jmin(area.getWidth() - marker, static_cast<int>(std::ceil(textWidth(name_, role))));
        drawText(graphics, name_, area.removeFromLeft(name), role);
        if (unsaved_)
            drawText(graphics, unsavedMarker, area.removeFromLeft(marker), role);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::String name_;
    bool unsaved_ { false };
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
        all.erase(std::remove_if(all.begin(), all.end(),
                                 [this](const juce::Component* component) { return shell_.isUnselectedTab(component); }),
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
            current = &shell_.tabButton(shell_.selectedTab_);

        const auto found = std::find(all.begin(), all.end(), current);
        if (found == all.end())
            return all.front();

        const auto count = static_cast<int>(all.size());
        const auto index = static_cast<int>(found - all.begin());
        return all[static_cast<std::size_t>(((index + direction) % count + count) % count)];
    }

    AppShell& shell_;
};

AppShell::AppShell()
    : canvas_(std::make_unique<Canvas>(*this)),
      presetName_(std::make_unique<PresetName>())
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
    auto& canvas = *canvas_;

    tabs_.setTitle("Editor pages");
    tabs_.setExplicitFocusOrder(tabsFocusOrder);
    for (const auto tab : editorTabs)
    {
        auto& button = tabButton(tab);
        button.setEventCallback([this, tab](const ItemEvent&)
        {
            if (tabCallback_)
                tabCallback_(tab);
        });
        tabs_.addAndMakeVisible(button);
    }
    canvas.addChildComponent(tabs_);

    global_.setExplicitFocusOrder(globalFocusOrder);
    global_.setTooltip("Open the global preset settings");
    global_.onClick = [this]
    {
        if (globalCallback_)
            globalCallback_();
    };
    canvas.addChildComponent(global_);

    canvas.addChildComponent(*presetName_);
    const std::array<std::tuple<ActionButton*, DocumentCommand, int, const char*>, 3> fileButtons {
        std::tuple { &save_, DocumentCommand::Save, saveFocusOrder, "Save the changes to this preset file" },
        std::tuple { &saveAs_, DocumentCommand::SaveAs, saveAsFocusOrder, "Save a copy of this preset" },
        std::tuple { &new_, DocumentCommand::New, newFocusOrder, "Start a new preset" },
    };
    for (const auto& [button, command, order, tooltip] : fileButtons)
    {
        button->setExplicitFocusOrder(order);
        button->setTooltip(tooltip);
        button->onClick = [this, command = command] { sendDocument(command); };
        canvas.addChildComponent(*button);
    }

    IconButtonModel menuModel;
    menuModel.id = "menu";
    menuModel.label = "Menu";
    menuModel.icon = Icon::Menu;
    menu_.setModel(menuModel);
    menu_.setExplicitFocusOrder(menuFocusOrder);
    menu_.setEventCallback([this](const ItemEvent&) { menu().showMenuAsync(popupMenuOptions(menu_)); });
    canvas.addChildComponent(menu_);

    canvas.addChildComponent(hostBadge_);
    selectPlugin_.setExplicitFocusOrder(selectPluginFocusOrder);
    selectPlugin_.setTooltip("Select the VST3 plugin bundle");
    selectPlugin_.onClick = [this]
    {
        if (selectPluginCallback_)
            selectPluginCallback_();
    };
    canvas.addChildComponent(selectPlugin_);

    updateTabs();
    updateHostStatus();
    updateDocument();
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

AppShell::~AppShell()
{
    juce::Desktop::getInstance().removeFocusChangeListener(this);

    for (auto* owned : { modal_.getComponent(), page_.getComponent(), workspace_.getComponent() })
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

    // The modal stays above a new page.
    if (modal_ != nullptr)
        modal_->toFront(false);

    layoutCanvas();
    repaint();

    // A focused control that leaves the canvas gives the focus to the tab of the page that replaces it.
    if (focusLeaves && navigationVisible_)
    {
        tabButton(selectedTab_).grabKeyboardFocus();
        setFocusedControl(&tabButton(selectedTab_));
    }
}

juce::Rectangle<int> AppShell::pageBounds(bool withWorkspace) const
{
    const auto area = canvas_->getLocalBounds().withTrimmedTop(topBarHeight(canvas_->getWidth()));
    return withWorkspace ? area.withHeight(juce::jmin(area.getHeight(), tokens::canvas::topPanel.height)) : area;
}

int AppShell::topBarHeight(int width) const
{
    return navigationVisible_ && !fitsOneRow(width) ? barRowHeight() * 2 : barRowHeight();
}

int AppShell::barRowHeight() const noexcept
{
    return fixedCanvas_ ? tokens::editor::topBarHeight : tokens::size::topBarHeight;
}

bool AppShell::isCompactBar(int width) const noexcept
{
    return fixedCanvas_ || width < tokens::size::workflowNarrowWidth;
}

void AppShell::setFixedCanvas(bool fixed)
{
    fixedCanvas_ = fixed;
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
    menu_.setVisible(visible);
    updateHostStatus();
    updateDocument();

    // The opener is hidden now, so the modal closes without a focus return to the top bar.
    if (!visible)
        closeModal();

    resized();
    repaint();
}

void AppShell::setSelectedTab(EditorTab tab)
{
    selectedTab_ = tab;
    updateTabs();
}

void AppShell::setTabCallback(std::function<void(EditorTab)> callback)
{
    tabCallback_ = std::move(callback);
}

void AppShell::setGlobalCallback(std::function<void()> callback)
{
    globalCallback_ = std::move(callback);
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

juce::Component& AppShell::presetName() noexcept
{
    return *presetName_;
}

juce::PopupMenu AppShell::menu()
{
    juce::PopupMenu result;
    result.addItem(openCommandText, [this] { sendDocument(DocumentCommand::Open); });
    return result;
}

void AppShell::sendDocument(DocumentCommand command)
{
    if (documentCallback_)
        documentCallback_(command);
}

void AppShell::updateDocument()
{
    presetName_->setDocument(document_.name, document_.unsaved);
    presetName_->setVisible(navigationVisible_);
    save_.setVisible(navigationVisible_ && document_.unsaved && document_.canSave);
    saveAs_.setVisible(navigationVisible_);
    new_.setVisible(navigationVisible_);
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
    return tabButtons_[static_cast<std::size_t>(tab)];
}

void AppShell::showModal(juce::Component* modal, juce::Component* opener)
{
    if (modal == nullptr)
        return;

    // A replaced modal keeps the first opener, so focus goes back to the control in the page or the top bar.
    if (modal_ == nullptr)
        opener_ = opener != nullptr ? opener : juce::Component::getCurrentlyFocusedComponent();
    else if (modal_.getComponent() != modal)
        canvas_->removeChildComponent(modal_.getComponent());

    modal_ = modal;
    canvas_->addAndMakeVisible(modal);
    modal->setBounds(canvas_->getLocalBounds());
    modal->toFront(false);
    auto* focus = modal->createKeyboardFocusTraverser()->getDefaultComponent(modal);
    if (focus == nullptr)
        focus = modal;
    focus->grabKeyboardFocus();
    setFocusedControl(focus);
    repaint();
}

void AppShell::closeModal()
{
    if (modal_ == nullptr)
        return;

    canvas_->removeChildComponent(modal_.getComponent());
    modal_ = nullptr;

    if (opener_ != nullptr && opener_->isVisible())
    {
        if (opener_->isShowing())
            opener_->grabKeyboardFocus();
        setFocusedControl(opener_.getComponent());
    }

    opener_ = nullptr;
    repaint();
}

void AppShell::paint(juce::Graphics& graphics)
{
    // The space around a centered canvas shows the window token.
    graphics.fillAll(colour(tokens::colour::window));
}

void AppShell::paintCanvas(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    const auto width = canvas_->getWidth();
    const auto topBar = canvas_->getLocalBounds().removeFromTop(topBarHeight(width));
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(topBar);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(topBar.withTop(topBar.getBottom() - static_cast<int>(tokens::size::hairline)));

    const auto text = topBar.withHeight(barRowHeight()).reduced(tokens::space::lg, 0);
    if (wordmarkVisible_)
        drawText(graphics, "SOLSTICE", text, tokens::type::wordmark);

    // The tabs name the page when they show. The page name is then not drawn a second time.
    if (!navigationVisible_)
        drawText(graphics, pageName_, text, tokens::type::pageName, juce::Justification::centredRight);
}

void AppShell::paintFocusRing(juce::Graphics& graphics)
{
    // The canvas draws one focus ring so every nested control uses the same token. The ring scales with the canvas.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    auto& canvas = *canvas_;

    if (focused == nullptr || !canvas.isParentOf(focused) || !focused->isShowing())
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
        used += buttonWidth(editorTabName(tab), compact, tabPadding);

    for (const auto* label : { "GLOBAL", "SAVE", "SAVE AS", "NEW" })
        used += tokens::space::sm + buttonWidth(label, compact, padding);

    used += tokens::space::sm + presetNameMinWidth;
    used += groupGap(compact) + hostBadge_.preferredWidth();
    if (hostStatus_.state == HostState::Error)
        used += tokens::space::sm + buttonWidth("Select VST3", compact, padding);
    used += tokens::space::sm + (compact ? tokens::size::compactControlHeight : tokens::size::controlHeight);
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
    const auto width = static_cast<double>(tokens::canvas::width);
    const auto height = static_cast<double>(tokens::canvas::height);
    auto scale = juce::jmin(client.getWidth() / width, client.getHeight() / height);

    // A client too small for the minimum scale keeps that scale. The canvas then scrolls on the axis that overflows.
    const auto minimumWidth = juce::roundToInt(width * minimumScale_);
    const auto minimumHeight = juce::roundToInt(height * minimumScale_);
    if (scale < minimumScale_
        && (minimumWidth > client.getWidth() + overflowTolerance || minimumHeight > client.getHeight() + overflowTolerance))
        scale = minimumScale_;

    scale_ = scale;
    canvas_->setBounds(canvasRectangle(tokens::canvas::client));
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
    const auto area = canvas_->getLocalBounds();
    const auto canvasWidth = area.getWidth();

    // Pages receive space below the top bar and never draw window chrome. A workspace takes the area under the
    // top panel of an editor page.
    if (page_ != nullptr)
        page_->setBounds(pageBounds(workspace_ != nullptr));

    if (workspace_ != nullptr)
        workspace_->setBounds(pageBounds().withTrimmedTop(pageBounds(true).getHeight()));

    if (modal_ != nullptr)
        modal_->setBounds(area);

    // The fixed canvas and a flow shell below the narrow breakpoint use compact top bar buttons.
    const auto compact = isCompactBar(canvasWidth);
    if (compact != compactBar_)
    {
        compactBar_ = compact;
        for (auto* button : { &global_, &save_, &saveAs_, &new_, &selectPlugin_ })
            button->setCompact(compact);
        auto menuModel = menu_.model();
        menuModel.compact = compact;
        menu_.setModel(menuModel);
        updateTabs();
    }

    const auto oneRow = fitsOneRow(canvasWidth);
    const auto rowHeight = barRowHeight();
    auto bar = area.withHeight(rowHeight).reduced(tokens::space::lg, 0);
    const auto height = compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
    const auto controlTop = (rowHeight - height) / 2;
    const auto padding = buttonPadding(compact);

    // The right side fills from the right edge: the menu, Select VST3, then the VST3 badge.
    const auto menuSize = menu_.preferredSize();
    menu_.setBounds(bar.removeFromRight(menuSize).getX(), (rowHeight - menuSize) / 2, menuSize, menuSize);
    bar.removeFromRight(tokens::space::sm);
    if (hostStatus_.state == HostState::Error)
    {
        const auto width = selectPlugin_.preferredWidth(padding);
        selectPlugin_.setBounds(bar.removeFromRight(width).getX(), controlTop, width, height);
        bar.removeFromRight(tokens::space::sm);
    }
    const auto badgeWidth = hostBadge_.preferredWidth();
    hostBadge_.setBounds(bar.removeFromRight(badgeWidth).withSizeKeepingCentre(badgeWidth, tokens::type::detail.lineHeight));
    bar.removeFromRight(groupGap(compact));

    // The file buttons fill from the right of their row: NEW, SAVE AS, then SAVE. The preset name takes the rest.
    auto fileRow = oneRow ? bar : area.withTrimmedTop(rowHeight).withHeight(rowHeight).reduced(tokens::space::lg, 0);
    const auto fileTop = fileRow.getY() + controlTop;
    for (auto* button : { &new_, &saveAs_, &save_ })
    {
        if (!button->isVisible())
            continue;

        const auto width = button->preferredWidth(padding);
        button->setBounds(fileRow.removeFromRight(width).getX(), fileTop, width, height);
        fileRow.removeFromRight(tokens::space::sm);
    }

    auto tabsWidth = 0;
    for (const auto tab : editorTabs)
    {
        auto& button = tabButton(tab);
        const auto width = button.preferredWidth(tabPadding);
        button.setBounds(tabsWidth, 0, width, height);
        tabsWidth += width;
    }
    const auto globalWidth = global_.preferredWidth(padding);

    // fitsOneRow counts the wordmark. In two rows, the shell hides the wordmark only if the first row does not fit
    // beside it. The navigation then starts at the left margin.
    wordmarkVisible_ = !navigationVisible_ || oneRow
                    || bar.getX() + wordmarkSpan(compact) + tabsWidth + tokens::space::sm + globalWidth <= bar.getRight();

    tabs_.setBounds(bar.getX() + (wordmarkVisible_ ? wordmarkSpan(compact) : 0), controlTop, tabsWidth, height);
    global_.setBounds(tabs_.getRight() + tokens::space::sm, controlTop, globalWidth, height);

    const auto nameLeft = oneRow ? global_.getRight() + tokens::space::sm : fileRow.getX();
    const auto nameArea = juce::Rectangle<int>(nameLeft, fileRow.getY(), juce::jmax(0, fileRow.getRight() - nameLeft), rowHeight);
    presetName_->setBounds(nameArea.withSizeKeepingCentre(nameArea.getWidth(), tokens::type::itemTitle.lineHeight));
}

std::unique_ptr<juce::ComponentTraverser> AppShell::createKeyboardFocusTraverser()
{
    return std::make_unique<Traverser>(*this);
}

void AppShell::globalFocusChanged(juce::Component* focused)
{
    setFocusedControl(focused);
}

void AppShell::updateTabs()
{
    for (const auto tab : editorTabs)
    {
        TabModel model;
        model.id = editorTabId(tab);
        model.label = editorTabName(tab);
        model.selected = tab == selectedTab_;
        model.compact = compactBar_;
        tabButton(tab).setModel(model);
    }
}

void AppShell::updateHostStatus()
{
    hostBadge_.setStatus(hostStatus_.text, hostStatusTone(hostStatus_.state));
    hostBadge_.setTooltip(hostStatus_.detail);
    hostBadge_.setVisible(navigationVisible_);
    selectPlugin_.setVisible(navigationVisible_ && hostStatus_.state == HostState::Error);
}

bool AppShell::isUnselectedTab(const juce::Component* component) const
{
    for (const auto tab : editorTabs)
        if (component == &tabButtons_[static_cast<std::size_t>(tab)])
            return tab != selectedTab_;

    return false;
}
} // namespace solstice::ui
