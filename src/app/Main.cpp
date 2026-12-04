#include <juce_gui_basics/juce_gui_basics.h>

class SolsticeApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override
    {
        return "Solstice";
    }

    const juce::String getApplicationVersion() override
    {
        return "0.1.0";
    }

    void initialise(const juce::String&) override
    {
        window_.setUsingNativeTitleBar(true);
        window_.setContentOwned(new juce::Component(), true);
        window_.centreWithSize(1024, 768);
        window_.setVisible(true);
    }

    void shutdown() override
    {
        window_.setVisible(false);
    }

private:
    juce::DocumentWindow window_{"Solstice", juce::Colours::black, juce::DocumentWindow::allButtons};
};

START_JUCE_APPLICATION(SolsticeApplication)
