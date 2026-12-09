#include "AppDiagnostics.h"
#include "RuntimeLog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <filesystem>
#include <memory>
#include <stdexcept>

class JuceExceptionProbeApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "JuceExceptionProbe"; }
    const juce::String getApplicationVersion() override { return "1"; }

    void initialise(const juce::String& commandLine) override
    {
        log_ = std::make_unique<solstice::win::RuntimeLog>(
            std::filesystem::u8path(commandLine.trimCharactersAtStart(
                "\"").trimCharactersAtEnd("\"").toStdString()));
        juce::MessageManager::callAsync([] {
            throw std::runtime_error("private preset data");
        });
    }

    void unhandledException(
        const std::exception* exception,
        const juce::String& source,
        const int line) override
    {
        if (log_ != nullptr)
            solstice::app::logJuceException(
                *log_, exception, source, line);
        systemRequestedQuit();
    }

    void shutdown() override { log_.reset(); }

private:
    std::unique_ptr<solstice::win::RuntimeLog> log_;
};

START_JUCE_APPLICATION(JuceExceptionProbeApplication)
