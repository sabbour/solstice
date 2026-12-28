#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace solstice::test
{
/** Desktop integration tests run only when SOLSTICE_DESKTOP_TESTS=1. */
inline bool desktopTestsEnabled()
{
    return juce::SystemStats::getEnvironmentVariable("SOLSTICE_DESKTOP_TESTS", {}) == "1";
}

/** Real cursor cases need SOLSTICE_DESKTOP_TESTS=1 and SOLSTICE_NATIVE_POINTER_TESTS=1. */
inline bool nativePointerTestsEnabled()
{
    return desktopTestsEnabled()
        && juce::SystemStats::getEnvironmentVariable("SOLSTICE_NATIVE_POINTER_TESTS", {}) == "1";
}

/**
 * A top-level component for desktop integration tests. The owner must enable
 * SOLSTICE_DESKTOP_TESTS before construction. Construct and destroy it on the
 * JUCE message thread. It owns its native peer and never fails.
 */
class DesktopTestWindow final
{
public:
    explicit DesktopTestWindow(juce::Component& content)
        : content_(content)
    {
        content_.addToDesktop(0);
        content_.setVisible(true);
    }

    ~DesktopTestWindow() { content_.removeFromDesktop(); }

    /** Brings the native window to the front. Call it on the JUCE message thread. */
    void activate() { content_.toFront(true); }

private:
    juce::Component& content_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DesktopTestWindow)
};

/**
 * A desktop peer without a native window. A native hit test depends on the
 * other windows on the screen. This peer contains each point in its bounds.
 * A focused peer lets a component take the keyboard focus without a native
 * window. PointerHost creates and owns it.
 */
class TestPeer final : public juce::ComponentPeer
{
public:
    TestPeer(juce::Component& component, int styleFlags, bool focused = false)
        : juce::ComponentPeer(component, styleFlags), focused_(focused)
    {
    }

    void* getNativeHandle() const override { return nullptr; }
    void setVisible(bool) override {}
    void setTitle(const juce::String&) override {}
    void setBounds(const juce::Rectangle<int>& bounds, bool) override { bounds_ = bounds; }
    juce::Rectangle<int> getBounds() const override { return bounds_; }
    juce::Point<float> localToGlobal(juce::Point<float> point) override { return point + bounds_.getPosition().toFloat(); }
    juce::Point<float> globalToLocal(juce::Point<float> point) override { return point - bounds_.getPosition().toFloat(); }
    void setMinimised(bool) override {}
    bool isMinimised() const override { return false; }
    bool isShowing() const override { return true; }
    void setFullScreen(bool) override {}
    bool isFullScreen() const override { return false; }
    void setIcon(const juce::Image&) override {}
    bool contains(juce::Point<int> point, bool) const override { return bounds_.withZeroOrigin().contains(point); }
    OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }
    juce::BorderSize<int> getFrameSize() const override { return {}; }
    bool setAlwaysOnTop(bool) override { return false; }
    void toFront(bool) override {}
    void toBehind(juce::ComponentPeer*) override {}
    bool isFocused() const override { return focused_; }
    void grabFocus() override {}
    /** Changes whether the peer accepts keyboard focus. Call it on the JUCE message thread. */
    void setFocused(bool focused) { focused_ = focused; }
    void repaint(const juce::Rectangle<int>&) override {}
    void performAnyPendingRepaintsNow() override {}
    void setAlpha(float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return {}; }

private:
    void textInputRequired(juce::Point<int>, juce::TextInputTarget&) override {}

    juce::Rectangle<int> bounds_;
    bool focused_;
};

/**
 * Holds a component on a TestPeer and sends left-button events through JUCE
 * to its mouse listeners. With focused set, its peer reports the keyboard
 * focus. The owner must enable SOLSTICE_DESKTOP_TESTS before construction. The content must stay alive until this host is destroyed.
 * Construct, use, and destroy it on the JUCE message thread.
 */
class PointerHost final : public juce::Component
{
public:
    explicit PointerHost(juce::Component& content, bool focused = false) : content_(content), focused_(focused)
    {
        setBounds(content.getLocalBounds());
        addAndMakeVisible(content);
        setVisible(true);
        addToDesktop(0);
    }

    ~PointerHost() override
    {
        removeFromDesktop();
        removeChildComponent(&content_);
    }

    juce::ComponentPeer* createNewPeer(int styleFlags, void*) override { return new TestPeer(*this, styleFlags, focused_); }

    /**
     * Changes whether the peer accepts focus and sends a loss when it becomes inactive.
     * Returns false without a peer. Call it on the JUCE message thread.
     */
    bool setFocused(bool focused)
    {
        auto* peer = dynamic_cast<TestPeer*>(getPeer());
        if (peer == nullptr)
            return false;
        if (focused_ && !focused)
            peer->handleFocusLoss();
        focused_ = focused;
        peer->setFocused(focused);
        return true;
    }

    /** Sends one event at a point of the target. Returns false if the host has no peer. */
    bool send(juce::Component& target, juce::Point<float> point, bool down)
    {
        auto* peer = getPeer();
        if (peer == nullptr)
            return false;
        // A second press 1 s after the first one is not a double-click.
        time_ += 1000;
        peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, getLocalPoint(&target, point),
                               down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
                               juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                               time_);
        return true;
    }

    /** Sends one key press through the peer to the focused component. Returns false if the host has no peer. */
    bool pressKey(const juce::KeyPress& key)
    {
        auto* peer = getPeer();
        if (peer == nullptr)
            return false;
        peer->handleKeyPress(key);
        return true;
    }

    /** Sends one event of a touch source at a point of the target. Returns false if the host has no peer. */
    bool touch(juce::Component& target, juce::Point<float> point, bool down, int index)
    {
        auto* peer = getPeer();
        if (peer == nullptr)
            return false;
        time_ += 10;
        peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::touch, getLocalPoint(&target, point),
                               down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
                               0.5f, juce::MouseInputSource::defaultOrientation, time_, {}, index);
        return true;
    }

private:
    juce::Component& content_;
    bool focused_;
    juce::int64 time_ { juce::Time::currentTimeMillis() };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PointerHost)
};

/** Gives the keyboard focus to a component on a focused PointerHost. Call it on the JUCE message thread. */
inline void focus(juce::Component& component)
{
    component.grabKeyboardFocus();
}

/** Returns the component with the keyboard focus, or null. Call it on the JUCE message thread. */
inline juce::Component* focusedComponent()
{
    return juce::Component::getCurrentlyFocusedComponent();
}

/** Creates distinct synthetic touch sources. Returns none unless desktop tests are enabled. */
inline std::vector<juce::MouseInputSource> touchSources(int count)
{
    if (!desktopTestsEnabled())
        return {};

    juce::Component content;
    content.setSize(10, 10);
    DesktopTestWindow window(content);
    if (auto* peer = content.getPeer())
        for (int index = 0; index < count; ++index)
            peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::touch, {}, {},
                                   juce::MouseInputSource::defaultPressure,
                                   juce::MouseInputSource::defaultOrientation,
                                   juce::Time::currentTimeMillis(), {}, index);

    std::vector<juce::MouseInputSource> touches(static_cast<std::size_t>(count),
                                                juce::Desktop::getInstance().getMainMouseSource());
    auto found = 0;
    for (const auto& source : juce::Desktop::getInstance().getMouseSources())
        if (source.isTouch() && source.getIndex() < count)
        {
            touches[static_cast<std::size_t>(source.getIndex())] = source;
            ++found;
        }
    return found == count ? touches : std::vector<juce::MouseInputSource> {};
}
} // namespace solstice::test
