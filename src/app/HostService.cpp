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
#include <charconv>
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
constexpr const char* quarterTonesKey = "midi.quarterTones";
constexpr const char* tuningModeKey = "midi.tuningMode";
constexpr const char* maqamProfileKey = "midi.maqamProfile";
constexpr const char* maqamTonicKey = "midi.maqamTonic";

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

// A new preset without a file has no name in the preset context.
std::string presetLabel(const std::string& name)
{
    return name.empty() ? std::string("the preset") : name;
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
      candidateParameterValueStep_(
          std::move(hooks.setCandidateParameter)),
      parameterReadStep_(std::move(hooks.readParameter)),
      midiStep_(std::move(hooks.midi)),
      feedbackStep_(std::move(hooks.feedback)),
      parameterTextStep_(std::move(hooks.parameterText)),
      outputStep_(std::move(hooks.output)),
      compileEngineStep_(std::move(hooks.compileEngine)),
      publishEngineStep_(std::move(hooks.publishEngine)),
      acceptEngineStep_(std::move(hooks.acceptEngine)),
      openEngineStep_(std::move(hooks.openEngine)),
      rejectEngineStep_(std::move(hooks.rejectEngine)),
      resetEngineStep_(std::move(hooks.resetEngine)),
      nativePerformanceStep_(std::move(hooks.nativePerformance)),
      reload_(std::make_unique<host::PresetReload>()),
      liveAudio_(std::make_unique<host::LiveAudio>())
{
    const auto lifetime = std::weak_ptr<int>(lifetime_);
    liveAudio_->setDelayStorageCallback([this, lifetime](const std::size_t slot) {
        if (! lifetime.expired())
            delayStorageStatus(slot);
    });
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
    setupVst3Target_ = setupVst3Target;
    if (document_ == nullptr)
    {
        const auto parsed = solstice::preset::parse(
            solstice::preset::emitInitMpe(solstice::preset::newPresetUuid()));
        if (! parsed.valid())
        {
            showError(firstDiagnostic(parsed.diagnostics()).toStdString());
            return;
        }
        document_ = parsed.document;
    }
    const auto result = selectAudioEngine(AudioEngine::Solstice);
    if (! result.ok())
        showError(result.error);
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
    const bool nativeEngine =
        activeAudioEngine_ == AudioEngine::Solstice
        || (requestedAudioEngine_ == AudioEngine::Solstice
            && audioEnginePhase_ == AudioEnginePhase::Loading);
    if (! hasSession() && ! nativeEngine)
        return {};
    const bool isReplacement = expectedFields.empty();
    if (isReplacement && ! nativeEngine)
        beginPresetTransition(nativeEngine);
    if (nativeEngine && isReplacement)
    {
        clearDebounce();
        return selectAudioEngine(AudioEngine::Solstice);
    }
    if (nativeEngine)
    {
        clearDebounce();
        return requestAudioEngine(AudioEngine::Solstice, true);
    }

    if (isReplacement)
    {
        clearDebounce();
        if (reloadActive_)
        {
            pendingExpectedFields_.clear();
            pendingDocument_ = document_;
            pendingPresetContext_ = nextPresetContext_;
            pendingPreservesLiveValues_ =
                pendingPreservesLiveValues_ && preserveLiveValues;
            return {};
        }

        startReload(document_, {}, preserveLiveValues, 0);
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

host::HostResult HostService::selectAudioEngine(const AudioEngine engine)
{
    return requestAudioEngine(engine, false);
}

host::HostResult HostService::switchAudioEngine(const AudioEngine engine)
{
    if (activeAudioEngine_ == engine && requestedAudioEngine_ == engine
        && audioEnginePhase_ == AudioEnginePhase::Ready
        && engineSwapGeneration_ == 0 && ! reloadActive_
        && loadingBundle_ == activeBundle_)
        return {};
    resetMidi();

    if (engine == AudioEngine::Solstice)
    {
        // A VST3 load that has not finished must not replace the Solstice engine later.
        timerRevision_ = revisions_.advance();
        stopAndClose(true);
        discardCandidateMetadata();
        preserveAudioOnLoadError_ = false;
        loadingBundle_ = activeBundle_;
        saveSelection_ = activeSaveSelection_;
        return selectAudioEngine(AudioEngine::Solstice);
    }

    if (audioOpen_ && (session_ != nullptr || testSessionLoaded_)
        && ! activeBundle_.empty())
        return selectAudioEngine(AudioEngine::RoliStudioPlayer);
    const auto bundle = resolvePluginPath(settingPath(settings_), setupVst3Target_);
    if (bundle.empty())
    {
        selectPlugin();
        return {};
    }
    loadBundle(bundle, false);
    return {};
}

host::HostResult HostService::requestAudioEngine(
    const AudioEngine engine, const bool settingsEdit)
{
    if (document_ == nullptr)
        return {"No preset is ready for an engine change."};
    if (engine == AudioEngine::RoliStudioPlayer
        && (! audioOpen_ || ! hasSession()))
        return {"The ROLI Studio Player engine is not loaded."};

    const auto requestRevision = ++engineRequestRevision_;
    latestEngineRequest_.store(requestRevision, std::memory_order_release);
    const bool liveEdit = settingsEdit
        && activeAudioEngine_ == AudioEngine::Solstice;
    nativeEditRequest_ = liveEdit ? requestRevision : 0;
    requestedAudioEngine_ = engine;
    if (! liveEdit || audioEnginePhase_ != AudioEnginePhase::Ready)
        audioEnginePhase_ = AudioEnginePhase::Loading;
    audioEngineError_.clear();
    nativePresetName_ = std::filesystem::u8path(nextPresetContext_.basename).stem().u8string();
    if (! liveEdit)
        beginPresetTransition(engine == AudioEngine::Solstice);

    if (engineSwapGeneration_ != 0)
    {
        const bool rejected = rejectEngineStep_
            ? rejectEngineStep_(engineSwapGeneration_)
            : liveAudio_->rejectPublishedState(
                engineSwapGeneration_);
        if (rejected)
        {
            engineSwapTimer_.cancel();
            engineSwapGeneration_ = 0;
            pendingNativeDocument_.reset();
        }
        else if (acceptEngineStep_
            ? acceptEngineStep_(engineSwapGeneration_)
            : liveAudio_->acceptPublishedState(
                engineSwapGeneration_))
        {
            completeEngineSwap();
        }
    }

    if (engine == AudioEngine::RoliStudioPlayer)
    {
        if (! hasSession() || activeBundle_.empty())
            return {"The ROLI Studio Player engine is not loaded."};
        if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer)
        {
            audioEnginePhase_ = AudioEnginePhase::Ready;
            audioEngineError_.clear();
            finishPresetTransition();
            showStatus(ui::HostState::Ready, "VST3 Ready");
            return {};
        }
        if (reloadActive_)
            return {};
        loadingBundle_ = activeBundle_;
        startReload(document_, {}, true, 1);
        return {};
    }

    const auto document = document_;
    const auto documentRevision = document->revision();
    const auto sampleRate = liveAudio_->sampleRate();
    const auto weakLifetime = std::weak_ptr<int>(lifetime_);
    const auto compile = compileEngineStep_;
    worker_.addJob(
        [this, weakLifetime, requestRevision, engine,
         documentRevision, document, sampleRate, compile]
        {
            if (latestEngineRequest_.load(std::memory_order_acquire)
                != requestRevision)
                return;
            auto result = compile
                ? compile(*document, sampleRate)
                : host::compilePresetEngine(*document, sampleRate);
            juce::MessageManager::callAsync(
                [this, weakLifetime, requestRevision, engine, documentRevision,
                 document, result = std::move(result)]() mutable
                {
                    if (weakLifetime.expired())
                        return;
                    publishCompiledEngine(
                        requestRevision, engine, documentRevision,
                        std::move(document), std::move(result));
                });
        });
    return {};
}

AudioEngineStatus HostService::audioEngineStatus() const noexcept
{
    return {activeAudioEngine_, requestedAudioEngine_,
            audioEnginePhase_, stateGeneration_, audioEngineError_};
}

void HostService::publishCompiledEngine(
    const std::uint64_t requestRevision,
    const AudioEngine engine,
    const std::uint64_t documentRevision,
    std::shared_ptr<const solstice::preset::PresetDocument> document,
    host::LiveAudioEngineResult result)
{
    if (requestRevision != engineRequestRevision_)
        return;
    if (document_ == nullptr
        || document_->revision() != documentRevision)
    {
        showNativeEngineError(
            "The preset changed before the engine candidate was ready.");
        return;
    }
    if (! result.ok())
    {
        showNativeEngineError(std::move(result.error));
        return;
    }

    const auto generation = stateGeneration_ + 1;
    result.engine->setStandaloneTempo(liveAudio_->standaloneTempo());
    if (! audioOpen_)
    {
        static_cast<void>(applyOutputLevel());
        const auto opened = openEngineStep_
            ? openEngineStep_(std::move(result.engine))
            : liveAudio_->open(
                std::move(result.engine), audioSettings());
        if (! opened.ok())
        {
            showNativeEngineError(opened.error);
            return;
        }
        audioOpen_ = true;
        stateGeneration_ = generation;
        nativeDocument_ = std::move(document);
        activeAudioEngine_ = engine;
        requestedAudioEngine_ = engine;
        audioEnginePhase_ = AudioEnginePhase::Ready;
        audioEngineError_.clear();
        finishPresetTransition();
        nativeErrorShown_ = false;
        showNativeReady();
        return;
    }

    const auto keepNotes = requestRevision == nativeEditRequest_
        && activeAudioEngine_ == AudioEngine::Solstice;
    const auto published = publishEngineStep_
        ? publishEngineStep_(std::move(result.engine), generation)
        : liveAudio_->publish(
            std::move(result.engine), generation, keepNotes);
    if (! published.ok())
    {
        showNativeEngineError(published.error);
        return;
    }
    engineSwapGeneration_ = generation;
    engineSwapTarget_ = engine;
    pendingNativeDocument_ = std::move(document);
    requestedAudioEngine_ = engine;
    engineSwapTimer_.schedule();
}

void HostService::pollEngineSwap()
{
    if (engineSwapGeneration_ == 0)
    {
        engineSwapTimer_.cancel();
        return;
    }
    const bool accepted = acceptEngineStep_
        ? acceptEngineStep_(engineSwapGeneration_)
        : liveAudio_->acceptPublishedState(engineSwapGeneration_);
    if (! accepted)
        return;
    completeEngineSwap();
}

void HostService::completeEngineSwap()
{
    engineSwapTimer_.cancel();
    stateGeneration_ = engineSwapGeneration_;
    const auto adoptedEngine = engineSwapTarget_;
    const auto latestRequest = requestedAudioEngine_;
    activeAudioEngine_ = adoptedEngine;
    nativeDocument_ = std::move(pendingNativeDocument_);
    if (adoptedEngine == AudioEngine::Solstice)
        static_cast<void>(applyOutputLevel());
    engineSwapGeneration_ = 0;
    if (latestRequest == adoptedEngine)
    {
        audioEnginePhase_ = AudioEnginePhase::Ready;
        audioEngineError_.clear();
        finishPresetTransition();
        if (adoptedEngine == AudioEngine::Solstice)
        {
            nativeErrorShown_ = false;
            showNativeReady();
        }
    }
    else
    {
        audioEnginePhase_ = AudioEnginePhase::Loading;
        if (latestRequest == AudioEngine::RoliStudioPlayer
            && hasSession() && ! activeBundle_.empty())
        {
            loadingBundle_ = activeBundle_;
            startReload(document_, {}, true, 1);
        }
    }
}

void HostService::pollRoliSwap()
{
    if (! roliSwapPending_ || candidateSession_ == nullptr)
        return;
    if (! liveAudio_->acceptPublishedState(roliSwapGeneration_))
    {
        startTimer(10);
        return;
    }
    stopTimer();
    roliSwapPending_ = false;
    session_ = std::move(candidateSession_);
    stateGeneration_ = roliSwapGeneration_;
    roliSwapGeneration_ = 0;
    auto mismatches = std::move(roliSwapMismatches_);
    roliSwapMismatches_.clear();
    acceptCandidateMetadata();
    finishAcceptedReload(loadingBundle_, saveSelection_, mismatches);
}

host::HostResult HostService::setMacroValue(
    const int macro,
    const double value)
{
    if (macro < 0 || macro >= ui::liveMacroCount
        || ! std::isfinite(value)
        || value < 0.0 || value > 1.0)
        return {"The live macro value is invalid."};
    if (activeAudioEngine_ != AudioEngine::Solstice
        && ! performanceParameters_.has_value() && ! hasRoliCandidate())
        return {"The host is not ready for live macros."};

    const auto normalized = static_cast<float>(value);
    if (hasRoliCandidate())
    {
        const auto& candidateParameters =
            reloadPerformanceParameters();
        const auto candidate = writeCandidateParameter(
            *macroParameters(*candidateParameters)
                [static_cast<std::size_t>(macro)],
            normalized);
        if (! candidate.ok())
            return candidate;
    }
    if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer
        && audioOpen_ && performanceParameters_.has_value())
    {
        const auto active = writeActiveParameter(
            *macroParameters(*performanceParameters_)
                [static_cast<std::size_t>(macro)],
            normalized);
        if (! active.ok())
            return active;
    }
    if (activeAudioEngine_ == AudioEngine::Solstice)
    {
        liveMacroValues_[static_cast<std::size_t>(macro)] = value;
        updateNativePerformance();
        return {};
    }
    liveMacroValues_[static_cast<std::size_t>(macro)] = value;
    return {};
}

host::HostResult HostService::writeActiveParameter(
    const host::PerformanceParameter& parameter,
    const double value)
{
    if (! audioOpen_ || activeAudioEngine_ != AudioEngine::RoliStudioPlayer)
        return {};
    return parameterValueStep_
        ? parameterValueStep_(parameter, static_cast<float>(value))
        : session_ != nullptr
            ? session_->setParameterValue(parameter, static_cast<float>(value))
            : host::HostResult {"The host session is not loaded."};
}

host::HostResult HostService::writeCandidateParameter(
    const host::PerformanceParameter& parameter,
    const double value)
{
    const auto normalized = static_cast<float>(value);
    if (candidateParameterValueStep_)
        return candidateParameterValueStep_(parameter, normalized);
    if (candidateSession_ != nullptr)
        return candidateSession_->setParameterValue(
            parameter, normalized);
    if (! audioOpen_)
        return parameterValueStep_
            ? parameterValueStep_(parameter, normalized)
            : session_ != nullptr
                ? session_->setParameterValue(parameter, normalized)
                : host::HostResult {"The host session is not loaded."};
    return {};
}

host::HostResult HostService::setOutputLevel(const double value)
{
    if (! std::isfinite(value) || value < 0.0 || value > 1.0)
        return {"The output level is invalid."};
    if (hasRoliCandidate())
    {
        const auto result = writeCandidateParameter(
            reloadPerformanceParameters()->level, value);
        if (! result.ok())
            return result;
    }
    if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer
        && audioOpen_ && performanceParameters_.has_value())
    {
        const auto result = writeActiveParameter(
            performanceParameters_->level, value);
        if (! result.ok())
            return result;
    }
    outputLevel_ = value;
    updateNativePerformance();
    syncPreviewLevel();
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
            || (activeAudioEngine_ == AudioEngine::Solstice
                && ! hasRoliCandidate())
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
    if ((activeAudioEngine_ == AudioEngine::Solstice
         || (requestedAudioEngine_ == AudioEngine::Solstice && ! audioOpen_))
        && ! hasRoliCandidate())
    {
        outputLevel_ = outputLevel().value_or (host::nativeUnityMaster);
        updateNativePerformance();
        return {};
    }
    if (! performanceParameters_.has_value() && ! hasRoliCandidate())
        return {"The host performance parameters are unavailable."};
    // A stored level goes to the plugin. Without one, the plugin value becomes the shown level.
    if (const auto level = outputLevel())
    {
        outputLevel_ = level;
        const auto candidate = hasRoliCandidate()
            ? writeCandidateParameter(
                reloadPerformanceParameters()->level, *level)
            : host::HostResult {};
        if (! candidate.ok())
            return candidate;
        if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer
            && audioOpen_)
            return writeActiveParameter(
                performanceParameters_->level, *level);
        return {};
    }
    const auto& parameters = reloadPerformanceParameters();
    const auto result = parameterReadStep_
        ? parameterReadStep_(parameters->level)
        : candidateSession_ != nullptr
            ? candidateSession_->readParameterValue(
                parameters->level)
        : session_ != nullptr
            ? session_->readParameterValue(parameters->level)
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
    // The native engine resets at the next audio block under a new generation, so a live destination value
    // from before the reset stops matching at once.
    if (activeAudioEngine_ == AudioEngine::Solstice && engineSwapGeneration_ == 0 && ! roliSwapPending_)
    {
        const auto generation = stateGeneration_ + 1;
        const auto reset = resetEngineStep_ ? resetEngineStep_(generation) : liveAudio_->reset(generation);
        if (reset.ok())
            stateGeneration_ = generation;
    }
    liveAudio_->resetMidi();
}

juce::AudioDeviceManager* HostService::audioDevices() noexcept
{
    return audioOpen_ ? &liveAudio_->devices() : nullptr;
}

host::MpeLayout HostService::mpeLayout() const
{
    host::MpeLayout layout;
    if (auto* file = userSettings(settings_))
    {
        layout.enabled = file->getBoolValue(mpeEnabledKey, layout.enabled);
        layout.upperZone = file->getBoolValue(mpeUpperZoneKey, layout.upperZone);
        layout.memberChannels = file->getIntValue(mpeChannelsKey, layout.memberChannels);
        auto& notes = layout.notes;
        notes.standardChannel = file->getIntValue("midi.standardChannel", notes.standardChannel);
        notes.standardBend = file->getIntValue("midi.standardBend", notes.standardBend);
        notes.memberBend = file->getIntValue("midi.memberBend", notes.memberBend);
        notes.globalBend = file->getIntValue("midi.globalBend", notes.globalBend);
        if (!notes.valid())
            notes = {};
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
        file->setValue("midi.standardChannel", layout.notes.standardChannel);
        file->setValue("midi.standardBend", layout.notes.standardBend);
        file->setValue("midi.memberBend", layout.notes.memberBend);
        file->setValue("midi.globalBend", layout.notes.globalBend);
        file->saveIfNeeded();
    }
    ignoredPianoVoices_.insert(activePianoVoices_.begin(), activePianoVoices_.end());
    activePianoVoices_.clear();
    liveAudio_->setMpeLayout(mpeLayout());
    const bool hasRoli =
        activeAudioEngine_ == AudioEngine::RoliStudioPlayer
        || hasRoliCandidate();
    return performanceParameters_.has_value() && hasSession() && hasRoli
        ? applyMpeLayout() : host::HostResult {};
}

bool HostService::quarterTones() const
{
    return tuning().mode == synth::TuningMode::QuarterToneKeys;
}

void HostService::setQuarterTones(const bool enabled)
{
    const auto current = tuning();
    const auto settings = synth::makeTuningSettings (
        enabled ? synth::TuningMode::QuarterToneKeys
                : synth::TuningMode::Standard,
        current.profile, current.tonic);
    (void) setTuning(settings);
}

synth::TuningSettings HostService::tuning() const
{
    auto* file = userSettings(settings_);
    if (file == nullptr)
        return {};
    const auto read = [file] (const char* key, const int fallback,
                              const int maximum, int& output)
    {
        if (! file->containsKey(key))
        {
            output = fallback;
            return true;
        }
        const auto text = file->getValue(key).toStdString();
        int value = fallback;
        const auto parsed = std::from_chars (
            text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size()
            || value < 0 || value > maximum)
            return false;
        output = value;
        return true;
    };
    int mode = 0, profile = 0, tonic = 0;
    if (! read(tuningModeKey, 0, 2, mode)
        || ! read(maqamProfileKey, 0, static_cast<int>(synth::MaqamProfile::Nairuz), profile)
        || ! synth::validMaqamProfile (profile)
        || ! read(maqamTonicKey, 0, 11, tonic))
        return {};
    if (! file->containsKey(tuningModeKey) && file->containsKey(quarterTonesKey))
    {
        const auto legacy = file->getValue(quarterTonesKey).trim().toLowerCase();
        if (legacy == "1" || legacy == "true")
            mode = 1;
        else if (legacy != "0" && legacy != "false")
            return {};
    }
    return synth::makeTuningSettings (
        static_cast<synth::TuningMode>(mode),
        static_cast<synth::MaqamProfile>(profile), tonic);
}

bool HostService::setTuning(const synth::TuningSettings& settings)
{
    if (! synth::validTuningSettings(settings))
        return false;
    if (auto* file = userSettings(settings_))
    {
        file->setValue(tuningModeKey, static_cast<int>(settings.mode));
        file->setValue(maqamProfileKey, static_cast<int>(settings.profile));
        file->setValue(maqamTonicKey, settings.tonic);
        file->removeValue(quarterTonesKey);
        file->saveIfNeeded();
    }
    return liveAudio_->setTuning(settings);
}

host::HostResult HostService::applyMpeLayout()
{
    // A plugin without the MPE parameters keeps its own settings. The MPE Configuration Message still applies.
    const auto& candidate = reloadMpeParameters();
    if (! candidate.found && ! mpeParameters_.found)
        return {};
    const auto values = host::mpeParameterValues(mpeLayout());
    const std::array<const host::PerformanceParameter*, 5> activeParameters {
        &mpeParameters_.enabled, &mpeParameters_.zoneType, &mpeParameters_.channels,
        &mpeParameters_.firstChannel, &mpeParameters_.lastChannel };
    const std::array<const host::PerformanceParameter*, 5> candidateParameters {
        &candidate.enabled, &candidate.zoneType, &candidate.channels,
        &candidate.firstChannel, &candidate.lastChannel };
    if (candidate.found && hasRoliCandidate())
        for (std::size_t index = 0;
             index < candidateParameters.size(); ++index)
            if (const auto result = writeCandidateParameter(
                    *candidateParameters[index], values[index]); ! result.ok())
                return result;
    if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer
        && audioOpen_ && mpeParameters_.found)
        for (std::size_t index = 0;
             index < activeParameters.size(); ++index)
            if (const auto result = writeActiveParameter(
                    *activeParameters[index], values[index]); ! result.ok())
                return result;
    return {};
}

host::LiveAudioSettings HostService::audioSettings() const
{
    host::LiveAudioSettings result;
    result.mpe = mpeLayout();
    result.quarterTones = quarterTones();
    result.tuning = tuning();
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
        file->removeValue("midi.standardChannel");
        file->removeValue("midi.standardBend");
        file->removeValue("midi.memberBend");
        file->removeValue("midi.globalBend");
        file->removeValue(quarterTonesKey);
        file->removeValue(tuningModeKey);
        file->removeValue(maqamProfileKey);
        file->removeValue(maqamTonicKey);
        file->saveIfNeeded();
    }
    liveAudio_->setMpeLayout(mpeLayout());
    (void) liveAudio_->setTuning({});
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
        pianoReady_
        && ((activeAudioEngine_ == AudioEngine::RoliStudioPlayer
             && performanceParameters_.has_value() && hasSession())
            || (activeAudioEngine_ == AudioEngine::Solstice && audioOpen_));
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
    const auto bendRange = [this]
    {
        if (activeAudioEngine_ != AudioEngine::Solstice)
            return liveAudio_->pitchBendRange();
        const auto layout = mpeLayout();
        return layout.enabled ? layout.notes.memberBend : layout.notes.standardBend;
    };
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
        host::HostMidiCommand command {
            host::HostMidiCommand::Kind::NoteStart,
            voiceId, action.note, action.strike};
        command.startPressure = std::clamp(action.press, 0, 127);
        command.quarterTone = action.quarterTone;
        command.startPitchBend = pitchBendValue(
            action.glide, bendRange());
        command.startSlide = std::clamp(action.slide, 0, 127);
        if (! send(command))
        {
            ignoredPianoVoices_.insert(voiceId);
            return result;
        }
        ignoredPianoVoices_.erase(voiceId);
        activePianoVoices_.insert(voiceId);
        // The start group already carries Press, Glide, and Slide.
        result.accepted = true;
        return result;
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

    // A failed update ends the original note before the binding goes, so the note cannot stay on.
    const auto abandon = [&]
    {
        const auto failure = result;
        static_cast<void>(send({host::HostMidiCommand::Kind::NoteEnd,
                                voiceId, action.note, 0}));
        activePianoVoices_.erase(voiceId);
        ignoredPianoVoices_.insert(voiceId);
        result = failure;
        return result;
    };
    if (! send({host::HostMidiCommand::Kind::Pressure,
                voiceId, action.note, action.press}))
        return abandon();
    if (! send({host::HostMidiCommand::Kind::PitchBend,
                voiceId, action.note,
                pitchBendValue(
                    action.glide,
                    bendRange())}))
        return abandon();
    if (! send({host::HostMidiCommand::Kind::Slide,
                voiceId, action.note, action.slide}))
        return abandon();
    result.accepted = true;
    return result;
}

host::HostMidiFeedbackSnapshot HostService::feedback() const
{
    return feedbackStep_
        ? feedbackStep_()
        : liveAudio_->feedback();
}

synth::PerformanceActivity HostService::performanceActivity() const
{
    return liveAudio_ != nullptr ? liveAudio_->performanceActivity() : synth::PerformanceActivity {};
}

std::optional<host::LiveOutputSnapshot> HostService::outputSnapshot()
{
    if (outputStep_)
        return outputStep_();
    if (! audioOpen_ || liveAudio_ == nullptr)
        return std::nullopt;
    return liveAudio_->outputSnapshot();
}

std::optional<synth::LiveDestinationSnapshot> HostService::destinationSnapshot()
{
    if (! audioOpen_ || liveAudio_ == nullptr)
        return std::nullopt;
    return liveAudio_->destinationSnapshot();
}

bool HostService::readSources(synth::LiveSourceSnapshot& out)
{
    return audioOpen_ && liveAudio_ != nullptr && liveAudio_->readSources(out);
}

std::optional<double> HostService::previewSampleRate() const noexcept
{
    if (! audioOpen_ || liveAudio_ == nullptr)
        return std::nullopt;
    return liveAudio_->sampleRate();
}

host::HostResult HostService::playPreview(
    std::unique_ptr<const host::LivePreviewClip> clip, const std::size_t startFrame, const bool loop)
{
    if (! audioOpen_ || liveAudio_ == nullptr)
        return {"Audio output is off. Choose an output device in Audio settings."};
    syncPreviewLevel();
    return liveAudio_->playPreview(std::move(clip), startFrame, loop);
}

void HostService::stopPreview() noexcept
{
    if (liveAudio_ != nullptr)
        liveAudio_->stopPreview();
}

void HostService::seekPreview(const std::size_t frame) noexcept
{
    if (liveAudio_ != nullptr)
        liveAudio_->seekPreview(frame);
}

void HostService::pausePreview(const bool paused) noexcept
{
    if (liveAudio_ != nullptr)
        liveAudio_->pausePreview(paused);
}

host::LivePreviewStatus HostService::previewStatus()
{
    if (! audioOpen_ || liveAudio_ == nullptr)
        return {};
    // The controller polls during playback, so a level from an engine change or reload reaches the clip too.
    syncPreviewLevel();
    return liveAudio_->previewStatus();
}

void HostService::syncPreviewLevel()
{
    if (liveAudio_ != nullptr)
        liveAudio_->setPreviewLevel(static_cast<float>(outputLevel().value_or(host::nativeUnityMaster)));
}

std::optional<synth::LiveDestinationStamp> HostService::destinationStamp() const noexcept
{
    // The sound matches the editor only after the native engine of the current document plays.
    if (activeAudioEngine_ != AudioEngine::Solstice || engineSwapGeneration_ != 0
        || document_ == nullptr || nativeDocument_ != document_)
        return std::nullopt;
    return synth::LiveDestinationStamp { stateGeneration_, 0 };
}

bool HostService::pianoReady() const noexcept
{
    return pianoReady_;
}

void HostService::receiveExternalMidi(
    const std::string_view sourceId,
    const juce::MidiMessage& message)
{
    const auto releasesNote = message.isNoteOff()
        || message.isAllNotesOff()
        || message.isAllSoundOff();
    if (! pianoReady_ && ! releasesNote)
        return;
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

void HostService::engineSwapStepForTesting()
{
    pollEngineSwap();
}

const std::filesystem::path&
HostService::acceptedPluginBundleForTesting() const noexcept
{
    return activeBundle_;
}

const std::filesystem::path&
HostService::currentPluginBundleForTesting() const noexcept
{
    return loadingBundle_;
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
    preserveAudioOnLoadError_ = audioOpen_;
    if (! audioOpen_)
    {
        performanceParameters_.reset();
        mpeParameters_ = {};
        liveMacroValues_.fill(0.0);
    }
    discardCandidateMetadata();
    showStatus(ui::HostState::Loading, "VST3 Loading");
    stopAndClose(audioOpen_);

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
    if (audioOpen_)
        candidateSession_ = std::move(loaded.session);
    else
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
    candidatePerformanceParameters_ = performance;
    candidateMpeParameters_ = host::findMpeParameters(parameters);
    if (! audioOpen_)
    {
        performanceParameters_ = performance;
        mpeParameters_ = candidateMpeParameters_;
    }

    if (document_ == nullptr)
    {
        const auto uuid = solstice::preset::newPresetUuid();
        const auto parsed = solstice::preset::parse(
            solstice::preset::emitInitMpe(uuid));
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
        host::presetReloadFirstLoadSettlePolls);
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
        if (audioOpen_
            && (loadStep_ != nullptr || candidateSession_ == nullptr))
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

        if (candidateSession_ != nullptr && audioOpen_)
        {
            const auto generation = stateGeneration_ + 1;
            const auto published = liveAudio_->publish (
                host::makeHostSessionEngine (candidateSession_),
                generation);
            if (! published.ok())
            {
                showError(published.error);
                return;
            }
            roliSwapPending_ = true;
            roliSwapGeneration_ = generation;
            roliSwapMismatches_ = action.mismatches;
            startTimer (10);
            return;
        }

        finishAcceptedReload(bundle, saveSelection, action.mismatches);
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

void HostService::finishAcceptedReload(
    const std::filesystem::path& bundle,
    const bool saveSelection,
    const std::vector<host::PresetFieldMismatch>& mismatches)
{
        finishReload();
        if (audioEnginePhase_ == AudioEnginePhase::Error
            || reloadActive_ || ! hasSession())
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
        if (stateGeneration_ == 0)
        {
            stateGeneration_ = liveAudio_->stateGeneration();
            if (stateGeneration_ == 0)
                stateGeneration_ = 1;
        }
        acceptCandidateMetadata();
        activeAudioEngine_ = AudioEngine::RoliStudioPlayer;
        requestedAudioEngine_ = AudioEngine::RoliStudioPlayer;
        audioEnginePhase_ = AudioEnginePhase::Ready;
        audioEngineError_.clear();
        finishPresetTransition();
        preserveAudioOnLoadError_ = false;

        if (saveSelection)
        {
            auto* file = settings_.getUserSettings();
            file->setValue("host.pluginPath",
                           juce::String(bundle.wstring().c_str()));
            file->saveIfNeeded();
        }
        if (debouncePending_)
            return;
        if (! mismatches.empty())
        {
            const auto& first = mismatches.front();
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
}

void HostService::timerCallback()
{
    stepTimer(timerRevision_);
}

void HostService::stepTimer(const std::uint64_t revision)
{
    if (! revisions_.accepts(revision) || ! hasSession())
        return;
    if (roliSwapPending_)
    {
        pollRoliSwap();
        return;
    }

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
    const bool nativeEngine =
        activeAudioEngine_ == AudioEngine::Solstice
        || (requestedAudioEngine_ == AudioEngine::Solstice
            && audioEnginePhase_ == AudioEnginePhase::Loading);
    if (! debouncePending_
        || (! hasSession() && ! nativeEngine))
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

    if (nativeEngine)
        static_cast<void>(selectAudioEngine(AudioEngine::Solstice));
    else
        startReload(
            std::move(document), std::move(fields), preserve, 0);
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

void HostService::stopAndClose(const bool keepLiveAudio)
{
    stopTimer();
    clearDebounce();
    engineSwapTimer_.cancel();
    ++engineRequestRevision_;
    if (engineSwapGeneration_ != 0)
        static_cast<void>(liveAudio_->rejectPublishedState(
            engineSwapGeneration_));
    engineSwapGeneration_ = 0;
    if (roliSwapGeneration_ != 0)
        static_cast<void>(liveAudio_->rejectPublishedState(
            roliSwapGeneration_));
    if (! keepLiveAudio)
        stateGeneration_ = 0;
    if (! keepLiveAudio)
    {
        ignoredPianoVoices_.insert(
            activePianoVoices_.begin(),
            activePianoVoices_.end());
        activePianoVoices_.clear();
    }
    if (! keepLiveAudio)
    {
        liveAudio_->close();
        session_.reset();
        testSessionLoaded_ = false;
        audioOpen_ = false;
        pianoReady_ = false;
        performanceParameters_.reset();
        mpeParameters_ = {};
        preserveAudioOnLoadError_ = false;
    }
    candidateSession_.reset();
    reloadActive_ = false;
    activeReloadOperation_ = 0;
    roliSwapPending_ = false;
    roliSwapGeneration_ = 0;
    roliSwapMismatches_.clear();
    activePresetContext_ = {};
    pendingDocument_.reset();
    pendingPresetContext_ = {};
    activeExpectedFields_.clear();
    pendingExpectedFields_.clear();
}

void HostService::startReload(
    std::shared_ptr<const solstice::preset::PresetDocument> document,
    std::vector<host::PresetReadbackField> expectedFields,
    const bool preserveLiveValues,
    const int settlePolls)
{
    if (document == nullptr || ! hasSession())
        return;

    const auto operation = ++nextReloadOperation_;
    activeReloadOperation_ = operation;
    activePresetContext_ = nextPresetContext_;
    if (activePresetContext_.version.empty())
        activePresetContext_.version = document->version().value;
    logHostCall("reload", "start", activePresetContext_);

    reloadActive_ = true;
    activePreservesLiveValues_ = preserveLiveValues;
    activeExpectedFields_ = expectedFields;
    if (audioOpen_ && ! loadStep_ && session_ != nullptr
        && candidateSession_ == nullptr)
    {
        auto loaded = host::HostSession::load(loadingBundle_);
        if (! loaded.ok())
        {
            showError(std::move(loaded.error));
            return;
        }
        candidateSession_ = std::move(loaded.session);
    }
    if (activeAudioEngine_ == AudioEngine::Solstice
        && performanceParameters_.has_value()
        && ! candidatePerformanceParameters_.has_value())
        candidatePerformanceParameters_ = performanceParameters_;
    const auto currentState = readState();
    if (! currentState.ok())
    {
        showError(currentState.error);
        return;
    }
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
        const auto preserve = pendingPreservesLiveValues_;
        nextPresetContext_ = std::move(pendingPresetContext_);
        pendingPresetContext_ = {};
        pendingPreservesLiveValues_ = true;
        startReload(std::move(document), std::move(fields), preserve, 0);
        return;
    }
    if (debouncePending_ && ! debounceTimer_.active())
    {
        auto document = std::move(debouncedDocument_);
        auto fields = std::move(debouncedExpectedFields_);
        const auto preserve = debouncedPreservesLiveValues_;
        nextPresetContext_ = std::move(debouncedPresetContext_);
        clearDebounce();
        startReload(std::move(document), std::move(fields), preserve, 0);
    }
}

host::HostResult HostService::writeMacroValues()
{
    if (! performanceParameters_.has_value() && ! hasRoliCandidate())
        return {"The host performance parameters are unavailable."};
    if (hasRoliCandidate())
    {
        const auto parameters =
            macroParameters(*reloadPerformanceParameters());
        for (std::size_t index = 0; index < parameters.size(); ++index)
        {
            const auto result = writeCandidateParameter(
                *parameters[index],
                static_cast<float>(liveMacroValues_[index]));
            if (! result.ok())
                return result;
        }
    }
    if (activeAudioEngine_ == AudioEngine::RoliStudioPlayer
        && audioOpen_ && performanceParameters_.has_value())
    {
        const auto parameters = macroParameters(*performanceParameters_);
        for (std::size_t index = 0; index < parameters.size(); ++index)
        {
            const auto result = writeActiveParameter(
                *parameters[index],
                static_cast<float>(liveMacroValues_[index]));
            if (! result.ok())
                return result;
        }
    }
    return {};
}

host::HostResult HostService::readMacroValues()
{
    const auto& performance = reloadPerformanceParameters();
    if (! performance.has_value())
        return {"The host performance parameters are unavailable."};
    const auto parameters = macroParameters(*performance);
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        const auto result = parameterReadStep_
            ? parameterReadStep_(*parameters[index])
            : candidateSession_ != nullptr
                ? candidateSession_->readParameterValue(
                    *parameters[index])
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

void HostService::updateNativePerformance() noexcept
{
    if (activeAudioEngine_ != AudioEngine::Solstice
        && (audioOpen_ || requestedAudioEngine_ != AudioEngine::Solstice))
        return;
    std::array<float, ui::liveMacroCount> macros {};
    for (std::size_t index = 0; index < macros.size(); ++index)
        macros[index] = static_cast<float> (liveMacroValues_[index]);
    const auto master = static_cast<float> (
        outputLevel_.value_or (host::nativeUnityMaster));
    if (nativePerformanceStep_)
        nativePerformanceStep_(macros, master);
    liveAudio_->setPerformance (macros, master);
}

host::HostResult HostService::setPerformanceConfig (const synth::PerformanceConfig& config)
{
    return liveAudio_->setPerformanceConfig (config)
        ? host::HostResult {} : host::HostResult {"The native performance settings are invalid."};
}

host::HostResult HostService::setStandaloneTempo(const double value) noexcept
{
    return liveAudio_->setStandaloneTempo(value)
        ? host::HostResult {} : host::HostResult {"The standalone tempo is invalid."};
}

host::ParameterResult HostService::listParameters()
{
    if (loadStep_ && parameterListStep_)
        return parameterListStep_();
    if (candidateSession_ != nullptr)
        return candidateSession_->listParameters();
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
    else if (candidateSession_ != nullptr)
        result = candidateSession_->getState();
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
    else if (candidateSession_ != nullptr)
        result = candidateSession_->setState(state);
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
    return session_ != nullptr || candidateSession_ != nullptr
        || testSessionLoaded_;
}

bool HostService::hasRoliCandidate() const noexcept
{
    return candidatePerformanceParameters_.has_value()
        || candidateSession_ != nullptr;
}

const std::optional<host::PerformanceParameters>&
HostService::reloadPerformanceParameters() const noexcept
{
    return candidatePerformanceParameters_.has_value()
        ? candidatePerformanceParameters_
        : performanceParameters_;
}

const host::MpeParameters&
HostService::reloadMpeParameters() const noexcept
{
    return candidatePerformanceParameters_.has_value()
        ? candidateMpeParameters_
        : mpeParameters_;
}

void HostService::acceptCandidateMetadata()
{
    activeBundle_ = loadingBundle_;
    activeSaveSelection_ = saveSelection_;
    if (candidatePerformanceParameters_.has_value())
    {
        performanceParameters_ =
            std::move(candidatePerformanceParameters_);
        mpeParameters_ = candidateMpeParameters_;
    }
    discardCandidateMetadata();
}

void HostService::discardCandidateMetadata()
{
    candidatePerformanceParameters_.reset();
    candidateMpeParameters_ = {};
}

void HostService::beginPresetTransition(const bool nativeEngine)
{
    const auto name = std::filesystem::u8path(nextPresetContext_.basename)
        .stem()
        .u8string();
    nativePresetName_ = name;
    presetTransitionActive_ = true;
    pianoReady_ = false;
    ignoredPianoVoices_.insert(
        activePianoVoices_.begin(), activePianoVoices_.end());
    activePianoVoices_.clear();
    liveAudio_->suspendMidi();
    showStatus(
        ui::HostState::Loading,
        nativeEngine ? "Solstice Loading" : "VST3 Loading",
        juce::String::fromUTF8(
            ("Loading " + presetLabel(name) + ".").c_str()));
}

void HostService::finishPresetTransition()
{
    const bool resume = presetTransitionActive_;
    presetTransitionActive_ = false;
    pianoReady_ = true;
    if (resume)
        liveAudio_->resumeMidi();
}

void HostService::showError(std::string detail)
{
    if (reloadActive_)
        logHostCall("reload", "error", activePresetContext_);
    const bool keepLive =
        audioOpen_ && (reloadActive_ || preserveAudioOnLoadError_);
    audioEnginePhase_ = AudioEnginePhase::Error;
    audioEngineError_ = detail;
    if (keepLive)
    {
        reloadActive_ = false;
        if (roliSwapGeneration_ != 0)
            static_cast<void>(liveAudio_->rejectPublishedState(
                roliSwapGeneration_));
        candidateSession_.reset();
        roliSwapPending_ = false;
        roliSwapGeneration_ = 0;
        roliSwapMismatches_.clear();
        pendingDocument_.reset();
        pendingExpectedFields_.clear();
        clearDebounce();
        stopTimer();
        preserveAudioOnLoadError_ = false;
        loadingBundle_ = activeBundle_;
        saveSelection_ = activeSaveSelection_;
        discardCandidateMetadata();
    }
    else
    {
        discardCandidateMetadata();
        stopAndClose();
    }
    showStatus(ui::HostState::Error, "VST3 Error",
               juce::String(std::move(detail)),
               presetTransitionActive_);
}

void HostService::showNativeEngineError(std::string detail)
{
    // The previous engine keeps playing, so the status must tell the user that the selected preset is not heard.
    detail = "Solstice cannot load " + presetLabel(nativePresetName_) + ". " + detail;
    audioEnginePhase_ = AudioEnginePhase::Error;
    audioEngineError_ = detail;
    pianoReady_ = false;
    nativeErrorShown_ = true;
    if (log_ != nullptr)
        log_->write("native_engine", {{ "outcome", "error" }, { "error", detail }});
    showStatus(ui::HostState::Error, "Solstice Error", juce::String::fromUTF8(detail.c_str()), true);
}

void HostService::showNativeReady()
{
    if (delayLimitedSlot_ == 0)
    {
        showStatus(ui::HostState::Ready, "Solstice Ready");
        return;
    }
    const auto detail = delayLimitedSlot_ <= 12
        ? "Effect " + std::to_string(delayLimitedSlot_)
            + " is disabled at this sample rate because it exceeds the delay storage limit."
        : "A performance delay is disabled at this sample rate because it exceeds the delay storage limit.";
    showStatus(ui::HostState::Ready, "Solstice: Delay limit", detail);
}

void HostService::delayStorageStatus(const std::size_t slot)
{
    if (delayLimitedSlot_ == slot)
        return;
    delayLimitedSlot_ = slot;
    if (activeAudioEngine_ == AudioEngine::Solstice
        && audioEnginePhase_ == AudioEnginePhase::Ready && ! nativeErrorShown_)
        showNativeReady();
}

void HostService::delayStorageStatusForTesting(const std::size_t slot)
{
    delayStorageStatus(slot);
}

void HostService::showStatus(
    const ui::HostState state,
    juce::String text,
    juce::String detail,
    const bool presetBlocked)
{
    if (log_ != nullptr)
        log_->write("host_status", {
            { "state", state == ui::HostState::Loading ? "loading"
                     : state == ui::HostState::Ready ? "ready" : "error" },
            { "outcome", state == ui::HostState::Error ? "error" : "changed" }
        });
    if (statusCallback_ != nullptr)
        statusCallback_({state, std::move(text), std::move(detail), presetBlocked});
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
