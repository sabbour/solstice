#pragma once

#include "components/HelpModel.h"
#include "components/Knob.h"
#include "panels/LowerWorkspace.h"
#include "shell/AppShell.h"

#include <vector>

namespace solstice::gallery::editor
{
/** One canvas state of #63 Slice B. */
enum class HelpFixtureView
{
    Control,  // the pointer on a knob: control help in the Info panel and the tooltip after the delay
    PageTopic // F1 with no target: the SYNTH page topic pinned in the Info panel
};

/** One snapshot stem and its view. */
struct HelpViewEntry
{
    const char* name;
    HelpFixtureView view;
};

/** Returns the Slice B canvas states in snapshot order. Static data. Call it on the JUCE message thread. */
const std::vector<HelpViewEntry>& helpViews();

/** Returns the fixture help of the knob: a title, a value, a summary, a detail, and a range. */
ui::HelpModel helpFixtureModel();

/**
 * A knob with a fixed help model. The probe owns the knob. The knob fills
 * the probe. Construct and use it on the JUCE message thread.
 */
class HelpProbe final : public juce::Component, public ui::SettableHelpTarget
{
public:
    HelpProbe();

    /** Returns the knob. The probe owns it. */
    ui::Knob& knob() noexcept { return knob_; }
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    ui::Knob knob_;
};

/**
 * A fixed canvas AppShell that shows one Slice B view at a scale. The page
 * holds one HelpProbe at the Filter 2 Cut position, and the lower workspace
 * shows under it. The shell has the page help of the app for SYNTH. The
 * fixture owns the shell, the page, the probe, and the workspace. Construct
 * and use it on the JUCE message thread. It writes no disk state.
 * Allocation can throw an exception.
 */
class HelpFixture final
{
public:
    /** Shows the view on a client of the canvas size times the scale. */
    HelpFixture(HelpFixtureView view, double scale);
    /** Removes the page from the shell. */
    ~HelpFixture();

    HelpFixture(const HelpFixture&) = delete;
    HelpFixture& operator=(const HelpFixture&) = delete;

    /** Returns the shell. The fixture owns it. */
    ui::AppShell& shell() noexcept { return shell_; }
    /** Returns the probe. The fixture owns it. */
    HelpProbe& probe() noexcept { return probe_; }

private:
    ui::AppShell shell_;
    juce::Component page_;
    HelpProbe probe_;
    ui::LowerWorkspace workspace_;
};
} // namespace solstice::gallery::editor
