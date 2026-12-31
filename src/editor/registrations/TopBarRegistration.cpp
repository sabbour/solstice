#include "registrations/EditorRegistration.h"

#include "PresetDocumentModel.h"
#include "PresetHistory.h"
#include "SolsticeCommit.h"
#include "SolsticeVersion.h"
#include "TuningView.h"

#include "panels/AboutPanel.h"
#include "panels/AppMenu.h"
#include "panels/AudioMidiSettings.h"
#include "panels/MidiSettingsPanel.h"
#include "panels/NewPresetPanel.h"

#include <memory>
#include <optional>
#include <vector>

namespace solstice::editor
{
namespace
{
const juce::String manualUrl { "https://github.com/sabbour/solstice#readme" };
const juce::String stepReason { "The preset library adds the previous and next presets." };
const juce::String stepAction { "Click the preset name to open the preset browser and choose a preset." };
const juce::String playOnlyHistoryReason { "This preset format is play-only, so it has no edit history." };
const juce::String playOnlyHistoryAction { "Open or make a preset in a supported format to edit it." };

// The first template is a blank Standard preset. The blank row is init MPE. The Factory Library templates follow.
const ui::PresetTemplateModel standardTemplate { "standard", "init Standard", "Standard" };
const ui::PresetTemplateModel dreamyTemplate { "dreamy", "Dreamy", "MPE" };
constexpr int firstFileTemplate = 2;

std::string errorText(const PresetSessionResult& result)
{
    return result.error.empty() && !result.diagnostics.empty() ? result.diagnostics.front().message : result.error;
}

// The top bar commands, the four overlays that the top bar opens, and the preset history. The shell callbacks own
// this object, so it lives as long as the shell.
class TopBarController final
{
public:
    explicit TopBarController(EditorParts& parts) : parts_(parts), openDocument_(parts.shell.documentCallback())
    {
        about_.setModel({ solstice::nativeVersion, solstice::buildCommit });
        about_.setActionCallback([this](const ui::AboutAction& action) { aboutAction(action); });
        menu_.setModel(menuModel());
        menu_.setCommandCallback([this](ui::AppMenuCommand command) { menuCommand(command); });
        midi_.setActionCallback([this](const ui::AudioMidiAction& action) { midiAction(action); });
        newPreset_.setActionCallback([this](const ui::NewPresetAction& action) { newPresetAction(action); });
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
                restore(history().undo(parts_.session));
                return;
            case ui::TopBarCommand::Redo:
                restore(history().redo(parts_.session));
                return;
            case ui::TopBarCommand::Analyzer:
                if (parts_.panelAction)
                    parts_.panelAction(ui::ShowAnalyzer {});
                return;
            case ui::TopBarCommand::MidiReset:
                parts_.engine.resetNotes();
                return;
            case ui::TopBarCommand::Menu:
                parts_.shell.showModal(&menu_, &parts_.shell.menuButton());
                return;
        }
    }

    void master(const ui::ControlEvent& event)
    {
        // MASTER sets the host output level. It writes no preset byte, so the history and the unsaved marker stay.
        // A drag sends Preview values. Commit, Cancel, and Reset end the host automation gesture.
        const auto edge = event.gesture == ui::ControlGesture::Preview ? GestureEdge::Change : GestureEdge::End;
        const auto result = parts_.engine.setPerformance(PerformanceControl::Master, juce::jlimit(0.0, 1.0, event.value), edge);
        if (!result.ok() && event.gesture != ui::ControlGesture::Preview && parts_.showMessage)
            parts_.showMessage(result.error);
        update();
    }

    // Runs after the main window sends new models to the editor views.
    void update()
    {
        applyPendingTemplate();
        history().observe(parts_.session);

        // The main window names a new preset init MPE. A preset from a template keeps the template name.
        if (templateName_.isNotEmpty() && !parts_.session.path() && parts_.session.revision() == templateRevision_)
            parts_.shell.setDocument(documentModel(parts_.session, templateName_, parts_.shell.hostStatus()));

        ui::TopBarModel model;
        model.canUndo = history().canUndo() && parts_.session.editable();
        model.canRedo = history().canRedo() && parts_.session.editable();
        model.canStep = parts_.canStepPreset && parts_.canStepPreset();
        model.stepReason = stepReason;
        model.stepAction = stepAction;
        model.historyNotice = historyNotice();
        model.analyzer = !parts_.panel.source.has_value();
        const auto level = parts_.engine.masterLevel();
        model.master.value = level.value_or(0.0);
        model.master.defaultValue = model.master.value;
        model.master.enabled = level.has_value();
        // MASTER uses the engine text, for example -6.0 dB from VST3. Without it, MASTER shows a percent.
        model.master.format = [&engine = parts_.engine](double value)
        {
            const auto shown = juce::String(juce::CharPointer_UTF8(engine.masterText(value).c_str()));
            return shown.isNotEmpty() ? shown : juce::String(juce::roundToInt(value * 100.0)) + "%";
        };
        parts_.shell.setTopBarModel(model);
        // The engine check mark follows each engine change, also while the menu shows.
        menu_.setModel(menuModel());
    }

private:
    ui::AppMenuModel menuModel() const
    {
        ui::AppMenuModel model;
        model.profile = parts_.profile;
        model.engine = parts_.engine.engineChoice() == EngineChoice::Vst3 ? ui::AppMenuEngine::Vst3 : ui::AppMenuEngine::Solstice;
        model.touchSettings = static_cast<bool>(parts_.openTouchSettings);
        if (parts_.updateMenu && parts_.updateCommand)
        {
            const auto updates = parts_.updateMenu();
            model.updates.shown = true;
            model.updates.checking = updates.checking;
            model.updates.release = juce::String::fromUTF8(updates.release.c_str());
            model.updates.detail = juce::String::fromUTF8(updates.detail.c_str());
        }
        return model;
    }

    void selectEngine(EngineChoice engine)
    {
        parts_.shell.closeModal();
        if (const auto result = parts_.engine.selectEngine(engine); !result.ok() && parts_.showMessage)
            parts_.showMessage(result.error);
        update();
    }

    // Undo and Redo give this notice while the current preset cannot take edits.
    std::optional<ui::HelpNotice> historyNotice() const
    {
        const auto document = parts_.session.document();
        if (document == nullptr || parts_.session.editable())
            return std::nullopt;
        switch (presetAccess(*document))
        {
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
                if (parts_.openDeviceSettings)
                    parts_.openDeviceSettings();
                else
                    showMidi();
                return;
            case ui::AppMenuCommand::RoliSetup:
                parts_.shell.closeModal();
                if (parts_.openRoliSetup)
                    parts_.openRoliSetup();
                return;
            case ui::AppMenuCommand::TouchSettings:
                parts_.shell.closeModal();
                if (parts_.openTouchSettings)
                    parts_.openTouchSettings();
                return;
            case ui::AppMenuCommand::Manual:
                parts_.shell.closeModal();
                juce::URL(manualUrl).launchInDefaultBrowser();
                return;
            case ui::AppMenuCommand::Support:
                parts_.shell.closeModal();
                juce::URL(ui::solsticeIssuesUrl).launchInDefaultBrowser();
                return;
            case ui::AppMenuCommand::CheckForUpdates:
            case ui::AppMenuCommand::ViewRelease:
                // The check runs on the update worker. The menu closes, and the preset stays open with its edits.
                parts_.shell.closeModal();
                if (parts_.updateCommand)
                    parts_.updateCommand(command == ui::AppMenuCommand::CheckForUpdates ? UpdateCommand::Check
                                                                                        : UpdateCommand::ViewRelease);
                return;
            case ui::AppMenuCommand::SolsticeEngine:
                selectEngine(EngineChoice::Solstice);
                return;
            case ui::AppMenuCommand::Vst3Engine:
                selectEngine(EngineChoice::Vst3);
                return;
            case ui::AppMenuCommand::SelectVst3:
                parts_.shell.closeModal();
                parts_.engine.chooseVst3();
                return;
            case ui::AppMenuCommand::About:
                // About replaces the menu. Its close gives the focus back to the menu button.
                parts_.shell.showModal(&about_, &parts_.shell.menuButton());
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
        model.templates = { standardTemplate, dreamyTemplate };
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
                if (action.index == 1)
                {
                    createDreamy();
                    return;
                }
                // Solstice reads the template before NEW, so a bad template file keeps the open preset.
                std::shared_ptr<const preset::PresetDocument> document;
                if (action.index >= firstFileTemplate)
                {
                    const auto file = static_cast<std::size_t>(action.index - firstFileTemplate);
                    if (file >= templates_.size())
                        return;
                    auto read = PresetSession::readTemplate(templates_[file].file);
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

    void createDreamy()
    {
        pending_.reset();
        pendingDocument_.reset();
        const auto document = preset::makeDreamyPreset();
        if (!document)
        {
            if (parts_.showMessage)
                parts_.showMessage("Solstice could not create Dreamy.");
            return;
        }
        parts_.continueAfterUnsaved([this, document]
        {
            auto config = parts_.engine.performanceConfig();
            config.chords = synth::dreamySmartChords();
            config.arpeggiator = false;
            if (const auto result = parts_.engine.setPerformanceConfig(config); !result.ok())
            {
                if (parts_.showMessage)
                    parts_.showMessage(result.error);
                return;
            }
            finishTemplate(parts_.session.newFromTemplate(document), dreamyTemplate.name);
        });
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
        finishTemplate(result, fromFile
            ? juce::String(juce::CharPointer_UTF8(templates_[static_cast<std::size_t>(index - firstFileTemplate)].name.c_str()))
            : standardTemplate.name);
    }

    void finishTemplate(const PresetSessionResult& result, const juce::String& name)
    {
        if (!result.ok)
        {
            if (parts_.showMessage)
                parts_.showMessage(errorText(result));
            return;
        }
        templateName_ = name;
        templateRevision_ = parts_.session.revision();
        history() = PresetHistory();
        parts_.wiring.documentReplaced();
        if (parts_.refresh)
            parts_.refresh();
    }

    void showMidi()
    {
        midi_.setModel(midiModel());
        parts_.shell.showModal(&midi_, &parts_.shell.menuButton());
    }

    ui::MidiSettingsModel midiModel() const
    {
        const auto layout = parts_.engine.mpe();
        ui::MidiSettingsModel model;
        model.mpe = { layout.enabled, layout.upperZone, layout.memberChannels };
        model.tuning = tuningModel(parts_.engine.tuning());
        // The plug-in always plays its own engine. An engine without native audio keeps its usual pitch.
        model.tuning.available = parts_.engine.engineChoice() == EngineChoice::Solstice;
        if (!model.tuning.available)
            model.tuning.unavailableText = "Tuning modes require the Solstice engine";
        return model;
    }

    void midiAction(const ui::AudioMidiAction& action)
    {
        auto layout = parts_.engine.mpe();
        auto tuning = applyTuningAction(parts_.engine.tuning(), action);
        auto layoutChanged = true;
        switch (action.kind)
        {
            case ui::AudioMidiAction::Kind::MpeEnabled:
                layout.enabled = action.enabled;
                break;
            case ui::AudioMidiAction::Kind::MpeZone:
                layout.upperZone = action.index == 1;
                break;
            case ui::AudioMidiAction::Kind::MpeChannels:
                layout.memberChannels = juce::jlimit(1, 15, action.index + 1);
                break;
            case ui::AudioMidiAction::Kind::TuningMode:
            case ui::AudioMidiAction::Kind::MaqamProfile:
            case ui::AudioMidiAction::Kind::MaqamTonic:
                layoutChanged = false;
                break;
            case ui::AudioMidiAction::Kind::ResetDefaults:
                layout = MpeLayout {};
                tuning = synth::TuningSettings {};
                break;
            case ui::AudioMidiAction::Kind::Done:
                parts_.shell.closeModal();
                return;
            default:
                return;
        }
        // One layout applies to the host MIDI input and the piano strip.
        if (layoutChanged)
            if (const auto result = parts_.engine.setMpe(layout); !result.ok() && parts_.showMessage)
                parts_.showMessage(result.error);
        if (tuning.has_value())
            if (const auto result = parts_.engine.setTuning(*tuning); !result.ok() && parts_.showMessage)
                parts_.showMessage(result.error);
        // The control that sent the action is still in its callback, so the panel gets the model after it returns.
        const juce::Component::SafePointer<ui::MidiSettingsPanel> safe { &midi_ };
        juce::MessageManager::callAsync([this, safe]
        {
            if (safe != nullptr)
                midi_.setModel(midiModel());
        });
    }

    PresetHistory& history() noexcept
    {
        return parts_.history != nullptr ? *parts_.history : ownHistory_;
    }

    EditorParts& parts_;
    std::function<void(ui::DocumentCommand)> openDocument_;
    PresetHistory ownHistory_;
    ui::AboutPanel about_;
    ui::AppMenu menu_;
    ui::MidiSettingsPanel midi_;
    ui::NewPresetPanel newPreset_;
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
    // The status callback shows the engine state. The controller also reads the output level that each engine sets.
    // An open preset browser updates its audition notices when the engine becomes ready or fails.
    parts.engine.setStatusCallback([&parts, controller](const EngineStatus& value)
    {
        ui::HostStatusModel status;
        status.state = value.state == EngineState::Ready   ? ui::HostState::Ready
                     : value.state == EngineState::Error   ? ui::HostState::Error
                                                           : ui::HostState::Loading;
        status.text = juce::String(juce::CharPointer_UTF8(value.text.c_str()));
        status.detail = juce::String(juce::CharPointer_UTF8(value.detail.c_str()));
        status.presetBlocked = value.presetBlocked;
        parts.shell.setHostStatus(status);
        // A change between the native synth and a hosted engine changes which fields can change the sound.
        parts.wiring.syncAudioEngine();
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
} // namespace solstice::editor
