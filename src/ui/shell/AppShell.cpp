#include "shell/AppShell.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
// The top bar keeps this Tab order: the selected tab, the page, the GLOBAL button, then Select VST3.
constexpr int tabsFocusOrder { 1 };
constexpr int pageFocusOrder { 2 };
constexpr int globalFocusOrder { 3 };
constexpr int selectPluginFocusOrder { 4 };

juce::String tabId(EditorTab tab)
{
    return "tab." + editorTabName(tab).toLowerCase();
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
{
    setLookAndFeel(&lookAndFeel_);
    setTitle("Solstice");
    setOpaque(true);
    // The shell is the focus container, so its traverser sets the Tab order of the top bar and the page.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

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
    addChildComponent(tabs_);

    global_.setExplicitFocusOrder(globalFocusOrder);
    global_.setTooltip("Open the global preset settings");
    global_.onClick = [this]
    {
        if (globalCallback_)
            globalCallback_();
    };
    addChildComponent(global_);

    unsavedBadge_.setStatus("Unsaved", StatusTone::Warning);
    addChildComponent(unsavedBadge_);

    addChildComponent(hostBadge_);
    selectPlugin_.setExplicitFocusOrder(selectPluginFocusOrder);
    selectPlugin_.setTooltip("Select the VST3 plugin bundle");
    selectPlugin_.onClick = [this]
    {
        if (selectPluginCallback_)
            selectPluginCallback_();
    };
    addChildComponent(selectPlugin_);

    updateTabs();
    updateHostStatus();
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

AppShell::~AppShell()
{
    juce::Desktop::getInstance().removeFocusChangeListener(this);

    if (modal_ != nullptr)
        removeChildComponent(modal_.getComponent());

    if (page_ != nullptr)
        removeChildComponent(page_.getComponent());

    setLookAndFeel(nullptr);
}

void AppShell::setPage(juce::Component* page, juce::String pageName)
{
    if (page_ != nullptr && page_.getComponent() != page)
        removeChildComponent(page_.getComponent());

    page_ = page;
    pageName_ = std::move(pageName);
    setDescription(pageName_);

    if (page != nullptr)
    {
        page->setExplicitFocusOrder(pageFocusOrder);
        addAndMakeVisible(page);
        // The modal stays above a new page.
        if (modal_ != nullptr)
            modal_->toFront(false);
    }

    resized();
    repaint();
}

juce::Rectangle<int> AppShell::pageBounds() const
{
    return getLocalBounds().withTrimmedTop(tokens::size::topBarHeight);
}

void AppShell::setNavigationVisible(bool visible)
{
    navigationVisible_ = visible;
    tabs_.setVisible(visible);
    global_.setVisible(visible);
    unsavedBadge_.setVisible(visible && unsaved_);
    updateHostStatus();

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

void AppShell::setUnsaved(bool unsaved)
{
    unsaved_ = unsaved;
    unsavedBadge_.setVisible(navigationVisible_ && unsaved_);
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
        removeChildComponent(modal_.getComponent());

    modal_ = modal;
    addAndMakeVisible(modal);
    modal->setBounds(getLocalBounds());
    modal->toFront(false);
    modal->grabKeyboardFocus();
    repaint();
}

void AppShell::closeModal()
{
    if (modal_ == nullptr)
        return;

    removeChildComponent(modal_.getComponent());
    modal_ = nullptr;

    if (opener_ != nullptr && opener_->isShowing())
        opener_->grabKeyboardFocus();

    opener_ = nullptr;
    repaint();
}

void AppShell::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    const auto topBar = getLocalBounds().removeFromTop(tokens::size::topBarHeight);
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(topBar);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(topBar.withTop(topBar.getBottom() - static_cast<int>(tokens::size::hairline)));

    const auto text = topBar.reduced(tokens::space::lg, 0);
    if (wordmarkVisible_)
        drawText(graphics, "SOLSTICE", text, tokens::type::wordmark);

    // The tabs name the page when they show. The page name is then not drawn a second time.
    if (!navigationVisible_)
        drawText(graphics, pageName_, text, tokens::type::pageName, juce::Justification::centredRight);
}

void AppShell::paintOverChildren(juce::Graphics& graphics)
{
    // The shell draws one focus ring so every nested control uses the same token.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused == nullptr || !isParentOf(focused) || !focused->isShowing())
        return;

    // A control in a viewport can scroll out of view. Its ring must not cover the top bar or a tile outside the viewport.
    for (auto* viewport = focused->findParentComponentOfClass<juce::Viewport>(); viewport != nullptr && isParentOf(viewport);
         viewport = viewport->findParentComponentOfClass<juce::Viewport>())
        graphics.reduceClipRegion(getLocalArea(viewport, viewport->getLocalBounds()));

    drawFocusRing(graphics,
                  getLocalArea(focused, focused->getLocalBounds()).toFloat(),
                  hasRoundFocusRing(*focused));
}

void AppShell::resized()
{
    // Pages receive space below the top bar and never draw window chrome.
    if (page_ != nullptr)
        page_->setBounds(pageBounds());

    if (modal_ != nullptr)
        modal_->setBounds(getLocalBounds());

    // Below the narrow breakpoint the tabs and GLOBAL are compact, so the top bar fits at the minimum editor width.
    const auto compact = getWidth() < tokens::size::editorNarrowWidth;
    if (compact != compactBar_)
    {
        compactBar_ = compact;
        global_.setCompact(compact);
        selectPlugin_.setCompact(compact);
        updateTabs();
    }

    auto bar = getLocalBounds().removeFromTop(tokens::size::topBarHeight).reduced(tokens::space::lg, 0);
    const auto height = compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
    const auto controlTop = (tokens::size::topBarHeight - height) / 2;
    const auto padding = compact ? tokens::space::sm : tokens::space::lg;
    const auto placeBadge = [&bar](StatusBadge& badge)
    {
        const auto width = badge.preferredWidth();
        badge.setBounds(bar.removeFromRight(width).withSizeKeepingCentre(width, tokens::type::detail.lineHeight));
    };

    // The right side fills from the right edge: Select VST3, the VST3 badge, then the unsaved marker.
    // The unsaved marker keeps its space while it is hidden, so an edit does not move the other items.
    if (hostStatus_.state == HostState::Error)
    {
        const auto width = selectPlugin_.preferredWidth(padding);
        selectPlugin_.setBounds(bar.removeFromRight(width).getX(), controlTop, width, height);
        bar.removeFromRight(tokens::space::sm);
    }
    placeBadge(hostBadge_);
    bar.removeFromRight(padding);
    placeBadge(unsavedBadge_);
    bar.removeFromRight(tokens::space::sm);

    auto tabsWidth = 0;
    for (const auto tab : editorTabs)
    {
        auto& button = tabButton(tab);
        button.setBounds(tabsWidth, 0, button.preferredWidth(), height);
        tabsWidth += button.preferredWidth();
    }
    const auto globalWidth = global_.preferredWidth(padding);

    // If the navigation does not fit beside the wordmark, the shell hides the wordmark. The navigation then starts at the left margin.
    const auto wordmarkWidth = static_cast<int>(std::ceil(textWidth("SOLSTICE", tokens::type::wordmark)))
                             + (compact ? tokens::space::lg : tokens::space::xl);
    wordmarkVisible_ = !navigationVisible_ || wordmarkWidth + tabsWidth + tokens::space::sm + globalWidth <= bar.getWidth();

    tabs_.setBounds(bar.getX() + (wordmarkVisible_ ? wordmarkWidth : 0), controlTop, tabsWidth, height);
    global_.setBounds(tabs_.getRight() + tokens::space::sm, controlTop, globalWidth, height);
}
std::unique_ptr<juce::ComponentTraverser> AppShell::createKeyboardFocusTraverser()
{
    return std::make_unique<Traverser>(*this);
}

void AppShell::globalFocusChanged(juce::Component* focused)
{
    // juce::Viewport does not follow the keyboard focus. The shell scrolls each enclosing viewport, so Tab never
    // moves to a control that the user cannot see. The inner viewport scrolls first.
    if (focused != nullptr && isParentOf(focused))
        for (auto* viewport = focused->findParentComponentOfClass<juce::Viewport>(); viewport != nullptr && isParentOf(viewport);
             viewport = viewport->findParentComponentOfClass<juce::Viewport>())
            scrollIntoView(*viewport, *focused);

    repaint();
}

void AppShell::updateTabs()
{
    for (const auto tab : editorTabs)
    {
        TabModel model;
        model.id = tabId(tab);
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
