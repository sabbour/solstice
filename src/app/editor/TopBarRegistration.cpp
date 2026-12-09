#include "editor/EditorRegistration.h"

#include "PresetDocumentModel.h"
#include "PresetHistory.h"
#include "SolsticeCommit.h"
#include "SolsticeVersion.h"

#include "panels/AboutPanel.h"
#include "panels/AppMenu.h"
#include "panels/AudioMidiSettings.h"
#include "panels/NewPresetPanel.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>
#include <optional>
#include <vector>

namespace solstice::app::editor
{
namespace
{
const juce::String manualUrl { "https://github.com/sabbour/solstice#readme" };
const juce::String stepReason { "The preset library adds the previous and next presets." };
const juce::String stepAction { "Click the preset name to open the preset browser and choose a preset." };
const juce::String factoryHistoryReason { "A Factory Library preset is read-only, so it has no edit history." };
const juce::String factoryHistoryAction { "Use SAVE AS to make an editable copy." };
const juce::String playOnlyHistoryReason { "This preset format is play-only, so it has no edit history." };
const juce::String playOnlyHistoryAction { "Open or make a preset in a supported format to edit it." };
const juce::String animationReason { "Solstice has no interface motion to turn off." };
const juce::String audioClosedText { "Audio output opens when the VST3 plugin is ready." };
const juce::String audioClosedAction { "Close this dialog and wait for VST3 Ready." };

// The first template is a blank Standard preset. The blank row is init MPE. The Factory Library templates follow.
const ui::PresetTemplateModel standardTemplate { "standard", "init Standard", "Standard" };

juce::String sampleRateText(double rate)
{
    return juce::String(juce::roundToInt(rate)) + " Hz";
}

juce::String bufferText(int samples, double rate)
{
    const auto milliseconds = rate > 0.0 ? samples * 1000.0 / rate : 0.0;
    return juce::String(samples) + " samples (" + juce::String(milliseconds, 1) + " ms)";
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

std::string errorText(const PresetSessionResult& result)
{
    return result.error.empty() && !result.diagnostics.empty() ? result.diagnostics.front().message : result.error;
}

// The top bar commands, the four overlays that the top bar opens, and the preset history. The shell callbacks own
// this object, so it lives as long as the shell.
class TopBarController final : private juce::Timer
{
public:
    explicit TopBarController(EditorParts& parts) : parts_(parts), openDocument_(parts.shell.documentCallback())
    {
        about_.setModel({ solstice::nativeVersion, solstice::buildCommit });
        about_.setActionCallback([this](const ui::AboutAction& action) { aboutAction(action); });
        menu_.setModel({ false, false, animationReason });
        menu_.setCommandCallback([this](ui::AppMenuCommand command) { menuCommand(command); });
        audio_.setActionCallback([this](const ui::AudioMidiAction& action) { audioAction(action); });
        newPreset_.setActionCallback([this](const ui::NewPresetAction& action) { newPresetAction(action); });
    }

    ~TopBarController() override
    {
        stopTimer();
    }

    TopBarController(const TopBarController&) = delete;
    TopBarController& operator=(const TopBarController&) = delete;

    void document(ui::DocumentCommand command)
    {
        if (command == ui::DocumentCommand::New)
            showNewPreset();
        else
            sendDocument(command);
    }

    void command(ui::TopBarCommand command)
    {
        switch (command)
        {
            case ui::TopBarCommand::About:
                parts_.shell.showModal(&about_, &parts_.shell.wordmarkButton());
                return;
            case ui::TopBarCommand::PreviousPreset:
            case ui::TopBarCommand::NextPreset:
                if (parts_.stepPreset)
                    parts_.stepPreset(command == ui::TopBarCommand::PreviousPreset ? -1 : 1);
                return;
            case ui::TopBarCommand::Browse:
                // Without a browser page, the preset name opens the file chooser of Open.
                if (parts_.openPresetBrowser)
                    parts_.openPresetBrowser();
                else
                    sendDocument(ui::DocumentCommand::Open);
                return;
            case ui::TopBarCommand::Undo:
                restore(history_.undo(parts_.session));
                return;
            case ui::TopBarCommand::Redo:
                restore(history_.redo(parts_.session));
                return;
            case ui::TopBarCommand::Analyzer:
                if (parts_.panelAction)
                    parts_.panelAction(ui::ShowAnalyzer {});
                return;
            case ui::TopBarCommand::MidiReset:
                parts_.host.resetMidi();
                return;
            case ui::TopBarCommand::Menu:
                parts_.shell.showModal(&menu_, &parts_.shell.menuButton());
                return;
        }
    }

    void master(const ui::ControlEvent& event)
    {
        // MASTER sets the host output level. It writes no preset byte, so the history and the unsaved marker stay.
        const auto result = parts_.host.setOutputLevel(juce::jlimit(0.0, 1.0, event.value));
        if (!result.ok() && event.gesture != ui::ControlGesture::Preview && parts_.showMessage)
            parts_.showMessage(result.error);
        update();
    }

    // Runs after the main window sends new models to the editor views.
    void update()
    {
        applyPendingTemplate();
        history_.observe(parts_.session);

        // The main window names a new preset init MPE. A preset from a template keeps the template name.
        if (templateName_.isNotEmpty() && !parts_.session.path() && parts_.session.revision() == templateRevision_)
            parts_.shell.setDocument(documentModel(parts_.session, templateName_));

        ui::TopBarModel model;
        model.canUndo = history_.canUndo() && parts_.session.editable();
        model.canRedo = history_.canRedo() && parts_.session.editable();
        model.canStep = parts_.canStepPreset && parts_.canStepPreset();
        model.stepReason = stepReason;
        model.stepAction = stepAction;
        model.historyNotice = historyNotice();
        model.analyzer = !parts_.panel.source.has_value();
        const auto level = parts_.host.outputLevel();
        model.master.value = level.value_or(0.0);
        model.master.defaultValue = model.master.value;
        model.master.enabled = level.has_value();
        // MASTER shows the text of the plugin Volume parameter, for example -6.0 dB. Without it, MASTER shows a percent.
        model.master.format = [text = parts_.host.outputLevelFormat()](double value)
        {
            const auto shown = text(value);
            return shown.isNotEmpty() ? shown : juce::String(juce::roundToInt(value * 100.0)) + "%";
        };
        parts_.shell.setTopBarModel(model);
    }

private:
    // Undo and Redo give this notice while the current preset cannot take edits.
    std::optional<ui::HelpNotice> historyNotice() const
    {
        const auto document = parts_.session.document();
        if (document == nullptr || parts_.session.editable())
            return std::nullopt;
        switch (presetAccess(*document, parts_.session.source()))
        {
            case PresetAccess::ReadOnly:
                return ui::HelpNotice { ui::HelpNoticeKind::FactoryReadOnly, factoryHistoryReason, factoryHistoryAction };
            case PresetAccess::PlayOnly:
            case PresetAccess::Unreadable:
                return ui::HelpNotice { ui::HelpNoticeKind::PlayOnly, playOnlyHistoryReason, playOnlyHistoryAction };
            case PresetAccess::Editable:
                break;
        }
        return std::nullopt;
    }

    void sendDocument(ui::DocumentCommand command)
    {
        if (openDocument_)
            openDocument_(command);
    }

    void restore(const PresetSessionResult& result)
    {
        if (!result.ok)
        {
            if (parts_.showMessage)
                parts_.showMessage(errorText(result));
            update();
            return;
        }

        // The restored document goes to the views and the host. The live macro values stay.
        parts_.wiring.documentReplaced(true);
        if (parts_.refresh)
            parts_.refresh();
    }

    void aboutAction(const ui::AboutAction& action)
    {
        if (action.kind == ui::AboutAction::Kind::OpenLink)
            juce::URL(action.url).launchInDefaultBrowser();
        else
            parts_.shell.closeModal();
    }

    void menuCommand(ui::AppMenuCommand command)
    {
        switch (command)
        {
            case ui::AppMenuCommand::Open:
                parts_.shell.closeModal();
                sendDocument(ui::DocumentCommand::Open);
                return;
            case ui::AppMenuCommand::AudioMidiSettings:
                // The settings replace the menu. Their close gives the focus back to the menu button.
                showAudio();
                return;
            case ui::AppMenuCommand::Manual:
                parts_.shell.closeModal();
                juce::URL(manualUrl).launchInDefaultBrowser();
                return;
            case ui::AppMenuCommand::Support:
                parts_.shell.closeModal();
                juce::URL(ui::solsticeIssuesUrl).launchInDefaultBrowser();
                return;
            case ui::AppMenuCommand::Animation:
                return;
            case ui::AppMenuCommand::Close:
                parts_.shell.closeModal();
                return;
        }
    }

    void showNewPreset()
    {
        ui::NewPresetModel model;
        model.blankDetail = juce::String::fromUTF8("init MPE \xc2\xb7 MPE");
        // The list reads the Factory Library each time, so a new install shows at once.
        templates_ = findPresetTemplates(parts_.session.factoryRoot());
        model.templates = { standardTemplate };
        for (const auto& item : templates_)
            model.templates.push_back({ juce::String(juce::CharPointer_UTF8(item.file.u8string().c_str())),
                                        juce::String(juce::CharPointer_UTF8(item.name.c_str())),
                                        juce::String(juce::CharPointer_UTF8(item.type.c_str())) });
        model.unsaved = parts_.session.unsaved();
        newPreset_.setModel(model);
        parts_.shell.showModal(&newPreset_, &parts_.shell.newButton());
    }

    void newPresetAction(const ui::NewPresetAction& action)
    {
        switch (action.kind)
        {
            case ui::NewPresetAction::Kind::Select:
            {
                auto model = newPreset_.model();
                model.selected = action.index;
                newPreset_.setModel(model);
                return;
            }
            case ui::NewPresetAction::Kind::Cancel:
                parts_.shell.closeModal();
                return;
            case ui::NewPresetAction::Kind::Create:
            {
                parts_.shell.closeModal();
                // Solstice reads the template before NEW, so a bad template file keeps the open preset.
                std::shared_ptr<const preset::PresetDocument> document;
                if (action.index > 0 && static_cast<std::size_t>(action.index) <= templates_.size())
                {
                    auto read = PresetSession::readTemplate(templates_[static_cast<std::size_t>(action.index - 1)].file);
                    if (!read.result.ok)
                    {
                        if (parts_.showMessage)
                            parts_.showMessage(errorText(read.result));
                        return;
                    }
                    document = std::move(read.document);
                }
                // The main window asks about unsaved edits and makes init MPE. A template then replaces that new
                // preset before its history starts.
                pending_ = action.index >= 0 ? std::optional<int>(action.index) : std::nullopt;
                pendingDocument_ = std::move(document);
                pendingRevision_ = parts_.session.revision();
                sendDocument(ui::DocumentCommand::New);
                return;
            }
        }
    }

    void applyPendingTemplate()
    {
        if (!pending_ || parts_.session.revision() == pendingRevision_)
            return;

        const auto index = *pending_;
        auto document = std::move(pendingDocument_);
        pending_.reset();
        pendingDocument_.reset();
        // Only a new preset takes the template. An Open after a canceled Create has a path.
        if (parts_.session.path())
            return;

        // Index 0 sets the Standard type on init MPE. A higher index copies the Factory Library template that
        // Create read.
        const auto fromFile = document != nullptr;
        const auto result = fromFile
            ? parts_.session.newFromTemplate(std::move(document))
            : parts_.session.applyEdit(
                  parts_.session.revision(),
                  preset::planRootPresetType(*parts_.session.document(), preset::PresetType::Standard));
        if (!result.ok)
        {
            if (parts_.showMessage)
                parts_.showMessage(errorText(result));
            return;
        }
        templateName_ = fromFile ? juce::String(juce::CharPointer_UTF8(templates_[static_cast<std::size_t>(index - 1)].name.c_str()))
                                 : standardTemplate.name;
        templateRevision_ = parts_.session.revision();
        history_ = PresetHistory();
        parts_.wiring.documentReplaced();
        if (parts_.refresh)
            parts_.refresh();
    }

    void showAudio()
    {
        audio_.setModel(audioModel());
        parts_.shell.showModal(&audio_, &parts_.shell.menuButton());
        startTimerHz(20);
    }

    ui::AudioMidiModel audioModel()
    {
        ui::AudioMidiModel model;
        auto* devices = parts_.host.audioDevices();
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

        const auto feedback = parts_.host.feedback();
        for (const auto& input : juce::MidiInput::getAvailableDevices())
        {
            ui::MidiInputModel row;
            row.id = input.identifier;
            row.name = input.name;
            row.enabled = devices != nullptr && devices->isMidiInputDeviceEnabled(input.identifier);
            row.active = hasActiveNote(feedback, input.identifier);
            model.inputs.push_back(row);
        }
        const auto layout = parts_.host.mpeLayout();
        model.mpe = { layout.enabled, layout.upperZone, layout.memberChannels };
        model.level = level();
        return model;
    }

    double level()
    {
        auto* devices = parts_.host.audioDevices();
        if (devices == nullptr)
            return 0.0;
        if (meter_ == nullptr)
            meter_ = devices->getOutputLevelGetter();
        return meter_ != nullptr ? juce::jlimit(0.0, 1.0, meter_->getCurrentLevel()) : 0.0;
    }

    void timerCallback() override
    {
        if (parts_.shell.modal() != &audio_)
        {
            stopTimer();
            meter_ = nullptr;
            return;
        }

        const auto feedback = parts_.host.feedback();
        std::vector<bool> active;
        for (const auto& input : audio_.model().inputs)
            active.push_back(hasActiveNote(feedback, input.id));
        audio_.setActivity(level(), active);
    }

    void audioAction(const ui::AudioMidiAction& action)
    {
        auto* devices = parts_.host.audioDevices();
        const auto apply = [this, devices](const std::function<void(juce::AudioDeviceManager::AudioDeviceSetup&)>& change)
        {
            auto setup = devices->getAudioDeviceSetup();
            change(setup);
            const auto error = devices->setAudioDeviceSetup(setup, true);
            if (error.isNotEmpty() && parts_.showMessage)
                parts_.showMessage(error.toStdString());
        };

        switch (action.kind)
        {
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
                auto layout = parts_.host.mpeLayout();
                if (action.kind == ui::AudioMidiAction::Kind::MpeEnabled)
                    layout.enabled = action.enabled;
                else if (action.kind == ui::AudioMidiAction::Kind::MpeZone)
                    layout.upperZone = action.index == 1;
                else
                    layout.memberChannels = juce::jlimit(1, 15, action.index + 1);
                if (const auto result = parts_.host.setMpeLayout(layout); !result.ok() && parts_.showMessage)
                    parts_.showMessage(result.error);
                break;
            }
            case ui::AudioMidiAction::Kind::MidiInput:
                parts_.host.setMidiInputEnabled(action.id, action.enabled);
                break;
            case ui::AudioMidiAction::Kind::ResetDefaults:
                parts_.host.resetAudioSettings();
                break;
            case ui::AudioMidiAction::Kind::Done:
                stopTimer();
                meter_ = nullptr;
                parts_.shell.closeModal();
                return;
        }

        // A new device gets a new level meter. The settings keep the choice for the next start.
        meter_ = nullptr;
        parts_.host.saveAudioSettings();
        // The control that sent the action is still in its callback. A new model can remove that control, so the
        // panel gets the model after the callback returns.
        const juce::Component::SafePointer<ui::AudioMidiSettings> safe { &audio_ };
        juce::MessageManager::callAsync([this, safe]
        {
            if (safe != nullptr)
                audio_.setModel(audioModel());
        });
    }

    EditorParts& parts_;
    std::function<void(ui::DocumentCommand)> openDocument_;
    PresetHistory history_;
    ui::AboutPanel about_;
    ui::AppMenu menu_;
    ui::AudioMidiSettings audio_;
    ui::NewPresetPanel newPreset_;
    juce::AudioDeviceManager::LevelMeter::Ptr meter_;
    std::vector<PresetTemplate> templates_;
    std::optional<int> pending_;
    std::shared_ptr<const preset::PresetDocument> pendingDocument_;
    std::uint64_t pendingRevision_ { 0 };
    juce::String templateName_;
    std::uint64_t templateRevision_ { 0 };
};
} // namespace

void registerTopBar(EditorParts& parts)
{
    auto controller = std::make_shared<TopBarController>(parts);
    parts.shell.setDocumentCallback([controller](ui::DocumentCommand command) { controller->document(command); });
    parts.shell.setCommandCallback([controller](ui::TopBarCommand command) { controller->command(command); });
    parts.shell.setMasterCallback([controller](const ui::ControlEvent& event) { controller->master(event); });
    // The status callback of the main window only shows the VST3 status. The controller also reads the output level
    // that each plugin load sets. An open preset browser also updates its audition notices, because the VST3 engine
    // can become ready or fail while the browser shows.
    parts.host.setStatusCallback([&parts, controller](const ui::HostStatusModel& status)
    {
        parts.shell.setHostStatus(status);
        if (parts.refresh)
            parts.refresh();
        else
            controller->update();
        if (parts.updateBrowserModel && parts.browser != nullptr && parts.shell.page() == parts.browser)
            parts.updateBrowserModel();
    });
    parts.updateTopBar = [controller] { controller->update(); };
    parts.modelUpdates.push_back([controller] { controller->update(); });
}
} // namespace solstice::app::editor
