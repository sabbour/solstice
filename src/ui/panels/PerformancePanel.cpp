#include "panels/PerformancePanel.h"

#include "components/Announcement.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int macroX { 3 };
constexpr int macroY { 4 };
constexpr int degreeCount { 7 };
struct ChordGesture
{
    const char* label;
    bool PerformanceSettings::* setting;
    const char* help;
};
constexpr std::array<ChordGesture, 5> chordGestures {{
    { "Press", &PerformanceSettings::chordPress, "Press harder to add the scale seventh." },
    { "Glide", &PerformanceSettings::chordGlide, "Move left or right to play the next lower or higher scale note in the melody." },
    { "Slide", &PerformanceSettings::chordSlide, "Slide up to raise the inner note by one octave." },
    { "Strike", &PerformanceSettings::chordStrike, "Strike harder to roll the chord faster." },
    { "Lift", &PerformanceSettings::chordLift, "Release faster to let the melody ring longer." }
}};
constexpr std::array<const char*, 3> moduleNames { "Smart Chords", "Arpeggiator", "Audio Effects" };
// Fader order matches the stable ChordShape IDs.
constexpr std::array<const char*, 9> shapeNames { "Off", "5th", "Triad", "Sus4", "6th", "7th", "9th", "11th", "5+12" };
constexpr int lastShape { static_cast<int>(shapeNames.size()) - 1 };
constexpr std::array<const char*, 12> noteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr std::array<const char*, 3> feelNames { "Straight", "Dotted", "Triplet" };
constexpr std::array<const char*, 9> orderNames { "As played", "Up", "Down", "Up Down", "Down Up", "Up Up Down",
                                                  "Down Down Up", "Random", "Chord Repeat" };
// Plain rates first, then the fine divisions.
constexpr int rateChoiceCount { static_cast<int>(performanceRates.size()) + performanceDivisionCount };
constexpr std::array<const char*, 4> destinations { "Rate", "Gate", "Hits", "Offset" };
constexpr std::array<int, 4> routeLimits { 16, 99, 32, 32 };
// Numerator and denominator in beats, in the order of synth::performanceDivisions.
constexpr std::array<std::array<int, 2>, performanceDivisionCount> divisions {
    { { 1, 128 }, { 1, 96 }, { 1, 64 }, { 1, 48 }, { 1, 32 }, { 1, 24 }, { 1, 16 }, { 1, 12 }, { 1, 8 },
      { 1, 6 }, { 1, 4 }, { 1, 3 }, { 1, 2 }, { 2, 3 }, { 1, 1 }, { 3, 2 }, { 2, 1 } }
};
constexpr std::array<std::array<int, degreeCount>, 2> scaleSteps { { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } } };

int headerHeight()
{
    return tokens::space::tilePaddingY * 2 + tokens::size::compactControlHeight;
}

int headerControlY()
{
    return tokens::space::tilePaddingY + tokens::type::sectionTitle.lineHeight / 2 - tokens::size::compactControlHeight / 2;
}

juce::Rectangle<int> pageArea(const tokens::canvas::Bounds& bounds)
{
    const auto& stage = tokens::canvas::seaboard::stage;
    return { bounds.x - stage.x, bounds.y - stage.y, bounds.width, bounds.height };
}

ControlModel valueModel(juce::String id, juce::String label, double value, double minimum, double maximum,
                        juce::String valueText = {})
{
    ControlModel model;
    model.id = std::move(id);
    model.label = std::move(label);
    model.value = value;
    model.minimum = minimum;
    model.maximum = maximum;
    model.defaultValue = minimum;
    model.step = 1.0;
    model.valueText = std::move(valueText);
    return model;
}

ControlModel choiceModel(juce::String id, juce::String label, int index, int count, juce::String valueText = {})
{
    // The page is dense, so every selector uses the compact box.
    auto model = valueModel(std::move(id), std::move(label), index, 0.0, juce::jmax(0, count - 1), std::move(valueText));
    model.compact = true;
    return model;
}

ControlModel switchModel(juce::String id, juce::String label, bool on)
{
    return valueModel(std::move(id), std::move(label), on ? 1.0 : 0.0, 0.0, 1.0);
}

int rateChoice(const PerformanceLayerSettings& layer)
{
    if (layer.fineSubdivision >= 0)
        return static_cast<int>(performanceRates.size()) + layer.fineSubdivision;
    for (std::size_t index = 0; index < performanceRates.size(); ++index)
        if (performanceRates[index] == layer.rate)
            return static_cast<int>(index);
    return 4;
}

juce::String rateText(int choice)
{
    const auto rates = static_cast<int>(performanceRates.size());
    return choice < rates ? juce::String(performanceRates[static_cast<std::size_t>(choice)])
                          : performanceDivisionText(choice - rates);
}

void setRateChoice(PerformanceLayerSettings& layer, int choice)
{
    const auto rates = static_cast<int>(performanceRates.size());
    if (choice < rates)
    {
        layer.rate = performanceRates[static_cast<std::size_t>(juce::jmax(0, choice))];
        layer.fineSubdivision = -1;
    }
    else
    {
        layer.fineSubdivision = juce::jmin(performanceDivisionCount - 1, choice - rates);
    }
}

juce::String degreeName(const PerformanceSettings& settings, int degree)
{
    const auto& steps = scaleSteps[static_cast<std::size_t>(juce::jlimit(0, 1, settings.scale))];
    return noteNames[static_cast<std::size_t>((settings.root + steps[static_cast<std::size_t>(degree)]) % 12)];
}

/** A module tile with a power switch at the right end of the title row. An inactive module dims its body. */
class ModuleTile final : public SectionTile
{
public:
    explicit ModuleTile(juce::String title) : SectionTile(title), name_(std::move(title))
    {
        addAndMakeVisible(power);
    }

    void setActive(bool active)
    {
        active_ = active;
        power.setModel(switchModel("perform." + name_.removeCharacters(" ").toLowerCase() + ".power", "Power", active));
        power.setDescription(name_);
        repaint();
    }

    juce::Rectangle<int> headerArea() const
    {
        return getLocalBounds().reduced(tokens::space::tilePaddingX, 0).withY(headerControlY()).withHeight(tokens::size::compactControlHeight);
    }

    juce::Rectangle<int> body() const
    {
        return getLocalBounds().withTrimmedTop(headerHeight()).reduced(tokens::space::tilePaddingX, 0).withTrimmedBottom(tokens::space::tilePaddingY);
    }

    static int powerWidth()
    {
        return tokens::size::switchWidth + tokens::space::sm + tokens::size::controlColumn / 2;
    }

    void resized() override
    {
        power.setBounds(headerArea().removeFromRight(powerWidth()));
    }

    void paint(juce::Graphics& graphics) override
    {
        SectionTile::paint(graphics);
        if (active_)
            return;
        graphics.setColour(colour(tokens::colour::inactivePanel));
        graphics.fillRect(getLocalBounds().withTrimmedTop(headerHeight()).reduced(1));
    }

    void dimIfInactive(juce::Graphics& graphics) const
    {
        if (!active_)
        {
            juce::Graphics::ScopedSaveState state(graphics);
            graphics.excludeClipRegion(power.getBounds() + getPosition());
            graphics.setColour(colour(tokens::colour::inactiveVeil));
            graphics.fillRoundedRectangle(getBounds().toFloat(), tokens::size::tileRadius);
        }
    }

    Toggle power;

private:
    juce::String name_;
    bool active_ { true };
};

/**
 * The three-layer pattern ring. Layer 1 is the outer ring. The selected layer draws large hits in primary ink, and
 * the other layers draw small hits in secondary ink. A silent layer draws only its track.
 */
class PatternRing final : public juce::Component
{
public:
    PatternRing()
    {
        setTitle("Pattern");
    }

    void set(const PerformanceSettings& settings, int selected)
    {
        const auto changed = selected != selected_ || settings.layers[static_cast<std::size_t>(selected)].hits
                                                          != layers_[static_cast<std::size_t>(selected)].hits;
        settings_ = settings;
        layers_ = settings.layers;
        selected_ = selected;
        repaint();
        if (changed)
            announceStateChange(*this);
    }

    juce::String announcement() const
    {
        return performanceLayerAnnouncement(settings_, selected_);
    }

    void setSteps(const std::array<int, performanceLayerCount>& steps)
    {
        if (steps == steps_)
            return;
        steps_ = steps;
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto centre = area.getCentre();
        const auto outer = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f - tokens::size::statusDot;
        const auto ringGap = static_cast<float>(tokens::space::lg + tokens::space::xs);

        graphics.setColour(colour(tokens::colour::display));
        graphics.fillEllipse(juce::Rectangle<float>(outer * 2.0f, outer * 2.0f).withCentre(centre).expanded(tokens::size::statusDot));

        for (int layer = performanceLayerCount - 1; layer >= 0; --layer)
        {
            const auto radius = outer - ringGap * static_cast<float>(layer);
            const auto selected = layer == selected_;
            const auto& pattern = layers_[static_cast<std::size_t>(layer)];
            const auto positions = performanceRingLength(pattern);
            const auto angleFor = [positions](int position)
            { return juce::MathConstants<float>::twoPi * static_cast<float>(position) / static_cast<float>(positions); };

            graphics.setColour(colour(selected ? tokens::colour::activeTrack : tokens::colour::hairline));
            graphics.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre),
                                 selected ? tokens::size::indicatorWidth : tokens::size::hairline);
            if (pattern.hits == 0 && steps_[static_cast<std::size_t>(layer)] < 0)
                continue;

            for (int position = 0; position < positions; ++position)
            {
                const auto point = centre.getPointOnCircumference(radius, angleFor(position));
                if (!performanceIsHit(pattern, position))
                {
                    const auto rest = tokens::size::indicatorWidth * 2.0f;
                    graphics.setColour(colour(tokens::colour::raisedControl));
                    graphics.fillEllipse(juce::Rectangle<float>(rest, rest).withCentre(point));
                    continue;
                }
                const auto diameter = selected ? tokens::size::graphNodeDiameter : tokens::size::graphNodeDiameter * 0.5f;
                graphics.setColour(colour(selected ? tokens::colour::primaryInk : tokens::colour::secondaryInk));
                graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(point));
            }

            // The engine step of this layer gets an outline, so the step does not rely on color. It moves only when
            // the engine reports a new step, so reduced motion needs no other form.
            const auto step = steps_[static_cast<std::size_t>(layer)];
            if (step >= 0)
            {
                const auto point = centre.getPointOnCircumference(radius, angleFor(step % positions));
                const auto ring = (selected ? tokens::size::graphNodeDiameter : tokens::size::graphNodeDiameter * 0.5f)
                                + tokens::size::focusRingOffset * 2.0f;
                graphics.setColour(colour(selected ? tokens::colour::primaryInk : tokens::colour::secondaryInk));
                graphics.drawEllipse(juce::Rectangle<float>(ring, ring).withCentre(point),
                                     selected ? tokens::size::indicatorWidth : tokens::size::hairline);
            }
        }

        const auto& shown = layers_[static_cast<std::size_t>(selected_)];
        auto text = juce::Rectangle<int>(juce::roundToInt(outer), tokens::type::pageTitle.lineHeight + tokens::type::caption.lineHeight * 2)
                        .withCentre(centre.roundToInt());
        drawText(graphics, juce::String(shown.hits), text.removeFromTop(tokens::type::pageTitle.lineHeight), tokens::type::pageTitle,
                 juce::Justification::centred);
        drawText(graphics, shown.hits == 0 ? "Hits, silent" : "Hits", text.removeFromTop(tokens::type::caption.lineHeight),
                 tokens::type::detail, juce::Justification::centred);
        drawText(graphics, "Layer " + juce::String(selected_ + 1), text, tokens::type::caption, juce::Justification::centred);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return makeAnnouncedHandler(*this, juce::AccessibilityRole::staticText, [this] { return announcement(); });
    }

private:
    PerformanceSettings settings_;
    std::array<PerformanceLayerSettings, performanceLayerCount> layers_ {};
    std::array<int, performanceLayerCount> steps_ { -1, -1, -1 };
    int selected_ { 0 };
};

/** Holds the three layer tabs, so the arrow keys move only among them. */
class LayerTabs final : public juce::Component
{
public:
    LayerTabs()
    {
        for (auto& tab : tabs)
            addAndMakeVisible(tab);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        const auto width = area.getWidth() / performanceLayerCount;
        for (auto& tab : tabs)
            tab.setBounds(area.removeFromLeft(width));
    }

    std::array<TabButton, performanceLayerCount> tabs;
};
} // namespace

bool operator==(const PerformanceLayerSettings& a, const PerformanceLayerSettings& b) noexcept
{
    return a.hits == b.hits && a.offset == b.offset && a.rate == b.rate && a.fineSubdivision == b.fineSubdivision
        && a.feel == b.feel && a.octaves == b.octaves && a.order == b.order && a.gate == b.gate;
}

bool operator==(const PerformancePadSettings& a, const PerformancePadSettings& b) noexcept
{
    return a.assigned == b.assigned && a.x == b.x && a.y == b.y && a.hold == b.hold && a.contact == b.contact;
}

bool operator==(const PerformanceSettings& a, const PerformanceSettings& b) noexcept
{
    return a.chords == b.chords && a.root == b.root && a.scale == b.scale && a.shapes == b.shapes && a.bass == b.bass
        && a.chordPress == b.chordPress && a.chordGlide == b.chordGlide && a.chordSlide == b.chordSlide
        && a.chordStrike == b.chordStrike && a.chordLift == b.chordLift
        && a.invert == b.invert && a.strum == b.strum && a.subdivision == b.subdivision && a.arpeggiator == b.arpeggiator
        && a.patternId == b.patternId && a.layers == b.layers && a.swing == b.swing && a.hold == b.hold && a.sync == b.sync
        && a.freeBeatMs == b.freeBeatMs && a.gridStart == b.gridStart && a.routes == b.routes
        && a.effects == b.effects && a.pads == b.pads;
}

const std::array<const char*, 19>& performanceScaleNames()
{
    static constexpr std::array<const char*, 19> names { "Major", "Minor", "Harmonic Minor", "Pentatonic Neutral",
                                                         "Pentatonic Major", "Pentatonic Minor", "Blues", "Dorian",
                                                         "Phrygian", "Lydian", "Mixolydian", "Locrian", "Whole Tone",
                                                         "Arabic (a)", "Arabic (b)", "Japanese", "Ryukyu",
                                                         "8-Tone Spanish", "Chromatic" };
    return names;
}

int performanceRingLength(const PerformanceLayerSettings& layer)
{
    if (layer.fineSubdivision >= 0 && layer.fineSubdivision < performanceDivisionCount)
        return divisions[static_cast<std::size_t>(layer.fineSubdivision)][1] % 3 == 0 ? 24 : 16;
    // A plain rate has a triplet interval only with the Triplet feel. An unknown rate plays 1/2 beat.
    const auto plain = std::find(performanceRates.begin(), performanceRates.end(), layer.rate) != performanceRates.end();
    return plain && layer.feel == 2 ? 24 : 16;
}

bool performanceIsHit(const PerformanceLayerSettings& layer, int position)
{
    if (layer.hits <= 0)
        return false;
    const auto length = performanceRingLength(layer);
    const auto index = ((position - layer.offset % length) % length + length) % length;
    return (index * layer.hits) % length < layer.hits;
}

juce::String performanceDivisionText(int index)
{
    const auto& division = divisions[static_cast<std::size_t>(juce::jlimit(0, performanceDivisionCount - 1, index))];
    if (division[1] == 1)
        return juce::String(division[0]) + (division[0] == 1 ? " beat" : " beats");
    return juce::String(division[0]) + "/" + juce::String(division[1]) + " beat";
}

const std::array<PerformancePadNames, performancePadCount>& performancePadNames()
{
    static constexpr std::array<PerformancePadNames, performancePadCount> names { { { "Filter", "Low-pass", "Cutoff", "Resonance" },
                                                                                   { "Reverb", "Variverb", "Decay", "Damping" },
                                                                                   { "Delay", "Fragments", "Brightness", "Speed" },
                                                                                   { "Chorus", "Emulsion", "Intensity", "Vintage" } } };
    return names;
}

juce::String performanceLayerAnnouncement(const PerformanceSettings& settings, int layer)
{
    const auto index = juce::jlimit(0, performanceLayerCount - 1, layer);
    const auto hits = settings.layers[static_cast<std::size_t>(index)].hits;
    return "Layer " + juce::String(index + 1) + " Hits, " + juce::String(hits) + (hits == 0 ? ", silent" : "");
}

class PerformancePanel::Parts
{
public:
    SegmentedSelector viewSwitch;
    TuningButton tuning;

    SectionTile macros { "Macros" };
    std::array<VerticalSlider, 3> faders;
    XyPad macroPad;
    std::array<bool, liveMacroCount> dragging {};
    std::array<std::uint64_t, liveMacroCount> gestureIds {};
    std::uint64_t nextGestureId { 1 };

    ComboBox root;
    ComboBox scale;
    SegmentedSelector clock;
    Stepper tempo;
    Stepper beat;
    SegmentedSelector arpStart;

    ModuleTile chords { moduleNames[0] };
    std::array<VerticalSlider, degreeCount> shapes;
    std::array<Toggle, chordGestures.size()> gestures;
    Toggle bass { Toggle::Style::Checkbox };
    Toggle invert { Toggle::Style::Checkbox };
    HorizontalSlider strum;
    ComboBox subdivision;

    ModuleTile arp { moduleNames[1] };
    ComboBox pattern;
    IconButton collapse;
    LayerTabs layerTabs;
    Toggle routesView;
    struct RouteRow
    {
        ComboBox source;
        Stepper amount;
        Toggle bypass;
        juce::Rectangle<int> readout;
        juce::String state, base, current;
    };
    std::array<RouteRow, destinations.size()> routes;
    Knob hits;
    Knob offset;
    Knob rate;
    Knob octave;
    PatternRing ring;
    ComboBox feel;
    ComboBox order;
    HorizontalSlider gate;
    HorizontalSlider swing;
    Toggle hold;

    ModuleTile effects { moduleNames[2] };
    SegmentedSelector effectsView;
    XyPad singlePad;
    std::array<ComboBox, performancePadCount> assignments;
    std::array<Toggle, performancePadCount> holds;
    std::array<IconButton, performancePadCount> arrows;
    std::array<XyPad, performancePadCount> pads;
    std::array<juce::Rectangle<int>, performancePadCount> rowBounds {};
    std::array<juce::Rectangle<int>, performancePadCount> padCaptions {};
    std::array<juce::Rectangle<int>, performancePadCount> leadBounds {};
    std::array<juce::Rectangle<int>, performancePadCount> axesBounds {};
    juce::Rectangle<int> singleCaption;

    PianoKeyboard piano;
};

PerformancePanel::PerformancePanel() : parts_(std::make_unique<Parts>())
{
    setTitle("PERFORM");
    auto& p = *parts_;

    p.viewSwitch.setOptions({ "Seaboard", "Perform" });
    p.viewSwitch.setModel(choiceModel("seaboard.view", "View", 1, 2));
    p.viewSwitch.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit && juce::roundToInt(event.value) == 0 && callback_)
            callback_(ShowSeaboard {});
        update();
    });
    addAndMakeVisible(p.viewSwitch);
    // The Tuning button follows the switch in the reading order. It is hidden until the owner sets its callback.
    addChildComponent(p.tuning);

    // MACROS: Macro 1 to 3 as faders and Macro X and Y as the pad. Each drag sends one gesture ID.
    addAndMakeVisible(p.macros);
    const auto sendMacro = [this](int macro, ControlGesture gesture, double value)
    {
        auto& parts = *parts_;
        const auto index = static_cast<std::size_t>(macro);
        std::uint64_t id = 0;
        if (gesture == ControlGesture::Preview)
        {
            if (!parts.dragging[index])
            {
                parts.dragging[index] = true;
                parts.gestureIds[index] = parts.nextGestureId++;
            }
            id = parts.gestureIds[index];
        }
        else if (parts.dragging[index])
        {
            id = parts.gestureIds[index];
            parts.dragging[index] = false;
        }
        model_.live.values[index] = value;
        if (callback_)
            callback_(MacroAction { macro, gesture, value, id });
    };
    for (int macro = 0; macro < 3; ++macro)
    {
        auto& fader = p.faders[static_cast<std::size_t>(macro)];
        fader.setEventCallback([sendMacro, macro](const ControlEvent& event) { sendMacro(macro, event.gesture, event.value / 100.0); });
        p.macros.addAndMakeVisible(fader);
    }
    p.macroPad.setEventCallback([sendMacro](const XyEvent& event)
    {
        sendMacro(macroX, event.gesture, event.x);
        sendMacro(macroY, event.gesture, event.y);
    });
    p.macros.addAndMakeVisible(p.macroPad);

    // Key, Scale, and the clock.
    {
        juce::StringArray roots;
        for (const auto* name : noteNames)
            roots.add(name);
        p.root.setOptions(roots);
    }
    p.root.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.root = juce::jlimit(0, 11, juce::roundToInt(event.value));
        send(settings);
    });
    p.scale.setEventCallback([this](const ControlEvent& event)
    {
        const auto index = juce::roundToInt(event.value);
        if (index < 0 || index >= static_cast<int>(model_.playableScales.size()) || !model_.playableScales[static_cast<std::size_t>(index)])
            return;
        auto settings = model_.settings;
        settings.scale = index;
        send(settings);
    });
    p.clock.setOptions({ "Sync", "Free" });
    p.clock.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.sync = juce::roundToInt(event.value) == 0;
        send(settings);
    });
    p.tempo.setEventCallback([this](const ControlEvent& event)
    {
        if (callback_ && model_.settings.sync && model_.clock == PerformanceClock::Standalone)
            callback_(PerformanceTempoChange { event.value });
    });
    p.beat.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.freeBeatMs = juce::jlimit(50, 2000, juce::roundToInt(event.value));
        send(settings);
    });
    p.arpStart.setOptions({ "Key press", "DAW grid" });
    p.arpStart.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.gridStart = juce::roundToInt(event.value) == 1;
        send(settings);
    });
    for (auto* control : std::initializer_list<juce::Component*> { &p.root, &p.scale, &p.clock, &p.tempo, &p.beat, &p.arpStart })
        addAndMakeVisible(*control);

    // SMART CHORDS.
    addAndMakeVisible(p.chords);
    p.chords.power.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.chords = event.value > 0.5;
        send(settings);
    });
    for (int degree = 0; degree < degreeCount; ++degree)
    {
        auto& shape = p.shapes[static_cast<std::size_t>(degree)];
        shape.setEventCallback([this, degree](const ControlEvent& event)
        {
            auto settings = model_.settings;
            settings.shapes[static_cast<std::size_t>(degree)] = juce::jlimit(0, lastShape, juce::roundToInt(event.value));
            send(settings);
        });
        p.chords.addAndMakeVisible(shape);
    }
    for (std::size_t i = 0; i < chordGestures.size(); ++i)
    {
        p.gestures[i].setEventCallback([this, field = chordGestures[i].setting](const ControlEvent& event)
        {
            auto settings = model_.settings;
            settings.*field = event.value > 0.5;
            send(settings);
        });
        p.chords.addAndMakeVisible(p.gestures[i]);
    }
    p.bass.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.bass = event.value > 0.5;
        send(settings);
    });
    p.invert.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.invert = event.value > 0.5;
        send(settings);
    });
    p.strum.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.strum = juce::jlimit(-100, 100, juce::roundToInt(event.value));
        send(settings);
    });
    {
        juce::StringArray divisions;
        for (int index = 0; index < performanceDivisionCount; ++index)
            divisions.add(performanceDivisionText(index));
        p.subdivision.setOptions(divisions);
    }
    p.subdivision.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.subdivision = juce::jlimit(0, performanceDivisionCount - 1, juce::roundToInt(event.value));
        send(settings);
    });
    for (auto* control : std::initializer_list<juce::Component*> { &p.bass, &p.invert, &p.strum, &p.subdivision })
        p.chords.addAndMakeVisible(*control);

    // ARPEGGIATOR.
    addAndMakeVisible(p.arp);
    p.arp.power.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.arpeggiator = event.value > 0.5;
        send(settings);
    });
    // Choosing the pattern again restores its layers, so a changed pattern loses its `*`.
    p.pattern.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit)
            return;
        auto settings = model_.settings;
        settings.layers = model_.patternLayers;
        send(settings);
    });
    p.collapse.setEventCallback([this](const ItemEvent&)
    {
        setArpeggiatorCollapsed(!collapsed_);
        parts_->collapse.grabKeyboardFocus();
    });
    for (int layer = 0; layer < performanceLayerCount; ++layer)
        p.layerTabs.tabs[static_cast<std::size_t>(layer)].setEventCallback([this, layer](const ItemEvent&) { selectLayer(layer); });

    p.arp.addAndMakeVisible(p.routesView);
    p.routesView.setEventCallback([this](const ControlEvent& event)
    {
        routesShown_ = event.value > 0.5;
        update();
    });
    for (std::size_t i = 0; i < p.routes.size(); ++i)
    {
        auto& row = p.routes[i];
        p.arp.addChildComponent(row.source);
        p.arp.addChildComponent(row.amount);
        p.arp.addChildComponent(row.bypass);
        const auto edit = [this, i](auto change)
        {
            return [this, i, change](const ControlEvent& event)
            {
                auto settings = model_.settings;
                change(settings.routes[static_cast<std::size_t>(selectedLayer_)][i], static_cast<int>(event.value));
                send(settings);
            };
        };
        row.source.setEventCallback(edit([](PerformanceRouteSettings& route, int source)
        {
            route.source = source;
            if (source == 0)
            {
                route.amount = 0;
                route.bypassed = false;
            }
        }));
        row.amount.setEventCallback(edit([](PerformanceRouteSettings& route, int amount) { route.amount = amount; }));
        row.bypass.setEventCallback(edit([](PerformanceRouteSettings& route, int bypass) { route.bypassed = bypass != 0; }));
    }

    const auto editLayer = [this](std::function<void(PerformanceLayerSettings&, int)> change)
    {
        return [this, change](const ControlEvent& event)
        {
            auto settings = model_.settings;
            change(settings.layers[static_cast<std::size_t>(selectedLayer_)], juce::roundToInt(event.value));
            send(settings);
        };
    };
    p.hits.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { layer.hits = juce::jlimit(0, 32, value); }));
    p.offset.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { layer.offset = juce::jlimit(0, 32, value); }));
    p.rate.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { setRateChoice(layer, value); }));
    p.octave.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { layer.octaves = juce::jlimit(1, 4, value); }));
    p.feel.setOptions({ feelNames[0], feelNames[1], feelNames[2] });
    p.feel.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { layer.feel = juce::jlimit(0, 2, value); }));
    {
        juce::StringArray orders;
        for (const auto* name : orderNames)
            orders.add(name);
        p.order.setOptions(orders);
    }
    p.order.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value)
    {
        layer.order = juce::jlimit(0, static_cast<int>(orderNames.size()) - 1, value);
    }));
    p.gate.setEventCallback(editLayer([](PerformanceLayerSettings& layer, int value) { layer.gate = juce::jlimit(1, 100, value); }));
    p.swing.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.swing = juce::jlimit(0, 100, juce::roundToInt(event.value));
        send(settings);
    });
    p.hold.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.hold = event.value > 0.5;
        send(settings);
    });
    for (auto* control : std::initializer_list<juce::Component*> { &p.pattern, &p.collapse, &p.layerTabs, &p.hits, &p.offset, &p.rate,
                                                                   &p.octave, &p.ring, &p.feel, &p.order, &p.gate, &p.swing, &p.hold })
        p.arp.addAndMakeVisible(*control);

    // AUDIO EFFECTS.
    addAndMakeVisible(p.effects);
    p.effects.power.setEventCallback([this](const ControlEvent& event)
    {
        auto settings = model_.settings;
        settings.effects = event.value > 0.5;
        send(settings);
    });
    p.effectsView.setOptions({ "Single", "Multi" });
    p.effectsView.setEventCallback([this](const ControlEvent& event) { setEffectsSingle(juce::roundToInt(event.value) == 0); });
    p.effects.addAndMakeVisible(p.effectsView);

    // A drag applies the effect. Release bypasses it unless Hold is on.
    const auto padEvent = [this](int row, const XyEvent& event)
    {
        auto settings = model_.settings;
        auto& pad = settings.pads[static_cast<std::size_t>(row)];
        pad.x = static_cast<float>(juce::jlimit(0.0, 1.0, event.x));
        pad.y = static_cast<float>(juce::jlimit(0.0, 1.0, event.y));
        pad.contact = event.gesture == ControlGesture::Preview;
        send(settings);
    };
    p.singlePad.setEventCallback([this, padEvent](const XyEvent& event) { padEvent(selectedEffect_, event); });
    p.effects.addAndMakeVisible(p.singlePad);
    for (int row = 0; row < performancePadCount; ++row)
    {
        const auto index = static_cast<std::size_t>(row);
        p.assignments[index].setEventCallback([this, row](const ControlEvent& event)
        {
            auto settings = model_.settings;
            auto& pad = settings.pads[static_cast<std::size_t>(row)];
            pad.assigned = juce::roundToInt(event.value) == 1;
            pad.contact = false;
            send(settings);
        });
        p.holds[index].setEventCallback([this, row](const ControlEvent& event)
        {
            auto settings = model_.settings;
            settings.pads[static_cast<std::size_t>(row)].hold = event.value > 0.5;
            send(settings);
        });
        p.arrows[index].setEventCallback([this, row](const ItemEvent&) { selectEffect(row); });
        p.pads[index].setEventCallback([padEvent, row](const XyEvent& event) { padEvent(row, event); });
        for (auto* control : std::initializer_list<juce::Component*> { &p.assignments[index], &p.holds[index], &p.arrows[index], &p.pads[index] })
            p.effects.addAndMakeVisible(*control);
    }

    addAndMakeVisible(p.piano);
    update();
}

PerformancePanel::~PerformancePanel() = default;

void PerformancePanel::setModel(PerformancePanelModel model)
{
    // The +50 cent row and the tuning label line make the piano taller, so the modules above it move up.
    const auto relayout = model.quarterTones != model_.quarterTones
                       || PianoKeyboard::hasKeyCents(model.keyCents) != PianoKeyboard::hasKeyCents(model_.keyCents);
    model_ = std::move(model);
    update();
    if (relayout)
    {
        resized();
        repaint();
    }
}

void PerformancePanel::setActionCallback(PerformancePanelCallback callback)
{
    callback_ = std::move(callback);
}

void PerformancePanel::setPianoCallback(PianoGestureCallback callback)
{
    parts_->piano.setGestureCallback(std::move(callback));
}

void PerformancePanel::setLiveMacros(const LiveMacros& live)
{
    auto shown = live;
    for (std::size_t index = 0; index < shown.values.size(); ++index)
        if (parts_->dragging[index])
            shown.values[index] = model_.live.values[index];
    if (shown == model_.live)
        return;
    model_.live = shown;
    update();
}

void PerformancePanel::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    parts_->piano.setFeedback(std::move(feedback));
}

bool operator==(const PerformancePlayback& a, const PerformancePlayback& b) noexcept
{
    return a.steps == b.steps && a.generated == b.generated && a.held == b.held
        && a.effective == b.effective && a.availableSources == b.availableSources;
}

void PerformancePanel::updatePlayback()
{
    auto shown = model_.settings;
    for (std::size_t i = 0; i < shown.layers.size(); ++i)
        if (playback_.steps[i] >= 0)
            shown.layers[i] = playback_.effective[i];
    parts_->ring.set(shown, selectedLayer_);
    parts_->ring.setSteps(playback_.steps);

    const auto index = static_cast<std::size_t>(selectedLayer_);
    const auto values = [](const PerformanceLayerSettings& layer)
    {
        return std::array<juce::String, 4> { rateText(rateChoice(layer)), juce::String(layer.gate) + "%",
                                             juce::String(layer.hits), juce::String(layer.offset) };
    };
    const auto base = values(model_.settings.layers[index]);
    const auto current = values(shown.layers[index]);
    for (std::size_t i = 0; i < parts_->routes.size(); ++i)
    {
        auto& row = parts_->routes[i];
        const auto& route = shown.routes[index][i];
        row.state = route.source == 0 ? "No route" : route.bypassed ? "Bypassed"
                  : (playback_.availableSources & (1U << route.source)) == 0 ? "Unavailable"
                  : route.amount == 0 ? "Zero amount" : "Active";
        row.base = "Base " + base[i];
        row.current = "Now " + current[i];
        auto source = row.source.model();
        source.note = row.state + ". " + row.base + ". " + row.current;
        if (source.note != row.source.model().note)
            row.source.setModel(std::move(source));
    }
    repaint();
}

void PerformancePanel::setPlayback(const PerformancePlayback& playback)
{
    if (playback == playback_)
        return;
    playback_ = playback;
    updatePlayback();
    auto piano = parts_->piano.model();
    piano.highlightedNotes.clear();
    for (int note = 0; note < 128; ++note)
        if (playback_.generated.test(static_cast<std::size_t>(note)))
            piano.highlightedNotes.push_back(note);
    parts_->piano.setModel(std::move(piano));
}

void PerformancePanel::selectLayer(int layer)
{
    selectedLayer_ = juce::jlimit(0, performanceLayerCount - 1, layer);
    update();
}

void PerformancePanel::setArpeggiatorCollapsed(bool collapsed)
{
    collapsed_ = collapsed;
    update();
    resized();
    repaint();
}

void PerformancePanel::setEffectsSingle(bool single)
{
    single_ = single;
    update();
    resized();
    repaint();
}

void PerformancePanel::selectEffect(int row)
{
    selectedEffect_ = juce::jlimit(0, performancePadCount - 1, row);
    update();
    repaint();
}

SegmentedSelector& PerformancePanel::viewSwitch() noexcept { return parts_->viewSwitch; }
TuningButton& PerformancePanel::tuningButton() noexcept { return parts_->tuning; }

PianoKeyboard& PerformancePanel::piano() noexcept { return parts_->piano; }
TabButton& PerformancePanel::layerTab(int layer) noexcept { return parts_->layerTabs.tabs[static_cast<std::size_t>(juce::jlimit(0, 2, layer))]; }
Toggle& PerformancePanel::routesView() noexcept { return parts_->routesView; }
Knob& PerformancePanel::hits() noexcept { return parts_->hits; }
ComboBox& PerformancePanel::pattern() noexcept { return parts_->pattern; }
Toggle& PerformancePanel::patternHold() noexcept { return parts_->hold; }
IconButton& PerformancePanel::collapseButton() noexcept { return parts_->collapse; }
SegmentedSelector& PerformancePanel::effectsView() noexcept { return parts_->effectsView; }
SegmentedSelector& PerformancePanel::arpStart() noexcept { return parts_->arpStart; }
Stepper& PerformancePanel::tempo() noexcept { return parts_->tempo; }
Stepper& PerformancePanel::freeBeat() noexcept { return parts_->beat; }
XyPad& PerformancePanel::effectPad(int row) noexcept { return parts_->pads[static_cast<std::size_t>(juce::jlimit(0, 3, row))]; }
XyPad& PerformancePanel::singlePad() noexcept { return parts_->singlePad; }
XyPad& PerformancePanel::macroPad() noexcept { return parts_->macroPad; }
IconButton& PerformancePanel::effectArrow(int row) noexcept { return parts_->arrows[static_cast<std::size_t>(juce::jlimit(0, 3, row))]; }
Toggle& PerformancePanel::effectHold(int row) noexcept { return parts_->holds[static_cast<std::size_t>(juce::jlimit(0, 3, row))]; }
VerticalSlider& PerformancePanel::shape(int degree) noexcept { return parts_->shapes[static_cast<std::size_t>(juce::jlimit(0, 6, degree))]; }
juce::Component& PerformancePanel::ring() noexcept { return parts_->ring; }
std::vector<int> PerformancePanel::pianoHighlights() const { return parts_->piano.model().highlightedNotes; }

Toggle& PerformancePanel::power(int module) noexcept
{
    auto& p = *parts_;
    return module == 0 ? p.chords.power : module == 1 ? p.arp.power : p.effects.power;
}

void PerformancePanel::send(PerformanceSettings settings)
{
    if (settings == model_.settings)
        return;
    model_.settings = settings;
    update();
    if (callback_)
        callback_(PerformanceSettingsChange { std::move(settings) });
}

void PerformancePanel::update()
{
    auto& p = *parts_;
    const auto& s = model_.settings;

    for (int macro = 0; macro < 3; ++macro)
    {
        auto fader = valueModel(liveMacroId(macro), liveMacroLabel(macro, model_.macroDescriptions), model_.live.values[static_cast<std::size_t>(macro)] * 100.0,
                                0.0, 100.0);
        fader.step = 0.0;
        fader.unit = "%";
        fader.enabled = model_.live.available;
        p.faders[static_cast<std::size_t>(macro)].setModel(fader);
    }
    XyPadModel macroPad;
    macroPad.id = "perform.macro.xy";
    macroPad.xLabel = liveMacroLabel(macroX, model_.macroDescriptions);
    macroPad.yLabel = liveMacroLabel(macroY, model_.macroDescriptions);
    macroPad.label = macroPad.xLabel + " and " + macroPad.yLabel;
    macroPad.x = model_.live.values[static_cast<std::size_t>(macroX)];
    macroPad.y = model_.live.values[static_cast<std::size_t>(macroY)];
    macroPad.enabled = model_.live.available;
    macroPad.fill = true;
    p.macroPad.setModel(macroPad);

    p.root.setModel(choiceModel("perform.root", "Key", s.root, 12));
    {
        std::vector<SelectorChoice> scales;
        const auto& names = performanceScaleNames();
        for (std::size_t index = 0; index < names.size(); ++index)
            scales.push_back({ names[index], static_cast<double>(index), model_.playableScales[index] });
        p.scale.setChoices(std::move(scales));
        auto scale = choiceModel("perform.scale", "Scale", s.scale, static_cast<int>(names.size()));
        scale.note = "Major and Minor play now. The other scales have no native interval table yet.";
        p.scale.setModel(scale);
    }
    p.clock.setModel(choiceModel("perform.clock", "Clock", s.sync ? 0 : 1, 2));
    auto tempo = valueModel("perform.tempo", "BPM", model_.tempoBpm, 30.0, 240.0);
    tempo.compact = true;
    tempo.defaultValue = 120.0;
    tempo.step = 0.0; // Step by one without snapping a tapped tempo to an integer.
    tempo.readOnly = !s.sync || model_.clock != PerformanceClock::Standalone;
    if (!s.sync)
    {
        tempo.maximum = 1200.0;
        tempo.value = 60000.0 / juce::jlimit(50, 2000, s.freeBeatMs);
        tempo.valueText = juce::String(tempo.value, 2);
        tempo.note = "Set Free beat in milliseconds to change this tempo.";
    }
    else if (model_.clock == PerformanceClock::Daw)
    {
        tempo.valueText = "DAW";
        tempo.note = "Sync follows the DAW tempo.";
    }
    else if (model_.clock == PerformanceClock::Unavailable)
    {
        tempo.valueText = "Unavailable";
        tempo.note = "Select the Solstice engine to set the tempo.";
    }
    else
        tempo.valueText = juce::String(static_cast<int>(tempo.value));
    p.tempo.setModel(tempo);
    auto beat = valueModel("perform.beat", "Free beat", s.freeBeatMs, 50.0, 2000.0);
    beat.unit = "ms";
    beat.compact = true;
    beat.defaultValue = 500.0;
    beat.enabled = !s.sync;
    p.beat.setModel(beat);
    p.beat.setVisible(!s.sync);
    auto arpStart = choiceModel("perform.arpStart", "Arp start", s.gridStart ? 1 : 0, 2);
    arpStart.enabled = s.sync;
    if (!s.sync)
        arpStart.note = "Free starts the pattern on the key. Select Sync to start on the DAW grid.";
    p.arpStart.setModel(arpStart);
    p.arpStart.setVisible(s.sync);

    p.chords.setActive(s.chords);
    for (int degree = 0; degree < degreeCount; ++degree)
    {
        const auto shape = s.shapes[static_cast<std::size_t>(degree)];
        p.shapes[static_cast<std::size_t>(degree)].setModel(
            valueModel("perform.shape." + juce::String(degree + 1), degreeName(s, degree), shape, 0.0, lastShape,
                       shapeNames[static_cast<std::size_t>(juce::jlimit(0, lastShape, shape))]));
    }
    for (std::size_t i = 0; i < chordGestures.size(); ++i)
    {
        const auto& gesture = chordGestures[i];
        auto control = switchModel("perform.chord." + juce::String(gesture.label).toLowerCase(), gesture.label, s.*gesture.setting);
        control.help = HelpModel { control.id, control.label, gesture.help };
        p.gestures[i].setModel(std::move(control));
    }
    p.bass.setModel(switchModel("perform.bass", "Add Bass", s.bass));
    p.invert.setModel(switchModel("perform.invert", "Auto Invert", s.invert));
    auto strum = valueModel("perform.strum", "Strum", s.strum, -100.0, 100.0);
    strum.unit = "%";
    strum.defaultValue = 0.0;
    p.strum.setModel(strum);
    p.subdivision.setModel(choiceModel("perform.subdivision", "Subdivision", s.subdivision, performanceDivisionCount));

    p.arp.setActive(s.arpeggiator);
    const auto changed = s.layers != model_.patternLayers;
    p.pattern.setOptions({ model_.patternName });
    p.pattern.setModel(choiceModel("perform.pattern", "Pattern", 0, 1, model_.patternName + (changed ? "*" : "")));
    IconButtonModel collapse;
    collapse.id = "perform.collapse";
    collapse.label = collapsed_ ? "Expand Arpeggiator" : "Collapse Arpeggiator";
    collapse.icon = collapsed_ ? Icon::Expand : Icon::Collapse;
    p.collapse.setModel(collapse);
    for (int layer = 0; layer < performanceLayerCount; ++layer)
        p.layerTabs.tabs[static_cast<std::size_t>(layer)].setModel(
            { "perform.layer." + juce::String(layer + 1), "Layer " + juce::String(layer + 1), std::nullopt, layer == selectedLayer_ });

    const auto& layer = s.layers[static_cast<std::size_t>(selectedLayer_)];
    // Each dial shows its value in the cap, so a value does not need a hover.
    const auto dial = [](juce::String id, juce::String label, double value, double minimum, double maximum, juce::String text)
    {
        auto model = valueModel(std::move(id), std::move(label), value, minimum, maximum, text);
        model.capText = text;
        return model;
    };
    p.hits.setModel(dial("perform.hits", "Hits", layer.hits, 0.0, 32.0, juce::String(layer.hits)));
    p.offset.setModel(dial("perform.offset", "Offset", layer.offset, 0.0, 32.0, juce::String(layer.offset)));
    const auto rate = rateChoice(layer);
    p.rate.setModel(dial("perform.rate", "Rate", rate, 0.0, rateChoiceCount - 1, rateText(rate)));
    p.octave.setModel(dial("perform.octave", "Octave", layer.octaves, 1.0, 4.0, juce::String(layer.octaves)));
    p.feel.setModel(choiceModel("perform.feel", "Feel", layer.feel, 3));
    p.order.setModel(choiceModel("perform.order", "Order", layer.order, static_cast<int>(orderNames.size())));
    auto gate = valueModel("perform.gate", "Gate", layer.gate, 1.0, 100.0);
    gate.unit = "%";
    gate.defaultValue = 50.0;
    p.gate.setModel(gate);
    auto swing = valueModel("perform.swing", "Swing", s.swing, 0.0, 100.0);
    swing.unit = "%";
    p.swing.setModel(swing);
    p.hold.setModel(switchModel("perform.hold", "Pattern Hold", s.hold));
    p.routesView.setModel(switchModel("perform.routes", "Routes", routesShown_));
    p.routesView.setVisible(!collapsed_);
    p.pattern.setVisible(!collapsed_);
    p.layerTabs.setVisible(!collapsed_);
    for (auto* control : std::initializer_list<juce::Component*> { &p.hits, &p.offset, &p.rate, &p.octave,
                                                                   &p.ring, &p.feel, &p.order, &p.gate, &p.swing, &p.hold })
        control->setVisible(!collapsed_ && !routesShown_);
    for (std::size_t i = 0; i < p.routes.size(); ++i)
    {
        auto& row = p.routes[i];
        const auto& route = s.routes[static_cast<std::size_t>(selectedLayer_)][i];
        const auto assigned = route.source != 0;
        const auto name = juce::String(destinations[i]);
        const auto id = "perform.route." + name.toLowerCase();
        row.source.setOptions({ assigned ? "Remove" : "None", "MATH 1", "MATH 2", "MATH 3", "MATH 4",
                                "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "Multi-mod 1", "Multi-mod 2",
                                "Press 1", "Press 2", "Press 3", "Press 4" });
        row.source.setModel(choiceModel(id + ".source", name + " source", route.source, 16));
        auto amount = valueModel(id + ".amount", name + " amount", route.amount, -routeLimits[i], routeLimits[i],
                                 (route.amount > 0 ? "+" : "") + juce::String(route.amount));
        amount.enabled = assigned;
        amount.compact = true;
        amount.defaultValue = 0;
        row.amount.setModel(amount);
        auto bypass = switchModel(id + ".bypass", "Bypass", route.bypassed);
        bypass.enabled = assigned;
        bypass.note = name;
        row.bypass.setModel(bypass);
        for (auto* control : std::initializer_list<juce::Component*> { &row.source, &row.amount, &row.bypass })
            control->setVisible(!collapsed_ && routesShown_);
    }
    updatePlayback();

    p.effects.setActive(s.effects);
    p.effectsView.setModel(choiceModel("perform.effects.view", "View", single_ ? 0 : 1, 2));
    const auto& names = performancePadNames();
    for (int row = 0; row < performancePadCount; ++row)
    {
        const auto index = static_cast<std::size_t>(row);
        const auto& name = names[index];
        const auto& pad = s.pads[index];
        p.assignments[index].setOptions({ "Off", name.preset });
        p.assignments[index].setModel(choiceModel("perform.effect." + juce::String(row + 1), name.family, pad.assigned ? 1 : 0, 2));
        p.holds[index].setModel(switchModel("perform.effect." + juce::String(row + 1) + ".hold", juce::String(name.family) + " Hold", pad.hold));
        IconButtonModel arrow;
        arrow.id = "perform.effect." + juce::String(row + 1) + ".select";
        arrow.label = "Show " + juce::String(name.family) + " on the large pad";
        arrow.icon = Icon::ChevronLeft;
        arrow.selected = row == selectedEffect_;
        p.arrows[index].setModel(arrow);
        p.arrows[index].setVisible(single_);

        XyPadModel small;
        small.id = "perform.effect." + juce::String(row + 1) + ".pad";
        small.label = juce::String(name.family) + " pad";
        small.xLabel = name.x;
        small.yLabel = name.y;
        small.x = pad.x;
        small.y = pad.y;
        small.enabled = pad.assigned;
        small.compact = true;
        small.fill = true;
        p.pads[index].setModel(small);
        p.pads[index].setVisible(!single_);
    }
    const auto& active = s.pads[static_cast<std::size_t>(selectedEffect_)];
    const auto& activeName = names[static_cast<std::size_t>(selectedEffect_)];
    XyPadModel large;
    large.id = "perform.effect.single.pad";
    large.label = juce::String(activeName.family) + " pad";
    large.xLabel = activeName.x;
    large.yLabel = activeName.y;
    large.x = active.x;
    large.y = active.y;
    large.enabled = active.assigned;
    large.fill = true;
    p.singlePad.setModel(large);
    p.singlePad.setVisible(single_);

    PianoKeyboardModel piano;
    piano.id = "perform.piano";
    piano.label = "Piano";
    piano.enabled = model_.pianoEnabled;
    piano.statusCaption = model_.pianoStatus;
    piano.quarterTones = model_.quarterTones;
    piano.keyCents = model_.keyCents;
    // The piano marks the notes that the engine generates, so a strum or a step lights its note when it sounds.
    for (int note = 0; note < 128; ++note)
        if (playback_.generated.test(static_cast<std::size_t>(note)))
            piano.highlightedNotes.push_back(note);
    p.piano.setModel(piano);
}

void PerformancePanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));
}

void PerformancePanel::paintOverChildren(juce::Graphics& graphics)
{
    auto& p = *parts_;
    // The collapsed Arpeggiator keeps its pattern name in the title row, and a status dot while the engine plays it.
    if (collapsed_)
    {
        auto area = p.arp.headerArea().translated(p.arp.getX(), p.arp.getY());
        area.removeFromLeft(static_cast<int>(std::ceil(textWidth("ARPEGGIATOR", tokens::type::sectionTitle))) + tokens::space::xl);
        area.removeFromRight(ModuleTile::powerWidth() + tokens::space::sm + tokens::editor::headerButton + tokens::space::xl);
        const auto name = p.pattern.shownText();
        drawText(graphics, name, area.removeFromLeft(static_cast<int>(std::ceil(textWidth(name, tokens::type::controlValue)))),
                 tokens::type::controlValue);
        const auto playing = std::any_of(playback_.steps.begin(), playback_.steps.end(), [](int step) { return step >= 0; });
        if (playing)
        {
            area.removeFromLeft(tokens::space::xl);
            drawStatusDot(graphics, area.removeFromLeft(tokens::space::md).toFloat().getCentre(), StatusTone::Success);
            area.removeFromLeft(tokens::space::xs);
            drawText(graphics, "Playing", area, tokens::type::status);
        }
    }
    else if (routesShown_)
    {
        for (const auto& row : p.routes)
        {
            auto area = row.readout + p.arp.getPosition();
            drawText(graphics, row.state, area.removeFromTop(tokens::type::controlLabel.lineHeight), tokens::type::controlLabel);
            drawText(graphics, row.base, area.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);
            drawText(graphics, row.current, area, tokens::type::controlValue);
        }
    }

    // A held key marks its scale degree under the fader label. The mark follows the key, not the generated tones.
    if (model_.settings.chords)
    {
        const auto& steps = scaleSteps[static_cast<std::size_t>(juce::jlimit(0, 1, model_.settings.scale))];
        for (int degree = 0; degree < degreeCount; ++degree)
        {
            const auto pitch = (model_.settings.root + steps[static_cast<std::size_t>(degree)]) % 12;
            const auto held = std::any_of(playback_.held.begin(), playback_.held.end(), [pitch](int note) { return note % 12 == pitch; });
            if (!held)
                continue;
            const auto fader = p.shapes[static_cast<std::size_t>(degree)].getBounds().translated(p.chords.getX(), p.chords.getY());
            const auto mark = juce::Rectangle<float>(static_cast<float>(fader.getCentreX()) - tokens::space::md,
                                                     static_cast<float>(fader.getBottom() + tokens::space::xs),
                                                     tokens::space::md * 2.0f, tokens::size::indicatorWidth);
            graphics.setColour(colour(tokens::colour::primaryInk));
            graphics.fillRoundedRectangle(mark, tokens::size::indicatorWidth * 0.5f);
        }
    }

    // Each row and its pad share a number and the family name. The axes of the row read in the free row space.
    {
        const auto offset = p.effects.getPosition();
        const auto& names = performancePadNames();
        const auto active = model_.settings.effects;
        for (std::size_t row = 0; row < names.size(); ++row)
        {
            const auto assigned = model_.settings.pads[row].assigned;
            const auto ink = colour(active && assigned ? tokens::colour::secondaryInk : tokens::colour::caption);
            const auto number = juce::String(static_cast<int>(row) + 1);
            if (!single_)
            {
                drawText(graphics, number + "  " + names[row].family, p.padCaptions[row] + offset, tokens::type::controlLabel, ink);
                drawText(graphics, number, p.leadBounds[row] + offset, tokens::type::itemTitle, ink, juce::Justification::centred);
            }
            drawText(graphics, juce::String("X ") + names[row].x + ", Y " + names[row].y, p.axesBounds[row] + offset,
                     tokens::type::detail, ink);
        }
        if (single_)
        {
            const auto& name = names[static_cast<std::size_t>(selectedEffect_)];
            drawText(graphics, juce::String(selectedEffect_ + 1) + "  " + name.family + ", " + name.preset,
                     p.singleCaption + offset, tokens::type::controlLabel,
                     colour(active ? tokens::colour::primaryInk : tokens::colour::caption));
        }
    }

    // In Single, a line joins the selected row to the large pad.
    if (single_)
    {
        const auto row = p.rowBounds[static_cast<std::size_t>(selectedEffect_)].translated(p.effects.getX(), p.effects.getY());
        const auto pad = p.singlePad.padBounds().translated(static_cast<float>(p.effects.getX() + p.singlePad.getX()),
                                                             static_cast<float>(p.effects.getY() + p.singlePad.getY()));
        const auto y = static_cast<float>(row.getCentreY());
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.drawLine(pad.getRight() + tokens::space::sm, y, static_cast<float>(row.getX() - tokens::space::xs), y, tokens::size::hairline);
    }

    // Include the labels and marks that the page draws over the module controls.
    for (const auto* module : { &p.chords, &p.arp, &p.effects })
        module->dimIfInactive(graphics);
}

void PerformancePanel::resized()
{
    auto& p = *parts_;
    const auto gap = tokens::space::gutter;
    auto area = getLocalBounds().reduced(gap);

    p.piano.setBounds(area.removeFromBottom(p.piano.preferredHeight()));
    area.removeFromBottom(gap);

    // The switch sits where the SEABOARD page shows it.
    const auto switchArea = pageArea(tokens::canvas::seaboard::viewSwitch);
    p.viewSwitch.setBounds(switchArea.withHeight(p.viewSwitch.preferredHeight()));
    const auto tuningArea = pageArea(tokens::canvas::seaboard::tuningButton);
    p.tuning.setBounds(tuningArea.withSize(p.tuning.preferredWidth(), p.tuning.preferredHeight()));
    auto strip = area.removeFromTop(p.root.preferredHeight());
    area.removeFromTop(gap);

    auto macroColumn = area.removeFromLeft(tokens::size::controlColumn * 3);
    area.removeFromLeft(gap);
    p.macros.setBounds(macroColumn);
    {
        auto body = p.macros.contentBounds().withTrimmedTop(tokens::type::sectionTitle.lineHeight + tokens::space::lg);
        auto faders = body.removeFromTop(p.faders[0].preferredHeight());
        body.removeFromTop(tokens::space::xxl);
        const auto faderWidth = faders.getWidth() / static_cast<int>(p.faders.size());
        for (auto& fader : p.faders)
            fader.setBounds(faders.removeFromLeft(faderWidth));
        p.macroPad.setBounds(body.withHeight(body.getWidth()));
    }

    // Key and Scale sit over Smart Chords. The clock sits over the Arpeggiator.
    strip.removeFromLeft(macroColumn.getWidth() + gap);
    const auto columnWidth = (area.getWidth() - gap) / 2;
    auto chordStrip = strip.removeFromLeft(columnWidth).reduced(tokens::space::tilePaddingX, 0);
    strip.removeFromLeft(gap);
    strip = strip.reduced(tokens::space::tilePaddingX, 0);
    p.root.setBounds(chordStrip.removeFromLeft(tokens::size::controlColumn));
    chordStrip.removeFromLeft(tokens::space::md);
    p.scale.setBounds(chordStrip.removeFromLeft(tokens::size::controlColumn * 2));
    p.clock.setBounds(strip.removeFromLeft(tokens::size::controlColumn * 3 / 2));
    strip.removeFromLeft(tokens::space::md);
    p.tempo.setBounds(strip.removeFromLeft(tokens::size::controlColumn * 3 / 2));
    strip.removeFromLeft(tokens::space::md);
    p.arpStart.setBounds(strip.removeFromLeft(tokens::size::controlColumn * 2));
    p.beat.setBounds(p.arpStart.getBounds());

    auto moduleHeight = headerHeight() + p.layerTabs.tabs[0].preferredHeight() + tokens::space::lg + tokens::size::xyPad * 3 / 2
                            + tokens::space::xl + tokens::space::md + p.feel.preferredHeight() + tokens::space::lg
                            + p.gate.preferredHeight() + tokens::space::tilePaddingY;
    if (model_.quarterTones || PianoKeyboard::hasKeyCents(model_.keyCents))
    {
        // The +50 cent row or the tuning label line makes the piano taller. The effect pads take their side from the height, so the modules
        // above give back only the height that each pad needs for its full X and Y readout.
        const auto effectsBody = area.getHeight() - moduleHeight - gap - headerHeight() - tokens::space::tilePaddingY;
        const auto needed = 2 * p.pads[0].minimumFillHeight() + gap;
        moduleHeight -= juce::jmax(0, needed - effectsBody);
    }
    auto modules = area.removeFromTop(moduleHeight);
    area.removeFromTop(gap);
    p.effects.setBounds(area);
    p.chords.setBounds(modules.removeFromLeft(columnWidth));
    modules.removeFromLeft(gap);
    p.arp.setBounds(collapsed_ ? modules.withHeight(headerHeight()) : modules);

    // SMART CHORDS.
    {
        auto body = p.chords.body();
        auto footer = body.removeFromBottom(p.strum.preferredHeight());
        body.removeFromBottom(tokens::space::lg);
        auto options = body.removeFromBottom(tokens::size::compactControlHeight);
        body.removeFromBottom(tokens::space::lg);
        p.subdivision.setBounds(footer.removeFromRight(tokens::size::controlColumn * 3 / 2));
        footer.removeFromRight(tokens::space::xl);
        p.strum.setBounds(footer);
        p.bass.setBounds(options.removeFromLeft(tokens::size::controlColumn * 3 / 2));
        p.invert.setBounds(options.removeFromLeft(tokens::size::controlColumn * 3 / 2));
        auto gestures = body.removeFromBottom(tokens::size::controlHeight);
        const auto gestureWidth = gestures.getWidth() / static_cast<int>(p.gestures.size());
        for (auto& gesture : p.gestures)
            gesture.setBounds(gestures.removeFromLeft(gestureWidth));
        auto faders = body.withSizeKeepingCentre(body.getWidth(), p.shapes[0].preferredHeight());
        const auto faderWidth = faders.getWidth() / degreeCount;
        for (auto& shape : p.shapes)
            shape.setBounds(faders.removeFromLeft(faderWidth));
    }

    // ARPEGGIATOR.
    {
        auto header = p.arp.headerArea();
        header.removeFromRight(ModuleTile::powerWidth() + tokens::space::sm);
        p.collapse.setBounds(header.removeFromRight(tokens::editor::headerButton)
                                 .withSizeKeepingCentre(tokens::editor::headerButton, tokens::editor::headerButton));
        header.removeFromRight(tokens::space::sm);
        p.routesView.setBounds(header.removeFromRight(ModuleTile::powerWidth()));
        auto title = p.arp.headerArea();
        title.removeFromLeft(static_cast<int>(std::ceil(textWidth("ARPEGGIATOR", tokens::type::sectionTitle))) + tokens::space::xl);
        const auto patternTop = title.getY() - tokens::type::controlLabel.lineHeight - tokens::space::xs;
        p.pattern.setBounds(title.getX(), patternTop, header.getRight() - title.getX() - tokens::space::md, p.pattern.preferredHeight());

        auto body = p.arp.body();
        p.layerTabs.setBounds(body.removeFromTop(p.layerTabs.tabs[0].preferredHeight()));
        body.removeFromTop(tokens::space::lg);
        auto rows = body;
        const auto rowHeight = rows.getHeight() / static_cast<int>(p.routes.size());
        for (auto& row : p.routes)
        {
            auto cells = rows.removeFromTop(rowHeight);
            cells = cells.withSizeKeepingCentre(cells.getWidth(), row.amount.preferredHeight());
            row.source.setBounds(cells.removeFromLeft(tokens::size::controlColumn + tokens::space::xxl));
            cells.removeFromLeft(tokens::space::md);
            row.amount.setBounds(cells.removeFromLeft(tokens::size::controlColumn + tokens::space::xl));
            cells.removeFromLeft(tokens::space::md);
            const auto bypass = cells.removeFromLeft(tokens::size::controlColumn);
            row.bypass.setBounds(bypass.withTrimmedTop(bypass.getHeight() - row.bypass.preferredHeight()));
            cells.removeFromLeft(tokens::space::md);
            row.readout = cells.withSizeKeepingCentre(cells.getWidth(), tokens::type::controlLabel.lineHeight
                + tokens::type::detail.lineHeight + tokens::type::controlValue.lineHeight);
        }
        auto footer = body.removeFromBottom(p.gate.preferredHeight());
        body.removeFromBottom(tokens::space::lg);
        const auto footerColumn = (footer.getWidth() - tokens::space::xl * 2) / 3;
        p.gate.setBounds(footer.removeFromLeft(footerColumn));
        footer.removeFromLeft(tokens::space::xl);
        p.swing.setBounds(footer.removeFromLeft(footerColumn));
        footer.removeFromLeft(tokens::space::xl);
        p.hold.setBounds(footer.withTrimmedTop(footer.getHeight() - p.hold.preferredHeight()));

        auto selectors = body.removeFromBottom(p.feel.preferredHeight());
        body.removeFromBottom(tokens::space::md);
        auto left = body.removeFromLeft(tokens::size::controlColumn);
        auto right = body.removeFromRight(tokens::size::controlColumn);
        const auto knobHeight = p.hits.preferredHeight();
        const auto knobsTop = left.getCentreY() - knobHeight - tokens::space::md;
        p.hits.setBounds(left.withY(knobsTop).withHeight(knobHeight));
        p.offset.setBounds(left.withY(knobsTop + knobHeight + tokens::space::xl).withHeight(knobHeight));
        p.rate.setBounds(right.withY(knobsTop).withHeight(knobHeight));
        p.octave.setBounds(right.withY(knobsTop + knobHeight + tokens::space::xl).withHeight(knobHeight));
        const auto side = juce::jmin(body.getWidth(), body.getHeight());
        p.ring.setBounds(body.withSizeKeepingCentre(side, side));
        const auto selectorWidth = (body.getWidth() - tokens::space::md) / 2;
        selectors = selectors.withX(body.getX()).withWidth(body.getWidth());
        p.feel.setBounds(selectors.removeFromLeft(selectorWidth));
        selectors.removeFromLeft(tokens::space::md);
        p.order.setBounds(selectors);
    }

    // AUDIO EFFECTS. The pads and the rows share one grid: each row sits level with the pads, and each pad carries
    // the number and the family of its row, so the link does not rely on color.
    {
        auto body = p.effects.body();
        const auto captionLine = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        // Each pad cell is wider than its square, so the X and Y readout under the pad keeps its full text.
        auto padArea = body.removeFromLeft(body.getHeight() * 5 / 4);
        body.removeFromLeft(tokens::space::xl);
        p.singleCaption = padArea.withHeight(tokens::type::controlLabel.lineHeight);
        p.singlePad.setBounds(padArea.withTrimmedTop(captionLine));
        const auto cellWidth = (padArea.getWidth() - gap) / 2;
        const auto cellSide = (padArea.getHeight() - gap) / 2;
        for (int index = 0; index < performancePadCount; ++index)
        {
            const auto cell = juce::Rectangle<int>(padArea.getX() + (index % 2) * (cellWidth + gap),
                                                   padArea.getY() + (index / 2) * (cellSide + gap), cellWidth, cellSide);
            auto& pad = p.pads[static_cast<std::size_t>(index)];
            pad.setBounds(cell);
            // The number and the family sit inside the top of the pad well, so the small pads keep their full height.
            p.padCaptions[static_cast<std::size_t>(index)] = pad.padBounds().toNearestInt().translated(pad.getX(), pad.getY())
                                                                  .reduced(tokens::space::xs)
                                                                  .withHeight(tokens::type::controlLabel.lineHeight);
        }

        // The view switch closes the row grid on the right, level with the first row.
        auto rows = body;
        p.effectsView.setBounds(rows.removeFromRight(tokens::size::controlColumn * 2).withHeight(p.effectsView.preferredHeight()));
        rows.removeFromRight(tokens::space::xl);
        const auto rowHeight = p.assignments[0].preferredHeight();
        const auto rowGap = juce::jmax(tokens::space::xs, (rows.getHeight() - rowHeight * performancePadCount) / (performancePadCount - 1));
        const auto lead = tokens::editor::headerButton + tokens::space::md;
        const auto holdWidth = tokens::size::controlColumn * 3 / 2;
        for (std::size_t index = 0; index < p.assignments.size(); ++index)
        {
            auto row = rows.removeFromTop(rowHeight);
            rows.removeFromTop(rowGap);
            const auto boxCentre = row.getBottom() - tokens::size::compactControlHeight / 2;
            const auto boxLine = [boxCentre](juce::Rectangle<int> area, int height)
            { return area.withY(boxCentre - height / 2).withHeight(height); };

            const auto leadArea = row.removeFromLeft(lead);
            p.leadBounds[index] = boxLine(leadArea.withWidth(tokens::editor::headerButton), tokens::editor::headerButton);
            p.arrows[index].setBounds(p.leadBounds[index]);
            p.rowBounds[index] = boxLine(row.withX(leadArea.getX()).withRight(row.getRight()), tokens::size::compactControlHeight);
            p.assignments[index].setBounds(row.removeFromLeft(tokens::size::controlColumn * 2));
            row.removeFromLeft(tokens::space::xl);
            // The switch row is one control height. Its switch and name centre on the selector box.
            p.holds[index].setBounds(boxLine(row.removeFromRight(holdWidth), tokens::size::controlHeight));
            row.removeFromRight(tokens::space::xl);
            p.axesBounds[index] = boxLine(row, tokens::type::detail.lineHeight);
        }
    }
}

void PerformancePanel::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();
    // AppShell removes the page when the user leaves it. Notes and pads that the user holds must not stay on.
    if (getParentComponent() != nullptr)
        return;
    parts_->tuning.closePanel();
    parts_->piano.releaseGestures();
    auto settings = model_.settings;
    for (auto& pad : settings.pads)
        pad.contact = false;
    send(settings);
}
} // namespace solstice::ui
