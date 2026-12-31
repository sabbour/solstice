#include "EditorController.h"
#include "PerformanceSettings.h"

#include "EditorView.h"
#include "LiveCurveMarkers.h"
#include "PresetDocumentModel.h"
#include "PresetFolder.h"
#include "TuningView.h"
#include "ContentImport.h"
#include "InstrumentCatalog.h"
#include "WavetableCatalog.h"
#include "Win.h"
#include "components/Knob.h"
#include "registrations/EditorRegistration.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

namespace solstice::editor
{
namespace
{
std::optional<std::string> readFileBytes(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return std::nullopt;
    std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return input.bad() ? std::nullopt : std::optional<std::string>(std::move(bytes));
}

std::string chainPathError(const std::filesystem::path& path)
{
    const auto extension = path.extension().string();
    return extension.empty() || juce::String(extension).equalsIgnoreCase(".equatoreffectchain")
        ? std::string{} : "Choose an .equatoreffectchain file.";
}

std::string publishCurveFile(const std::filesystem::path& path, const std::string& text)
{
    const std::vector<std::byte> bytes(reinterpret_cast<const std::byte*>(text.data()),
                                       reinterpret_cast<const std::byte*>(text.data() + text.size()));
    const auto temp = win::writeTempFile(path, bytes);
    if (!temp.status.ok)
        return temp.status.message;
    const auto result = win::publishNewFile(temp.path, path);
    if (!result.ok)
        win::removeCreatedTemp(temp.path);
    return result.message;
}

// Returns the first descendant of root with this component ID that shows when root shows, else the first one.
juce::Component* findById(juce::Component& root, const juce::String& id)
{
    juce::Component* hidden = nullptr;
    std::vector<juce::Component*> pending { &root };
    while (!pending.empty())
    {
        auto* component = pending.back();
        pending.pop_back();
        if (component != &root && component->getComponentID() == id)
        {
            auto shown = true;
            for (auto* parent = component; parent != nullptr && parent != &root; parent = parent->getParentComponent())
                shown = shown && parent->isVisible();
            if (shown)
                return component;
            if (hidden == nullptr)
                hidden = component;
        }
        for (int index = component->getNumChildComponents(); --index >= 0;)
            pending.push_back(component->getChildComponent(index));
    }
    return hidden;
}

// Moves each viewport above the control so that the control shows in it.
void scrollIntoView(juce::Component& control)
{
    for (auto* parent = control.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
    {
        auto* viewport = dynamic_cast<juce::Viewport*>(parent);
        if (viewport == nullptr || viewport->getViewedComponent() == nullptr)
            continue;
        const auto area = viewport->getViewedComponent()->getLocalArea(&control, control.getLocalBounds());
        const auto view = viewport->getViewArea();
        if (view.contains(area))
            continue;
        viewport->setViewPosition(area.getCentreX() - view.getWidth() / 2, area.getCentreY() - view.getHeight() / 2);
    }
}

// The result of one content job on the worker thread.
struct ContentJob
{
    std::vector<WavetableEntry> wavetables;
    std::vector<InstrumentEntry> instruments;
    std::string imported; // the ID of the first new item, or empty
    std::vector<std::string> errors;
};

constexpr std::array<const char*, 6> sourceFilterCutoffIds {
    "Source 1 Filter Cutoff", "Source 2 Filter Cutoff", "Source 3 Filter Cutoff",
    "Source 4 Filter Cutoff", "Source 5 Filter Cutoff", "Source 6 Filter Cutoff"};

constexpr std::array<const char*, 6> sourceFilterResonanceIds {
    "Source 1 Filter Resonance", "Source 2 Filter Resonance", "Source 3 Filter Resonance",
    "Source 4 Filter Resonance", "Source 5 Filter Resonance", "Source 6 Filter Resonance"};

constexpr std::array<const char*, 6> sourceFilterDriveIds {
    "Source 1 Filter Drive", "Source 2 Filter Drive", "Source 3 Filter Drive",
    "Source 4 Filter Drive", "Source 5 Filter Drive", "Source 6 Filter Drive"};

constexpr std::array<const char*, 6> sourceLevelIds {
    "Source 1 Level", "Source 2 Level", "Source 3 Level",
    "Source 4 Level", "Source 5 Level", "Source 6 Level"};

constexpr std::array<const char*, 6> sourcePanIds {
    "Source 1 Pan", "Source 2 Pan", "Source 3 Pan",
    "Source 4 Pan", "Source 5 Pan", "Source 6 Pan"};

constexpr std::array<const char*, 6> sourceWavetablePositionIds {
    "Source 1 Wavetable Position", "Source 2 Wavetable Position",
    "Source 3 Wavetable Position", "Source 4 Wavetable Position",
    "Source 5 Wavetable Position", "Source 6 Wavetable Position"};

constexpr std::array<const char*, 6> sourceWavetableSymmetryIds {
    "Source 1 Wavetable Symmetry", "Source 2 Wavetable Symmetry",
    "Source 3 Wavetable Symmetry", "Source 4 Wavetable Symmetry",
    "Source 5 Wavetable Symmetry", "Source 6 Wavetable Symmetry"};

struct EffectMixFields
{
    const char* mix { "" };
    const char* rightMix { "" };
};

constexpr std::array<EffectMixFields, 17> effectMixFields {{
    {},
    {"Bitcrusher Dry / Wet"},
    {"Simple Distortion Dry / Wet"},
    {},
    {"Chorus Dry / Wet"},
    {"Simple Delay Left Wet", "Simple Delay Right Wet"},
    {"Model Delay Dry / Wet"},
    {"Grain Delay Wet"},
    {"Room Reverb Dry / Wet"},
    {"Big Reverb Dry / Wet"},
    {"Filter Dry / Wet"},
    {"Compressor Dry / Wet"},
    {"Model Distortion Dry / Wet"},
    {"Flanger Dry / Wet"},
    {"Phaser Dry / Wet"},
    {"Noise Gate Dry / Wet"},
    {}
}};

std::array<ui::Knob*, 48> liveDestinationKnobs(ui::SynthPage& synth)
{
    std::array<ui::Knob*, 48> knobs {
        dynamic_cast<ui::Knob*>(synth.filter(0).control("Filter 1 Cutoff")),
        dynamic_cast<ui::Knob*>(synth.filter(1).control("Filter 2 Cutoff")),
        dynamic_cast<ui::Knob*>(synth.filter(0).control("Filter 1 Resonance")),
        dynamic_cast<ui::Knob*>(synth.filter(1).control("Filter 2 Resonance")),
        dynamic_cast<ui::Knob*>(synth.filter(0).control("Filter 1 Drive")),
        dynamic_cast<ui::Knob*>(synth.filter(1).control("Filter 2 Drive"))};
    for (std::size_t source = 0; source < sourceFilterCutoffIds.size(); ++source)
    {
        knobs[source + 6] = dynamic_cast<ui::Knob*>(
            synth.expanded(static_cast<int>(source)).filter().control(
                sourceFilterCutoffIds[source]));
        knobs[source + 12] = dynamic_cast<ui::Knob*>(
            synth.expanded(static_cast<int>(source)).filter().control(
                sourceFilterResonanceIds[source]));
        knobs[source + 18] = dynamic_cast<ui::Knob*>(
            synth.expanded(static_cast<int>(source)).filter().control(
                sourceFilterDriveIds[source]));
        knobs[source + 24] = dynamic_cast<ui::Knob*>(
            synth.source(static_cast<int>(source)).control(sourceLevelIds[source]));
        knobs[source + 30] = dynamic_cast<ui::Knob*>(
            synth.source(static_cast<int>(source)).control(sourcePanIds[source]));
    }
    for (std::size_t source = 0; source < sourceWavetablePositionIds.size(); ++source)
    {
        knobs[source + 36] = dynamic_cast<ui::Knob*>(
            synth.expanded(static_cast<int>(source)).control(
                sourceWavetablePositionIds[source]));
        knobs[source + 42] = dynamic_cast<ui::Knob*>(
            synth.expanded(static_cast<int>(source)).control(
                sourceWavetableSymmetryIds[source]));
    }
    return knobs;
}

void collectKnobs(juce::Component& root, std::vector<ui::Knob*>& knobs, bool visibleOnly)
{
    for (auto* child : root.getChildren())
    {
        if (visibleOnly && !child->isVisible())
            continue;
        if (auto* knob = dynamic_cast<ui::Knob*>(child))
            knobs.push_back(knob);
        else
            collectKnobs(*child, knobs, visibleOnly);
    }
}

// The applied-value path owns these knobs, so the route sum does not replace their marker.
bool appliedDestination(const ui::Knob& knob, const std::array<ui::Knob*, 48>& synthKnobs)
{
    if (std::find(synthKnobs.begin(), synthKnobs.end(), &knob) != synthKnobs.end())
        return true;
    const auto& id = knob.model().id;
    if (!id.startsWith("Effect "))
        return false;
    for (const auto& fields : effectMixFields)
        if ((*fields.mix != '\0' && id.endsWith(juce::String(" ") + fields.mix))
            || (*fields.rightMix != '\0' && id.endsWith(juce::String(" ") + fields.rightMix)))
            return true;
    return false;
}

// Sets the route-sum marker on each routed visible knob of shown that has no applied value. Each other knob of
// shown and of hidden loses the route-sum marker.
void showLiveRoutes(std::initializer_list<juce::Component*> shown, std::initializer_list<juce::Component*> hidden,
                    const std::array<ui::Knob*, 48>& synthKnobs,
                    const std::vector<LiveRoute>& routes, const std::optional<synth::LiveDestinationValue>& value)
{
    std::vector<ui::Knob*> visible;
    std::vector<ui::Knob*> all;
    for (auto* root : shown)
    {
        collectKnobs(*root, visible, true);
        collectKnobs(*root, all, false);
    }
    for (auto* root : hidden)
        collectKnobs(*root, all, false);
    for (auto* knob : all)
    {
        if (appliedDestination(*knob, synthKnobs))
            continue;
        const auto show = value && knob->model().modulation
            && std::find(visible.begin(), visible.end(), knob) != visible.end();
        knob->setModulationCurrent(
            show ? liveRouteOffset(routes, knob->model().id.toStdString(), *value) : std::nullopt);
    }
}

void clearEffectDestinations(ui::EffectsPage& effects)
{
    for (int knob = 0; knob < 6; ++knob)
        effects.bitcrusherKnob(knob).setModulationCurrent(std::nullopt);
    for (int knob = 0; knob < ui::tokens::canvas::effects::settingCount; ++knob)
        effects.settingKnob(knob).setModulationCurrent(std::nullopt);
}

ui::Knob* effectDestinationKnob(ui::EffectsPage& effects, const juce::String& id)
{
    for (int knob = 0; knob < 6; ++knob)
    {
        auto& current = effects.bitcrusherKnob(knob);
        if (current.isVisible() && current.model().id == id)
            return &current;
    }
    for (int knob = 0; knob < ui::tokens::canvas::effects::settingCount; ++knob)
    {
        auto& current = effects.settingKnob(knob);
        if (current.isVisible() && current.model().id == id)
            return &current;
    }
    return nullptr;
}

void setLiveDestination(ui::Knob* knob, const std::optional<float> value)
{
    if (knob == nullptr)
        return;
    const auto& model = knob->model();
    if (!value || model.maximum <= model.minimum)
    {
        knob->setModulationCurrent(std::nullopt);
        return;
    }
    // The dial draws the marker as an offset from the base value.
    const auto base = (model.value - model.minimum) / (model.maximum - model.minimum);
    knob->setModulationCurrent(static_cast<double>(*value) - base);
}

void showLiveEffectDestination(
    ui::EffectsPage& effects,
    const std::optional<synth::LiveDestinationValue>& value)
{
    clearEffectDestinations(effects);
    if (!value)
        return;
    const auto slot = static_cast<std::size_t>(effects.selectedSlot());
    if (slot >= value->effectMixes.size())
        return;
    const auto& live = value->effectMixes[slot];
    const auto id = "Effect " + juce::String(effects.selectedSlot() + 1) + " Type";
    const auto found = effects.model().values.find(id);
    const auto currentType = found == effects.model().values.end()
        ? 0 : juce::jlimit(0, static_cast<int>(effectMixFields.size() - 1),
                           juce::roundToInt(found->second.raw));
    if (live.type == 0 || live.type != static_cast<std::uint8_t>(currentType))
        return;
    const auto& fields = effectMixFields[currentType];
    if (*fields.mix != '\0')
        setLiveDestination(
            effectDestinationKnob(
                effects, "Effect " + juce::String(effects.selectedSlot() + 1) + " " + fields.mix),
            live.mix);
    if (*fields.rightMix != '\0')
        setLiveDestination(
            effectDestinationKnob(
                effects, "Effect " + juce::String(effects.selectedSlot() + 1) + " " + fields.rightMix),
            live.rightMix);
}
} // namespace

struct EditorController::Attachment
{
    Attachment(EditorController& owner, EditorView& source)
        : view(source),
          parts { source.shell(), source.synth(), source.routing(), source.effects(), source.workspace(),
                  source.global(), source.unsaved(), owner.session_, owner.state_, owner.wiring_, owner.engine_, {},
                  [&owner] { owner.refresh(); },
                  [&owner](const std::string& message) { owner.showMessage(message); } }
    {
    }

    EditorView& view;
    EditorParts parts;
    // Callbacks that touch the view check this token, so a result after detach does nothing.
    std::shared_ptr<bool> alive { std::make_shared<bool>(true) };
    bool hiddenPagesLaidOut { false };
};

EditorPaths standardEditorPaths(std::filesystem::path myPresets)
{
    EditorPaths paths;
    paths.myPresets = std::move(myPresets);
    const auto local = solstice::win::knownFolder(solstice::win::KnownFolder::LocalAppData);
    const auto documents = solstice::win::knownFolder(solstice::win::KnownFolder::Documents);
    if (local.status.ok && documents.status.ok)
    {
        paths.favorites = local.path / "Solstice" / "favorites.json";
        paths.playlists = documents.path / "ROLI" / "Equator2" / "Playlists";
    }
    paths.soundpacks = defaultSoundpacksRoot();
    return paths;
}

ContentRoots standardContentRoots()
{
    return { defaultBaseWavetableRoot(), defaultBaseInstrumentRoot(), defaultSoundpacksRoot(),
             defaultUserWavetableRoot(), defaultUserInstrumentRoot() };
}
EditorController::EditorController(
    EditorEngine& engine,
    EditorPlatform platform,
    solstice::win::RuntimeLog* log)
    : engine_(engine),
      platform_(std::move(platform)),
      log_(log),
      session_(platform_.paths.factoryPresets, log),
      wiring_(session_, state_, engine_),
      library_({ {}, {}, [this] { libraryChanged(); }, log })
{
    wiring_.setFieldMarks([this](ui::ControlValues& values) { candidate_.markFields(session_, values); });
    history_.observe(session_);
    if (!platform_.paths.favorites.empty())
        collections_ = std::make_unique<PresetCollections>(
            platform_.paths.favorites, session_.factoryRoot(), platform_.paths.playlists);
}

EditorController::~EditorController()
{
    detach();
    // A chooser result after this point finds the token expired, writes nothing, and calls nothing.
    alive_.reset();
    chooser_.reset();
}

EditorParts* EditorController::parts() noexcept
{
    return attachment_ != nullptr ? &attachment_->parts : nullptr;
}

CommitResult EditorController::setPerformanceConfig(const synth::PerformanceConfig& config)
{
    const auto result = engine_.setPerformanceConfig(config);
    if (!result.ok() && !result.error.empty())
        showMessage(result.error);
    return result;
}

synth::PerformanceConfig EditorController::performanceConfig() const
{
    return engine_.performanceConfig();
}

void EditorController::attach(EditorView& view)
{
    detach();
    attachment_ = std::make_unique<Attachment>(*this, view);
    auto& parts = attachment_->parts;
    auto& shell = view.shell();

    shell.setProfile(platform_.profile);
    shell.setSelectPluginCallback([this] { engine_.retry(); });
    // The top bar registration keeps this callback and adds the New preset templates to it.
    shell.setDocumentCallback([this](ui::DocumentCommand command) { handleDocumentCommand(command); });
    shell.setTabCallback([this](ui::EditorTab tab) { showPage(tab); });
    shell.setGlobalCallback([&view] { view.shell().showModal(&view.global(), &view.shell().globalButton()); });
    view.global().setCloseCallback([&view] { view.shell().closeModal(); });

    const auto control = [this](const ui::ControlEvent& event)
    {
        if (const auto result = wiring_.control(event); result.changed)
            refresh();
        else if (!result.ok())
        {
            showMessage(result.error);
            refresh();
        }
    };
    view.routing().setControlCallback(control);
    view.effects().setControlCallback(control);
    view.global().setControlCallback(control);
    view.global().setClockCallback([this](const ui::GlobalClockEvent& event) { changeClock(event); });
    view.workspace().setNoteCallback([this](const MpeLayout& input)
    {
        if (const auto result = engine_.setMpe(input); !result.ok())
            showMessage(result.error);
        refresh();
    });
    view.workspace().setMacroCallback(
        [this, &view](const ui::MacroAction& action)
        {
            const auto result = wiring_.macro(action);
            if (!result.ok())
                showMessage(result.error);
            view.workspace().setLiveMacros(engine_.liveMacros());
        });
    view.workspace().setPianoCallback(
        [this](const ui::PianoGestureAction& action) { static_cast<void>(engine_.pianoGesture(action)); });
    view.seaboard().setPianoCallback(
        [this](const ui::PianoGestureAction& action) { static_cast<void>(engine_.pianoGesture(action)); });
    // The PERFORM view and the SEABOARD instrument share the SEABOARD tab. The switch on each view moves to the other.
    view.seaboard().setPerformCallback([this] { showPerform(); });
    const auto tuningAction = [this](const ui::AudioMidiAction& action)
    {
        if (engine_.engineChoice() != EngineChoice::Solstice)
            return;
        if (const auto tuning = applyTuningAction(engine_.tuning(), action))
        {
            const auto result = engine_.setTuning(*tuning);
            if (!result.ok() && attachment_->parts.showMessage)
                attachment_->parts.showMessage(result.error);
            refresh();
        }
    };
    view.seaboard().tuningButton().setActionCallback(tuningAction);
    view.perform().tuningButton().setActionCallback(tuningAction);
    view.perform().setPianoCallback(
        [this](const ui::PianoGestureAction& action) { static_cast<void>(engine_.pianoGesture(action)); });
    view.perform().setActionCallback(
        [this, &view](const ui::PerformancePanelAction& action)
        {
            if (const auto* change = std::get_if<ui::PerformanceSettingsChange>(&action))
            {
                const auto result = engine_.setPerformanceConfig(editor::performanceConfig(change->settings));
                if (!result.ok())
                {
                    showMessage(result.error);
                    refresh();
                }
            }
            else if (const auto* tempo = std::get_if<ui::PerformanceTempoChange>(&action))
                changeClock({ ui::GlobalClockAction::SetTempo, tempo->bpm });
            else if (const auto* macro = std::get_if<ui::MacroAction>(&action))
            {
                const auto result = wiring_.macro(*macro);
                if (!result.ok())
                    showMessage(result.error);
                view.workspace().setLiveMacros(engine_.liveMacros());
            }
            else
            {
                showPage(ui::EditorTab::Seaboard);
            }
        });
    // Each window reads the system animation setting once. The page keeps it across model updates.
    auto seaboard = view.seaboard().model();
    seaboard.reducedMotion = solstice::win::reducedMotion();
    view.seaboard().setModel(std::move(seaboard));

    parts.log = log_;
    parts.confirm = [this](std::string message, std::function<void()> accept) { confirm(message, std::move(accept)); };
    parts.saveDocument = [this](std::function<void()> after) { saveDocument(std::move(after)); };
    parts.routeCurveFile = [this](const ui::RouteCurveFileAction& action) { routeCurveFile(action); };
    parts.expressionCurveFile = [this](const ui::ExpressionCurveFileAction& action) { expressionCurveFile(action); };
    parts.multiModFile = [this](ui::MultiModFileAction action) { multiModFile(action); };
    parts.candidate = &candidate_;
    parts.browser = &view.browser();
    parts.seaboard = &view.seaboard();
    parts.perform = &view.perform();
    parts.saveAs = &view.saveAs();
    parts.userPresets = [this] { return platform_.paths.myPresets; };
    parts.library = &library_;
    parts.collections = collections_.get();
    parts.refreshLibrary = [this] { scanLibrary(); };
    parts.openFolder = platform_.openFolder ? platform_.openFolder : FolderOpener(openFolderInExplorer);
    parts.profile = platform_.profile;
    parts.openDeviceSettings = platform_.openDeviceSettings;
    parts.openRoliSetup = platform_.openRoliSetup;
    if (platform_.updateMenu && platform_.updateCommand)
    {
        parts.updateMenu = platform_.updateMenu;
        parts.updateCommand = platform_.updateCommand;
    }
    // A computer without a touch screen does not need the Windows touch gesture setting.
    if (solstice::win::touchScreen())
        parts.openTouchSettings = [this]
        {
            if (const auto result = solstice::win::openTouchSettings(); !result.ok)
                showMessage("Windows Settings did not open the Touch page. " + result.message);
        };
    parts.history = &history_;

    // Each Equator2 replica slice connects its views in its own registration, in this fixed order.
    registerPanelState(parts);
    registerTopBar(parts);
    registerSynth(parts);
    registerRouting(parts);
    registerEffects(parts);
    registerWorkspace(parts);
    registerGlobal(parts);
    registerModulationPopup(parts);
    registerGestures(parts);
    registerUnsaved(parts);
    registerPresetBrowser(parts);
    registerSaveAs(parts);
    registerHelp(parts);
    parts.contentBrowser = [this](const ui::ContentBrowserAction& action) { contentBrowserAction(action); };
    parts.effectChainFile = [this](ui::EffectChainFileAction action) { effectChainFile(action); };
    parts.effectPresetFile = [this](const ui::EffectPresetFileAction& action) { effectPresetFile(action); };

    refresh();
    if (!contentScanned_ && platform_.content)
        scanContent();
}

void EditorController::scanContent()
{
    contentScanned_ = true;
    startContentJob(std::nullopt);
}

void EditorController::contentBrowserAction(const ui::ContentBrowserAction& action)
{
    if (const auto* choice = std::get_if<ui::ContentEvent>(&action))
    {
        const auto result = choice->kind == ui::ContentKind::Instrument
                                ? wiring_.instrumentChoice(choice->source, choice->content)
                                : wiring_.contentChoice(choice->source, choice->content);
        if (!result.ok())
            showMessage(result.error);
        refresh();
    }
    else if (std::holds_alternative<ui::ContentRefresh>(action))
    {
        scanContent();
    }
    else if (const auto* request = std::get_if<ui::ContentImport>(&action))
    {
        if (!platform_.content)
            showMessage("Solstice cannot add files here.");
        else if (!request->files.isEmpty())
            startContentJob(*request);
    }
    else if (const auto* reveal = std::get_if<ui::ContentReveal>(&action))
    {
        const std::filesystem::path path(reveal->path.toWideCharPointer());
        std::error_code error;
        if (path.empty())
            return;
        if (std::filesystem::is_regular_file(path, error) && platform_.reveal)
        {
            platform_.reveal(path);
            return;
        }
        auto folder = std::filesystem::is_regular_file(path, error) ? path.parent_path() : path;
        // The user folders can be missing until the first import. The folder button makes them.
        if (!std::filesystem::exists(folder, error))
            std::filesystem::create_directories(folder, error);
        const auto open = platform_.openFolder ? platform_.openFolder : FolderOpener(openFolderInExplorer);
        if (const auto message = open(folder); !message.empty())
            showMessage(message);
    }
}

void EditorController::startContentJob(std::optional<ui::ContentImport> request)
{
    if (!platform_.content)
        return;
    std::weak_ptr<bool> alive = alive_;
    juce::Thread::launch([this, alive, roots = *platform_.content, request = std::move(request)]
    {
        ContentJob job;
        try
        {
            if (request)
            {
                const auto instrument = request->kind == ui::ContentKind::Instrument;
                for (const auto& file : request->files)
                {
                    const std::filesystem::path audio(file.toWideCharPointer());
                    const auto result = instrument ? synth::importUserSample(audio, roots.userInstruments)
                                                   : synth::importUserWavetable(audio, roots.userWavetables);
                    if (!result.ok)
                        job.errors.push_back(audio.filename().u8string() + ": " + result.message);
                    else if (job.imported.empty())
                        job.imported = result.id;
                }
            }
            job.wavetables = builtInWavetables();
            for (auto& entry : discoverWavetables(roots.factoryWavetables, roots.soundpacks, roots.userWavetables))
                job.wavetables.push_back(std::move(entry));
            job.instruments = discoverInstruments(roots.factoryInstruments, roots.soundpacks, roots.userInstruments);
        }
        catch (const std::exception& exception)
        {
            job.errors.push_back(std::string("Solstice cannot read the content folders: ") + exception.what());
        }
        juce::MessageManager::callAsync([this, alive, roots, request, job = std::move(job)]() mutable
        {
            if (alive.expired())
                return;
            ++previewGeneration_;
            previewCatalog_.reset();
            previewSources_.reset();
            wiring_.setUserContentFolders(roots.userWavetables, roots.userInstruments);
            if (!job.wavetables.empty() || !job.instruments.empty())
            {
                wiring_.setWavetables(std::move(job.wavetables));
                wiring_.setInstruments(std::move(job.instruments));
            }
            if (request && !job.imported.empty())
            {
                const auto& choices = wiring_.structureChoices();
                const auto instrument = request->kind == ui::ContentKind::Instrument;
                const auto index = instrument
                    ? std::find_if(choices.instruments.begin(), choices.instruments.end(),
                                   [&job](const InstrumentChoice& item) { return item.uuid == job.imported; })
                          - choices.instruments.begin()
                    : std::find_if(choices.wavetables.begin(), choices.wavetables.end(),
                                   [&job](const WavetableChoice& item) { return item.id == job.imported; })
                          - choices.wavetables.begin();
                const auto result = instrument ? wiring_.instrumentChoice(request->source, static_cast<int>(index))
                                               : wiring_.contentChoice(request->source, static_cast<int>(index));
                if (!result.ok())
                    job.errors.push_back(result.error);
            }
            if (!job.errors.empty())
            {
                std::string message;
                for (const auto& error : job.errors)
                    message += (message.empty() ? "" : "\n") + error;
                showMessage(message);
            }
            refresh();
        });
    });
}

void EditorController::detach() noexcept
{
    stopTimer();
    liveDestination_.restart();
    if (attachment_ == nullptr)
        return;
    // The top bar registration set the status callback with references to the parts.
    engine_.setStatusCallback({});
    attachment_->view.global().setClockCallback({});
    attachment_->view.workspace().setNoteCallback({});
    attachment_->view.perform().setActionCallback({});
    attachment_->view.seaboard().setPerformCallback({});
    attachment_->view.seaboard().tuningButton().setActionCallback({});
    attachment_->view.perform().tuningButton().setActionCallback({});
    *attachment_->alive = false;
    attachment_.reset();
}

void EditorController::showPage(const ui::EditorTab tab)
{
    if (attachment_ == nullptr)
        return;
    if (tab == ui::EditorTab::Install)
    {
        if (platform_.openInstall)
            platform_.openInstall();
        return;
    }

    auto& view = attachment_->view;
    auto& shell = view.shell();
    clearLiveDestination();
    page_ = tab;
    performShown_ = false;
    shell.setSelectedTab(tab);
    shell.setNavigationVisible(true);
    juce::Component* page = &view.synth();
    if (tab == ui::EditorTab::Routing)
        page = &view.routing();
    else if (tab == ui::EditorTab::Effects)
        page = &view.effects();
    if (tab == ui::EditorTab::Seaboard)
    {
        // The SEABOARD page shows only the instrument, so it has no lower workspace. Space plays at once.
        shell.setPage(&view.seaboard(), ui::editorTabName(tab), nullptr);
        view.seaboard().surface().grabKeyboardFocus();
    }
    else
    {
        // SYNTH, ROUTING, and EFFECTS share one lower workspace.
        shell.setPage(page, ui::editorTabName(tab), &view.workspace());
    }
    if (platform_.editorShown)
        platform_.editorShown();

    // Notes released while another page showed must not show a new Lift on the first tick.
    if (!isTimerRunning())
        pianoFeedback_.resume([this] { return engine_.feedback(); });
    startTimerHz(30);
    if (!libraryOpened_)
    {
        libraryOpened_ = true;
        scanLibrary();
    }

    // A page lays out when its bounds change. The first ROUTING layout takes about 28 ms in Release under x64
    // emulation. The hidden pages get the page bounds once after the editor opens, so the first switch to them
    // does less work.
    if (attachment_ != nullptr && !attachment_->hiddenPagesLaidOut)
    {
        attachment_->hiddenPagesLaidOut = true;
        const std::weak_ptr<bool> alive = attachment_->alive;
        juce::Timer::callAfterDelay(1000, [this, alive]
        {
            if (alive.expired() || !*alive.lock() || attachment_ == nullptr)
                return;
            auto& view = attachment_->view;
            for (auto* hidden : std::initializer_list<juce::Component*> { &view.synth(), &view.routing(), &view.effects() })
                if (hidden->getParentComponent() == nullptr)
                    hidden->setBounds(view.shell().pageBounds(true));
        });
    }
}

void EditorController::showPerform()
{
    if (attachment_ == nullptr)
        return;
    showPage(ui::EditorTab::Seaboard);
    auto& view = attachment_->view;
    performShown_ = true;
    view.shell().setPage(&view.perform(), "PERFORM", nullptr);
    view.perform().viewSwitch().grabKeyboardFocus();
}

void EditorController::changeClock(const ui::GlobalClockEvent& event)
{
    const auto plugin = platform_.profile == ShellProfile::Plugin;
    auto project = plugin ? engine_.projectClock() : std::nullopt;
    if (plugin ? !project : !engine_.standaloneClockAvailable())
        return;
    if (project)
        clock_.setTempo(project->userBpm);
    const auto old = clock_.tempo();
    const auto select = event.action == ui::GlobalClockAction::SelectExternal
        || event.action == ui::GlobalClockAction::SelectInternal;
    if (select)
    {
        const auto external = event.action == ui::GlobalClockAction::SelectExternal;
        if (!project || project->external == external)
            return;
        project->external = external;
        clock_ = {};
        clock_.setTempo(old);
    }
    else
    {
        if (project && project->external)
            return;
        switch (event.action)
        {
            case ui::GlobalClockAction::SetTempo: clock_.setTempo(event.tempo); break;
            case ui::GlobalClockAction::PreviousTempo: clock_.step(-1); break;
            case ui::GlobalClockAction::NextTempo: clock_.step(1); break;
            case ui::GlobalClockAction::Tap: clock_.tap(juce::Time::getMillisecondCounterHiRes()); break;
            default: return;
        }
        if (old == clock_.tempo())
            return;
        if (project)
            project->userBpm = static_cast<float>(clock_.tempo());
    }
    const auto result = project ? engine_.setProjectClock(*project) : engine_.setStandaloneTempo(clock_.tempo());
    if (!result.ok())
    {
        clock_.setTempo(old);
        showMessage(result.error);
    }
    refresh();
}

void EditorController::updateSourcePreviews()
{
    if (platform_.content && previewGeneration_ == 0)
        return;
    const auto sources = previewSources(*session_.document(), state_.values);
    auto changed = sources;
    auto& shown = state_.synth.sourcePreviews;
    shown.resize(sources.size());
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        if (previewSources_ && (*previewSources_)[i] == sources[i])
        {
            shown[i] = previewTraces_[i];
            changed[i] = {};
        }
        else
            shown[i].clear();
    }
    if (previewRunning_ || (previewSources_ && *previewSources_ == sources))
        return;

    // One worker serves the latest selection. A change during a load replaces the pending request.
    previewRunning_ = true;
    std::weak_ptr<bool> alive = alive_;
    juce::Thread::launch([this, alive, sources, changed, generation = previewGeneration_, catalog = previewCatalog_,
                          roots = platform_.content.value_or(ContentRoots{})]() mutable
    {
        std::vector<std::vector<ui::GraphPoint>> traces;
        try
        {
            traces = sourcePreviews(changed, roots, catalog);
        }
        catch (const std::exception&)
        {
            traces.resize(sources.size());
        }
        if (alive.expired())
            return;
        juce::MessageManager::callAsync([this, alive, generation, sources, catalog = std::move(catalog),
                                         traces = std::move(traces)]() mutable
        {
            if (alive.expired())
                return;
            previewRunning_ = false;
            if (generation == previewGeneration_)
            {
                previewCatalog_ = std::move(catalog);
                if (previewSources_)
                    for (std::size_t i = 0; i < sources.size(); ++i)
                        if (sources[i] == (*previewSources_)[i])
                            traces[i] = std::move(previewTraces_[i]);
                previewSources_ = sources;
                previewTraces_ = std::move(traces);
            }
            if (attachment_)
            {
                updateSourcePreviews();
                attachment_->view.synth().setModel({ state_.values, state_.synth, true });
            }
        });
    });
}

void EditorController::refresh()
{
    if (attachment_ == nullptr)
        return;
    auto& view = attachment_->view;
    const auto live = engine_.liveMacros();
    const auto pianoReady = engine_.pianoReady();
    const auto hostState = view.shell().hostStatus().state;
    const auto hostDetail = view.shell().hostStatus().detail;
    const auto plugin = platform_.profile == ShellProfile::Plugin;
    const juce::String pianoStatus = pianoReady ? juce::String()
        : hostDetail.isNotEmpty() ? hostDetail
        : hostState == ui::HostState::Error
            ? juce::String(plugin ? "Engine unavailable" : "VST3 unavailable")
            : juce::String(plugin ? "Waiting for engine..." : "Waiting for VST3...");
    updateSourcePreviews();
    view.synth().setModel({ state_.values, state_.synth, true });
    view.workspace().setModel({ state_.values, state_.synth, true, live, pianoReady, pianoStatus,
                                engine_.mpe(), engine_.engineChoice() == EngineChoice::Solstice });
    auto seaboard = view.seaboard().model();
    seaboard.pianoEnabled = pianoReady;
    seaboard.pianoStatus = pianoStatus;
    // Only the native engine plays tuning offsets. Hosted Studio Player keeps its usual notes.
    keyTuning_ = keyTuning();
    seaboard.quarterTones = keyTuning_.quarterToneKeys;
    seaboard.keyCents = keyTuning_.keyCents;
    seaboard.pianoNotices.clear();
    if (!pianoReady)
        seaboard.pianoNotices.push_back({ ui::HelpNoticeKind::DisabledDependency,
                                          pianoStatus.isNotEmpty() ? pianoStatus : juce::String("The VST3 host is not ready."),
                                          "Wait for VST3 Ready, or use Select VST3." });
    view.seaboard().setModel(std::move(seaboard));
    auto perform = performanceModel(engine_.performanceConfig(), live, pianoReady, pianoStatus);
    const auto project = plugin ? engine_.projectClock() : std::nullopt;
    if (project)
        clock_.setTempo(project->userBpm);
    const auto clockAvailable = plugin ? project && !project->external : engine_.standaloneClockAvailable();
    perform.clock = clockAvailable ? ui::PerformanceClock::Standalone
                                   : plugin ? ui::PerformanceClock::Daw : ui::PerformanceClock::Unavailable;
    perform.tempoBpm = clock_.tempo();
    perform.quarterTones = keyTuning_.quarterToneKeys;
    perform.keyCents = keyTuning_.keyCents;
    perform.macroDescriptions = state_.synth.macroDescriptions;
    view.perform().setModel(std::move(perform));
    view.seaboard().tuningButton().setTuning(keyTuning_.settings);
    view.perform().tuningButton().setTuning(keyTuning_.settings);
    view.routing().setModel({ state_.values, true });
    view.effects().setModel({ state_.values, true, session_.editable() });
    view.global().setModel({ state_.values, true, clockAvailable, clock_.tempo(), project.has_value(),
                             project && project->external });
    updateDocumentModel();
    for (const auto& update : attachment_->parts.modelUpdates)
        update();
}

EditorController::KeyTuning EditorController::keyTuning() const
{
    KeyTuning result;
    const auto tuning = engine_.tuning();
    // The Tuning button shows the stored setting, and Unavailable while hosted Studio Player plays.
    result.settings = tuningModel(tuning);
    result.settings.available = engine_.engineChoice() == EngineChoice::Solstice;
    if (!result.settings.available)
    {
        result.settings.unavailableText = "Tuning modes require the Solstice engine";
        return result;
    }
    result.quarterToneKeys = tuning.mode == synth::TuningMode::QuarterToneKeys;
    if (tuning.mode == synth::TuningMode::Maqam)
        std::copy(tuning.cents.begin(), tuning.cents.end(), result.keyCents.begin());
    return result;
}

void EditorController::updateDocumentModel()
{
    const auto pathName = session_.path() ? session_.path()->stem().wstring() : std::wstring(L"init MPE");
    attachment_->view.shell().setDocument(documentModel(
        session_, juce::String(pathName.c_str()), attachment_->view.shell().hostStatus()));
}

void EditorController::continueAfterUnsaved(std::function<void()> action)
{
    if (attachment_ != nullptr && attachment_->parts.continueAfterUnsaved)
        attachment_->parts.continueAfterUnsaved(std::move(action));
    else if (action)
        action();
}

void EditorController::setPaths(EditorPaths paths)
{
    const auto newPresets = paths.myPresets != platform_.paths.myPresets;
    platform_.paths = std::move(paths);
    collections_.reset();
    if (!platform_.paths.favorites.empty())
        collections_ = std::make_unique<PresetCollections>(
            platform_.paths.favorites, session_.factoryRoot(), platform_.paths.playlists);
    if (attachment_ != nullptr)
        attachment_->parts.collections = collections_.get();
    if (newPresets && libraryOpened_)
        scanLibrary();
}

void EditorController::scanLibrary()
{
    if (platform_.paths.myPresets.empty())
        return;
    library_.scan(session_.factoryRoot() / "Presets", platform_.paths.myPresets,
                  platform_.paths.soundpacks);
}

void EditorController::documentReplaced()
{
    if (platform_.profile == ShellProfile::Plugin)
        clock_ = {};
    wiring_.documentReplaced();
    history_ = PresetHistory();
    history_.observe(session_);
    pianoFeedback_.clear();
    refresh();
}

void EditorController::showMessage(const std::string& message)
{
    if (message.empty())
        return;
    juce::NativeMessageBox::showMessageBoxAsync(
        juce::MessageBoxIconType::WarningIcon, "Solstice", juce::String(juce::CharPointer_UTF8(message.c_str())),
        attachment_ != nullptr ? &attachment_->view.shell() : nullptr);
}

std::uint64_t EditorController::openCandidate(std::shared_ptr<const preset::PresetDocument> document)
{
    const auto result = candidate_.open(session_, std::move(document));
    reportSessionResult(result);
    if (!result.ok)
        return 0;
    wiring_.documentReplaced();
    pianoFeedback_.clear();
    return candidate_.attachment();
}

bool EditorController::candidateOpen(const std::uint64_t attachment) const noexcept
{
    return candidate_.owns(session_, attachment);
}

void EditorController::discardCandidate(const std::uint64_t attachment)
{
    if (!candidate_.owns(session_, attachment))
        return;
    if (!candidate_.edited(session_))
    {
        restoreEarlierPreset();
        return;
    }
    // The prompt is asynchronous. A navigation or a new candidate before OK ends this attachment.
    confirm("Discard your edits to the candidate? Solstice opens the preset from before the match again.",
            [this, attachment]
            {
                if (candidate_.owns(session_, attachment))
                    restoreEarlierPreset();
            },
            "Discard");
}

void EditorController::markCandidate(const std::uint64_t attachment, std::vector<CandidateMark> marks)
{
    if (!candidate_.owns(session_, attachment))
        return;
    candidate_.setMarks(std::move(marks));
    wiring_.sync();
    refresh();
}

bool EditorController::updateCandidate(const std::uint64_t attachment,
                                       std::shared_ptr<const preset::PresetDocument> document,
                                       std::vector<CandidateMark> marks)
{
    const auto result = candidate_.update(session_, attachment, std::move(document), std::move(marks));
    reportSessionResult(result);
    if (!result.ok)
        return false;
    wiring_.documentReplaced();
    pianoFeedback_.clear();
    refresh();
    return true;
}

std::vector<std::string> EditorController::pinnedFields() const
{
    return candidate_.pinned(session_);
}

juce::Component* EditorController::focusControl(const std::string& fieldId)
{
    if (attachment_ == nullptr || fieldId.empty())
        return nullptr;
    auto& view = attachment_->view;
    auto& panel = attachment_->parts.panel;
    const auto id = juce::String::fromUTF8(fieldId.c_str());
    // SYNTH shows the controls of one source and the workspace shows one envelope, so select the section first.
    const auto number = [&id](const juce::String& prefix)
    {
        return id.startsWith(prefix) ? id.fromFirstOccurrenceOf(prefix, false, false).getIntValue() : 0;
    };
    auto changed = false;
    if (const auto source = number("Source "); source >= 1 && source <= ui::editorSourceCount
                                                 && panel.source != std::optional<int>(source - 1))
    {
        panel.source = source - 1;
        panel.lastSource = source - 1;
        changed = true;
    }
    const auto envelope = id.startsWith("Amp Envelope ") ? 1 : number("Envelope ");
    if (envelope >= 1 && envelope <= ui::editorEnvelopeCount && panel.envelope != envelope - 1)
    {
        panel.envelope = envelope - 1;
        changed = true;
    }
    if (changed)
        refresh();

    const auto shown = page_ == ui::EditorTab::Routing || page_ == ui::EditorTab::Effects ? page_ : ui::EditorTab::Synth;
    const std::array<std::pair<ui::EditorTab, juce::Component*>, 3> pages {
        { { ui::EditorTab::Synth, &view.synth() }, { ui::EditorTab::Routing, &view.routing() },
          { ui::EditorTab::Effects, &view.effects() } }
    };
    juce::Component* control = nullptr;
    auto tab = shown;
    for (const auto& [page, root] : pages)
        if (page == shown)
            control = findById(*root, id);
    for (const auto& [page, root] : pages)
        if (control == nullptr && page != shown)
            if ((control = findById(*root, id)) != nullptr)
                tab = page;
    if (control == nullptr)
        control = view.workspace().findControl(id);
    if (control == nullptr)
        return nullptr;
    showPage(tab);
    scrollIntoView(*control);
    control->grabKeyboardFocus();
    return control;
}

void EditorController::restoreEarlierPreset()
{
    if (attachment_ != nullptr)
    {
        solstice::editor::restoreCandidate(attachment_->parts);
        pianoFeedback_.clear();
        return;
    }
    const auto result = candidate_.restore(session_);
    reportSessionResult(result);
    if (result.ok)
        wiring_.documentReplaced();
}

void EditorController::confirm(const std::string& message, std::function<void()> accept, const char* acceptLabel)
{
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel(
        juce::MessageBoxIconType::WarningIcon, "Solstice", juce::String(juce::CharPointer_UTF8(message.c_str())),
        acceptLabel, "Cancel", attachment_ != nullptr ? &attachment_->view.shell() : nullptr);
    const std::weak_ptr<bool> alive = attachment_ != nullptr ? attachment_->alive : std::shared_ptr<bool> {};
    juce::NativeMessageBox::showAsync(options, [alive, accept = std::move(accept)](int result)
    {
        const auto open = alive.lock();
        if (result == 1 && open != nullptr && *open && accept)
            accept();
    });
}

void EditorController::libraryChanged()
{
    if (attachment_ == nullptr)
        return;
    auto& parts = attachment_->parts;
    if (parts.updateBrowserModel)
        parts.updateBrowserModel();
    if (parts.updateTopBar)
        parts.updateTopBar();
}

void EditorController::timerCallback()
{
    if (attachment_ == nullptr)
    {
        stopTimer();
        return;
    }
    auto& view = attachment_->view;
    // Onboarding and the INSTALL page of the desktop app show no lower workspace.
    if (!view.shell().isNavigationVisible() || view.shell().selectedTab() == ui::EditorTab::Install)
    {
        clearLiveDestination();
        return;
    }
    // The settings card changes the tuning and the engine choice outside the editor, so the tick shows the change.
    if (keyTuning_ != keyTuning()
        || (view.workspace().view().noteConfiguration && view.workspace().model().input != engine_.mpe()))
        refresh();
    // Each setter returns at once when the value did not change, so an idle tick does no UI work.
    // The workspace piano, the browser audition piano, and the Seaboard Block play one engine, so all show the same notes.
    const auto engineFeedback = engine_.feedback();
    auto feedback = pianoFeedback_.map(engineFeedback, engine_.pitchBendRange());
    view.browser().setPianoFeedback(feedback);
    view.seaboard().setPianoFeedback(feedback);
    view.perform().setPianoFeedback(feedback);
    {
        // The engine reports what the note tools play. The view draws it at the timer rate and keeps no clock.
        const auto activity = engine_.performanceActivity();
        ui::PerformancePlayback playback;
        playback.steps = activity.steps;
        for (std::size_t note = 0; note < 128; ++note)
            playback.generated.set(note, ((activity.notes[note / 64] >> (note % 64)) & 1U) != 0);
        for (std::size_t index = 0; index < engineFeedback.noteCount; ++index)
            if (engineFeedback.notes[index].active)
                playback.held.push_back(engineFeedback.notes[index].note);
        view.perform().setPlayback(playback);
    }
    view.workspace().setPianoFeedback(std::move(feedback));
    const auto markers = expressionMarkers(engineFeedback, wiring_.structureChoices());
    view.workspace().setExpressionMarkers(markers);
    if (attachment_->parts.showCurveMarkers)
        attachment_->parts.showCurveMarkers(markers);
    if (view.shell().hostStatus().state == ui::HostState::Ready)
    {
        const auto live = engine_.liveMacros();
        view.workspace().setLiveMacros(live);
        view.perform().setLiveMacros(live);
    }
    // Only the SYNTH page draws the live output. Another page clears it, so SYNTH never shows an old trace.
    if (view.shell().selectedTab() == ui::EditorTab::Synth)
    {
        auto output = engine_.output();
        view.synth().setLiveOutput(liveOutput_.map(
            output.sequence != 0 ? std::optional<synth::LiveOutputSnapshot>(std::move(output)) : std::nullopt));
        if (!engine_.sourceOutput(*sourceSnapshot_))
            sourceSnapshot_->sequence = 0;
        view.synth().setLiveSources(liveSources_.map(*sourceSnapshot_));
    }
    else
    {
        view.synth().setLiveOutput({});
        view.synth().setLiveSources({});
    }
    if ((view.shell().selectedTab() == ui::EditorTab::Synth
         || view.shell().selectedTab() == ui::EditorTab::Effects)
        && !performShown_)
        showLiveDestination(engineFeedback);
    else
        clearLiveDestination();
}

void EditorController::clearLiveDestination()
{
    // The marker waits for a snapshot newer than the one present when a destination page shows again.
    liveDestination_.restart();
    for (auto* knob : liveDestinationKnobs(attachment_->view.synth()))
        if (knob != nullptr)
            knob->setModulationCurrent(std::nullopt);
    clearEffectDestinations(attachment_->view.effects());
    auto& view = attachment_->view;
    showLiveRoutes({}, { &view.synth(), &view.effects(), &view.workspace() },
                   liveDestinationKnobs(view.synth()), {}, std::nullopt);
}

void EditorController::showLiveDestination(const EngineFeedback& feedback)
{
    const auto value = liveDestination_.value(
        feedback.destination, juce::Time::getMillisecondCounterHiRes());
    auto& view = attachment_->view;
    if (view.shell().selectedTab() == ui::EditorTab::Effects)
    {
        for (auto* knob : liveDestinationKnobs(attachment_->view.synth()))
            if (knob != nullptr)
                knob->setModulationCurrent(std::nullopt);
        showLiveEffectDestination(attachment_->view.effects(), value);
        showLiveRoutes({ &view.effects(), &view.workspace() }, { &view.synth() },
                       liveDestinationKnobs(view.synth()), wiring_.structureChoices().liveRoutes, value);
        return;
    }
    clearEffectDestinations(attachment_->view.effects());
    const auto knobs = liveDestinationKnobs(attachment_->view.synth());
    showLiveRoutes({ &view.synth(), &view.workspace() }, { &view.effects() }, knobs,
                   wiring_.structureChoices().liveRoutes, value);
    setLiveDestination(knobs[0], value ? value->filter1Cutoff : std::nullopt);
    setLiveDestination(knobs[1], value ? value->filter2Cutoff : std::nullopt);
    setLiveDestination(knobs[2], value ? value->filter1Resonance : std::nullopt);
    setLiveDestination(knobs[3], value ? value->filter2Resonance : std::nullopt);
    setLiveDestination(knobs[4], value ? value->filter1Drive : std::nullopt);
    setLiveDestination(knobs[5], value ? value->filter2Drive : std::nullopt);
    for (std::size_t source = 0; source < sourceFilterCutoffIds.size(); ++source)
    {
        setLiveDestination(knobs[source + 6],
            value ? value->sourceFilterCutoffs[source] : std::nullopt);
        setLiveDestination(knobs[source + 12],
            value ? value->sourceFilterResonances[source] : std::nullopt);
        setLiveDestination(knobs[source + 18],
            value ? value->sourceFilterDrives[source] : std::nullopt);
        setLiveDestination(knobs[source + 24],
            value ? value->sourceLevels[source] : std::nullopt);
        setLiveDestination(knobs[source + 30],
            value ? value->sourcePans[source] : std::nullopt);
    }
    for (std::size_t source = 0; source < sourceWavetablePositionIds.size(); ++source)
    {
        setLiveDestination(knobs[source + 36],
            value ? value->sourceWavetablePositions[source] : std::nullopt);
        setLiveDestination(knobs[source + 42],
            value ? value->sourceWavetableSymmetries[source] : std::nullopt);
    }
}

void EditorController::reportSessionResult(const PresetSessionResult& result)
{
    if (result.ok)
    {
        wiring_.sync();
        refresh();
        return;
    }
    if (!result.error.empty())
        showMessage(result.error);
    else if (!result.diagnostics.empty())
        showMessage(result.diagnostics.front().message);
}

void EditorController::choosePreset(std::function<void(const std::filesystem::path&)> complete)
{
    chooseFile(FileRequest::OpenPreset, std::move(complete));
}

void EditorController::chooseFile(FileRequest request, std::function<void(const std::filesystem::path&)> complete)
{
    if (attachment_ == nullptr)
        return;
    // The chooser belongs to the controller, so a result after the window closed still applies.
    const std::weak_ptr<bool> alive = alive_;
    auto finish = [alive, complete = std::move(complete)](const std::optional<std::filesystem::path>& path)
    {
        if (alive.lock() != nullptr && path)
            complete(*path);
    };
    if (platform_.chooseFile)
    {
        platform_.chooseFile(request, std::move(finish));
        return;
    }

    const auto start = juce::File(juce::String(platform_.paths.myPresets.wstring().c_str()));
    const auto chain = request == FileRequest::OpenEffectChain || request == FileRequest::SaveEffectChain;
    const auto effect = request == FileRequest::LoadEffectPreset || request == FileRequest::SaveEffectPreset;
    const auto expression = request == FileRequest::LoadExpressionCurve || request == FileRequest::SaveExpressionCurve;
    const auto multiMod = request == FileRequest::LoadMultiMod || request == FileRequest::SaveMultiMod;
    const auto save = request == FileRequest::SavePreset || request == FileRequest::SaveEffectChain
        || request == FileRequest::SaveEffectPreset || request == FileRequest::SaveExpressionCurve
        || request == FileRequest::SaveMultiMod;
    chooser_ = std::make_unique<juce::FileChooser>(
        multiMod ? (save ? "Save Multi-mod as" : "Load Multi-mod")
            : expression ? (save ? "Save curve" : "Load curve")
            : chain ? (save ? "Save effect chain" : "Load effect chain")
            : effect ? (save ? "Save effect preset" : "Load effect preset") : (save ? "Save preset" : "Open preset"),
        start, multiMod ? "*.equatormultimod" : expression ? "*.equatorcurve" : chain ? "*.equatoreffectchain"
            : effect ? "*.equatoreffect" : "*.equatorpreset", true);
    chooser_->launchAsync(
        (save ? juce::FileBrowserComponent::saveMode : juce::FileBrowserComponent::openMode)
            | (expression && save ? juce::FileBrowserComponent::warnAboutOverwriting : 0)
            | juce::FileBrowserComponent::canSelectFiles,
        [finish = std::move(finish)](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            finish(file != juce::File()
                       ? std::optional<std::filesystem::path>(file.getFullPathName().toWideCharPointer())
                       : std::nullopt);
        });
}

void EditorController::routeCurveFile(const ui::RouteCurveFileAction& action)
{
    const auto report = [this](const std::string& message)
    {
        if (attachment_ && attachment_->parts.showMessage)
            attachment_->parts.showMessage(message);
        else
            showMessage(message);
    };
    const auto exporting = action.operation == ui::RouteCurveFileOperation::Export;
    const auto engineRevision = exporting ? engine_.documentRevision() : std::nullopt;
    if (!wiring_.selectedRouteCurve(action) || (exporting && !engineRevision))
    {
        report("The selected route changed. Select it again.");
        refresh();
        return;
    }
    if (!exporting && !session_.editable())
    {
        report("This preset is read-only.");
        return;
    }
    const auto output = exporting ? wiring_.exportRouteCurve(action) : std::nullopt;
    if (exporting && !output)
    {
        report("The selected route has no curve to export.");
        return;
    }
    const std::weak_ptr<bool> alive = alive_;
    auto finish = [this, alive, action, output, report, exporting, engineRevision](const std::optional<std::filesystem::path>& path)
    {
        if (!alive.lock() || !path)
            return;
        if (!wiring_.selectedRouteCurve(action) || (exporting && engineRevision != engine_.documentRevision()))
        {
            report("The selected route changed. Select it again.");
            refresh();
            return;
        }
        if (output)
        {
            auto destination = *path;
            if (!juce::String(destination.extension().wstring().c_str()).equalsIgnoreCase(".equatorcurve"))
                destination += ".equatorcurve";
            if (const auto error = publishCurveFile(destination, *output); !error.empty())
                report(error);
            return;
        }
        std::ifstream input(*path, std::ios::binary);
        if (!input)
        {
            report("The curve file could not be read.");
            return;
        }
        const std::string bytes { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
        if (input.bad())
        {
            report("The curve file could not be read.");
            return;
        }
        const auto result = wiring_.importRouteCurve(action, bytes);
        if (attachment_)
            finishEdit(attachment_->parts, result);
        else if (!result.ok())
            report(result.error);
    };
    const auto request = exporting ? FileRequest::ExportRouteCurve : FileRequest::ImportRouteCurve;
    if (platform_.chooseFile)
    {
        platform_.chooseFile(request, std::move(finish));
        return;
    }
    const auto start = juce::File(juce::String(platform_.paths.myPresets.wstring().c_str()));
    chooser_ = std::make_unique<juce::FileChooser>(exporting ? "Export curve" : "Import curve", start,
                                                   "*.equatorcurve", true);
    const auto mode = exporting ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting
                                : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    chooser_->launchAsync(mode, [finish = std::move(finish)](const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        finish(file != juce::File() ? std::optional<std::filesystem::path>(file.getFullPathName().toWideCharPointer())
                                    : std::nullopt);
    });
}

void EditorController::expressionCurveFile(const ui::ExpressionCurveFileAction& action)
{
    const auto report = [this](const std::string& message)
    {
        if (attachment_ && attachment_->parts.showMessage)
            attachment_->parts.showMessage(message);
        else
            showMessage(message);
    };
    const auto engineRevision = engine_.documentRevision();
    if (!engineRevision || !wiring_.selectedExpressionCurve(action))
    {
        report("The selected curve changed. Select it again.");
        return;
    }
    const auto save = action.operation == ui::ExpressionCurveFileOperation::Save;
    if (!save && !session_.editable())
    {
        report("This preset is read-only.");
        return;
    }
    const auto output = save ? wiring_.exportExpressionCurve(action) : std::nullopt;
    if (save && !output)
    {
        report("The selected curve cannot be saved.");
        return;
    }
    chooseFile(save ? FileRequest::SaveExpressionCurve : FileRequest::LoadExpressionCurve,
        [this, action, output, report, save, engineRevision](const std::filesystem::path& selected)
        {
            if (!wiring_.selectedExpressionCurve(action) || engineRevision != engine_.documentRevision())
            {
                report("The selected curve changed. Select it again.");
                return;
            }
            auto path = selected;
            if (const auto extension = path.extension().string(); !extension.empty()
                && !juce::String(extension).equalsIgnoreCase(".equatorcurve"))
            {
                report("Choose an .equatorcurve file.");
                return;
            }
            if (path.extension().empty())
                path += ".equatorcurve";
            if (save)
            {
                if (output)
                    if (const auto error = publishCurveFile(path, *output); !error.empty())
                        report(error);
                return;
            }
            const auto bytes = readFileBytes(path);
            if (!bytes)
            {
                report("The curve file could not be read.");
                return;
            }
            const auto result = wiring_.importExpressionCurve(action, *bytes);
            if (attachment_)
                finishEdit(attachment_->parts, result);
            else if (!result.ok())
                report(result.error);
        });
}

void EditorController::multiModFile(ui::MultiModFileAction action)
{
    if (!attachment_)
        return;
    const std::weak_ptr<bool> window = attachment_->alive;
    const auto report = [this](const std::string& message)
    {
        if (attachment_ && attachment_->parts.showMessage)
            attachment_->parts.showMessage(message);
    };
    const auto generation = session_.documentGeneration();
    const auto revision = session_.revision();
    const auto engineRevision = engine_.documentRevision();
    const auto current = [this, action, generation, revision, engineRevision, window]
    {
        return !window.expired() && action.lane >= 0 && action.lane < 2
            && attachment_->parts.panel.lfo == ui::editorLfoTabCount - 2 + action.lane
            && generation == session_.documentGeneration() && revision == session_.revision()
            && engineRevision && engineRevision == engine_.documentRevision();
    };
    if (!current())
        return report("The selected Multi-mod changed. Select it again.");
    const auto save = action.operation == ui::MultiModFileAction::Operation::Save;
    if (!save && !session_.editable())
        return report("This preset is read-only.");
    const auto instance = static_cast<std::size_t>(action.lane + 1);
    const auto output = save ? preset::exportMultiModPreset(*session_.document(), instance) : std::nullopt;
    if (save && !output)
        return report("The selected Multi-mod cannot be saved.");
    chooseFile(save ? FileRequest::SaveMultiMod : FileRequest::LoadMultiMod,
        [this, current, report, instance, generation, output](std::filesystem::path path)
        {
            if (!current())
                return report("The selected Multi-mod changed. Select it again.");
            if (path.extension().empty())
                path += ".equatormultimod";
            if (!juce::String(path.extension().wstring().c_str()).equalsIgnoreCase(".equatormultimod"))
                return report("Choose an .equatormultimod file.");
            if (output)
            {
                if (const auto error = publishCurveFile(path, *output); !error.empty())
                    report(error);
                return;
            }
            auto bytes = readFileBytes(path);
            if (!bytes)
                return report("The Multi-mod file could not be read.");
            const auto result = wiring_.loadMultiMod(instance, generation, std::move(*bytes));
            if (attachment_)
                finishEdit(attachment_->parts, result);
        });
}

void EditorController::effectChainFile(ui::EffectChainFileAction action)
{
    const auto generation = session_.documentGeneration();
    const auto save = action == ui::EffectChainFileAction::Save;
    const auto engineRevision = save ? engine_.documentRevision() : std::nullopt;
    if (save && !engineRevision)
    {
        showMessage("The preset changed. Try the chain action again.");
        return;
    }
    chooseFile(save ? FileRequest::SaveEffectChain : FileRequest::OpenEffectChain,
        [this, generation, save, engineRevision](const std::filesystem::path& selected) {
            if (generation != session_.documentGeneration() || (save && engineRevision != engine_.documentRevision()))
            {
                showMessage("The preset changed. Try the chain action again.");
                return;
            }
            if (const auto error = chainPathError(selected); !error.empty())
            {
                showMessage(error);
                return;
            }
            auto path = selected;
            if (path.extension().empty())
                path += ".equatoreffectchain";
            if (!save)
            {
                const auto bytes = readFileBytes(path);
                if (!bytes)
                {
                    showMessage("The effect chain file could not be read.");
                    return;
                }
                const auto chain = preset::parseEffectChainFile(*bytes);
                if (!chain.valid())
                {
                    showMessage(chain.diagnostics.empty() ? "The effect chain file is invalid."
                                                          : chain.diagnostics.front().message);
                    return;
                }
                const auto result = wiring_.effectChainLoad(chain, generation);
                if (!result.ok())
                    showMessage(result.error);
                else if (result.changed)
                    refresh();
                return;
            }
            const auto document = session_.document();
            const auto text = document ? preset::emitEffectChain(*document, preset::newPresetUuid()) : std::nullopt;
            if (!text)
            {
                showMessage("The effect chain cannot be saved from this preset.");
                return;
            }
            std::error_code error;
            if (std::filesystem::exists(path, error))
            {
                showMessage("The effect chain file already exists. Choose a new file.");
                return;
            }
            if (error)
            {
                showMessage("The effect chain destination could not be checked.");
                return;
            }
            const std::vector<std::byte> bytes(
                reinterpret_cast<const std::byte*>(text->data()),
                reinterpret_cast<const std::byte*>(text->data() + text->size()));
            const auto temp = win::writeTempFile(path, bytes);
            if (!temp.status.ok)
            {
                showMessage(temp.status.message);
                return;
            }
            const auto published = win::publishNewFile(temp.path, path);
            if (!published.ok)
            {
                win::removeCreatedTemp(temp.path);
                showMessage(published.message);
            }
        });
}

void EditorController::effectPresetFile(const ui::EffectPresetFileAction& action)
{
    const auto report = [this](const std::string& message)
    {
        if (attachment_ && attachment_->parts.showMessage)
            attachment_->parts.showMessage(message);
        else
            showMessage(message);
    };
    const auto selected = [this, action]
    {
        return attachment_ && attachment_->view.effects().selectedSlot() == action.slot;
    };
    const auto engineRevision = engine_.documentRevision();
    if (!engineRevision || action.slot < 0 || action.slot >= 12 || !selected())
    {
        report("The selected effect changed. Select it again.");
        return;
    }
    const auto save = action.operation == ui::EffectPresetFileAction::Operation::Save;
    if (!session_.editable())
    {
        report("This preset is read-only.");
        return;
    }
    const auto generation = session_.documentGeneration();
    const auto document = session_.document();
    const auto output = save && document
        ? preset::emitEffectPreset(*document, static_cast<std::size_t>(action.slot + 1), preset::newPresetUuid())
        : std::nullopt;
    if (save && !output)
    {
        report("The selected effect cannot be saved.");
        return;
    }
    chooseFile(save ? FileRequest::SaveEffectPreset : FileRequest::LoadEffectPreset,
        [this, action, generation, engineRevision, output, report, save, selected](const std::filesystem::path& path)
        {
            if (!selected() || generation != session_.documentGeneration() || engineRevision != engine_.documentRevision())
            {
                report("The selected effect changed. Select it again.");
                return;
            }
            const auto extension = path.extension().string();
            if (!extension.empty() && !juce::String(extension).equalsIgnoreCase(".equatoreffect"))
            {
                report("Choose an .equatoreffect file.");
                return;
            }
            auto destination = path;
            if (extension.empty())
                destination += ".equatoreffect";
            if (save)
            {
                std::error_code error;
                if (std::filesystem::exists(destination, error))
                {
                    report("The effect preset file already exists. Choose a new file.");
                    return;
                }
                if (error)
                {
                    report("The effect preset destination could not be checked.");
                    return;
                }
                if (const auto failure = publishCurveFile(destination, *output); !failure.empty())
                    report(failure);
                return;
            }
            const auto bytes = readFileBytes(destination);
            if (!bytes)
            {
                report("The effect preset file could not be read.");
                return;
            }
            const auto parsed = preset::parseEffectPreset(*bytes);
            if (!parsed.valid())
            {
                report(parsed.diagnostics.empty() ? "The effect preset file is invalid."
                                                   : parsed.diagnostics.front().message);
                return;
            }
            const auto result = wiring_.effectPresetLoad(static_cast<std::size_t>(action.slot + 1),
                *parsed.effect, generation);
            if (!result.ok())
                report(result.error);
            else if (result.changed)
                refresh();
        });
}

void EditorController::openPath(const std::filesystem::path& path)
{
    const auto result = session_.open(path);
    reportSessionResult(result);
    if (result.ok)
    {
        wiring_.documentReplaced();
        pianoFeedback_.clear();
    }
}

void EditorController::openPresetFile(std::filesystem::path path)
{
    const std::weak_ptr<bool> alive = alive_;
    continueAfterUnsaved(
        [this, alive, path = std::move(path)]
        {
            if (alive.lock() != nullptr)
                openPath(path);
        });
}

void EditorController::saveDocument(std::function<void()> after)
{
    if (session_.path())
    {
        const auto result = session_.save();
        reportSessionResult(result);
        if (result.ok)
        {
            wiring_.documentSaved();
            scanLibrary();
            if (after)
                after();
        }
        return;
    }
    if (attachment_ != nullptr && attachment_->parts.openSaveAs)
        attachment_->parts.openSaveAs(std::move(after));
}

void EditorController::handleDocumentCommand(const ui::DocumentCommand command)
{
    switch (command)
    {
        case ui::DocumentCommand::New:
            continueAfterUnsaved(
                [this]
                {
                    const auto result = session_.newDocument();
                    reportSessionResult(result);
                    if (!result.ok)
                        return;
                    wiring_.documentReplaced();
                    pianoFeedback_.clear();
                });
            return;
        case ui::DocumentCommand::Open:
            continueAfterUnsaved(
                [this]
                {
                    choosePreset([this](const std::filesystem::path& path) { openPath(path); });
                });
            return;
        case ui::DocumentCommand::Save:
            saveDocument({});
            return;
        case ui::DocumentCommand::SaveAs:
            if (attachment_ != nullptr && attachment_->parts.openSaveAs)
                attachment_->parts.openSaveAs({});
            return;
    }
}
} // namespace solstice::editor
