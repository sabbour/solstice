#pragma once

#include "GallerySection.h"
#include "panels/PerformancePanel.h"
#include "panels/SeaboardPage.h"
#include "shell/AppShell.h"

#include <memory>
#include <vector>

namespace solstice::gallery::editor
{
/**
 * One state of the SEABOARD tab with its PERFORM view, from docs/design/performance-layers.md. The paired states use
 * the production SeaboardPage and PerformancePanel. The compact state is a navigation preview only. Any thread can
 * read it.
 */
enum class PerformanceView
{
    Seaboard,  // the instrument with the Seaboard and Perform switch
    Multi,     // all modules on, Layer 1 selected, Audio Effects in Multi with Reverb held
    Routes,    // Layer 1 on a long accent with two routes from Multi-mod 1
    Single,    // Layer 2 edited and selected, Audio Effects in Single with Filter selected and Reverb still held
    Collapsed, // Arpeggiator collapsed and playing, Smart Chords and Audio Effects off and dimmed
    Compact,   // preview: the instrument with one compact performance strip under the body
    QuarterTones, // Multi with Quarter tones on: the piano shows its +50 cent row, and A3 sounds with its raised neighbour
    Maqam,        // Multi with Maqam, Rast (Upper Rast), and C: E and B show -50 cents, and A2, A3, and E4 sound
    SeaboardTuning, // the instrument in C Rast with the switch and the Tuning button
    PerformTuning   // Maqam with the Tuning button beside the switch
};

/** One snapshot stem and its view. */
struct PerformanceViewEntry
{
    const char* name;
    PerformanceView view;
};

/** Returns the states in snapshot order. Static data. Call it on the JUCE message thread. */
const std::vector<PerformanceViewEntry>& performanceViews();

/**
 * A fixed canvas AppShell that shows one state of the SEABOARD tab. The fixture owns the shell and the pages.
 * Construct and use it on the JUCE message thread. It writes no disk state. Allocation can throw an exception.
 */
class PerformanceFixture final : public GallerySection
{
public:
    explicit PerformanceFixture(PerformanceView view);
    /** Removes the page from the shell before the pages are deleted. */
    ~PerformanceFixture() override;

    /** Returns the shell. The fixture owns it. */
    ui::AppShell& shell() noexcept { return shell_; }
    /** Returns the PERFORM view. The fixture owns it. */
    ui::PerformancePanel& perform() noexcept { return perform_; }

    /** Returns the canvas height for a width. */
    int heightForWidth(int width) override;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    class CompactStrip;

    ui::AppShell shell_;
    ui::SeaboardPage seaboard_;
    ui::PerformancePanel perform_;
    std::unique_ptr<CompactStrip> strip_;
};
} // namespace solstice::gallery::editor
