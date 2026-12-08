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

private:
    juce::Component& content_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DesktopTestWindow)
};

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
