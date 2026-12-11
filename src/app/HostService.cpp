#include "HostService.h"

#include "CrashCapture.h"
#include "RuntimeLog.h"
#include "LiveAudio.h"
#include "Preset.h"
#include "Setup.h"
#include "Win.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <exception>
#include <utility>

namespace solstice::app
{
namespace
{
bool iequals(std::wstring_view left, std::wstring_view right)
{
    return left.size() == right.size()
           && std::equal(left.begin(), left.end(), right.begin(),
                         [](const wchar_t a, const wchar_t b)
                         {
                             return towlower(a) == towlower(b);
                         });
}

std::filesystem::path settingPath(juce::ApplicationProperties& settings)
{
    return std::filesystem::path(
        settings.getUserSettings()
            ->getValue("host.pluginPath")
            .toWideCharPointer());
}

std::filesystem::path bundleFromTarget(
    const std::filesystem::path& setupVst3Target)
{
    auto result = setupVst3Target;
    if (result.empty())
        return {};

    for (int parent = 0; parent < 3; ++parent)
        result = result.parent_path();
    return result;
}

juce::String firstDiagnostic(
    const std::vector<solstice::preset::Diagnostic>& diagnostics)
{
    return diagnostics.empty()
               ? juce::String("The init MPE preset is invalid.")
               : juce::String(diagnostics.front().message);
}

void mergeFields(
    std::vector<solstice::host::PresetReadbackField>& target,
    const std::vector<solstice::host::PresetReadbackField>& fields)
{
    for (const auto& field : fields)
    {
        const auto found = std::find_if(
            target.begin(), target.end(),
            [&field](const auto& existing)
            { return existing.id == field.id; });
        if (found == target.end())
            target.push_back(field);
        else
            *found = field;
    }
}

constexpr int singleFieldReloadDebounceMilliseconds = 350;

constexpr const char* outputLevelKey = "host.outputLevel";
constexpr const char* deviceStateKey = "audio.deviceState";
constexpr const char* disabledInputsKey = "audio.disabledMidiInputs";
constexpr const char* mpeEnabledKey = "midi.mpeEnabled";
constexpr const char* mpeUpperZoneKey = "midi.mpeUpperZone";
constexpr const char* mpeChannelsKey = "midi.mpeMemberChannels";

juce::PropertiesFile* userSettings(juce::ApplicationProperties& settings)
{
    return settings.getUserSettings();
}

std::vector<juce::String> disabledInputs(juce::ApplicationProperties& settings)
{
    std::vector<juce::String> result;
    if (auto* file = userSettings(settings))
        for (const auto& identifier : juce::StringArray::fromLines(file->getValue(disabledInputsKey)))
            if (identifier.isNotEmpty())
                result.push_back(identifier);
    return result;
}

std::array<const solstice::host::PerformanceParameter*,
           solstice::ui::liveMacroCount>
macroParameters(const solstice::host::PerformanceParameters& performance)
{
    return {&performance.macro1, &performance.macro2, &performance.macro3,
            &performance.x, &performance.y};
}

std::uint64_t pianoVoice(const int pointer)
{
    return 0x80000000ULL
        + static_cast<std::uint64_t>(
            static_cast<std::uint32_t>(pointer));
}

int pitchBendValue(
    const double semitones,
    const int bendRange)
{
    const auto scaled = bendRange > 0
        ? semitones / static_cast<double>(bendRange)
        : 0.0;
    return juce::jlimit(
        0, 16383,
        8192 + static_cast<int>(
            std::lround(juce::jlimit(-1.0, 1.0, scaled) * 8191.0)));
}
} // namespace

std::filesystem::path resolvePluginPath(
    const std::filesystem::path& settingValue,
    const std::filesystem::path& setupVst3Target)
{
    if (! settingValue.empty())
        return std::filesystem::path(settingValue);
    return bundleFromTarget(setupVst3Target);
}

std::filesystem::path pluginBundleFromSelection(
    const std::filesystem::path& selectedPath)
{
    if (selectedPath.empty())
        return {};

    const auto parent = selectedPath.parent_path();
    if (iequals(selectedPath.extension().wstring(), L".vst3")
        && iequals(parent.filename().wstring(), L"x86_64-win")
        && iequals(parent.parent_path().filename().wstring(), L"Contents"))
        return parent.parent_path().parent_path().lexically_normal();
    return selectedPath.lexically_normal();
}

std::filesystem::path bundleBinary(
    const std::filesystem::path& bundle)
{
    const auto executableName = bundle.stem().wstring() + L".vst3";
    return bundle / "Contents" / "x86_64-win" / executableName;
}

std::string checkPatchedBundle(
    const std::filesystem::path& bundle)
{
    const auto hash = solstice::win::sha256File(bundleBinary(bundle));
    if (! hash.status.ok)
        return "Could not read the VST3 binary. " + hash.status.message;

    const auto& expected =
        solstice::setup::kCompatibilityTable[1].patchedHash;
    if (! std::equal(hash.sha256.begin(), hash.sha256.end(),
                     expected.begin(), expected.end(),
                     [](const char a, const char b)
                     {
                         return std::toupper(static_cast<unsigned char>(a))
                                == std::toupper(static_cast<unsigned char>(b));
                     }))
        return "This VST3 is not the patched ROLI Studio Player.";
    return {};
}

std::uint64_t RevisionGuard::advance() noexcept
{
    ++current_;
    if (current_ == 0)
        ++current_;
    return current_;
}

bool RevisionGuard::accepts(const std::uint64_t revision) const noexcept
{
    return revision != 0 && revision == current_;
}

HostService::HostService(juce::ApplicationProperties& settings)
    : HostService(settings, {}, {})
{
}

HostService::HostService(
    juce::ApplicationProperties& settings,
    solstice::win::RuntimeLog* log)
    : HostService(settings)
{
    log_ = log;
}

HostService::HostService(
    juce::ApplicationProperties& settings,
    HashStep hashStep,
    LoadStep loadStep)
    : HostService(settings,
                  {std::move(hashStep), std::move(loadStep), {}, {}, {}, {}})
{
}

HostService::HostService(
    juce::ApplicationProperties& settings,
    TestHooks hooks)
    : settings_(settings),
      hashStep_(std::move(hooks.hash)),
      loadStep_(std::move(hooks.load)),
      parameterListStep_(std::move(hooks.parameterList)),
      stateStep_(std::move(hooks.state)),
      setStateStep_(std::move(hooks.setState)),
      openAudioStep_(std::move(hooks.openAudio)),
      refreshAudioStep_(std::move(hooks.refreshAudio)),
      parameterValueStep_(std::move(hooks.setParameter)),
      parameterReadStep_(std::move(hooks.readParameter)),
      midiStep_(std::move(hooks.midi)),
      feedbackStep_(std::move(hooks.feedback)),
      parameterTextStep_(std::move(hooks.parameterText)),
      outputStep_(std::move(hooks.output)),
      reload_(std::make_unique<host::PresetReload>()),
      liveAudio_(std::make_unique<host::LiveAudio>())
{
}

HostService::~HostService()
{
    lifetime_.reset();
    static_cast<void>(revisions_.advance());
    stopAndClose();
    worker_.removeAllJobs(true, 20000, nullptr);
}

void HostService::start(const std::filesystem::path& setupVst3Target)
{
    if (started_)
        return;
    started_ = true;

    beginLoad(
        pluginBundleFromSelection(
            resolvePluginPath(settingPath(settings_), setupVst3Target)),
        false);
}

void HostService::selectPlugin()
{
    const auto start = juce::File(
        juce::String(loadingBundle_.wstring().c_str()));
    chooser_ = std::make_unique<juce::FileChooser>(
        "Select ROLI Studio Player VST3",
        start.exists() ? start : juce::File(),
        "*.vst3",
        true);

    const auto weakLifetime = std::weak_ptr<int>(lifetime_);
    chooser_->launchAsync(
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectDirectories,
        [this, weakLifetime](const juce::FileChooser& chooser)
        {
            if (weakLifetime.expired())
                return;

            const auto result = chooser.getResult();
            if (result == juce::File())
                return;
            loadBundle(
                pluginBundleFromSelection(std::filesystem::path(
                    result.getFullPathName().toWideCharPointer())),
                true);
        });
}

void HostService::loadBundle(
    const std::filesystem::path& bundle,
    const bool saveSelection)
{
    beginLoad(bundle, saveSelection);
}

void HostService::setStatusCallback(
    std::function<void(const ui::HostStatusModel&)> callback)
{
    statusCallback_ = std::move(callback);
}

void HostService::setRuntimeLog(solstice::win::RuntimeLog* log)
{
    log_ = log;
}

void HostService::setPresetContext(HostPresetContext context)
{
    nextPresetContext_ = std::move(context);
}

host::HostResult HostService::setDocument(
    std::shared_ptr<const solstice::preset::PresetDocument> document)
{
    if (document == nullptr || ! solstice::preset::playable(*document))
        return {"The preset document is invalid."};
    document_ = std::move(document);
    return {};
}

host::HostResult HostService::reloadDocument(
    std::shared_ptr<const solstice::preset::PresetDocument> document,
    std::vector<host::PresetReadbackField> expectedFields,
    const bool preserveLiveValues)
{
    const auto result = setDocument(std::move(document));
    if (! result.ok())
        return result;
    if (! hasSession())
        return {};

    const bool isReplacement = expectedFields.empty();
    if (isReplacement)
    {
        clearDebounce();
        if (reloadActive_)
        {
            pendingIsReplacement_ = true;
            pendingExpectedFields_.clear();
            pendingDocument_ = document_;
            pendingPresetContext_ = nextPresetContext_;
            pendingPreservesLiveValues_ =
                pendingPreservesLiveValues_ && preserveLiveValues;
            return {};
        }

        startReload(document_, {}, preserveLiveValues, 0, true);
        return {};
    }

    if (! debouncePending_ && reloadActive_ && pendingDocument_ == nullptr)
        debouncedExpectedFields_ = activeExpectedFields_;
    mergeFields(debouncedExpectedFields_, expectedFields);
    debouncedDocument_ = document_;
    debouncedPresetContext_ = nextPresetContext_;
    debouncedPreservesLiveValues_ = debouncePending_
        ? (debouncedPreservesLiveValues_ && preserveLiveValues)
        : preserveLiveValues;
    debouncePending_ = true;
    showStatus(ui::HostState::Loading, "VST3 Loading", "Updating sound...");
    debounceTimer_.schedule(singleFieldReloadDebounceMilliseconds);
    return {};
}

host::HostResult HostService::setMacroValue(
    const int macro,
    const double value)
{
    if (macro < 0 || macro >= ui::liveMacroCount
        || ! std::isfinite(value)
        || value < 0.0 || value > 1.0)
        return {"The live macro value is invalid."};
    if (! performanceParameters_.has_value() || ! hasSession())
        return {"The host is not ready for live macros."};

    const auto parameter =
        macroParameters(*performanceParameters_)
            [static_cast<std::size_t>(macro)];
    const auto result = parameterValueStep_
        ? parameterValueStep_(*parameter, static_cast<float>(value))
        : session_ != nullptr
            ? session_->setParameterValue(
                *parameter, static_cast<float>(value))
            : host::HostResult {"The host session is not loaded."};
    if (result.ok())
        liveMacroValues_[static_cast<std::size_t>(macro)] = value;
    return result;
}

host::HostResult HostService::writeParameter(
    const host::PerformanceParameter& parameter,
    const double value)
{
    return parameterValueStep_
        ? parameterValueStep_(parameter, static_cast<float>(value))
        : session_ != nullptr
            ? session_->setParameterValue(parameter, static_cast<float>(value))
            : host::HostResult {"The host session is not loaded."};
}

host::HostResult HostService::setOutputLevel(const double value)
{
    if (! std::isfinite(value) || value < 0.0 || value > 1.0)
        return {"The output level is invalid."};
    if (performanceParameters_.has_value() && hasSession())
    {
        const auto result = writeParameter(performanceParameters_->level, value);
        if (! result.ok())
            return result;
    }
    outputLevel_ = value;
    if (auto* file = userSettings(settings_))
    {
        file->setValue(outputLevelKey, value);
        file->saveIfNeeded();
    }
    return {};
}

std::optional<double> HostService::outputLevel() const
{
    if (outputLevel_.has_value())
        return outputLevel_;
    if (auto* file = userSettings(settings_); file != nullptr && file->containsKey(outputLevelKey))
        return juce::jlimit(0.0, 1.0, file->getDoubleValue(outputLevelKey));
    return std::nullopt;
}

std::function<juce::String(double)> HostService::outputLevelFormat() const
{
    // The weak lifetime keeps a function that outlives the service from reading it.
    return [this, lifetime = std::weak_ptr<int>(lifetime_)](double value)
    {
        if (lifetime.expired() || ! performanceParameters_.has_value() || ! hasSession()
            || ! std::isfinite(value) || value < 0.0 || value > 1.0)
            return juce::String();
        const auto& parameter = performanceParameters_->level;
        const auto result = parameterTextStep_
            ? parameterTextStep_(parameter, static_cast<float>(value))
            : session_ != nullptr
                ? session_->parameterText(parameter, static_cast<float>(value))
                : host::ParameterTextResult {{"The host session is not loaded."}, {}};
        return result.ok() ? juce::String(result.text) : juce::String();
    };
}

host::HostResult HostService::applyOutputLevel()
{
    if (! performanceParameters_.has_value())
        return {"The host performance parameters are unavailable."};
    // A stored level goes to the plugin. Without one, the plugin value becomes the shown level.
    if (const auto level = outputLevel())
    {
        outputLevel_ = level;
        return writeParameter(performanceParameters_->level, *level);
    }
    const auto result = parameterReadStep_
        ? parameterReadStep_(performanceParameters_->level)
        : session_ != nullptr
            ? session_->readParameterValue(performanceParameters_->level)
            : host::ParameterValueResult {{"The host session is not loaded."}, 0.0F};
    if (result.ok())
        outputLevel_ = result.value;
    return result;
}

void HostService::resetMidi()
{
    ignoredPianoVoices_.insert(
        activePianoVoices_.begin(),
        activePianoVoices_.end());
    activePianoVoices_.clear();
    liveAudio_->resetMidi();
}

juce::AudioDeviceManager* HostService::audioDevices() noexcept
{
    return audioOpen_ && session_ != nullptr ? &liveAudio_->devices() : nullptr;
}

host::MpeLayout HostService::mpeLayout() const
{
    host::MpeLayout layout;
    if (auto* file = userSettings(settings_))
    {
        layout.enabled = file->getBoolValue(mpeEnabledKey, layout.enabled);
        layout.upperZone = file->getBoolValue(mpeUpperZoneKey, layout.upperZone);
        layout.memberChannels = file->getIntValue(mpeChannelsKey, layout.memberChannels);
    }
    layout.memberChannels = layout.members();
    return layout;
}

host::HostResult HostService::setMpeLayout(const host::MpeLayout& layout)
{
    if (auto* file = userSettings(settings_))
    {
        file->setValue(mpeEnabledKey, layout.enabled);
        file->setValue(mpeUpperZoneKey, layout.upperZone);
        file->setValue(mpeChannelsKey, layout.members());
        file->saveIfNeeded();
    }
    ignoredPianoVoices_.insert(activePianoVoices_.begin(), activePianoVoices_.end());
    activePianoVoices_.clear();
    liveAudio_->setMpeLayout(mpeLayout());
    return performanceParameters_.has_value() && hasSession() ? applyMpeLayout() : host::HostResult {};
}

host::HostResult HostService::applyMpeLayout()
{
    // A plugin without the MPE parameters keeps its own settings. The MPE Configuration Message still applies.
    if (! mpeParameters_.found)
        return {};
    const auto values = host::mpeParameterValues(mpeLayout());
    const std::array<const host::PerformanceParameter*, 5> parameters {
        &mpeParameters_.enabled, &mpeParameters_.zoneType, &mpeParameters_.channels,
        &mpeParameters_.firstChannel, &mpeParameters_.lastChannel };
    for (std::size_t index = 0; index < parameters.size(); ++index)
        if (const auto result = writeParameter(*parameters[index], values[index]); ! result.ok())
            return result;
    return {};
}

host::LiveAudioSettings HostService::audioSettings() const
{
    host::LiveAudioSettings result;
    result.mpe = mpeLayout();
    if (auto* file = userSettings(settings_))
        result.deviceState = file->getValue(deviceStateKey);
    result.disabledMidiInputs = disabledInputs(settings_);
    return result;
}

void HostService::setMidiInputEnabled(
    const juce::String& identifier,
    const bool enabled)
{
    if (audioDevices() != nullptr)
        liveAudio_->setMidiInputEnabled(identifier, enabled);

    auto disabled = disabledInputs(settings_);
    disabled.erase(std::remove(disabled.begin(), disabled.end(), identifier), disabled.end());
    if (! enabled)
        disabled.push_back(identifier);
    if (auto* file = userSettings(settings_))
    {
        juce::StringArray lines;
        for (const auto& item : disabled)
            lines.add(item);
        file->setValue(disabledInputsKey, lines.joinIntoString("\n"));
        file->saveIfNeeded();
    }
}

void HostService::saveAudioSettings()
{
    auto* devices = audioDevices();
    auto* file = userSettings(settings_);
    if (devices == nullptr || file == nullptr)
        return;
    const auto state = devices->createStateXml();
    file->setValue(deviceStateKey, state != nullptr ? state->toString() : juce::String());
    file->saveIfNeeded();
}

void HostService::resetAudioSettings()
{
    if (auto* file = userSettings(settings_))
    {
        file->removeValue(deviceStateKey);
        file->removeValue(disabledInputsKey);
        file->removeValue(mpeEnabledKey);
        file->removeValue(mpeUpperZoneKey);
        file->removeValue(mpeChannelsKey);
        file->saveIfNeeded();
    }
    liveAudio_->setMpeLayout(mpeLayout());
    if (performanceParameters_.has_value() && hasSession())
        static_cast<void>(applyMpeLayout());
    auto* devices = audioDevices();
    if (devices == nullptr)
        return;
    static_cast<void>(devices->initialiseWithDefaultDevices(0, 2));
    for (const auto& device : juce::MidiInput::getAvailableDevices())
        liveAudio_->setMidiInputEnabled(device.identifier, true);
}

ui::LiveMacros HostService::liveMacros() const
{
    ui::LiveMacros result;
    result.values = liveMacroValues_;
    result.available =
        performanceParameters_.has_value() && hasSession();
    return result;
}

host::HostMidiCommandResult HostService::pianoGesture(
    const ui::PianoGestureAction& action)
{
    host::HostMidiCommandResult result;
    const auto send = [this, &result](
                          const host::HostMidiCommand& command)
    {
        const auto next = midiStep_
            ? midiStep_(command)
            : liveAudio_->sendLocalMidi(command);
        if (! next.accepted)
            result = next;
        return next.accepted;
    };
    const auto voiceId = pianoVoice(action.pointer);
    if (action.phase == ui::PianoGesturePhase::Start
        && ! pianoReady_)
    {
        ignoredPianoVoices_.insert(voiceId);
        return result;
    }
    if (action.phase != ui::PianoGesturePhase::Start
        && ignoredPianoVoices_.count(voiceId) != 0)
        return result;
    if (action.note < 0 || action.note > 127)
    {
        result.error = "The piano note is invalid.";
        return result;
    }

    if (action.phase == ui::PianoGesturePhase::Start)
    {
        if (! send({host::HostMidiCommand::Kind::NoteStart,
                    voiceId, action.note, action.strike}))
        {
            ignoredPianoVoices_.insert(voiceId);
            return result;
        }
        ignoredPianoVoices_.erase(voiceId);
        activePianoVoices_.insert(voiceId);
    }
    else if (action.phase == ui::PianoGesturePhase::End)
    {
        if (! send({host::HostMidiCommand::Kind::NoteEnd,
                    voiceId, action.note, action.lift}))
        {
            activePianoVoices_.erase(voiceId);
            ignoredPianoVoices_.insert(voiceId);
            return result;
        }
        activePianoVoices_.erase(voiceId);
        ignoredPianoVoices_.insert(voiceId);
        result.accepted = true;
        return result;
    }

    if (action.press != 0
        && ! send({host::HostMidiCommand::Kind::Pressure,
                   voiceId, action.note, action.press}))
    {
        activePianoVoices_.erase(voiceId);
        ignoredPianoVoices_.insert(voiceId);
        return result;
    }
    if (action.glide != 0.0
        && ! send({host::HostMidiCommand::Kind::PitchBend,
                   voiceId, action.note,
                   pitchBendValue(
                       action.glide,
                       liveAudio_->pitchBendRange())}))
    {
        activePianoVoices_.erase(voiceId);
        ignoredPianoVoices_.insert(voiceId);
        return result;
    }
    if (action.slide != 64
        && ! send({host::HostMidiCommand::Kind::Slide,
                   voiceId, action.note, action.slide}))
    {
        activePianoVoices_.erase(voiceId);
        ignoredPianoVoices_.insert(voiceId);
        return result;
    }
    result.accepted = true;
    return result;
}

host::HostMidiFeedbackSnapshot HostService::feedback() const
{
    return feedbackStep_
        ? feedbackStep_()
        : liveAudio_->feedback();
}

std::optional<host::LiveOutputSnapshot> HostService::outputSnapshot()
{
    if (outputStep_)
        return outputStep_();
    if (! audioOpen_ || liveAudio_ == nullptr)
        return std::nullopt;
    return liveAudio_->outputSnapshot();
}

bool HostService::pianoReady() const noexcept
{
    return pianoReady_;
}

void HostService::receiveExternalMidi(
    const std::string_view sourceId,
    const juce::MidiMessage& message)
{
    liveAudio_->receiveExternalMidi(sourceId, message);
}

const std::optional<host::PerformanceParameters>&
HostService::performanceParameters() const noexcept
{
    return performanceParameters_;
}

std::uint64_t HostService::generation() const noexcept
{
    return revisions_.accepts(timerRevision_)
        ? timerRevision_ : 0;
}

void HostService::timerStepForTesting(const std::uint64_t revision)
{
    stepTimer(revision);
}

void HostService::reloadActionForTesting(
    const std::uint64_t revision,
    const host::PresetReloadAction& action)
{
    runReloadAction(revision, loadingBundle_, saveSelection_, action);
}

void HostService::beginLoad(
    const std::filesystem::path& selectedBundle,
    const bool saveSelection)
{
    const auto revision = revisions_.advance();
    if (log_ != nullptr)
        log_->write("host_load", {
            { "basename", selectedBundle.filename().u8string() },
            { "revision", std::to_string(revision) },
            { "outcome", "start" }
        });
    timerRevision_ = revision;
    loadingBundle_ = selectedBundle;
    saveSelection_ = saveSelection;
    performanceParameters_.reset();
    reloadActive_ = false;
    pendingDocument_.reset();
    pendingIsReplacement_ = false;
    activeExpectedFields_.clear();
    pendingExpectedFields_.clear();
    liveMacroValues_.fill(0.0);
    showStatus(ui::HostState::Loading, "VST3 Loading");
    stopAndClose();

    const auto weakLifetime = std::weak_ptr<int>(lifetime_);
    worker_.addJob(
        [this, weakLifetime, revision, selectedBundle, saveSelection]
        {
            std::string error;
            try
            {
                error = hashStep_ ? hashStep_(selectedBundle)
                                  : checkPatchedBundle(selectedBundle);
            }
            catch (const std::exception& exception)
            {
                error = std::string("VST3 hash check failed: ")
                        + exception.what();
            }
            catch (...)
            {
                error = "VST3 hash check failed.";
            }
            juce::MessageManager::callAsync(
                [this, weakLifetime, revision, selectedBundle,
                 saveSelection, error = std::move(error)]() mutable
                {
                    if (weakLifetime.expired()
                        || ! revisions_.accepts(revision))
                        return;
                    publishHashResult(revision, selectedBundle,
                                      saveSelection, std::move(error));
                });
        });
}

void HostService::publishHashResult(
    const std::uint64_t revision,
    const std::filesystem::path& bundle,
    const bool saveSelection,
    std::string error)
{
    if (! revisions_.accepts(revision))
        return;
    if (! error.empty())
    {
        showError(std::move(error));
        return;
    }
    try
    {
        if (loadStep_)
        {
            loadStep_(revision, bundle, saveSelection);
            testSessionLoaded_ = true;
            finishPluginLoad(revision, bundle, saveSelection);
        }
        else
            loadPlugin(revision, bundle, saveSelection);
    }
    catch (const std::exception& exception)
    {
        showError(std::string("VST3 load failed: ") + exception.what());
    }
    catch (...)
    {
        showError("VST3 load failed.");
    }
}

void HostService::loadPlugin(
    const std::uint64_t revision,
    const std::filesystem::path& bundle,
    const bool saveSelection)
{
    if (! revisions_.accepts(revision))
        return;

    if (log_ != nullptr)
        log_->write("host_load", {
            { "basename", bundle.filename().u8string() },
            { "revision", std::to_string(revision) },
            { "outcome", "before-call" }
        });
    solstice::win::setHostCrashContext(revision, "plugin_load");
    auto loaded = host::HostSession::load(bundle);
    solstice::win::clearHostCrashContext();
    if (log_ != nullptr)
        log_->write("host_load", {
            { "basename", bundle.filename().u8string() },
            { "revision", std::to_string(revision) },
            { "outcome", loaded.ok() ? "success" : "error" }
        });
    if (! loaded.ok())
    {
        showError(std::move(loaded.error));
        return;
    }
    session_ = std::move(loaded.session);
    finishPluginLoad(revision, bundle, saveSelection);
}

void HostService::finishPluginLoad(
    const std::uint64_t revision,
    const std::filesystem::path&,
    const bool)
{
    if (! revisions_.accepts(revision) || ! hasSession())
        return;

    const auto parameters = listParameters();
    if (! parameters.ok())
    {
        showError(parameters.error);
        return;
    }

    const auto performance = host::findPerformanceParameters(parameters);
    if (! performance.ok())
    {
        showError(performance.error);
        return;
    }
    performanceParameters_ = performance;
    mpeParameters_ = host::findMpeParameters(parameters);

    if (document_ == nullptr)
    {
        const auto uuid = solstice::preset::newPresetUuid();
        const auto parsed = solstice::preset::parse(
            solstice::preset::emitCanonical(
                solstice::preset::baseline(), uuid));
        if (! parsed.valid())
        {
            showError(firstDiagnostic(parsed.diagnostics()).toStdString());
            return;
        }
        document_ = parsed.document;
    }
    if (! solstice::preset::playable(*document_))
    {
        showError("The current preset document is invalid.");
        return;
    }

    startReload(
        document_, {}, false,
        host::presetReloadFirstLoadSettlePolls, true);
}

void HostService::runReloadAction(
    const std::uint64_t revision,
    const std::filesystem::path& bundle,
    const bool saveSelection,
    const host::PresetReloadAction& action)
{
    if (! revisions_.accepts(revision)
        || action.revision != revision
        || ! hasSession())
        return;

    switch (action.kind)
    {
    case host::PresetReloadAction::Kind::SetState:
    {
        const auto result = writeState(action.state);
        if (! result.ok())
        {
            showError(result.error);
            return;
        }
        timerRevision_ = revision;
        startTimer(host::presetReloadPollIntervalMilliseconds);
        break;
    }
    case host::PresetReloadAction::Kind::Poll:
        timerRevision_ = revision;
        startTimer(host::presetReloadPollIntervalMilliseconds);
        break;
    case host::PresetReloadAction::Kind::Done:
    {
        stopTimer();
        if (audioOpen_)
        {
            const auto refreshed = refreshAudio();
            if (! refreshed.ok())
            {
                showError(refreshed.error);
                return;
            }
        }
        if (! action.mismatches.empty() && log_ != nullptr)
        {
            for (const auto& mismatch : action.mismatches)
            {
                auto fields = logFields(activePresetContext_);
                fields.emplace_back("step", "reload_mismatch");
                fields.emplace_back("outcome", "mismatch");
                fields.emplace_back("field", mismatch.id);
                fields.emplace_back("expected", mismatch.expected);
                fields.emplace_back("readback", mismatch.readback);
                log_->write("host_reload", fields);
            }
        }
        if (! activePreservesLiveValues_)
        {
            const auto read = readMacroValues();
            if (! read.ok())
            {
                showError(read.error);
                return;
            }
        }
        else
        {
            const auto restored = writeMacroValues();
            if (! restored.ok())
            {
                showError(restored.error);
                return;
            }
        }

        if (const auto level = applyOutputLevel(); ! level.ok())
        {
            showError(level.error);
            return;
        }
        if (const auto mpe = applyMpeLayout(); ! mpe.ok())
        {
            showError(mpe.error);
            return;
        }

        finishReload();
        if (reloadActive_ || ! hasSession())
            return;

        if (! audioOpen_)
        {
            const auto opened = openAudio();
            if (! opened.ok())
            {
                showError(opened.error);
                return;
            }
            audioOpen_ = true;
        }
        pianoReady_ = true;

        if (saveSelection)
        {
            auto* file = settings_.getUserSettings();
            file->setValue("host.pluginPath",
                           juce::String(bundle.wstring().c_str()));
            file->saveIfNeeded();
        }
        if (debouncePending_)
            return;
        if (! action.mismatches.empty())
        {
            const auto& first = action.mismatches.front();
            showStatus(
                ui::HostState::Ready,
                "VST3 Ready",
                juce::String("The plugin did not keep field ")
                    + juce::String(first.id)
                    + ". Expected " + juce::String(first.expected)
                    + ", got " + juce::String(first.readback) + ".");
        }
        else
        {
            showStatus(ui::HostState::Ready, "VST3 Ready",
                       juce::String(bundle.wstring().c_str()));
        }
        break;
    }
    case host::PresetReloadAction::Kind::Failed:
        if (log_ != nullptr)
        {
            auto fields = logFields(activePresetContext_);
            fields.emplace_back("step", "reload_error");
            fields.emplace_back("outcome", "error");
            fields.emplace_back("error", action.error);
            log_->write("host_reload", fields);
            for (const auto& mismatch : action.mismatches)
            {
                auto mismatchFields = logFields(activePresetContext_);
                mismatchFields.emplace_back("step", "reload_mismatch");
                mismatchFields.emplace_back("outcome", "mismatch");
                mismatchFields.emplace_back("field", mismatch.id);
                mismatchFields.emplace_back("expected", mismatch.expected);
                mismatchFields.emplace_back("readback", mismatch.readback);
                log_->write("host_reload", mismatchFields);
            }
        }
        showError(action.error);
        break;
    }
}

void HostService::timerCallback()
{
    stepTimer(timerRevision_);
}

void HostService::stepTimer(const std::uint64_t revision)
{
    if (! revisions_.accepts(revision) || ! hasSession())
        return;

    try
    {
        const auto readback = readState();
        if (! readback.ok())
        {
            showError(readback.error);
            return;
        }

        runReloadAction(revision, loadingBundle_, saveSelection_,
                        reload_->onReadback(readback));
    }
    catch (const std::exception& exception)
    {
        showError(std::string("VST3 state reload failed: ")
                  + exception.what());
    }
    catch (...)
    {
        showError("VST3 state reload failed.");
    }
}

void HostService::onDebounceTimer()
{
    if (! debouncePending_ || ! hasSession())
    {
        clearDebounce();
        return;
    }
    if (reloadActive_)
        return;

    auto document = std::move(debouncedDocument_);
    auto fields = std::move(debouncedExpectedFields_);
    const auto preserve = debouncedPreservesLiveValues_;
    nextPresetContext_ = std::move(debouncedPresetContext_);
    clearDebounce();

    startReload(std::move(document), std::move(fields), preserve, 0, false);
}

void HostService::clearDebounce()
{
    debounceTimer_.cancel();
    debouncePending_ = false;
    debouncedDocument_.reset();
    debouncedExpectedFields_.clear();
    debouncedPreservesLiveValues_ = true;
    debouncedPresetContext_ = {};
}

void HostService::stopAndClose()
{
    stopTimer();
    clearDebounce();
    ignoredPianoVoices_.insert(
        activePianoVoices_.begin(),
        activePianoVoices_.end());
    activePianoVoices_.clear();
    liveAudio_->close();
    session_.reset();
    testSessionLoaded_ = false;
    reloadActive_ = false;
    activeReloadOperation_ = 0;
    activePresetContext_ = {};
    pendingDocument_.reset();
    pendingIsReplacement_ = false;
    pendingPresetContext_ = {};
    activeExpectedFields_.clear();
    pendingExpectedFields_.clear();
    performanceParameters_.reset();
    mpeParameters_ = {};
    audioOpen_ = false;
    pianoReady_ = false;
}

void HostService::startReload(
    std::shared_ptr<const solstice::preset::PresetDocument> document,
    std::vector<host::PresetReadbackField> expectedFields,
    const bool preserveLiveValues,
    const int settlePolls,
    const bool isReplacement)
{
    if (document == nullptr || ! hasSession())
        return;

    const auto operation = ++nextReloadOperation_;
    activeReloadOperation_ = operation;
    activePresetContext_ = nextPresetContext_;
    if (activePresetContext_.version.empty())
        activePresetContext_.version = document->version().value;
    logHostCall("reload", "start", activePresetContext_);

    if (isReplacement)
    {
        ignoredPianoVoices_.insert(
            activePianoVoices_.begin(),
            activePianoVoices_.end());
        activePianoVoices_.clear();
        pianoReady_ = false;
        liveAudio_->releaseLocalNotes();
    }
    const auto currentState = readState();
    if (! currentState.ok())
    {
        showError(currentState.error);
        return;
    }
    reloadActive_ = true;
    activePreservesLiveValues_ = preserveLiveValues;
    activeExpectedFields_ = expectedFields;
    const auto effectiveSettlePolls =
        audioOpen_ ? std::max (settlePolls, 1) : settlePolls;
    const auto action = reload_->start(
        timerRevision_, *document, currentState, effectiveSettlePolls,
        std::move(expectedFields));
    runReloadAction(
        timerRevision_, loadingBundle_, saveSelection_, action);
}

void HostService::finishReload()
{
    logHostCall("reload", "success", activePresetContext_);
    reloadActive_ = false;
    activeExpectedFields_.clear();
    activeReloadOperation_ = 0;
    if (pendingDocument_ != nullptr)
    {
        auto document = std::move(pendingDocument_);
        auto fields = std::move(pendingExpectedFields_);
        pendingExpectedFields_.clear();
        const auto isReplacement = pendingIsReplacement_ || fields.empty();
        pendingIsReplacement_ = false;
        const auto preserve = pendingPreservesLiveValues_;
        nextPresetContext_ = std::move(pendingPresetContext_);
        pendingPresetContext_ = {};
        pendingPreservesLiveValues_ = true;
        startReload(std::move(document), std::move(fields), preserve, 0, isReplacement);
        return;
    }
    if (debouncePending_ && ! debounceTimer_.active())
    {
        auto document = std::move(debouncedDocument_);
        auto fields = std::move(debouncedExpectedFields_);
        const auto preserve = debouncedPreservesLiveValues_;
        nextPresetContext_ = std::move(debouncedPresetContext_);
        clearDebounce();
        startReload(std::move(document), std::move(fields), preserve, 0, false);
    }
}

host::HostResult HostService::writeMacroValues()
{
    if (! performanceParameters_.has_value())
        return {"The host performance parameters are unavailable."};
    const auto parameters = macroParameters(*performanceParameters_);
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        const auto value =
            static_cast<float>(liveMacroValues_[index]);
        const auto result = parameterValueStep_
            ? parameterValueStep_(*parameters[index], value)
            : session_ != nullptr
                ? session_->setParameterValue(
                    *parameters[index], value)
                : host::HostResult {
                    "The host session is not loaded." };
        if (! result.ok())
            return result;
    }
    return {};
}

host::HostResult HostService::readMacroValues()
{
    if (! performanceParameters_.has_value())
        return {"The host performance parameters are unavailable."};
    const auto parameters = macroParameters(*performanceParameters_);
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        const auto result = parameterReadStep_
            ? parameterReadStep_(*parameters[index])
            : session_ != nullptr
                ? session_->readParameterValue(*parameters[index])
                : host::ParameterValueResult {
                    {"The host session is not loaded."}, 0.0F };
        if (! result.ok())
            return result;
        liveMacroValues_[index] = result.value;
    }
    return {};
}

host::ParameterResult HostService::listParameters()
{
    if (loadStep_ && parameterListStep_)
        return parameterListStep_();
    if (session_ != nullptr)
        return session_->listParameters();
    return {{"Host session is not loaded."}, {}};
}

host::PluginStateBlob HostService::readState()
{
    logHostCall("state_read", "before", activePresetContext_);
    solstice::win::setHostCrashContext(activeReloadOperation_, "state_read");
    host::PluginStateBlob result;
    if (loadStep_ && stateStep_)
        result = stateStep_();
    else if (session_ != nullptr)
        result = session_->getState();
    else
        result = {{}, "Host session is not loaded."};
    solstice::win::clearHostCrashContext();
    logHostCall("state_read", result.ok() ? "after-success" : "after-error",
                activePresetContext_);
    return result;
}

host::HostResult HostService::writeState(
    const host::PluginStateBlob& state)
{
    logHostCall("state_write", "before", activePresetContext_);
    solstice::win::setHostCrashContext(
        activeReloadOperation_, "setStateInformation");
    host::HostResult result;
    if (loadStep_)
        result = setStateStep_ ? setStateStep_(state)
                             : host::HostResult {"Host session is not loaded."};
    else if (session_ != nullptr)
        result = session_->setState(state);
    else
        result = {"Host session is not loaded."};
    solstice::win::clearHostCrashContext();
    logHostCall("state_write", result.ok() ? "after-success" : "after-error",
                activePresetContext_);
    return result;
}

host::HostResult HostService::openAudio()
{
    if (loadStep_)
        return openAudioStep_ ? openAudioStep_()
                              : host::HostResult {"Host session is not loaded."};
    if (session_ != nullptr)
        return liveAudio_->open(*session_, audioSettings());
    return {"Host session is not loaded."};
}

host::HostResult HostService::refreshAudio()
{
    if (loadStep_)
        return refreshAudioStep_ ? refreshAudioStep_()
                                 : host::HostResult {};
    if (session_ != nullptr)
        return liveAudio_->refresh();
    return {"Host session is not loaded."};
}

bool HostService::hasSession() const noexcept
{
    return session_ != nullptr || testSessionLoaded_;
}

void HostService::showError(std::string detail)
{
    if (reloadActive_)
        logHostCall("reload", "error", activePresetContext_);
    stopAndClose();
    showStatus(ui::HostState::Error, "VST3 Error",
               juce::String(std::move(detail)));
}

void HostService::showStatus(
    const ui::HostState state,
    juce::String text,
    juce::String detail)
{
    if (log_ != nullptr)
        log_->write("host_status", {
            { "state", state == ui::HostState::Loading ? "loading"
                     : state == ui::HostState::Ready ? "ready" : "error" },
            { "outcome", state == ui::HostState::Error ? "error" : "changed" }
        });
    if (statusCallback_ != nullptr)
        statusCallback_({state, std::move(text), std::move(detail)});
}

std::vector<std::pair<std::string, std::string>> HostService::logFields(
    const HostPresetContext& context) const
{
    return {
        { "operation", std::to_string(activeReloadOperation_) },
        { "basename", context.basename },
        { "version", context.version },
        { "access", context.access }
    };
}

void HostService::logHostCall(
    const char* step,
    const char* outcome,
    const HostPresetContext& context)
{
    if (log_ == nullptr)
        return;
    auto fields = logFields(context);
    fields.emplace_back("step", step);
    fields.emplace_back("outcome", outcome);
    log_->write("host_reload", fields);
}
} // namespace solstice::app
