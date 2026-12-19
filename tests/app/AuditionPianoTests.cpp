#include "DesktopEditorEngine.h"
#include "EditorController.h"
#include "EditorView.h"
#include "HostMidi.h"
#include "HostService.h"
#include "LiveAudioEngine.h"
#include "Preset.h"
#include "editor/EditorRegistration.h"

#include <doctest/doctest.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <Windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace host = solstice::host;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class TestSettings final
{
public:
    TestSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolsticeAuditionPianoTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

// The commands and the MIDI that one piano sent to the live engine.
struct Played
{
    std::vector<host::HostMidiCommand> commands;
    std::vector<juce::MidiBuffer> midi;
};

struct Render
{
    std::uint64_t hash = 14695981039346656037ULL;
    double rms = 0.0;
};

// Plays each MIDI buffer at the start of its own block, in order, then renders the tail.
Render render(host::LiveAudioEngine& engine, const std::vector<juce::MidiBuffer>& played)
{
    constexpr int block = 512;
    constexpr int blocksPerStep = 8;
    constexpr int tail = 40;
    engine.prepare(48000.0, block);
    juce::AudioBuffer<float> buffer(2, block);
    Render result;
    double energy = 0.0;
    const auto blocks = static_cast<int>(played.size()) * blocksPerStep + tail;
    for (int index = 0; index < blocks; ++index)
    {
        juce::MidiBuffer midi;
        if (index % blocksPerStep == 0 && index / blocksPerStep < static_cast<int>(played.size()))
            midi = played[static_cast<std::size_t>(index / blocksPerStep)];
        buffer.clear();
        engine.processBlock(buffer, midi);
        for (int channel = 0; channel < 2; ++channel)
            for (int frame = 0; frame < block; ++frame)
            {
                const auto sample = buffer.getSample(channel, frame);
                energy += static_cast<double>(sample) * sample;
                std::uint32_t bits = 0;
                std::memcpy(&bits, &sample, sizeof(bits));
                result.hash = (result.hash ^ bits) * 1099511628211ULL;
            }
    }
    engine.release();
    result.rms = std::sqrt(energy / (2.0 * block * blocks));
    return result;
}

Render renderPlayed(const std::string& bytes, const Played& played)
{
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.document != nullptr);
    auto compiled = host::compilePresetEngine(*parsed.document, 48000.0, {}, {});
    REQUIRE_MESSAGE(compiled.ok(), compiled.error);
    return render(*compiled.engine, played.midi);
}

void pumpFor(int milliseconds)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(milliseconds);
    do
    {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(1);
    } while (juce::Time::getMillisecondCounter() < end);
}

bool pumpUntil(const std::function<bool()>& done)
{
    for (int step = 0; step < 3000; ++step)
    {
        if (done())
            return true;
        pumpFor(20);
    }
    return done();
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down,
                            juce::int64 time, bool dragged)
{
    const auto at = juce::Time(time);
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             at,
             down,
             at,
             1,
             dragged };
}

// One mouse gesture on middle C at the same place of the key on each piano: a press in the centre, then a move
// of half a key to the right and up to the top quarter while the press ramp runs.
struct Gesture
{
    juce::Point<float> down;
    juce::Point<float> moved;
};

Gesture startGesture(ui::PianoKeyboard& piano, double& clock)
{
    const auto key = piano.keyBounds(60);
    REQUIRE_FALSE(key.isEmpty());
    const Gesture gesture { key.getCentre(),
                            { key.getCentreX() + key.getWidth() * 0.5f, key.getY() + key.getHeight() * 0.25f } };
    clock = 0.0;
    piano.mouseDown(mouseEvent(piano, gesture.down, gesture.down, 1000, false));
    clock = 200.0;
    piano.mouseDrag(mouseEvent(piano, gesture.moved, gesture.down, 1100, true));
    return gesture;
}

void endGesture(ui::PianoKeyboard& piano, const Gesture& gesture)
{
    piano.mouseUp(mouseEvent(piano, gesture.moved, gesture.down, 1150, false));
}

void checkSameCommands(const Played& browser, const Played& synth)
{
    REQUIRE(browser.commands.size() == synth.commands.size());
    for (std::size_t index = 0; index < browser.commands.size(); ++index)
    {
        CAPTURE(index);
        CHECK(browser.commands[index].kind == synth.commands[index].kind);
        CHECK(browser.commands[index].voiceId == synth.commands[index].voiceId);
        CHECK(browser.commands[index].note == synth.commands[index].note);
        CHECK(browser.commands[index].value == synth.commands[index].value);
    }
}
} // namespace

TEST_CASE("The browser audition piano plays and shows a gesture the same as the SYNTH piano")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    TestSettings settings;
    host::HostMidiRouter router;
    std::vector<std::string> compiled;
    std::unique_ptr<host::LiveAudioEngine> opened;
    Played* target = nullptr;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.compileEngine = [&compiled](const preset::PresetDocument& document, double sampleRate)
    {
        compiled.push_back(*document.bytes());
        return host::compilePresetEngine(document, sampleRate, {}, {});
    };
    hooks.openEngine = [&opened](std::unique_ptr<host::LiveAudioEngine> engine)
    {
        CHECK(engine != nullptr);
        opened = std::move(engine);
        return host::HostResult {};
    };
    hooks.midi = [&router, &target](const host::HostMidiCommand& command)
    {
        auto result = router.send(command);
        if (target != nullptr && result.accepted)
        {
            target->commands.push_back(command);
            target->midi.push_back(result.messages);
        }
        return result;
    };
    hooks.feedback = [&router] { return router.feedback(); };

    app::HostService service(settings.get(), std::move(hooks));
    app::DesktopEditorEngine engine { service };
    solstice::editor::EditorController controller(engine, {});
    // The piano test needs a built-in sound, not the installed Digital asset of init MPE.
    const auto plan = preset::planWavetableChoice(*controller.session().document(), 1, "sine", "Sine");
    REQUIRE(controller.session().applyEdit(controller.session().revision(), plan).ok);
    REQUIRE(service.setDocument(controller.session().document()).ok());
    service.start("C:\\Missing.vst3");
    const auto ready = pumpUntil([&service] { return service.pianoReady(); });
    INFO("engine phase " << static_cast<int>(service.audioEngineStatus().phase) << ": "
                         << service.audioEngineStatus().error);
    REQUIRE(ready);
    REQUIRE(compiled.size() == 1);

    solstice::editor::EditorView view;
    view.shell().setSize(1461, 972);
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);
    REQUIRE(controller.parts() != nullptr);
    REQUIRE(controller.parts()->openPresetBrowser);

    auto& browserPiano = view.browser().piano();
    auto& synthPiano = view.workspace().piano();
    double clock = 0.0;
    browserPiano.setRampClock([&clock] { return clock; });
    synthPiano.setRampClock([&clock] { return clock; });
    const auto idle = [&] { return browserPiano.feedback().empty() && synthPiano.feedback().empty(); };

    // PRESETS: the audition piano plays the gesture. Both pianos show the notes of the one engine.
    controller.parts()->openPresetBrowser();
    REQUIRE(view.shell().page() == &view.browser());
    REQUIRE(browserPiano.getWidth() > 0);
    Played browser;
    target = &browser;
    const auto browserGesture = startGesture(browserPiano, clock);
    pumpFor(150);
    const auto browserHeld = browserPiano.feedback();
    CHECK(synthPiano.feedback() == browserHeld);
    endGesture(browserPiano, browserGesture);
    pumpFor(150);
    const auto browserReleased = browserPiano.feedback();
    target = nullptr;
    router.clear();
    REQUIRE(pumpUntil(idle));

    // SYNTH: the lower workspace piano plays the same gesture on the same engine.
    controller.showPage(ui::EditorTab::Synth);
    REQUIRE(view.shell().workspace() == &view.workspace());
    REQUIRE(synthPiano.getWidth() > 0);
    Played synth;
    target = &synth;
    const auto synthGesture = startGesture(synthPiano, clock);
    pumpFor(150);
    const auto synthHeld = synthPiano.feedback();
    endGesture(synthPiano, synthGesture);
    pumpFor(150);
    const auto synthReleased = synthPiano.feedback();
    target = nullptr;
    controller.detach();

    // The live gesture shows Strike, Press, Glide, and Slide, then Lift, on each piano.
    REQUIRE(browserHeld.size() == 1);
    CHECK(browserHeld[0].note == 60);
    CHECK(browserHeld[0].strike > 0);
    CHECK(browserHeld[0].press > 0);
    CHECK(browserHeld[0].glide == doctest::Approx(0.5).epsilon(0.02));
    CHECK(browserHeld[0].slide > 64);
    CHECK_FALSE(browserHeld[0].released);
    REQUIRE(browserReleased.size() == 1);
    CHECK(browserReleased[0].released);
    CHECK(synthHeld == browserHeld);
    REQUIRE(synthReleased.size() == 1);
    CHECK(synthReleased[0].released);
    CHECK(synthReleased[0].lift == browserReleased[0].lift);

    // The two pianos send the same commands to the same compiled preset, so the native audio is the same.
    // The browser MIDI plays on the engine that the service opened. The SYNTH MIDI plays on a new compile of its preset.
    CHECK(compiled.size() == 1);
    checkSameCommands(browser, synth);
    REQUIRE(browser.midi.size() == synth.midi.size());
    REQUIRE(opened != nullptr);
    const auto browserAudio = render(*opened, browser.midi);
    const auto synthAudio = renderPlayed(compiled.back(), synth);
    CHECK(browserAudio.rms > 0.0);
    CHECK(browserAudio.hash == synthAudio.hash);
}
