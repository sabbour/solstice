#include "HostService.h"

#include "LiveAudio.h"
#include "Preset.h"
#include "Setup.h"
#include "Win.h"

#include <algorithm>
#include <cctype>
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

const std::optional<host::PerformanceParameters>&
HostService::performanceParameters() const noexcept
{
    return performanceParameters_;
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
    timerRevision_ = revision;
    loadingBundle_ = selectedBundle;
    saveSelection_ = saveSelection;
    performanceParameters_.reset();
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

    auto loaded = host::HostSession::load(bundle);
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
    const std::filesystem::path& bundle,
    const bool saveSelection)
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

    const auto currentState = readState();
    if (! currentState.ok())
    {
        showError(currentState.error);
        return;
    }

    const auto uuid = solstice::preset::newPresetUuid();
    const auto parsed = solstice::preset::parse(
        solstice::preset::emitCanonical(
            solstice::preset::baseline(), uuid));
    if (! parsed.valid())
    {
        showError(firstDiagnostic(parsed.diagnostics()).toStdString());
        return;
    }

    runReloadAction(
        revision,
        bundle,
        saveSelection,
        reload_->start(revision, *parsed.document, currentState,
                       host::presetReloadFirstLoadSettlePolls));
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
        const auto opened = openAudio();
        if (! opened.ok())
        {
            showError(opened.error);
            return;
        }

        if (saveSelection)
        {
            auto* file = settings_.getUserSettings();
            file->setValue("host.pluginPath",
                           juce::String(bundle.wstring().c_str()));
            file->saveIfNeeded();
        }
        showStatus(ui::HostState::Ready, "VST3 Ready",
                   juce::String(bundle.wstring().c_str()));
        break;
    }
    case host::PresetReloadAction::Kind::Failed:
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

void HostService::stopAndClose()
{
    stopTimer();
    liveAudio_->close();
    session_.reset();
    testSessionLoaded_ = false;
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
    if (loadStep_ && stateStep_)
        return stateStep_();
    if (session_ != nullptr)
        return session_->getState();
    return {{}, "Host session is not loaded."};
}

host::HostResult HostService::writeState(
    const host::PluginStateBlob& state)
{
    if (loadStep_)
        return setStateStep_ ? setStateStep_(state)
                             : host::HostResult {"Host session is not loaded."};
    if (session_ != nullptr)
        return session_->setState(state);
    return {"Host session is not loaded."};
}

host::HostResult HostService::openAudio()
{
    if (loadStep_)
        return openAudioStep_ ? openAudioStep_()
                              : host::HostResult {"Host session is not loaded."};
    if (session_ != nullptr)
        return liveAudio_->open(*session_);
    return {"Host session is not loaded."};
}

bool HostService::hasSession() const noexcept
{
    return session_ != nullptr || testSessionLoaded_;
}

void HostService::showError(std::string detail)
{
    stopAndClose();
    showStatus(ui::HostState::Error, "VST3 Error",
               juce::String(std::move(detail)));
}

void HostService::showStatus(
    const ui::HostState state,
    juce::String text,
    juce::String detail)
{
    if (statusCallback_ != nullptr)
        statusCallback_({state, std::move(text), std::move(detail)});
}
} // namespace solstice::app
