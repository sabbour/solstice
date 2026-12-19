#pragma once

#include "GallerySection.h"
#include "shell/AppShell.h"

#include <memory>
#include <vector>

namespace solstice::gallery::editor
{
/**
 * One preview state of the PERFORM page from docs/design/performance-layers.md. The preview shows the layout and the
 * control states before the production page uses PerformanceConfig. Any thread can read it.
 */
enum class PerformanceView
{
    Multi,    // all modules on, Layer 1 selected, Audio Effects in Multi with Reverb held
    Single,   // Layer 2 edited and selected, Audio Effects in Single with Filter selected and Reverb still held
    Collapsed // Arpeggiator collapsed and playing, Smart Chords and Audio Effects off and dimmed
};

/** One snapshot stem and its view. */
struct PerformanceViewEntry
{
    const char* name;
    PerformanceView view;
};

/** Returns the preview states in snapshot order. Static data. Call it on the JUCE message thread. */
const std::vector<PerformanceViewEntry>& performanceViews();

/**
 * A fixed canvas AppShell that shows the PERFORM page preview in one state. The fixture owns the shell and the page.
 * Construct and use it on the JUCE message thread. It writes no disk state. Allocation can throw an exception.
 */
class PerformanceFixture final : public GallerySection
{
public:
    explicit PerformanceFixture(PerformanceView view);
    /** Removes the page from the shell before the page is deleted. */
    ~PerformanceFixture() override;

    /** Returns the shell. The fixture owns it. */
    ui::AppShell& shell() noexcept { return shell_; }

    /** Returns the canvas height for a width. */
    int heightForWidth(int width) override;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    class Page;

    ui::AppShell shell_;
    std::unique_ptr<Page> page_;
};
} // namespace solstice::gallery::editor
