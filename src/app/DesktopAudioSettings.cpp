#include "DesktopAudioSettings.h"

#include "PrismController.h"
#include "TuningView.h"

#include <utility>
#include <vector>

namespace solstice::app
{
namespace
{
const juce::String audioClosedText { "Audio output opens when the VST3 plugin is ready." };
const juce::String audioClosedAction { "Close this dialog and wait for VST3 Ready." };
const juce::String tuningUnavailableText { "Tuning modes require the Solstice engine" };

juce::String sampleRateText(double rate)
{
    return juce::String(juce::roundToInt(rate)) + " Hz";
}

juce::String bufferText(int samples, double rate)
{
    const auto milliseconds = rate > 0.0 ? samples * 1000.0 / rate : 0.0;
    return juce::String(samples) + " samples (" + juce::String(milliseconds, 1) + " ms)";
}

// The same rule as the engine check mark in the app menu: an engine that has not started counts as Solstice.
bool solsticeSelected(const AudioEngineStatus& status)
{
    if (status.phase == AudioEnginePhase::Idle)
        return true;
    const auto engine = status.phase == AudioEnginePhase::Loading ? status.requestedEngine : status.activeEngine;
    return engine == AudioEngine::Solstice;
}

bool hasActiveNote(const host::HostMidiFeedbackSnapshot& feedback, const juce::String& identifier)
{
    for (std::size_t index = 0; index < feedback.noteCount; ++index)
    {
        const auto& note = feedback.notes[index];
        if (note.active && !note.local && identifier == juce::String(note.sourceId.data()))
            return true;
    }
    return false;
}
} // namespace

DesktopAudioSettings::DesktopAudioSettings(ui::AppShell& shell,
                                           HostService& host,
                                           std::function<void(const std::string&)> showMessage,
                                           PrismTokenStore tokens)
    : shell_(shell), host_(host), showMessage_(std::move(showMessage)),
      tokens_(std::move(tokens))
{
    audio_.setActionCallback([this](const ui::AudioMidiAction& action) { audioAction(action); });
}

DesktopAudioSettings::~DesktopAudioSettings()
{
    stopTimer();
    if (shell_.modal() == &audio_)
        shell_.closeModal();
}

void DesktopAudioSettings::show(PrismController* prism)
{
    prism_ = prism;
    audio_.setModel(audioModel());
    shell_.showModal(&audio_, &shell_.menuButton());
    startTimerHz(20);
}

ui::AudioMidiModel DesktopAudioSettings::audioModel()
{
    ui::AudioMidiModel model;
    if (prism_)
        model.noteModel = static_cast<int>(prism_->noteModel());
    model.noteModelLocked = !prism_ || prism_->noteModelLocked();
    model.hasHuggingFaceToken = tokens_.present();
    auto* devices = host_.audioDevices();
    if (devices == nullptr)
    {
        model.available = false;
        model.unavailableText = audioClosedText;
        model.unavailableAction = audioClosedAction;
    }
    else
    {
        for (auto* type : devices->getAvailableDeviceTypes())
        {
            model.driver.options.add(type->getTypeName());
            if (type == devices->getCurrentDeviceTypeObject())
                model.driver.selected = model.driver.options.size() - 1;
        }

        const auto setup = devices->getAudioDeviceSetup();
        if (auto* type = devices->getCurrentDeviceTypeObject())
        {
            model.device.options = type->getDeviceNames(false);
            model.device.selected = model.device.options.indexOf(setup.outputDeviceName);
        }

        if (auto* device = devices->getCurrentAudioDevice())
        {
            const auto rate = device->getCurrentSampleRate();
            for (const auto available : device->getAvailableSampleRates())
            {
                model.sampleRate.options.add(sampleRateText(available));
                if (juce::approximatelyEqual(available, rate))
                    model.sampleRate.selected = model.sampleRate.options.size() - 1;
            }
            for (const auto size : device->getAvailableBufferSizes())
            {
                model.bufferSize.options.add(bufferText(size, rate));
                if (size == device->getCurrentBufferSizeSamples())
                    model.bufferSize.selected = model.bufferSize.options.size() - 1;
            }
        }
    }

    const auto feedback = host_.feedback();
    for (const auto& input : juce::MidiInput::getAvailableDevices())
    {
        ui::MidiInputModel row;
        row.id = input.identifier;
        row.name = input.name;
        row.enabled = devices != nullptr && devices->isMidiInputDeviceEnabled(input.identifier);
        row.active = hasActiveNote(feedback, input.identifier);
        model.inputs.push_back(row);
    }
    const auto layout = host_.mpeLayout();
    model.mpe = { layout.enabled, layout.upperZone, layout.memberChannels };
    // Studio Player keeps its own pitch, so the stored tuning shows but cannot change until Solstice plays again.
    model.tuning = editor::tuningModel(host_.tuning());
    model.tuning.available = solsticeSelected(host_.audioEngineStatus());
    if (!model.tuning.available)
        model.tuning.unavailableText = tuningUnavailableText;
    model.level = level();
    return model;
}

double DesktopAudioSettings::level()
{
    auto* devices = host_.audioDevices();
    if (devices == nullptr)
        return 0.0;
    if (meter_ == nullptr)
        meter_ = devices->getOutputLevelGetter();
    return meter_ != nullptr ? juce::jlimit(0.0, 1.0, meter_->getCurrentLevel()) : 0.0;
}

void DesktopAudioSettings::timerCallback()
{
    if (shell_.modal() != &audio_)
    {
        stopTimer();
        meter_ = nullptr;
        return;
    }

    if (prism_ && (audio_.model().noteModelLocked != prism_->noteModelLocked()
                   || audio_.model().noteModel != static_cast<int>(prism_->noteModel()))) {
        auto model = audio_.model();
        model.noteModelLocked = prism_->noteModelLocked();
        model.noteModel = static_cast<int>(prism_->noteModel());
        audio_.setModel(std::move(model));
    }
    const auto feedback = host_.feedback();
    std::vector<bool> active;
    for (const auto& input : audio_.model().inputs)
        active.push_back(hasActiveNote(feedback, input.id));
    audio_.setActivity(level(), active);
}

void DesktopAudioSettings::audioAction(const ui::AudioMidiAction& action)
{
    auto* devices = host_.audioDevices();
    const auto apply = [this, devices](const std::function<void(juce::AudioDeviceManager::AudioDeviceSetup&)>& change)
    {
        auto setup = devices->getAudioDeviceSetup();
        change(setup);
        const auto error = devices->setAudioDeviceSetup(setup, true);
        if (error.isNotEmpty() && showMessage_)
            showMessage_(error.toStdString());
    };

    switch (action.kind)
    {
        case ui::AudioMidiAction::Kind::NoteModel:
            if (prism_) {
                prism_->selectNoteModel(action.index);
                auto model = audio_.model();
                model.noteModel = static_cast<int>(prism_->noteModel());
                audio_.setModel(std::move(model));
            }
            return;
        case ui::AudioMidiAction::Kind::OpenMuScriptorLicense:
            juce::URL(juce::String(prismNoteTerms(static_cast<PrismNoteModel>(audio_.model().noteModel)))).launchInDefaultBrowser();
            return;
        case ui::AudioMidiAction::Kind::OpenHuggingFaceTokens:
            juce::URL("https://huggingface.co/settings/tokens").launchInDefaultBrowser();
            return;
        case ui::AudioMidiAction::Kind::SaveHuggingFaceToken:
        case ui::AudioMidiAction::Kind::RemoveHuggingFaceToken:
        {
            const bool saved = action.kind == ui::AudioMidiAction::Kind::RemoveHuggingFaceToken
                ? tokens_.remove() : tokens_.save(action.huggingFaceToken.toRawUTF8());
            auto model = audioModel();
            if (!saved)
                model.huggingFaceTokenError = "Windows Credential Manager cannot update the token.";
            audio_.setModel(model);
            if (saved && prism_)
                prism_->refreshTokenSettings();
            return;
        }
        case ui::AudioMidiAction::Kind::Driver:
            if (devices != nullptr && action.index >= 0 && action.index < devices->getAvailableDeviceTypes().size())
                devices->setCurrentAudioDeviceType(devices->getAvailableDeviceTypes()[action.index]->getTypeName(), true);
            break;
        case ui::AudioMidiAction::Kind::Device:
            if (devices != nullptr && action.index >= 0 && action.index < audio_.model().device.options.size())
            {
                const auto name = audio_.model().device.options[action.index];
                apply([&name](auto& setup) { setup.outputDeviceName = name; });
            }
            break;
        case ui::AudioMidiAction::Kind::SampleRate:
            if (auto* device = devices != nullptr ? devices->getCurrentAudioDevice() : nullptr;
                device != nullptr && action.index >= 0 && action.index < device->getAvailableSampleRates().size())
            {
                const auto rate = device->getAvailableSampleRates()[action.index];
                apply([rate](auto& setup) { setup.sampleRate = rate; });
            }
            break;
        case ui::AudioMidiAction::Kind::BufferSize:
            if (auto* device = devices != nullptr ? devices->getCurrentAudioDevice() : nullptr;
                device != nullptr && action.index >= 0 && action.index < device->getAvailableBufferSizes().size())
            {
                const auto size = device->getAvailableBufferSizes()[action.index];
                apply([size](auto& setup) { setup.bufferSize = size; });
            }
            break;
        case ui::AudioMidiAction::Kind::PlayTestTone:
            if (devices != nullptr)
                devices->playTestSound();
            return;
        case ui::AudioMidiAction::Kind::MpeEnabled:
        case ui::AudioMidiAction::Kind::MpeZone:
        case ui::AudioMidiAction::Kind::MpeChannels:
        {
            // One layout applies to every input and the piano strip.
            auto layout = host_.mpeLayout();
            if (action.kind == ui::AudioMidiAction::Kind::MpeEnabled)
                layout.enabled = action.enabled;
            else if (action.kind == ui::AudioMidiAction::Kind::MpeZone)
                layout.upperZone = action.index == 1;
            else
                layout.memberChannels = juce::jlimit(1, 15, action.index + 1);
            if (const auto result = host_.setMpeLayout(layout); !result.ok() && showMessage_)
                showMessage_(result.error);
            break;
        }
        case ui::AudioMidiAction::Kind::TuningMode:
        case ui::AudioMidiAction::Kind::MaqamProfile:
        case ui::AudioMidiAction::Kind::MaqamTonic:
            if (solsticeSelected(host_.audioEngineStatus()))
                if (const auto tuning = editor::applyTuningAction(host_.tuning(), action); tuning.has_value())
                    if (!host_.setTuning(*tuning) && showMessage_)
                        showMessage_("The tuning setting is not valid.");
            break;
        case ui::AudioMidiAction::Kind::MidiInput:
            host_.setMidiInputEnabled(action.id, action.enabled);
            break;
        case ui::AudioMidiAction::Kind::ResetDefaults:
            host_.resetAudioSettings();
            break;
        case ui::AudioMidiAction::Kind::Done:
            stopTimer();
            meter_ = nullptr;
            shell_.closeModal();
            return;
    }

    // A new device gets a new level meter. The settings keep the choice for the next start.
    meter_ = nullptr;
    host_.saveAudioSettings();
    // The control that sent the action is still in its callback. A new model can remove that control, so the
    // panel gets the model after the callback returns.
    const juce::Component::SafePointer<ui::AudioMidiSettings> safe { &audio_ };
    juce::MessageManager::callAsync([this, safe]
    {
        if (safe != nullptr)
            audio_.setModel(audioModel());
    });
}
} // namespace solstice::app
