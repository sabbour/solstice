#pragma once

#include "HostService.h"
#include "PrismNoteAnalysis.h"

#include "panels/AudioMidiSettings.h"
#include "shell/AppShell.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <functional>
#include <string>

namespace solstice::app
{
/**
 * The Audio and MIDI Settings of the desktop app. The panel shows the audio
 * devices, the MIDI inputs, and the MPE layout of the host service.
 *
 * The main window owns one instance. The shell and the host service must stay
 * alive longer than it. The JUCE message thread constructs it, calls show, and
 * destroys it. Device errors go to showMessage. Allocation can throw an
 * exception.
 */
class DesktopAudioSettings final : private juce::Timer
{
public:
    DesktopAudioSettings(ui::AppShell& shell,
                         HostService& host,
                         std::function<void(const std::string&)> showMessage,
                         std::function<void()> tokenChanged = {}, PrismTokenStore tokens = {});
    ~DesktopAudioSettings() override;

    DesktopAudioSettings(const DesktopAudioSettings&) = delete;
    DesktopAudioSettings& operator=(const DesktopAudioSettings&) = delete;

    /** Shows the settings as the shell modal. Its close gives the focus back to the menu button. */
    void show();
    /** Returns the panel. The instance owns it. */
    [[nodiscard]] ui::AudioMidiSettings& panel() noexcept { return audio_; }

private:
    ui::AudioMidiModel audioModel();
    double level();
    void timerCallback() override;
    void audioAction(const ui::AudioMidiAction& action);

    ui::AppShell& shell_;
    HostService& host_;
    std::function<void(const std::string&)> showMessage_;
    std::function<void()> tokenChanged_;
    PrismTokenStore tokens_;
    ui::AudioMidiSettings audio_;
    juce::AudioDeviceManager::LevelMeter::Ptr meter_;
};
} // namespace solstice::app
